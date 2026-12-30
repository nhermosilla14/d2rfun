#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/simfile.h"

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

#define CHECK_NEAR(actual, expected, eps) \
    do { \
        float _a = (actual); \
        float _e = (expected); \
        if (!(fabsf(_a - _e) <= (eps))) { \
            printf("FAIL [%s] line %d: %s = %.5f, expected %.5f\n", \
                   current_test, __LINE__, #actual, (double)_a, (double)_e); \
            failures++; \
        } \
    } while (0)

static void run_test(const char *name, void (*fn)(void))
{
    current_test = name;
    tests_run++;
    fn();
}

static SimError parse_str(const char *text, Chart *c)
{
    return sim_parse(text, strlen(text), c);
}

static Chart chart;

static const char *const SIMPLE_CHART =
    "#TITLE:Test Song;\n"
    "#ARTIST:Test Artist;\n"
    "#MUSIC:song.ogg;\n"
    "#OFFSET:0;\n"
    "#BPMS:0=120;\n"
    "#STOPS:;\n"
    "#NOTES:\n"
    "     dance-single:\n"
    "     :\n"
    "     Easy:\n"
    "     1:\n"
    "     0,0,0,0,0:\n"
    "1000\n"
    "0100\n"
    "0010\n"
    "0001\n"
    ";\n";

static const char *const NOTES_FIELD =
    "#NOTES:dance-single::Easy:1:0,0,0,0,0:";

static SimError parse_offset(const char *value, Chart *c)
{
    char text[512];
    snprintf(text, sizeof text,
             "#TITLE:t;#MUSIC:m.ogg;#OFFSET:%s;#BPMS:0=120;%s\n1000\n;",
             value, NOTES_FIELD);
    return parse_str(text, c);
}

static SimError parse_bpms(const char *value, Chart *c)
{
    char text[1024];
    snprintf(text, sizeof text,
             "#TITLE:t;#MUSIC:m.ogg;#BPMS:%s;%s\n1000\n;",
             value, NOTES_FIELD);
    return parse_str(text, c);
}

static SimError parse_stops(const char *value, Chart *c)
{
    char text[1024];
    snprintf(text, sizeof text,
             "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;#STOPS:%s;%s\n1000\n;",
             value, NOTES_FIELD);
    return parse_str(text, c);
}

static void test_metadata_and_music_basename(void)
{
    const char *text =
        "#TITLE:  My Song  ;\n"
        "#ARTIST:  Some Artist  ;\n"
        "#MUSIC:audio/foo.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(strcmp(chart.title, "My Song") == 0);
    CHECK(strcmp(chart.artist, "Some Artist") == 0);
    CHECK(strcmp(chart.music, "foo.ogg") == 0);

    const char *windows =
        "#TITLE:t;\n"
        "#ARTIST:a;\n"
        "#MUSIC:audio\\foo.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(windows, &chart) == SIM_OK);
    CHECK(strcmp(chart.music, "foo.ogg") == 0);

    const char *deep =
        "#TITLE:t;\n"
        "#ARTIST:a;\n"
        "#MUSIC:packs/mix/audio/bar.wav;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(deep, &chart) == SIM_OK);
    CHECK(strcmp(chart.music, "bar.wav") == 0);
}

static void test_default_offset_and_offset_sign(void)
{
    const char *no_offset =
        "#TITLE:t;\n"
        "#ARTIST:a;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n0100\n;";
    CHECK(parse_str(no_offset, &chart) == SIM_OK);
    CHECK(chart.offset == 0.0f);
    CHECK_NEAR(chart_beat_to_time(&chart, 0.0f), 0.0f, 1e-6f);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-6f);

    CHECK(parse_offset("0.25", &chart) == SIM_OK);
    CHECK_NEAR(chart.offset, 0.25f, 1e-6f);
    /* Beat 0 occurs at second -OFFSET. */
    CHECK_NEAR(chart_beat_to_time(&chart, 0.0f), -0.25f, 1e-6f);
    CHECK_NEAR(chart.notes[0].time, -0.25f, 1e-6f);

    CHECK(parse_offset("-0.5", &chart) == SIM_OK);
    CHECK_NEAR(chart.offset, -0.5f, 1e-6f);
    CHECK_NEAR(chart_beat_to_time(&chart, 0.0f), 0.5f, 1e-6f);
    CHECK_NEAR(chart.notes[0].time, 0.5f, 1e-6f);
    /* Beats before 0 extrapolate with the first BPM and no stops. */
    CHECK_NEAR(chart_beat_to_time(&chart, -1.0f), 0.0f, 1e-6f);
}

static void test_constant_bpm_notes(void)
{
    CHECK(parse_str(SIMPLE_CHART, &chart) == SIM_OK);
    CHECK(strcmp(chart.title, "Test Song") == 0);
    CHECK(strcmp(chart.artist, "Test Artist") == 0);
    CHECK(strcmp(chart.music, "song.ogg") == 0);
    CHECK(chart.offset == 0.0f);
    CHECK(chart.bpm_count == 1);
    CHECK_NEAR(chart.bpms[0].beat, 0.0f, 1e-6f);
    CHECK_NEAR(chart.bpms[0].bpm, 120.0f, 1e-6f);
    CHECK(chart.stop_count == 0);
    CHECK(chart.note_count == 4);
    CHECK(chart.skipped_symbols == 0);
    for (int i = 0; i < chart.note_count; i++) {
        CHECK(chart.notes[i].state == NOTE_UNJUDGED);
        CHECK(chart.notes[i].lane == (uint8_t)i);
        CHECK_NEAR(chart.notes[i].time, (float)i * 0.5f, 1e-5f);
        CHECK_NEAR(chart.notes[i].end_time, (float)i * 0.5f, 1e-5f);
        CHECK(chart.notes[i].offset == 0.0f);
        CHECK(chart.notes[i].life == 0.0f);
        CHECK(chart.notes[i].kind == NOTE_KIND_TAP);
        CHECK(chart.notes[i].hold_state == HOLD_IDLE);
        CHECK(chart.notes[i].keysound_index == -1);
    }
    CHECK(chart.keysound_file_count == 0);
    CHECK(chart.keysound_event_count == 0);
    CHECK_NEAR(chart_beat_to_time(&chart, 8.0f), 4.0f, 1e-5f);
}

static void test_multiple_bpm_segments(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#ARTIST:a;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120,4=240;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "0000\n"
        "0000\n"
        "1000\n"
        "0000\n"
        ",\n"
        "1000\n"
        "0000\n"
        "0000\n"
        "1000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 3);
    CHECK_NEAR(chart.notes[0].time, 1.0f, 1e-5f);  /* beat 2 at 120 BPM */
    CHECK_NEAR(chart.notes[1].time, 2.0f, 1e-5f);  /* beat 4 at 240 BPM */
    CHECK_NEAR(chart.notes[2].time, 2.75f, 1e-5f); /* beat 7 at 240 BPM */
    CHECK_NEAR(chart_beat_to_time(&chart, 5.0f), 2.25f, 1e-5f);

    /* Out-of-order listing is sorted and duplicate beats keep the last entry. */
    CHECK(parse_bpms("8=240,0=120,8=180", &chart) == SIM_OK);
    CHECK(chart.bpm_count == 2);
    CHECK_NEAR(chart.bpms[0].beat, 0.0f, 1e-6f);
    CHECK_NEAR(chart.bpms[0].bpm, 120.0f, 1e-6f);
    CHECK_NEAR(chart.bpms[1].beat, 8.0f, 1e-6f);
    CHECK_NEAR(chart.bpms[1].bpm, 180.0f, 1e-6f);

    /* A first segment above beat 0 still sets the BPM at beat 0. */
    CHECK(parse_bpms("8=150", &chart) == SIM_OK);
    CHECK_NEAR(chart_beat_to_time(&chart, 4.0f), 1.6f, 1e-5f);

    /* Segments with beat <= 0 only set the starting BPM. */
    CHECK(parse_bpms("-4=60,0=120,4=60", &chart) == SIM_OK);
    CHECK(chart.bpm_count == 3);
    CHECK_NEAR(chart_beat_to_time(&chart, 2.0f), 1.0f, 1e-5f);
    CHECK_NEAR(chart_beat_to_time(&chart, 4.0f), 2.0f, 1e-5f);
    CHECK_NEAR(chart_beat_to_time(&chart, 8.0f), 6.0f, 1e-5f);
}

static void test_stops(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#ARTIST:a;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#STOPS:0=1.0,2=0.5,2=0.25,-4=5.0;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "1000\n"
        "1000\n"
        "1000\n"
        "1000\n"
        ",\n"
        "1000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.stop_count == 2);
    CHECK_NEAR(chart.stops[0].beat, 0.0f, 1e-6f);
    CHECK_NEAR(chart.stops[0].seconds, 1.0f, 1e-6f);
    CHECK_NEAR(chart.stops[1].beat, 2.0f, 1e-6f);
    CHECK_NEAR(chart.stops[1].seconds, 0.75f, 1e-6f);
    CHECK(chart.note_count == 5);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);  /* beat 0, not delayed */
    CHECK_NEAR(chart.notes[1].time, 1.5f, 1e-5f);  /* beat 1, stop at 0 */
    CHECK_NEAR(chart.notes[2].time, 2.0f, 1e-5f);  /* beat 2, not delayed */
    CHECK_NEAR(chart.notes[3].time, 3.25f, 1e-5f); /* beat 3, stops at 0 and 2 */
    CHECK_NEAR(chart.notes[4].time, 3.75f, 1e-5f); /* beat 4 */
    CHECK_NEAR(chart_beat_to_time(&chart, -1.0f), -0.5f, 1e-5f);

    /* Stops are sorted; multiple mid-chart stops accumulate. */
    CHECK(parse_stops("8=1.0,4=0.5", &chart) == SIM_OK);
    CHECK(chart.stop_count == 2);
    CHECK_NEAR(chart.stops[0].beat, 4.0f, 1e-6f);
    CHECK_NEAR(chart.stops[1].beat, 8.0f, 1e-6f);
    CHECK_NEAR(chart_beat_to_time(&chart, 4.0f), 2.0f, 1e-5f);
    CHECK_NEAR(chart_beat_to_time(&chart, 8.0f), 4.5f, 1e-5f);
    CHECK_NEAR(chart_beat_to_time(&chart, 9.0f), 6.0f, 1e-5f);

    /* Only negative-beat stops leaves no events. */
    CHECK(parse_stops("-1=2.0", &chart) == SIM_OK);
    CHECK(chart.stop_count == 0);
    CHECK_NEAR(chart_beat_to_time(&chart, 2.0f), 1.0f, 1e-5f);
}

