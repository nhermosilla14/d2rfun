#include <stdio.h>
#include <string.h>

#include "core/hidpad.h"
#include "core/input.h"

static int tests_run;
static int failures;
static const char *current_test;

static void fail_check(const char *expr, int line)
{
    printf("FAIL [%s] line %d: %s\n", current_test, line, expr);
    failures++;
}

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fail_check(#cond, __LINE__); \
        } \
    } while (0)

static void run_test(const char *name, void (*fn)(void))
{
    current_test = name;
    tests_run++;
    fn();
}

static void set_bytes(uint8_t raw[HIDPAD_REPORT_SIZE], const uint8_t bytes[8])
{
    memcpy(raw, bytes, HIDPAD_REPORT_SIZE);
}

static uint32_t decode_report(const uint8_t raw[HIDPAD_REPORT_SIZE])
{
    return hidpad_decode(raw);
}

static void test_idle_report(void)
{
    static const uint8_t idle[8] = {0x01, 0x7f, 0x7f, 0x7f, 0x7f, 0x0f, 0x00, 0x00};
    uint8_t report[8];

    set_bytes(report, idle);
    CHECK(decode_report(report) == INPUT_NONE);
    CHECK(hidpad_decode(NULL) == INPUT_NONE);
}

static void test_arrow_panels(void)
{
    static const struct {
        uint8_t byte5;
        uint32_t expected;
    } cases[] = {
        {0x1f, INPUT_UP},
        {0x2f, INPUT_DOWN},
        {0x4f, INPUT_LEFT},
        {0x8f, INPUT_RIGHT},
    };
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        uint8_t report[8] = {0x01, 0x7f, 0x7f, 0x7f, 0x7f, cases[i].byte5, 0x00, 0x00};

        CHECK(decode_report(report) == cases[i].expected);
    }
}

static void test_face_and_menu_buttons(void)
{
    static const struct {
        uint8_t byte6;
        uint32_t expected;
    } cases[] = {
        {0x01, INPUT_UP},
        {0x02, INPUT_LEFT},
        {0x04, INPUT_DOWN | INPUT_CONFIRM},
        {0x08, INPUT_RIGHT | INPUT_BACK},
        {0x10, INPUT_BACK | INPUT_SELECT},
        {0x20, INPUT_CONFIRM | INPUT_START},
    };
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        uint8_t report[8] = {0x01, 0x7f, 0x7f, 0x7f, 0x7f, 0x0f, cases[i].byte6, 0x00};

        CHECK(decode_report(report) == cases[i].expected);
    }
}

static void test_center_panel_ignored(void)
{
    uint8_t report[8] = {0x01, 0x7f, 0x7f, 0x7f, 0xff, 0x0f, 0x00, 0x00};

    CHECK(decode_report(report) == INPUT_NONE);
}

static void test_hat_switch(void)
{
    static const uint32_t expected[8] = {
        INPUT_UP,
        INPUT_UP | INPUT_RIGHT,
        INPUT_RIGHT,
        INPUT_DOWN | INPUT_RIGHT,
        INPUT_DOWN,
        INPUT_DOWN | INPUT_LEFT,
        INPUT_LEFT,
        INPUT_UP | INPUT_LEFT,
    };
    int hat;

    for (hat = 0; hat < 8; hat++) {
        uint8_t report[8] = {0x01, 0x7f, 0x7f, 0x7f, 0x7f, (uint8_t)hat, 0x00, 0x00};

        CHECK(decode_report(report) == expected[hat]);
    }
    for (hat = 8; hat < 16; hat++) {
        uint8_t report[8] = {0x01, 0x7f, 0x7f, 0x7f, 0x7f, (uint8_t)hat, 0x00, 0x00};

        CHECK(decode_report(report) == INPUT_NONE);
    }
}

static void test_combined_and_ignored_bytes(void)
{
    /* Right panel + down panel + cross + start at once. */
    uint8_t report[8] = {0x01, 0x7f, 0x7f, 0x7f, 0x7f, 0xaf, 0x24, 0x00};
    uint8_t other[8] = {0xff, 0x00, 0x00, 0x00, 0x7f, 0x0f, 0x00, 0xff};

    CHECK(decode_report(report) ==
          (INPUT_RIGHT | INPUT_DOWN | INPUT_CONFIRM | INPUT_START));
    /* Axis bytes and vendor bytes alone produce no input. */
    CHECK(decode_report(other) == INPUT_NONE);

    /* Hat plus face button combine. */
    {
        uint8_t mixed[8] = {0x01, 0x7f, 0x7f, 0x7f, 0x7f, 0x06, 0x04, 0x00};

        CHECK(decode_report(mixed) ==
              (INPUT_LEFT | INPUT_DOWN | INPUT_CONFIRM));
    }
}

static void test_held_report_is_stable(void)
{
    uint8_t report[8] = {0x01, 0x7f, 0x7f, 0x7f, 0x7f, 0x1f, 0x00, 0x00};

    CHECK(decode_report(report) == INPUT_UP);
    CHECK(decode_report(report) == INPUT_UP);
    CHECK(hidpad_decode(report) == decode_report(report));
}

int main(void)
{
    run_test("idle_report", test_idle_report);
    run_test("arrow_panels", test_arrow_panels);
    run_test("face_and_menu_buttons", test_face_and_menu_buttons);
    run_test("center_panel_ignored", test_center_panel_ignored);
    run_test("hat_switch", test_hat_switch);
    run_test("combined_and_ignored_bytes", test_combined_and_ignored_bytes);
    run_test("held_report_is_stable", test_held_report_is_stable);

    printf("%d tests run, %d failures\n", tests_run, failures);
    return failures ? 1 : 0;
}
