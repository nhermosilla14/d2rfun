#include <stddef.h>
#include <stdio.h>

#include "core/input.h"
#include "ps2/app.h"
#include "ps2/audio.h"
#include "ps2/boot.h"
#include "ps2/storage.h"

#define MSG_NO_USB_TITLE "No USB drive"
#define MSG_NO_USB_DETAIL "Connect a USB drive with songs and restart"
#define MSG_NO_SONGS_TITLE "No songs found"
#define MSG_NO_SONGS_DETAIL "Convert songs with tools/convert_song.py"
#define MSG_AUDIO_ERROR_TITLE "Audio error"

static AppState g_state;
static AppMessage g_message;
static int g_selected;

static void start_song(const SongEntry *song)
{
    char path[STORAGE_FOLDER_LEN + SIM_MUSIC_NAME_LEN + 2];
    int ok = 0;

    if (song->music[0] != '\0') {
        int written = snprintf(path, sizeof(path), "%s/%s", song->folder,
                               song->music);
        if (written >= 0 && (size_t)written < sizeof(path)) {
            ok = audio_start(path) == 0;
        } else {
            audio_start(NULL);
        }
    } else {
        audio_start(NULL);
    }
    if (ok) {
        g_state = APP_GAMEPLAY;
    } else {
        g_state = APP_MESSAGE;
        g_message = APP_MESSAGE_AUDIO_ERROR;
    }
}

void app_init(void)
{
    storage_scan();
    g_selected = 0;
    g_message = APP_MESSAGE_NONE;

    if (!boot_usb_mounted()) {
        g_state = APP_MESSAGE;
        g_message = APP_MESSAGE_NO_USB;
    } else if (storage_count() == 0) {
        g_state = APP_MESSAGE;
        g_message = APP_MESSAGE_NO_SONGS;
    } else {
        g_state = APP_SONG_LIST;
    }
}

void app_update(uint32_t pressed, uint32_t held)
{
    (void)held;

    switch (g_state) {
    case APP_SONG_LIST:
        if (pressed & INPUT_UP) {
            if (g_selected > 0) {
                g_selected--;
            }
        }
        if (pressed & INPUT_DOWN) {
            if (g_selected + 1 < storage_count()) {
                g_selected++;
            }
        }
        if (pressed & INPUT_CONFIRM) {
            const SongEntry *song = storage_song(g_selected);
            if (song) {
                start_song(song);
            }
        }
        break;
    case APP_GAMEPLAY:
        if (pressed & (INPUT_BACK | INPUT_START)) {
            audio_stop();
            g_state = APP_SONG_LIST;
        }
        break;
    case APP_MESSAGE:
        if ((pressed & (INPUT_CONFIRM | INPUT_BACK)) && storage_count() > 0) {
            g_message = APP_MESSAGE_NONE;
            g_state = APP_SONG_LIST;
        }
        break;
    }
}

AppState app_state(void)
{
    return g_state;
}

int app_selected(void)
{
    return g_selected;
}

const SongEntry *app_current_song(void)
{
    if (g_state != APP_GAMEPLAY) {
        return NULL;
    }
    return storage_song(g_selected);
}

const char *app_current_title(void)
{
    const SongEntry *song = app_current_song();
    return song ? song->title : "";
}

AppMessage app_message(void)
{
    return g_message;
}

const char *app_message_reason(void)
{
    switch (g_message) {
    case APP_MESSAGE_NO_USB:
        return "no_usb";
    case APP_MESSAGE_NO_SONGS:
        return "no_songs";
    case APP_MESSAGE_AUDIO_ERROR:
        return "audio_error";
    case APP_MESSAGE_NONE:
    default:
        return "";
    }
}

const char *app_message_title(void)
{
    switch (g_message) {
    case APP_MESSAGE_NO_USB:
        return MSG_NO_USB_TITLE;
    case APP_MESSAGE_NO_SONGS:
        return MSG_NO_SONGS_TITLE;
    case APP_MESSAGE_AUDIO_ERROR:
        return MSG_AUDIO_ERROR_TITLE;
    case APP_MESSAGE_NONE:
    default:
        return "";
    }
}

const char *app_message_detail(void)
{
    switch (g_message) {
    case APP_MESSAGE_NO_USB:
        return MSG_NO_USB_DETAIL;
    case APP_MESSAGE_NO_SONGS:
        return MSG_NO_SONGS_DETAIL;
    case APP_MESSAGE_AUDIO_ERROR:
        return audio_error_string();
    case APP_MESSAGE_NONE:
    default:
        return "";
    }
}
