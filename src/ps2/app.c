#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <kernel.h>
#include <timer.h>

#include "core/input.h"
#include "core/simfile.h"
#include "ps2/app.h"
#include "ps2/audio.h"
#include "ps2/boot.h"
#include "ps2/settings.h"
#include "ps2/storage.h"

#define MSG_NO_MEDIA_TITLE "No storage found"
#define MSG_NO_MEDIA_DETAIL "Connect a USB drive or MMCE card and restart"
#define MSG_NO_SONGS_TITLE "No songs found"
#define MSG_NO_SONGS_DETAIL "Add StepMania songs under D2R/SONGS on the USB drive or MMCE card"
#define MSG_AUDIO_ERROR_TITLE "Audio error"
#define MSG_SONG_ERROR_TITLE "Song error"
#define MSG_SONG_ERROR_DETAIL "Cannot load song chart"

/* Large buffers stay off the EE stack. */
static char g_sm_text[SIM_MAX_TEXT_SIZE];
static Chart g_charts[SIM_MAX_CHARTS];
static int g_chart_count;
static int g_difficulty_selected;
static Gameplay g_gameplay;
static float g_lane_flash[SIM_LANES];
static uint8_t g_autoplay_flashed[CHART_MAX_NOTES];
static uint8_t g_hold_outcome[SIM_LANES];
static float g_hold_flash[SIM_LANES];
static float g_mine_flash[SIM_LANES];
static uint32_t g_autoplay_held_input;
static uint32_t g_prev_held_input;
static int g_playing_song = -1;
static int g_autoplay;
static int g_gameplay_paused;
static int g_pause_selected;
static int g_countdown_active;
static float g_countdown_remaining;
static uint32_t g_countdown_last_us;
static int g_settings_open;
static int g_settings_selected;
static int g_settings_audio_frozen;
static AppState g_state;
static AppMessage g_message;
static int g_selected;
static int g_pack_selected;

static uint32_t ee_time_us(void)
{
    u64 clocks = GetTimerSystemTime();
    u32 seconds = 0;
    u32 usec = 0;

    TimerBusClock2USec(clocks, &seconds, &usec);
    return seconds * 1000000u + usec;
}

static void advance_countdown(void)
{
    uint32_t now = ee_time_us();
    uint32_t elapsed;

    if (!g_countdown_active) {
        g_countdown_last_us = now;
        return;
    }
    elapsed = now - g_countdown_last_us;
    g_countdown_last_us = now;
    g_countdown_remaining -= (float)elapsed / 1000000.0f;
    if (g_countdown_remaining < 0.0f) {
        g_countdown_remaining = 0.0f;
    }
}

static int load_charts(const SongEntry *song)
{
    char path[STORAGE_FOLDER_LEN + STORAGE_SM_NAME_LEN + 2];
    FILE *file;
    size_t length;
    int written;
    int count = 0;
    SimError error;

    g_chart_count = 0;
    if (song->sm_name[0] == '\0') {
        return 0;
    }
    written = snprintf(path, sizeof(path), "%s/%s", song->folder, song->sm_name);
    if (written < 0 || (size_t)written >= sizeof(path)) {
        return 0;
    }
    file = fopen(path, "rb");
    if (!file) {
        return 0;
    }
    length = fread(g_sm_text, 1, sizeof(g_sm_text), file);
    if (length == sizeof(g_sm_text) && fgetc(file) != EOF) {
        fclose(file);
        return 0;
    }
    fclose(file);
    error = sim_parse_charts(g_sm_text, length, g_charts, SIM_MAX_CHARTS, &count);
    if (error != SIM_OK || count <= 0) {
        return 0;
    }
    g_chart_count = count;
    return 1;
}

static void choose_song(const SongEntry *song)
{
    if (!load_charts(song)) {
        g_state = APP_MESSAGE;
        g_message = APP_MESSAGE_SONG_ERROR;
        return;
    }
    g_playing_song = g_selected;
    g_difficulty_selected = 0;
    g_state = APP_DIFFICULTY;
}

static void reset_hold_feedback(void)
{
    for (int lane = 0; lane < SIM_LANES; lane++) {
        g_hold_outcome[lane] = HOLD_OUTCOME_NONE;
        g_hold_flash[lane] = -1000.0f;
        g_mine_flash[lane] = -1000.0f;
    }
    g_autoplay_held_input = 0;
    g_prev_held_input = 0;
}

