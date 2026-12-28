#include <stddef.h>

#include "core/input.h"
#include "ps2/app.h"
#include "ps2/boot.h"
#include "ps2/storage.h"

#define MSG_NO_USB_TITLE "No USB drive"
#define MSG_NO_USB_DETAIL "Connect a USB drive with songs and restart"
#define MSG_NO_SONGS_TITLE "No songs found"
#define MSG_NO_SONGS_DETAIL "Convert songs with tools/convert_song.py"

static AppState g_state;
static AppMessage g_message;
static int g_selected;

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
                g_state = APP_GAMEPLAY;
            }
        }
        break;
    case APP_GAMEPLAY:
        if (pressed & (INPUT_BACK | INPUT_START)) {
            g_state = APP_SONG_LIST;
        }
        break;
    case APP_MESSAGE:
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
    case APP_MESSAGE_NONE:
    default:
        return "";
    }
}
