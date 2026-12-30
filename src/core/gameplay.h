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
 * seconds; score_value is added to the score and gauge_delta to the dance
 * gauge for this judgement. */
typedef struct {
    float window;
    int score_value;
    int gauge_delta;
} JudgementRule;

extern const JudgementRule JUDGEMENT_RULES[JUDGE_COUNT];

typedef struct {
    int score;
    int gauge;
    int failed;
    int combo;
    int max_combo;
    int counts[JUDGE_COUNT];
    int notes_total;
    int notes_judged;
    int last_judgement; /* -1 until the first judgement */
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
 * GAMEPLAY_GAUGE_START and marks every note of chart as unjudged. chart may
 * be NULL (empty session). */
void gameplay_init(Gameplay *g, Chart *chart);

/* Judges a press in lane at song time now.
 *
 * Picks the earliest unjudged note of lane whose time is >= now - 0.180f. If
 * there is none, or that note's time is > now + 0.180f, the press is ignored:
 * -1 is returned and no state changes. Otherwise the note gets the judgement
 * for |now - note.time|, the score gains that judgement's score value, combo
 * increments for Marvelous..Great and resets to 0 on Good, Boo or Miss (as in
 * StepMania's default dance ComboMaintain=W3), max_combo tracks the
 * highest combo, the counts and notes_judged advance, last_judgement_time is
 * set to now and the judgement index is returned. The dance gauge changes by
 * the rule's gauge_delta (clamped to 0..GAMEPLAY_GAUGE_MAX); if it reaches 0
 * the session fails (failed and finished become 1). Other lanes are
 * untouched. Presses on a failed session are ignored (-1). */
int gameplay_press(Gameplay *g, Chart *chart, int lane, float now);

/* Marks as Miss every unjudged note whose time is strictly more than 0.180f
 * before now and writes the events oldest first. At most max_out misses are
 * processed per call; the caller drains by calling again until it returns 0.
 * When out is NULL or max_out <= 0 nothing is processed and 0 is returned.
 * Returns the number of events written. Stops early once the dance gauge
 * reaches zero (failed); no misses are processed on a failed session. */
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
