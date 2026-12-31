#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <tamtypes.h>

#include "core/gameplay.h"
#include "core/input.h"
#include "ps2/app.h"
#include "ps2/audio.h"
#include "ps2/boot.h"
#include "ps2/input.h"
#include "ps2/settings.h"
#include "ps2/storage.h"
#include "ps2/testmode.h"

/* Read by the PCSX2 harness over PINE; keep both symbols non-static. */
volatile u32 g_test_done;
char g_test_result[2048];

#define TEST_TEXT_PATH "mass:/D2R/TEST.TXT"
#define TEST_RESULT_PATH "mass:/D2R/RESULT.TXT"
#define TEST_SCENARIO_LENGTH 64
#define TEST_TIMEOUT_FRAMES 900
#define TEST_DELAY_FRAMES 2
#define TEST_AUDIO_CLOCK_TARGET 1.0f
#define TEST_AUDIO_CLOCK_FRAMES 600
#define TEST_PLAY_TIMEOUT_FRAMES 3600

enum test_state {
    TEST_STATE_OFF = 0,
    TEST_STATE_PENDING,
    TEST_STATE_RUNNING,
    TEST_STATE_DONE
};

enum test_phase {
    PHASE_MENU_WAIT_LIST = 0,
    PHASE_MENU_DOWN_DELAY,
    PHASE_MENU_WAIT_DIFFICULTY,
    PHASE_MENU_WAIT_GAMEPLAY,
    PHASE_MENU_GAMEPLAY_DELAY,
    PHASE_MENU_BACK_WAIT,
    PHASE_EMPTY_WAIT_MESSAGE,
    PHASE_AUDIO_WAIT_LIST,
    PHASE_AUDIO_WAIT_DIFFICULTY,
    PHASE_AUDIO_WAIT_GAMEPLAY,
    PHASE_AUDIO_WAIT_CLOCK,
    PHASE_AUDIO_BACK_WAIT,
    PHASE_PLAY_WAIT_LIST,
    PHASE_PLAY_WAIT_DIFFICULTY,
    PHASE_PLAY_WAIT_GAMEPLAY,
    PHASE_PLAY_WAIT_RESULTS,
    PHASE_PLAY_WAIT_LIST_AFTER,
    PHASE_DIFF_WAIT_LIST,
    PHASE_DIFF_WAIT_DIFFICULTY,
    PHASE_DIFF_WAIT_BACK_LIST,
    PHASE_DIFF_WAIT_DIFFICULTY_2,
    PHASE_DIFF_DOWN_DELAY,
    PHASE_DIFF_WAIT_GAMEPLAY,
    PHASE_DIFF_WAIT_RESULTS,
    PHASE_DIFF_WAIT_LIST_AFTER,
    PHASE_PAUSE_WAIT_LIST,
    PHASE_PAUSE_WAIT_DIFFICULTY,
    PHASE_PAUSE_WAIT_GAMEPLAY,
    PHASE_PAUSE_HOLD_BEFORE,
    PHASE_PAUSE_WAIT_PAUSED,
    PHASE_PAUSE_HOLD_PAUSED,
    PHASE_PAUSE_WAIT_RESUMED,
    PHASE_PAUSE_HOLD_RESUMED,
    PHASE_PAUSE_WAIT_PAUSED_2,
    PHASE_PAUSE_DOWN1_DELAY,
    PHASE_PAUSE_WAIT_RESTARTED,
    PHASE_PAUSE_HOLD_RESTARTED,
    PHASE_PAUSE_WAIT_PAUSED_3,
    PHASE_PAUSE_DOWN_A_DELAY,
    PHASE_PAUSE_DOWN_B_DELAY,
    PHASE_PAUSE_WAIT_LIST_AFTER,
    PHASE_PACKS_WAIT_INITIAL,
    PHASE_PACKS_WAIT_ALL_LIST,
    PHASE_PACKS_WAIT_BACK,
    PHASE_PACKS_WAIT_DOWN_A,
    PHASE_PACKS_WAIT_PACK_A_SELECTED,
    PHASE_PACKS_WAIT_PACK_A_LIST,
    PHASE_PACKS_WAIT_BACK_B,
    PHASE_PACKS_WAIT_DOWN_B,
    PHASE_PACKS_WAIT_PACK_B_SELECTED,
    PHASE_PACKS_WAIT_PACK_B_LIST,
    PHASE_FAILURE_WAIT_LIST,
    PHASE_FAILURE_WAIT_DIFFICULTY,
    PHASE_FAILURE_WAIT_GAMEPLAY,
    PHASE_FAILURE_WAIT_FAILED,
    PHASE_FAILURE_HOLD_FAILED,
    PHASE_FAILURE_WAIT_LIST_AFTER,
    PHASE_COUNTDOWN_WAIT_LIST,
    PHASE_COUNTDOWN_WAIT_DIFFICULTY,
    PHASE_COUNTDOWN_WAIT_GAMEPLAY,
    PHASE_COUNTDOWN_WAIT_MID,
    PHASE_COUNTDOWN_WAIT_DONE,
    PHASE_COUNTDOWN_WAIT_PLAYING,
    PHASE_COUNTDOWN_WAIT_LIST_AFTER,
    PHASE_SETTINGS_WAIT_PACKS,
    PHASE_SETTINGS_WAIT_PACKS_OPEN,
    PHASE_SETTINGS_WAIT_VALUE,
    PHASE_SETTINGS_WAIT_PACKS_CLOSED,
    PHASE_SETTINGS_WAIT_SONGS,
    PHASE_SETTINGS_WAIT_SONGS_OPEN,
    PHASE_SETTINGS_WAIT_SONGS_CLOSED,
    PHASE_SETTINGS_WAIT_DIFF,
    PHASE_SETTINGS_WAIT_DIFF_OPEN,
    PHASE_SETTINGS_WAIT_DIFF_CLOSED,
    PHASE_SETTINGS_WAIT_GAMEPLAY,
    PHASE_SETTINGS_WAIT_GAMEPLAY_OPEN,
    PHASE_SETTINGS_WAIT_GAMEPLAY_CLOSED,
    PHASE_SETTINGS_WAIT_COUNTDOWN_DONE,
    PHASE_SETTINGS_WAIT_PLAYING,
    PHASE_SETTINGS_WAIT_ACTIVE_OPEN,
    PHASE_SETTINGS_WAIT_ACTIVE_CLOSED,
    PHASE_SETTINGS_WAIT_LIST_AFTER
};

