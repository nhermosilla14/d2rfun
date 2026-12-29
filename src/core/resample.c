#include <stddef.h>
#include <string.h>

#include "core/resample.h"


int pcm_resampler_init(PcmResampler *r, uint32_t src_rate, uint32_t dst_rate)
{
    if (!r || src_rate == 0 || dst_rate == 0) {
        return -1;
    }
    memset(r, 0, sizeof(*r));
    r->src_rate = src_rate;
    r->dst_rate = dst_rate;
    r->passthrough = src_rate == dst_rate;
    r->step = r->passthrough ? 1.0f : (float)src_rate / (float)dst_rate;
    return 0;
}

int pcm_resampler_push(PcmResampler *r, const int16_t *interleaved,
                       uint32_t frames)
{
    uint32_t i;

    if (!r || (!interleaved && frames > 0) || r->finished) {
        return -1;
    }
    if (frames > PCM_RESAMPLER_CAPACITY - r->count) {
        return -1;
    }
    for (i = 0; i < frames; i++) {
        r->frames[r->count + i][0] = interleaved[i * 2];
        r->frames[r->count + i][1] = interleaved[i * 2 + 1];
    }
    r->count += frames;
    r->total_in += frames;
    return 0;
}

static int16_t clamp_sample(float value)
{
    int v = (int)(value + (value >= 0.0f ? 0.5f : -0.5f));

    if (v > 32767) {
        return 32767;
    }
    if (v < -32768) {
        return -32768;
    }
    return (int16_t)v;
}

static int16_t interpolate_channel(const PcmResampler *r, uint32_t index,
                                   int channel, float t)
{
    uint32_t i0 = index == 0 ? 0 : index - 1;
    float y0 = (float)r->frames[i0][channel];
    float y1 = (float)r->frames[index][channel];
    float y2 = (float)r->frames[index + 1][channel];
    float y3 = (float)r->frames[index + 2][channel];
    float a = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3;
    float b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    float c = -0.5f * y0 + 0.5f * y2;
    float value = ((a * t + b) * t + c) * t + y1;

    return clamp_sample(value);
}

uint32_t pcm_resampler_pull(PcmResampler *r, int16_t *out, uint32_t max_frames)
{
    uint32_t produced = 0;

    if (!r || !out || max_frames == 0 || r->count == 0) {
        return 0;
    }
    if (r->passthrough) {
        uint32_t n = r->count < max_frames ? r->count : max_frames;

        for (uint32_t i = 0; i < n; i++) {
            out[i * 2] = r->frames[i][0];
            out[i * 2 + 1] = r->frames[i][1];
        }
        if (n < r->count) {
            memmove(r->frames, r->frames + n,
                    (size_t)(r->count - n) * sizeof(r->frames[0]));
        }
        r->count -= n;
        return n;
    }
    while (produced < max_frames) {
        uint32_t index = (uint32_t)r->pos;
        float frac;

        if ((uint64_t)r->total_out * r->src_rate >=
            (uint64_t)r->total_in * r->dst_rate) {
            break;
        }
        if (index + 2 >= r->count) {
            break;
        }
        frac = r->pos - (float)index;
        out[produced * 2] = interpolate_channel(r, index, 0, frac);
        out[produced * 2 + 1] = interpolate_channel(r, index, 1, frac);
        produced++;
        r->total_out++;
        r->pos += r->step;
    }
    if (r->count > 0 && r->pos >= 1.0f) {
        uint32_t discard = (uint32_t)r->pos - 1u;

        if (discard > r->count) {
            discard = r->count;
        }
        if (discard > 0) {
            if (discard < r->count) {
                memmove(r->frames, r->frames + discard,
                        (size_t)(r->count - discard) * sizeof(r->frames[0]));
            }
            r->count -= discard;
            r->pos -= (float)discard;
        }
    }
    return produced;
}

void pcm_resampler_finish(PcmResampler *r)
{
    if (!r || r->finished) {
        return;
    }
    r->finished = 1;
    if (r->passthrough || r->count == 0) {
        return;
    }
    /* Two copies of the last frame let cubic interpolation produce the final
     * original samples without reading past the FIFO. */
    if (r->count + 2 > PCM_RESAMPLER_CAPACITY) {
        return;
    }
    r->frames[r->count][0] = r->frames[r->count - 1][0];
    r->frames[r->count][1] = r->frames[r->count - 1][1];
    r->frames[r->count + 1][0] = r->frames[r->count - 1][0];
    r->frames[r->count + 1][1] = r->frames[r->count - 1][1];
    r->count += 2;
}