static void build_rows_chart(char *buf, size_t size, int rows)
{
    size_t used = 0;
    used += (size_t)snprintf(buf + used, size - used,
                             "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;%s",
                             NOTES_FIELD);
    for (int i = 0; i < rows; i++) {
        used += (size_t)snprintf(buf + used, size - used, "1000%s",
                                 i + 1 < rows ? "\n" : "");
    }
    snprintf(buf + used, size - used, ";");
}

static void test_row_counts(void)
{
    static char text[8192];
    const int counts[] = { 4, 8, 16, 12, 24 };
    for (size_t k = 0; k < sizeof counts / sizeof counts[0]; k++) {
        int rows = counts[k];
        build_rows_chart(text, sizeof text, rows);
        CHECK(parse_str(text, &chart) == SIM_OK);
        CHECK(chart.note_count == rows);
        for (int i = 0; i < rows; i++) {
            float beat = (float)i * (4.0f / (float)rows);
            CHECK_NEAR(chart.notes[i].time, beat * 0.5f, 1e-4f);
            CHECK(chart.notes[i].lane == 0);
        }
    }
}

static void test_chords_and_lanes(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#ARTIST:a;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "1111\n"
        ",\n"
        "1001\n"
        ",\n"
        "0110\n"
        ",\n"
        "1\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 9);
    for (int i = 0; i < 4; i++) {
        CHECK(chart.notes[i].lane == (uint8_t)i);
        CHECK_NEAR(chart.notes[i].time, 0.0f, 1e-6f);
    }
    CHECK(chart.notes[4].lane == 0);
    CHECK(chart.notes[5].lane == 3);
    CHECK_NEAR(chart.notes[4].time, 2.0f, 1e-6f);
    CHECK_NEAR(chart.notes[5].time, 2.0f, 1e-6f);
    CHECK(chart.notes[6].lane == 1);
    CHECK(chart.notes[7].lane == 2);
    CHECK_NEAR(chart.notes[6].time, 4.0f, 1e-6f);
    CHECK_NEAR(chart.notes[7].time, 4.0f, 1e-6f);
    CHECK(chart.notes[8].lane == 0);
    CHECK_NEAR(chart.notes[8].time, 6.0f, 1e-6f);
}

static void test_unsupported_symbols(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#ARTIST:a;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "1000\n"
        "2000\n"
        "3XLM\n"
        "0001\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 5);
    CHECK(chart.skipped_symbols == 1);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-6f);
    CHECK(chart.notes[0].kind == NOTE_KIND_TAP);
    CHECK_NEAR(chart.notes[0].end_time, 0.0f, 1e-6f);
    CHECK(chart.notes[1].lane == 0);
    CHECK(chart.notes[1].kind == NOTE_KIND_HOLD);
    CHECK_NEAR(chart.notes[1].time, 0.5f, 1e-6f);
    CHECK_NEAR(chart.notes[1].end_time, 1.0f, 1e-6f);
    CHECK(chart.notes[1].hold_state == HOLD_IDLE);
    CHECK(chart.notes[1].life == 0.0f);
    CHECK(chart.notes[1].offset == 0.0f);
    CHECK(chart.notes[2].lane == 2);
    CHECK(chart.notes[2].kind == NOTE_KIND_LIFT);
    CHECK_NEAR(chart.notes[2].time, 1.0f, 1e-6f);
    CHECK_NEAR(chart.notes[2].end_time, 1.0f, 1e-6f);
    CHECK(chart.notes[2].state == NOTE_UNJUDGED);
    CHECK(chart.notes[2].hold_state == HOLD_IDLE);
    CHECK(chart.notes[3].lane == 3);
    CHECK(chart.notes[3].kind == NOTE_KIND_MINE);
    CHECK_NEAR(chart.notes[3].time, 1.0f, 1e-6f);
    CHECK_NEAR(chart.notes[3].end_time, 1.0f, 1e-6f);
    CHECK(chart.notes[3].state == NOTE_UNJUDGED);
    CHECK(chart.notes[4].lane == 3);
    CHECK(chart.notes[4].kind == NOTE_KIND_TAP);
    CHECK_NEAR(chart.notes[4].time, 1.5f, 1e-6f);
}

static void test_hold_parser_mapping(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120,4=240;\n"
        "#STOPS:2=1.0;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "2000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ",\n"
        "3000\n"
        "0100\n"
        "0000\n"
        "0000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 2);
    CHECK(chart.skipped_symbols == 0);
    CHECK(chart.notes[0].kind == NOTE_KIND_HOLD);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);
    CHECK_NEAR(chart.notes[0].end_time, 3.0f, 1e-5f);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK(chart.notes[0].hold_state == HOLD_IDLE);
    CHECK(chart.notes[1].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[1].lane == 1);
    CHECK_NEAR(chart.notes[1].time, 3.25f, 1e-5f);
    CHECK_NEAR(chart.notes[1].end_time, 3.25f, 1e-5f);
}

static void test_hold_parser_unmatched_and_dropped(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "2000\n"
        "0300\n"
        "0X00\n"
        "1000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 1);
    CHECK(chart.skipped_symbols == 3);
    CHECK(chart.notes[0].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, 1.5f, 1e-6f);
    CHECK_NEAR(chart.notes[0].end_time, 1.5f, 1e-6f);
}

static void test_hold_parser_superseded_and_order(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "2000\n"
        "1000\n"
        "2000\n"
        "3000\n"
        ",\n"
        "0200\n"
        "0200\n"
        "0300\n"
        "0001\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 4);
    CHECK(chart.skipped_symbols == 2);

    CHECK(chart.notes[0].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, 0.5f, 1e-6f);

    CHECK(chart.notes[1].kind == NOTE_KIND_HOLD);
    CHECK(chart.notes[1].lane == 0);
    CHECK_NEAR(chart.notes[1].time, 1.0f, 1e-6f);
    CHECK_NEAR(chart.notes[1].end_time, 1.5f, 1e-6f);

    CHECK(chart.notes[2].kind == NOTE_KIND_HOLD);
    CHECK(chart.notes[2].lane == 1);
    CHECK_NEAR(chart.notes[2].time, 2.5f, 1e-6f);
    CHECK_NEAR(chart.notes[2].end_time, 3.0f, 1e-6f);

    CHECK(chart.notes[3].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[3].lane == 3);
    CHECK_NEAR(chart.notes[3].time, 3.5f, 1e-6f);
}

static void test_roll_parser_mapping_and_shared_tail(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120,4=240;\n"
        "#STOPS:2=1.0;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "2000\n"
        "0400\n"
        "0000\n"
        "0000\n"
        ",\n"
        "0000\n"
        "0000\n"
        "0000\n"
        "3300\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 2);
    CHECK(chart.skipped_symbols == 0);
    CHECK(chart.notes[0].kind == NOTE_KIND_HOLD);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);
    CHECK_NEAR(chart.notes[0].end_time, 3.75f, 1e-5f);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK(chart.notes[0].hold_state == HOLD_IDLE);
    CHECK(chart.notes[1].kind == NOTE_KIND_ROLL);
    CHECK(chart.notes[1].lane == 1);
    CHECK_NEAR(chart.notes[1].time, 0.5f, 1e-5f);
    CHECK_NEAR(chart.notes[1].end_time, 3.75f, 1e-5f);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(chart.notes[1].hold_state == HOLD_IDLE);
}

static void test_roll_parser_superseding_and_order(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "4000\n"
        "2000\n"
        "0400\n"
        "4000\n"
        ",\n"
        "3000\n"
        "0300\n"
        "0000\n"
        "1000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 3);
    CHECK(chart.skipped_symbols == 2);

    CHECK(chart.notes[0].kind == NOTE_KIND_ROLL);
    CHECK(chart.notes[0].lane == 1);
    CHECK_NEAR(chart.notes[0].time, 1.0f, 1e-6f);
    CHECK_NEAR(chart.notes[0].end_time, 2.5f, 1e-6f);

    CHECK(chart.notes[1].kind == NOTE_KIND_ROLL);
    CHECK(chart.notes[1].lane == 0);
    CHECK_NEAR(chart.notes[1].time, 1.5f, 1e-6f);
    CHECK_NEAR(chart.notes[1].end_time, 2.0f, 1e-6f);

    CHECK(chart.notes[2].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[2].lane == 0);
    CHECK_NEAR(chart.notes[2].time, 3.5f, 1e-6f);
}

static void test_roll_parser_unclosed_and_unmatched(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "0400\n"
        "3000\n"
        "0000\n"
        "1000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 1);
    CHECK(chart.skipped_symbols == 2);
    CHECK(chart.notes[0].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, 1.5f, 1e-6f);
}

static void test_keysound_suffix_parsing(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "1[5]0[9]0[1]0\n"
        "2[32767]4[12]F[30]0\n"
        "3[7]3[8]0[2]0\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 4);
    CHECK(chart.skipped_symbols == 0);
    CHECK(chart.keysound_event_count == 0);
    CHECK(chart.keysound_file_count == 0);

    CHECK(chart.notes[0].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[0].lane == 0);
    CHECK(chart.notes[0].keysound_index == 5);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);

    CHECK(chart.notes[1].kind == NOTE_KIND_HOLD);
    CHECK(chart.notes[1].lane == 0);
    CHECK(chart.notes[1].keysound_index == 32767);
    CHECK_NEAR(chart.notes[1].time, 0.6666667f, 1e-5f);
    CHECK_NEAR(chart.notes[1].end_time, 1.3333334f, 1e-5f);

    CHECK(chart.notes[2].kind == NOTE_KIND_ROLL);
    CHECK(chart.notes[2].lane == 1);
    CHECK(chart.notes[2].keysound_index == 12);
    CHECK_NEAR(chart.notes[2].time, 0.6666667f, 1e-5f);
    CHECK_NEAR(chart.notes[2].end_time, 1.3333334f, 1e-5f);

    CHECK(chart.notes[3].kind == NOTE_KIND_FAKE);
    CHECK(chart.notes[3].lane == 2);
    CHECK(chart.notes[3].keysound_index == 30);
    CHECK_NEAR(chart.notes[3].time, 0.6666667f, 1e-5f);
    CHECK_NEAR(chart.notes[3].end_time, 0.6666667f, 1e-5f);
    CHECK(chart.notes[3].state == NOTE_UNJUDGED);
    CHECK(chart.notes[3].hold_state == HOLD_IDLE);
}

