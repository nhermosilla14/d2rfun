#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/gameplay.h"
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

static Chart chart;
static Gameplay gp;
static JudgementEvent events[8];
static HoldEvent hold_events[8];
static MineEvent mine_events[8];

static void make_chart(const float *times, const uint8_t *lanes, int count)
{
    memset(&chart, 0, sizeof chart);
    chart.note_count = count;
    for (int i = 0; i < count; i++) {
        chart.notes[i].time = times[i];
        chart.notes[i].end_time = times[i];
        chart.notes[i].lane = lanes[i];
        chart.notes[i].state = NOTE_UNJUDGED;
        chart.notes[i].kind = NOTE_KIND_TAP;
        chart.notes[i].hold_state = HOLD_IDLE;
        chart.notes[i].keysound_index = -1;
    }
}

static void make_hold_chart(const float *times, const float *ends,
                            const uint8_t *lanes, int count)
{
    memset(&chart, 0, sizeof chart);
    chart.note_count = count;
    for (int i = 0; i < count; i++) {
        chart.notes[i].time = times[i];
        chart.notes[i].end_time = ends[i];
        chart.notes[i].lane = lanes[i];
        chart.notes[i].state = NOTE_UNJUDGED;
        chart.notes[i].kind = NOTE_KIND_HOLD;
        chart.notes[i].hold_state = HOLD_IDLE;
        chart.notes[i].keysound_index = -1;
    }
}

static void make_roll_chart(const float *times, const float *ends,
                            const uint8_t *lanes, int count)
{
    make_hold_chart(times, ends, lanes, count);
    for (int i = 0; i < count; i++) {
        chart.notes[i].kind = NOTE_KIND_ROLL;
    }
}

static void make_lift_chart(const float *times, const uint8_t *lanes,
                            int count)
{
    make_chart(times, lanes, count);
    for (int i = 0; i < count; i++) {
        chart.notes[i].kind = NOTE_KIND_LIFT;
    }
}

static void make_mine_chart(const float *times, const uint8_t *lanes,
                            int count)
{
    make_chart(times, lanes, count);
    for (int i = 0; i < count; i++) {
        chart.notes[i].kind = NOTE_KIND_MINE;
    }
}

static void test_judgement_rules_table(void)
{
    CHECK(JUDGE_MARVELOUS == 0);
    CHECK(JUDGE_PERFECT == 1);
    CHECK(JUDGE_GREAT == 2);
    CHECK(JUDGE_GOOD == 3);
    CHECK(JUDGE_BOO == 4);
    CHECK(JUDGE_MISS == 5);
    CHECK(JUDGE_COUNT == 6);

    CHECK(JUDGEMENT_RULES[JUDGE_MARVELOUS].window == 0.0225f);
    CHECK(JUDGEMENT_RULES[JUDGE_PERFECT].window == 0.045f);
    CHECK(JUDGEMENT_RULES[JUDGE_GREAT].window == 0.090f);
    CHECK(JUDGEMENT_RULES[JUDGE_GOOD].window == 0.135f);
    CHECK(JUDGEMENT_RULES[JUDGE_BOO].window == 0.180f);
    CHECK(JUDGEMENT_RULES[JUDGE_MISS].window == 0.0f);

    CHECK(JUDGEMENT_RULES[JUDGE_MARVELOUS].weight == 10);
    CHECK(JUDGEMENT_RULES[JUDGE_PERFECT].weight == 9);
    CHECK(JUDGEMENT_RULES[JUDGE_GREAT].weight == 5);
    CHECK(JUDGEMENT_RULES[JUDGE_GOOD].weight == 0);
    CHECK(JUDGEMENT_RULES[JUDGE_BOO].weight == 0);
    CHECK(JUDGEMENT_RULES[JUDGE_MISS].weight == 0);

    CHECK(JUDGEMENT_RULES[JUDGE_MARVELOUS].gauge_delta == 8);
    CHECK(JUDGEMENT_RULES[JUDGE_PERFECT].gauge_delta == 8);
    CHECK(JUDGEMENT_RULES[JUDGE_GREAT].gauge_delta == 4);
    CHECK(JUDGEMENT_RULES[JUDGE_GOOD].gauge_delta == 0);
    CHECK(JUDGEMENT_RULES[JUDGE_BOO].gauge_delta == -40);
    CHECK(JUDGEMENT_RULES[JUDGE_MISS].gauge_delta == -80);
}

static void test_judgement_for_error_boundaries(void)
{
    CHECK(judgement_for_error(0.0f) == JUDGE_MARVELOUS);
    CHECK(judgement_for_error(-0.0f) == JUDGE_MARVELOUS);

    for (int i = JUDGE_MARVELOUS; i <= JUDGE_BOO; i++) {
        float window = JUDGEMENT_RULES[i].window;
        float inside = nextafterf(window, 0.0f);
        float outside = nextafterf(window, 1.0f);

        CHECK(judgement_for_error(window) == i);
        CHECK(judgement_for_error(-window) == i);
        CHECK(judgement_for_error(inside) == i);
        CHECK(judgement_for_error(-inside) == i);
        CHECK(judgement_for_error(outside) == i + 1);
        CHECK(judgement_for_error(-outside) == i + 1);
    }

    CHECK(judgement_for_error(0.1801f) == JUDGE_MISS);
    CHECK(judgement_for_error(-0.1801f) == JUDGE_MISS);
    CHECK(judgement_for_error(1.0f) == JUDGE_MISS);
    CHECK(judgement_for_error(-1.0f) == JUDGE_MISS);
    CHECK(judgement_for_error(INFINITY) == JUDGE_MISS);
    CHECK(judgement_for_error(-INFINITY) == JUDGE_MISS);
    CHECK(judgement_for_error(NAN) == JUDGE_MISS);
}

static void test_judgement_names(void)
{
    CHECK(strcmp(judgement_name(JUDGE_MARVELOUS), "Marvelous") == 0);
    CHECK(strcmp(judgement_name(JUDGE_PERFECT), "Perfect") == 0);
    CHECK(strcmp(judgement_name(JUDGE_GREAT), "Great") == 0);
    CHECK(strcmp(judgement_name(JUDGE_GOOD), "Good") == 0);
    CHECK(strcmp(judgement_name(JUDGE_BOO), "Boo") == 0);
    CHECK(strcmp(judgement_name(JUDGE_MISS), "Miss") == 0);
    CHECK(judgement_name(-1) == NULL);
    CHECK(judgement_name(JUDGE_COUNT) == NULL);
}

static void test_press_marvelous_and_state(void)
{
    const float times[] = { 1.0f };
    const uint8_t lanes[] = { 0 };
    make_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);

    CHECK(note_judgement(&chart.notes[0]) == -1);
    CHECK(gameplay_press(&gp, &chart, 0, 1.0f) == JUDGE_MARVELOUS);
    CHECK(chart.notes[0].state == (uint8_t)(JUDGE_MARVELOUS + 1));
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_MARVELOUS);
    CHECK_NEAR(chart.notes[0].offset, 0.0f, 1e-6f);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_units == 1);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 508);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 1);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_total == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.last_judgement == JUDGE_MARVELOUS);
    CHECK(gp.last_judgement_combo == 1);
    CHECK_NEAR(gp.last_judgement_time, 1.0f, 1e-6f);
    CHECK(gp.finished == 0);
}

static void test_press_windows_and_scores(void)
{
    /* A note at time 0 keeps the timing error equal to the pressed time. */
    const float times[] = { 0.0f };
    const uint8_t lanes[] = { 0 };
    for (int j = JUDGE_MARVELOUS; j <= JUDGE_BOO; j++) {
        float window = JUDGEMENT_RULES[j].window;

        make_chart(times, lanes, 1);
        gameplay_init(&gp, &chart);
        CHECK(gameplay_press(&gp, &chart, 0, window) == j);
        CHECK(note_judgement(&chart.notes[0]) == j);
        CHECK(gp.score == JUDGEMENT_RULES[j].weight * 10000000);
        CHECK(gp.scoring_events == 1);
        CHECK(gp.gauge == 500 + JUDGEMENT_RULES[j].gauge_delta);
        CHECK(gp.combo == (j <= JUDGE_GREAT ? 1 : 0));
        CHECK(gp.full_combo == (j <= JUDGE_GREAT ? 1 : 0));
        CHECK(gp.counts[j] == 1);
        CHECK(gp.notes_judged == 1);

        /* The window applies to early presses too. */
        make_chart(times, lanes, 1);
        gameplay_init(&gp, &chart);
        CHECK(gameplay_press(&gp, &chart, 0, -window) == j);
        CHECK(note_judgement(&chart.notes[0]) == j);
        CHECK(gp.score == JUDGEMENT_RULES[j].weight * 10000000);
        CHECK(gp.combo == (j <= JUDGE_GREAT ? 1 : 0));
    }
}

static void test_press_ignored_outside_and_empty(void)
{
    const float times[] = { 1.0f };
    const uint8_t lanes[] = { 0 };
    make_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);

    /* Too late: the note is already beyond the Boo window. */
    CHECK(gameplay_press(&gp, &chart, 0, 1.3f) == -1);
    /* Too early: the note is not inside the Boo window yet. */
    CHECK(gameplay_press(&gp, &chart, 0, 0.7f) == -1);
    /* Wrong lane and out-of-range lanes never consume the note. */
    CHECK(gameplay_press(&gp, &chart, 1, 1.0f) == -1);
    CHECK(gameplay_press(&gp, &chart, -1, 1.0f) == -1);
    CHECK(gameplay_press(&gp, &chart, SIM_LANES, 1.0f) == -1);

    CHECK(note_judgement(&chart.notes[0]) == -1);
    CHECK(gp.score == 0);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 0);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.last_judgement == -1);
    for (int j = 0; j < JUDGE_COUNT; j++) {
        CHECK(gp.counts[j] == 0);
    }

    /* A press with no notes in the chart is ignored. */
    make_chart(NULL, NULL, 0);
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 0);
    CHECK(gp.sustained_total == 0);
    CHECK(gp.scoring_units == 0);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.full_combo == 1);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == -1);
    CHECK(gameplay_score_event(&gp, 10, 1) == 0);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.last_judgement == -1);
}

static void test_press_earliest_note_and_lanes(void)
{
    const float times[] = { 1.0f, 1.15f, 1.0f };
    const uint8_t lanes[] = { 0, 0, 1 };
    make_chart(times, lanes, 3);
    gameplay_init(&gp, &chart);

    CHECK(gp.scoring_units == 2);

    /* A press in lane 1 only touches lane 1; its row waits for lane 0. */
    CHECK(gameplay_press(&gp, &chart, 1, 1.0f) == JUDGE_MARVELOUS);
    CHECK(note_judgement(&chart.notes[0]) == -1);
    CHECK(note_judgement(&chart.notes[1]) == -1);
    CHECK(note_judgement(&chart.notes[2]) == JUDGE_MARVELOUS);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 0);
    CHECK(gp.gauge == 500);
    CHECK(gp.last_judgement == -1);

    /* A press closer to the second note still consumes the earliest one. */
    CHECK(gameplay_press(&gp, &chart, 0, 1.10f) == JUDGE_GOOD);
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_GOOD);
    CHECK(note_judgement(&chart.notes[1]) == -1);
    CHECK_NEAR(chart.notes[0].offset, 0.10f, 1e-6f);
    CHECK_NEAR(chart.notes[2].offset, 0.0f, 1e-6f);
    CHECK(gp.notes_judged == 2);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 66666667);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 0);
    CHECK(gp.full_combo == 0);
    CHECK(gp.gauge == 500);
    CHECK(gp.last_judgement == JUDGE_GOOD);
    CHECK(gp.last_judgement_combo == 0);
    CHECK(gp.counts[JUDGE_GOOD] == 1);

    /* The next press in the lane judges the remaining note. */
    CHECK(gameplay_press(&gp, &chart, 0, 1.15f) == JUDGE_MARVELOUS);
    CHECK(note_judgement(&chart.notes[1]) == JUDGE_MARVELOUS);
    CHECK(gp.notes_judged == 3);
    CHECK(gp.score == 66666667);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 1);
    CHECK(gp.full_combo == 0);
    CHECK(gp.gauge == 508);
    CHECK(gp.last_judgement == JUDGE_MARVELOUS);
    CHECK(gp.last_judgement_combo == 1);
}

static void test_press_chord_and_repeat(void)
{
    const float times[] = { 2.0f, 2.0f };
    const uint8_t lanes[] = { 0, 2 };
    make_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);

    CHECK(gp.scoring_units == 1);

    CHECK(gameplay_press(&gp, &chart, 2, 2.0f) == JUDGE_MARVELOUS);
    CHECK(note_judgement(&chart.notes[0]) == -1);
    CHECK(note_judgement(&chart.notes[1]) == JUDGE_MARVELOUS);
    CHECK(gp.combo == 0);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.gauge == 500);
    CHECK(gp.last_judgement == -1);
    CHECK(gp.notes_judged == 1);

    CHECK(gameplay_press(&gp, &chart, 0, 2.0f) == JUDGE_MARVELOUS);
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_MARVELOUS);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 508);
    CHECK(gp.full_combo == 1);
    CHECK(gp.last_judgement == JUDGE_MARVELOUS);
    CHECK(gp.last_judgement_combo == 2);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 2);
    CHECK(gp.notes_judged == 2);

    /* Presses with no pending note in the lane are ignored. */
    CHECK(gameplay_press(&gp, &chart, 0, 2.0f) == -1);
    CHECK(gameplay_press(&gp, &chart, 2, 2.0f) == -1);
    CHECK(gameplay_press(&gp, &chart, 1, 2.0f) == -1);
    CHECK(gp.combo == 2);
    CHECK(gp.score == 100000000);
    CHECK(gp.notes_judged == 2);
}