static void start_song(const SongEntry *song, Chart *chart)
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
    if (!ok) {
        g_state = APP_MESSAGE;
        g_message = APP_MESSAGE_AUDIO_ERROR;
        return;
    }
    {
        int countdown = settings_countdown_seconds();

        if (countdown > 0) {
            audio_pause();
        }
        gameplay_init(&g_gameplay, chart);
        memset(g_autoplay_flashed, 0, sizeof(g_autoplay_flashed));
        for (int lane = 0; lane < SIM_LANES; lane++) {
            g_lane_flash[lane] = -1000.0f;
        }
        reset_hold_feedback();
        g_gameplay_paused = 0;
        g_pause_selected = 0;
        g_countdown_active = countdown > 0;
        g_countdown_remaining = (float)countdown;
        g_countdown_last_us = countdown > 0 ? ee_time_us() : 0;
    }
    g_playing_song = g_selected;
    g_state = APP_GAMEPLAY;
}

static void scan_available_storage(void)
{
    const char *roots[STORAGE_SOURCE_COUNT];
    int count = 0;

    if (boot_usb_mounted()) {
        roots[count++] = storage_source_root(STORAGE_SOURCE_USB);
    }
    if (boot_mmce_slot_mounted(0)) {
        roots[count++] = storage_source_root(STORAGE_SOURCE_MMCE0);
    }
    if (boot_mmce_slot_mounted(1)) {
        roots[count++] = storage_source_root(STORAGE_SOURCE_MMCE1);
    }
    storage_scan_roots(roots, count);
}

void app_init(void)
{
    settings_init();
    scan_available_storage();
    g_selected = 0;
    g_pack_selected = 0;
    g_message = APP_MESSAGE_NONE;
    g_playing_song = -1;
    g_autoplay = 0;
    g_chart_count = 0;
    g_difficulty_selected = 0;
    g_gameplay_paused = 0;
    g_pause_selected = 0;
    g_countdown_active = 0;
    g_countdown_remaining = 0.0f;
    g_countdown_last_us = 0;
    g_settings_open = 0;
    g_settings_selected = 0;
    g_settings_audio_frozen = 0;
    reset_hold_feedback();

    if (!boot_usb_mounted() && !boot_mmce_mounted()) {
        g_state = APP_MESSAGE;
        g_message = APP_MESSAGE_NO_MEDIA;
    } else if (storage_count() == 0) {
        g_state = APP_MESSAGE;
        g_message = APP_MESSAGE_NO_SONGS;
    } else {
        g_state = APP_PACKS;
    }
}

void app_set_autoplay(int enabled)
{
    g_autoplay = enabled != 0;
}

int app_autoplay(void)
{
    return g_autoplay;
}

int app_gameplay_paused(void)
{
    return g_gameplay_paused;
}

int app_pause_selected(void)
{
    return g_pause_selected;
}

float app_countdown_remaining(void)
{
    return g_countdown_active ? g_countdown_remaining : 0.0f;
}

int app_settings_open(void)
{
    return g_settings_open;
}

int app_settings_selected(void)
{
    return g_settings_selected;
}

static void open_settings(void)
{
    if (g_state == APP_GAMEPLAY && !g_gameplay_paused) {
        if (g_countdown_active) {
            advance_countdown();
        }
        audio_pause();
        g_settings_audio_frozen = 1;
    } else {
        g_settings_audio_frozen = 0;
    }
    g_settings_open = 1;
    g_settings_selected = 0;
}

static void close_settings(void)
{
    g_settings_open = 0;
    if (g_state == APP_GAMEPLAY && g_settings_audio_frozen) {
        if (g_countdown_active) {
            g_countdown_last_us = ee_time_us();
        } else {
            audio_resume();
        }
        g_settings_audio_frozen = 0;
    }
}