static int g_state = TEST_STATE_OFF;
static char g_scenario[TEST_SCENARIO_LENGTH];
static char g_events[2048];
static uint32_t g_inject;
static int g_phase;
static int g_wait;
static int g_frames;
static int g_auto_pack_entered;
static int g_pause_exit_phase;

static int append_event(char *buffer, size_t capacity, int length, const char *format, ...)
{
    va_list args;
    int written;

    if (length < 0 || (size_t)length >= capacity) {
        return length;
    }
    va_start(args, format);
    written = vsnprintf(buffer + length, capacity - (size_t)length, format, args);
    va_end(args);
    if (written < 0) {
        return length;
    }
    if ((size_t)written >= capacity - (size_t)length) {
        return (int)capacity - 1;
    }
    return length + written;
}

static void add_event(const char *format, ...)
{
    va_list args;
    size_t length = strlen(g_events);
    size_t remaining;

    if (length >= sizeof(g_events)) {
        return;
    }
    remaining = sizeof(g_events) - length;
    va_start(args, format);
    vsnprintf(g_events + length, remaining, format, args);
    va_end(args);
}

static void trim_line(char *line)
{
    size_t length;
    size_t start = 0;

    while (line[start] == ' ' || line[start] == '\t') {
        start++;
    }
    if (start > 0) {
        memmove(line, line + start, strlen(line + start) + 1);
    }
    length = strlen(line);
    while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r' ||
                          line[length - 1] == ' ' || line[length - 1] == '\t')) {
        line[--length] = '\0';
    }
}

static void load_scenario(void)
{
    FILE *file = fopen(TEST_TEXT_PATH, "r");
    char line[128];

    if (!file) {
        return;
    }
    while (fgets(line, sizeof(line), file)) {
        trim_line(line);
        if (line[0] == '\0') {
            continue;
        }
        strncpy(g_scenario, line, sizeof(g_scenario) - 1);
        g_scenario[sizeof(g_scenario) - 1] = '\0';
        g_state = TEST_STATE_PENDING;
        break;
    }
    fclose(file);
}

static void build_boot_events(void)
{
    int index;
    int length = 0;

    length = append_event(g_events, sizeof(g_events), length, "screen=boot\n");
    length = append_event(g_events, sizeof(g_events), length, "boot=%s\n",
                          boot_ok() ? "ok" : "fail");
    for (index = 0; index < boot_module_count(); index++) {
        const struct boot_module_result *module = boot_module(index);
        if (!module) {
            continue;
        }
        if (module->ok) {
            length = append_event(g_events, sizeof(g_events), length, "mod_%s=ok\n",
                                  module->name);
        } else {
            length = append_event(g_events, sizeof(g_events), length,
                                  "mod_%s=fail(%d/%d)\n", module->name, module->id,
                                  module->result);
        }
    }
    length = append_event(g_events, sizeof(g_events), length, "usb=%s\n",
                          boot_usb_mounted() ? "mounted" : "missing");
    length = append_event(g_events, sizeof(g_events), length, "mmce=%s\n",
                          boot_mmce_mounted() ? "mounted" : "missing");
    length = append_event(g_events, sizeof(g_events), length, "input_hidpad=%s\n",
                          input_hidpad_ready() ? "ready" : "missing");
}

static void finish_test(void)
{
    size_t length = strlen(g_events);
    FILE *file = fopen(TEST_RESULT_PATH, "wb");

    if (file) {
        fwrite(g_events, 1, length, file);
        fflush(file);
        fclose(file);
    }
    if (length >= sizeof(g_test_result)) {
        length = sizeof(g_test_result) - 1;
    }
    memcpy(g_test_result, g_events, length);
    g_test_result[length] = '\0';
    g_test_done = 1;
    g_state = TEST_STATE_DONE;
}

static void queue_press(uint32_t bits)
{
    g_inject = bits;
}

/* Navigates the pause menu to Exit to menu without relying on Select. */
static void begin_pause_exit(void)
{
    queue_press(INPUT_START);
    g_pause_exit_phase = 1;
}

static int tick_pause_exit(void)
{
    switch (g_pause_exit_phase) {
    case 1:
        if (app_gameplay_paused()) {
            queue_press(INPUT_DOWN);
            g_pause_exit_phase = 2;
        }
        break;
    case 2:
        if (app_gameplay_paused() && app_pause_selected() == 1) {
            queue_press(INPUT_DOWN);
            g_pause_exit_phase = 3;
        }
        break;
    case 3:
        if (app_gameplay_paused() && app_pause_selected() == 2) {
            queue_press(INPUT_CONFIRM);
            g_pause_exit_phase = 4;
        }
        break;
    case 4:
        if (app_state() == APP_SONG_LIST) {
            g_pause_exit_phase = 0;
            return 1;
        }
        break;
    default:
        break;
    }
    return 0;
}

