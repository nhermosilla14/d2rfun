#include <stddef.h>
#include <stdint.h>

#include "core/hidpad.h"
#include "core/input.h"

/* DragonRise 0079:0011 USB dance mat report layout (observed on the physical
 * mat with raw HID reports):
 *
 *   byte 1..3  axes, constant 0x7f on the mat (ignored)
 *   byte 4     axis Y: 0x7f idle, bit 7 (0x80) set by the center panel
 *   byte 5     low nibble 0x0f hat switch (neutral 0x0f); high nibble arrow
 *              panels: 0x10 up, 0x20 down, 0x40 left, 0x80 right
 *   byte 6     buttons: 0x01 triangle, 0x02 square, 0x04 cross(x),
 *              0x08 circle, 0x10 select, 0x20 start
 *   byte 7     vendor (ignored)
 *   byte 0     constant 0x01 (ignored)
 *
 * Face buttons, Start and Select follow the PS2 controller bindings:
 * Square = left lane, Cross = down lane + confirm, Triangle = up lane,
 * Circle = right lane + back, Start = confirm/start and Select = back/select
 * so they navigate menus and abort gameplay like the controller. The center
 * panel acts as confirm. Panels report held state only; input_pressed() turns
 * held changes into single fresh presses, so holding a panel never repeats
 * menu actions.
 *
 * Idle report: 01 7f 7f 7f 7f 0f 00 00 */
#define HIDPAD_BYTE_Y 4
#define HIDPAD_BYTE_ARROWS 5
#define HIDPAD_BYTE_BUTTONS 6

#define HIDPAD_Y_CENTER 0x80

#define HIDPAD_ARROW_UP 0x10
#define HIDPAD_ARROW_DOWN 0x20
#define HIDPAD_ARROW_LEFT 0x40
#define HIDPAD_ARROW_RIGHT 0x80

#define HIDPAD_BTN_TRIANGLE 0x01
#define HIDPAD_BTN_SQUARE 0x02
#define HIDPAD_BTN_CROSS 0x04
#define HIDPAD_BTN_CIRCLE 0x08
#define HIDPAD_BTN_SELECT 0x10
#define HIDPAD_BTN_START 0x20

static uint32_t decode_hat(uint8_t hat)
{
    /* Low nibble of byte 5 is the HID hat switch (0..7); 0x0f is neutral on
     * this mat. */
    switch (hat & 0x0F) {
    case 0:
        return INPUT_UP;
    case 1:
        return INPUT_UP | INPUT_RIGHT;
    case 2:
        return INPUT_RIGHT;
    case 3:
        return INPUT_DOWN | INPUT_RIGHT;
    case 4:
        return INPUT_DOWN;
    case 5:
        return INPUT_DOWN | INPUT_LEFT;
    case 6:
        return INPUT_LEFT;
    case 7:
        return INPUT_UP | INPUT_LEFT;
    default:
        return INPUT_NONE;
    }
}

uint32_t hidpad_decode(const uint8_t raw[HIDPAD_REPORT_SIZE])
{
    uint32_t state;
    uint8_t arrows;
    uint8_t buttons;

    if (!raw) {
        return INPUT_NONE;
    }
    state = decode_hat(raw[HIDPAD_BYTE_ARROWS]);
    arrows = raw[HIDPAD_BYTE_ARROWS] & 0xF0;
    if (arrows & HIDPAD_ARROW_UP) {
        state |= INPUT_UP;
    }
    if (arrows & HIDPAD_ARROW_DOWN) {
        state |= INPUT_DOWN;
    }
    if (arrows & HIDPAD_ARROW_LEFT) {
        state |= INPUT_LEFT;
    }
    if (arrows & HIDPAD_ARROW_RIGHT) {
        state |= INPUT_RIGHT;
    }
    if (raw[HIDPAD_BYTE_Y] & HIDPAD_Y_CENTER) {
        state |= INPUT_CONFIRM;
    }

    buttons = raw[HIDPAD_BYTE_BUTTONS];
    if (buttons & HIDPAD_BTN_TRIANGLE) {
        state |= INPUT_UP;
    }
    if (buttons & HIDPAD_BTN_SQUARE) {
        state |= INPUT_LEFT;
    }
    if (buttons & HIDPAD_BTN_CROSS) {
        state |= INPUT_DOWN | INPUT_CONFIRM;
    }
    if (buttons & HIDPAD_BTN_CIRCLE) {
        state |= INPUT_RIGHT | INPUT_BACK;
    }
    if (buttons & HIDPAD_BTN_SELECT) {
        state |= INPUT_BACK | INPUT_SELECT;
    }
    if (buttons & HIDPAD_BTN_START) {
        state |= INPUT_CONFIRM | INPUT_START;
    }
    return state;
}