static void test_keysound_suffix_malformed_and_columns(void)
{
    const char *malformed =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "1[]1[12x]1[32768]1[123\n"
        ";";
    CHECK(parse_str(malformed, &chart) == SIM_OK);
    CHECK(chart.note_count == 4);
    CHECK(chart.skipped_symbols == 0);
    for (int i = 0; i < 4; i++) {
        CHECK(chart.notes[i].kind == NOTE_KIND_TAP);
        CHECK(chart.notes[i].lane == (uint8_t)i);
        CHECK(chart.notes[i].keysound_index == -1);
        CHECK_NEAR(chart.notes[i].time, 0.0f, 1e-6f);
    }

    const char *five =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "1[0]1[1]1[2]1[3]1[4]\n"
        ";";
    CHECK(parse_str(five, &chart) == SIM_ERR_SYNTAX);
}

static void test_keysound_tag_and_multichart_copy(void)
{
    const char *text =
        "#TITLE:Multi;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#KEYSOUNDS: click.wav , beep.ogg ,, ;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "1[7]K[2]\n"
        ";\n"
        "#NOTES:dance-single::Hard:2:0,0,0,0,0:\n"
        "01[3]0K\n"
        ";\n";
    static Chart charts[2];
    int count = 0;

    CHECK(sim_parse_charts(text, strlen(text), charts, 2, &count) == SIM_OK);
    CHECK(count == 2);
    for (int i = 0; i < 2; i++) {
        CHECK(charts[i].keysound_file_count == 2);
        CHECK(strcmp(charts[i].keysound_files[0], "click.wav") == 0);
        CHECK(strcmp(charts[i].keysound_files[1], "beep.ogg") == 0);
    }
    CHECK(strcmp(charts[0].difficulty, "Easy") == 0);
    CHECK(charts[0].note_count == 1);
    CHECK(charts[0].notes[0].keysound_index == 7);
    CHECK(charts[0].keysound_event_count == 1);
    CHECK(charts[0].keysound_events[0].index == 2);
    CHECK(strcmp(charts[1].difficulty, "Hard") == 0);
    CHECK(charts[1].note_count == 1);
    CHECK(charts[1].notes[0].keysound_index == 3);
    CHECK(charts[1].keysound_event_count == 1);
    CHECK(charts[1].keysound_events[0].index == -1);

    const char *absent =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(absent, &chart) == SIM_OK);
    CHECK(chart.keysound_file_count == 0);

    const char *empty =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;#KEYSOUNDS: , , ;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(empty, &chart) == SIM_OK);
    CHECK(chart.keysound_file_count == 0);

    const char *bad_tag =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;#KEYSOUNDS:click.wav";
    CHECK(parse_str(bad_tag, &chart) == SIM_ERR_SYNTAX);
}

static void test_keysound_tag_limit(void)
{
    static char text[4096];
    size_t used = 0;

    used += (size_t)snprintf(text + used, sizeof text - used,
                             "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;#KEYSOUNDS:");
    for (int i = 0; i < 18; i++) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%sks%d",
                                 i == 0 ? "" : ",", i);
    }
    snprintf(text + used, sizeof text - used,
             ";#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n;");
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.keysound_file_count == 16);
    CHECK(strcmp(chart.keysound_files[0], "ks0") == 0);
    CHECK(strcmp(chart.keysound_files[15], "ks15") == 0);
}

static void test_keysound_events_and_mapping(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120,4=240;\n"
        "#STOPS:2=1.0;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "K[4]1[3]K0\n"
        "0000\n"
        "0K[7]00\n"
        "0000\n"
        ",\n"
        "K000\n"
        "K[9]00\n"
        "0000\n"
        "0000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.skipped_symbols == 0);
    CHECK(chart.note_count == 1);
    CHECK(chart.notes[0].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[0].lane == 1);
    CHECK(chart.notes[0].keysound_index == 3);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);

    CHECK(chart.keysound_event_count == 5);
    CHECK(chart.keysound_events[0].index == 4);
    CHECK_NEAR(chart.keysound_events[0].time, 0.0f, 1e-5f);
    CHECK(chart.keysound_events[1].index == -1);
    CHECK_NEAR(chart.keysound_events[1].time, 0.0f, 1e-5f);
    CHECK(chart.keysound_events[2].index == 7);
    CHECK_NEAR(chart.keysound_events[2].time, 1.0f, 1e-5f);
    CHECK(chart.keysound_events[3].index == -1);
    CHECK_NEAR(chart.keysound_events[3].time, 3.0f, 1e-5f);
    CHECK(chart.keysound_events[4].index == 9);
    CHECK_NEAR(chart.keysound_events[4].time, 3.25f, 1e-5f);
}

static void build_keysound_rows_chart(char *buf, size_t size, int events)
{
    size_t used = 0;

    used += (size_t)snprintf(buf + used, size - used,
                             "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;%s\n",
                             NOTES_FIELD);
    for (int i = 0; i < events; i++) {
        used += (size_t)snprintf(buf + used, size - used, "K\n");
    }
    snprintf(buf + used, size - used, ";");
}

static void test_keysound_event_limit(void)
{
    static char text[4096];

    build_keysound_rows_chart(text, sizeof text, SIM_MAX_KEYSOUND_EVENTS);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.keysound_event_count == SIM_MAX_KEYSOUND_EVENTS);
    CHECK(chart.note_count == 0);

    build_keysound_rows_chart(text, sizeof text, SIM_MAX_KEYSOUND_EVENTS + 1);
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_EVENTS);
}

static void test_fake_parser(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "F[1]000\n"
        "2000\n"
        "0F[2]00\n"
        "3000\n"
        ",\n"
        "000F\n"
        "1000\n"
        "0000\n"
        "0000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 5);
    CHECK(chart.skipped_symbols == 0);

    CHECK(chart.notes[0].kind == NOTE_KIND_FAKE);
    CHECK(chart.notes[0].lane == 0);
    CHECK(chart.notes[0].keysound_index == 1);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-6f);
    CHECK_NEAR(chart.notes[0].end_time, 0.0f, 1e-6f);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK(chart.notes[0].hold_state == HOLD_IDLE);

    CHECK(chart.notes[1].kind == NOTE_KIND_HOLD);
    CHECK(chart.notes[1].lane == 0);
    CHECK(chart.notes[1].keysound_index == -1);
    CHECK_NEAR(chart.notes[1].time, 0.5f, 1e-6f);
    CHECK_NEAR(chart.notes[1].end_time, 1.5f, 1e-6f);

    CHECK(chart.notes[2].kind == NOTE_KIND_FAKE);
    CHECK(chart.notes[2].lane == 1);
    CHECK(chart.notes[2].keysound_index == 2);
    CHECK_NEAR(chart.notes[2].time, 1.0f, 1e-6f);

    CHECK(chart.notes[3].kind == NOTE_KIND_FAKE);
    CHECK(chart.notes[3].lane == 3);
    CHECK(chart.notes[3].keysound_index == -1);
    CHECK_NEAR(chart.notes[3].time, 2.0f, 1e-6f);

    CHECK(chart.notes[4].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[4].lane == 0);
    CHECK_NEAR(chart.notes[4].time, 2.5f, 1e-6f);
}

static void build_dense_fake_chart(char *buf, size_t size, int measures)
{
    size_t used = 0;

    used += (size_t)snprintf(buf + used, size - used,
                             "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;%s\n",
                             NOTES_FIELD);
    for (int m = 0; m < measures; m++) {
        if (m > 0) {
            used += (size_t)snprintf(buf + used, size - used, ",\n");
        }
        used += (size_t)snprintf(buf + used, size - used, "FFFF");
    }
    snprintf(buf + used, size - used, ";");
}

static void test_fake_limit(void)
{
    static char text[65536];

    build_dense_fake_chart(text, sizeof text, CHART_MAX_NOTES / 4);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == CHART_MAX_NOTES);
    CHECK(chart.notes[CHART_MAX_NOTES - 1].kind == NOTE_KIND_FAKE);
    CHECK(chart.notes[CHART_MAX_NOTES - 1].lane == 3);

    build_dense_fake_chart(text, sizeof text, CHART_MAX_NOTES / 4 + 1);
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_NOTES);
}

static void test_lift_parser(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120,4=240;\n"
        "#STOPS:2=1.0;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "L[3]000\n"
        "2000\n"
        "0L[8]00\n"
        "3000\n"
        ",\n"
        "000L\n"
        "1000\n"
        "0000\n"
        "0000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 5);
    CHECK(chart.skipped_symbols == 0);

    CHECK(chart.notes[0].kind == NOTE_KIND_LIFT);
    CHECK(chart.notes[0].lane == 0);
    CHECK(chart.notes[0].keysound_index == 3);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);
    CHECK_NEAR(chart.notes[0].end_time, 0.0f, 1e-5f);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK(chart.notes[0].hold_state == HOLD_IDLE);

    CHECK(chart.notes[1].kind == NOTE_KIND_HOLD);
    CHECK(chart.notes[1].lane == 0);
    CHECK_NEAR(chart.notes[1].time, 0.5f, 1e-5f);
    CHECK_NEAR(chart.notes[1].end_time, 2.5f, 1e-5f);

    CHECK(chart.notes[2].kind == NOTE_KIND_LIFT);
    CHECK(chart.notes[2].lane == 1);
    CHECK(chart.notes[2].keysound_index == 8);
    CHECK_NEAR(chart.notes[2].time, 1.0f, 1e-5f);
    CHECK_NEAR(chart.notes[2].end_time, 1.0f, 1e-5f);

    CHECK(chart.notes[3].kind == NOTE_KIND_LIFT);
    CHECK(chart.notes[3].lane == 3);
    CHECK(chart.notes[3].keysound_index == -1);
    CHECK_NEAR(chart.notes[3].time, 3.0f, 1e-5f);
    CHECK_NEAR(chart.notes[3].end_time, 3.0f, 1e-5f);

    CHECK(chart.notes[4].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[4].lane == 0);
    CHECK_NEAR(chart.notes[4].time, 3.25f, 1e-5f);
}

static void build_dense_lift_chart(char *buf, size_t size, int measures)
{
    size_t used = 0;

    used += (size_t)snprintf(buf + used, size - used,
                             "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;%s\n",
                             NOTES_FIELD);
    for (int m = 0; m < measures; m++) {
        if (m > 0) {
            used += (size_t)snprintf(buf + used, size - used, ",\n");
        }
        used += (size_t)snprintf(buf + used, size - used, "LLLL");
    }
    snprintf(buf + used, size - used, ";");
}