static void test_advance_miss_boundary(void)
{
    const float times[] = { 0.0f };
    const uint8_t lanes[] = { 2 };
    make_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);

    /* Exactly 180 ms late is still inside the Boo window. */
    CHECK(gameplay_advance(&gp, &chart, 0.180f, events, 8) == 0);
    CHECK(note_judgement(&chart.notes[0]) == -1);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.last_judgement == -1);

    /* Strictly more than 180 ms late misses. */
    float now = nextafterf(0.180f, 1.0f);
    CHECK(gameplay_advance(&gp, &chart, now, events, 8) == 1);
    CHECK(events[0].lane == 2);
    CHECK(events[0].judgement == JUDGE_MISS);
    CHECK_NEAR(events[0].note_time, 0.0f, 1e-6f);
    CHECK_NEAR(events[0].judgement_time, now, 1e-6f);
    CHECK(chart.notes[0].state == (uint8_t)(JUDGE_MISS + 1));
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_MISS);
    CHECK_NEAR(chart.notes[0].offset, 0.0f, 1e-6f);
    CHECK(gp.counts[JUDGE_MISS] == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 0);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.combo == 0);
    CHECK(gp.gauge == 420);
    CHECK(gp.full_combo == 0);
    CHECK(gp.last_judgement == JUDGE_MISS);
    CHECK(gp.last_judgement_combo == 0);
    CHECK_NEAR(gp.last_judgement_time, now, 1e-6f);

    CHECK(gameplay_advance(&gp, &chart, now, events, 8) == 0);
    CHECK(gp.counts[JUDGE_MISS] == 1);
}

static void test_advance_cap_and_drain(void)
{
    const float times[] = { 1.20f, 1.00f, 1.05f };
    const uint8_t lanes[] = { 2, 0, 1 };
    const float expected_times[] = { 1.00f, 1.05f, 1.20f };
    const uint8_t expected_lanes[] = { 0, 1, 2 };
    make_chart(times, lanes, 3);
    gameplay_init(&gp, &chart);

    /* NULL output or non-positive caps process nothing. */
    CHECK(gameplay_advance(&gp, &chart, 1.5f, NULL, 4) == 0);
    CHECK(gameplay_advance(&gp, &chart, 1.5f, events, 0) == 0);
    CHECK(gameplay_advance(&gp, &chart, 1.5f, events, -1) == 0);
    CHECK(gp.notes_judged == 0);
    for (int i = 0; i < 3; i++) {
        CHECK(note_judgement(&chart.notes[i]) == -1);
    }

    /* Each call handles at most max_out misses, oldest first. */
    int written = gameplay_advance(&gp, &chart, 1.5f, events, 2);
    CHECK(written == 2);
    CHECK(gp.notes_judged == 2);
    CHECK(gp.counts[JUDGE_MISS] == 2);
    CHECK(events[0].lane == 0);
    CHECK(events[0].judgement == JUDGE_MISS);
    CHECK_NEAR(events[0].note_time, 1.00f, 1e-6f);
    CHECK_NEAR(events[0].judgement_time, 1.5f, 1e-6f);
    CHECK(events[1].lane == 1);
    CHECK(events[1].judgement == JUDGE_MISS);
    CHECK_NEAR(events[1].note_time, 1.05f, 1e-6f);
    CHECK_NEAR(events[1].judgement_time, 1.5f, 1e-6f);

    /* Draining until 0 handles the remaining misses in order. */
    int total = written;
    int index = 2;
    int calls = 0;
    while ((written = gameplay_advance(&gp, &chart, 1.5f, events, 2)) > 0) {
        calls++;
        CHECK(calls < 10);
        for (int i = 0; i < written; i++) {
            CHECK(index < 3);
            CHECK(events[i].lane == expected_lanes[index]);
            CHECK(events[i].judgement == JUDGE_MISS);
            CHECK_NEAR(events[i].note_time, expected_times[index], 1e-6f);
            CHECK_NEAR(events[i].judgement_time, 1.5f, 1e-6f);
            index++;
        }
        total += written;
    }
    CHECK(total == 3);
    CHECK(index == 3);
    CHECK(calls == 1);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gp.counts[JUDGE_MISS] == 3);
    CHECK(gp.notes_judged == 3);
    CHECK(gp.combo == 0);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 3);
    CHECK(gp.gauge == 260);
    CHECK(gp.full_combo == 0);
    CHECK(gp.last_judgement == JUDGE_MISS);
    CHECK(gp.last_judgement_combo == 0);
    CHECK_NEAR(gp.last_judgement_time, 1.5f, 1e-6f);
}

static void test_combo_score_and_max_combo(void)
{
    const float times[] = { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 7.0f };
    const uint8_t lanes[] = { 0, 0, 0, 0, 0, 0, 0 };
    make_chart(times, lanes, 7);
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 7);
    CHECK(gp.scoring_units == 7);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 3571428);
    CHECK(gp.point_bonus_remaining == 96428572);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 1);
    CHECK(gp.last_judgement_combo == 1);

    CHECK(gameplay_press(&gp, &chart, 0, 1.03f) == JUDGE_PERFECT);
    CHECK(gp.score == 9999999);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);

    CHECK(gameplay_press(&gp, &chart, 0, 2.07f) == JUDGE_GREAT);
    CHECK(gp.score == 15357141);
    CHECK(gp.combo == 3);
    CHECK(gp.max_combo == 3);
    CHECK(gp.full_combo == 1);

    /* Good (W4) breaks combo and scores nothing (StepMania ComboMaintain=W3). */
    CHECK(gameplay_press(&gp, &chart, 0, 2.88f) == JUDGE_GOOD);
    CHECK(gp.score == 15357141);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 3);
    CHECK(gp.full_combo == 0);

    /* Boo (W5) also breaks combo and scores nothing. */
    CHECK(gameplay_press(&gp, &chart, 0, 4.17f) == JUDGE_BOO);
    CHECK(gp.score == 15357141);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 3);

    /* The unpressed note at 5.0 is missed: combo stays broken, score unchanged. */
    CHECK(gameplay_advance(&gp, &chart, 6.0f, events, 8) == 1);
    CHECK(events[0].judgement == JUDGE_MISS);
    CHECK(gp.score == 15357141);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 3);
    CHECK(gp.last_judgement == JUDGE_MISS);
    CHECK(gp.last_judgement_combo == 0);
    CHECK_NEAR(gp.last_judgement_time, 6.0f, 1e-6f);
    CHECK(gameplay_all_judged(&gp) == 0);

    /* Combo restarts from zero without lowering max_combo; the final
     * eligible event receives the remaining point bonus. */
    CHECK(gameplay_press(&gp, &chart, 0, 7.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 40357144);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 3);
    CHECK(gp.gauge == 408);
    CHECK(gp.notes_judged == 7);
    CHECK(gameplay_all_judged(&gp) == 1);

    CHECK(gp.counts[JUDGE_MARVELOUS] == 2);
    CHECK(gp.counts[JUDGE_PERFECT] == 1);
    CHECK(gp.counts[JUDGE_GREAT] == 1);
    CHECK(gp.counts[JUDGE_GOOD] == 1);
    CHECK(gp.counts[JUDGE_BOO] == 1);
    CHECK(gp.counts[JUDGE_MISS] == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] + gp.counts[JUDGE_PERFECT] +
              gp.counts[JUDGE_GREAT] + gp.counts[JUDGE_GOOD] +
              gp.counts[JUDGE_BOO] + gp.counts[JUDGE_MISS] == 7);
}

static void test_dance_gauge_and_failure(void)
{
    const float times[] = { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    const uint8_t lanes[] = { 0, 0, 0, 0, 0, 0 };
    make_chart(times, lanes, 6);
    gameplay_init(&gp, &chart);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.failed == 0);
    CHECK(gameplay_failed(&gp) == 0);
    CHECK(gameplay_failed(NULL) == 0);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.gauge == 508);
    CHECK(gameplay_press(&gp, &chart, 0, 1.03f) == JUDGE_PERFECT);
    CHECK(gp.gauge == 516);
    CHECK(gameplay_press(&gp, &chart, 0, 2.07f) == JUDGE_GREAT);
    CHECK(gp.gauge == 520);
    CHECK(gameplay_press(&gp, &chart, 0, 2.88f) == JUDGE_GOOD);
    CHECK(gp.gauge == 520);
    CHECK(gameplay_press(&gp, &chart, 0, 4.17f) == JUDGE_BOO);
    CHECK(gp.gauge == 480);
    CHECK(gameplay_advance(&gp, &chart, 5.3f, events, 8) == 1);
    CHECK(gp.gauge == 400);
    CHECK(gp.failed == 0);
    CHECK(gameplay_failed(&gp) == 0);

    /* Marvelous hits clamp at the maximum gauge value. */
    float many_times[70];
    uint8_t many_lanes[70];
    for (int i = 0; i < 70; i++) {
        many_times[i] = (float)i;
        many_lanes[i] = 0;
    }
    make_chart(many_times, many_lanes, 70);
    gameplay_init(&gp, &chart);
    for (int i = 0; i < 70; i++) {
        CHECK(gameplay_press(&gp, &chart, 0, (float)i) == JUDGE_MARVELOUS);
    }
    CHECK(gp.gauge == GAMEPLAY_GAUGE_MAX);
    CHECK(gp.score == GAMEPLAY_SCORE_MAX);
    CHECK(gp.failed == 0);
    CHECK(gameplay_failed(&gp) == 0);

    /* Seven consecutive misses from the start value empty the gauge. */
    const float miss_times[] = {
        0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f
    };
    const uint8_t miss_lanes[] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    make_chart(miss_times, miss_lanes, 10);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_advance(&gp, &chart, 10.0f, events, 8) == 7);
    CHECK(gp.gauge == 0);
    CHECK(gp.failed == 1);
    CHECK(gp.finished == 1);
    CHECK(gameplay_failed(&gp) == 1);
    CHECK(gp.counts[JUDGE_MISS] == 7);
    CHECK(gp.notes_judged == 7);
    CHECK(gameplay_check_finished(&gp, &chart, 0.0f, 0) == 1);
    /* No more judgements or misses are processed after failure. */
    CHECK(gameplay_press(&gp, &chart, 0, 7.0f) == -1);
    CHECK(gameplay_advance(&gp, &chart, 100.0f, events, 8) == 0);
    CHECK(gp.notes_judged == 7);

    /* Restarting resets the gauge and clears the failure. */
    gameplay_init(&gp, &chart);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.failed == 0);
    CHECK(gp.finished == 0);
    CHECK(gp.full_combo == 1);
    CHECK(gp.scoring_events == 0);
    CHECK(gameplay_failed(&gp) == 0);
}

static void test_mash_does_not_build_combo(void)
{
    const float times[] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f };
    const uint8_t lanes[] = { 0, 1, 2, 3, 0, 0 };
    make_chart(times, lanes, 6);
    gameplay_init(&gp, &chart);

    /* Repeatedly pressing every lane across the early Boo window consumes
     * notes as Boo: no score, no combo, and the gauge drains. */
    for (int i = 0; i < 6; i++) {
        float lead = -0.170f;
        for (int lane = 0; lane < SIM_LANES; lane++) {
            int result = gameplay_press(&gp, &chart, lane, times[i] + lead);
            if (lane == lanes[i]) {
                CHECK(result == JUDGE_BOO);
            } else {
                CHECK(result == -1);
            }
        }
        CHECK(gp.combo == 0);
        CHECK(gp.max_combo == 0);
    }
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 6);
    CHECK(gp.counts[JUDGE_BOO] == 6);
    CHECK(gp.notes_judged == 6);
    CHECK(gp.gauge == 260);
    CHECK(gp.full_combo == 0);
    CHECK(gp.failed == 0);
}

static void test_finish_predicate(void)
{
    const float times[] = { 1.0f, 3.0f };
    const uint8_t lanes[] = { 0, 1 };
    make_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);

    /* Partial judgement never finishes, even with audio finished and late now. */
    CHECK(gameplay_press(&gp, &chart, 0, 1.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_check_finished(&gp, &chart, 100.0f, 1) == 0);
    CHECK(gp.finished == 0);

    CHECK(gameplay_press(&gp, &chart, 1, 3.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_all_judged(&gp) == 1);

    /* All judged, audio still playing, before the grace period ends. */
    CHECK(gameplay_check_finished(&gp, &chart, 3.0f + 2.4f, 0) == 0);
    CHECK(gp.finished == 0);

    /* At the grace boundary the session finishes. */
    float end_time = 3.0f + GAMEPLAY_END_GRACE_SEC;
    CHECK(gameplay_check_finished(&gp, &chart, end_time, 0) == 1);
    CHECK(gp.finished == 1);

    /* Finished stays set even if called again with an earlier time. */
    CHECK(gameplay_check_finished(&gp, &chart, 0.0f, 0) == 1);
    CHECK(gp.finished == 1);

    /* Audio end finishes as soon as all notes are judged. */
    make_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 1.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_press(&gp, &chart, 1, 3.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_check_finished(&gp, &chart, 1.0f, 1) == 1);
    CHECK(gp.finished == 1);

    /* A zero-note chart treats the last note time as 0.0f. */
    make_chart(NULL, NULL, 0);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_check_finished(&gp, &chart, 2.49f, 0) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, GAMEPLAY_END_GRACE_SEC, 0) == 1);
    CHECK(gp.finished == 1);

    make_chart(NULL, NULL, 0);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_check_finished(&gp, &chart, 0.0f, 1) == 1);
    CHECK(gp.finished == 1);
}

