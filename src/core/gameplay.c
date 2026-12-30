#include "gameplay.h"

#include <math.h>
#include <string.h>

/* StepMania-style anti-mash rules: Good (W4) and Boo (W5) award no score,
 * no gauge gain (Boo drains gauge), and break combo. Only Great or better
 * (W3+/W2/W1) scores points and extends combo. */
const JudgementRule JUDGEMENT_RULES[JUDGE_COUNT] = {
    { 0.0225f, 1000, 40 },
    { 0.045f, 700, 30 },
    { 0.090f, 400, 20 },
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

static int apply_judgement(Gameplay *g, Note *note, int judgement, float now)
{
    note->state = (uint8_t)(judgement + 1);
    g->score += JUDGEMENT_RULES[judgement].score_value;
    if (judgement >= JUDGE_GOOD) {
        /* StepMania dance ComboMaintain is W3 (Great): Good, Boo and Miss
         * all break the combo. */
        g->combo = 0;
    } else {
        g->combo++;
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
    g->counts[judgement]++;
    g->notes_judged++;
    g->last_judgement = judgement;
    g->last_judgement_combo = g->combo;
    g->last_judgement_time = now;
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
    if (chart == NULL) {
        return;
    }
    int count = chart_note_count(chart);
    for (int i = 0; i < count; i++) {
        chart->notes[i].state = NOTE_UNJUDGED;
    }
    g->notes_total = count;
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
    int judgement = judgement_for_error(now - note->time);
    return apply_judgement(g, note, judgement, now);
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
        apply_judgement(g, note, JUDGE_MISS, now);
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
