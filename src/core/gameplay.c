#include "gameplay.h"

#include <math.h>
#include <string.h>

#define GAMEPLAY_ROLL_AUTOPLAY_THRESHOLD 0.5f

/* StepMania 5.1 default dance rules: ScoreKeeperNormal point weights and
 * LifeMeterBar normal gauge deltas for a scored row. */
const JudgementRule JUDGEMENT_RULES[JUDGE_COUNT] = {
    { 0.0225f, 10, 8 },
    { 0.045f, 9, 8 },
    { 0.090f, 5, 4 },
    { 0.135f, 0, 0 },
    { 0.180f, 0, -40 },
    { 0.0f, 0, -80 },
};

static const char *const JUDGEMENT_NAMES[JUDGE_COUNT] = {
    "Marvelous",
    "Perfect",
    "Great",
    "Good",
    "Boo",
    "Miss",
};

static int chart_note_count(const Chart *chart)
{
    int count = chart->note_count;
    if (count < 0) {
        return 0;
    }
    if (count > CHART_MAX_NOTES) {
        return CHART_MAX_NOTES;
    }
    return count;
}

static int is_playable_note(const Note *note)
{
    return note->kind == NOTE_KIND_TAP || note->kind == NOTE_KIND_HOLD ||
           note->kind == NOTE_KIND_ROLL || note->kind == NOTE_KIND_LIFT;
}

static int is_pressable_note(const Note *note)
{
    return note->kind == NOTE_KIND_TAP || note->kind == NOTE_KIND_HOLD ||
           note->kind == NOTE_KIND_ROLL;
}

static int is_sustained_note(const Note *note)
{
    return note->kind == NOTE_KIND_HOLD || note->kind == NOTE_KIND_ROLL;
}

static int count_scoring_units(const Chart *chart)
{
    int count = chart_note_count(chart);
    int units = 0;

    for (int i = 0; i < count; i++) {
        int seen = 0;

        if (!is_playable_note(&chart->notes[i])) {
            continue;
        }
        for (int j = 0; j < i; j++) {
            if (!is_playable_note(&chart->notes[j])) {
                continue;
            }
            if (chart->notes[j].time == chart->notes[i].time) {
                seen = 1;
                break;
            }
        }
        if (!seen) {
            units++;
        }
    }
    return units;
}

int note_judgement(const Note *note)
{
    if (note == NULL || note->state == NOTE_UNJUDGED ||
        note->state > (uint8_t)JUDGE_COUNT) {
        return -1;
    }
    return (int)note->state - 1;
}

int judgement_for_error(float error)
{
    float magnitude = fabsf(error);
    for (int i = 0; i < JUDGE_MISS; i++) {
        if (magnitude <= JUDGEMENT_RULES[i].window) {
            return i;
        }
    }
    /* Later than the Boo window; NaN fails all comparisons and lands here. */
    return JUDGE_MISS;
}

const char *judgement_name(int judgement)
{
    if (judgement < 0 || judgement >= JUDGE_COUNT) {
        return NULL;
    }
    return JUDGEMENT_NAMES[judgement];
}

int gameplay_score_event(Gameplay *g, int weight, int eligible)
{
    if (g == NULL || g->scoring_units <= 0 ||
        g->scoring_events >= g->scoring_units) {
        return 0;
    }
    int64_t n = (int64_t)g->scoring_events + 1;
    int64_t units = (int64_t)g->scoring_units;
    int64_t triangle = units * (units + 1) / 2;
    int64_t z = (int64_t)GAMEPLAY_SCORE_Z;
    int64_t points = ((int64_t)weight * n * z) / triangle;
    int64_t max_points = (10LL * n * z) / triangle;
    int added = (int)points;

    g->scoring_events++;
    g->score += added;
    g->point_bonus_remaining -= (int)max_points;
    if (n == units && eligible) {
        g->score += g->point_bonus_remaining;
        added += g->point_bonus_remaining;
        g->point_bonus_remaining = 0;
    }
    return added;
}

