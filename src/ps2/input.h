#ifndef D2R_PS2_INPUT_H
#define D2R_PS2_INPUT_H

#include <stdint.h>

/* Initializes the PS2 controller port and clears the edge state. */
void input_init(void);

/* Polls all input sources once per frame, updates held and fresh presses. */
void input_poll(void);

/* Semantic bits (core/input.h) currently held. */
uint32_t input_state(void);

/* Semantic bits pressed since the previous poll. */
uint32_t input_pressed(void);

/* Non-zero when the USB HID mat character device is open and readable. */
int input_hidpad_ready(void);

#endif
