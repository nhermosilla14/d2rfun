#ifndef D2R_SETTINGS_H
#define D2R_SETTINGS_H

#include <stddef.h>

/* Default and valid range for the pre-song countdown setting (seconds). */
#define SETTINGS_COUNTDOWN_DEFAULT 3
#define SETTINGS_COUNTDOWN_MIN 0
#define SETTINGS_COUNTDOWN_MAX 15

typedef enum {
    SETTING_COUNTDOWN = 0,
    SETTING_COUNT
} SettingId;

/* Resets every setting to its default value. app_init calls this once. */
void settings_init(void);

/* Ordered list of configurable settings, rendered row by row. */
int settings_count(void);
const char *settings_label(int index);
int settings_value(int index);
const char *settings_unit(int index);
int settings_min_value(int index);
int settings_max_value(int index);
int settings_step(int index);

/* Adjusts setting index by direction (-1 or +1) steps, clamped to its range.
 * Returns the resulting value (0 for an invalid index). */
int settings_adjust(int index, int direction);

/* Typed getters used by gameplay. */
int settings_get(SettingId id);
int settings_countdown_seconds(void);

#endif
