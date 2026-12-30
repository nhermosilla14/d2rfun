#ifndef D2R_APP_H
#define D2R_APP_H

#include <stdint.h>

#include "core/gameplay.h"
#include "ps2/storage.h"

typedef enum {
    APP_PACKS = 0,
    APP_SONG_LIST,
    APP_DIFFICULTY,
    APP_GAMEPLAY,
    APP_RESULTS,
    APP_FAILED,
    APP_MESSAGE
} AppState;

typedef enum {
    APP_MESSAGE_NONE = 0,
    APP_MESSAGE_NO_MEDIA,
    APP_MESSAGE_NO_SONGS,
    APP_MESSAGE_AUDIO_ERROR,
    APP_MESSAGE_SONG_ERROR
} AppMessage;

/* Scans available storage roots and selects the initial screen. */
void app_init(void);

/* Advances the state machine. pressed carries fresh semantic presses, held
 * carries currently held bits; menus act only on fresh presses. */
void app_update(uint32_t pressed, uint32_t held);

/* Enables or disables test-mode autoplay for gameplay. Off by default and
 * kept across song starts until changed. */
void app_set_autoplay(int enabled);
int app_autoplay(void);

/* Pause menu state during APP_GAMEPLAY (options: 0 resume, 1 restart,
 * 2 exit to song list). */
int app_gameplay_paused(void);
int app_pause_selected(void);

/* Seconds left in the pre-song countdown (0 when normal gameplay has
 * started). During the countdown audio stays paused, arrows scroll in using
 * negative song time, and notes are not judged. */
float app_countdown_remaining(void);

/* Settings overlay state, shown over any screen when Select is pressed. */
int app_settings_open(void);
int app_settings_selected(void);

AppState app_state(void);
int app_selected(void);
int app_pack_selected(void);
const char *app_current_pack_title(void);

/* Difficulty selection state for the song picked on the song list. */
int app_difficulty_selected(void);
int app_chart_count(void);
Chart *app_charts(void);
const SongEntry *app_current_song(void);
const char *app_current_title(void);

/* Song data of the gameplay or results session. */
const Gameplay *app_gameplay(void);
Chart *app_chart(void);
const float *app_lane_flash(void);

AppMessage app_message(void);
const char *app_message_reason(void);
const char *app_message_title(void);
const char *app_message_detail(void);

#endif
