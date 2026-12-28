#include "ps2/boot.h"
#include "ps2/render.h"
#include "ps2/testmode.h"

#define TEST_INDICATOR_COLOR RENDER_RGB(255, 200, 80)

int main(void)
{
    ps2_boot();
    render_init();
    testmode_init();

    for (;;) {
        testmode_tick();
        render_begin();
        render_boot_screen();
        if (testmode_active()) {
            render_text(RENDER_WIDTH - 80, 12, 2, TEST_INDICATOR_COLOR, "TEST");
        }
        render_end();
    }
    return 0;
}
