#ifndef D2R_TESTMODE_H
#define D2R_TESTMODE_H

#include <stdint.h>

/* Test mode is active when mass:/D2R/TEST.TXT exists at boot. Its first
 * non-empty line names the scenario to run against the real game code. */
void testmode_init(void);
void testmode_tick(void);
int testmode_active(void);
const char *testmode_scenario(void);

/* Returns the synthetic fresh presses queued for the current frame and clears
 * them; later calls in the same frame return INPUT_NONE. */
uint32_t testmode_take_pressed(void);

#endif