static void make_event_token(char *dst, size_t size, const char *src)
{
    size_t i = 0;

    if (size == 0) {
        return;
    }
    if (!src) {
        src = "";
    }
    while (i + 1 < size && src[i] != '\0') {
        dst[i] = src[i] == ' ' ? '_' : src[i];
        i++;
    }
    dst[i] = '\0';
}

static void log_packs(void)
{
    int count = storage_pack_count() + 1;
    int index;
    char token[STORAGE_PACK_NAME_LEN];

    add_event("screen=packs count=%d selected=%d names=", count,
              app_pack_selected());
    for (index = 0; index < count; index++) {
        const char *name = index == 0 ? "All songs"
                                      : storage_pack_name(index - 1);

        make_event_token(token, sizeof(token), name);
        add_event("%s%s", index == 0 ? "" : "|", token);
    }
    add_event("\n");
}

static void log_song_list(void)
{
    int count = storage_count();
    int index;

    char pack_token[STORAGE_PACK_NAME_LEN];

    make_event_token(pack_token, sizeof(pack_token),
                     app_current_pack_title());
    add_event("screen=songlist pack=%s songs=%d titles=", pack_token, count);
    for (index = 0; index < count; index++) {
        const SongEntry *song = storage_song(index);
        if (!song) {
            continue;
        }
        add_event("%s%s", index == 0 ? "" : "|", song->title);
    }
    add_event("\n");
}

static const char *chart_difficulty(const Chart *chart)
{
    if (chart && chart->difficulty[0] != '\0') {
        return chart->difficulty;
    }
    return "Normal";
}

static void log_difficulty_screen(void)
{
    const Chart *charts = app_charts();
    int count = app_chart_count();
    int index;

    add_event("screen=difficulty song=%s selected=%d difficulties=",
              app_current_title(), app_difficulty_selected());
    for (index = 0; index < count; index++) {
        add_event("%s%s:%d", index == 0 ? "" : "|",
                  chart_difficulty(&charts[index]), charts[index].meter);
    }
    add_event("\n");
}

static void log_gameplay_screen(void)
{
    const Chart *chart = app_chart();

    add_event("screen=gameplay song=%s difficulty=%s meter=%d\n",
              app_current_title(), chart_difficulty(chart),
              chart ? chart->meter : 0);
}

static void step_menu(void)
{
    switch (g_phase) {
    case PHASE_MENU_WAIT_LIST:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_SONG_LIST) {
            log_song_list();
            queue_press(INPUT_DOWN);
            g_phase = PHASE_MENU_DOWN_DELAY;
            g_wait = TEST_DELAY_FRAMES;
        }
        break;
    case PHASE_MENU_DOWN_DELAY:
        if (--g_wait <= 0) {
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_MENU_WAIT_DIFFICULTY;
        }
        break;
    case PHASE_MENU_WAIT_DIFFICULTY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_DIFFICULTY) {
            log_difficulty_screen();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_MENU_WAIT_GAMEPLAY;
        }
        break;
    case PHASE_MENU_WAIT_GAMEPLAY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_GAMEPLAY) {
            log_gameplay_screen();
            g_phase = PHASE_MENU_GAMEPLAY_DELAY;
            g_wait = TEST_DELAY_FRAMES;
        }
        break;
    case PHASE_MENU_GAMEPLAY_DELAY:
        if (--g_wait <= 0) {
            begin_pause_exit();
            g_phase = PHASE_MENU_BACK_WAIT;
        }
        break;
    case PHASE_MENU_BACK_WAIT:
        if (tick_pause_exit()) {
            add_event("screen=songlist\n");
            finish_test();
        }
        break;
    default:
        break;
    }
}

static void step_empty(void)
{
    if (app_state() == APP_MESSAGE) {
        add_event("screen=message reason=%s\n", app_message_reason());
        finish_test();
    }
}

static void step_audio(void)
{
    switch (g_phase) {
    case PHASE_AUDIO_WAIT_LIST:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_SONG_LIST) {
            log_song_list();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_AUDIO_WAIT_DIFFICULTY;
        }
        break;
    case PHASE_AUDIO_WAIT_DIFFICULTY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_DIFFICULTY) {
            log_difficulty_screen();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_AUDIO_WAIT_GAMEPLAY;
        }
        break;
    case PHASE_AUDIO_WAIT_GAMEPLAY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_GAMEPLAY && audio_is_active()) {
            log_gameplay_screen();
            add_event("audio=started\n");
            g_wait = 0;
            g_phase = PHASE_AUDIO_WAIT_CLOCK;
        }
        break;
    case PHASE_AUDIO_WAIT_CLOCK: {
        float now = audio_song_time();

        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (now >= TEST_AUDIO_CLOCK_TARGET) {
            add_event("audio=clock time=%.3f\n", (double)now);
            begin_pause_exit();
            g_phase = PHASE_AUDIO_BACK_WAIT;
        } else if (++g_wait >= TEST_AUDIO_CLOCK_FRAMES) {
            add_event("audio=timeout\n");
            finish_test();
        }
        break;
    }
    case PHASE_AUDIO_BACK_WAIT:
        if (tick_pause_exit() && !audio_is_active()) {
            add_event("audio=stopped\n");
            add_event("screen=songlist\n");
            finish_test();
        }
        break;
    default:
        break;
    }
}

static int play_timed_out(void)
{
    if (++g_wait > TEST_PLAY_TIMEOUT_FRAMES) {
        add_event("play=timeout\n");
        finish_test();
        return 1;
    }
    return 0;
}

