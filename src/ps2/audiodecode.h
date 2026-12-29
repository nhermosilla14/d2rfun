#ifndef D2R_AUDIODECODE_H
#define D2R_AUDIODECODE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Receives interleaved stereo 16-bit PCM frames at sample_rate. Returns 0 to
 * continue, non-zero to stop decoding. */
typedef int (*AudioPcmSink)(void *user, const int16_t *frames,
                            uint32_t frame_count, uint32_t sample_rate);

/* Sniffs and decodes an MP3, OGG Vorbis or PCM WAV stream from file. The path
 * is used only for an extension fallback when magic bytes are inconclusive.
 * Returns 0 when the whole stream was decoded, -1 on error (error receives a
 * short human-readable message). */
int audio_decode_stream(FILE *file, const char *path, AudioPcmSink sink,
                        void *user, char *error, size_t error_size);

#endif