static void test_lift_limit(void)
{
    static char text[65536];

    build_dense_lift_chart(text, sizeof text, CHART_MAX_NOTES / 4);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == CHART_MAX_NOTES);
    CHECK(chart.notes[CHART_MAX_NOTES - 1].kind == NOTE_KIND_LIFT);
    CHECK(chart.notes[CHART_MAX_NOTES - 1].lane == 3);

    build_dense_lift_chart(text, sizeof text, CHART_MAX_NOTES / 4 + 1);
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_NOTES);
}

static void test_mine_parser(void)
{
    const char *text =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120,4=240;\n"
        "#STOPS:2=1.0;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "M[4]000\n"
        "2000\n"
        "0M[9]00\n"
        "3000\n"
        ",\n"
        "000M\n"
        "L[7]000\n"
        "0000\n"
        "0000\n"
        ";";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 5);
    CHECK(chart.skipped_symbols == 0);

    CHECK(chart.notes[0].kind == NOTE_KIND_MINE);
    CHECK(chart.notes[0].lane == 0);
    CHECK(chart.notes[0].keysound_index == 4);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);
    CHECK_NEAR(chart.notes[0].end_time, 0.0f, 1e-5f);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK(chart.notes[0].hold_state == HOLD_IDLE);

    CHECK(chart.notes[1].kind == NOTE_KIND_HOLD);
    CHECK(chart.notes[1].lane == 0);
    CHECK_NEAR(chart.notes[1].time, 0.5f, 1e-5f);
    CHECK_NEAR(chart.notes[1].end_time, 2.5f, 1e-5f);

    CHECK(chart.notes[2].kind == NOTE_KIND_MINE);
    CHECK(chart.notes[2].lane == 1);
    CHECK(chart.notes[2].keysound_index == 9);
    CHECK_NEAR(chart.notes[2].time, 1.0f, 1e-5f);
    CHECK_NEAR(chart.notes[2].end_time, 1.0f, 1e-5f);

    CHECK(chart.notes[3].kind == NOTE_KIND_MINE);
    CHECK(chart.notes[3].lane == 3);
    CHECK(chart.notes[3].keysound_index == -1);
    CHECK_NEAR(chart.notes[3].time, 3.0f, 1e-5f);
    CHECK_NEAR(chart.notes[3].end_time, 3.0f, 1e-5f);

    CHECK(chart.notes[4].kind == NOTE_KIND_LIFT);
    CHECK(chart.notes[4].lane == 0);
    CHECK(chart.notes[4].keysound_index == 7);
    CHECK_NEAR(chart.notes[4].time, 3.25f, 1e-5f);
    CHECK_NEAR(chart.notes[4].end_time, 3.25f, 1e-5f);
}

static void build_dense_mine_chart(char *buf, size_t size, int measures)
{
    size_t used = 0;

    used += (size_t)snprintf(buf + used, size - used,
                             "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;%s\n",
                             NOTES_FIELD);
    for (int m = 0; m < measures; m++) {
        if (m > 0) {
            used += (size_t)snprintf(buf + used, size - used, ",\n");
        }
        used += (size_t)snprintf(buf + used, size - used, "MMMM");
    }
    snprintf(buf + used, size - used, ";");
}

static void test_mine_limit(void)
{
    static char text[65536];

    build_dense_mine_chart(text, sizeof text, CHART_MAX_NOTES / 4);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == CHART_MAX_NOTES);
    CHECK(chart.notes[CHART_MAX_NOTES - 1].kind == NOTE_KIND_MINE);
    CHECK(chart.notes[CHART_MAX_NOTES - 1].lane == 3);

    build_dense_mine_chart(text, sizeof text, CHART_MAX_NOTES / 4 + 1);
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_NOTES);
}

static void test_comments_crlf_and_final_line(void)
{
    const char *text =
        "// header comment\r\n"
        "#TITLE:Commented;\r\n"
        "// between tags\r\n"
        "#ARTIST:Someone;\r\n"
        "#MUSIC:audio/foo.ogg;\r\n"
        "#BPMS:0=120; // bpm comment\r\n"
        "#STOPS:;\r\n"
        "#JUNK:bar; // ignored\r\n"
        "#NOTES:\r\n"
        "  // chart comment\r\n"
        "  dance-single:\r\n"
        "  :\r\n"
        "  Easy:\r\n"
        "  1:\r\n"
        "  0,0,0,0,0:\r\n"
        "  1000 // row comment\r\n"
        "  0000\r\n"
        "  0100\r\n"
        "  // comment; with semicolon\r\n"
        "  0010\r\n"
        "  ;";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(strcmp(chart.title, "Commented") == 0);
    CHECK(strcmp(chart.music, "foo.ogg") == 0);
    CHECK(chart.note_count == 3);
    CHECK(chart.skipped_symbols == 0);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-6f);
    CHECK(chart.notes[1].lane == 1);
    CHECK_NEAR(chart.notes[1].time, 1.0f, 1e-6f);
    CHECK(chart.notes[2].lane == 2);
    CHECK_NEAR(chart.notes[2].time, 1.5f, 1e-6f);

    /* Final row without a newline and without a trailing line after ';'. */
    const char *no_newline =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n0100;";
    CHECK(parse_str(no_newline, &chart) == SIM_OK);
    CHECK(chart.note_count == 2);
    CHECK_NEAR(chart.notes[1].time, 1.0f, 1e-6f);
}

static void test_lowercase_tags_and_unknown_tags(void)
{
    const char *text =
        "#title:Lower;\n"
        "#Artist:Case;\n"
        "#music:sound.ogg;\n"
        "#offset:0.5;\n"
        "#bpms:0=120;\n"
        "#StOpS:;\n"
        "#SUBTITLE:ignored subtitle;\n"
        "#SAMPLE_START:1.5;\n"
        "#notes:\n"
        "  DANCE-SINGLE:\n"
        "  :\n"
        "  Easy:\n"
        "  1:\n"
        "  0,0,0,0,0:\n"
        "  1000\n"
        "  0001\n"
        ";\n"
        "#BGCHANGES:0=-1;\n"
        "#FOO:trailing junk;";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(strcmp(chart.title, "Lower") == 0);
    CHECK(strcmp(chart.artist, "Case") == 0);
    CHECK(strcmp(chart.music, "sound.ogg") == 0);
    CHECK_NEAR(chart.offset, 0.5f, 1e-6f);
    CHECK(chart.note_count == 2);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, -0.5f, 1e-6f);
    CHECK(chart.notes[1].lane == 3);
    CHECK_NEAR(chart.notes[1].time, 0.5f, 1e-6f);
}

static void test_first_dance_single_chart_used(void)
{
    const char *text =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:double::Easy:1:0,0,0,0,0:\n1111\n;\n"
        "#NOTES:dance-single::Medium:1:0,0,0,0,0:\n1000\n0100\n;\n"
        "#NOTES:dance-single::Hard:1:0,0,0,0,0:\n1111\n;\n";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 2);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-6f);
    CHECK(chart.notes[1].lane == 1);
    CHECK_NEAR(chart.notes[1].time, 1.0f, 1e-6f);
}

static void test_empty_trailing_measures_ignored(void)
{
    const char *text =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "1000\n"
        "0000\n"
        ",\n"
        "\n"
        ",\n"
        "0000\n"
        "0000\n"
        ",\n"
        ",;";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 1);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-6f);
}

static void test_missing_required_parts(void)
{
    const char *no_music =
        "#TITLE:t;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(no_music, &chart) == SIM_ERR_NO_MUSIC);

    const char *empty_music =
        "#TITLE:t;#MUSIC:audio/;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(empty_music, &chart) == SIM_ERR_NO_MUSIC);

    const char *no_chart =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;#NOTES:double::Easy:1:0,0,0,0,0:\n"
        "1000\n;";
    CHECK(parse_str(no_chart, &chart) == SIM_ERR_NO_CHART);

    const char *no_notes =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;";
    CHECK(parse_str(no_notes, &chart) == SIM_ERR_NO_CHART);

    const char *no_bpm =
        "#TITLE:t;#MUSIC:m.ogg;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(no_bpm, &chart) == SIM_ERR_NO_BPM);

    const char *empty_bpms =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:;#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "1000\n;";
    CHECK(parse_str(empty_bpms, &chart) == SIM_ERR_NO_BPM);
}