static void test_init_resets_state(void)
{
    const float times[] = { 1.0f, 2.0f };
    const uint8_t lanes[] = { 0, 1 };
    make_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 1.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_press(&gp, &chart, 1, 2.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_check_finished(&gp, &chart, 10.0f, 0) == 1);
    CHECK(gp.finished == 1);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.notes_judged == 2);
    CHECK(gp.last_judgement == JUDGE_MARVELOUS);
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_MARVELOUS);
    CHECK(note_judgement(&chart.notes[1]) == JUDGE_MARVELOUS);

    gameplay_init(&gp, &chart);
    CHECK(gp.finished == 0);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_units == 2);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.point_bonus_remaining == GAMEPLAY_SCORE_MAX);
    CHECK(gp.full_combo == 1);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 0);
    CHECK(gp.notes_total == 2);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.last_judgement == -1);
    CHECK(gp.last_judgement_combo == 0);
    CHECK_NEAR(gp.last_judgement_time, 0.0f, 1e-6f);
    for (int j = 0; j < JUDGE_COUNT; j++) {
        CHECK(gp.counts[j] == 0);
    }
    for (int i = 0; i < 2; i++) {
        CHECK(chart.notes[i].state == NOTE_UNJUDGED);
        CHECK(chart.notes[i].offset == 0.0f);
        CHECK(note_judgement(&chart.notes[i]) == -1);
    }

    /* The reset session can be played again. */
    CHECK(gameplay_press(&gp, &chart, 0, 1.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 33333333);
    CHECK(gp.combo == 1);
    CHECK(gp.notes_judged == 1);
}

static void test_null_and_invalid_guards(void)
{
    const float times[] = { 1.0f };
    const uint8_t lanes[] = { 0 };
    make_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);

    gameplay_init(NULL, &chart);
    gameplay_init(&gp, NULL);
    CHECK(gp.notes_total == 0);
    CHECK(gp.last_judgement == -1);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_check_finished(&gp, NULL, 0.0f, 1) == 1);

    make_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(NULL, &chart, 0, 1.0f) == -1);
    CHECK(gameplay_press(&gp, NULL, 0, 1.0f) == -1);
    CHECK(gameplay_press(&gp, &chart, -1, 1.0f) == -1);
    CHECK(gameplay_press(&gp, &chart, SIM_LANES, 1.0f) == -1);
    CHECK(gp.notes_judged == 0);
    CHECK(note_judgement(&chart.notes[0]) == -1);

    CHECK(gameplay_advance(NULL, &chart, 10.0f, events, 8) == 0);
    CHECK(gameplay_advance(&gp, NULL, 10.0f, events, 8) == 0);
    CHECK(gameplay_all_judged(NULL) == 0);
    CHECK(gameplay_check_finished(NULL, &chart, 10.0f, 1) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 10.0f, 1) == 0);
    CHECK(gameplay_check_finished(&gp, NULL, 0.0f, 0) == 0);
    uint8_t held_out = 1;
    CHECK(gameplay_autoplay(NULL, &chart, 10.0f, &held_out) == 0);
    CHECK(held_out == 0);
    held_out = 1;
    CHECK(gameplay_autoplay(&gp, NULL, 10.0f, &held_out) == 0);
    CHECK(held_out == 0);
    CHECK(gameplay_update_holds(NULL, &chart, 0.0f, 0, hold_events, 8) == 0);
    CHECK(gameplay_update_holds(&gp, NULL, 0.0f, 0, hold_events, 8) == 0);
    CHECK(gameplay_holds_resolved(NULL, &chart) == 0);
    CHECK(gameplay_holds_resolved(&gp, NULL) == 1);
    CHECK(gameplay_score_event(NULL, 10, 1) == 0);

    CHECK(note_judgement(NULL) == -1);
    Note note;
    memset(&note, 0, sizeof note);
    note.state = NOTE_UNJUDGED;
    CHECK(note_judgement(&note) == -1);
    note.state = JUDGE_COUNT + 1;
    CHECK(note_judgement(&note) == -1);
    note.state = 1;
    CHECK(note_judgement(&note) == 0);
    note.state = JUDGE_COUNT;
    CHECK(note_judgement(&note) == JUDGE_MISS);
}

static const char *const AUTOPLAY_SM =
    "#TITLE:Auto Song;\n"
    "#ARTIST:Auto Artist;\n"
    "#MUSIC:song.wav;\n"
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
    ",\n"
    "1000\n"
    "0100\n"
    "0010\n"
    "0001\n"
    ";\n";

static void test_autoplay_sm_fixture(void)
{
    CHECK(sim_parse(AUTOPLAY_SM, strlen(AUTOPLAY_SM), &chart) == SIM_OK);
    CHECK(chart.note_count == 8);
    for (int i = 0; i < chart.note_count; i++) {
        CHECK_NEAR(chart.notes[i].time, (float)i * 0.5f, 1e-5f);
        CHECK(chart.notes[i].lane == (uint8_t)(i % 4));
    }
    gameplay_init(&gp, &chart);

    int pressed = 0;
    int misses = 0;
    for (int step = 0; step <= 400; step++) {
        float now = (float)step * 0.01f;
        uint8_t held_out = 0;
        pressed += gameplay_autoplay(&gp, &chart, now, &held_out);
        CHECK(held_out == 0);
        int written;
        while ((written = gameplay_advance(&gp, &chart, now, events, 8)) > 0) {
            misses += written;
            for (int i = 0; i < written; i++) {
                CHECK(events[i].judgement == JUDGE_MISS);
            }
        }
    }

    CHECK(pressed == 8);
    CHECK(misses == 0);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_units == 8);
    CHECK(gp.scoring_events == 8);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 564);
    CHECK(gp.combo == 8);
    CHECK(gp.max_combo == 8);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 8);
    CHECK(gp.counts[JUDGE_PERFECT] == 0);
    CHECK(gp.counts[JUDGE_GREAT] == 0);
    CHECK(gp.counts[JUDGE_GOOD] == 0);
    CHECK(gp.counts[JUDGE_BOO] == 0);
    CHECK(gp.counts[JUDGE_MISS] == 0);
    CHECK(gp.notes_total == 8);
    CHECK(gp.notes_judged == 8);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gp.last_judgement == JUDGE_MARVELOUS);
    CHECK(gp.last_judgement_combo == 8);
    for (int i = 0; i < 8; i++) {
        CHECK(chart.notes[i].state == (uint8_t)(JUDGE_MARVELOUS + 1));
        CHECK(note_judgement(&chart.notes[i]) == JUDGE_MARVELOUS);
    }

    /* Calling autoplay again must not double-judge. */
    {
        uint8_t held_out = 1;
        CHECK(gameplay_autoplay(&gp, &chart, 10.0f, &held_out) == 0);
        CHECK(held_out == 0);
    }
    CHECK(gp.notes_judged == 8);
    CHECK(gp.score == 100000000);

    /* The session keeps running until the audio ends or the grace passes. */
    CHECK(gameplay_check_finished(&gp, &chart, 4.0f, 0) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 4.0f, 1) == 1);
}

static void test_autoplay_constructed_chart(void)
{
    const float times[] = { 0.0f, 0.0f, 0.10f, 0.25f, 1.0f };
    const uint8_t lanes[] = { 0, 1, 0, 2, 3 };
    make_chart(times, lanes, 5);
    gameplay_init(&gp, &chart);

    int pressed = 0;
    int misses = 0;
    for (int step = 0; step <= 200; step++) {
        float now = (float)step * 0.01f;
        uint8_t held_out = 0;
        pressed += gameplay_autoplay(&gp, &chart, now, &held_out);
        CHECK(held_out == 0);
        int written;
        while ((written = gameplay_advance(&gp, &chart, now, events, 8)) > 0) {
            misses += written;
        }
    }

    CHECK(pressed == 5);
    CHECK(misses == 0);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_units == 4);
    CHECK(gp.scoring_events == 4);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.combo == 5);
    CHECK(gp.max_combo == 5);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 5);
    CHECK(gp.counts[JUDGE_MISS] == 0);
    CHECK(gp.notes_judged == 5);
    CHECK(gameplay_all_judged(&gp) == 1);
    for (int i = 0; i < 5; i++) {
        CHECK(note_judgement(&chart.notes[i]) == JUDGE_MARVELOUS);
    }

    {
        uint8_t held_out = 1;
        CHECK(gameplay_autoplay(&gp, &chart, 5.0f, &held_out) == 0);
        CHECK(held_out == 0);
    }
    CHECK(gp.notes_judged == 5);
    CHECK(gp.score == 100000000);
}

static void test_row_largest_signed_offset(void)
{
    const float times[] = { 1.0f, 1.0f };
    const uint8_t lanes[] = { 0, 1 };

    /* A negative Good offset on lane 0 and a positive Marvelous offset on
     * lane 1: the largest signed offset (+0.01) chooses Marvelous for the row. */
    make_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gp.scoring_units == 1);
    CHECK(gameplay_press(&gp, &chart, 0, 0.90f) == JUDGE_GOOD);
    CHECK_NEAR(chart.notes[0].offset, -0.10f, 1e-6f);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.combo == 0);
    CHECK(gp.last_judgement == -1);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.full_combo == 1);

    CHECK(gameplay_press(&gp, &chart, 1, 1.01f) == JUDGE_MARVELOUS);
    CHECK_NEAR(chart.notes[1].offset, 0.01f, 1e-6f);
    CHECK(gp.last_judgement == JUDGE_MARVELOUS);
    CHECK(gp.last_judgement_combo == 2);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 508);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_GOOD] == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_judged == 2);

    /* A positive Perfect offset outranks a negative Marvelous offset. */
    make_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 1.03f) == JUDGE_PERFECT);
    CHECK(gp.last_judgement == -1);
    CHECK(gp.score == 0);
    CHECK(gameplay_press(&gp, &chart, 1, 0.98f) == JUDGE_MARVELOUS);
    CHECK_NEAR(chart.notes[0].offset, 0.03f, 1e-6f);
    CHECK_NEAR(chart.notes[1].offset, -0.02f, 1e-6f);
    CHECK(gp.last_judgement == JUDGE_PERFECT);
    CHECK(gp.last_judgement_combo == 2);
    CHECK(gp.score == 90000000);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 508);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_PERFECT] == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
}

static void test_row_miss_overrides_chord(void)
{
    const float times[] = { 0.0f, 0.0f };
    const uint8_t lanes[] = { 0, 1 };
    make_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gp.scoring_units == 1);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.combo == 0);
    CHECK(gp.last_judgement == -1);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.notes_judged == 1);

    CHECK(gameplay_advance(&gp, &chart, 0.181f, events, 8) == 1);
    CHECK(events[0].lane == 1);
    CHECK(events[0].judgement == JUDGE_MISS);
    CHECK_NEAR(chart.notes[1].offset, 0.0f, 1e-6f);
    CHECK(gp.last_judgement == JUDGE_MISS);
    CHECK(gp.last_judgement_combo == 0);
    CHECK_NEAR(gp.last_judgement_time, 0.181f, 1e-6f);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 420);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 0);
    CHECK(gp.full_combo == 0);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.counts[JUDGE_MISS] == 1);
    CHECK(gp.notes_judged == 2);

    /* A chord drained one miss at a time resolves its row only on the last
     * note, applying the gauge drain once. */
    const float chord_times[] = { 2.0f, 2.0f };
    make_chart(chord_times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_advance(&gp, &chart, 3.0f, events, 1) == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.counts[JUDGE_MISS] == 1);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.last_judgement == -1);
    CHECK(gp.scoring_events == 0);
    CHECK(gameplay_advance(&gp, &chart, 3.0f, events, 1) == 1);
    CHECK(gp.notes_judged == 2);
    CHECK(gp.counts[JUDGE_MISS] == 2);
    CHECK(gp.gauge == 420);
    CHECK(gp.last_judgement == JUDGE_MISS);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.full_combo == 0);
}

static void test_score_progression_and_final_bonus(void)
{
    const float times[] = { 0.0f, 1.0f, 2.0f };
    const uint8_t lanes[] = { 0, 0, 0 };
    make_chart(times, lanes, 3);
    gameplay_init(&gp, &chart);
    CHECK(gp.scoring_units == 3);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.point_bonus_remaining == 100000000);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 16666666);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 83333334);
    CHECK(gameplay_press(&gp, &chart, 0, 1.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 49999999);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 50000001);
    CHECK(gameplay_press(&gp, &chart, 0, 2.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 3);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gameplay_score_event(&gp, 10, 1) == 0);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 3);

    /* The reusable score helper drives the same progression directly. */
    make_chart(times, lanes, 3);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_score_event(&gp, 10, 0) == 16666666);
    CHECK(gp.score == 16666666);
    CHECK(gp.point_bonus_remaining == 83333334);
    CHECK(gameplay_score_event(&gp, 10, 0) == 33333333);
    CHECK(gp.score == 49999999);
    CHECK(gp.point_bonus_remaining == 50000001);
    CHECK(gameplay_score_event(&gp, 10, 1) == 50000001);
    CHECK(gp.score == 100000000);
    CHECK(gp.point_bonus_remaining == 0);

    /* A Great final event is not eligible for the remaining point bonus. */
    const float two_times[] = { 0.0f, 1.0f };
    make_chart(two_times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 33333333);
    CHECK(gp.point_bonus_remaining == 66666667);
    CHECK(gameplay_press(&gp, &chart, 0, 1.07f) == JUDGE_GREAT);
    CHECK(gp.score == 66666666);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 1);
    CHECK(gp.last_judgement == JUDGE_GREAT);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.gauge == 512);
}