static void update_settings(uint32_t pressed)
{
    int count = settings_count();

    if (pressed & INPUT_BACK) {
        close_settings();
        return;
    }
    if (pressed & INPUT_UP) {
        if (g_settings_selected > 0) {
            g_settings_selected--;
        }
    }
    if (pressed & INPUT_DOWN) {
        if (g_settings_selected + 1 < count) {
            g_settings_selected++;
        }
    }
    if (pressed & INPUT_LEFT) {
        settings_adjust(g_settings_selected, -1);
    }
    if (pressed & INPUT_RIGHT) {
        settings_adjust(g_settings_selected, 1);
    }
}

static void pause_gameplay(void)
{
    if (g_countdown_active) {
        advance_countdown();
    }
    audio_pause();
    g_gameplay_paused = 1;
    g_pause_selected = 0;
}

static void resume_gameplay(void)
{
    if (g_countdown_active) {
        g_countdown_last_us = ee_time_us();
    } else {
        audio_resume();
    }
    g_gameplay_paused = 0;
}

static void exit_to_song_list(void)
{
    audio_stop();
    g_gameplay_paused = 0;
    g_pause_selected = 0;
    g_countdown_active = 0;
    g_countdown_remaining = 0.0f;
    reset_hold_feedback();
    g_state = APP_SONG_LIST;
}

static void restart_current_song(void)
{
    const SongEntry *song = storage_song(g_playing_song);
    Chart *chart = app_chart();

    g_gameplay_paused = 0;
    g_pause_selected = 0;
    reset_hold_feedback();
    audio_stop();
    if (song && chart) {
        start_song(song, chart);
    } else {
        g_state = APP_SONG_LIST;
    }
}

static void update_pause_menu(uint32_t pressed)
{
    if (pressed & INPUT_BACK) {
        resume_gameplay();
        return;
    }
    if (pressed & INPUT_CONFIRM) {
        if (g_pause_selected == 0) {
            resume_gameplay();
        } else if (g_pause_selected == 1) {
            restart_current_song();
        } else {
            exit_to_song_list();
        }
        return;
    }
    if (pressed & INPUT_UP) {
        if (g_pause_selected > 0) {
            g_pause_selected--;
        }
    }
    if (pressed & INPUT_DOWN) {
        if (g_pause_selected < 2) {
            g_pause_selected++;
        }
    }
}

/* Autoplay judges notes directly, so detect newly judged non-Miss notes to
 * give their lanes the same receptor hit flash as manual presses/releases. */
static void record_autoplay_hits(const Chart *chart, float now)
{
    for (int i = 0; i < chart->note_count; i++) {
        const Note *note = &chart->notes[i];

        if (g_autoplay_flashed[i] || note->lane >= SIM_LANES) {
            continue;
        }
        if (note->state < (uint8_t)(JUDGE_MARVELOUS + 1) ||
            note->state > (uint8_t)(JUDGE_BOO + 1)) {
            continue;
        }
        g_autoplay_flashed[i] = 1;
        g_lane_flash[note->lane] = now;
    }
}

