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

/* Sustained-note life windows, maximum life and autoplay lift pre-hold. */
#define GAMEPLAY_HOLD_WINDOW_SEC 0.25f
#define GAMEPLAY_ROLL_WINDOW_SEC 0.50f
#define HOLD_LIFE_MAX 1.0f
#define GAMEPLAY_AUTOPLAY_LIFT_HOLD_SEC 0.20f

/* Mine press/hold-crossing window, gauge cost and press result code. */
#define GAMEPLAY_MINE_WINDOW_SEC 0.090f
#define GAMEPLAY_MINE_GAUGE_DELTA -160
#define GAMEPLAY_MINE_HIT_RESULT 100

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

typedef enum {
    HOLD_OUTCOME_NONE = 0,
    HOLD_OUTCOME_HELD,
    HOLD_OUTCOME_LETGO,
    HOLD_OUTCOME_MISSED
} HoldOutcome;

typedef struct {
    uint8_t lane;
    uint8_t outcome;
    float time;
} HoldEvent;

typedef enum {
    MINE_OUTCOME_HIT = 1,
    MINE_OUTCOME_AVOIDED = 2
} MineOutcome;

typedef struct {
    uint8_t lane;
    uint8_t outcome;
    float time;
} MineEvent;

typedef struct {
    int score;
    int scoring_units;          /* N head rows plus sustained-note units */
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
    int fakes_total;
    int mines_total;
    int mines_hit;
    int mines_avoided;
    int lifts_total;
    int lifts_hit;
    int sustained_total;
    int sustained_held;
    int sustained_letgo;
    int sustained_missed;
    float hold_clock;
    int hold_clock_valid;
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
 * GAMEPLAY_SCORE_MAX, clears sustained/mine counters and clock, counts
 * fakes_total, lifts_total and mines_total, and sets notes_total/scoring_units
 * using playable tap/hold/roll/lift notes only (fakes, mines and keysound
 * events are ignored). Every note of chart is marked unjudged with offset 0,
 * life 0 and hold_state HOLD_IDLE. chart may be NULL (empty session). */
void gameplay_init(Gameplay *g, Chart *chart);

/* Applies the next StepMania ScoreKeeperNormal scoring event for the current
 * session. weight is the event's judgement point weight (10/9/5/0) and
 * eligible is non-zero when the event may receive the remaining point bonus
 * as the final event. Returns the points added, or 0 when g is NULL,
 * scoring_units <= 0 or all events have already been scored. */
int gameplay_score_event(Gameplay *g, int weight, int eligible);

/* Judges a press in lane at song time now.
 *
 * Any active roll in that lane first gets life reset to HOLD_LIFE_MAX, even if
 * the press judges no note. Then finds the nearest unjudged mine in that lane
 * within GAMEPLAY_MINE_WINDOW_SEC of now (earlier note wins ties). A mine hit
 * consumes the press: it sets NOTE_MINE_HIT, increments mines_hit, applies
 * GAMEPLAY_MINE_GAUGE_DELTA to the gauge (clamped at 0 and failing on 0), and
 * returns GAMEPLAY_MINE_HIT_RESULT without touching score, counts,
 * notes_judged, combo or full combo. Otherwise picks the earliest unjudged tap,
 * hold or roll note of lane whose time is >= now - 0.180f (lifts, fakes and
 * mines are not press-judged). If there is none, or that note's time is
 * > now + 0.180f, the press is ignored: -1 is returned and no note state
 * changes. Otherwise the note gets the judgement for |now - note.time|,
 * stores its signed offset (now - note.time), advances the per-note counts and
 * notes_judged, and the per-note judgement index is returned. A non-Miss press
 * on a sustained head sets it HOLD_ACTIVE with life HOLD_LIFE_MAX. Other lanes
 * are untouched.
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

/* Judges a fresh lane release at song time now. Finds the earliest unjudged
 * lift note in lane whose time is >= now - 0.180f; if there is none or that
 * time is > now + 0.180f, returns -1 with no state change. Otherwise applies
 * the normal tap judgement for |now - note.time| (with boundary Miss clamped
 * to Boo), stores offset, advances counts/notes_judged and row resolution, and
 * increments lifts_hit for a non-Miss lift judgement. Only lift notes can be
 * judged here. Presses on failed sessions are ignored (-1). */
int gameplay_release(Gameplay *g, Chart *chart, int lane, float now);

/* Marks as Miss every unjudged playable note whose time is strictly more than
 * 0.180f before now and writes the events oldest first. Missed notes store
 * offset 0. Each resolved row is scored once when its last note misses. At
 * most max_out misses are processed per call; the caller drains by calling
 * again until it returns 0. When out is NULL or max_out <= 0 nothing is
 * processed and 0 is returned. Returns the number of events written. Stops
 * early once the dance gauge reaches zero (failed); no misses are processed on
 * a failed session. */
int gameplay_advance(Gameplay *g, Chart *chart, float now, JudgementEvent *out,
                     int max_out);

/* Updates sustained-note life and outcomes at song time now. held_lanes has
 * bit l set when lane l is held. The first call after gameplay_init records
 * the clock without decaying; later calls integrate dt = now - hold_clock
 * (clamped at 0) and update the clock. Active holds stay at life 1 while held
 * or decay by dt / GAMEPLAY_HOLD_WINDOW_SEC while released; active rolls
 * always decay by dt / GAMEPLAY_ROLL_WINDOW_SEC regardless of held_lanes.
 * Reaching life 0 resolves Let Go (gauge Miss delta, weight-0 ineligible
 * score event, full combo cleared) and stops on gauge failure. Active
 * sustained notes reaching their tail with life > 0 resolve Held (gauge
 * Marvelous delta, weight-10 eligible score event). Pending-miss heads
 * reaching their tail resolve Missed with no score or gauge change. Terminal
 * notes are untouched. Up to max_out events are written to out when it is
 * non-NULL; outcomes still resolve with no output. Returns the number of
 * events written, or 0 on invalid/failed input. */
int gameplay_update_holds(Gameplay *g, Chart *chart, float now,
                          uint8_t held_lanes, HoldEvent *out, int max_out);

/* Updates mine outcomes at song time now. held_lanes has bit l set when lane
 * l is held. An unjudged mine whose lane is held and whose time is reached
 * within GAMEPLAY_MINE_WINDOW_SEC is hit: state NOTE_MINE_HIT, mines_hit++,
 * gauge += GAMEPLAY_MINE_GAUGE_DELTA clamped/failing on 0, and a HIT event is
 * emitted. A mine past the window is marked NOTE_MINE_AVOIDED, mines_avoided++
 * and emits an AVOIDED event with no gauge/score/combo/full-combo change.
 * Outcomes still resolve when out is NULL or max_out <= 0, writing up to
 * max_out events; a gauge failure stops further updates. Terminal mines never
 * resolve twice. Returns the number of events written, or 0 on invalid/failed
 * input. */
int gameplay_update_mines(Gameplay *g, Chart *chart, float now,
                          uint8_t held_lanes, MineEvent *out, int max_out);

/* Whether every sustained note in chart reached a terminal outcome (Held,
 * Let Go or Missed), true when there are none or chart is NULL. */
int gameplay_holds_resolved(const Gameplay *g, const Chart *chart);

/* Whether every mine in chart reached a terminal outcome (Hit or Avoided),
 * true when there are none or chart is NULL. */
int gameplay_mines_resolved(const Gameplay *g, const Chart *chart);

/* Whether the dance gauge reached zero, ending the session early. */
int gameplay_failed(const Gameplay *g);

/* Whether every playable note of the session has been judged (true for an
 * empty or fake-only chart). */
int gameplay_all_judged(const Gameplay *g);

/* Updates and returns g->finished. It becomes 1 once all playable notes are
 * judged, every sustained note and mine is resolved, and either audio_finished
 * is non-zero or now >= the latest playable note head/tail or mine time +
 * GAMEPLAY_END_GRACE_SEC (0.0f for a chart with no playable notes or mines),
 * and stays 1 until gameplay_init. */
int gameplay_check_finished(Gameplay *g, const Chart *chart, float now,
                            int audio_finished);

/* Autoplay helper: releases unjudged lifts whose time is <= now at their ideal
 * note.time through gameplay_release, presses unjudged tap/hold/roll heads
 * whose time is <= now at their ideal note.time, re-presses active rolls below
 * 0.5 life directly, and keeps active hold lanes held. When held_lanes_out is
 * non-NULL it is initialised to 0, gets active hold lanes (plus roll re-press
 * frames), and pre-holds upcoming lift lanes within
 * GAMEPLAY_AUTOPLAY_LIFT_HOLD_SEC unless an unjudged mine in that lane is
 * within GAMEPLAY_MINE_WINDOW_SEC around now or the lift time. Autoplay never
 * presses or holds lanes solely for mines. Returns the number of presses,
 * re-presses and lift releases performed. */
int gameplay_autoplay(Gameplay *g, Chart *chart, float now,
                      uint8_t *held_lanes_out);

#endif