static void test_bad_values(void)
{
    CHECK(parse_offset("abc", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_offset("", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_offset("1.0xyz", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_bpms("0=0", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_bpms("0=-120", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_bpms("0=120,4=0", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_bpms("0=120,4=x", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_bpms("0", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_bpms("=120", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_bpms("nan=120", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_bpms("0=inf", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_stops("0=abc", &chart) == SIM_ERR_BAD_VALUE);
    CHECK(parse_stops("0", &chart) == SIM_ERR_BAD_VALUE);
}

static void test_syntax_errors(void)
{
    const char *missing_semi =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120";
    CHECK(parse_str(missing_semi, &chart) == SIM_ERR_SYNTAX);

    const char *truncated_notes =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n1000\n01";
    CHECK(parse_str(truncated_notes, &chart) == SIM_ERR_SYNTAX);

    const char *missing_colon = "#TITLE;";
    CHECK(parse_str(missing_colon, &chart) == SIM_ERR_SYNTAX);

    const char *short_notes_block =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single:Easy:1:0,0,0,0,0:;";
    CHECK(parse_str(short_notes_block, &chart) == SIM_ERR_SYNTAX);

    const char *long_row =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n10000\n;";
    CHECK(parse_str(long_row, &chart) == SIM_ERR_SYNTAX);

    CHECK(sim_parse(NULL, 0, &chart) == SIM_ERR_SYNTAX);
    CHECK(sim_parse(SIMPLE_CHART, strlen(SIMPLE_CHART), NULL) ==
          SIM_ERR_SYNTAX);
}

static void build_dense_chart(char *buf, size_t size, int measures)
{
    size_t used = 0;
    used += (size_t)snprintf(buf + used, size - used,
                             "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;%s",
                             NOTES_FIELD);
    for (int m = 0; m < measures; m++) {
        if (m > 0) {
            used += (size_t)snprintf(buf + used, size - used, ",\n");
        }
        used += (size_t)snprintf(buf + used, size - used, "1111");
    }
    snprintf(buf + used, size - used, ";");
}

static void test_note_limit(void)
{
    static char text[65536];
    build_dense_chart(text, sizeof text, CHART_MAX_NOTES / 4);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == CHART_MAX_NOTES);
    CHECK(chart.notes[CHART_MAX_NOTES - 1].lane == 3);

    build_dense_chart(text, sizeof text, CHART_MAX_NOTES / 4 + 1);
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_NOTES);
}

static void build_event_chart(char *buf, size_t size, const char *tag,
                              int count)
{
    size_t used = 0;
    used += (size_t)snprintf(buf + used, size - used,
                             "#TITLE:t;#MUSIC:m.ogg;");
    if (strcmp(tag, "BPMS") != 0) {
        used += (size_t)snprintf(buf + used, size - used, "#BPMS:0=120;");
    }
    used += (size_t)snprintf(buf + used, size - used, "#%s:", tag);
    for (int i = 0; i < count; i++) {
        if (i > 0) {
            used += (size_t)snprintf(buf + used, size - used, ",");
        }
        if (strcmp(tag, "BPMS") == 0) {
            used += (size_t)snprintf(buf + used, size - used, "%d=120", i);
        } else {
            used += (size_t)snprintf(buf + used, size - used, "%d=0.5", i);
        }
    }
    used += (size_t)snprintf(buf + used, size - used, ";");
    snprintf(buf + used, size - used, "%s\n1000\n;", NOTES_FIELD);
}

static void test_event_limits(void)
{
    static char text[65536];

    build_event_chart(text, sizeof text, "BPMS", SIM_MAX_BPM_SEGMENTS);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.bpm_count == SIM_MAX_BPM_SEGMENTS);

    build_event_chart(text, sizeof text, "BPMS", SIM_MAX_BPM_SEGMENTS + 1);
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_EVENTS);

    build_event_chart(text, sizeof text, "STOPS", SIM_MAX_STOPS);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.stop_count == SIM_MAX_STOPS);

    build_event_chart(text, sizeof text, "STOPS", SIM_MAX_STOPS + 1);
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_EVENTS);
}

static void test_text_size_limit(void)
{
    static char big[SIM_MAX_TEXT_SIZE + 1];
    memset(big, ' ', sizeof big);
    CHECK(sim_parse(big, sizeof big, &chart) == SIM_ERR_TOO_LARGE);

    size_t len = strlen(SIMPLE_CHART);
    memcpy(big, SIMPLE_CHART, len);
    CHECK(sim_parse(big, SIM_MAX_TEXT_SIZE, &chart) == SIM_OK);
    CHECK(chart.note_count == 4);
}

static void test_text_truncation(void)
{
    static char text[2048];
    char long_title[SIM_TITLE_LEN + 40];
    char long_artist[SIM_ARTIST_LEN + 40];
    char long_music[SIM_MUSIC_NAME_LEN + 40];
    for (size_t i = 0; i < sizeof long_title - 1; i++) {
        long_title[i] = 't';
        long_artist[i] = 'a';
        long_music[i] = 'm';
    }
    long_title[sizeof long_title - 1] = '\0';
    long_artist[sizeof long_artist - 1] = '\0';
    long_music[sizeof long_music - 1] = '\0';

    snprintf(text, sizeof text,
             "#TITLE:%s;#ARTIST:%s;#MUSIC:%s;#BPMS:0=120;%s\n1000\n;",
             long_title, long_artist, long_music, NOTES_FIELD);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(strlen(chart.title) == SIM_TITLE_LEN - 1);
    CHECK(strlen(chart.artist) == SIM_ARTIST_LEN - 1);
    CHECK(strlen(chart.music) == SIM_MUSIC_NAME_LEN - 1);

    char dir[200];
    memset(dir, 'd', sizeof dir - 1);
    dir[sizeof dir - 1] = '\0';
    snprintf(text, sizeof text,
             "#TITLE:t;#ARTIST:a;#MUSIC:%s/song.ogg;#BPMS:0=120;%s\n1000\n;",
             dir, NOTES_FIELD);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(strcmp(chart.music, "song.ogg") == 0);
}

static Chart chart_set[SIM_MAX_CHARTS];

static void test_single_chart_difficulty_and_meter(void)
{
    const char *text =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Hard:7:0,0,0,0,0:\n1000\n0100\n;";
    int count = -1;

    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(strcmp(chart.difficulty, "Hard") == 0);
    CHECK(chart.meter == 7);
    CHECK(sim_parse_charts(text, strlen(text), chart_set, SIM_MAX_CHARTS,
                           &count) == SIM_OK);
    CHECK(count == 1);
    CHECK(strcmp(chart_set[0].difficulty, "Hard") == 0);
    CHECK(chart_set[0].meter == 7);

    const char *empty_header =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::::0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(empty_header, &chart) == SIM_OK);
    CHECK(chart.difficulty[0] == '\0');
    CHECK(chart.meter == 0);

    const char *bad_meter =
        "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:abc:0,0,0,0,0:\n1000\n;";
    CHECK(parse_str(bad_meter, &chart) == SIM_OK);
    CHECK(strcmp(chart.difficulty, "Easy") == 0);
    CHECK(chart.meter == 0);
}

static void test_multiple_charts_ordering_and_metadata(void)
{
    const char *text =
        "#TITLE:Multi Song;\n"
        "#ARTIST:Multi Artist;\n"
        "#MUSIC:audio/song.wav;\n"
        "#OFFSET:0.25;\n"
        "#BPMS:0=120,4=240;\n"
        "#STOPS:2=0.5;\n"
        "#NOTES:\n"
        "     dance-single:\n"
        "     :\n"
        "     Edit:\n"
        "     15:\n"
        "     0,0,0,0,0:\n"
        "0010\n"
        ";\n"
        "#NOTES:\n"
        "     dance-single:\n"
        "     :\n"
        "     Hard:\n"
        "     8:\n"
        "     0,0,0,0,0:\n"
        "1111\n"
        ";\n"
        "#NOTES:\n"
        "     pump-single:\n"
        "     :\n"
        "     Easy:\n"
        "     1:\n"
        "     0,0,0,0,0:\n"
        "1000\n"
        ";\n"
        "#NOTES:\n"
        "     dance-single:\n"
        "     :\n"
        "     Mystery:\n"
        "     3:\n"
        "     0,0,0,0,0:\n"
        "0001\n"
        ";\n"
        "#NOTES:\n"
        "     dance-single:\n"
        "     :\n"
        "     Beginner:\n"
        "     1:\n"
        "     0,0,0,0,0:\n"
        "1000\n"
        "0100\n"
        ";\n"
        "#NOTES:\n"
        "     dance-single:\n"
        "     :\n"
        "     Challenge:\n"
        "     12:\n"
        "     0,0,0,0,0:\n"
        "0100\n"
        ";\n";
    int count = 0;

    CHECK(sim_parse_charts(text, strlen(text), chart_set, SIM_MAX_CHARTS,
                           &count) == SIM_OK);
    CHECK(count == 5);
    CHECK(strcmp(chart_set[0].difficulty, "Beginner") == 0);
    CHECK(strcmp(chart_set[1].difficulty, "Hard") == 0);
    CHECK(strcmp(chart_set[2].difficulty, "Challenge") == 0);
    CHECK(strcmp(chart_set[3].difficulty, "Edit") == 0);
    CHECK(strcmp(chart_set[4].difficulty, "Mystery") == 0);
    CHECK(chart_set[0].meter == 1);
    CHECK(chart_set[1].meter == 8);
    CHECK(chart_set[2].meter == 12);
    CHECK(chart_set[3].meter == 15);
    CHECK(chart_set[4].meter == 3);

    CHECK(chart_set[0].note_count == 2);
    CHECK(chart_set[1].note_count == 4);
    CHECK(chart_set[2].note_count == 1);
    CHECK(chart_set[3].note_count == 1);
    CHECK(chart_set[4].note_count == 1);
    CHECK(chart_set[4].notes[0].lane == 3);

    for (int i = 0; i < count; i++) {
        CHECK(strcmp(chart_set[i].title, "Multi Song") == 0);
        CHECK(strcmp(chart_set[i].artist, "Multi Artist") == 0);
        CHECK(strcmp(chart_set[i].music, "song.wav") == 0);
        CHECK_NEAR(chart_set[i].offset, 0.25f, 1e-6f);
        CHECK(chart_set[i].bpm_count == 2);
        CHECK_NEAR(chart_set[i].bpms[1].bpm, 240.0f, 1e-6f);
        CHECK(chart_set[i].stop_count == 1);
        CHECK_NEAR(chart_set[i].stops[0].seconds, 0.5f, 1e-6f);
    }
    CHECK_NEAR(chart_set[0].notes[0].time, -0.25f, 1e-5f);
    CHECK_NEAR(chart_set[0].notes[1].time, 0.75f, 1e-5f);
    CHECK_NEAR(chart_set[1].notes[0].time, -0.25f, 1e-5f);
}

static void test_multiple_charts_limit(void)
{
    static char text[16384];
    size_t used = 0;
    int count = -1;

    used += (size_t)snprintf(text + used, sizeof text - used,
                             "#TITLE:t;#MUSIC:m.ogg;#BPMS:0=120;");
    for (int i = 0; i < SIM_MAX_CHARTS + 2; i++) {
        used += (size_t)snprintf(
            text + used, sizeof text - used,
            "#NOTES:dance-single::Hard:%d:0,0,0,0,0:\n1000\n;", i + 1);
    }
    CHECK(sim_parse_charts(text, used, chart_set, SIM_MAX_CHARTS, &count) ==
          SIM_OK);
    CHECK(count == SIM_MAX_CHARTS);
    CHECK(chart_set[SIM_MAX_CHARTS - 1].meter == SIM_MAX_CHARTS);

    CHECK(sim_parse_charts(text, used, chart_set, 2, &count) == SIM_OK);
    CHECK(count == 2);
    CHECK(chart_set[0].meter == 1);
    CHECK(chart_set[1].meter == 2);

    CHECK(sim_parse_charts(text, used, chart_set, 0, &count) == SIM_ERR_SYNTAX);
    CHECK(count == 0);
    CHECK(sim_parse_charts(NULL, 0, chart_set, SIM_MAX_CHARTS, &count) ==
          SIM_ERR_SYNTAX);
    CHECK(count == 0);
    CHECK(sim_parse_charts(text, used, NULL, SIM_MAX_CHARTS, &count) ==
          SIM_ERR_SYNTAX);
    CHECK(sim_parse_charts(text, used, chart_set, SIM_MAX_CHARTS, NULL) ==
          SIM_ERR_SYNTAX);
}

static void test_ssc_global_metadata_and_raw_notes(void)
{
    const char *text =
        "// header comment\r\n"
        "#VERSION:0.83;\r\n"
        "#TITLE:  Ssc Song  ;\r\n"
        "#ARTIST:  Ssc Artist  ;\r\n"
        "#MUSIC:audio\\ssc.ogg;\r\n"
        "#OFFSET:0.25;\r\n"
        "#BPMS:0=120,4=240;\r\n"
        "#STOPS:2=0.5;\r\n"
        "#KEYSOUNDS: click.wav , beep.ogg ,;\r\n"
        "#SUBTITLE:ignored;\r\n"
        "#DELAYS:4=1.0;\r\n"
        "#NOTEDATA:;\r\n"
        "#STEPSTYPE:dance-single;\r\n"
        "#DIFFICULTY:Hard;\r\n"
        "#METER:8;\r\n"
        "#NOTES:\r\n"
        "1000\r\n"
        "0100\r\n"
        ",\r\n"
        "0010\r\n"
        "0001\r\n"
        ";\r\n";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(strcmp(chart.title, "Ssc Song") == 0);
    CHECK(strcmp(chart.artist, "Ssc Artist") == 0);
    CHECK(strcmp(chart.music, "ssc.ogg") == 0);
    CHECK_NEAR(chart.offset, 0.25f, 1e-6f);
    CHECK(chart.bpm_count == 2);
    CHECK_NEAR(chart.bpms[0].bpm, 120.0f, 1e-6f);
    CHECK_NEAR(chart.bpms[1].bpm, 240.0f, 1e-6f);
    CHECK(chart.stop_count == 1);
    CHECK_NEAR(chart.stops[0].beat, 2.0f, 1e-6f);
    CHECK_NEAR(chart.stops[0].seconds, 0.5f, 1e-6f);
    CHECK(chart.keysound_file_count == 2);
    CHECK(strcmp(chart.keysound_files[0], "click.wav") == 0);
    CHECK(strcmp(chart.keysound_files[1], "beep.ogg") == 0);
    CHECK(strcmp(chart.difficulty, "Hard") == 0);
    CHECK(chart.meter == 8);
    CHECK(chart.note_count == 4);
    CHECK(chart.skipped_symbols == 0);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, -0.25f, 1e-5f);
    CHECK(chart.notes[1].lane == 1);
    CHECK_NEAR(chart.notes[1].time, 0.75f, 1e-5f);
    CHECK(chart.notes[2].lane == 2);
    CHECK_NEAR(chart.notes[2].time, 2.25f, 1e-5f);
    CHECK(chart.notes[3].lane == 3);
    CHECK_NEAR(chart.notes[3].time, 2.75f, 1e-5f);
}

static void test_ssc_chart_blocks_filtering_and_order(void)
{
    const char *text =
        "#VERSION:0.83;\n"
        "#TITLE:Multi Ssc;\n"
        "#ARTIST:Ssc Artist;\n"
        "#MUSIC:audio/song.wav;\n"
        "#OFFSET:0.25;\n"
        "#BPMS:0=120;\n"
        "#KEYSOUNDS:k1.wav,k2.wav;\n"
        "#NOTES:\n"
        "  dance-single:\n"
        "  :\n"
        "  Beginner:\n"
        "  99:\n"
        "  0,0,0,0,0:\n"
        "9999\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:pump-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:1;\n"
        "#NOTES:\n"
        "1000\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Edit;\n"
        "#METER:15;\n"
        "#NOTES:\n"
        "0010\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Hard;\n"
        "#METER:9;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Hard;\n"
        "#METER:8;\n"
        "#NOTES:\n"
        "1[2]111\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:pump-single;\n"
        "#DIFFICULTY:Medium;\n"
        "#METER:5;\n"
        "#NOTES:\n"
        "1111\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Mystery;\n"
        "#METER:3;\n"
        "#NOTES:\n"
        "0001\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Beginner;\n"
        "#METER:1;\n"
        "#NOTES:\n"
        "1000\n"
        "0100\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Challenge;\n"
        "#METER:12;\n"
        "#NOTES:\n"
        "0100\n"
        ";\n";
    int count = 0;

    CHECK(sim_parse_charts(text, strlen(text), chart_set, SIM_MAX_CHARTS,
                           &count) == SIM_OK);
    CHECK(count == 5);
    CHECK(strcmp(chart_set[0].difficulty, "Beginner") == 0);
    CHECK(strcmp(chart_set[1].difficulty, "Hard") == 0);
    CHECK(strcmp(chart_set[2].difficulty, "Challenge") == 0);
    CHECK(strcmp(chart_set[3].difficulty, "Edit") == 0);
    CHECK(strcmp(chart_set[4].difficulty, "Mystery") == 0);
    CHECK(chart_set[0].meter == 1);
    CHECK(chart_set[1].meter == 8);
    CHECK(chart_set[2].meter == 12);
    CHECK(chart_set[3].meter == 15);
    CHECK(chart_set[4].meter == 3);
    CHECK(chart_set[0].note_count == 2);
    CHECK(chart_set[1].note_count == 4);
    CHECK(chart_set[2].note_count == 1);
    CHECK(chart_set[3].note_count == 1);
    CHECK(chart_set[4].note_count == 1);
    CHECK(chart_set[1].notes[0].keysound_index == 2);
    CHECK(chart_set[4].notes[0].lane == 3);
    for (int i = 0; i < count; i++) {
        CHECK(strcmp(chart_set[i].title, "Multi Ssc") == 0);
        CHECK(strcmp(chart_set[i].artist, "Ssc Artist") == 0);
        CHECK(strcmp(chart_set[i].music, "song.wav") == 0);
        CHECK(chart_set[i].keysound_file_count == 2);
        CHECK(strcmp(chart_set[i].keysound_files[1], "k2.wav") == 0);
        CHECK_NEAR(chart_set[i].offset, 0.25f, 1e-6f);
    }

    /* sim_parse returns the first parsed dance-single chart, not a sorted one. */
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(strcmp(chart.difficulty, "Edit") == 0);
    CHECK(chart.meter == 15);
    CHECK(chart.note_count == 1);
    CHECK(chart.notes[0].lane == 2);
}

static void test_ssc_split_timing_overrides_and_fallback(void)
{
    const char *text =
        "#VERSION:0.83;\n"
        "#TITLE:Split;\n"
        "#ARTIST:Artist;\n"
        "#MUSIC:audio.wav;\n"
        "#OFFSET:0.5;\n"
        "#BPMS:0=120;\n"
        "#STOPS:4=1.0;\n"
        "#KEYSOUNDS:click.wav;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Hard;\n"
        "#METER:8;\n"
        "#BPMS:0=60;\n"
        "#NOTES:\n"
        "1000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ",\n"
        "1000\n"
        "K100\n"
        "1000\n"
        "1000\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:2;\n"
        "#OFFSET:0;\n"
        "#BPMS:0=120;\n"
        "#STOPS:;\n"
        "#NOTES:\n"
        "1000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ",\n"
        "K[3]000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Medium;\n"
        "#METER:5;\n"
        "#NOTES:\n"
        "1000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ",\n"
        "1000\n"
        "1000\n"
        "0000\n"
        "0000\n"
        ";\n";
    int count = 0;

    CHECK(sim_parse_charts(text, strlen(text), chart_set, SIM_MAX_CHARTS,
                           &count) == SIM_OK);
    CHECK(count == 3);
    CHECK(strcmp(chart_set[0].difficulty, "Easy") == 0);
    CHECK(strcmp(chart_set[1].difficulty, "Medium") == 0);
    CHECK(strcmp(chart_set[2].difficulty, "Hard") == 0);

    /* Easy overrides offset, BPMs and stops. */
    CHECK_NEAR(chart_set[0].offset, 0.0f, 1e-6f);
    CHECK(chart_set[0].bpm_count == 1);
    CHECK_NEAR(chart_set[0].bpms[0].bpm, 120.0f, 1e-6f);
    CHECK(chart_set[0].stop_count == 0);
    CHECK(chart_set[0].note_count == 1);
    CHECK_NEAR(chart_set[0].notes[0].time, 0.0f, 1e-5f);
    CHECK(chart_set[0].keysound_event_count == 1);
    CHECK(chart_set[0].keysound_events[0].index == 3);
    CHECK_NEAR(chart_set[0].keysound_events[0].time, 2.0f, 1e-5f);

    /* Medium has no chart timing tags and inherits all globals. */
    CHECK_NEAR(chart_set[1].offset, 0.5f, 1e-6f);
    CHECK(chart_set[1].bpm_count == 1);
    CHECK_NEAR(chart_set[1].bpms[0].bpm, 120.0f, 1e-6f);
    CHECK(chart_set[1].stop_count == 1);
    CHECK_NEAR(chart_set[1].stops[0].seconds, 1.0f, 1e-6f);
    CHECK(chart_set[1].note_count == 3);
    CHECK_NEAR(chart_set[1].notes[0].time, -0.5f, 1e-5f);
    CHECK_NEAR(chart_set[1].notes[1].time, 1.5f, 1e-5f);
    CHECK_NEAR(chart_set[1].notes[2].time, 3.0f, 1e-5f);

    /* Hard overrides BPMs and inherits global offset and stops. */
    CHECK_NEAR(chart_set[2].offset, 0.5f, 1e-6f);
    CHECK(chart_set[2].bpm_count == 1);
    CHECK_NEAR(chart_set[2].bpms[0].bpm, 60.0f, 1e-6f);
    CHECK(chart_set[2].stop_count == 1);
    CHECK_NEAR(chart_set[2].stops[0].beat, 4.0f, 1e-6f);
    CHECK(chart_set[2].note_count == 5);
    CHECK_NEAR(chart_set[2].notes[0].time, -0.5f, 1e-5f);
    CHECK_NEAR(chart_set[2].notes[1].time, 3.5f, 1e-5f);
    CHECK_NEAR(chart_set[2].notes[2].time, 5.5f, 1e-5f);
    CHECK_NEAR(chart_set[2].notes[3].time, 6.5f, 1e-5f);
    CHECK_NEAR(chart_set[2].notes[4].time, 7.5f, 1e-5f);
    CHECK(chart_set[2].keysound_event_count == 1);
    CHECK_NEAR(chart_set[2].keysound_events[0].time, 5.5f, 1e-5f);
    for (int i = 0; i < count; i++) {
        CHECK(chart_set[i].keysound_file_count == 1);
        CHECK(strcmp(chart_set[i].keysound_files[0], "click.wav") == 0);
    }
}

static void test_ssc_version_threshold_ignores_chart_timing(void)
{
    const char *old_version =
        "#VERSION:0.69;\n"
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#OFFSET:0.25;\n"
        "#BPMS:0=120;\n"
        "#STOPS:;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:1;\n"
        "#OFFSET:1.0;\n"
        "#BPMS:0=240;\n"
        "#STOPS:0=2.0;\n"
        "#NOTES:\n"
        "1000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ",\n"
        "1000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ";\n";
    CHECK(parse_str(old_version, &chart) == SIM_OK);
    CHECK_NEAR(chart.offset, 0.25f, 1e-6f);
    CHECK_NEAR(chart.bpms[0].bpm, 120.0f, 1e-6f);
    CHECK(chart.stop_count == 0);
    CHECK_NEAR(chart.notes[0].time, -0.25f, 1e-5f);
    CHECK_NEAR(chart.notes[1].time, 1.75f, 1e-5f);

    const char *invalid_version =
        "#VERSION:abc;\n"
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#OFFSET:0;\n"
        "#BPMS:0=120;\n"
        "#STOPS:;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:1;\n"
        "#OFFSET:1.0;\n"
        "#BPMS:0=240;\n"
        "#STOPS:0=2.0;\n"
        "#NOTES:\n"
        "1000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ",\n"
        "1000\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ";\n";
    CHECK(parse_str(invalid_version, &chart) == SIM_OK);
    CHECK_NEAR(chart.offset, 0.0f, 1e-6f);
    CHECK_NEAR(chart.bpms[0].bpm, 120.0f, 1e-6f);
    CHECK(chart.stop_count == 0);
    CHECK_NEAR(chart.notes[1].time, 2.0f, 1e-5f);

    const char *absent_version =
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#STOPS:;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:1;\n"
        "#OFFSET:0.5;\n"
        "#NOTES:\n"
        "1000\n"
        ";\n";
    CHECK(parse_str(absent_version, &chart) == SIM_OK);
    CHECK_NEAR(chart.offset, 0.0f, 1e-6f);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);
}

static void test_ssc_chart_only_bpms_and_empty_overrides(void)
{
    const char *chart_only =
        "#VERSION:0.83;\n"
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Hard;\n"
        "#METER:8;\n"
        "#BPMS:0=120;\n"
        "#NOTES:\n"
        "1000\n"
        ";\n";
    CHECK(parse_str(chart_only, &chart) == SIM_OK);
    CHECK(chart.bpm_count == 1);
    CHECK_NEAR(chart.bpms[0].bpm, 120.0f, 1e-6f);
    CHECK(chart.note_count == 1);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);

    const char *absent_global_bpms =
        "#VERSION:0.83;\n"
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Hard;\n"
        "#METER:8;\n"
        "#BPMS:0=180;\n"
        "#NOTES:\n"
        "1000\n"
        "0100\n"
        ",\n"
        "0010\n"
        ";\n";
    CHECK(parse_str(absent_global_bpms, &chart) == SIM_OK);
    CHECK(chart.bpm_count == 1);
    CHECK_NEAR(chart.bpms[0].bpm, 180.0f, 1e-6f);
    CHECK(chart.note_count == 3);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);
    CHECK_NEAR(chart.notes[1].time, 2.0f * 60.0f / 180.0f, 1e-5f);
    CHECK_NEAR(chart.notes[2].time, 4.0f * 60.0f / 180.0f, 1e-5f);

    const char *empty_chart_bpms =
        "#VERSION:0.83;\n"
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Hard;\n"
        "#METER:8;\n"
        "#BPMS:;\n"
        "#NOTES:\n"
        "1000\n"
        ";\n";
    CHECK(parse_str(empty_chart_bpms, &chart) == SIM_ERR_NO_BPM);

    const char *one_chart_without_bpms =
        "#VERSION:0.83;\n"
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Hard;\n"
        "#METER:8;\n"
        "#BPMS:0=120;\n"
        "#NOTES:\n"
        "1000\n"
        ";\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:2;\n"
        "#NOTES:\n"
        "1000\n"
        ";\n";
    {
        int count = -1;
        CHECK(sim_parse_charts(one_chart_without_bpms,
                               strlen(one_chart_without_bpms), chart_set, 2,
                               &count) == SIM_ERR_NO_BPM);
    }

    const char *old_version_empty_override =
        "#VERSION:0.69;\n"
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:2;\n"
        "#BPMS:;\n"
        "#NOTES:\n"
        "1000\n"
        ";\n";
    CHECK(parse_str(old_version_empty_override, &chart) == SIM_OK);
    CHECK(chart.bpm_count == 1);
    CHECK_NEAR(chart.bpms[0].bpm, 120.0f, 1e-6f);
}

