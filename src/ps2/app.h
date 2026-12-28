#ifndef D2R_APP_H
#define D2R_APP_H

#include <stdint.h>

#include "ps2/storage.h"

typedef enum {
    APP_SONG_LIST = 0,
    APP_GAMEPLAY,
    APP_MESSAGE
} AppState;

typedef enum {
    APP_MESSAGE_NONE = 0,
    APP_MESSAGE_NO_USB,
    APP_MESSAGE_NO_SONGS,
    APP_MESSAGE_AUDIO_ERROR
} AppMessage;

/* Scans storage and selects the initial screen from the boot/USB state. */
void app_init(void);

/* Advances the state machine. pressed carries fresh semantic presses, held
 * carries currently held bits; menus act only on fresh presses. */
void app_update(uint32_t pressed, uint32_t held);

AppState app_state(void);
int app_selected(void);
const SongEntry *app_current_song(void);
const char *app_current_title(void);

AppMessage app_message(void);
const char *app_message_reason(void);
const char *app_message_title(void);
const char *app_message_detail(void);

#endif
