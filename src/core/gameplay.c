#include "gameplay.h"

#include <math.h>
#include <string.h>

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

static int count_scoring_units(const Chart *chart)
{
    int count = chart_note_count(chart);
    int units = 0;

    for (int i = 0; i < count; i++) {
        int seen = 0;

        for (int j = 0; j < i; j++) {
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

        if (note->time != row_time) {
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
    if (chart == NULL) {
        return;
    }
    int count = chart_note_count(chart);
    for (int i = 0; i < count; i++) {
        chart->notes[i].state = NOTE_UNJUDGED;
        chart->notes[i].offset = 0.0f;
    }
    g->notes_total = count;
    g->scoring_units = count_scoring_units(chart);
}

int gameplay_press(Gameplay *g, Chart *chart, int lane, float now)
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
        if (note->lane != (uint8_t)lane || note->state != NOTE_UNJUDGED) {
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
    return apply_note_judgement(g, chart, best, judgement, offset, now);
}

static int find_oldest_miss(const Chart *chart, float now, float window)
{
    int count = chart_note_count(chart);
    int best = -1;
    for (int i = 0; i < count; i++) {
        const Note *note = &chart->notes[i];
        if (note->state != NOTE_UNJUDGED) {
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
    if (!gameplay_all_judged(g)) {
        return 0;
    }
    float last_note_time = 0.0f;
    if (chart != NULL) {
        int count = chart_note_count(chart);
        if (count > 0) {
            last_note_time = chart->notes[0].time;
            for (int i = 1; i < count; i++) {
                if (chart->notes[i].time > last_note_time) {
                    last_note_time = chart->notes[i].time;
                }
            }
        }
    }
    if (audio_finished || now >= last_note_time + GAMEPLAY_END_GRACE_SEC) {
        g->finished = 1;
    }
    return g->finished;
}

int gameplay_autoplay(Gameplay *g, Chart *chart, float now)
{
    if (g == NULL || chart == NULL) {
        return 0;
    }
    int count = chart_note_count(chart);
    int pressed = 0;
    for (int i = 0; i < count; i++) {
        Note *note = &chart->notes[i];
        if (note->state != NOTE_UNJUDGED) {
            continue;
        }
        if (!(note->time <= now)) {
            continue;
        }
        if (gameplay_press(g, chart, (int)note->lane, note->time) >= 0) {
            pressed++;
        }
    }
    return pressed;
}