static void test_combo_great_continuation_and_resets(void)
{
    const float times[] = { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f };
    const uint8_t lanes[] = { 0, 0, 0, 0, 0, 0, 0 };
    make_chart(times, lanes, 7);
    gameplay_init(&gp, &chart);
    CHECK(gp.scoring_units == 7);

    CHECK(gameplay_press(&gp, &chart, 0, 0.08f) == JUDGE_GREAT);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 1);
    CHECK(gp.full_combo == 1);
    CHECK(gp.gauge == 504);
    CHECK(gameplay_press(&gp, &chart, 0, 1.04f) == JUDGE_PERFECT);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.gauge == 512);
    CHECK(gameplay_press(&gp, &chart, 0, 2.08f) == JUDGE_GREAT);
    CHECK(gp.combo == 3);
    CHECK(gp.max_combo == 3);
    CHECK(gp.full_combo == 1);
    CHECK(gp.gauge == 516);

    CHECK(gameplay_press(&gp, &chart, 0, 3.12f) == JUDGE_GOOD);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 3);
    CHECK(gp.full_combo == 0);
    CHECK(gp.gauge == 516);
    CHECK(gp.last_judgement_combo == 0);

    CHECK(gameplay_press(&gp, &chart, 0, 4.08f) == JUDGE_GREAT);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 3);
    CHECK(gp.gauge == 520);
    CHECK(gameplay_press(&gp, &chart, 0, 5.17f) == JUDGE_BOO);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 3);
    CHECK(gp.gauge == 480);
    CHECK(gameplay_advance(&gp, &chart, 6.3f, events, 8) == 1);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 3);
    CHECK(gp.gauge == 400);
    CHECK(gp.full_combo == 0);
    CHECK(gp.counts[JUDGE_GREAT] == 3);
    CHECK(gp.counts[JUDGE_PERFECT] == 1);
    CHECK(gp.counts[JUDGE_GOOD] == 1);
    CHECK(gp.counts[JUDGE_BOO] == 1);
    CHECK(gp.counts[JUDGE_MISS] == 1);
}

static void test_chord_combo_count(void)
{
    const float times[] = { 0.0f, 0.0f, 1.0f, 2.0f, 2.0f, 2.0f };
    const uint8_t lanes[] = { 0, 1, 2, 0, 1, 2 };
    make_chart(times, lanes, 6);
    gameplay_init(&gp, &chart);
    CHECK(gp.scoring_units == 3);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.combo == 0);
    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.score == 16666666);
    CHECK(gp.last_judgement_combo == 2);

    CHECK(gameplay_press(&gp, &chart, 2, 1.0f) == JUDGE_MARVELOUS);
    CHECK(gp.combo == 3);
    CHECK(gp.max_combo == 3);
    CHECK(gp.score == 49999999);

    CHECK(gameplay_press(&gp, &chart, 0, 2.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_press(&gp, &chart, 1, 2.0f) == JUDGE_MARVELOUS);
    CHECK(gp.combo == 3);
    CHECK(gp.last_judgement_combo == 3);
    CHECK(gameplay_press(&gp, &chart, 2, 2.0f) == JUDGE_MARVELOUS);
    CHECK(gp.combo == 6);
    CHECK(gp.max_combo == 6);
    CHECK(gp.last_judgement_combo == 6);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 3);
    CHECK(gp.gauge == 524);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 6);
    CHECK(gp.notes_judged == 6);
}

static void test_full_combo_flag(void)
{
    const float times[] = { 0.0f, 1.0f, 2.0f };
    const uint8_t lanes[] = { 0, 0, 0 };
    make_chart(times, lanes, 3);
    gameplay_init(&gp, &chart);
    CHECK(gp.full_combo == 1);

    CHECK(gameplay_press(&gp, &chart, 0, 0.08f) == JUDGE_GREAT);
    CHECK(gp.full_combo == 1);
    CHECK(gameplay_press(&gp, &chart, 0, 1.12f) == JUDGE_GOOD);
    CHECK(gp.full_combo == 0);
    CHECK(gameplay_press(&gp, &chart, 0, 2.0f) == JUDGE_MARVELOUS);
    CHECK(gp.full_combo == 0);

    const float one_time[] = { 0.0f };
    const uint8_t one_lane[] = { 0 };
    make_chart(one_time, one_lane, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.17f) == JUDGE_BOO);
    CHECK(gp.full_combo == 0);

    make_chart(one_time, one_lane, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_advance(&gp, &chart, 1.0f, events, 8) == 1);
    CHECK(gp.full_combo == 0);
}

static void test_hold_head_judgement_and_let_go(void)
{
    const float times[] = { 0.0f };
    const float ends[] = { 1.0f };
    const uint8_t lanes[] = { 0 };
    make_hold_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 1);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.scoring_units == 2);
    CHECK(gp.hold_clock_valid == 0);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 0);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_MARVELOUS);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK_NEAR(chart.notes[0].life, HOLD_LIFE_MAX, 1e-6f);
    CHECK_NEAR(chart.notes[0].offset, 0.0f, 1e-6f);
    CHECK(gp.score == 33333333);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 66666667);
    CHECK(gp.gauge == 508);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 1);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 0);

    /* The first update establishes the hold clock without decaying. */
    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0, hold_events, 8) == 0);
    CHECK(gp.hold_clock_valid == 1);
    CHECK_NEAR(gp.hold_clock, 0.0f, 1e-6f);
    CHECK_NEAR(chart.notes[0].life, HOLD_LIFE_MAX, 1e-6f);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);

    /* Releasing for the full 0.25 s window lets go immediately. */
    CHECK(gameplay_update_holds(&gp, &chart, 0.25f, 0, hold_events, 8) == 1);
    CHECK(hold_events[0].lane == 0);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_LETGO);
    CHECK_NEAR(hold_events[0].time, 0.25f, 1e-6f);
    CHECK(chart.notes[0].hold_state == HOLD_LETGO);
    CHECK_NEAR(chart.notes[0].life, 0.0f, 1e-6f);
    CHECK(gp.sustained_letgo == 1);
    CHECK(gp.sustained_held == 0);
    CHECK(gp.sustained_missed == 0);
    CHECK(gp.full_combo == 0);
    CHECK(gp.combo == 1);
    CHECK(gp.gauge == 428);
    CHECK(gp.score == 33333333);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_update_holds(&gp, &chart, 0.5f, 0, hold_events, 8) == 0);
    CHECK(gp.sustained_letgo == 1);

    /* A Boo head is still a non-Miss head and starts the hold active. */
    make_hold_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.18f) == JUDGE_BOO);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK_NEAR(chart.notes[0].life, HOLD_LIFE_MAX, 1e-6f);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == 460);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 0);
    CHECK(gp.counts[JUDGE_BOO] == 1);
    CHECK(gp.notes_judged == 1);
}

static void test_hold_missed_outcome_and_finish(void)
{
    const float times[] = { 0.0f };
    const float ends[] = { 1.0f };
    const uint8_t lanes[] = { 0 };
    make_hold_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);

    CHECK(gameplay_advance(&gp, &chart, 0.181f, events, 8) == 1);
    CHECK(events[0].lane == 0);
    CHECK(events[0].judgement == JUDGE_MISS);
    CHECK(chart.notes[0].hold_state == HOLD_PENDING_MISS);
    CHECK_NEAR(chart.notes[0].life, 0.0f, 1e-6f);
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_MISS);
    CHECK(gp.counts[JUDGE_MISS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 66666667);
    CHECK(gp.gauge == 420);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 0);
    CHECK(gp.last_judgement == JUDGE_MISS);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 0.5f, 1) == 0);

    CHECK(gameplay_update_holds(&gp, &chart, 0.5f, 0, hold_events, 8) == 0);
    CHECK(chart.notes[0].hold_state == HOLD_PENDING_MISS);
    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 0, hold_events, 8) == 1);
    CHECK(hold_events[0].lane == 0);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_MISSED);
    CHECK_NEAR(hold_events[0].time, 1.0f, 1e-6f);
    CHECK(chart.notes[0].hold_state == HOLD_MISSED);
    CHECK(gp.sustained_missed == 1);
    CHECK(gp.sustained_held == 0);
    CHECK(gp.sustained_letgo == 0);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 66666667);
    CHECK(gp.gauge == 420);
    CHECK(gp.counts[JUDGE_MISS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);

    /* End-of-song grace uses the hold tail time (1.0 + 2.5). */
    CHECK(gameplay_check_finished(&gp, &chart, 3.4f, 0) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 3.5f, 0) == 1);
    CHECK(gp.finished == 1);
}

static void test_hold_decay_and_repress(void)
{
    const float times[] = { 0.0f };
    const float ends[] = { 2.0f };
    const uint8_t lanes[] = { 0 };
    make_hold_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);

    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0, hold_events, 8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.125f, 0, hold_events, 8) == 0);
    CHECK_NEAR(chart.notes[0].life, 0.5f, 1e-5f);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);

    /* Pressing/continuing the lane restores full life before it runs out. */
    CHECK(gameplay_update_holds(&gp, &chart, 0.25f, 1u << 0, hold_events,
                                8) == 0);
    CHECK_NEAR(chart.notes[0].life, 1.0f, 1e-5f);
    CHECK(gameplay_update_holds(&gp, &chart, 0.35f, 0, hold_events, 8) == 0);
    CHECK_NEAR(chart.notes[0].life, 0.6f, 1e-5f);
    CHECK(gameplay_update_holds(&gp, &chart, 0.40f, 1u << 0, hold_events,
                                8) == 0);
    CHECK_NEAR(chart.notes[0].life, 1.0f, 1e-5f);

    CHECK(gameplay_update_holds(&gp, &chart, 2.0f, 1u << 0, hold_events,
                                8) == 1);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_HELD);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(gp.sustained_held == 1);
    CHECK(gp.sustained_letgo == 0);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 516);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 1);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
}

static void test_hold_release_near_tail_still_held(void)
{
    const float times[] = { 0.0f };
    const float ends[] = { 1.0f };
    const uint8_t lanes[] = { 0 };
    make_hold_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);

    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 1u << 0, hold_events,
                                8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.8f, 1u << 0, hold_events,
                                8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.9f, 0, hold_events, 8) == 0);
    CHECK_NEAR(chart.notes[0].life, 0.6f, 1e-5f);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);

    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 0, hold_events, 8) == 1);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_HELD);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(gp.sustained_held == 1);
    CHECK(gp.sustained_letgo == 0);
    CHECK(gp.score == 100000000);
    CHECK(gp.gauge == 516);
    CHECK(gp.full_combo == 1);
}

static void test_hold_scoring_units_and_events(void)
{
    const float times[] = { 0.0f, 2.0f };
    const uint8_t lanes[] = { 0, 1 };
    make_chart(times, lanes, 2);
    chart.notes[0].kind = NOTE_KIND_HOLD;
    chart.notes[0].end_time = 1.0f;
    chart.notes[0].hold_state = HOLD_IDLE;
    gameplay_init(&gp, &chart);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.scoring_units == 3);
    CHECK(gp.notes_total == 2);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 16666666);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 83333334);
    CHECK(gp.gauge == 508);
    CHECK(gp.combo == 1);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);

    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 1u << 0, hold_events,
                                8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 1u << 0, hold_events,
                                8) == 1);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_HELD);
    CHECK(gp.score == 49999999);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 50000001);
    CHECK(gp.gauge == 516);
    CHECK(gp.sustained_held == 1);
    CHECK(gp.combo == 1);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);

    CHECK(gameplay_press(&gp, &chart, 1, 2.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 3);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 524);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 2);
    CHECK(gp.notes_judged == 2);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
}

static void test_simultaneous_holds_and_capacity(void)
{
    const float times[] = { 0.0f, 0.0f };
    const float ends[] = { 1.0f, 1.0f };
    const uint8_t lanes[] = { 0, 1 };

    make_hold_chart(times, ends, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gp.sustained_total == 2);
    CHECK(gp.scoring_units == 3);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 0);
    CHECK(gp.combo == 0);
    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 16666666);
    CHECK(gp.point_bonus_remaining == 83333334);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.gauge == 508);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK(chart.notes[1].hold_state == HOLD_ACTIVE);

    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0x3, hold_events, 8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.8f, 1u << 0, hold_events,
                                8) == 1);
    CHECK(hold_events[0].lane == 1);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_LETGO);
    CHECK(chart.notes[1].hold_state == HOLD_LETGO);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK(gp.sustained_letgo == 1);
    CHECK(gp.full_combo == 0);
    CHECK(gp.combo == 2);
    CHECK(gp.gauge == 428);
    CHECK(gp.score == 16666666);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 50000001);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 0);

    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 1u << 0, hold_events,
                                8) == 1);
    CHECK(hold_events[0].lane == 0);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_HELD);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(gp.sustained_held == 1);
    CHECK(gp.sustained_letgo == 1);
    CHECK(gp.score == 66666667);
    CHECK(gp.scoring_events == 3);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 436);
    CHECK(gp.combo == 2);
    CHECK(gp.full_combo == 0);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);

    /* Smaller output capacity still resolves every hold outcome. */
    make_hold_chart(times, ends, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0x3, hold_events, 8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 0x3, hold_events, 1) == 1);
    CHECK(hold_events[0].lane == 0);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_HELD);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(chart.notes[1].hold_state == HOLD_HELD);
    CHECK(gp.sustained_held == 2);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 3);
    CHECK(gp.gauge == 524);
    CHECK(gp.full_combo == 1);

    /* Non-positive output capacity resolves outcomes without writing. */
    make_hold_chart(times, ends, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0x3, hold_events, 8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 0x3, hold_events, 0) == 0);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(chart.notes[1].hold_state == HOLD_HELD);
    CHECK(gp.sustained_held == 2);
    CHECK(gp.score == 100000000);

    /* NULL event output also resolves outcomes. */
    make_hold_chart(times, ends, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0x3, NULL, 8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 0x3, NULL, 8) == 0);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(chart.notes[1].hold_state == HOLD_HELD);
    CHECK(gp.sustained_held == 2);
    CHECK(gp.score == 100000000);
}

