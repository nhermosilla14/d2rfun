#ifndef D2R_TESTMODE_H
#define D2R_TESTMODE_H

/* Test mode is active when mass:/D2R/TEST.TXT exists at boot. Its first
 * non-empty line names the scenario to run against the real game code. */
void testmode_init(void);
void testmode_tick(void);
int testmode_active(void);
const char *testmode_scenario(void);

#endif
