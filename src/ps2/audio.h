#ifndef D2R_AUDIO_H
#define D2R_AUDIO_H

/* Initializes audsrv once after the boot stack has loaded LIBSD and audsrv.
 * Returns 0 on success, -1 on failure (see audio_error_string()). */
int audio_init(void);

/* Starts a playback session for the audio file at audio_path and returns
 * immediately: opening the file, sniffing/decoding MP3, OGG Vorbis or PCM WAV
 * (16-bit stereo 44.1/48 kHz), resampling to 48 kHz, configuring audsrv and
 * streaming happen in worker threads. Playback problems after this call are
 * reported asynchronously through audio_has_error(). Returns 0 when the
 * session started, -1 on immediate failure (bad arguments or thread creation
 * failure; see audio_error_string()). */
int audio_start(const char *audio_path);

/* Pauses or resumes the active session: mutes/unmutes audsrv output while
 * preserving the queued PCM and freezing/resuming the song clock. Safe to
 * call before audio_start or after audio_stop. */
void audio_pause(void);
void audio_resume(void);

/* Stops the active session: mutes audsrv, joins the worker threads with
 * bounded waits, closes the file and clears the session state. Safe to call
 * when no song is playing. The last error message is kept for display. */
void audio_stop(void);

/* True from a successful audio_start() until audio_stop(). */
int audio_is_active(void);

/* True once every sample of the payload has been played. */
int audio_is_finished(void);

/* True when the current (or last) session failed to open/validate/stream. */
int audio_has_error(void);

/* Audio-derived song position in seconds: data actually consumed by audsrv
 * minus the initial half-ring of silence and AUDIO_LATENCY_SEC. While audio is
 * flowing the feeder's published position is advanced with the EE timer; while
 * starved, paused or finished the published position is held. The returned
 * value is monotonic within a session (never runs backwards) and may be
 * slightly negative right after start. Returns 0 when no session is active. */
float audio_song_time(void);

/* Length of the active song's PCM payload in seconds; 0 when inactive. */
float audio_duration(void);

const char *audio_error_string(void);

#endif