static void test_hold_let_go_failure_stops_updates(void)
{
    const float times[] = { 0.0f, 0.0f };
    const float ends[] = { 2.0f, 2.0f };
    const uint8_t lanes[] = { 0, 1 };
    make_hold_chart(times, ends, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 16666666);
    CHECK(gp.gauge == 508);
    CHECK(gp.scoring_events == 1);

    gp.gauge = 40;
    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0x3, hold_events, 8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.25f, 0, hold_events, 8) == 1);
    CHECK(hold_events[0].lane == 0);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_LETGO);
    CHECK(chart.notes[0].hold_state == HOLD_LETGO);
    CHECK(chart.notes[1].hold_state == HOLD_ACTIVE);
    CHECK_NEAR(chart.notes[1].life, HOLD_LIFE_MAX, 1e-6f);
    CHECK(gp.gauge == 0);
    CHECK(gp.failed == 1);
    CHECK(gp.finished == 1);
    CHECK(gp.sustained_letgo == 1);
    CHECK(gp.score == 16666666);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 50000001);
    CHECK(gp.combo == 2);
    CHECK(gp.full_combo == 0);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 0);

    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 0, hold_events, 8) == 0);
    CHECK(chart.notes[1].hold_state == HOLD_ACTIVE);
    CHECK_NEAR(chart.notes[1].life, HOLD_LIFE_MAX, 1e-6f);
}

static void test_hold_autoplay_lane_mask(void)
{
    const float times[] = { 0.0f, 1.5f };
    const uint8_t lanes[] = { 0, 1 };
    make_chart(times, lanes, 2);
    chart.notes[0].kind = NOTE_KIND_HOLD;
    chart.notes[0].end_time = 1.0f;
    chart.notes[0].hold_state = HOLD_IDLE;
    gameplay_init(&gp, &chart);
    CHECK(gp.scoring_units == 3);

    int pressed = 0;
    int misses = 0;
    int saw_hold_mask = 0;
    int hold_outcomes = 0;
    for (int step = 0; step <= 200; step++) {
        float now = (float)step * 0.01f;
        uint8_t held = 0;
        int written;

        pressed += gameplay_autoplay(&gp, &chart, now, &held);
        if (held & (1u << 0)) {
            saw_hold_mask = 1;
        }
        while ((written = gameplay_advance(&gp, &chart, now, events, 8)) > 0) {
            misses += written;
        }
        int hold_count =
            gameplay_update_holds(&gp, &chart, now, held, hold_events, 8);
        for (int i = 0; i < hold_count; i++) {
            CHECK(hold_events[i].lane == 0);
            CHECK(hold_events[i].outcome == HOLD_OUTCOME_HELD);
            hold_outcomes++;
        }
    }

    CHECK(pressed == 2);
    CHECK(misses == 0);
    CHECK(saw_hold_mask == 1);
    CHECK(hold_outcomes == 1);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_units == 3);
    CHECK(gp.scoring_events == 3);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 524);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.sustained_held == 1);
    CHECK(gp.sustained_letgo == 0);
    CHECK(gp.sustained_missed == 0);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 2);
    CHECK(gp.counts[JUDGE_MISS] == 0);
    CHECK(gp.notes_judged == 2);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(note_judgement(&chart.notes[1]) == JUDGE_MARVELOUS);
}

static void test_hold_init_resets_state(void)
{
    const float times[] = { 0.0f };
    const float ends[] = { 1.0f };
    const uint8_t lanes[] = { 0 };
    make_hold_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 1u << 0, hold_events,
                                8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.1f, 0, hold_events, 8) == 0);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK_NEAR(chart.notes[0].life, 0.6f, 1e-5f);
    CHECK(gp.hold_clock_valid == 1);

    gameplay_init(&gp, &chart);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK_NEAR(chart.notes[0].offset, 0.0f, 1e-6f);
    CHECK_NEAR(chart.notes[0].life, 0.0f, 1e-6f);
    CHECK(chart.notes[0].hold_state == HOLD_IDLE);
    CHECK(chart.notes[0].kind == NOTE_KIND_HOLD);
    CHECK_NEAR(chart.notes[0].end_time, 1.0f, 1e-6f);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.sustained_held == 0);
    CHECK(gp.sustained_letgo == 0);
    CHECK(gp.sustained_missed == 0);
    CHECK(gp.hold_clock_valid == 0);
    CHECK_NEAR(gp.hold_clock, 0.0f, 1e-6f);
    CHECK(gp.scoring_units == 2);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 0);
    CHECK(gp.full_combo == 1);
    CHECK(gp.notes_total == 1);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.point_bonus_remaining == GAMEPLAY_SCORE_MAX);
    CHECK(gp.last_judgement == -1);
    for (int j = 0; j < JUDGE_COUNT; j++) {
        CHECK(gp.counts[j] == 0);
    }
    CHECK(gameplay_holds_resolved(&gp, &chart) == 0);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK_NEAR(chart.notes[0].life, HOLD_LIFE_MAX, 1e-6f);
}

static void test_roll_head_decay_while_held_and_let_go(void)
{
    const float times[] = { 0.0f };
    const float ends[] = { 2.0f };
    const uint8_t lanes[] = { 0 };
    make_roll_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 1);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.scoring_units == 2);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(chart.notes[0].kind == NOTE_KIND_ROLL);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK_NEAR(chart.notes[0].life, HOLD_LIFE_MAX, 1e-6f);
    CHECK_NEAR(chart.notes[0].offset, 0.0f, 1e-6f);
    CHECK(gp.score == 33333333);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 66666667);
    CHECK(gp.gauge == 508);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 1);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_judged == 1);

    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 1u << 0, hold_events,
                                8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.25f, 1u << 0, hold_events,
                                8) == 0);
    CHECK_NEAR(chart.notes[0].life, 0.5f, 1e-5f);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);

    /* Holding the lane does not sustain a roll; it lets go at 0.5 s. */
    CHECK(gameplay_update_holds(&gp, &chart, 0.50f, 1u << 0, hold_events,
                                8) == 1);
    CHECK(hold_events[0].lane == 0);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_LETGO);
    CHECK_NEAR(hold_events[0].time, 0.50f, 1e-6f);
    CHECK(chart.notes[0].hold_state == HOLD_LETGO);
    CHECK_NEAR(chart.notes[0].life, 0.0f, 1e-6f);
    CHECK(gp.sustained_letgo == 1);
    CHECK(gp.sustained_held == 0);
    CHECK(gp.full_combo == 0);
    CHECK(gp.combo == 1);
    CHECK(gp.gauge == 428);
    CHECK(gp.score == 33333333);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_update_holds(&gp, &chart, 0.75f, 1u << 0, hold_events,
                                8) == 0);
    CHECK(gp.sustained_letgo == 1);
}

static void test_roll_repress_sustains_to_held(void)
{
    const float times[] = { 0.0f };
    const float ends[] = { 2.0f };
    const uint8_t lanes[] = { 0 };
    make_roll_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK(gp.score == 33333333);
    CHECK(gp.combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.last_judgement == JUDGE_MARVELOUS);

    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0, hold_events, 8) == 0);
    for (int i = 1; i <= 7; i++) {
        float t = 0.25f * (float)i;

        CHECK(gameplay_update_holds(&gp, &chart, t, 0, hold_events, 8) == 0);
        CHECK_NEAR(chart.notes[0].life, 0.5f, 1e-5f);
        CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);

        /* Roll body presses reset life without judging a note. */
        CHECK(gameplay_press(&gp, &chart, 0, t) == -1);
        CHECK_NEAR(chart.notes[0].life, HOLD_LIFE_MAX, 1e-5f);
        CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
        CHECK(gp.notes_judged == 1);
        CHECK(gp.combo == 1);
        CHECK(gp.score == 33333333);
        CHECK(gp.scoring_events == 1);
        CHECK(gp.last_judgement == JUDGE_MARVELOUS);
        CHECK_NEAR(gp.last_judgement_time, 0.0f, 1e-6f);
    }

    CHECK(gameplay_update_holds(&gp, &chart, 2.0f, 0, hold_events, 8) == 1);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_HELD);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(gp.sustained_held == 1);
    CHECK(gp.sustained_letgo == 0);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 516);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 1);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
}

static void test_roll_missed_outcome_and_finish(void)
{
    const float times[] = { 0.0f };
    const float ends[] = { 1.0f };
    const uint8_t lanes[] = { 0 };
    make_roll_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);

    CHECK(gameplay_advance(&gp, &chart, 0.181f, events, 8) == 1);
    CHECK(events[0].lane == 0);
    CHECK(events[0].judgement == JUDGE_MISS);
    CHECK(chart.notes[0].hold_state == HOLD_PENDING_MISS);
    CHECK_NEAR(chart.notes[0].life, 0.0f, 1e-6f);
    CHECK(gp.counts[JUDGE_MISS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 66666667);
    CHECK(gp.gauge == 420);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 0);
    CHECK(gp.last_judgement == JUDGE_MISS);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 0.5f, 1) == 0);

    CHECK(gameplay_update_holds(&gp, &chart, 0.5f, 0, hold_events, 8) == 0);
    CHECK(chart.notes[0].hold_state == HOLD_PENDING_MISS);
    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 0, hold_events, 8) == 1);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_MISSED);
    CHECK(chart.notes[0].hold_state == HOLD_MISSED);
    CHECK(gp.sustained_missed == 1);
    CHECK(gp.sustained_held == 0);
    CHECK(gp.sustained_letgo == 0);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.point_bonus_remaining == 66666667);
    CHECK(gp.gauge == 420);
    CHECK(gp.notes_judged == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);

    CHECK(gameplay_check_finished(&gp, &chart, 3.4f, 0) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 3.5f, 0) == 1);
}

static void test_simultaneous_hold_and_roll(void)
{
    const float times[] = { 0.0f, 0.0f };
    const float ends[] = { 1.0f, 1.0f };
    const uint8_t lanes[] = { 0, 1 };
    make_hold_chart(times, ends, lanes, 2);
    chart.notes[1].kind = NOTE_KIND_ROLL;
    gameplay_init(&gp, &chart);
    CHECK(gp.sustained_total == 2);
    CHECK(gp.scoring_units == 3);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 0);
    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.score == 16666666);
    CHECK(gp.point_bonus_remaining == 83333334);
    CHECK(gp.scoring_events == 1);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.gauge == 508);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK(chart.notes[1].hold_state == HOLD_ACTIVE);

    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 1u << 0, hold_events,
                                8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.25f, 1u << 0, hold_events,
                                8) == 0);
    CHECK_NEAR(chart.notes[0].life, 1.0f, 1e-5f);
    CHECK_NEAR(chart.notes[1].life, 0.5f, 1e-5f);
    CHECK(chart.notes[1].hold_state == HOLD_ACTIVE);

    CHECK(gameplay_update_holds(&gp, &chart, 0.5f, 1u << 0, hold_events,
                                8) == 1);
    CHECK(hold_events[0].lane == 1);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_LETGO);
    CHECK(chart.notes[1].hold_state == HOLD_LETGO);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK(gp.sustained_letgo == 1);
    CHECK(gp.full_combo == 0);
    CHECK(gp.combo == 2);
    CHECK(gp.gauge == 428);
    CHECK(gp.score == 16666666);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 50000001);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 0);

    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 1u << 0, hold_events,
                                8) == 1);
    CHECK(hold_events[0].lane == 0);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_HELD);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(gp.sustained_held == 1);
    CHECK(gp.sustained_letgo == 1);
    CHECK(gp.score == 66666667);
    CHECK(gp.scoring_events == 3);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 436);
    CHECK(gp.combo == 2);
    CHECK(gp.full_combo == 0);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
}

static void test_roll_autoplay_repress_and_held(void)
{
    const float times[] = { 0.0f, 1.5f };
    const uint8_t lanes[] = { 0, 1 };
    make_chart(times, lanes, 2);
    chart.notes[0].kind = NOTE_KIND_ROLL;
    chart.notes[0].end_time = 1.0f;
    chart.notes[0].hold_state = HOLD_IDLE;
    gameplay_init(&gp, &chart);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.scoring_units == 3);

    int pressed = 0;
    int misses = 0;
    int saw_roll_press = 0;
    int hold_outcomes = 0;
    for (int step = 0; step <= 200; step++) {
        float now = (float)step * 0.01f;
        uint8_t held = 0;
        int written;

        pressed += gameplay_autoplay(&gp, &chart, now, &held);
        if (held & (1u << 0)) {
            saw_roll_press = 1;
        }
        while ((written = gameplay_advance(&gp, &chart, now, events, 8)) > 0) {
            misses += written;
        }
        int hold_count =
            gameplay_update_holds(&gp, &chart, now, held, hold_events, 8);
        for (int i = 0; i < hold_count; i++) {
            CHECK(hold_events[i].lane == 0);
            CHECK(hold_events[i].outcome == HOLD_OUTCOME_HELD);
            hold_outcomes++;
        }
    }

    CHECK(pressed > 2);
    CHECK(misses == 0);
    CHECK(saw_roll_press == 1);
    CHECK(hold_outcomes == 1);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_units == 3);
    CHECK(gp.scoring_events == 3);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 524);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.sustained_held == 1);
    CHECK(gp.sustained_letgo == 0);
    CHECK(gp.sustained_missed == 0);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 2);
    CHECK(gp.counts[JUDGE_MISS] == 0);
    CHECK(gp.notes_judged == 2);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(chart.notes[0].hold_state == HOLD_HELD);
    CHECK(note_judgement(&chart.notes[1]) == JUDGE_MARVELOUS);
}

static void test_roll_init_resets_state(void)
{
    const float times[] = { 0.0f };
    const float ends[] = { 1.0f };
    const uint8_t lanes[] = { 0 };
    make_roll_chart(times, ends, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0, hold_events, 8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.1f, 0, hold_events, 8) == 0);
    CHECK(chart.notes[0].hold_state == HOLD_ACTIVE);
    CHECK_NEAR(chart.notes[0].life, 0.8f, 1e-5f);

    gameplay_init(&gp, &chart);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK_NEAR(chart.notes[0].offset, 0.0f, 1e-6f);
    CHECK_NEAR(chart.notes[0].life, 0.0f, 1e-6f);
    CHECK(chart.notes[0].hold_state == HOLD_IDLE);
    CHECK(chart.notes[0].kind == NOTE_KIND_ROLL);
    CHECK_NEAR(chart.notes[0].end_time, 1.0f, 1e-6f);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.sustained_held == 0);
    CHECK(gp.sustained_letgo == 0);
    CHECK(gp.sustained_missed == 0);
    CHECK(gp.hold_clock_valid == 0);
    CHECK(gp.scoring_units == 2);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 1);
    CHECK(gp.notes_total == 1);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.scoring_events == 0);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 0);
}

