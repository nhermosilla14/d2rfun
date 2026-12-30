#define NEWLIB_PORT_AWARE
#include <stdio.h>
#include <string.h>

#include <delaythread.h>
#include <mad.h>
#include <ogg/ogg.h>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#include <vorbis/vorbisfile.h>
#pragma GCC diagnostic pop

#include "core/wav.h"
#include "ps2/audiodecode.h"

#define MP3_INPUT_SIZE 8192
#define AUDIO_PCM_CHUNK_FRAMES 2048
/* MP3 and OGG decoding are CPU-heavy and the reader thread outranks the
 * render loop; yield briefly after each decoded chunk/frame so the game keeps
 * drawing smoothly while the audio buffer fills. */
#define AUDIO_DECODE_YIELD_US 1000

static void copy_error(char *error, size_t error_size, const char *message)
{
    size_t i = 0;

    if (!error || error_size == 0) {
        return;
    }
    if (!message) {
        message = "";
    }
    while (i + 1 < error_size && message[i] != '\0') {
        error[i] = message[i];
        i++;
    }
    error[i] = '\0';
}

static int has_extension(const char *path, const char *ext)
{
    size_t path_len;
    size_t ext_len;
    const char *tail;
    size_t i;

    if (!path || !ext) {
        return 0;
    }
    path_len = strlen(path);
    ext_len = strlen(ext);
    if (path_len < ext_len) {
        return 0;
    }
    tail = path + path_len - ext_len;
    for (i = 0; i < ext_len; i++) {
        char a = tail[i];
        char b = ext[i];
        if (a >= 'A' && a <= 'Z') {
            a = (char)(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = (char)(b - 'A' + 'a');
        }
        if (a != b) {
            return 0;
        }
    }
    return 1;
}

static int decode_wav(FILE *file, AudioPcmSink sink, void *user,
                      char *error, size_t error_size)
{
    unsigned char header[4096];
    WavInfo info;
    WavError wav_error;
    size_t got;
    int16_t pcm[AUDIO_PCM_CHUNK_FRAMES * 2];
    uint32_t remaining;
    uint32_t total_frames = 0;

    if (fseek(file, 0, SEEK_SET) != 0) {
        copy_error(error, error_size, "cannot seek audio file");
        return -1;
    }
    got = fread(header, 1, sizeof(header), file);
    wav_error = wav_parse(header, got, &info);
    if (wav_error != WAV_OK) {
        if (wav_error == WAV_ERR_TRUNCATED) {
            copy_error(error, error_size, "truncated WAV header");
        } else if (wav_error == WAV_ERR_UNSUPPORTED) {
            copy_error(error, error_size, "unsupported WAV format");
        } else {
            copy_error(error, error_size, "invalid WAV header");
        }
        return -1;
    }
    if (fseek(file, (long)info.data_offset, SEEK_SET) != 0) {
        copy_error(error, error_size, "cannot seek WAV file");
        return -1;
    }
    remaining = info.data_bytes;
    while (remaining >= 4u) {
        size_t want = remaining < sizeof(pcm) ? (size_t)remaining : sizeof(pcm);
        size_t n;
        uint32_t frames;

        want -= want % 4u;
        n = fread(pcm, 1, want, file);
        frames = (uint32_t)(n / 4u);
        if (frames == 0) {
            break;
        }
        if (sink(user, pcm, frames, info.sample_rate) != 0) {
            return 0;
        }
        total_frames += frames;
        remaining -= frames * 4u;
        if (n < want) {
            break;
        }
    }
    if (total_frames == 0) {
        copy_error(error, error_size, "no WAV audio data");
        return -1;
    }
    return 0;
}

static int16_t mad_sample_to_s16(mad_fixed_t sample)
{
    int32_t value = (int32_t)(sample >> (MAD_F_FRACBITS - 15));

    if (value > 32767) {
        return 32767;
    }
    if (value < -32768) {
        return -32768;
    }
    return (int16_t)value;
}

typedef struct {
    int meta_frame;
    int frame_samples;
    int have_lame;
    uint32_t delay;
    uint32_t padding;
    uint32_t frames;
} Mp3Gapless;

static uint32_t read_be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void parse_mp3_gapless(FILE *file, long start, Mp3Gapless *out)
{
    unsigned char head[512];
    size_t got;
    int i;

    memset(out, 0, sizeof(*out));
    out->frame_samples = 1152;
    if (fseek(file, start, SEEK_SET) != 0) {
        return;
    }
    got = fread(head, 1, sizeof(head), file);
    if (got < 4 || head[0] != 0xff || (head[1] & 0xe0) != 0xe0) {
        return;
    }
    if (((head[1] >> 3) & 3) != 3) {
        out->frame_samples = 576;
    }
    for (i = 4; i <= 40 && (size_t)i + 8 <= got; i++) {
        uint32_t flags;
        uint32_t frames = 0;
        uint32_t offset;

        if (memcmp(head + i, "Xing", 4) != 0 &&
            memcmp(head + i, "Info", 4) != 0) {
            continue;
        }
        out->meta_frame = 1;
        flags = read_be32(head + i + 4);
        offset = (uint32_t)i + 8u;
        if ((flags & 1u) != 0) {
            if (offset + 4u > got) {
                return;
            }
            frames = read_be32(head + offset);
            offset += 4u;
        }
        if ((flags & 2u) != 0) {
            offset += 4u;
        }
        if ((flags & 4u) != 0) {
            offset += 100u;
        }
        if ((flags & 8u) != 0) {
            offset += 4u;
        }
        if (frames > 0) {
            out->frames = frames;
        }
        if (offset + 24u <= got) {
            uint32_t delay = ((uint32_t)head[offset + 21] << 4) |
                             ((uint32_t)head[offset + 22] >> 4);
            uint32_t padding = (((uint32_t)head[offset + 22] & 0x0fu) << 8) |
                               (uint32_t)head[offset + 23];

            if (delay > 0 || padding > 0) {
                out->have_lame = 1;
                out->delay = delay;
                out->padding = padding;
            }
        }
        return;
    }
}

static int decode_mp3(FILE *file, AudioPcmSink sink, void *user,
                      char *error, size_t error_size)
{
    struct mad_stream stream;
    struct mad_frame frame;
    struct mad_synth synth;
    unsigned char input[MP3_INPUT_SIZE + MAD_BUFFER_GUARD];
    unsigned char id3[10];
    int16_t pcm[1152 * 2];
    unsigned long start = 0;
    int eof = 0;
    int guard_added = 0;
    unsigned long total_frames = 0;
    int failed = 0;
    Mp3Gapless gapless;
    int decoded_frames = 0;
    uint32_t skip_start = 0;
    uint32_t output_limit = 0;
    int have_limit = 0;

    if (fseek(file, 0, SEEK_SET) != 0) {
        copy_error(error, error_size, "cannot seek audio file");
        return -1;
    }
    if (fread(id3, 1, sizeof(id3), file) == sizeof(id3) &&
        memcmp(id3, "ID3", 3) == 0) {
        start = 10 + (((unsigned long)(id3[6] & 0x7f) << 21) |
                      ((unsigned long)(id3[7] & 0x7f) << 14) |
                      ((unsigned long)(id3[8] & 0x7f) << 7) |
                      (unsigned long)(id3[9] & 0x7f));
        if (id3[5] & 0x10) {
            start += 10;
        }
    }
    if (fseek(file, (long)start, SEEK_SET) != 0) {
        copy_error(error, error_size, "cannot seek MP3 file");
        return -1;
    }

    parse_mp3_gapless(file, (long)start, &gapless);
    if (fseek(file, (long)start, SEEK_SET) != 0) {
        copy_error(error, error_size, "cannot seek MP3 file");
        return -1;
    }
    if (gapless.meta_frame && gapless.have_lame) {
        unsigned long total = (unsigned long)gapless.frames *
                              (unsigned long)gapless.frame_samples;

        skip_start = gapless.delay + 529u;
        if (total > gapless.delay + gapless.padding) {
            output_limit = (uint32_t)(total - gapless.delay -
                                      gapless.padding);
            have_limit = 1;
        }
    }

    mad_stream_init(&stream);
    mad_frame_init(&frame);
    mad_synth_init(&synth);
    mad_stream_options(&stream, MAD_OPTION_IGNORECRC);

    for (;;) {
        if (stream.buffer == NULL || stream.error == MAD_ERROR_BUFLEN) {
            size_t leftover = 0;
            size_t read_size;
            size_t got = 0;

            if (guard_added) {
                break;
            }
            if (stream.next_frame != NULL && stream.next_frame < stream.bufend) {
                leftover = (size_t)(stream.bufend - stream.next_frame);
                if (leftover > MP3_INPUT_SIZE) {
                    leftover = MP3_INPUT_SIZE;
                }
                memmove(input, stream.next_frame, leftover);
            }
            read_size = MP3_INPUT_SIZE - leftover;
            if (!eof && read_size > 0) {
                got = fread(input + leftover, 1, read_size, file);
                if (got < read_size) {
                    eof = 1;
                }
            }
            if (leftover + got == 0) {
                break;
            }
            if (eof) {
                memset(input + leftover + got, 0, MAD_BUFFER_GUARD);
                mad_stream_buffer(&stream, input,
                                  (unsigned long)(leftover + got +
                                                  MAD_BUFFER_GUARD));
                guard_added = 1;
            } else {
                mad_stream_buffer(&stream, input,
                                  (unsigned long)(leftover + got));
            }
            stream.error = MAD_ERROR_NONE;
        }
        if (mad_frame_decode(&frame, &stream)) {
            if (MAD_RECOVERABLE(stream.error) ||
                stream.error == MAD_ERROR_BUFLEN) {
                continue;
            }
            failed = 1;
            break;
        }
        mad_synth_frame(&synth, &frame);
        decoded_frames++;
        if (synth.pcm.length > 0) {
            unsigned int samples = synth.pcm.length;
            unsigned int i;
            unsigned int channels = synth.pcm.channels;
            unsigned int first = 0;
            unsigned int emit;

            if (gapless.meta_frame && decoded_frames == 1) {
                continue;
            }
            if (skip_start > 0) {
                if (samples <= skip_start) {
                    skip_start -= samples;
                    continue;
                }
                first = skip_start;
                skip_start = 0;
            }
            if (have_limit && output_limit == 0) {
                break;
            }
            if (have_limit && samples - first > output_limit) {
                samples = first + output_limit;
            }
            emit = samples - first;
            if (emit == 0) {
                continue;
            }
            for (i = first; i < samples; i++) {
                unsigned int out_index = i - first;

                pcm[out_index * 2] =
                    mad_sample_to_s16(synth.pcm.samples[0][i]);
                if (channels > 1) {
                    pcm[out_index * 2 + 1] =
                        mad_sample_to_s16(synth.pcm.samples[1][i]);
                } else {
                    pcm[out_index * 2 + 1] = pcm[out_index * 2];
                }
            }
            if (sink(user, pcm, emit,
                     (uint32_t)frame.header.samplerate) != 0) {
                break;
            }
            DelayThread(AUDIO_DECODE_YIELD_US);
            total_frames += emit;
            if (have_limit) {
                output_limit -= emit;
            }
        }
    }

    mad_synth_finish(&synth);
    mad_frame_finish(&frame);
    mad_stream_finish(&stream);

    if (failed) {
        copy_error(error, error_size, "cannot decode MP3 audio");
        return -1;
    }
    if (total_frames == 0) {
        copy_error(error, error_size, "cannot decode MP3 audio");
        return -1;
    }
    return 0;
}

#define OGG_PAGE_MAX (27u + 255u + 255u * 255u)

typedef struct {
    FILE *file;
    unsigned char page[OGG_PAGE_MAX];
    size_t page_len;
    size_t page_pos;
} OggStream;

static uint32_t g_ogg_crc_table[256];
static int g_ogg_crc_ready;
static OggStream g_ogg_stream;

static void ogg_crc_init(void)
{
    int i;

    if (g_ogg_crc_ready) {
        return;
    }
    for (i = 0; i < 256; i++) {
        uint32_t value = (uint32_t)i << 24;
        int bit;

        for (bit = 0; bit < 8; bit++) {
            if ((value & 0x80000000u) != 0) {
                value = (value << 1) ^ 0x04c11db7u;
            } else {
                value <<= 1;
            }
        }
        g_ogg_crc_table[i] = value;
    }
    g_ogg_crc_ready = 1;
}

static uint32_t ogg_page_crc(const unsigned char *page, size_t length)
{
    uint32_t crc = 0;
    size_t i;

    for (i = 0; i < length; i++) {
        uint32_t index = ((crc >> 24) & 0xffu) ^ page[i];

        crc = (crc << 8) ^ g_ogg_crc_table[index];
    }
    return crc;
}

/* The PS2SDK libvorbis/ogg build mis-handles Ogg stream serial numbers with
 * the top bit set, rejecting them as non-Vorbis. Rewrite such serial numbers
 * to their low 31-bit value and update the page CRC before libvorbis sees them. */
static void ogg_stream_patch_page(OggStream *stream, size_t total)
{
    uint32_t serial;
    uint32_t crc;

    if ((stream->page[17] & 0x80u) == 0) {
        return;
    }
    ogg_crc_init();
    serial = (uint32_t)stream->page[14] |
             ((uint32_t)stream->page[15] << 8) |
             ((uint32_t)stream->page[16] << 16) |
             ((uint32_t)stream->page[17] << 24);
    serial &= 0x7fffffffu;
    stream->page[14] = (unsigned char)(serial & 0xffu);
    stream->page[15] = (unsigned char)((serial >> 8) & 0xffu);
    stream->page[16] = (unsigned char)((serial >> 16) & 0xffu);
    stream->page[17] = (unsigned char)((serial >> 24) & 0xffu);
    stream->page[22] = 0;
    stream->page[23] = 0;
    stream->page[24] = 0;
    stream->page[25] = 0;
    crc = ogg_page_crc(stream->page, total);
    stream->page[22] = (unsigned char)(crc & 0xffu);
    stream->page[23] = (unsigned char)((crc >> 8) & 0xffu);
    stream->page[24] = (unsigned char)((crc >> 16) & 0xffu);
    stream->page[25] = (unsigned char)((crc >> 24) & 0xffu);
}

static int ogg_stream_load_page(OggStream *stream)
{
    unsigned char header[27];
    unsigned char lacing[255];
    size_t got;
    size_t body = 0;
    size_t total;
    unsigned int segments;
    unsigned int i;

    got = fread(header, 1, sizeof(header), stream->file);
    if (got == 0) {
        return 0;
    }
    if (got < sizeof(header) || memcmp(header, "OggS", 4) != 0) {
        return 0;
    }
    segments = header[26];
    if (segments > 0 && fread(lacing, 1, segments, stream->file) != segments) {
        return 0;
    }
    for (i = 0; i < segments; i++) {
        body += lacing[i];
    }
    total = 27u + segments + body;
    if (total > sizeof(stream->page)) {
        return 0;
    }
    memcpy(stream->page, header, sizeof(header));
    if (segments > 0) {
        memcpy(stream->page + 27, lacing, segments);
    }
    if (body > 0) {
        if (fread(stream->page + 27 + segments, 1, body, stream->file) !=
            body) {
            return 0;
        }
    }
    ogg_stream_patch_page(stream, total);
    stream->page_len = total;
    stream->page_pos = 0;
    return 1;
}

static size_t ogg_stream_read(void *ptr, size_t size, size_t nmemb,
                              void *datasource)
{
    OggStream *stream = (OggStream *)datasource;
    unsigned char *out = (unsigned char *)ptr;
    size_t want;
    size_t total = 0;

    if (size == 0 || nmemb == 0) {
        return 0;
    }
    want = size * nmemb;
    while (total + size <= want) {
        size_t available;
        size_t space;
        size_t take;

        if (stream->page_pos >= stream->page_len) {
            if (!ogg_stream_load_page(stream)) {
                break;
            }
        }
        available = stream->page_len - stream->page_pos;
        space = want - total;
        take = available < space ? available : space;
        if (take == 0) {
            break;
        }
        memcpy(out + total, stream->page + stream->page_pos, take);
        stream->page_pos += take;
        total += take;
    }
    return total / size;
}

static int decode_ogg(FILE *file, AudioPcmSink sink, void *user,
                      char *error, size_t error_size)
{
    OggVorbis_File vf;
    vorbis_info *info;
    ov_callbacks callbacks;
    OggStream *stream = &g_ogg_stream;
    unsigned char raw[4096];
    int16_t pcm[2048 * 2];
    unsigned long total_frames = 0;
    int failed = 0;

    memset(&vf, 0, sizeof(vf));
    memset(stream, 0, sizeof(*stream));
    stream->file = file;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.read_func = ogg_stream_read;

    if (fseek(file, 0, SEEK_SET) != 0) {
        copy_error(error, error_size, "cannot seek audio file");
        return -1;
    }
    if (ov_open_callbacks(stream, &vf, NULL, 0, callbacks) != 0) {
        copy_error(error, error_size, "cannot decode OGG audio");
        return -1;
    }
    info = ov_info(&vf, -1);
    if (!info || (info->channels != 1 && info->channels != 2)) {
        copy_error(error, error_size, "unsupported OGG channels");
        ov_clear(&vf);
        return -1;
    }
    for (;;) {
        int bitstream = 0;
        long n;
        uint32_t samples;
        uint32_t frames;
        uint32_t i;
        uint32_t rate;

        n = ov_read(&vf, (char *)raw, (int)sizeof(raw), 0, 2, 1,
                    &bitstream);
        if (n == 0) {
            break;
        }
        if (n < 0) {
            if (n == OV_HOLE) {
                continue;
            }
            failed = 1;
            break;
        }
        n -= n & 1;
        samples = (uint32_t)n / 2u;
        if (samples == 0) {
            continue;
        }
        rate = (uint32_t)info->rate;
        if (info->channels == 2) {
            const int16_t *stereo = (const int16_t *)raw;

            frames = samples / 2u;
            if (frames == 0) {
                continue;
            }
            memcpy(pcm, stereo, (size_t)frames * 4u);
        } else {
            const int16_t *mono = (const int16_t *)raw;

            frames = samples;
            for (i = 0; i < frames; i++) {
                pcm[i * 2] = mono[i];
                pcm[i * 2 + 1] = mono[i];
            }
        }
        if (frames > 0 && sink(user, pcm, frames, rate) != 0) {
            break;
        }
        DelayThread(AUDIO_DECODE_YIELD_US);
        total_frames += frames;
    }
    ov_clear(&vf);

    if (failed) {
        copy_error(error, error_size, "cannot decode OGG audio");
        return -1;
    }
    if (total_frames == 0) {
        copy_error(error, error_size, "cannot decode OGG audio");
        return -1;
    }
    return 0;
}

int audio_decode_stream(FILE *file, const char *path, AudioPcmSink sink,
                        void *user, char *error, size_t error_size)
{
    unsigned char head[12];
    size_t got;

    if (!file || !sink) {
        copy_error(error, error_size, "invalid audio stream");
        return -1;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        copy_error(error, error_size, "cannot seek audio file");
        return -1;
    }
    got = fread(head, 1, sizeof(head), file);
    if (fseek(file, 0, SEEK_SET) != 0) {
        copy_error(error, error_size, "cannot seek audio file");
        return -1;
    }

    if (got >= 4 && memcmp(head, "RIFF", 4) == 0) {
        return decode_wav(file, sink, user, error, error_size);
    }
    if (got >= 4 && memcmp(head, "OggS", 4) == 0) {
        return decode_ogg(file, sink, user, error, error_size);
    }
    if ((got >= 3 && memcmp(head, "ID3", 3) == 0) ||
        (got >= 2 && head[0] == 0xff && (head[1] & 0xe0) == 0xe0)) {
        return decode_mp3(file, sink, user, error, error_size);
    }
    if (has_extension(path, ".mp3")) {
        return decode_mp3(file, sink, user, error, error_size);
    }
    if (has_extension(path, ".ogg")) {
        return decode_ogg(file, sink, user, error, error_size);
    }
    if (has_extension(path, ".wav")) {
        return decode_wav(file, sink, user, error, error_size);
    }
    copy_error(error, error_size, "unsupported audio format");
    return -1;
}