static void resolve_row(Gameplay *g, Chart *chart, float row_time, float now)
{
    int count = chart_note_count(chart);
    int row_notes = 0;
    int best = -1;
    int row_miss = 0;
    int judgement;

    for (int i = 0; i < count; i++) {
        Note *note = &chart->notes[i];
        int note_result;

        if (!is_playable_note(note) || note->time != row_time) {
            continue;
        }
        note_result = note_judgement(note);
        if (note_result < 0) {
            return;
        }
        row_notes++;
        if (note_result == JUDGE_MISS) {
            row_miss = 1;
        }
        if (best < 0 || note->offset > chart->notes[best].offset) {
            best = i;
        }
    }
    if (row_notes == 0 || best < 0) {
        return;
    }
    judgement = row_miss ? JUDGE_MISS : note_judgement(&chart->notes[best]);
    if (judgement < 0 || judgement >= JUDGE_COUNT) {
        return;
    }
    gameplay_score_event(g, JUDGEMENT_RULES[judgement].weight,
                         judgement <= JUDGE_PERFECT);
    if (judgement >= JUDGE_GOOD) {
        /* StepMania dance ComboMaintain is W3 (Great): Good, Boo and Miss
         * all break the combo and clear full combo. */
        g->combo = 0;
        g->full_combo = 0;
    } else {
        g->combo += row_notes;
        if (g->combo > g->max_combo) {
            g->max_combo = g->combo;
        }
    }
    g->gauge += JUDGEMENT_RULES[judgement].gauge_delta;
    if (g->gauge > GAMEPLAY_GAUGE_MAX) {
        g->gauge = GAMEPLAY_GAUGE_MAX;
    }
    if (g->gauge <= 0) {
        g->gauge = 0;
        g->failed = 1;
        g->finished = 1;
    }
    g->last_judgement = judgement;
    g->last_judgement_combo = g->combo;
    g->last_judgement_time = now;
}

static int apply_note_judgement(Gameplay *g, Chart *chart, int index,
                                int judgement, float offset, float now)
{
    Note *note = &chart->notes[index];
    float row_time = note->time;

    note->state = (uint8_t)(judgement + 1);
    note->offset = offset;
    if (is_sustained_note(note)) {
        if (judgement == JUDGE_MISS) {
            note->hold_state = HOLD_PENDING_MISS;
            note->life = 0.0f;
        } else {
            note->hold_state = HOLD_ACTIVE;
            note->life = HOLD_LIFE_MAX;
        }
    }
    g->counts[judgement]++;
    g->notes_judged++;
    resolve_row(g, chart, row_time, now);
    return judgement;
}

void gameplay_init(Gameplay *g, Chart *chart)
{
    if (g == NULL) {
        return;
    }
    memset(g, 0, sizeof(*g));
    g->last_judgement = -1;
    g->gauge = GAMEPLAY_GAUGE_START;
    g->full_combo = 1;
    g->point_bonus_remaining = GAMEPLAY_SCORE_MAX;
    g->hold_clock = 0.0f;
    g->hold_clock_valid = 0;
    if (chart == NULL) {
        return;
    }
    int count = chart_note_count(chart);
    int playable = 0;

    for (int i = 0; i < count; i++) {
        Note *note = &chart->notes[i];

        note->state = NOTE_UNJUDGED;
        note->offset = 0.0f;
        note->life = 0.0f;
        note->hold_state = HOLD_IDLE;
        if (is_sustained_note(note)) {
            g->sustained_total++;
        } else if (note->kind == NOTE_KIND_FAKE) {
            g->fakes_total++;
        } else if (note->kind == NOTE_KIND_LIFT) {
            g->lifts_total++;
        } else if (note->kind == NOTE_KIND_MINE) {
            g->mines_total++;
        }
        if (is_playable_note(note)) {
            playable++;
        }
    }
    g->notes_total = playable;
    g->scoring_units = count_scoring_units(chart) + g->sustained_total;
}

