#ifndef D2R_HIDPAD_H
#define D2R_HIDPAD_H

#include <stdint.h>

#define HIDPAD_REPORT_SIZE 8

/* Snapshot published by the IOP driver through d2rpad:state. connected is 1
 * while the mat is attached and has sent at least one report. */
typedef struct {
    uint8_t connected;
    uint8_t raw[HIDPAD_REPORT_SIZE];
} HidpadState;

/* Maps one 8-byte DragonRise 0079:0011 input report to semantic input bits.
 * The report layout and physical panel mapping are documented in hidpad.c. */
uint32_t hidpad_decode(const uint8_t raw[HIDPAD_REPORT_SIZE]);

#endif