static void test_fakes_excluded_from_gameplay(void)
{
    memset(&chart, 0, sizeof chart);
    chart.note_count = 6;

    chart.notes[0].time = 0.0f;
    chart.notes[0].lane = 0;
    chart.notes[0].kind = NOTE_KIND_TAP;
    chart.notes[0].keysound_index = 7;

    chart.notes[1].time = 0.0f;
    chart.notes[1].end_time = 0.0f;
    chart.notes[1].lane = 1;
    chart.notes[1].kind = NOTE_KIND_FAKE;
    chart.notes[1].state = 5;
    chart.notes[1].offset = 1.0f;
    chart.notes[1].life = 0.5f;
    chart.notes[1].hold_state = HOLD_ACTIVE;

    chart.notes[2].time = 4.5f;
    chart.notes[2].end_time = 4.5f;
    chart.notes[2].lane = 2;
    chart.notes[2].kind = NOTE_KIND_FAKE;

    chart.notes[3].time = 1.0f;
    chart.notes[3].end_time = 2.0f;
    chart.notes[3].lane = 3;
    chart.notes[3].kind = NOTE_KIND_HOLD;

    chart.notes[4].time = 1.0f;
    chart.notes[4].end_time = 1.0f;
    chart.notes[4].lane = 1;
    chart.notes[4].kind = NOTE_KIND_FAKE;

    chart.notes[5].time = 3.0f;
    chart.notes[5].end_time = 3.0f;
    chart.notes[5].lane = 0;
    chart.notes[5].kind = NOTE_KIND_TAP;

    chart.keysound_file_count = 1;
    memcpy(chart.keysound_files[0], "click.wav", 10);
    chart.keysound_event_count = 1;
    chart.keysound_events[0].time = 0.5f;
    chart.keysound_events[0].index = 2;

    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 3);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.fakes_total == 3);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.scoring_units == 4);
    CHECK(chart.notes[0].keysound_index == 7);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(chart.notes[1].offset == 0.0f);
    CHECK(chart.notes[1].life == 0.0f);
    CHECK(chart.notes[1].hold_state == HOLD_IDLE);
    CHECK(chart.notes[2].state == NOTE_UNJUDGED);
    CHECK(chart.notes[4].state == NOTE_UNJUDGED);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.combo == 1);
    CHECK(gp.max_combo == 1);
    CHECK(gp.score == 10000000);
    CHECK(gp.gauge == 508);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(gp.last_judgement == JUDGE_MARVELOUS);

    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == -1);
    CHECK(gameplay_press(&gp, &chart, 2, 4.5f) == -1);
    CHECK(gameplay_press(&gp, &chart, 1, 1.0f) == -1);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.combo == 1);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(chart.notes[2].state == NOTE_UNJUDGED);
    CHECK(chart.notes[4].state == NOTE_UNJUDGED);

    CHECK(gameplay_press(&gp, &chart, 3, 1.0f) == JUDGE_MARVELOUS);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.score == 30000000);
    CHECK(gp.gauge == 516);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 2);
    CHECK(gp.notes_judged == 2);
    CHECK(chart.notes[3].hold_state == HOLD_ACTIVE);

    CHECK(gameplay_update_holds(&gp, &chart, 1.0f, 1u << 3, hold_events,
                                8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 2.0f, 1u << 3, hold_events,
                                8) == 1);
    CHECK(hold_events[0].lane == 3);
    CHECK(hold_events[0].outcome == HOLD_OUTCOME_HELD);
    CHECK(gp.sustained_held == 1);
    CHECK(gp.notes_judged == 2);
    CHECK(gp.score == 60000000);
    CHECK(gp.gauge == 524);
    CHECK(gp.combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(chart.notes[2].state == NOTE_UNJUDGED);
    CHECK(chart.notes[4].state == NOTE_UNJUDGED);

    CHECK(gameplay_advance(&gp, &chart, 3.2f, events, 8) == 1);
    CHECK(events[0].lane == 0);
    CHECK(events[0].judgement == JUDGE_MISS);
    CHECK(gp.counts[JUDGE_MISS] == 1);
    CHECK(gp.notes_judged == 3);
    CHECK(gp.score == 60000000);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 444);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 0);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(chart.notes[2].state == NOTE_UNJUDGED);
    CHECK(chart.notes[4].state == NOTE_UNJUDGED);

    /* Fakes do not extend the last-note grace time. */
    CHECK(gameplay_check_finished(&gp, &chart, 5.4f, 0) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 5.5f, 0) == 1);

    gameplay_init(&gp, &chart);
    CHECK(gp.fakes_total == 3);
    CHECK(gp.notes_total == 3);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.sustained_total == 1);
    CHECK(gp.sustained_held == 0);
    CHECK(gp.scoring_units == 4);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 1);
}

static void test_fakes_autoplay_and_keysound_only(void)
{
    const float times[] = { 0.0f, 0.0f, 0.5f, 1.0f };
    const uint8_t lanes[] = { 0, 1, 2, 0 };
    make_chart(times, lanes, 4);
    chart.notes[1].kind = NOTE_KIND_FAKE;
    chart.notes[2].kind = NOTE_KIND_FAKE;
    chart.keysound_file_count = 1;
    memcpy(chart.keysound_files[0], "click.wav", 10);
    chart.keysound_event_count = 1;
    chart.keysound_events[0].time = 0.5f;
    chart.keysound_events[0].index = 0;

    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 2);
    CHECK(gp.fakes_total == 2);
    CHECK(gp.scoring_units == 2);

    int pressed = 0;
    int misses = 0;
    for (int step = 0; step <= 150; step++) {
        float now = (float)step * 0.01f;
        uint8_t held = 0;
        int written;

        pressed += gameplay_autoplay(&gp, &chart, now, &held);
        while ((written = gameplay_advance(&gp, &chart, now, events, 8)) > 0) {
            misses += written;
        }
        CHECK(gameplay_update_holds(&gp, &chart, now, held, hold_events,
                                    8) == 0);
    }

    CHECK(pressed == 2);
    CHECK(misses == 0);
    CHECK(gp.notes_judged == 2);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 2);
    CHECK(gp.score == 100000000);
    CHECK(gp.gauge == 516);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.sustained_total == 0);
    CHECK(gp.sustained_held == 0);
    CHECK(gp.fakes_total == 2);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(chart.notes[2].state == NOTE_UNJUDGED);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_check_finished(&gp, &chart, 1.0f, 1) == 1);

    const char *ks_sm =
        "#TITLE:K;\n"
        "#MUSIC:m.ogg;\n"
        "#BPMS:0=120;\n"
        "#KEYSOUNDS: click.wav , beep.ogg;\n"
        "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n"
        "K[0]000\n"
        "K[1]000\n"
        ";";
    CHECK(sim_parse(ks_sm, strlen(ks_sm), &chart) == SIM_OK);
    CHECK(chart.note_count == 0);
    CHECK(chart.keysound_file_count == 2);
    CHECK(chart.keysound_event_count == 2);
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 0);
    CHECK(gp.fakes_total == 0);
    CHECK(gp.sustained_total == 0);
    CHECK(gp.scoring_units == 0);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == -1);
    CHECK(gameplay_advance(&gp, &chart, 10.0f, events, 8) == 0);
    {
        uint8_t held = 1;
        CHECK(gameplay_autoplay(&gp, &chart, 10.0f, &held) == 0);
        CHECK(held == 0);
    }
    CHECK(gameplay_check_finished(&gp, &chart, 2.49f, 0) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 2.5f, 0) == 1);
}

static void test_lift_release_windows_and_press_ignored(void)
{
    const float times[] = { 0.0f };
    const uint8_t lanes[] = { 0 };

    for (int j = JUDGE_MARVELOUS; j <= JUDGE_BOO; j++) {
        float window = JUDGEMENT_RULES[j].window;

        make_lift_chart(times, lanes, 1);
        gameplay_init(&gp, &chart);
        CHECK(gp.notes_total == 1);
        CHECK(gp.lifts_total == 1);
        CHECK(gp.lifts_hit == 0);
        CHECK(gp.mines_total == 0);
        CHECK(gp.scoring_units == 1);

        CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == -1);
        CHECK(note_judgement(&chart.notes[0]) == -1);
        CHECK(gp.notes_judged == 0);
        CHECK(gp.lifts_hit == 0);
        CHECK(gp.score == 0);
        CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
        CHECK(gp.combo == 0);
        CHECK(gp.full_combo == 1);

        CHECK(gameplay_release(&gp, &chart, 0, window) == j);
        CHECK(note_judgement(&chart.notes[0]) == j);
        CHECK_NEAR(chart.notes[0].offset, window, 1e-6f);
        CHECK(gp.counts[j] == 1);
        CHECK(gp.notes_judged == 1);
        CHECK(gp.lifts_hit == 1);
        CHECK(gp.score == JUDGEMENT_RULES[j].weight * 10000000);
        CHECK(gp.gauge == 500 + JUDGEMENT_RULES[j].gauge_delta);
        CHECK(gp.combo == (j <= JUDGE_GREAT ? 1 : 0));
        CHECK(gp.max_combo == (j <= JUDGE_GREAT ? 1 : 0));
        CHECK(gp.full_combo == (j <= JUDGE_GREAT ? 1 : 0));
        CHECK(gp.last_judgement == j);
        CHECK_NEAR(gp.last_judgement_time, window, 1e-6f);

        /* Early releases use the same windows. */
        make_lift_chart(times, lanes, 1);
        gameplay_init(&gp, &chart);
        CHECK(gameplay_press(&gp, &chart, 0, -window) == -1);
        CHECK(gameplay_release(&gp, &chart, 0, -window) == j);
        CHECK(note_judgement(&chart.notes[0]) == j);
        CHECK_NEAR(chart.notes[0].offset, -window, 1e-6f);
        CHECK(gp.score == JUDGEMENT_RULES[j].weight * 10000000);
        CHECK(gp.lifts_hit == 1);
        CHECK(gp.combo == (j <= JUDGE_GREAT ? 1 : 0));
    }

    make_lift_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);
    float outside = nextafterf(0.180f, 1.0f);
    CHECK(gameplay_release(&gp, &chart, 0, outside) == -1);
    CHECK(gameplay_release(&gp, &chart, 0, -outside) == -1);
    CHECK(note_judgement(&chart.notes[0]) == -1);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.lifts_hit == 0);
    CHECK(gp.last_judgement == -1);

    CHECK(gameplay_release(NULL, &chart, 0, 0.0f) == -1);
    CHECK(gameplay_release(&gp, NULL, 0, 0.0f) == -1);
    CHECK(gameplay_release(&gp, &chart, -1, 0.0f) == -1);
    CHECK(gameplay_release(&gp, &chart, SIM_LANES, 0.0f) == -1);
    gp.failed = 1;
    CHECK(gameplay_release(&gp, &chart, 0, 0.0f) == -1);
    CHECK(note_judgement(&chart.notes[0]) == -1);
}

static void test_lift_only_lifts_and_miss_advance(void)
{
    const float times[] = { 0.0f, 0.0f };
    const uint8_t lanes[] = { 0, 1 };
    make_chart(times, lanes, 2);
    chart.notes[0].kind = NOTE_KIND_LIFT;
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 2);
    CHECK(gp.lifts_total == 1);
    CHECK(gp.scoring_units == 1);

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == -1);
    CHECK(gameplay_release(&gp, &chart, 1, 0.0f) == -1);
    CHECK(note_judgement(&chart.notes[0]) == -1);
    CHECK(note_judgement(&chart.notes[1]) == -1);
    CHECK(gp.notes_judged == 0);

    /* The tap in the shared row judges by press, leaving the row pending. */
    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == JUDGE_MARVELOUS);
    CHECK(note_judgement(&chart.notes[1]) == JUDGE_MARVELOUS);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.score == 0);
    CHECK(gp.combo == 0);
    CHECK(gp.last_judgement == -1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 1);

    /* An unreleased lift misses through advance and resolves the row Miss. */
    CHECK(gameplay_advance(&gp, &chart, 0.181f, events, 8) == 1);
    CHECK(events[0].lane == 0);
    CHECK(events[0].judgement == JUDGE_MISS);
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_MISS);
    CHECK_NEAR(chart.notes[0].offset, 0.0f, 1e-6f);
    CHECK(gp.counts[JUDGE_MISS] == 1);
    CHECK(gp.lifts_hit == 0);
    CHECK(gp.notes_judged == 2);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == 420);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 0);
    CHECK(gp.last_judgement == JUDGE_MISS);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_release(&gp, &chart, 0, 1.0f) == -1);
}

static void test_lift_rows_scoring_and_combo(void)
{
    const float times[] = { 0.0f, 0.0f, 1.0f };
    const uint8_t lanes[] = { 0, 1, 2 };
    make_chart(times, lanes, 3);
    chart.notes[0].kind = NOTE_KIND_LIFT;
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 3);
    CHECK(gp.lifts_total == 1);
    CHECK(gp.scoring_units == 2);

    CHECK(gameplay_release(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.lifts_hit == 1);
    CHECK(gp.score == 0);
    CHECK(gp.combo == 0);
    CHECK(gp.last_judgement == -1);

    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.notes_judged == 2);
    CHECK(gp.score == 33333333);
    CHECK(gp.point_bonus_remaining == 66666667);
    CHECK(gp.gauge == 508);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.last_judgement == JUDGE_MARVELOUS);
    CHECK(gp.last_judgement_combo == 2);

    CHECK(gameplay_press(&gp, &chart, 2, 1.0f) == JUDGE_MARVELOUS);
    CHECK(gp.notes_judged == 3);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_events == 2);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 516);
    CHECK(gp.combo == 3);
    CHECK(gp.max_combo == 3);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 3);
    CHECK(gp.lifts_hit == 1);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
}