static void reset_active_roll_life(Chart *chart, int lane)
{
    int count = chart_note_count(chart);

    for (int i = 0; i < count; i++) {
        Note *note = &chart->notes[i];

        if (note->kind == NOTE_KIND_ROLL &&
            note->hold_state == HOLD_ACTIVE &&
            note->lane == (uint8_t)lane) {
            note->life = HOLD_LIFE_MAX;
        }
    }
}

static void hit_mine(Gameplay *g, Note *note)
{
    note->state = NOTE_MINE_HIT;
    g->mines_hit++;
    g->gauge += GAMEPLAY_MINE_GAUGE_DELTA;
    if (g->gauge <= 0) {
        g->gauge = 0;
        g->failed = 1;
        g->finished = 1;
    }
}

static int find_mine_in_window(const Chart *chart, int lane, float now)
{
    int count = chart_note_count(chart);
    int best = -1;
    float best_diff = 0.0f;

    for (int i = 0; i < count; i++) {
        const Note *note = &chart->notes[i];
        float diff;

        if (note->kind != NOTE_KIND_MINE || note->lane != (uint8_t)lane ||
            note->state != NOTE_UNJUDGED) {
            continue;
        }
        diff = fabsf(now - note->time);
        if (!(diff <= GAMEPLAY_MINE_WINDOW_SEC)) {
            continue;
        }
        if (best < 0 || diff < best_diff ||
            (diff == best_diff && note->time < chart->notes[best].time)) {
            best = i;
            best_diff = diff;
        }
    }
    return best;
}

int gameplay_press(Gameplay *g, Chart *chart, int lane, float now)
{
    if (g == NULL || chart == NULL || g->failed) {
        return -1;
    }
    if (lane < 0 || lane >= SIM_LANES) {
        return -1;
    }
    reset_active_roll_life(chart, lane);
    int count = chart_note_count(chart);
    int mine = find_mine_in_window(chart, lane, now);

    if (mine >= 0) {
        hit_mine(g, &chart->notes[mine]);
        return GAMEPLAY_MINE_HIT_RESULT;
    }
    float window = JUDGEMENT_RULES[JUDGE_BOO].window;
    int best = -1;
    for (int i = 0; i < count; i++) {
        const Note *note = &chart->notes[i];
        if (!is_pressable_note(note) || note->lane != (uint8_t)lane ||
            note->state != NOTE_UNJUDGED) {
            continue;
        }
        if (!(note->time >= now - window)) {
            continue;
        }
        if (best < 0 || note->time < chart->notes[best].time) {
            best = i;
        }
    }
    if (best < 0) {
        return -1;
    }
    Note *note = &chart->notes[best];
    if (!(note->time <= now + window)) {
        return -1;
    }
    float offset = now - note->time;
    int judgement = judgement_for_error(offset);
    if (judgement == JUDGE_MISS) {
        judgement = JUDGE_BOO;
    }
    return apply_note_judgement(g, chart, best, judgement, offset, now);
}

int gameplay_release(Gameplay *g, Chart *chart, int lane, float now)
{
    if (g == NULL || chart == NULL || g->failed) {
        return -1;
    }
    if (lane < 0 || lane >= SIM_LANES) {
        return -1;
    }
    int count = chart_note_count(chart);
    float window = JUDGEMENT_RULES[JUDGE_BOO].window;
    int best = -1;

    for (int i = 0; i < count; i++) {
        const Note *note = &chart->notes[i];

        if (note->kind != NOTE_KIND_LIFT || note->lane != (uint8_t)lane ||
            note->state != NOTE_UNJUDGED) {
            continue;
        }
        if (!(note->time >= now - window)) {
            continue;
        }
        if (best < 0 || note->time < chart->notes[best].time) {
            best = i;
        }
    }
    if (best < 0) {
        return -1;
    }
    Note *note = &chart->notes[best];
    if (!(note->time <= now + window)) {
        return -1;
    }
    float offset = now - note->time;
    int judgement = judgement_for_error(offset);

    if (judgement == JUDGE_MISS) {
        judgement = JUDGE_BOO;
    }
    int result = apply_note_judgement(g, chart, best, judgement, offset, now);

    if (judgement != JUDGE_MISS) {
        g->lifts_hit++;
    }
    return result;
}