static void step_play(void)
{
    switch (g_phase) {
    case PHASE_PLAY_WAIT_LIST:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_SONG_LIST) {
            log_song_list();
            app_set_autoplay(1);
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PLAY_WAIT_DIFFICULTY;
            g_wait = 0;
        }
        break;
    case PHASE_PLAY_WAIT_DIFFICULTY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_DIFFICULTY) {
            log_difficulty_screen();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PLAY_WAIT_GAMEPLAY;
        } else if (play_timed_out()) {
            return;
        }
        break;
    case PHASE_PLAY_WAIT_GAMEPLAY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_GAMEPLAY) {
            log_gameplay_screen();
            g_phase = PHASE_PLAY_WAIT_RESULTS;
            g_wait = 0;
        } else {
            play_timed_out();
        }
        break;
    case PHASE_PLAY_WAIT_RESULTS:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_RESULTS) {
            const Gameplay *play = app_gameplay();

            add_event("screen=results song=%s score=%d max_combo=%d "
                      "marvelous=%d perfect=%d great=%d good=%d boo=%d miss=%d "
                      "holds=%d held=%d letgo=%d missed=%d full_combo=%d "
                      "mines=%d mine_hits=%d mines_avoided=%d "
                      "lifts=%d lift_hits=%d fakes=%d\n",
                      app_current_title(), play->score, play->max_combo,
                      play->counts[JUDGE_MARVELOUS], play->counts[JUDGE_PERFECT],
                      play->counts[JUDGE_GREAT], play->counts[JUDGE_GOOD],
                      play->counts[JUDGE_BOO], play->counts[JUDGE_MISS],
                      play->sustained_total, play->sustained_held,
                      play->sustained_letgo, play->sustained_missed,
                      play->full_combo, play->mines_total, play->mines_hit,
                      play->mines_avoided, play->lifts_total, play->lifts_hit,
                      play->fakes_total);
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PLAY_WAIT_LIST_AFTER;
            g_wait = 0;
        } else {
            play_timed_out();
        }
        break;
    case PHASE_PLAY_WAIT_LIST_AFTER:
        if (app_state() == APP_SONG_LIST) {
            add_event("screen=songlist\n");
            finish_test();
        } else {
            play_timed_out();
        }
        break;
    default:
        break;
    }
}

static void step_difficulty(void)
{
    switch (g_phase) {
    case PHASE_DIFF_WAIT_LIST:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_SONG_LIST) {
            log_song_list();
            app_set_autoplay(1);
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_DIFF_WAIT_DIFFICULTY;
        }
        break;
    case PHASE_DIFF_WAIT_DIFFICULTY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_DIFFICULTY) {
            log_difficulty_screen();
            queue_press(INPUT_BACK);
            g_phase = PHASE_DIFF_WAIT_BACK_LIST;
        } else if (play_timed_out()) {
            return;
        }
        break;
    case PHASE_DIFF_WAIT_BACK_LIST:
        if (app_state() == APP_SONG_LIST) {
            add_event("screen=songlist\n");
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_DIFF_WAIT_DIFFICULTY_2;
        } else if (play_timed_out()) {
            return;
        }
        break;
    case PHASE_DIFF_WAIT_DIFFICULTY_2:
        if (app_state() == APP_DIFFICULTY) {
            queue_press(INPUT_DOWN);
            g_phase = PHASE_DIFF_DOWN_DELAY;
            g_wait = TEST_DELAY_FRAMES;
        } else if (play_timed_out()) {
            return;
        }
        break;
    case PHASE_DIFF_DOWN_DELAY:
        if (--g_wait <= 0) {
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_DIFF_WAIT_GAMEPLAY;
        }
        break;
    case PHASE_DIFF_WAIT_GAMEPLAY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_GAMEPLAY) {
            log_gameplay_screen();
            g_phase = PHASE_DIFF_WAIT_RESULTS;
            g_wait = 0;
        } else if (play_timed_out()) {
            return;
        }
        break;
    case PHASE_DIFF_WAIT_RESULTS:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_RESULTS) {
            const Gameplay *play = app_gameplay();

            add_event("screen=results song=%s score=%d max_combo=%d "
                      "marvelous=%d perfect=%d great=%d good=%d boo=%d miss=%d "
                      "holds=%d held=%d letgo=%d missed=%d full_combo=%d "
                      "mines=%d mine_hits=%d mines_avoided=%d "
                      "lifts=%d lift_hits=%d fakes=%d\n",
                      app_current_title(), play->score, play->max_combo,
                      play->counts[JUDGE_MARVELOUS], play->counts[JUDGE_PERFECT],
                      play->counts[JUDGE_GREAT], play->counts[JUDGE_GOOD],
                      play->counts[JUDGE_BOO], play->counts[JUDGE_MISS],
                      play->sustained_total, play->sustained_held,
                      play->sustained_letgo, play->sustained_missed,
                      play->full_combo, play->mines_total, play->mines_hit,
                      play->mines_avoided, play->lifts_total, play->lifts_hit,
                      play->fakes_total);
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_DIFF_WAIT_LIST_AFTER;
            g_wait = 0;
        } else if (play_timed_out()) {
            return;
        }
        break;
    case PHASE_DIFF_WAIT_LIST_AFTER:
        if (app_state() == APP_SONG_LIST) {
            add_event("screen=songlist\n");
            finish_test();
        } else if (play_timed_out()) {
            return;
        }
        break;
    default:
        break;
    }
}

