#define NEWLIB_PORT_AWARE
#include <stdio.h>
#include <string.h>

#include <audsrv.h>
#include <delaythread.h>
#include <kernel.h>
#include <timer.h>

#include "core/resample.h"
#include "ps2/audiodecode.h"
#include "ps2/audio.h"

/* Compensates for the audio already rendered into the SPU2 block buffers
 * (one block playing plus one queued, about 10.7 ms at 48 kHz). The initial
 * half-ring of silence is removed separately with start_bias. Tune on
 * hardware if notes feel early or late. */
#define AUDIO_LATENCY_SEC 0.0107f

#define AUDIO_RING_BYTES (1024 * 1024)
#define AUDIO_READ_CHUNK 32768
#define AUDIO_FEED_CHUNK 4096
#define AUDIO_RING_GUARD_BYTES 4096u
#define AUDIO_FEEDER_STACK_SIZE (32 * 1024)
#define AUDIO_READER_STACK_SIZE (128 * 1024)
#define AUDIO_OUTPUT_RATE 48000u
/* Start audsrv once about 170 ms of PCM is decoded (or immediately at EOF). */
#define AUDIO_PREBUFFER_BYTES (32u * 1024u)
#define PCM_OUTPUT_FRAMES 2048u
/* Lower number = higher priority on the EE. The render loop runs at priority
 * 16 (it busy-waits on GS/DMA registers, so it must never be the highest
 * priority thread or workers would starve). The feeder runs often and
 * briefly; the reader can block on USB reads without hurting playback. */
#define AUDIO_FEEDER_PRIORITY 8
#define AUDIO_READER_PRIORITY 12
#define AUDIO_IDLE_SLEEP_US 1000
#define AUDIO_JOIN_STEP_US 1000
#define AUDIO_FEEDER_JOIN_STEPS 300
#define AUDIO_READER_JOIN_STEPS 500
#define AUDIO_EXTRAPOLATE_MAX_US 50000
#define AUDIO_STARVE_QUEUED_BYTES 2048
#define AUDIO_ERROR_LEN 96
#define AUDIO_PATH_LEN 320
#define AUDIO_BYTES_PER_FRAME 4 /* 16-bit stereo */

