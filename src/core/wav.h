#ifndef D2R_WAV_H
#define D2R_WAV_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    WAV_OK = 0,
    WAV_ERR_FORMAT,
    WAV_ERR_UNSUPPORTED,
    WAV_ERR_TRUNCATED
} WavError;

typedef struct {
    uint32_t data_offset;
    uint32_t data_bytes;
    uint32_t sample_rate;
} WavInfo;

/* Validates a RIFF/WAVE header from a buffer that may hold only a prefix of
 * the file.
 *
 * The file must hold PCM (format tag 1), 2 channels, 44100 or 48000 Hz, 16-bit
 * samples with a non-empty data chunk. Unknown chunks are skipped and odd-sized chunk
 * payloads are followed by one padding byte. The RIFF/WAVE header, the fmt
 * chunk payload and both chunk headers must lie inside buf[0..len); the data
 * payload may extend past len and is described by data_bytes.
 *
 * Error mapping:
 * - WAV_ERR_FORMAT: NULL buf or out, not a RIFF/WAVE file, malformed chunk
 *   layout, a fmt chunk shorter than 16 bytes, a missing fmt or data chunk,
 *   or a zero-length data chunk.
 * - WAV_ERR_TRUNCATED: the buffer ends before the RIFF/WAVE header, a chunk
 *   header, a fmt chunk payload, or an unknown/data chunk payload that must
 *   be skipped to find the remaining chunk.
 * - WAV_ERR_UNSUPPORTED: a fmt chunk is present but its format tag, channel
 *   count, sample rate or sample size is not supported.
 *
 * The first error encountered wins. On WAV_OK *out receives the PCM payload
 * offset, byte length and sample rate; on error *out is left untouched. */
WavError wav_parse(const uint8_t *buf, size_t len, WavInfo *out);

#endif