static void step_pause(void)
{
    switch (g_phase) {
    case PHASE_PAUSE_WAIT_LIST:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_SONG_LIST) {
            log_song_list();
            app_set_autoplay(1);
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PAUSE_WAIT_DIFFICULTY;
        }
        break;
    case PHASE_PAUSE_WAIT_DIFFICULTY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_DIFFICULTY) {
            log_difficulty_screen();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PAUSE_WAIT_GAMEPLAY;
        }
        break;
    case PHASE_PAUSE_WAIT_GAMEPLAY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_GAMEPLAY) {
            log_gameplay_screen();
            g_wait = 0;
            g_phase = PHASE_PAUSE_HOLD_BEFORE;
        }
        break;
    case PHASE_PAUSE_HOLD_BEFORE:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (audio_song_time() >= 0.5f) {
            queue_press(INPUT_START);
            g_phase = PHASE_PAUSE_WAIT_PAUSED;
        } else if (++g_wait > 600) {
            add_event("pause=timeout\n");
            finish_test();
        }
        break;
    case PHASE_PAUSE_WAIT_PAUSED:
        if (app_gameplay_paused()) {
            add_event("pause=open time=%.3f\n", (double)audio_song_time());
            g_wait = 30;
            g_phase = PHASE_PAUSE_HOLD_PAUSED;
        } else if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        }
        break;
    case PHASE_PAUSE_HOLD_PAUSED:
        if (--g_wait <= 0) {
            add_event("pause=held time=%.3f\n", (double)audio_song_time());
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PAUSE_WAIT_RESUMED;
        }
        break;
    case PHASE_PAUSE_WAIT_RESUMED:
        if (!app_gameplay_paused() && app_state() == APP_GAMEPLAY) {
            add_event("pause=resumed time=%.3f\n", (double)audio_song_time());
            g_wait = 30;
            g_phase = PHASE_PAUSE_HOLD_RESUMED;
        }
        break;
    case PHASE_PAUSE_HOLD_RESUMED:
        if (--g_wait <= 0) {
            add_event("pause=advanced time=%.3f\n", (double)audio_song_time());
            queue_press(INPUT_START);
            g_phase = PHASE_PAUSE_WAIT_PAUSED_2;
        }
        break;
    case PHASE_PAUSE_WAIT_PAUSED_2:
        if (app_gameplay_paused()) {
            queue_press(INPUT_DOWN);
            g_wait = 2;
            g_phase = PHASE_PAUSE_DOWN1_DELAY;
        }
        break;
    case PHASE_PAUSE_DOWN1_DELAY:
        if (--g_wait <= 0) {
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PAUSE_WAIT_RESTARTED;
        }
        break;
    case PHASE_PAUSE_WAIT_RESTARTED:
        if (!app_gameplay_paused() && app_state() == APP_GAMEPLAY) {
            add_event("pause=restarted time=%.3f\n", (double)audio_song_time());
            g_wait = 15;
            g_phase = PHASE_PAUSE_HOLD_RESTARTED;
        } else if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        }
        break;
    case PHASE_PAUSE_HOLD_RESTARTED:
        if (--g_wait <= 0) {
            queue_press(INPUT_START);
            g_phase = PHASE_PAUSE_WAIT_PAUSED_3;
        }
        break;
    case PHASE_PAUSE_WAIT_PAUSED_3:
        if (app_gameplay_paused()) {
            queue_press(INPUT_DOWN);
            g_wait = 2;
            g_phase = PHASE_PAUSE_DOWN_A_DELAY;
        }
        break;
    case PHASE_PAUSE_DOWN_A_DELAY:
        if (--g_wait <= 0) {
            queue_press(INPUT_DOWN);
            g_wait = 2;
            g_phase = PHASE_PAUSE_DOWN_B_DELAY;
        }
        break;
    case PHASE_PAUSE_DOWN_B_DELAY:
        if (--g_wait <= 0) {
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PAUSE_WAIT_LIST_AFTER;
        }
        break;
    case PHASE_PAUSE_WAIT_LIST_AFTER:
        if (app_state() == APP_SONG_LIST) {
            add_event("screen=songlist\n");
            finish_test();
        } else if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        }
        break;
    default:
        break;
    }
}

static void step_failure(void)
{
    switch (g_phase) {
    case PHASE_FAILURE_WAIT_LIST:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_SONG_LIST) {
            log_song_list();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_FAILURE_WAIT_DIFFICULTY;
            g_wait = 0;
        }
        break;
    case PHASE_FAILURE_WAIT_DIFFICULTY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_DIFFICULTY) {
            log_difficulty_screen();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_FAILURE_WAIT_GAMEPLAY;
            g_wait = 0;
        } else if (play_timed_out()) {
            return;
        }
        break;
    case PHASE_FAILURE_WAIT_GAMEPLAY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_GAMEPLAY) {
            log_gameplay_screen();
            g_phase = PHASE_FAILURE_WAIT_FAILED;
            g_wait = 0;
        } else if (play_timed_out()) {
            return;
        }
        break;
    case PHASE_FAILURE_WAIT_FAILED:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_FAILED) {
            const Gameplay *play = app_gameplay();

            add_event("screen=failure song=%s score=%d max_combo=%d "
                      "miss=%d gauge=%d\n",
                      app_current_title(), play->score, play->max_combo,
                      play->counts[JUDGE_MISS], play->gauge);
            g_wait = 60;
            g_phase = PHASE_FAILURE_HOLD_FAILED;
        } else if (app_state() == APP_RESULTS) {
            add_event("failure=missed_results\n");
            finish_test();
        } else if (play_timed_out()) {
            return;
        }
        break;
    case PHASE_FAILURE_HOLD_FAILED:
        if (--g_wait <= 0) {
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_FAILURE_WAIT_LIST_AFTER;
        }
        break;
    case PHASE_FAILURE_WAIT_LIST_AFTER:
        if (app_state() == APP_SONG_LIST) {
            add_event("screen=songlist\n");
            finish_test();
        } else if (play_timed_out()) {
            return;
        }
        break;
    default:
        break;
    }
}