static void test_ssc_unsupported_tags_ignored(void)
{
    const char *text =
        "#VERSION:0.83;\n"
        "#TITLE:Global;\n"
        "#ARTIST:Artist;\n"
        "#MUSIC:global.wav;\n"
        "#OFFSET:0;\n"
        "#BPMS:0=120;\n"
        "#STOPS:;\n"
        "#KEYSOUNDS:global.wav;\n"
        "#DELAYS:4=1;\n"
        "#WARPS:8=4;\n"
        "#TIMESIGNATURES:0=4=4;\n"
        "#TICKCOUNTS:0=1;\n"
        "#COMBOS:0=1;\n"
        "#SPEEDS:0=1=0=0;\n"
        "#SCROLLS:0=1;\n"
        "#FAKES:16=1;\n"
        "#LABELS:0=label;\n"
        "#ATTACKS:0=1=0=0=None;\n"
        "#BGCHANGES:0=bg.png=1;\n"
        "#CREDIT:Credit;\n"
        "#DESCRIPTION:Description;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:2;\n"
        "#CHARTNAME:Ignored;\n"
        "#DESCRIPTION:chart description;\n"
        "#CREDIT:chart credit;\n"
        "#RADARVALUES:0,0,0,0,0;\n"
        "#CHARTSTYLE:style;\n"
        "#MUSIC:other.wav;\n"
        "#DELAYS:4=2;\n"
        "#WARPS:8=4;\n"
        "#TIMESIGNATURES:0=4=4;\n"
        "#TICKCOUNTS:0=1;\n"
        "#COMBOS:0=1;\n"
        "#SPEEDS:0=1=0=0;\n"
        "#SCROLLS:0=1;\n"
        "#FAKES:16=1;\n"
        "#LABELS:0=label;\n"
        "#ATTACKS:0=1=0=0=None;\n"
        "#DISPLAYBPM:*;\n"
        "#KEYSOUNDS:ignored.wav;\n"
        "#NOTES2:\n"
        "99999\n"
        ";\n"
        "#NOTES:\n"
        "1000\n"
        "0100\n"
        ";\n";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(strcmp(chart.title, "Global") == 0);
    CHECK(strcmp(chart.music, "global.wav") == 0);
    CHECK(strcmp(chart.difficulty, "Easy") == 0);
    CHECK(chart.meter == 2);
    CHECK(chart.keysound_file_count == 1);
    CHECK(strcmp(chart.keysound_files[0], "global.wav") == 0);
    CHECK(chart.note_count == 2);
    CHECK(chart.skipped_symbols == 0);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);
    CHECK_NEAR(chart.notes[1].time, 1.0f, 1e-5f);
}

