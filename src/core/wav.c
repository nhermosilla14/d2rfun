#include <string.h>

#include "core/wav.h"

#define WAV_HEADER_SIZE 12
#define WAV_CHUNK_HEADER_SIZE 8
#define WAV_FMT_MIN_SIZE 16

static uint16_t read_u16_le(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int fmt_supported(const uint8_t *fmt, uint32_t size)
{
    uint16_t format_tag;
    uint16_t channels;
    uint32_t sample_rate;
    uint16_t bits;

    if (size < WAV_FMT_MIN_SIZE) {
        return 0;
    }
    format_tag = read_u16_le(fmt);
    channels = read_u16_le(fmt + 2);
    sample_rate = read_u32_le(fmt + 4);
    bits = read_u16_le(fmt + 14);
    return format_tag == 1 && channels == 2 &&
           (sample_rate == 44100 || sample_rate == 48000) && bits == 16;
}

/* Checks that a chunk payload of size bytes and its optional pad byte lie
 * within remaining bytes, and yields the padded span to advance past it. */
static int chunk_span(size_t remaining, uint32_t size, size_t *out_span)
{
    size_t span = (size_t)size;

    if (span > remaining) {
        return 0;
    }
    if ((size & 1u) != 0) {
        if (span >= remaining) {
            return 0;
        }
        span++;
    }
    *out_span = span;
    return 1;
}

WavError wav_parse(const uint8_t *buf, size_t len, WavInfo *out)
{
    size_t offset;
    int have_fmt = 0;
    int have_data = 0;
    WavInfo info;

    if (buf == NULL || out == NULL) {
        return WAV_ERR_FORMAT;
    }
    if (len < 4) {
        if (len > 0 && memcmp(buf, "RIFF", len) != 0) {
            return WAV_ERR_FORMAT;
        }
        return WAV_ERR_TRUNCATED;
    }
    if (memcmp(buf, "RIFF", 4) != 0) {
        return WAV_ERR_FORMAT;
    }
    if (len < WAV_HEADER_SIZE) {
        if (len > 8 && memcmp(buf + 8, "WAVE", len - 8) != 0) {
            return WAV_ERR_FORMAT;
        }
        return WAV_ERR_TRUNCATED;
    }
    if (memcmp(buf + 8, "WAVE", 4) != 0) {
        return WAV_ERR_FORMAT;
    }

    memset(&info, 0, sizeof(info));
    offset = WAV_HEADER_SIZE;
    while (offset < len) {
        uint32_t chunk_size;
        size_t payload;
        size_t remaining;
        size_t span;

        if (len - offset < WAV_CHUNK_HEADER_SIZE) {
            return WAV_ERR_TRUNCATED;
        }
        chunk_size = read_u32_le(buf + offset + 4);
        payload = offset + WAV_CHUNK_HEADER_SIZE;
        remaining = len - payload;

        if (memcmp(buf + offset, "fmt ", 4) == 0) {
            if (chunk_size < WAV_FMT_MIN_SIZE) {
                return WAV_ERR_FORMAT;
            }
            if ((size_t)chunk_size > remaining) {
                return WAV_ERR_TRUNCATED;
            }
            if (!fmt_supported(buf + payload, chunk_size)) {
                return WAV_ERR_UNSUPPORTED;
            }
            info.sample_rate = read_u32_le(buf + payload + 4);
            have_fmt = 1;
            if (have_data) {
                *out = info;
                return WAV_OK;
            }
            if (!chunk_span(remaining, chunk_size, &span)) {
                return WAV_ERR_TRUNCATED;
            }
            offset = payload + span;
        } else if (memcmp(buf + offset, "data", 4) == 0) {
            if (chunk_size == 0) {
                return WAV_ERR_FORMAT;
            }
            if (!have_data) {
                info.data_offset = (uint32_t)payload;
                info.data_bytes = chunk_size;
                have_data = 1;
            }
            if (have_fmt) {
                *out = info;
                return WAV_OK;
            }
            if (!chunk_span(remaining, chunk_size, &span)) {
                return WAV_ERR_TRUNCATED;
            }
            offset = payload + span;
        } else {
            if (!chunk_span(remaining, chunk_size, &span)) {
                return WAV_ERR_TRUNCATED;
            }
            offset = payload + span;
        }
    }
    return WAV_ERR_FORMAT;
}
