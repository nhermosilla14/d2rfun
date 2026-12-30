#include <stdio.h>
#include <string.h>

#include "ps2/settings.h"

static int tests_run;
static int failures;
static const char *current_test;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            printf("FAIL [%s] line %d: %s\n", current_test, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static void run_test(const char *name, void (*fn)(void))
{
    current_test = name;
    tests_run++;
    fn();
}

static void test_defaults(void)
{
    settings_init();
    CHECK(settings_count() >= 1);
    CHECK(strcmp(settings_label(SETTING_COUNTDOWN), "Countdown Time") == 0);
    CHECK(strcmp(settings_unit(SETTING_COUNTDOWN), "s") == 0);
    CHECK(settings_value(SETTING_COUNTDOWN) == 3);
    CHECK(settings_get(SETTING_COUNTDOWN) == 3);
    CHECK(settings_countdown_seconds() == 3);
    CHECK(settings_min_value(SETTING_COUNTDOWN) == 0);
    CHECK(settings_max_value(SETTING_COUNTDOWN) == 15);
    CHECK(settings_step(SETTING_COUNTDOWN) == 1);
}

static void test_adjust_and_clamp(void)
{
    settings_init();
    CHECK(settings_adjust(SETTING_COUNTDOWN, -1) == 2);
    CHECK(settings_countdown_seconds() == 2);
    CHECK(settings_adjust(SETTING_COUNTDOWN, 1) == 3);
    for (int i = 0; i < 40; i++) {
        CHECK(settings_adjust(SETTING_COUNTDOWN, 1) <= 15);
    }
    CHECK(settings_countdown_seconds() == 15);
    for (int i = 0; i < 40; i++) {
        CHECK(settings_adjust(SETTING_COUNTDOWN, -1) >= 0);
    }
    CHECK(settings_countdown_seconds() == 0);
    settings_init();
    CHECK(settings_countdown_seconds() == 3);
}

static void test_invalid_indexes(void)
{
    settings_init();
    CHECK(strcmp(settings_label(-1), "") == 0);
    CHECK(strcmp(settings_label(settings_count()), "") == 0);
    CHECK(settings_value(-1) == 0);
    CHECK(settings_value(settings_count()) == 0);
    CHECK(strcmp(settings_unit(-1), "") == 0);
    CHECK(settings_adjust(-1, 1) == 0);
    CHECK(settings_adjust(settings_count(), 1) == 0);
    CHECK(settings_get((SettingId)99) == 0);
    CHECK(settings_countdown_seconds() == 3);
}

int main(void)
{
    run_test("defaults", test_defaults);
    run_test("adjust_and_clamp", test_adjust_and_clamp);
    run_test("invalid_indexes", test_invalid_indexes);

    printf("%d tests run, %d failures\n", tests_run, failures);
    return failures == 0 ? 0 : 1;
}
