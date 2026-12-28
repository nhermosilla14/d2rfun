#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <tamtypes.h>

#include "ps2/boot.h"
#include "ps2/testmode.h"

/* Read by the PCSX2 harness over PINE; keep both symbols non-static. */
volatile u32 g_test_done;
char g_test_result[2048];

#define TEST_TEXT_PATH "mass:/D2R/TEST.TXT"
#define TEST_RESULT_PATH "mass:/D2R/RESULT.TXT"
#define TEST_SCENARIO_LENGTH 64

enum test_state {
    TEST_STATE_OFF = 0,
    TEST_STATE_PENDING,
    TEST_STATE_DONE
};

static int g_state = TEST_STATE_OFF;
static char g_scenario[TEST_SCENARIO_LENGTH];
static char g_events[2048];

static int append_event(char *buffer, size_t capacity, int length, const char *format, ...)
{
    va_list args;
    int written;

    if (length < 0 || (size_t)length >= capacity) {
        return length;
    }
    va_start(args, format);
    written = vsnprintf(buffer + length, capacity - (size_t)length, format, args);
    va_end(args);
    if (written < 0) {
        return length;
    }
    if ((size_t)written >= capacity - (size_t)length) {
        return (int)capacity - 1;
    }
    return length + written;
}

static void trim_line(char *line)
{
    size_t length;
    size_t start = 0;

    while (line[start] == ' ' || line[start] == '\t') {
        start++;
    }
    if (start > 0) {
        memmove(line, line + start, strlen(line + start) + 1);
    }
    length = strlen(line);
    while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r' ||
                          line[length - 1] == ' ' || line[length - 1] == '\t')) {
        line[--length] = '\0';
    }
}

static void load_scenario(void)
{
    FILE *file = fopen(TEST_TEXT_PATH, "r");
    char line[128];

    if (!file) {
        return;
    }
    while (fgets(line, sizeof(line), file)) {
        trim_line(line);
        if (line[0] == '\0') {
            continue;
        }
        strncpy(g_scenario, line, sizeof(g_scenario) - 1);
        g_scenario[sizeof(g_scenario) - 1] = '\0';
        g_state = TEST_STATE_PENDING;
        break;
    }
    fclose(file);
}

static void build_boot_events(void)
{
    int index;
    int length = 0;

    length = append_event(g_events, sizeof(g_events), length, "screen=boot\n");
    length = append_event(g_events, sizeof(g_events), length, "boot=%s\n",
                          boot_ok() ? "ok" : "fail");
    for (index = 0; index < boot_module_count(); index++) {
        const struct boot_module_result *module = boot_module(index);
        if (!module) {
            continue;
        }
        if (module->ok) {
            length = append_event(g_events, sizeof(g_events), length, "mod_%s=ok\n",
                                  module->name);
        } else {
            length = append_event(g_events, sizeof(g_events), length,
                                  "mod_%s=fail(%d/%d)\n", module->name, module->id,
                                  module->result);
        }
    }
    append_event(g_events, sizeof(g_events), length, "usb=%s\n",
                 boot_usb_mounted() ? "mounted" : "missing");
}

static void finish_test(void)
{
    size_t length = strlen(g_events);
    FILE *file = fopen(TEST_RESULT_PATH, "wb");

    if (file) {
        fwrite(g_events, 1, length, file);
        fflush(file);
        fclose(file);
    }
    if (length >= sizeof(g_test_result)) {
        length = sizeof(g_test_result) - 1;
    }
    memcpy(g_test_result, g_events, length);
    g_test_result[length] = '\0';
    g_test_done = 1;
    g_state = TEST_STATE_DONE;
}

static void run_scenario(void)
{
    g_events[0] = '\0';
    if (strcmp(g_scenario, "boot") == 0) {
        build_boot_events();
    } else {
        append_event(g_events, sizeof(g_events), 0, "scenario_unknown=%s\n", g_scenario);
    }
    finish_test();
}

void testmode_init(void)
{
    g_test_done = 0;
    g_test_result[0] = '\0';
    g_scenario[0] = '\0';
    g_state = TEST_STATE_OFF;
    load_scenario();
}

void testmode_tick(void)
{
    if (g_state == TEST_STATE_PENDING) {
        run_scenario();
    }
}

int testmode_active(void)
{
    return g_state != TEST_STATE_OFF;
}

const char *testmode_scenario(void)
{
    return g_scenario;
}