static char g_ring[AUDIO_RING_BYTES] __attribute__((aligned(64)));
static uint8_t g_reader_stack[AUDIO_READER_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t g_feeder_stack[AUDIO_FEEDER_STACK_SIZE] __attribute__((aligned(16)));
static const char g_resume_silence[4] = {0, 0, 0, 0};
static PcmResampler g_resampler;
static int16_t g_pcm_out[PCM_OUTPUT_FRAMES * 2];
static int g_resampler_active;
static uint32_t g_resampler_rate;

/* Session state shared between the main thread, the reader and the feeder.
 * All scalars are 32-bit aligned volatile values; the ring is single
 * producer (reader) / single consumer (feeder). */
static volatile int g_started;
static volatile int g_stop;
static volatile int g_header_ready;
static volatile int g_reader_done;
static volatile int g_failed;
static volatile int g_finished;
static volatile int g_paused;
static volatile int g_user_paused;
static volatile uint32_t g_ring_head;
static volatile uint32_t g_ring_tail;
static volatile uint32_t g_data_bytes;
static volatile uint32_t g_sample_rate;
static volatile uint32_t g_start_bias;

/* Playback clock published by the feeder; g_clock_seq guards torn reads. */
static volatile uint32_t g_clock_seq;
static volatile float g_clock_seconds;
static volatile uint32_t g_clock_us;
static volatile int g_clock_running;
static float g_last_time;

static char g_path[AUDIO_PATH_LEN];
static FILE *g_file;
static char g_error[AUDIO_ERROR_LEN];
static int g_initialized;
static int g_reader_id = -1;
static int g_feeder_id = -1;

static void set_error(const char *message)
{
    size_t i = 0;

    if (message == NULL) {
        message = "";
    }
    while (i + 1 < sizeof(g_error) && message[i] != '\0') {
        g_error[i] = message[i];
        i++;
    }
    g_error[i] = '\0';
}

static void set_audsrv_error(const char *fallback)
{
    const char *text = audsrv_get_error_string();

    set_error(text != NULL && text[0] != '\0' ? text : fallback);
}

static uint32_t ee_time_us(void)
{
    u64 clocks = GetTimerSystemTime();
    u32 seconds = 0;
    u32 usec = 0;

    TimerBusClock2USec(clocks, &seconds, &usec);
    return seconds * 1000000u + usec;
}

/* Called only by the feeder thread. */
static void publish_clock(float seconds, int running)
{
    g_clock_seq++;
    g_clock_seconds = seconds;
    g_clock_us = ee_time_us();
    g_clock_running = running;
    g_clock_seq++;
}

/* Called only by the main thread. */
static void snapshot_clock(float *seconds, uint32_t *us, int *running)
{
    uint32_t seq;

    do {
        seq = g_clock_seq;
        *seconds = g_clock_seconds;
        *us = g_clock_us;
        *running = g_clock_running;
    } while ((seq & 1u) != 0 || seq != g_clock_seq);
}

static int ring_write(const void *data, size_t bytes)
{
    const uint8_t *src = (const uint8_t *)data;

    while (bytes > 0 && !g_stop) {
        uint32_t head = g_ring_head;
        uint32_t tail = g_ring_tail;
        uint32_t used = head - tail;
        uint32_t free_bytes;
        uint32_t pos;
        uint32_t contig;
        uint32_t chunk;

        if (used >= (uint32_t)AUDIO_RING_BYTES) {
            DelayThread(AUDIO_IDLE_SLEEP_US);
            continue;
        }
        free_bytes = (uint32_t)AUDIO_RING_BYTES - used;
        pos = head % (uint32_t)AUDIO_RING_BYTES;
        contig = (uint32_t)AUDIO_RING_BYTES - pos;
        chunk = (uint32_t)bytes;
        if (chunk > free_bytes) {
            chunk = free_bytes;
        }
        if (chunk > contig) {
            chunk = contig;
        }
        memcpy(g_ring + pos, src, chunk);
        g_ring_head = head + chunk;
        src += chunk;
        bytes -= chunk;
    }
    return !g_stop;
}

static void publish_ready(int force)
{
    if (!g_header_ready &&
        (force || (g_ring_head - g_ring_tail) >= AUDIO_PREBUFFER_BYTES)) {
        g_sample_rate = AUDIO_OUTPUT_RATE;
        g_header_ready = 1;
    }
}

static int pcm_sink(void *user, const int16_t *frames, uint32_t frame_count,
                    uint32_t sample_rate)
{
    uint32_t pulled;

    (void)user;
    if (frame_count == 0) {
        return 0;
    }
    if (sample_rate == AUDIO_OUTPUT_RATE) {
        if (!ring_write(frames, (size_t)frame_count * 4u)) {
            return -1;
        }
    } else {
        if (!g_resampler_active || g_resampler_rate != sample_rate) {
            if (pcm_resampler_init(&g_resampler, sample_rate,
                                   AUDIO_OUTPUT_RATE) != 0) {
                return -1;
            }
            g_resampler_rate = sample_rate;
            g_resampler_active = 1;
        }
        if (pcm_resampler_push(&g_resampler, frames, frame_count) != 0) {
            return -1;
        }
        while ((pulled = pcm_resampler_pull(&g_resampler, g_pcm_out,
                                            PCM_OUTPUT_FRAMES)) > 0) {
            if (!ring_write(g_pcm_out, (size_t)pulled * 4u)) {
                return -1;
            }
        }
    }
    g_data_bytes = g_ring_head;
    publish_ready(0);
    return 0;
}

static int flush_resampler(void)
{
    uint32_t pulled;

    if (!g_resampler_active) {
        return 1;
    }
    pcm_resampler_finish(&g_resampler);
    while ((pulled = pcm_resampler_pull(&g_resampler, g_pcm_out,
                                        PCM_OUTPUT_FRAMES)) > 0) {
        if (!ring_write(g_pcm_out, (size_t)pulled * 4u)) {
            return 0;
        }
    }
    g_data_bytes = g_ring_head;
    return 1;
}

static void reader_thread(void *arg)
{
    char decode_error[AUDIO_ERROR_LEN];
    int result;

    (void)arg;
    g_file = fopen(g_path, "rb");
    if (g_file == NULL) {
        set_error("cannot open audio file");
        g_failed = 1;
        g_reader_done = 1;
        ExitThread();
    }
    g_resampler_active = 0;
    g_resampler_rate = 0;
    decode_error[0] = '\0';
    result = audio_decode_stream(g_file, g_path, pcm_sink, NULL, decode_error,
                                 sizeof(decode_error));
    if (g_stop) {
        g_reader_done = 1;
        ExitThread();
    }
    if (result != 0) {
        set_error(decode_error[0] != '\0' ? decode_error
                                           : "cannot decode audio");
        g_failed = 1;
        g_reader_done = 1;
        ExitThread();
    }
    if (!flush_resampler()) {
        if (!g_stop) {
            set_error("audio stream stopped");
            g_failed = 1;
        }
        g_reader_done = 1;
        ExitThread();
    }
    g_data_bytes = g_ring_head;
    publish_ready(1);
    g_reader_done = 1;
    ExitThread();
}

static void feeder_thread(void *arg)
{
    struct audsrv_fmt_t fmt;
    uint32_t rate;
    float bytes_per_second;
    uint32_t written = 0;
    int last_published = -2000000000;
    int last_running = -1;
    int queued;
    int draining = 0;
    float drain_from = 0.0f;
    uint32_t drain_start_us = 0;
    int user_pause_active = 0;
    int drain_user_paused = 0;
    uint32_t drain_pause_start_us = 0;

    (void)arg;
    while (!g_header_ready && !g_failed && !g_stop) {
        DelayThread(AUDIO_IDLE_SLEEP_US);
    }
    if (g_failed || g_stop) {
        ExitThread();
    }

    rate = g_sample_rate;
    bytes_per_second = (float)rate * (float)AUDIO_BYTES_PER_FRAME;
    fmt.freq = (int)rate;
    fmt.bits = 16;
    fmt.channels = 2;
    if (audsrv_set_format(&fmt) != 0) {
        set_audsrv_error("cannot set audio format");
        g_failed = 1;
        ExitThread();
    }
    queued = audsrv_queued();
    g_start_bias = queued > 0 ? (uint32_t)queued : 0;

    for (;;) {
        uint32_t head;
        uint32_t tail;
        uint32_t available_data;
        int space;
        int did_work = 0;
        int now_queued;
        int consumed;
        int data_played;

        if (g_stop) {
            break;
        }
        if (g_user_paused) {
            if (!user_pause_active) {
                int paused_queued;
                int paused_consumed;
                int paused_played;

                audsrv_stop_audio();
                g_paused = 1;
                user_pause_active = 1;
                paused_queued = audsrv_queued();
                if (paused_queued < 0) {
                    set_audsrv_error("cannot query audio queue");
                    g_failed = 1;
                    break;
                }
                paused_consumed = (int)written - paused_queued +
                                  (int)g_start_bias;
                if (paused_consumed < 0) {
                    paused_consumed = 0;
                }
                paused_played = paused_consumed - (int)g_start_bias;
                if (paused_played != last_published || last_running != 0) {
                    float seconds = (float)paused_played / bytes_per_second -
                                    AUDIO_LATENCY_SEC;

                    publish_clock(seconds, 0);
                    last_published = paused_played;
                    last_running = 0;
                }
            }
            DelayThread(AUDIO_IDLE_SLEEP_US);
            continue;
        }
        if (user_pause_active) {
            user_pause_active = 0;
            if (audsrv_play_audio(g_resume_silence, 4) < 0) {
                set_audsrv_error("audio play failed");
                g_failed = 1;
                break;
            }
            written += 4;
            g_paused = 0;
        }

        head = g_ring_head;
        tail = g_ring_tail;
        available_data = head - tail;

        if (available_data > 0) {
            uint32_t chunk = available_data;
            uint32_t pos;

            if (chunk > AUDIO_FEED_CHUNK) {
                chunk = AUDIO_FEED_CHUNK;
            }
            pos = tail % (uint32_t)AUDIO_RING_BYTES;
            if (pos + chunk > (uint32_t)AUDIO_RING_BYTES) {
                chunk = (uint32_t)AUDIO_RING_BYTES - pos;
            }
            space = audsrv_available();
            /* Keep 4 KiB headroom in audsrv's ring: its queued/available
             * counters cannot distinguish a full ring from an empty one when
             * writepos == readpos, and this headroom also guarantees space for
             * the resume-silence frame used to unmute after a pause. */
            if (space > (int)AUDIO_RING_GUARD_BYTES) {
                uint32_t usable = (uint32_t)space - AUDIO_RING_GUARD_BYTES;

                if (chunk > usable) {
                    chunk = usable;
                }
                chunk &= ~3u;
                if (chunk > 0) {
                    if (audsrv_play_audio(g_ring + pos, (int)chunk) < 0) {
                        set_audsrv_error("audio play failed");
                        g_failed = 1;
                        break;
                    }
                    g_ring_tail = tail + chunk;
                    written += chunk;
                    did_work = 1;
                    g_paused = 0;
                }
            }
        }

        now_queued = audsrv_queued();
        if (now_queued < 0) {
            set_audsrv_error("cannot query audio queue");
            g_failed = 1;
            break;
        }
        /* Bytes taken from audsrv's ring, including the initial half-ring of
         * silence; subtracting the bias gives the song position. */
        consumed = (int)written - now_queued + (int)g_start_bias;
        if (consumed < 0) {
            consumed = 0;
        }
        data_played = consumed - (int)g_start_bias;

        if (available_data == 0 && !g_reader_done && !g_paused &&
            now_queued <= AUDIO_STARVE_QUEUED_BYTES) {
            audsrv_stop_audio();
            g_paused = 1;
        }

        /* Publish only when the measurement or the run state changes, so the
         * playback clock extrapolates smoothly between real updates. */
        if (data_played != last_published || g_paused != last_running) {
            float seconds = (float)data_played / bytes_per_second -
                            AUDIO_LATENCY_SEC;

            publish_clock(seconds, g_paused ? 0 : 1);
            last_published = data_played;
            last_running = g_paused;
        }

        if (g_reader_done && available_data == 0 && written >= g_data_bytes) {
            /* Everything is queued in audsrv. Its ring counters become cyclic
             * once the consumer passes the producer at end of stream, so stop
             * reading them and run out the remaining buffered audio on the EE
             * timer instead. */
            draining = 1;
            drain_from = (float)data_played / bytes_per_second -
                         AUDIO_LATENCY_SEC;
            drain_start_us = ee_time_us();
            break;
        }
        if (!did_work) {
            DelayThread(AUDIO_IDLE_SLEEP_US);
        }
    }

    if (draining && !g_failed && !g_stop) {
        float duration = (float)g_data_bytes / bytes_per_second;

        for (;;) {
            uint32_t elapsed;
            float seconds;

            if (g_stop) {
                break;
            }
            if (g_user_paused) {
                if (!drain_user_paused) {
                    elapsed = ee_time_us() - drain_start_us;
                    seconds = drain_from + (float)elapsed / 1000000.0f;
                    if (seconds > duration) {
                        seconds = duration;
                    }
                    audsrv_stop_audio();
                    drain_pause_start_us = ee_time_us();
                    drain_user_paused = 1;
                    publish_clock(seconds, 0);
                }
                DelayThread(AUDIO_IDLE_SLEEP_US);
                continue;
            }
            if (drain_user_paused) {
                uint32_t pause_us = ee_time_us() - drain_pause_start_us;

                drain_start_us += pause_us;
                drain_user_paused = 0;
                if (audsrv_play_audio(g_resume_silence, 4) < 0) {
                    set_audsrv_error("audio play failed");
                    g_failed = 1;
                    break;
                }
            }
            elapsed = ee_time_us() - drain_start_us;
            seconds = drain_from + (float)elapsed / 1000000.0f;
            if (seconds >= duration) {
                publish_clock(duration, 0);
                g_finished = 1;
                break;
            }
            publish_clock(seconds, 1);
            DelayThread(AUDIO_IDLE_SLEEP_US);
        }
    }
    ExitThread();
}

static int start_thread(int *id_out, void (*func)(void *), void *stack,
                        int stack_size, int priority)
{
    ee_thread_t thread;
    int id;

    memset(&thread, 0, sizeof(thread));
    thread.func = (void *)func;
    thread.stack = stack;
    thread.stack_size = stack_size;
    thread.gp_reg = &_gp;
    thread.initial_priority = priority;

    id = CreateThread(&thread);
    if (id < 0) {
        return 0;
    }
    if (StartThread(id, NULL) < 0) {
        DeleteThread(id);
        return 0;
    }
    *id_out = id;
    return 1;
}

static void join_thread(int *id_ptr, int wait_steps)
{
    int id = *id_ptr;
    int waited = 0;
    int dormant = 0;

    if (id < 0) {
        return;
    }
    while (waited < wait_steps) {
        ee_thread_status_t status;

        memset(&status, 0, sizeof(status));
        if (ReferThreadStatus(id, &status) >= 0 &&
            (status.status & THS_DORMANT) != 0) {
            dormant = 1;
            break;
        }
        DelayThread(AUDIO_JOIN_STEP_US);
        waited++;
    }
    if (!dormant) {
        TerminateThread(id);
    }
    DeleteThread(id);
    *id_ptr = -1;
}

int audio_init(void)
{
    if (g_initialized) {
        return 0;
    }
    if (audsrv_init() != 0) {
        set_audsrv_error("audsrv init failed");
        return -1;
    }
    if (audsrv_set_volume(MAX_VOLUME) != 0) {
        set_audsrv_error("cannot set audio volume");
        return -1;
    }
    g_initialized = 1;
    g_error[0] = '\0';
    return 0;
}

int audio_start(const char *wav_path)
{
    if (!g_initialized) {
        if (g_error[0] == '\0') {
            set_error("audio not initialized");
        }
        return -1;
    }
    audio_stop();
    g_error[0] = '\0';

    if (wav_path == NULL || wav_path[0] == '\0') {
        set_error("missing audio path");
        return -1;
    }
    if (strlen(wav_path) >= sizeof(g_path)) {
        set_error("audio path too long");
        return -1;
    }
    strcpy(g_path, wav_path);

    g_stop = 0;
    g_header_ready = 0;
    g_reader_done = 0;
    g_failed = 0;
    g_finished = 0;
    g_paused = 0;
    g_user_paused = 0;
    g_ring_head = 0;
    g_ring_tail = 0;
    g_data_bytes = 0;
    g_sample_rate = 48000;
    g_start_bias = 0;
    g_clock_seq = 0;
    g_clock_seconds = 0.0f;
    g_clock_us = 0;
    g_clock_running = 0;
    g_last_time = -1.0f;
    g_file = NULL;
    g_resampler_active = 0;
    g_resampler_rate = 0;
    g_started = 1;

    if (!start_thread(&g_reader_id, reader_thread, g_reader_stack,
                      (int)sizeof(g_reader_stack), AUDIO_READER_PRIORITY)) {
        set_error("cannot start audio reader");
        audio_stop();
        return -1;
    }
    if (!start_thread(&g_feeder_id, feeder_thread, g_feeder_stack,
                      (int)sizeof(g_feeder_stack), AUDIO_FEEDER_PRIORITY)) {
        set_error("cannot start audio feeder");
        audio_stop();
        return -1;
    }
    return 0;
}

void audio_stop(void)
{
    if (!g_started && g_reader_id < 0 && g_feeder_id < 0) {
        return;
    }
    g_stop = 1;
    audsrv_stop_audio();
    join_thread(&g_feeder_id, AUDIO_FEEDER_JOIN_STEPS);
    join_thread(&g_reader_id, AUDIO_READER_JOIN_STEPS);
    if (g_file != NULL) {
        fclose(g_file);
        g_file = NULL;
    }
    g_started = 0;
    g_finished = 0;
    g_paused = 0;
    g_user_paused = 0;
    g_stop = 0;
    g_last_time = 0.0f;
}

void audio_pause(void)
{
    if (g_started) {
        g_user_paused = 1;
    }
}

void audio_resume(void)
{
    g_user_paused = 0;
}

int audio_is_active(void)
{
    return g_started;
}

int audio_is_finished(void)
{
    return g_finished;
}

int audio_has_error(void)
{
    return g_failed;
}

float audio_song_time(void)
{
    float base;
    float value;
    uint32_t us;
    int running;
    uint32_t elapsed;

    if (!g_started) {
        return 0.0f;
    }
    snapshot_clock(&base, &us, &running);
    value = base;
    if (running) {
        elapsed = ee_time_us() - us;
        if (elapsed > AUDIO_EXTRAPOLATE_MAX_US) {
            elapsed = AUDIO_EXTRAPOLATE_MAX_US;
        }
        value = base + (float)elapsed / 1000000.0f;
    }
    /* The clock must never run backwards between frames (notes would jump
     * back); hold the highest value reached during this session. */
    if (value < g_last_time) {
        value = g_last_time;
    } else {
        g_last_time = value;
    }
    return value;
}

float audio_duration(void)
{
    uint32_t bytes = g_data_bytes;
    uint32_t rate = g_sample_rate;

    if (!g_started || bytes == 0 || rate == 0) {
        return 0.0f;
    }
    return (float)bytes / ((float)rate * (float)AUDIO_BYTES_PER_FRAME);
}

const char *audio_error_string(void)
{
    return g_error;
}