static void step_countdown(void)
{
    switch (g_phase) {
    case PHASE_COUNTDOWN_WAIT_LIST:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_SONG_LIST) {
            log_song_list();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_COUNTDOWN_WAIT_DIFFICULTY;
        }
        break;
    case PHASE_COUNTDOWN_WAIT_DIFFICULTY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_DIFFICULTY) {
            log_difficulty_screen();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_COUNTDOWN_WAIT_GAMEPLAY;
        }
        break;
    case PHASE_COUNTDOWN_WAIT_GAMEPLAY:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_GAMEPLAY) {
            log_gameplay_screen();
            add_event("countdown=start remaining=%.3f time=%.3f\n",
                      (double)app_countdown_remaining(),
                      (double)audio_song_time());
            g_phase = PHASE_COUNTDOWN_WAIT_MID;
        }
        break;
    case PHASE_COUNTDOWN_WAIT_MID:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_GAMEPLAY &&
                   app_countdown_remaining() > 0.0f &&
                   app_countdown_remaining() <= 2.6f) {
            add_event("countdown=mid remaining=%.3f time=%.3f\n",
                      (double)app_countdown_remaining(),
                      (double)audio_song_time());
            g_phase = PHASE_COUNTDOWN_WAIT_DONE;
        }
        break;
    case PHASE_COUNTDOWN_WAIT_DONE:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_countdown_remaining() <= 0.0f) {
            add_event("countdown=done time=%.3f\n",
                      (double)audio_song_time());
            g_phase = PHASE_COUNTDOWN_WAIT_PLAYING;
        }
        break;
    case PHASE_COUNTDOWN_WAIT_PLAYING:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (audio_song_time() >= 0.5f) {
            add_event("countdown=playing time=%.3f\n",
                      (double)audio_song_time());
            begin_pause_exit();
            g_phase = PHASE_COUNTDOWN_WAIT_LIST_AFTER;
        }
        break;
    case PHASE_COUNTDOWN_WAIT_LIST_AFTER:
        if (tick_pause_exit()) {
            add_event("screen=songlist\n");
            finish_test();
        }
        break;
    default:
        break;
    }
}

static void step_settings(void)
{
    if (!app_settings_open() && app_state() == APP_MESSAGE) {
        add_event("screen=message reason=%s\n", app_message_reason());
        finish_test();
        return;
    }
    switch (g_phase) {
    case PHASE_SETTINGS_WAIT_PACKS:
        if (app_state() == APP_PACKS) {
            queue_press(INPUT_SELECT);
            g_phase = PHASE_SETTINGS_WAIT_PACKS_OPEN;
        }
        break;
    case PHASE_SETTINGS_WAIT_PACKS_OPEN:
        if (app_settings_open()) {
            add_event("settings=open from=packs selected=%d items=%d countdown=%d\n",
                      app_settings_selected(), settings_count(),
                      settings_countdown_seconds());
            queue_press(INPUT_LEFT);
            g_phase = PHASE_SETTINGS_WAIT_VALUE;
        }
        break;
    case PHASE_SETTINGS_WAIT_VALUE:
        if (settings_countdown_seconds() == 2) {
            add_event("settings=value countdown=%d selected=%d\n",
                      settings_countdown_seconds(), app_settings_selected());
            queue_press(INPUT_SELECT);
            g_phase = PHASE_SETTINGS_WAIT_PACKS_CLOSED;
        }
        break;
    case PHASE_SETTINGS_WAIT_PACKS_CLOSED:
        if (!app_settings_open() && app_state() == APP_PACKS) {
            add_event("settings=close from=packs\n");
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_SETTINGS_WAIT_SONGS;
        }
        break;
    case PHASE_SETTINGS_WAIT_SONGS:
        if (app_state() == APP_SONG_LIST) {
            log_song_list();
            queue_press(INPUT_SELECT);
            g_phase = PHASE_SETTINGS_WAIT_SONGS_OPEN;
        }
        break;
    case PHASE_SETTINGS_WAIT_SONGS_OPEN:
        if (app_settings_open()) {
            add_event("settings=open from=songs selected=%d countdown=%d\n",
                      app_settings_selected(), settings_countdown_seconds());
            queue_press(INPUT_BACK);
            g_phase = PHASE_SETTINGS_WAIT_SONGS_CLOSED;
        }
        break;
    case PHASE_SETTINGS_WAIT_SONGS_CLOSED:
        if (!app_settings_open() && app_state() == APP_SONG_LIST) {
            add_event("settings=close from=songs\n");
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_SETTINGS_WAIT_DIFF;
        }
        break;
    case PHASE_SETTINGS_WAIT_DIFF:
        if (app_state() == APP_DIFFICULTY) {
            log_difficulty_screen();
            queue_press(INPUT_SELECT);
            g_phase = PHASE_SETTINGS_WAIT_DIFF_OPEN;
        }
        break;
    case PHASE_SETTINGS_WAIT_DIFF_OPEN:
        if (app_settings_open()) {
            add_event("settings=open from=difficulty\n");
            queue_press(INPUT_BACK);
            g_phase = PHASE_SETTINGS_WAIT_DIFF_CLOSED;
        }
        break;
    case PHASE_SETTINGS_WAIT_DIFF_CLOSED:
        if (!app_settings_open() && app_state() == APP_DIFFICULTY) {
            add_event("settings=close from=difficulty\n");
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_SETTINGS_WAIT_GAMEPLAY;
        }
        break;
    case PHASE_SETTINGS_WAIT_GAMEPLAY:
        if (app_state() == APP_GAMEPLAY) {
            log_gameplay_screen();
            add_event("countdown=start remaining=%.3f time=%.3f\n",
                      (double)app_countdown_remaining(),
                      (double)audio_song_time());
            queue_press(INPUT_SELECT);
            g_phase = PHASE_SETTINGS_WAIT_GAMEPLAY_OPEN;
        }
        break;
    case PHASE_SETTINGS_WAIT_GAMEPLAY_OPEN:
        if (app_settings_open()) {
            add_event("settings=open from=gameplay remaining=%.3f time=%.3f\n",
                      (double)app_countdown_remaining(),
                      (double)audio_song_time());
            queue_press(INPUT_BACK);
            g_phase = PHASE_SETTINGS_WAIT_GAMEPLAY_CLOSED;
        }
        break;
    case PHASE_SETTINGS_WAIT_GAMEPLAY_CLOSED:
        if (!app_settings_open()) {
            add_event("settings=close from=gameplay remaining=%.3f time=%.3f\n",
                      (double)app_countdown_remaining(),
                      (double)audio_song_time());
            g_phase = PHASE_SETTINGS_WAIT_COUNTDOWN_DONE;
        }
        break;
    case PHASE_SETTINGS_WAIT_COUNTDOWN_DONE:
        if (app_countdown_remaining() <= 0.0f) {
            add_event("countdown=done time=%.3f\n",
                      (double)audio_song_time());
            g_phase = PHASE_SETTINGS_WAIT_PLAYING;
        }
        break;
    case PHASE_SETTINGS_WAIT_PLAYING:
        if (audio_song_time() >= 0.5f) {
            add_event("countdown=playing time=%.3f\n",
                      (double)audio_song_time());
            queue_press(INPUT_SELECT);
            g_phase = PHASE_SETTINGS_WAIT_ACTIVE_OPEN;
        }
        break;
    case PHASE_SETTINGS_WAIT_ACTIVE_OPEN:
        if (app_settings_open()) {
            add_event("settings=open from=gameplay_active time=%.3f\n",
                      (double)audio_song_time());
            queue_press(INPUT_BACK);
            g_phase = PHASE_SETTINGS_WAIT_ACTIVE_CLOSED;
        }
        break;
    case PHASE_SETTINGS_WAIT_ACTIVE_CLOSED:
        if (!app_settings_open()) {
            add_event("settings=close from=gameplay_active time=%.3f\n",
                      (double)audio_song_time());
            begin_pause_exit();
            g_phase = PHASE_SETTINGS_WAIT_LIST_AFTER;
        }
        break;
    case PHASE_SETTINGS_WAIT_LIST_AFTER:
        if (tick_pause_exit()) {
            add_event("screen=songlist\n");
            finish_test();
        }
        break;
    default:
        break;
    }
}

