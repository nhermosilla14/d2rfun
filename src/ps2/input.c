#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include <libpad.h>

#include "core/hidpad.h"
#include "core/input.h"
#include "ps2/input.h"

#define PAD_PORT 0
#define PAD_SLOT 0
/* Frames between reopen attempts for an absent or unstable pad (~500 ms). */
#define PAD_RETRY_FRAMES 30

#define HIDPAD_DEVICE_PATH "d2rpad:state"
#define HIDPAD_STATE_SIZE 9

/* libpad requires a 64-byte aligned 256-byte transfer buffer. */
static char g_pad_buf[256] __attribute__((aligned(64)));
static struct padButtonStatus g_pad_status;
static int g_hidpad_fd = -1;
static int g_hidpad_retry_frames;
static uint32_t g_cur;
static uint32_t g_prev;
static int g_retry_frames;

static void open_pad(void)
{
    padInit(0);
    padPortOpen(PAD_PORT, PAD_SLOT, g_pad_buf);
}

static void open_hidpad(void)
{
    g_hidpad_fd = open(HIDPAD_DEVICE_PATH, O_RDONLY);
    if (g_hidpad_fd < 0) {
        g_hidpad_retry_frames = PAD_RETRY_FRAMES;
    }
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

static uint32_t poll_hidpad(void)
{
    uint8_t state[HIDPAD_STATE_SIZE];
    int got;

    if (g_hidpad_fd < 0) {
        if (g_hidpad_retry_frames <= 0) {
            open_hidpad();
        } else {
            g_hidpad_retry_frames--;
        }
        return INPUT_NONE;
    }
    got = (int)read(g_hidpad_fd, state, sizeof(state));
    if (got != (int)sizeof(state)) {
        close(g_hidpad_fd);
        g_hidpad_fd = -1;
        g_hidpad_retry_frames = PAD_RETRY_FRAMES;
        return INPUT_NONE;
    }
    if (!state[0]) {
        return INPUT_NONE;
    }
    return hidpad_decode(&state[1]);
}

void input_init(void)
{
    g_cur = INPUT_NONE;
    g_prev = INPUT_NONE;
    g_retry_frames = PAD_RETRY_FRAMES;
    g_hidpad_retry_frames = PAD_RETRY_FRAMES;
    open_pad();
    open_hidpad();
}

void input_poll(void)
{
    uint32_t cur = poll_pad() | poll_hidpad();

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

int input_hidpad_ready(void)
{
    return g_hidpad_fd >= 0;
}