static void update_gameplay(uint32_t pressed, uint32_t held, uint32_t released)
{
    static const uint32_t lane_bits[SIM_LANES] = {
        INPUT_LEFT, INPUT_DOWN, INPUT_UP, INPUT_RIGHT
    };
    JudgementEvent events[8];
    HoldEvent hold_events[8];
    MineEvent mine_events[8];
    Chart *chart = app_chart();
    uint8_t lane_mask = 0;
    float now;
    int lane;

    if (!chart) {
        audio_stop();
        g_state = APP_SONG_LIST;
        return;
    }
    if (audio_has_error()) {
        audio_stop();
        g_countdown_active = 0;
        g_countdown_remaining = 0.0f;
        g_state = APP_MESSAGE;
        g_message = APP_MESSAGE_AUDIO_ERROR;
        return;
    }
    if (g_countdown_active) {
        advance_countdown();
        if (g_countdown_remaining > 0.0f) {
            if (pressed & INPUT_START) {
                pause_gameplay();
            }
            return;
        }
        g_countdown_active = 0;
        g_countdown_remaining = 0.0f;
        audio_resume();
        return;
    }
    for (lane = 0; lane < SIM_LANES; lane++) {
        if (held & lane_bits[lane]) {
            lane_mask |= (uint8_t)(1u << lane);
        }
    }
    now = audio_song_time();
    if (g_autoplay) {
        uint8_t autoplay_lanes = 0;
        uint32_t autoplay_input = 0;

        gameplay_autoplay(&g_gameplay, chart, now, &autoplay_lanes);
        record_autoplay_hits(chart, now);
        for (lane = 0; lane < SIM_LANES; lane++) {
            if (autoplay_lanes & (uint8_t)(1u << lane)) {
                lane_mask |= (uint8_t)(1u << lane);
                autoplay_input |= lane_bits[lane];
            }
        }
        g_autoplay_held_input = autoplay_input;
    } else {
        g_autoplay_held_input = 0;
    }
    for (lane = 0; lane < SIM_LANES; lane++) {
        if (pressed & lane_bits[lane]) {
            int judgement = gameplay_press(&g_gameplay, chart, lane, now);

            if (judgement == GAMEPLAY_MINE_HIT_RESULT) {
                g_mine_flash[lane] = now;
            } else if (judgement >= 0 && judgement != JUDGE_MISS) {
                g_lane_flash[lane] = now;
            }
        }
    }
    for (lane = 0; lane < SIM_LANES; lane++) {
        if (released & lane_bits[lane]) {
            int judgement = gameplay_release(&g_gameplay, chart, lane, now);
            if (judgement >= 0 && judgement != JUDGE_MISS) {
                g_lane_flash[lane] = now;
            }
        }
    }
    for (;;) {
        int count = gameplay_advance(&g_gameplay, chart, now, events, 8);
        if (count <= 0) {
            break;
        }
        for (int i = 0; i < count; i++) {
            if (events[i].judgement != JUDGE_MISS) {
                g_lane_flash[events[i].lane] = events[i].judgement_time;
            }
        }
    }
    {
        int hold_count = gameplay_update_holds(&g_gameplay, chart, now,
                                               lane_mask, hold_events, 8);

        for (int i = 0; i < hold_count; i++) {
            uint8_t lane_index = hold_events[i].lane;

            if (lane_index < SIM_LANES) {
                g_hold_outcome[lane_index] = hold_events[i].outcome;
                g_hold_flash[lane_index] = hold_events[i].time;
            }
        }
    }
    {
        int mine_count = gameplay_update_mines(&g_gameplay, chart, now,
                                               lane_mask, mine_events, 8);

        for (int i = 0; i < mine_count; i++) {
            uint8_t lane_index = mine_events[i].lane;

            if (lane_index < SIM_LANES &&
                mine_events[i].outcome == MINE_OUTCOME_HIT) {
                g_mine_flash[lane_index] = mine_events[i].time;
            }
        }
    }
    if (gameplay_failed(&g_gameplay)) {
        audio_stop();
        g_state = APP_FAILED;
    } else if (pressed & INPUT_START) {
        pause_gameplay();
    } else if (gameplay_check_finished(&g_gameplay, chart, now,
                                       audio_is_finished())) {
        audio_stop();
        g_state = APP_RESULTS;
    }
}