static void step_library(void)
{
    if (app_state() == APP_MESSAGE) {
        add_event("screen=message reason=%s\n", app_message_reason());
        finish_test();
    } else if (app_state() == APP_SONG_LIST) {
        log_song_list();
        finish_test();
    }
}

static void step_packs(void)
{
    switch (g_phase) {
    case PHASE_PACKS_WAIT_INITIAL:
        if (app_state() == APP_MESSAGE) {
            add_event("screen=message reason=%s\n", app_message_reason());
            finish_test();
        } else if (app_state() == APP_PACKS) {
            log_packs();
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PACKS_WAIT_ALL_LIST;
        }
        break;
    case PHASE_PACKS_WAIT_ALL_LIST:
        if (app_state() == APP_SONG_LIST) {
            log_song_list();
            queue_press(INPUT_BACK);
            g_phase = PHASE_PACKS_WAIT_BACK;
        }
        break;
    case PHASE_PACKS_WAIT_BACK:
        if (app_state() == APP_PACKS) {
            log_packs();
            queue_press(INPUT_DOWN);
            g_phase = PHASE_PACKS_WAIT_DOWN_A;
        }
        break;
    case PHASE_PACKS_WAIT_DOWN_A:
        if (app_pack_selected() == 1) {
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PACKS_WAIT_PACK_A_SELECTED;
        }
        break;
    case PHASE_PACKS_WAIT_PACK_A_SELECTED:
        if (app_state() == APP_SONG_LIST) {
            log_song_list();
            queue_press(INPUT_BACK);
            g_phase = PHASE_PACKS_WAIT_BACK_B;
        }
        break;
    case PHASE_PACKS_WAIT_BACK_B:
        if (app_state() == APP_PACKS) {
            log_packs();
            queue_press(INPUT_DOWN);
            g_phase = PHASE_PACKS_WAIT_DOWN_B;
        }
        break;
    case PHASE_PACKS_WAIT_DOWN_B:
        if (app_pack_selected() == 2) {
            queue_press(INPUT_CONFIRM);
            g_phase = PHASE_PACKS_WAIT_PACK_B_SELECTED;
        }
        break;
    case PHASE_PACKS_WAIT_PACK_B_SELECTED:
        if (app_state() == APP_SONG_LIST) {
            log_song_list();
            finish_test();
        }
        break;
    default:
        break;
    }
}

