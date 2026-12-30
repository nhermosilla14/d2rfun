#include <stddef.h>

#include "ps2/settings.h"

typedef struct {
    const char *label;
    int value;
    int min_value;
    int max_value;
    int step;
    const char *unit;
} SettingItem;

static const SettingItem g_defaults[] = {
    { "Countdown Time", SETTINGS_COUNTDOWN_DEFAULT,
      SETTINGS_COUNTDOWN_MIN, SETTINGS_COUNTDOWN_MAX, 1, "s" },
};

static SettingItem g_items[sizeof(g_defaults) / sizeof(g_defaults[0])];

void settings_init(void)
{
    size_t i;

    for (i = 0; i < sizeof(g_items) / sizeof(g_items[0]); i++) {
        g_items[i] = g_defaults[i];
    }
}

static int valid_index(int index)
{
    return index >= 0 &&
           index < (int)(sizeof(g_items) / sizeof(g_items[0]));
}

int settings_count(void)
{
    return (int)(sizeof(g_items) / sizeof(g_items[0]));
}

const char *settings_label(int index)
{
    return valid_index(index) ? g_items[index].label : "";
}

int settings_value(int index)
{
    return valid_index(index) ? g_items[index].value : 0;
}

const char *settings_unit(int index)
{
    return valid_index(index) ? g_items[index].unit : "";
}

int settings_min_value(int index)
{
    return valid_index(index) ? g_items[index].min_value : 0;
}

int settings_max_value(int index)
{
    return valid_index(index) ? g_items[index].max_value : 0;
}

int settings_step(int index)
{
    return valid_index(index) ? g_items[index].step : 1;
}

int settings_adjust(int index, int direction)
{
    int value;

    if (!valid_index(index)) {
        return 0;
    }
    value = g_items[index].value + direction * g_items[index].step;
    if (value < g_items[index].min_value) {
        value = g_items[index].min_value;
    }
    if (value > g_items[index].max_value) {
        value = g_items[index].max_value;
    }
    g_items[index].value = value;
    return value;
}

int settings_get(SettingId id)
{
    if ((int)id < 0 || (int)id >= settings_count()) {
        return 0;
    }
    return g_items[id].value;
}

int settings_countdown_seconds(void)
{
    return settings_get(SETTING_COUNTDOWN);
}