static void test_ssc_note_symbols_and_keysounds(void)
{
    const char *text =
        "#VERSION:0.83;\n"
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120,4=240;\n"
        "#STOPS:2=1.0;\n"
        "#KEYSOUNDS:click.wav,beep.ogg;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:2;\n"
        "#NOTES:\n"
        "1[5]0[9]0[1]0\n"
        "2[32767]4[12]F[30]0\n"
        "3[7]3[8]0[2]0\n"
        "K[4]1[3]K0\n"
        ",\n"
        "0L[8]00\n"
        "00M[9]0\n"
        "000F\n"
        "0000\n"
        ";\n";
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == 8);
    CHECK(chart.skipped_symbols == 0);
    CHECK(chart.keysound_event_count == 2);
    CHECK(chart.keysound_events[0].index == 4);
    CHECK_NEAR(chart.keysound_events[0].time, 2.5f, 1e-5f);
    CHECK(chart.keysound_events[1].index == -1);
    CHECK_NEAR(chart.keysound_events[1].time, 2.5f, 1e-5f);

    CHECK(chart.notes[0].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[0].lane == 0);
    CHECK(chart.notes[0].keysound_index == 5);
    CHECK_NEAR(chart.notes[0].time, 0.0f, 1e-5f);

    CHECK(chart.notes[1].kind == NOTE_KIND_HOLD);
    CHECK(chart.notes[1].lane == 0);
    CHECK(chart.notes[1].keysound_index == 32767);
    CHECK_NEAR(chart.notes[1].time, 0.5f, 1e-5f);
    CHECK_NEAR(chart.notes[1].end_time, 1.0f, 1e-5f);

    CHECK(chart.notes[2].kind == NOTE_KIND_ROLL);
    CHECK(chart.notes[2].lane == 1);
    CHECK(chart.notes[2].keysound_index == 12);
    CHECK_NEAR(chart.notes[2].time, 0.5f, 1e-5f);
    CHECK_NEAR(chart.notes[2].end_time, 1.0f, 1e-5f);

    CHECK(chart.notes[3].kind == NOTE_KIND_FAKE);
    CHECK(chart.notes[3].lane == 2);
    CHECK(chart.notes[3].keysound_index == 30);
    CHECK_NEAR(chart.notes[3].time, 0.5f, 1e-5f);

    CHECK(chart.notes[4].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[4].lane == 1);
    CHECK(chart.notes[4].keysound_index == 3);
    CHECK_NEAR(chart.notes[4].time, 2.5f, 1e-5f);

    CHECK(chart.notes[5].kind == NOTE_KIND_LIFT);
    CHECK(chart.notes[5].lane == 1);
    CHECK(chart.notes[5].keysound_index == 8);
    CHECK_NEAR(chart.notes[5].time, 3.0f, 1e-5f);

    CHECK(chart.notes[6].kind == NOTE_KIND_MINE);
    CHECK(chart.notes[6].lane == 2);
    CHECK(chart.notes[6].keysound_index == 9);
    CHECK_NEAR(chart.notes[6].time, 3.25f, 1e-5f);

    CHECK(chart.notes[7].kind == NOTE_KIND_FAKE);
    CHECK(chart.notes[7].lane == 3);
    CHECK(chart.notes[7].keysound_index == -1);
    CHECK_NEAR(chart.notes[7].time, 3.5f, 1e-5f);

    const char *unclosed =
        "#VERSION:0.83;\n"
        "#TITLE:t;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#NOTEDATA:;\n"
        "#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n"
        "#METER:2;\n"
        "#NOTES:\n"
        "2000\n"
        "1000\n"
        "0000\n"
        "0000\n"
        ",\n"
        "0300\n"
        "0000\n"
        "0000\n"
        "0000\n"
        ";\n";
    CHECK(parse_str(unclosed, &chart) == SIM_OK);
    CHECK(chart.note_count == 1);
    CHECK(chart.skipped_symbols == 2);
    CHECK(chart.notes[0].kind == NOTE_KIND_TAP);
    CHECK(chart.notes[0].lane == 0);
    CHECK_NEAR(chart.notes[0].time, 0.5f, 1e-5f);
}