static int find_oldest_miss(const Chart *chart, float now, float window)
{
    int count = chart_note_count(chart);
    int best = -1;
    for (int i = 0; i < count; i++) {
        const Note *note = &chart->notes[i];
        if (!is_playable_note(note) || note->state != NOTE_UNJUDGED) {
            continue;
        }
        if (!(now - note->time > window)) {
            continue;
        }
        if (best < 0 || note->time < chart->notes[best].time) {
            best = i;
        }
    }
    return best;
}

int gameplay_advance(Gameplay *g, Chart *chart, float now, JudgementEvent *out,
                     int max_out)
{
    if (g == NULL || chart == NULL || out == NULL || max_out <= 0 ||
        g->failed) {
        return 0;
    }
    float window = JUDGEMENT_RULES[JUDGE_BOO].window;
    int written = 0;
    while (written < max_out && !g->failed) {
        int index = find_oldest_miss(chart, now, window);
        if (index < 0) {
            break;
        }
        Note *note = &chart->notes[index];
        apply_note_judgement(g, chart, index, JUDGE_MISS, 0.0f, now);
        out[written].lane = note->lane;
        out[written].judgement = (uint8_t)JUDGE_MISS;
        out[written].note_time = note->time;
        out[written].judgement_time = now;
        written++;
    }
    return written;
}

static void append_hold_event(HoldEvent *out, int max_out, int *written,
                              uint8_t lane, uint8_t outcome, float now)
{
    if (out == NULL || *written >= max_out) {
        return;
    }
    out[*written].lane = lane;
    out[*written].outcome = outcome;
    out[*written].time = now;
    (*written)++;
}

int gameplay_update_holds(Gameplay *g, Chart *chart, float now,
                          uint8_t held_lanes, HoldEvent *out, int max_out)
{
    if (g == NULL || chart == NULL || g->failed) {
        return 0;
    }
    float dt = 0.0f;

    if (!g->hold_clock_valid) {
        g->hold_clock = now;
        g->hold_clock_valid = 1;
    } else {
        dt = now - g->hold_clock;
        if (dt < 0.0f) {
            dt = 0.0f;
        }
        g->hold_clock = now;
    }

    int count = chart_note_count(chart);
    int written = 0;
    for (int i = 0; i < count; i++) {
        Note *note = &chart->notes[i];
        uint8_t lane_bit;

        if (!is_sustained_note(note)) {
            continue;
        }
        if (note->hold_state == HOLD_PENDING_MISS) {
            if (now >= note->end_time) {
                note->hold_state = HOLD_MISSED;
                g->sustained_missed++;
                append_hold_event(out, max_out, &written, note->lane,
                                  HOLD_OUTCOME_MISSED, now);
            }
            continue;
        }
        if (note->hold_state != HOLD_ACTIVE) {
            continue;
        }
        lane_bit = note->lane < SIM_LANES
                       ? (uint8_t)(1u << note->lane)
                       : (uint8_t)0;
        if (note->kind == NOTE_KIND_HOLD && lane_bit != 0 &&
            (held_lanes & lane_bit) != 0) {
            note->life = HOLD_LIFE_MAX;
        } else {
            float window = note->kind == NOTE_KIND_ROLL
                               ? GAMEPLAY_ROLL_WINDOW_SEC
                               : GAMEPLAY_HOLD_WINDOW_SEC;

            note->life -= dt / window;
            if (note->life < 0.0f) {
                note->life = 0.0f;
            }
        }
        if (note->life <= 0.0f) {
            note->life = 0.0f;
            note->hold_state = HOLD_LETGO;
            g->sustained_letgo++;
            g->full_combo = 0;
            g->gauge += JUDGEMENT_RULES[JUDGE_MISS].gauge_delta;
            if (g->gauge <= 0) {
                g->gauge = 0;
                g->failed = 1;
                g->finished = 1;
            }
            gameplay_score_event(g, 0, 0);
            append_hold_event(out, max_out, &written, note->lane,
                              HOLD_OUTCOME_LETGO, now);
            if (g->failed) {
                break;
            }
        } else if (now >= note->end_time) {
            note->hold_state = HOLD_HELD;
            g->sustained_held++;
            g->gauge += JUDGEMENT_RULES[JUDGE_MARVELOUS].gauge_delta;
            if (g->gauge > GAMEPLAY_GAUGE_MAX) {
                g->gauge = GAMEPLAY_GAUGE_MAX;
            }
            gameplay_score_event(g, JUDGEMENT_RULES[JUDGE_MARVELOUS].weight,
                                 1);
            append_hold_event(out, max_out, &written, note->lane,
                              HOLD_OUTCOME_HELD, now);
        }
    }
    return written;
}