void app_update(uint32_t pressed, uint32_t held)
{
    uint32_t released = g_prev_held_input & ~held;

    g_prev_held_input = held;
    if (pressed & INPUT_SELECT) {
        if (g_settings_open) {
            close_settings();
        } else {
            open_settings();
        }
        return;
    }
    if (g_settings_open) {
        update_settings(pressed);
        return;
    }

    switch (g_state) {
    case APP_PACKS:
        if (pressed & INPUT_CONFIRM) {
            int filter = g_pack_selected == 0
                             ? -1
                             : g_pack_selected - 1;

            if (storage_select_pack(filter)) {
                g_selected = 0;
                g_state = APP_SONG_LIST;
            }
        } else if (pressed & INPUT_UP) {
            if (g_pack_selected > 0) {
                g_pack_selected--;
            }
        } else if (pressed & INPUT_DOWN) {
            if (g_pack_selected < storage_pack_count()) {
                g_pack_selected++;
            }
        }
        break;
    case APP_SONG_LIST:
        if (pressed & INPUT_CONFIRM) {
            const SongEntry *song = storage_song(g_selected);
            if (song) {
                choose_song(song);
            }
        } else if (pressed & INPUT_BACK) {
            g_state = APP_PACKS;
            g_selected = 0;
        } else {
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
        }
        break;
    case APP_DIFFICULTY:
        if (pressed & INPUT_CONFIRM) {
            const SongEntry *song = storage_song(g_playing_song);
            if (song && g_difficulty_selected >= 0 &&
                g_difficulty_selected < g_chart_count) {
                start_song(song, &g_charts[g_difficulty_selected]);
            }
        } else if (pressed & INPUT_BACK) {
            g_state = APP_SONG_LIST;
        } else {
            if (pressed & INPUT_UP) {
                if (g_difficulty_selected > 0) {
                    g_difficulty_selected--;
                }
            }
            if (pressed & INPUT_DOWN) {
                if (g_difficulty_selected + 1 < g_chart_count) {
                    g_difficulty_selected++;
                }
            }
        }
        break;
    case APP_GAMEPLAY:
        if (g_gameplay_paused) {
            update_pause_menu(pressed);
        } else {
            update_gameplay(pressed, held, released);
        }
        break;
    case APP_RESULTS:
    case APP_FAILED:
        if (pressed & (INPUT_CONFIRM | INPUT_BACK)) {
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

int app_pack_selected(void)
{
    return g_pack_selected;
}

const char *app_current_pack_title(void)
{
    const char *name;

    if (g_pack_selected <= 0) {
        return "All songs";
    }
    name = storage_pack_name(g_pack_selected - 1);
    return name ? name : "All songs";
}

const SongEntry *app_current_song(void)
{
    if (g_state != APP_DIFFICULTY && g_state != APP_GAMEPLAY &&
        g_state != APP_RESULTS && g_state != APP_FAILED) {
        return NULL;
    }
    return storage_song(g_playing_song);
}

const char *app_current_title(void)
{
    const SongEntry *song = app_current_song();
    return song ? song->title : "";
}

const Gameplay *app_gameplay(void)
{
    return &g_gameplay;
}

int app_difficulty_selected(void)
{
    return g_difficulty_selected;
}

int app_chart_count(void)
{
    return g_chart_count;
}

Chart *app_charts(void)
{
    return g_charts;
}

Chart *app_chart(void)
{
    if (g_chart_count <= 0) {
        return NULL;
    }
    if (g_difficulty_selected < 0 || g_difficulty_selected >= g_chart_count) {
        return &g_charts[0];
    }
    return &g_charts[g_difficulty_selected];
}

const float *app_lane_flash(void)
{
    return g_lane_flash;
}

const uint8_t *app_hold_outcome(void)
{
    return g_hold_outcome;
}

const float *app_hold_flash(void)
{
    return g_hold_flash;
}

const float *app_mine_flash(void)
{
    return g_mine_flash;
}

uint32_t app_autoplay_held(void)
{
    return g_autoplay_held_input;
}

AppMessage app_message(void)
{
    return g_message;
}

const char *app_message_reason(void)
{
    switch (g_message) {
    case APP_MESSAGE_NO_MEDIA:
        return "no_media";
    case APP_MESSAGE_NO_SONGS:
        return "no_songs";
    case APP_MESSAGE_AUDIO_ERROR:
        return "audio_error";
    case APP_MESSAGE_SONG_ERROR:
        return "song_error";
    case APP_MESSAGE_NONE:
    default:
        return "";
    }
}

const char *app_message_title(void)
{
    switch (g_message) {
    case APP_MESSAGE_NO_MEDIA:
        return MSG_NO_MEDIA_TITLE;
    case APP_MESSAGE_NO_SONGS:
        return MSG_NO_SONGS_TITLE;
    case APP_MESSAGE_AUDIO_ERROR:
        return MSG_AUDIO_ERROR_TITLE;
    case APP_MESSAGE_SONG_ERROR:
        return MSG_SONG_ERROR_TITLE;
    case APP_MESSAGE_NONE:
    default:
        return "";
    }
}

const char *app_message_detail(void)
{
    switch (g_message) {
    case APP_MESSAGE_NO_MEDIA:
        return MSG_NO_MEDIA_DETAIL;
    case APP_MESSAGE_NO_SONGS:
        return MSG_NO_SONGS_DETAIL;
    case APP_MESSAGE_AUDIO_ERROR:
        return audio_error_string();
    case APP_MESSAGE_SONG_ERROR:
        return MSG_SONG_ERROR_DETAIL;
    case APP_MESSAGE_NONE:
    default:
        return "";
    }
}
