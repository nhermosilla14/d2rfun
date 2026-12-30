#ifndef D2R_GAMEPLAY_H
#define D2R_GAMEPLAY_H

#include <stdint.h>

#include "simfile.h"

/* Song end is reported once all notes are judged and either the audio ended
 * or this many seconds have passed since the last note. */
#define GAMEPLAY_END_GRACE_SEC 2.5f

/* Dance gauge units (0..GAMEPLAY_GAUGE_MAX, i.e. 0..100%). A good hit raises
 * it up to the cap; a Boo or Miss lowers it. Reaching 0 fails the song. */
#define GAMEPLAY_GAUGE_MAX 1000
#define GAMEPLAY_GAUGE_START 500

/* StepMania ScoreKeeperNormal scale: an all-Marvelous normal song totals
 * GAMEPLAY_SCORE_MAX, built from scoring events weighted by triangles. */
#define GAMEPLAY_SCORE_MAX 100000000
#define GAMEPLAY_SCORE_Z 10000000

typedef enum {
    JUDGE_MARVELOUS = 0,
    JUDGE_PERFECT,
    JUDGE_GREAT,
    JUDGE_GOOD,
    JUDGE_BOO,
    JUDGE_MISS,
    JUDGE_COUNT
} Judgement;

/* window is the inclusive upper bound of the absolute timing error in
 * seconds; weight is the StepMania point weight for scoring events (10
 * Marvelous, 9 Perfect, 5 Great, 0 Good/Boo/Miss) and gauge_delta is applied
 * once to the dance gauge for a scored row with this judgement. */
typedef struct {
    float window;
    int weight;
    int gauge_delta;
} JudgementRule;

extern const JudgementRule JUDGEMENT_RULES[JUDGE_COUNT];

typedef struct {
    int score;
    int scoring_units;          /* N rows/tap units expected */
    int scoring_events;         /* n events scored so far (0..scoring_units) */
    int point_bonus_remaining;  /* final-event bonus not awarded yet */
    int gauge;
    int failed;
    int combo;
    int max_combo;
    int full_combo;             /* cleared by Good/Boo/Miss or Let Go */
    int counts[JUDGE_COUNT];
    int notes_total;
    int notes_judged;
    int last_judgement; /* -1 until the first scored row */
    int last_judgement_combo;
    float last_judgement_time;
    int finished;
} Gameplay;

typedef struct {
    uint8_t lane;
    uint8_t judgement;
    float note_time;
    float judgement_time;
} JudgementEvent;

/* Note state convention: a pending note has state NOTE_UNJUDGED (0); once
 * judged its state is (uint8_t)(judgement + 1), so 1..6 for Marvelous..Miss.
 * note_judgement returns -1 when the note is pending or the state is invalid. */
int note_judgement(const Note *note);

/* Classifies a signed timing error (now - note.time) in seconds. The absolute
 * error is compared against JUDGEMENT_RULES in table order; windows are
 * inclusive, so an error equal to a window gets that judgement. Errors later
 * than the Boo window (and NaN) are JUDGE_MISS. */
int judgement_for_error(float error);

/* "Marvelous", "Perfect", "Great", "Good", "Boo" or "Miss"; NULL when the
 * judgement index is out of range. */
const char *judgement_name(int judgement);

/* Resets the gameplay counters, sets the dance gauge to
 * GAMEPLAY_GAUGE_START, full_combo to 1, point_bonus_remaining to
 * GAMEPLAY_SCORE_MAX and scoring_units to the number of distinct note-time
 * rows in chart, and marks every note of chart as unjudged with offset 0.
 * chart may be NULL (empty session). */
void gameplay_init(Gameplay *g, Chart *chart);

/* Applies the next StepMania ScoreKeeperNormal scoring event for the current
 * session. weight is the event's judgement point weight (10/9/5/0) and
 * eligible is non-zero when the event may receive the remaining point bonus
 * as the final event. Returns the points added, or 0 when g is NULL,
 * scoring_units <= 0 or all events have already been scored. */
int gameplay_score_event(Gameplay *g, int weight, int eligible);

/* Judges a press in lane at song time now.
 *
 * Picks the earliest unjudged note of lane whose time is >= now - 0.180f. If
 * there is none, or that note's time is > now + 0.180f, the press is ignored:
 * -1 is returned and no state changes. Otherwise the note gets the judgement
 * for |now - note.time|, stores its signed offset (now - note.time), advances
 * the per-note counts and notes_judged, and the per-note judgement index is
 * returned. Other lanes are untouched.
 *
 * Notes with exactly equal time form a row. When the last unresolved note on
 * that row is judged, the row is scored once with StepMania's
 * LastTapNoteWithResult choice: Miss if any note on the row is Miss, otherwise
 * the judgement of the note with the largest signed offset (lower note index
 * wins ties). The row applies one scoring event, the dance gauge delta
 * (clamped to 0..GAMEPLAY_GAUGE_MAX; reaching 0 sets failed and finished), the
 * combo (Great or better adds the number of notes on the row, Good/Boo/Miss
 * reset it to 0), full_combo (cleared below Great), max_combo and
 * last_judgement with the row judgement, combo and now. Presses on a failed
 * session are ignored (-1). */
int gameplay_press(Gameplay *g, Chart *chart, int lane, float now);

/* Marks as Miss every unjudged note whose time is strictly more than 0.180f
 * before now and writes the events oldest first. Missed notes store offset 0.
 * Each resolved row is scored once when its last note misses. At most max_out
 * misses are processed per call; the caller drains by calling again until it
 * returns 0. When out is NULL or max_out <= 0 nothing is processed and 0 is
 * returned. Returns the number of events written. Stops early once the dance
 * gauge reaches zero (failed); no misses are processed on a failed session. */
int gameplay_advance(Gameplay *g, Chart *chart, float now, JudgementEvent *out,
                     int max_out);

/* Whether the dance gauge reached zero, ending the session early. */
int gameplay_failed(const Gameplay *g);

/* Whether every note of the session has been judged (true for an empty
 * chart). */
int gameplay_all_judged(const Gameplay *g);

/* Updates and returns g->finished. It becomes 1 once all notes are judged and
 * either audio_finished is non-zero or now >= last note time +
 * GAMEPLAY_END_GRACE_SEC (0.0f for a chart with no notes), and stays 1 until
 * gameplay_init. */
int gameplay_check_finished(Gameplay *g, const Chart *chart, float now,
                            int audio_finished);

/* Autoplay helper: for every unjudged note in chart order whose time is
 * <= now, presses its lane at the ideal note.time, so the normal press path
 * judges it Marvelous. Returns the number of lanes pressed. */
int gameplay_autoplay(Gameplay *g, Chart *chart, float now);

#endif