static void append_mine_event(MineEvent *out, int max_out, int *written,
                              uint8_t lane, uint8_t outcome, float now)
{
    if (out == NULL || *written >= max_out) {
        return;
    }
    out[*written].lane = lane;
    out[*written].outcome = outcome;
    out[*written].time = now;
    (*written)++;
}

int gameplay_update_mines(Gameplay *g, Chart *chart, float now,
                          uint8_t held_lanes, MineEvent *out, int max_out)
{
    if (g == NULL || chart == NULL || g->failed) {
        return 0;
    }
    int count = chart_note_count(chart);
    int written = 0;

    for (int i = 0; i < count; i++) {
        Note *note = &chart->notes[i];
        uint8_t lane_bit;

        if (note->kind != NOTE_KIND_MINE ||
            note->state != NOTE_UNJUDGED) {
            continue;
        }
        lane_bit = note->lane < SIM_LANES
                       ? (uint8_t)(1u << note->lane)
                       : (uint8_t)0;
        if (lane_bit != 0 && (held_lanes & lane_bit) != 0 &&
            now >= note->time &&
            now - note->time <= GAMEPLAY_MINE_WINDOW_SEC) {
            hit_mine(g, note);
            append_mine_event(out, max_out, &written, note->lane,
                              MINE_OUTCOME_HIT, now);
            if (g->failed) {
                break;
            }
        } else if (now - note->time > GAMEPLAY_MINE_WINDOW_SEC) {
            note->state = NOTE_MINE_AVOIDED;
            g->mines_avoided++;
            append_mine_event(out, max_out, &written, note->lane,
                              MINE_OUTCOME_AVOIDED, now);
        }
    }
    return written;
}

int gameplay_holds_resolved(const Gameplay *g, const Chart *chart)
{
    if (g == NULL) {
        return 0;
    }
    if (chart == NULL) {
        return 1;
    }
    int count = chart_note_count(chart);
    for (int i = 0; i < count; i++) {
        const Note *note = &chart->notes[i];

        if (!is_sustained_note(note)) {
            continue;
        }
        if (note->hold_state != HOLD_HELD &&
            note->hold_state != HOLD_LETGO &&
            note->hold_state != HOLD_MISSED) {
            return 0;
        }
    }
    return 1;
}

int gameplay_mines_resolved(const Gameplay *g, const Chart *chart)
{
    if (g == NULL) {
        return 0;
    }
    if (chart == NULL) {
        return 1;
    }
    int count = chart_note_count(chart);
    for (int i = 0; i < count; i++) {
        const Note *note = &chart->notes[i];

        if (note->kind != NOTE_KIND_MINE) {
            continue;
        }
        if (note->state != NOTE_MINE_HIT &&
            note->state != NOTE_MINE_AVOIDED) {
            return 0;
        }
    }
    return 1;
}

int gameplay_failed(const Gameplay *g)
{
    return g != NULL && g->failed;
}

int gameplay_all_judged(const Gameplay *g)
{
    return g != NULL && g->notes_judged >= g->notes_total;
}