static void test_lift_autoplay_and_prehold_mask(void)
{
    const float times[] = { 0.0f, 0.5f };
    const uint8_t lanes[] = { 1, 0 };
    make_chart(times, lanes, 2);
    chart.notes[1].kind = NOTE_KIND_LIFT;
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 2);
    CHECK(gp.lifts_total == 1);
    CHECK(gp.scoring_units == 2);

    uint8_t held = 1;
    int actions = gameplay_autoplay(&gp, &chart, 0.0f, &held);
    CHECK(actions == 1);
    CHECK(held == 0);
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_MARVELOUS);
    CHECK(note_judgement(&chart.notes[1]) == -1);
    CHECK(gp.score == 33333333);
    CHECK(gp.combo == 1);

    held = 1;
    actions = gameplay_autoplay(&gp, &chart, 0.29f, &held);
    CHECK(actions == 0);
    CHECK(held == 0);

    held = 0;
    actions = gameplay_autoplay(&gp, &chart, 0.31f, &held);
    CHECK(actions == 0);
    CHECK(held == (1u << 0));
    CHECK(note_judgement(&chart.notes[1]) == -1);

    held = 1;
    actions = gameplay_autoplay(&gp, &chart, 0.50f, &held);
    CHECK(actions == 1);
    CHECK(held == 0);
    CHECK(note_judgement(&chart.notes[1]) == JUDGE_MARVELOUS);
    CHECK(gp.notes_judged == 2);
    CHECK(gp.lifts_hit == 1);
    CHECK(gp.score == 100000000);
    CHECK(gp.gauge == 516);
    CHECK(gp.combo == 2);
    CHECK(gp.max_combo == 2);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 2);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);

    held = 1;
    CHECK(gameplay_autoplay(&gp, &chart, 0.60f, &held) == 0);
    CHECK(held == 0);

    /* A late frame still releases the lift at its ideal time. */
    make_lift_chart(times + 1, lanes, 1);
    chart.notes[0].lane = 0;
    gameplay_init(&gp, &chart);
    held = 1;
    CHECK(gameplay_autoplay(&gp, &chart, 0.60f, &held) == 1);
    CHECK(held == 0);
    CHECK(note_judgement(&chart.notes[0]) == JUDGE_MARVELOUS);
    CHECK(gp.lifts_hit == 1);
}

static void test_lift_finish_and_grace(void)
{
    const float times[] = { 2.0f };
    const uint8_t lanes[] = { 0 };
    make_lift_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_check_finished(&gp, &chart, 0.0f, 1) == 0);
    CHECK(gameplay_press(&gp, &chart, 0, 2.0f) == -1);
    CHECK(gameplay_release(&gp, &chart, 0, 2.0f) == JUDGE_MARVELOUS);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_check_finished(&gp, &chart, 4.4f, 0) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 4.5f, 0) == 1);
}

static void test_lift_init_resets_counters(void)
{
    const float times[] = { 0.0f, 1.0f };
    const uint8_t lanes[] = { 0, 1 };
    make_lift_chart(times, lanes, 2);
    chart.notes[1].kind = NOTE_KIND_FAKE;
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 1);
    CHECK(gp.lifts_total == 1);
    CHECK(gp.lifts_hit == 0);
    CHECK(gp.fakes_total == 1);
    CHECK(gp.mines_total == 0);
    CHECK(gp.mines_hit == 0);
    CHECK(gp.mines_avoided == 0);
    CHECK(gp.scoring_units == 1);

    CHECK(gameplay_release(&gp, &chart, 0, 0.0f) == JUDGE_MARVELOUS);
    CHECK(gp.lifts_hit == 1);
    CHECK(gp.notes_judged == 1);
    CHECK(gp.score == 100000000);

    gp.mines_total = 4;
    gp.mines_hit = 2;
    gp.mines_avoided = 1;
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 1);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.lifts_total == 1);
    CHECK(gp.lifts_hit == 0);
    CHECK(gp.fakes_total == 1);
    CHECK(gp.mines_total == 0);
    CHECK(gp.mines_hit == 0);
    CHECK(gp.mines_avoided == 0);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 1);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK_NEAR(chart.notes[0].offset, 0.0f, 1e-6f);
    CHECK_NEAR(chart.notes[0].life, 0.0f, 1e-6f);
    CHECK(chart.notes[0].hold_state == HOLD_IDLE);
    CHECK(chart.notes[1].kind == NOTE_KIND_FAKE);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
}

static void test_mine_press_windows_and_ignored(void)
{
    const float times[] = { 0.0f };
    const uint8_t lanes[] = { 0 };

    make_mine_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 0);
    CHECK(gp.mines_total == 1);
    CHECK(gp.mines_hit == 0);
    CHECK(gp.mines_avoided == 0);
    CHECK(gp.scoring_units == 0);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 0);

    gp.combo = 3;
    gp.max_combo = 3;
    gp.full_combo = 1;
    CHECK(gameplay_press(&gp, &chart, 0, GAMEPLAY_MINE_WINDOW_SEC) ==
          GAMEPLAY_MINE_HIT_RESULT);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(note_judgement(&chart.notes[0]) == -1);
    CHECK(gp.mines_hit == 1);
    CHECK(gp.mines_avoided == 0);
    CHECK(gp.gauge == 340);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.point_bonus_remaining == 100000000);
    CHECK(gp.combo == 3);
    CHECK(gp.max_combo == 3);
    CHECK(gp.full_combo == 1);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.last_judgement == -1);
    for (int j = 0; j < JUDGE_COUNT; j++) {
        CHECK(gp.counts[j] == 0);
    }
    CHECK(gameplay_mines_resolved(&gp, &chart) == 1);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == -1);

    /* Early press inside the inclusive window also hits. */
    make_mine_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, -GAMEPLAY_MINE_WINDOW_SEC) ==
          GAMEPLAY_MINE_HIT_RESULT);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(gp.gauge == 340);
    CHECK(gp.mines_hit == 1);

    /* Strictly outside the window is ignored. */
    make_mine_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);
    float outside = nextafterf(GAMEPLAY_MINE_WINDOW_SEC, 1.0f);
    CHECK(gameplay_press(&gp, &chart, 0, outside) == -1);
    CHECK(gameplay_press(&gp, &chart, 0, -outside) == -1);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK(gp.mines_hit == 0);
    CHECK(gp.gauge == 500);

    /* Wrong lane never triggers the mine. */
    CHECK(gameplay_press(&gp, &chart, 1, 0.0f) == -1);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);

    /* Nearest mine in the lane wins; earlier note breaks ties. */
    const float near_times[] = { 0.0f, 0.05f };
    const uint8_t near_lanes[] = { 0, 0 };
    make_mine_chart(near_times, near_lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.04f) ==
          GAMEPLAY_MINE_HIT_RESULT);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK(chart.notes[1].state == NOTE_MINE_HIT);
    CHECK(gp.mines_hit == 1);

    const float tie_times[] = { 0.0f, 0.0625f };
    make_mine_chart(tie_times, near_lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_press(&gp, &chart, 0, 0.03125f) ==
          GAMEPLAY_MINE_HIT_RESULT);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(gp.mines_hit == 1);

    /* A mine hit consumes the press instead of judging a nearby tap. */
    const float mixed_times[] = { 0.0f, 0.05f };
    make_chart(mixed_times, near_lanes, 2);
    chart.notes[0].kind = NOTE_KIND_MINE;
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 1);
    CHECK(gp.mines_total == 1);
    CHECK(gp.scoring_units == 1);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) ==
          GAMEPLAY_MINE_HIT_RESULT);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.mines_hit == 1);

    make_mine_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);
    gp.failed = 1;
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == -1);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
}

static void test_mine_gauge_failure(void)
{
    const float times[] = { 0.0f };
    const uint8_t lanes[] = { 0 };
    make_mine_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);
    gp.gauge = 100;
    gp.combo = 4;
    gp.max_combo = 4;
    gp.full_combo = 1;

    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == GAMEPLAY_MINE_HIT_RESULT);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(gp.mines_hit == 1);
    CHECK(gp.gauge == 0);
    CHECK(gp.failed == 1);
    CHECK(gp.finished == 1);
    CHECK(gp.score == 0);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.combo == 4);
    CHECK(gp.max_combo == 4);
    CHECK(gp.full_combo == 1);
    CHECK(gp.notes_judged == 0);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) == -1);
    CHECK(gameplay_release(&gp, &chart, 0, 0.0f) == -1);
    CHECK(gameplay_update_mines(&gp, &chart, 0.0f, 0, mine_events, 8) == 0);
    CHECK(gameplay_update_holds(&gp, &chart, 0.0f, 0, hold_events, 8) == 0);
    CHECK(gameplay_advance(&gp, &chart, 10.0f, events, 8) == 0);
}

static void test_mine_update_held_crossing_and_avoid(void)
{
    const float one_time[] = { 1.0f };
    const uint8_t lane0[] = { 0 };

    /* Held lane crossing the mine within the window hits it. */
    make_mine_chart(one_time, lane0, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_update_mines(&gp, &chart, 0.5f, 1u << 0, mine_events,
                                8) == 0);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK(gameplay_update_mines(&gp, &chart, 1.0f, 1u << 0, mine_events,
                                8) == 1);
    CHECK(mine_events[0].lane == 0);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_HIT);
    CHECK_NEAR(mine_events[0].time, 1.0f, 1e-6f);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(gp.mines_hit == 1);
    CHECK(gp.gauge == 340);
    CHECK(gp.score == 0);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 1);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 1);
    CHECK(gameplay_update_mines(&gp, &chart, 1.0f, 1u << 0, mine_events,
                                8) == 0);
    CHECK(gp.mines_hit == 1);

    /* Releasing before the mine time avoids it once the window passes. */
    make_mine_chart(one_time, lane0, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_update_mines(&gp, &chart, 0.5f, 1u << 0, mine_events,
                                8) == 0);
    CHECK(gameplay_update_mines(&gp, &chart, 1.0f, 0, mine_events, 8) == 0);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    CHECK(gameplay_update_mines(&gp, &chart, 1.1f, 0, mine_events, 8) == 1);
    CHECK(mine_events[0].lane == 0);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_AVOIDED);
    CHECK_NEAR(mine_events[0].time, 1.1f, 1e-6f);
    CHECK(chart.notes[0].state == NOTE_MINE_AVOIDED);
    CHECK(gp.mines_avoided == 1);
    CHECK(gp.gauge == 500);
    CHECK(gp.score == 0);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 1);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 1);
    CHECK(gameplay_update_mines(&gp, &chart, 1.2f, 0, mine_events, 8) == 0);
    CHECK(gp.mines_avoided == 1);

    /* Window boundary is inclusive for held hits and avoided only past it. */
    const float zero_time[] = { 0.0f };
    make_mine_chart(zero_time, lane0, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_update_mines(&gp, &chart, GAMEPLAY_MINE_WINDOW_SEC, 0,
                                mine_events, 8) == 0);
    CHECK(chart.notes[0].state == NOTE_UNJUDGED);
    float outside = nextafterf(GAMEPLAY_MINE_WINDOW_SEC, 1.0f);
    CHECK(gameplay_update_mines(&gp, &chart, outside, 0, mine_events,
                                8) == 1);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_AVOIDED);
    CHECK(chart.notes[0].state == NOTE_MINE_AVOIDED);

    make_mine_chart(zero_time, lane0, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_update_mines(&gp, &chart, GAMEPLAY_MINE_WINDOW_SEC,
                                1u << 0, mine_events, 8) == 1);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_HIT);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(gp.gauge == 340);

    /* Chord mines in separate lanes resolve independently. */
    const float chord_times[] = { 0.0f, 0.0f };
    const uint8_t chord_lanes[] = { 0, 1 };
    make_mine_chart(chord_times, chord_lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gp.mines_total == 2);
    CHECK(gameplay_press(&gp, &chart, 0, 0.0f) ==
          GAMEPLAY_MINE_HIT_RESULT);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(gp.mines_hit == 1);
    CHECK(gp.gauge == 340);
    CHECK(gameplay_update_mines(&gp, &chart, 0.0f, 0, mine_events, 8) == 0);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(gameplay_update_mines(&gp, &chart, outside, 0, mine_events,
                                8) == 1);
    CHECK(mine_events[0].lane == 1);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_AVOIDED);
    CHECK(chart.notes[1].state == NOTE_MINE_AVOIDED);
    CHECK(gp.mines_hit == 1);
    CHECK(gp.mines_avoided == 1);
    CHECK(gp.gauge == 340);

    make_mine_chart(chord_times, chord_lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_update_mines(&gp, &chart, 0.0f, 1u << 0, mine_events,
                                8) == 1);
    CHECK(mine_events[0].lane == 0);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_HIT);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(gameplay_update_mines(&gp, &chart, outside, 1u << 0, mine_events,
                                8) == 1);
    CHECK(mine_events[0].lane == 1);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_AVOIDED);
    CHECK(chart.notes[1].state == NOTE_MINE_AVOIDED);
    CHECK(gp.mines_hit == 1);
    CHECK(gp.mines_avoided == 1);
    CHECK(gp.gauge == 340);
}

