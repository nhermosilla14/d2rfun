#include <stdio.h>
#include <string.h>

#include <audsrv.h>
#include <delaythread.h>
#include <kernel.h>

#include "core/wav.h"
#include "ps2/audio.h"

/* Compensates for audio data consumed from the audsrv ring but still sitting
 * in the SPU2 DMA buffers; calibrated on the target hardware. */
#define AUDIO_LATENCY_SEC 0.0f

#define AUDIO_FREQ 44100
#define AUDIO_BITS 16
#define AUDIO_CHANNELS 2
#define AUDIO_BYTES_PER_SECOND 176400.0f

#define AUDIO_HEADER_PREFIX_SIZE 4096
#define AUDIO_BUFFER_SIZE 4096
#define AUDIO_THREAD_PRIORITY 30
#define AUDIO_THREAD_STACK_SIZE (16 * 1024)
#define AUDIO_STOP_WAIT_STEPS 500
#define AUDIO_STOP_WAIT_DELAY_US 1000
#define AUDIO_EOF_POLL_DELAY_US 10000
#define AUDIO_ERROR_LEN 96

static volatile int g_active;
static volatile int g_finished;
static volatile int g_stop;
static volatile uint32_t g_written_bytes;
static volatile uint32_t g_start_bias;
static volatile uint32_t g_data_bytes;

static int g_initialized;
static int g_thread_id = -1;
static FILE *g_file;
static char g_error[AUDIO_ERROR_LEN];
static uint8_t g_header[AUDIO_HEADER_PREFIX_SIZE];
static char g_buffer[AUDIO_BUFFER_SIZE] __attribute__((aligned(64)));
static uint8_t g_thread_stack[AUDIO_THREAD_STACK_SIZE] __attribute__((aligned(16)));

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

static int audio_played_bytes(void)
{
    int queued = audsrv_queued();

    return (int)g_written_bytes - queued + (int)g_start_bias;
}

static void audio_thread(void *arg)
{
    int failed = 0;

    (void)arg;
    while (!g_stop) {
        int bytes = (int)fread(g_buffer, 1, AUDIO_BUFFER_SIZE, g_file);
        int wait_result;

        if (bytes <= 0) {
            break;
        }
        wait_result = audsrv_wait_audio(bytes);
        if (g_stop) {
            break;
        }
        if (wait_result < 0) {
            set_audsrv_error("audio wait failed");
            failed = 1;
            break;
        }
        if (audsrv_play_audio(g_buffer, bytes) < 0) {
            set_audsrv_error("audio play failed");
            failed = 1;
            break;
        }
        g_written_bytes += (uint32_t)bytes;
    }

    if (!failed && !g_stop) {
        /* A file shorter than its header claims finishes at its real size. */
        uint32_t target = g_data_bytes;

        if (g_written_bytes < target) {
            target = g_written_bytes;
        }
        while (!g_stop) {
            if (audio_played_bytes() >= (int)target) {
                g_finished = 1;
                break;
            }
            DelayThread(AUDIO_EOF_POLL_DELAY_US);
        }
    }

    if (g_file != NULL) {
        fclose(g_file);
        g_file = NULL;
    }
    ExitThread();
}

static int start_thread(void)
{
    ee_thread_t thread;
    int id;

    memset(&thread, 0, sizeof(thread));
    thread.func = (void *)audio_thread;
    thread.stack = g_thread_stack;
    thread.stack_size = (int)sizeof(g_thread_stack);
    thread.gp_reg = &_gp;
    thread.initial_priority = AUDIO_THREAD_PRIORITY;

    id = CreateThread(&thread);
    if (id < 0) {
        return -1;
    }
    if (StartThread(id, NULL) < 0) {
        DeleteThread(id);
        return -1;
    }
    g_thread_id = id;
    return 0;
}

static void join_thread(void)
{
    int id = g_thread_id;
    int waited = 0;
    int dormant = 0;

    if (id < 0) {
        return;
    }
    while (waited < AUDIO_STOP_WAIT_STEPS) {
        ee_thread_status_t status;

        memset(&status, 0, sizeof(status));
        if (ReferThreadStatus(id, &status) >= 0 &&
            (status.status & THS_DORMANT) != 0) {
            dormant = 1;
            break;
        }
        DelayThread(AUDIO_STOP_WAIT_DELAY_US);
        waited++;
    }
    if (!dormant) {
        TerminateThread(id);
    }
    DeleteThread(id);
    g_thread_id = -1;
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
    FILE *file;
    size_t length;
    WavInfo info;
    WavError error;
    struct audsrv_fmt_t fmt;
    int queued;

    if (!g_initialized) {
        if (g_error[0] == '\0') {
            set_error("audio not initialized");
        }
        return -1;
    }
    audio_stop();
    g_error[0] = '\0';

    if (wav_path == NULL || wav_path[0] == '\0') {
        set_error("missing WAV path");
        return -1;
    }
    file = fopen(wav_path, "rb");
    if (file == NULL) {
        set_error("cannot open WAV file");
        return -1;
    }
    length = fread(g_header, 1, sizeof(g_header), file);
    error = wav_parse(g_header, length, &info);
    if (error != WAV_OK) {
        fclose(file);
        if (error == WAV_ERR_TRUNCATED) {
            set_error("truncated WAV header");
        } else if (error == WAV_ERR_UNSUPPORTED) {
            set_error("unsupported WAV format");
        } else {
            set_error("invalid WAV header");
        }
        return -1;
    }
    if (fseek(file, (long)info.data_offset, SEEK_SET) != 0) {
        fclose(file);
        set_error("cannot seek WAV file");
        return -1;
    }

    fmt.freq = AUDIO_FREQ;
    fmt.bits = AUDIO_BITS;
    fmt.channels = AUDIO_CHANNELS;
    if (audsrv_set_format(&fmt) != 0) {
        fclose(file);
        set_audsrv_error("cannot set audio format");
        return -1;
    }
    queued = audsrv_queued();
    g_start_bias = queued > 0 ? (uint32_t)queued : 0;
    g_data_bytes = info.data_bytes;
    g_written_bytes = 0;
    g_finished = 0;
    g_stop = 0;
    g_file = file;
    g_active = 1;
    if (start_thread() != 0) {
        g_active = 0;
        g_file = NULL;
        fclose(file);
        set_error("cannot start audio thread");
        return -1;
    }
    return 0;
}

void audio_stop(void)
{
    if (!g_active && g_thread_id < 0) {
        return;
    }
    g_stop = 1;
    if (g_thread_id >= 0) {
        audsrv_stop_audio();
        join_thread();
    }
    if (g_file != NULL) {
        fclose(g_file);
        g_file = NULL;
    }
    g_active = 0;
    g_finished = 0;
    g_data_bytes = 0;
}

int audio_is_active(void)
{
    return g_active;
}

int audio_is_finished(void)
{
    return g_finished;
}

float audio_song_time(void)
{
    if (!g_active) {
        return 0.0f;
    }
    return ((float)audio_played_bytes() / AUDIO_BYTES_PER_SECOND) -
           AUDIO_LATENCY_SEC;
}

float audio_duration(void)
{
    return (float)g_data_bytes / AUDIO_BYTES_PER_SECOND;
}

const char *audio_error_string(void)
{
    return g_error;
}
