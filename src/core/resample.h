#ifndef D2R_RESAMPLE_H
#define D2R_RESAMPLE_H

#include <stdint.h>

#define PCM_RESAMPLER_CAPACITY 4096

/* Streaming stereo 16-bit PCM resampler. Audio is pushed in chunks, pulled
 * in chunks, and finished once at end of input; output rate is fixed at init.
 * Interpolation is cubic Hermite with clamped edge samples. */
typedef struct {
    uint32_t src_rate;
    uint32_t dst_rate;
    float step;
    float pos;
    uint32_t count;
    uint32_t total_in;
    uint32_t total_out;
    int finished;
    int passthrough;
    int16_t frames[PCM_RESAMPLER_CAPACITY][2];
} PcmResampler;

/* Returns 0 on success, -1 for a zero sample rate. */
int pcm_resampler_init(PcmResampler *r, uint32_t src_rate, uint32_t dst_rate);

/* Appends frames of interleaved stereo samples. Returns 0 on success, -1 if
 * the internal FIFO is full or the resampler was already finished. */
int pcm_resampler_push(PcmResampler *r, const int16_t *interleaved,
                       uint32_t frames);

/* Produces up to max_frames output frames into interleaved stereo out and
 * returns the number written. */
uint32_t pcm_resampler_pull(PcmResampler *r, int16_t *out, uint32_t max_frames);

/* Marks end of input and queues the tail needed to flush the last samples.
 * Call pull() afterwards until it returns 0. */
void pcm_resampler_finish(PcmResampler *r);

#endif
