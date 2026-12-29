#include <stdint.h>
#include <string.h>

#include <libpad.h>

#include "core/input.h"
#include "ps2/input.h"

#define PAD_PORT 0
#define PAD_SLOT 0
/* Frames between reopen attempts for an absent or unstable pad (~500 ms). */
#define PAD_RETRY_FRAMES 30

/* libpad requires a 64-byte aligned 256-byte transfer buffer. */
static char g_pad_buf[256] __attribute__((aligned(64)));
static struct padButtonStatus g_pad_status;
static uint32_t g_cur;
static uint32_t g_prev;
static int g_retry_frames;

static void open_pad(void)
{
    padInit(0);
    padPortOpen(PAD_PORT, PAD_SLOT, g_pad_buf);
}

static uint32_t map_buttons(uint32_t pressed)
{
    uint32_t state = INPUT_NONE;

    if (pressed & (PAD_LEFT | PAD_SQUARE)) {
        state |= INPUT_LEFT;
    }
    if (pressed & (PAD_DOWN | PAD_CROSS)) {
        state |= INPUT_DOWN;
    }
    if (pressed & (PAD_UP | PAD_TRIANGLE)) {
        state |= INPUT_UP;
    }
    if (pressed & (PAD_RIGHT | PAD_CIRCLE)) {
        state |= INPUT_RIGHT;
    }
    if (pressed & (PAD_CROSS | PAD_START)) {
        state |= INPUT_CONFIRM;
    }
    if (pressed & (PAD_CIRCLE | PAD_SELECT)) {
        state |= INPUT_BACK;
    }
    if (pressed & PAD_START) {
        state |= INPUT_START;
    }
    if (pressed & PAD_SELECT) {
        state |= INPUT_SELECT;
    }
    return state;
}

static uint32_t poll_pad(void)
{
    uint32_t pressed;

    if (padGetState(PAD_PORT, PAD_SLOT) == PAD_STATE_STABLE) {
        g_retry_frames = PAD_RETRY_FRAMES;
        if (padRead(PAD_PORT, PAD_SLOT, &g_pad_status) == 0) {
            return INPUT_NONE;
        }
        pressed = 0xFFFFu ^ (uint32_t)g_pad_status.btns;
        return map_buttons(pressed);
    }
    if (g_retry_frames <= 0) {
        open_pad();
        g_retry_frames = PAD_RETRY_FRAMES;
    } else {
        g_retry_frames--;
    }
    return INPUT_NONE;
}

void input_init(void)
{
    g_cur = INPUT_NONE;
    g_prev = INPUT_NONE;
    g_retry_frames = PAD_RETRY_FRAMES;
    open_pad();
}

void input_poll(void)
{
    uint32_t cur = poll_pad();

    /* Additional sources, such as the USB HID mat, merge into cur here. */
    g_prev = g_cur;
    g_cur = cur;
}

uint32_t input_state(void)
{
    return g_cur;
}

uint32_t input_pressed(void)
{
    return g_cur & ~g_prev;
}