static void test_mine_update_events_capacity_and_null(void)
{
    const float times[] = { 0.0f, 0.0f };
    const uint8_t lanes[] = { 0, 1 };

    make_mine_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_update_mines(&gp, &chart, 0.2f, 0, NULL, 8) == 0);
    CHECK(chart.notes[0].state == NOTE_MINE_AVOIDED);
    CHECK(chart.notes[1].state == NOTE_MINE_AVOIDED);
    CHECK(gp.mines_avoided == 2);
    CHECK(gp.gauge == 500);

    make_mine_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_update_mines(&gp, &chart, 0.2f, 0, mine_events, 0) == 0);
    CHECK(chart.notes[0].state == NOTE_MINE_AVOIDED);
    CHECK(chart.notes[1].state == NOTE_MINE_AVOIDED);
    CHECK(gp.mines_avoided == 2);

    make_mine_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_update_mines(&gp, &chart, 0.2f, 0, mine_events, 1) == 1);
    CHECK(mine_events[0].lane == 0);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_AVOIDED);
    CHECK_NEAR(mine_events[0].time, 0.2f, 1e-6f);
    CHECK(chart.notes[0].state == NOTE_MINE_AVOIDED);
    CHECK(chart.notes[1].state == NOTE_MINE_AVOIDED);
    CHECK(gp.mines_avoided == 2);

    /* HIT events also respect output capacity while resolving both mines. */
    make_mine_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_update_mines(&gp, &chart, 0.0f, 0x3, mine_events, 1) == 1);
    CHECK(mine_events[0].lane == 0);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_HIT);
    CHECK_NEAR(mine_events[0].time, 0.0f, 1e-6f);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(chart.notes[1].state == NOTE_MINE_HIT);
    CHECK(gp.mines_hit == 2);
    CHECK(gp.gauge == 180);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 1);

    CHECK(gameplay_update_mines(NULL, &chart, 0.0f, 0, mine_events, 8) == 0);
    CHECK(gameplay_update_mines(&gp, NULL, 0.0f, 0, mine_events, 8) == 0);
    CHECK(gameplay_mines_resolved(NULL, &chart) == 0);
    CHECK(gameplay_mines_resolved(&gp, NULL) == 1);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 1);

    /* A mine hit that empties the gauge stops further mine updates. */
    make_mine_chart(times, lanes, 2);
    gameplay_init(&gp, &chart);
    gp.gauge = 100;
    CHECK(gameplay_update_mines(&gp, &chart, 0.0f, 0x3, mine_events,
                                8) == 1);
    CHECK(mine_events[0].lane == 0);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_HIT);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(gp.mines_hit == 1);
    CHECK(gp.mines_avoided == 0);
    CHECK(gp.gauge == 0);
    CHECK(gp.failed == 1);
    CHECK(gp.finished == 1);
    CHECK(gp.score == 0);
    CHECK(gp.combo == 0);
    CHECK(gp.full_combo == 1);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 0);
    CHECK(gameplay_update_mines(&gp, &chart, 1.0f, 0, mine_events, 8) == 0);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
}

static void test_mine_finish_and_grace(void)
{
    const float times[] = { 2.0f };
    const uint8_t lanes[] = { 0 };
    make_mine_chart(times, lanes, 1);
    gameplay_init(&gp, &chart);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 0.0f, 1) == 0);

    CHECK(gameplay_update_mines(&gp, &chart, 2.1f, 0, mine_events, 8) == 1);
    CHECK(mine_events[0].outcome == MINE_OUTCOME_AVOIDED);
    CHECK(chart.notes[0].state == NOTE_MINE_AVOIDED);
    CHECK(gp.mines_avoided == 1);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 1);

    /* End-of-song grace includes the mine time (2.0 + 2.5). */
    CHECK(gameplay_check_finished(&gp, &chart, 4.4f, 0) == 0);
    CHECK(gameplay_check_finished(&gp, &chart, 4.5f, 0) == 1);
}

static const char *const SPECIALS_GAMEPLAY_SM =
    "#TITLE:Specials;\n"
    "#MUSIC:m.ogg;\n"
    "#BPMS:0=120;\n"
    "#KEYSOUNDS:click.wav;\n"
    "#NOTES:dance-single::Easy:2:0,0,0,0,0:\n"
    "1000\n"
    "0L00\n"
    "00M0\n"
    "000F\n"
    ",\n"
    "1[0]K00\n"
    "0100\n"
    "0010\n"
    "0001\n"
    ";";

static void test_mines_autoplay_and_init_reset(void)
{
    CHECK(sim_parse(SPECIALS_GAMEPLAY_SM, strlen(SPECIALS_GAMEPLAY_SM),
                    &chart) == SIM_OK);
    CHECK(chart.note_count == 8);
    CHECK(chart.keysound_file_count == 1);
    CHECK(chart.keysound_event_count == 1);
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 6);
    CHECK(gp.lifts_total == 1);
    CHECK(gp.mines_total == 1);
    CHECK(gp.fakes_total == 1);
    CHECK(gp.sustained_total == 0);
    CHECK(gp.scoring_units == 6);

    int actions = 0;
    int misses = 0;
    int mine_events_seen = 0;
    int saw_mine_held = 0;
    for (int step = 0; step <= 400; step++) {
        float now = (float)step * 0.01f;
        uint8_t held = 0;
        int written;

        actions += gameplay_autoplay(&gp, &chart, now, &held);
        if (held & (1u << 2)) {
            saw_mine_held = 1;
        }
        while ((written = gameplay_advance(&gp, &chart, now, events, 8)) > 0) {
            misses += written;
        }
        CHECK(gameplay_update_holds(&gp, &chart, now, held, hold_events,
                                    8) == 0);
        int mine_count =
            gameplay_update_mines(&gp, &chart, now, held, mine_events, 8);

        for (int i = 0; i < mine_count; i++) {
            CHECK(mine_events[i].lane == 2);
            CHECK(mine_events[i].outcome == MINE_OUTCOME_AVOIDED);
            mine_events_seen++;
        }
    }

    CHECK(actions == 6);
    CHECK(misses == 0);
    CHECK(saw_mine_held == 0);
    CHECK(mine_events_seen == 1);
    CHECK(gp.score == 100000000);
    CHECK(gp.scoring_units == 6);
    CHECK(gp.scoring_events == 6);
    CHECK(gp.point_bonus_remaining == 0);
    CHECK(gp.gauge == 548);
    CHECK(gp.combo == 6);
    CHECK(gp.max_combo == 6);
    CHECK(gp.full_combo == 1);
    CHECK(gp.counts[JUDGE_MARVELOUS] == 6);
    CHECK(gp.notes_total == 6);
    CHECK(gp.notes_judged == 6);
    CHECK(gp.lifts_total == 1);
    CHECK(gp.lifts_hit == 1);
    CHECK(gp.mines_total == 1);
    CHECK(gp.mines_hit == 0);
    CHECK(gp.mines_avoided == 1);
    CHECK(gp.fakes_total == 1);
    CHECK(gameplay_all_judged(&gp) == 1);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 1);
    CHECK(chart.notes[2].state == NOTE_MINE_AVOIDED);
    CHECK(chart.notes[3].state == NOTE_UNJUDGED);
    CHECK(gameplay_check_finished(&gp, &chart, 4.0f, 1) == 1);

    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 6);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.lifts_total == 1);
    CHECK(gp.lifts_hit == 0);
    CHECK(gp.mines_total == 1);
    CHECK(gp.mines_hit == 0);
    CHECK(gp.mines_avoided == 0);
    CHECK(gp.fakes_total == 1);
    CHECK(gp.sustained_total == 0);
    CHECK(gp.scoring_units == 6);
    CHECK(gp.score == 0);
    CHECK(gp.gauge == GAMEPLAY_GAUGE_START);
    CHECK(gp.combo == 0);
    CHECK(gp.max_combo == 0);
    CHECK(gp.full_combo == 1);
    CHECK(gp.scoring_events == 0);
    CHECK(gp.point_bonus_remaining == GAMEPLAY_SCORE_MAX);
    CHECK(gp.last_judgement == -1);
    for (int j = 0; j < JUDGE_COUNT; j++) {
        CHECK(gp.counts[j] == 0);
    }
    CHECK(chart.notes[2].state == NOTE_UNJUDGED);
    CHECK(chart.notes[3].state == NOTE_UNJUDGED);
    CHECK(gameplay_all_judged(&gp) == 0);
    CHECK(gameplay_holds_resolved(&gp, &chart) == 1);
    CHECK(gameplay_mines_resolved(&gp, &chart) == 0);

    /* A synthetic autoplay press on a mine consumes that press first. */
    const float conflict_times[] = { 0.0f, 0.0f };
    const uint8_t conflict_lanes[] = { 0, 0 };
    make_chart(conflict_times, conflict_lanes, 2);
    chart.notes[0].kind = NOTE_KIND_MINE;
    gameplay_init(&gp, &chart);
    CHECK(gp.notes_total == 1);
    CHECK(gp.mines_total == 1);
    CHECK(gp.scoring_units == 1);
    uint8_t held = 1;
    CHECK(gameplay_autoplay(&gp, &chart, 0.0f, &held) == 1);
    CHECK(held == 0);
    CHECK(chart.notes[0].state == NOTE_MINE_HIT);
    CHECK(chart.notes[1].state == NOTE_UNJUDGED);
    CHECK(gp.mines_hit == 1);
    CHECK(gp.notes_judged == 0);
    CHECK(gp.gauge == 340);

    held = 1;
    CHECK(gameplay_autoplay(&gp, &chart, 0.01f, &held) == 1);
    CHECK(held == 0);
    CHECK(chart.notes[1].state == (uint8_t)(JUDGE_MARVELOUS + 1));
    CHECK(gp.notes_judged == 1);
    CHECK(gp.gauge == 348);
    CHECK(gp.combo == 1);
}

int main(void)
{
    run_test("judgement_rules_table", test_judgement_rules_table);
    run_test("judgement_for_error_boundaries",
             test_judgement_for_error_boundaries);
    run_test("judgement_names", test_judgement_names);
    run_test("press_marvelous_and_state", test_press_marvelous_and_state);
    run_test("press_windows_and_scores", test_press_windows_and_scores);
    run_test("press_ignored_outside_and_empty",
             test_press_ignored_outside_and_empty);
    run_test("press_earliest_note_and_lanes",
             test_press_earliest_note_and_lanes);
    run_test("press_chord_and_repeat", test_press_chord_and_repeat);
    run_test("row_largest_signed_offset", test_row_largest_signed_offset);
    run_test("row_miss_overrides_chord", test_row_miss_overrides_chord);
    run_test("advance_miss_boundary", test_advance_miss_boundary);
    run_test("advance_cap_and_drain", test_advance_cap_and_drain);
    run_test("score_progression_and_final_bonus",
             test_score_progression_and_final_bonus);
    run_test("combo_score_and_max_combo", test_combo_score_and_max_combo);
    run_test("combo_great_continuation_and_resets",
             test_combo_great_continuation_and_resets);
    run_test("chord_combo_count", test_chord_combo_count);
    run_test("full_combo_flag", test_full_combo_flag);
    run_test("dance_gauge_and_failure", test_dance_gauge_and_failure);
    run_test("mash_does_not_build_combo", test_mash_does_not_build_combo);
    run_test("finish_predicate", test_finish_predicate);
    run_test("init_resets_state", test_init_resets_state);
    run_test("null_and_invalid_guards", test_null_and_invalid_guards);
    run_test("autoplay_sm_fixture", test_autoplay_sm_fixture);
    run_test("autoplay_constructed_chart", test_autoplay_constructed_chart);
    run_test("hold_head_judgement_and_let_go",
             test_hold_head_judgement_and_let_go);
    run_test("hold_missed_outcome_and_finish",
             test_hold_missed_outcome_and_finish);
    run_test("hold_decay_and_repress", test_hold_decay_and_repress);
    run_test("hold_release_near_tail_still_held",
             test_hold_release_near_tail_still_held);
    run_test("hold_scoring_units_and_events",
             test_hold_scoring_units_and_events);
    run_test("simultaneous_holds_and_capacity",
             test_simultaneous_holds_and_capacity);
    run_test("hold_let_go_failure_stops_updates",
             test_hold_let_go_failure_stops_updates);
    run_test("hold_autoplay_lane_mask", test_hold_autoplay_lane_mask);
    run_test("hold_init_resets_state", test_hold_init_resets_state);
    run_test("roll_head_decay_while_held_and_let_go",
             test_roll_head_decay_while_held_and_let_go);
    run_test("roll_repress_sustains_to_held",
             test_roll_repress_sustains_to_held);
    run_test("roll_missed_outcome_and_finish",
             test_roll_missed_outcome_and_finish);
    run_test("simultaneous_hold_and_roll", test_simultaneous_hold_and_roll);
    run_test("roll_autoplay_repress_and_held",
             test_roll_autoplay_repress_and_held);
    run_test("roll_init_resets_state", test_roll_init_resets_state);
    run_test("fakes_excluded_from_gameplay",
             test_fakes_excluded_from_gameplay);
    run_test("fakes_autoplay_and_keysound_only",
             test_fakes_autoplay_and_keysound_only);
    run_test("lift_release_windows_and_press_ignored",
             test_lift_release_windows_and_press_ignored);
    run_test("lift_only_lifts_and_miss_advance",
             test_lift_only_lifts_and_miss_advance);
    run_test("lift_rows_scoring_and_combo",
             test_lift_rows_scoring_and_combo);
    run_test("lift_autoplay_and_prehold_mask",
             test_lift_autoplay_and_prehold_mask);
    run_test("lift_finish_and_grace", test_lift_finish_and_grace);
    run_test("lift_init_resets_counters", test_lift_init_resets_counters);
    run_test("mine_press_windows_and_ignored",
             test_mine_press_windows_and_ignored);
    run_test("mine_gauge_failure", test_mine_gauge_failure);
    run_test("mine_update_held_crossing_and_avoid",
             test_mine_update_held_crossing_and_avoid);
    run_test("mine_update_events_capacity_and_null",
             test_mine_update_events_capacity_and_null);
    run_test("mine_finish_and_grace", test_mine_finish_and_grace);
    run_test("mines_autoplay_and_init_reset",
             test_mines_autoplay_and_init_reset);

    printf("%d tests run, %d failures\n", tests_run, failures);
    return failures == 0 ? 0 : 1;
}