int gameplay_check_finished(Gameplay *g, const Chart *chart, float now,
                            int audio_finished)
{
    if (g == NULL) {
        return 0;
    }
    if (g->finished) {
        return 1;
    }
    if (!gameplay_all_judged(g) || !gameplay_holds_resolved(g, chart) ||
        !gameplay_mines_resolved(g, chart)) {
        return 0;
    }
    float last_note_time = 0.0f;
    if (chart != NULL) {
        int count = chart_note_count(chart);
        int found = 0;

        for (int i = 0; i < count; i++) {
            const Note *note = &chart->notes[i];

            if (!is_playable_note(note) &&
                note->kind != NOTE_KIND_MINE) {
                continue;
            }
            if (!found || note->time > last_note_time) {
                last_note_time = note->time;
                found = 1;
            }
            if (is_sustained_note(note) &&
                note->end_time > last_note_time) {
                last_note_time = note->end_time;
            }
        }
    }
    if (audio_finished || now >= last_note_time + GAMEPLAY_END_GRACE_SEC) {
        g->finished = 1;
    }
    return g->finished;
}

static int lift_lane_has_mine_conflict(const Chart *chart, int lane,
                                       float now, float lift_time)
{
    int count = chart_note_count(chart);

    for (int i = 0; i < count; i++) {
        const Note *note = &chart->notes[i];

        if (note->kind != NOTE_KIND_MINE || note->state != NOTE_UNJUDGED ||
            note->lane != (uint8_t)lane) {
            continue;
        }
        if (note->time >= now - GAMEPLAY_MINE_WINDOW_SEC &&
            note->time <= lift_time + GAMEPLAY_MINE_WINDOW_SEC) {
            return 1;
        }
    }
    return 0;
}

int gameplay_autoplay(Gameplay *g, Chart *chart, float now,
                      uint8_t *held_lanes_out)
{
    if (held_lanes_out != NULL) {
        *held_lanes_out = 0;
    }
    if (g == NULL || chart == NULL || g->failed) {
        return 0;
    }
    int count = chart_note_count(chart);
    int actions = 0;

    for (int i = 0; i < count; i++) {
        Note *note = &chart->notes[i];

        if (note->kind != NOTE_KIND_LIFT || note->state != NOTE_UNJUDGED) {
            continue;
        }
        if (!(note->time <= now)) {
            continue;
        }
        if (gameplay_release(g, chart, (int)note->lane, note->time) >= 0) {
            actions++;
        }
        if (g->failed) {
            return actions;
        }
    }
    for (int i = 0; i < count; i++) {
        Note *note = &chart->notes[i];

        if (!is_pressable_note(note) || note->state != NOTE_UNJUDGED) {
            continue;
        }
        if (!(note->time <= now)) {
            continue;
        }
        if (gameplay_press(g, chart, (int)note->lane, note->time) >= 0) {
            actions++;
        }
        if (g->failed) {
            return actions;
        }
    }
    for (int i = 0; i < count; i++) {
        Note *note = &chart->notes[i];

        if (note->lane >= SIM_LANES || !is_sustained_note(note) ||
            note->hold_state != HOLD_ACTIVE) {
            continue;
        }
        if (note->kind == NOTE_KIND_HOLD) {
            if (held_lanes_out != NULL) {
                *held_lanes_out |= (uint8_t)(1u << note->lane);
            }
        } else if (note->kind == NOTE_KIND_ROLL &&
                   note->life < GAMEPLAY_ROLL_AUTOPLAY_THRESHOLD) {
            reset_active_roll_life(chart, note->lane);
            actions++;
            if (held_lanes_out != NULL) {
                *held_lanes_out |= (uint8_t)(1u << note->lane);
            }
        }
    }
    if (held_lanes_out != NULL) {
        for (int i = 0; i < count; i++) {
            const Note *note = &chart->notes[i];
            float remaining;

            if (note->kind != NOTE_KIND_LIFT ||
                note->state != NOTE_UNJUDGED || note->lane >= SIM_LANES) {
                continue;
            }
            remaining = note->time - now;
            if (!(remaining > 0.0f) ||
                remaining > GAMEPLAY_AUTOPLAY_LIFT_HOLD_SEC) {
                continue;
            }
            if (lift_lane_has_mine_conflict(chart, (int)note->lane, now,
                                            note->time)) {
                continue;
            }
            *held_lanes_out |= (uint8_t)(1u << note->lane);
        }
    }
    return actions;
}
