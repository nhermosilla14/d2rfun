#include <stdint.h>

#include <kernel.h>

#include "ps2/app.h"
#include "ps2/audio.h"
#include "ps2/boot.h"
#include "ps2/input.h"
#include "ps2/render.h"
#include "ps2/storage.h"
#include "ps2/testmode.h"

#define TEST_INDICATOR_COLOR RENDER_RGB(255, 200, 80)

static void render_app(void)
{
    switch (app_state()) {
    case APP_PACKS:
        render_pack_list(app_pack_selected());
        break;
    case APP_SONG_LIST:
        render_song_list(storage_count(), app_selected(),
                         app_current_pack_title());
        break;
    case APP_DIFFICULTY:
        render_difficulty(app_current_title(), app_charts(), app_chart_count(),
                          app_difficulty_selected());
        break;
    case APP_GAMEPLAY:
        render_gameplay(app_current_title(), app_chart(), app_gameplay(),
                        audio_song_time(), app_countdown_remaining(),
                        input_state() | app_autoplay_held(),
                        app_lane_flash(), app_hold_outcome(),
                        app_hold_flash(), app_mine_flash());
        if (app_gameplay_paused() && !app_settings_open()) {
            render_pause_menu(app_pause_selected());
        }
        break;
    case APP_RESULTS:
        render_results(app_current_title(), app_chart(), app_gameplay());
        break;
    case APP_FAILED:
        render_failure(app_current_title(), app_chart(), app_gameplay());
        break;
    case APP_MESSAGE:
        render_message(app_message_title(), app_message_detail(),
                       storage_count() > 0);
        break;
    }
    if (app_settings_open()) {
        render_settings_menu(app_settings_selected());
    }
}

/* Render loop priority: below the audio worker threads (8 feeder, 12 reader)
 * so they preempt the frame loop while it busy-waits on GS/DMA registers, but
 * above other background work. */
#define MAIN_THREAD_PRIORITY 16

int main(void)
{
    ChangeThreadPriority(GetThreadId(), MAIN_THREAD_PRIORITY);

    /* Bring the display up before slow IOP/module/storage probing so the TV
     * locks onto a picture instead of showing its no-signal pattern. */
    render_init_display();
    render_splash_prepare();
    render_begin();
    render_splash_screen();
    render_end();

    ps2_boot();
    audio_init();
    render_init_assets();
    input_init();
    app_init();
    testmode_init();

    for (;;) {
        uint32_t held;
        uint32_t inject;

        input_poll();
        held = input_state();
        inject = testmode_take_pressed();
        app_update(input_pressed() | inject, held | inject);
        testmode_tick();
        render_begin();
        render_app();
        if (testmode_active()) {
            render_text(RENDER_WIDTH - 80, 12, 2, TEST_INDICATOR_COLOR, "TEST");
        }
        render_end();
    }
    return 0;
}