static void test_ssc_errors_and_limits(void)
{
    const char *no_music =
        "#VERSION:0.83;\n#TITLE:t;\n#BPMS:0=120;\n"
        "#NOTEDATA:;\n#STEPSTYPE:dance-single;\n#DIFFICULTY:Easy;\n"
        "#METER:1;\n#NOTES:\n1000\n;\n";
    CHECK(parse_str(no_music, &chart) == SIM_ERR_NO_MUSIC);

    const char *no_chart =
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n"
        "#NOTEDATA:;\n#STEPSTYPE:pump-single;\n#DIFFICULTY:Easy;\n"
        "#METER:1;\n#NOTES:\n1000\n;\n";
    CHECK(parse_str(no_chart, &chart) == SIM_ERR_NO_CHART);

    const char *empty_text =
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n";
    CHECK(parse_str(empty_text, &chart) == SIM_ERR_NO_CHART);

    const char *missing_semi =
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120";
    CHECK(parse_str(missing_semi, &chart) == SIM_ERR_SYNTAX);

    const char *missing_colon = "#VERSION:0.83;\n#TITLE;\n";
    CHECK(parse_str(missing_colon, &chart) == SIM_ERR_SYNTAX);

    const char *long_row =
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n"
        "#NOTEDATA:;\n#STEPSTYPE:dance-single;\n#DIFFICULTY:Easy;\n"
        "#METER:1;\n#NOTES:\n11111\n;\n";
    CHECK(parse_str(long_row, &chart) == SIM_ERR_SYNTAX);

    const char *bad_global_offset =
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n"
        "#OFFSET:abc;\n#NOTEDATA:;\n#STEPSTYPE:dance-single;\n"
        "#DIFFICULTY:Easy;\n#METER:1;\n#NOTES:\n1000\n;\n";
    CHECK(parse_str(bad_global_offset, &chart) == SIM_ERR_BAD_VALUE);

    const char *bad_chart_bpm =
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n"
        "#NOTEDATA:;\n#STEPSTYPE:dance-single;\n#DIFFICULTY:Easy;\n"
        "#METER:1;\n#BPMS:0=0;\n#NOTES:\n1000\n;\n";
    CHECK(parse_str(bad_chart_bpm, &chart) == SIM_ERR_BAD_VALUE);

    const char *bad_chart_stops =
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n"
        "#NOTEDATA:;\n#STEPSTYPE:dance-single;\n#DIFFICULTY:Easy;\n"
        "#METER:1;\n#STOPS:0;\n#NOTES:\n1000\n;\n";
    CHECK(parse_str(bad_chart_stops, &chart) == SIM_ERR_BAD_VALUE);

    static char text[65536];
    size_t used = 0;
    used += (size_t)snprintf(
        text + used, sizeof text - used,
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n"
        "#NOTEDATA:;\n#STEPSTYPE:dance-single;\n#DIFFICULTY:Easy;\n"
        "#METER:1;\n#NOTES:\n");
    for (int m = 0; m < CHART_MAX_NOTES / 4; m++) {
        if (m > 0) {
            used += (size_t)snprintf(text + used, sizeof text - used, ",\n");
        }
        used += (size_t)snprintf(text + used, sizeof text - used, "1111");
    }
    snprintf(text + used, sizeof text - used, "\n;\n");
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.note_count == CHART_MAX_NOTES);

    used = 0;
    used += (size_t)snprintf(
        text + used, sizeof text - used,
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n"
        "#NOTEDATA:;\n#STEPSTYPE:dance-single;\n#DIFFICULTY:Easy;\n"
        "#METER:1;\n#NOTES:\n");
    for (int m = 0; m < CHART_MAX_NOTES / 4 + 1; m++) {
        if (m > 0) {
            used += (size_t)snprintf(text + used, sizeof text - used, ",\n");
        }
        used += (size_t)snprintf(text + used, sizeof text - used, "1111");
    }
    snprintf(text + used, sizeof text - used, "\n;\n");
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_NOTES);

    used = 0;
    used += (size_t)snprintf(
        text + used, sizeof text - used,
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n"
        "#NOTEDATA:;\n#STEPSTYPE:dance-single;\n#DIFFICULTY:Easy;\n"
        "#METER:1;\n#NOTES:\n");
    for (int i = 0; i <= SIM_MAX_KEYSOUND_EVENTS; i++) {
        used += (size_t)snprintf(text + used, sizeof text - used, "K\n");
    }
    snprintf(text + used, sizeof text - used, ";\n");
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_EVENTS);

    used = 0;
    used += (size_t)snprintf(
        text + used, sizeof text - used,
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:");
    for (int i = 0; i <= SIM_MAX_BPM_SEGMENTS; i++) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%d=120",
                                 i == 0 ? "" : ",", i);
    }
    used += (size_t)snprintf(
        text + used, sizeof text - used,
        ";\n#NOTEDATA:;\n#STEPSTYPE:dance-single;\n#DIFFICULTY:Easy;\n"
        "#METER:1;\n#NOTES:\n1000\n;\n");
    CHECK(parse_str(text, &chart) == SIM_ERR_TOO_MANY_EVENTS);
}

static void test_ssc_chart_limit(void)
{
    static char text[16384];
    size_t used = 0;
    int count = -1;

    used += (size_t)snprintf(
        text + used, sizeof text - used,
        "#VERSION:0.83;\n#TITLE:t;\n#MUSIC:m.ogg;\n#BPMS:0=120;\n");
    for (int i = 0; i < SIM_MAX_CHARTS + 2; i++) {
        used += (size_t)snprintf(
            text + used, sizeof text - used,
            "#NOTEDATA:;\n#STEPSTYPE:dance-single;\n#DIFFICULTY:Hard;\n"
            "#METER:%d;\n#NOTES:\n1000\n;\n",
            i + 1);
    }
    CHECK(sim_parse_charts(text, used, chart_set, SIM_MAX_CHARTS, &count) ==
          SIM_OK);
    CHECK(count == SIM_MAX_CHARTS);
    CHECK(chart_set[SIM_MAX_CHARTS - 1].meter == SIM_MAX_CHARTS);
    CHECK(parse_str(text, &chart) == SIM_OK);
    CHECK(chart.meter == 1);

    CHECK(sim_parse_charts(text, used, chart_set, 2, &count) == SIM_OK);
    CHECK(count == 2);
    CHECK(chart_set[0].meter == 1);
    CHECK(chart_set[1].meter == 2);
}

int main(void)
{
    run_test("metadata_and_music_basename", test_metadata_and_music_basename);
    run_test("default_offset_and_offset_sign",
             test_default_offset_and_offset_sign);
    run_test("constant_bpm_notes", test_constant_bpm_notes);
    run_test("multiple_bpm_segments", test_multiple_bpm_segments);
    run_test("stops", test_stops);
    run_test("row_counts", test_row_counts);
    run_test("chords_and_lanes", test_chords_and_lanes);
    run_test("unsupported_symbols", test_unsupported_symbols);
    run_test("hold_parser_mapping", test_hold_parser_mapping);
    run_test("hold_parser_unmatched_and_dropped",
             test_hold_parser_unmatched_and_dropped);
    run_test("hold_parser_superseded_and_order",
             test_hold_parser_superseded_and_order);
    run_test("roll_parser_mapping_and_shared_tail",
             test_roll_parser_mapping_and_shared_tail);
    run_test("roll_parser_superseding_and_order",
             test_roll_parser_superseding_and_order);
    run_test("roll_parser_unclosed_and_unmatched",
             test_roll_parser_unclosed_and_unmatched);
    run_test("keysound_suffix_parsing", test_keysound_suffix_parsing);
    run_test("keysound_suffix_malformed_and_columns",
             test_keysound_suffix_malformed_and_columns);
    run_test("keysound_tag_and_multichart_copy",
             test_keysound_tag_and_multichart_copy);
    run_test("keysound_tag_limit", test_keysound_tag_limit);
    run_test("keysound_events_and_mapping", test_keysound_events_and_mapping);
    run_test("keysound_event_limit", test_keysound_event_limit);
    run_test("fake_parser", test_fake_parser);
    run_test("fake_limit", test_fake_limit);
    run_test("lift_parser", test_lift_parser);
    run_test("lift_limit", test_lift_limit);
    run_test("mine_parser", test_mine_parser);
    run_test("mine_limit", test_mine_limit);
    run_test("comments_crlf_and_final_line",
             test_comments_crlf_and_final_line);
    run_test("lowercase_tags_and_unknown_tags",
             test_lowercase_tags_and_unknown_tags);
    run_test("first_dance_single_chart_used",
             test_first_dance_single_chart_used);
    run_test("empty_trailing_measures_ignored",
             test_empty_trailing_measures_ignored);
    run_test("missing_required_parts", test_missing_required_parts);
    run_test("bad_values", test_bad_values);
    run_test("syntax_errors", test_syntax_errors);
    run_test("note_limit", test_note_limit);
    run_test("event_limits", test_event_limits);
    run_test("text_size_limit", test_text_size_limit);
    run_test("text_truncation", test_text_truncation);
    run_test("single_chart_difficulty_and_meter",
             test_single_chart_difficulty_and_meter);
    run_test("multiple_charts_ordering_and_metadata",
             test_multiple_charts_ordering_and_metadata);
    run_test("multiple_charts_limit", test_multiple_charts_limit);
    run_test("ssc_global_metadata_and_raw_notes",
             test_ssc_global_metadata_and_raw_notes);
    run_test("ssc_chart_blocks_filtering_and_order",
             test_ssc_chart_blocks_filtering_and_order);
    run_test("ssc_split_timing_overrides_and_fallback",
             test_ssc_split_timing_overrides_and_fallback);
    run_test("ssc_version_threshold_ignores_chart_timing",
             test_ssc_version_threshold_ignores_chart_timing);
    run_test("ssc_chart_only_bpms_and_empty_overrides",
             test_ssc_chart_only_bpms_and_empty_overrides);
    run_test("ssc_unsupported_tags_ignored",
             test_ssc_unsupported_tags_ignored);
    run_test("ssc_note_symbols_and_keysounds",
             test_ssc_note_symbols_and_keysounds);
    run_test("ssc_errors_and_limits", test_ssc_errors_and_limits);
    run_test("ssc_chart_limit", test_ssc_chart_limit);

    printf("%d tests run, %d failures\n", tests_run, failures);
    return failures == 0 ? 0 : 1;
}