static void start_scenario(void)
{
    g_events[0] = '\0';
    g_inject = INPUT_NONE;
    g_phase = 0;
    g_wait = 0;
    g_frames = 0;
    g_auto_pack_entered = 0;
    g_pause_exit_phase = 0;

    if (strcmp(g_scenario, "boot") == 0) {
        build_boot_events();
        finish_test();
    } else if (strcmp(g_scenario, "menu") == 0 || strcmp(g_scenario, "empty") == 0 ||
               strcmp(g_scenario, "audio") == 0 || strcmp(g_scenario, "play") == 0 ||
               strcmp(g_scenario, "difficulty") == 0 ||
               strcmp(g_scenario, "pause") == 0 ||
               strcmp(g_scenario, "library") == 0 ||
               strcmp(g_scenario, "packs") == 0 ||
               strcmp(g_scenario, "failure") == 0 ||
               strcmp(g_scenario, "countdown") == 0 ||
               strcmp(g_scenario, "settings") == 0 ||
               strcmp(g_scenario, "sustained") == 0 ||
               strcmp(g_scenario, "specials") == 0 ||
               strcmp(g_scenario, "noteskin") == 0) {
        if (strcmp(g_scenario, "audio") == 0) {
            g_phase = PHASE_AUDIO_WAIT_LIST;
        } else if (strcmp(g_scenario, "play") == 0 ||
                   strcmp(g_scenario, "sustained") == 0 ||
                   strcmp(g_scenario, "specials") == 0 ||
                   strcmp(g_scenario, "noteskin") == 0) {
            g_phase = PHASE_PLAY_WAIT_LIST;
        } else if (strcmp(g_scenario, "difficulty") == 0) {
            g_phase = PHASE_DIFF_WAIT_LIST;
        } else if (strcmp(g_scenario, "pause") == 0) {
            g_phase = PHASE_PAUSE_WAIT_LIST;
        } else if (strcmp(g_scenario, "packs") == 0) {
            g_phase = PHASE_PACKS_WAIT_INITIAL;
        } else if (strcmp(g_scenario, "failure") == 0) {
            g_phase = PHASE_FAILURE_WAIT_LIST;
        } else if (strcmp(g_scenario, "countdown") == 0) {
            g_phase = PHASE_COUNTDOWN_WAIT_LIST;
        } else if (strcmp(g_scenario, "settings") == 0) {
            g_phase = PHASE_SETTINGS_WAIT_PACKS;
        }
        g_state = TEST_STATE_RUNNING;
    } else {
        append_event(g_events, sizeof(g_events), 0, "scenario_unknown=%s\n", g_scenario);
        finish_test();
    }
}

void testmode_init(void)
{
    g_test_done = 0;
    g_test_result[0] = '\0';
    g_events[0] = '\0';
    g_scenario[0] = '\0';
    g_inject = INPUT_NONE;
    g_phase = 0;
    g_wait = 0;
    g_frames = 0;
    g_auto_pack_entered = 0;
    g_pause_exit_phase = 0;
    g_state = TEST_STATE_OFF;
    load_scenario();
}

void testmode_tick(void)
{
    if (g_state == TEST_STATE_PENDING) {
        start_scenario();
        return;
    }
    if (g_state != TEST_STATE_RUNNING) {
        return;
    }
    g_frames++;
    {
        int is_long = strcmp(g_scenario, "play") == 0 ||
                      strcmp(g_scenario, "difficulty") == 0 ||
                      strcmp(g_scenario, "pause") == 0 ||
                      strcmp(g_scenario, "failure") == 0 ||
                      strcmp(g_scenario, "sustained") == 0 ||
                      strcmp(g_scenario, "specials") == 0 ||
                      strcmp(g_scenario, "noteskin") == 0;
        int limit = is_long ? TEST_PLAY_TIMEOUT_FRAMES * 2 : TEST_TIMEOUT_FRAMES;

        if (g_frames > limit) {
            add_event(strcmp(g_scenario, "play") == 0 ? "play=timeout\n"
                                                      : "timeout=1\n");
            finish_test();
            return;
        }
    }
    if (!g_auto_pack_entered && app_state() == APP_PACKS &&
        strcmp(g_scenario, "boot") != 0 &&
        strcmp(g_scenario, "empty") != 0 &&
        strcmp(g_scenario, "packs") != 0 &&
        strcmp(g_scenario, "settings") != 0) {
        g_auto_pack_entered = 1;
        queue_press(INPUT_CONFIRM);
        return;
    }
    if (strcmp(g_scenario, "menu") == 0) {
        step_menu();
    } else if (strcmp(g_scenario, "empty") == 0) {
        step_empty();
    } else if (strcmp(g_scenario, "audio") == 0) {
        step_audio();
    } else if (strcmp(g_scenario, "play") == 0 ||
               strcmp(g_scenario, "sustained") == 0 ||
               strcmp(g_scenario, "specials") == 0 ||
               strcmp(g_scenario, "noteskin") == 0) {
        step_play();
    } else if (strcmp(g_scenario, "difficulty") == 0) {
        step_difficulty();
    } else if (strcmp(g_scenario, "pause") == 0) {
        step_pause();
    } else if (strcmp(g_scenario, "library") == 0) {
        step_library();
    } else if (strcmp(g_scenario, "packs") == 0) {
        step_packs();
    } else if (strcmp(g_scenario, "failure") == 0) {
        step_failure();
    } else if (strcmp(g_scenario, "countdown") == 0) {
        step_countdown();
    } else if (strcmp(g_scenario, "settings") == 0) {
        step_settings();
    }
}

int testmode_active(void)
{
    return g_state != TEST_STATE_OFF;
}

const char *testmode_scenario(void)
{
    return g_scenario;
}

uint32_t testmode_take_pressed(void)
{
    uint32_t bits = g_inject;

    g_inject = INPUT_NONE;
    return bits;
}
