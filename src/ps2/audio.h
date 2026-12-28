#ifndef D2R_AUDIO_H
#define D2R_AUDIO_H

/* Initializes audsrv once after the boot stack has loaded LIBSD and audsrv.
 * Returns 0 on success, -1 on failure (see audio_error_string()). */
int audio_init(void);

/* Stops any active song, validates and opens the WAV at wav_path, configures
 * the 44100 Hz 16-bit stereo stream and starts streaming it from a thread.
 * Returns 0 on success, -1 on failure (see audio_error_string()). */
int audio_start(const char *wav_path);

/* Stops the active song, joins its thread and releases the file. Safe to call
 * when no song is playing. */
void audio_stop(void);

int audio_is_active(void);
int audio_is_finished(void);

/* Audio-derived song position in seconds; 0 when no song is active. May be
 * slightly negative right after start. */
float audio_song_time(void);

/* Length of the active song's PCM payload in seconds; 0 when inactive. */
float audio_duration(void);

const char *audio_error_string(void);

#endif
