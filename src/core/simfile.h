#ifndef D2R_SIMFILE_H
#define D2R_SIMFILE_H

#include <stddef.h>
#include <stdint.h>

/* Fixed limits of the core model. */
#define SIM_TITLE_LEN 96
#define SIM_ARTIST_LEN 96
#define SIM_MUSIC_NAME_LEN 128
#define SIM_MAX_BPM_SEGMENTS 128
#define SIM_MAX_STOPS 64
#define CHART_MAX_NOTES 4096
#define SIM_MAX_CHARTS 8
#define SIM_DIFFICULTY_LEN 32
#define SIM_LANES 4
#define SIM_MAX_TEXT_SIZE (512 * 1024)
#define SIM_MAX_KEYSOUNDS 16
#define SIM_KEYSOUND_NAME_LEN 96
#define SIM_MAX_KEYSOUND_EVENTS 256

/* A note that has not been judged yet. */
#define NOTE_UNJUDGED 0
/* Mine outcome states reserved in the Note.state encoding. */
#define NOTE_MINE_HIT 7
#define NOTE_MINE_AVOIDED 8

/* Note kinds. */
typedef enum {
    NOTE_KIND_TAP = 0,
    NOTE_KIND_HOLD,
    NOTE_KIND_ROLL,
    NOTE_KIND_MINE,
    NOTE_KIND_LIFT,
    NOTE_KIND_FAKE
} NoteKind;

/* Sustained-note lifecycle state. */
typedef enum {
    HOLD_IDLE = 0,
    HOLD_ACTIVE,
    HOLD_PENDING_MISS,
    HOLD_HELD,
    HOLD_LETGO,
    HOLD_MISSED
} HoldState;

typedef struct {
    float beat;
    float bpm;
} BpmSegment;

typedef struct {
    float beat;
    float seconds;
} StopSegment;

typedef struct {
    float time;
    float end_time; /* Tail time for sustained notes; equals time for taps. */
    float offset;   /* Signed judgement error (now - time); 0 when missed. */
    float life;     /* 0..1 sustained-note life while active. */
    uint8_t lane;
    uint8_t state;
    uint8_t kind;
    uint8_t hold_state;
    int16_t keysound_index; /* 0..32767, or -1 when absent. */
} Note;

typedef struct {
    float time;
    int16_t index;
} KeySoundEvent;

typedef struct {
    char title[SIM_TITLE_LEN];
    char artist[SIM_ARTIST_LEN];
    char music[SIM_MUSIC_NAME_LEN];
    float offset;
    BpmSegment bpms[SIM_MAX_BPM_SEGMENTS];
    int bpm_count;
    StopSegment stops[SIM_MAX_STOPS];
    int stop_count;
    char keysound_files[SIM_MAX_KEYSOUNDS][SIM_KEYSOUND_NAME_LEN];
    int keysound_file_count;
    char difficulty[SIM_DIFFICULTY_LEN];
    int meter;
    Note notes[CHART_MAX_NOTES];
    int note_count;
    KeySoundEvent keysound_events[SIM_MAX_KEYSOUND_EVENTS];
    int keysound_event_count;
    int skipped_symbols;
} Chart;

typedef enum {
    SIM_OK = 0,
    SIM_ERR_TOO_LARGE,
    SIM_ERR_SYNTAX,
    SIM_ERR_NO_MUSIC,
    SIM_ERR_NO_CHART,
    SIM_ERR_NO_BPM,
    SIM_ERR_TOO_MANY_NOTES,
    SIM_ERR_TOO_MANY_EVENTS,
    SIM_ERR_BAD_VALUE
} SimError;

/* Parses the supported StepMania .sm or .ssc subset from text[0..len).
 *
 * .ssc content is detected by a comment-aware scan for a top-level #NOTEDATA
 * tag; otherwise the .sm parser runs unchanged. The input buffer does not need
 * to be NUL terminated; the parser never reads past text + len. On entry *out
 * is cleared. On SIM_OK *out holds the metadata, sorted timing events,
 * keysound metadata/events and tap/hold/roll/mine/lift/fake notes of the first
 * parsed dance-single chart, with each note's time and end_time and each
 * keysound event's time already mapped from its beat. Notes are in ascending
 * beat order. The chart's difficulty label and integer meter are copied to
 * difficulty and meter when present in the #NOTES header (.sm) or the
 * #DIFFICULTY/#METER tags (.ssc).
 *
 * .ssc files use #NOTEDATA:; chart blocks with #STEPSTYPE, #DIFFICULTY,
 * #METER, optional per-chart #OFFSET/#BPMS/#STOPS and raw #NOTES rows.
 * Non-dance-single, incomplete and over-limit blocks are skipped, as are
 * unsupported tags such as #DELAYS or #WARPS. When #VERSION >= 0.70, supplied
 * chart timing fields override the matching global fields and absent fields
 * inherit globals; otherwise all charts use global timing. Global .ssc BPMs
 * may be empty when every parsed chart supplies its own BPMs.
 *
 * On error *out may be partially filled and must not be used.
 *
 * Error mapping:
 * - SIM_ERR_TOO_LARGE: len > SIM_MAX_TEXT_SIZE.
 * - SIM_ERR_SYNTAX: NULL argument, malformed tag (missing ':' or ';'),
 *   malformed #NOTES block (fewer than six fields in .sm) or a note row with
 *   more than 4 symbol columns (bracket suffixes are not columns).
 * - SIM_ERR_BAD_VALUE: invalid or non-finite number in #OFFSET, #BPMS or
 *   #STOPS, a timing entry without '=', or a BPM <= 0. An invalid #VERSION is
 *   treated as 0.0 instead.
 * - SIM_ERR_TOO_MANY_EVENTS: more than SIM_MAX_BPM_SEGMENTS distinct BPM
 *   entries, SIM_MAX_STOPS distinct stops, or SIM_MAX_KEYSOUND_EVENTS
 *   auto-keysound events.
 * - SIM_ERR_TOO_MANY_NOTES: more than CHART_MAX_NOTES stored notes, counting
 *   unresolved hold/roll placeholders while parsing.
 * - SIM_ERR_NO_MUSIC, SIM_ERR_NO_CHART, SIM_ERR_NO_BPM: checked after tag
 *   parsing, in that order; music must be non-empty, a dance-single block
 *   must exist and at least one BPM is required. In .ssc every parsed chart
 *   must have at least one effective BPM.
 *
 * Tag names are matched case-insensitively and values are trimmed. '//' line
 * comments are skipped between tags, inside tag values and in note rows.
 * #MUSIC is reduced to its basename after the last '/' or '\\'. #BPMS and
 * #STOPS are sorted ascending by beat; duplicate BPM beats keep the last
 * entry, same-beat stops are summed and stops with beat < 0 are ignored.
 * #KEYSOUNDS is a comma-separated trimmed file list; empty entries are
 * skipped and entries beyond SIM_MAX_KEYSOUNDS are ignored. Unknown tags are
 * ignored.
 *
 * A note row has up to 4 symbol columns; each symbol may be followed
 * immediately (no whitespace) by a decimal `[n]` keysound suffix 0..32767.
 * Malformed or unterminated suffixes are consumed non-fatally and leave the
 * index -1. Column '0' is empty, '1' is a tap, '2' opens a hold, '4' opens a
 * roll, '3' closes the newest open hold or roll, 'F' is a fake decoration,
 * 'L' is a lift, 'M' is a mine, and 'K' adds an auto-keysound event. Suffixes
 * on '0'/'3' are ignored. A '2' or '4' replacing an earlier open head leaves
 * the earlier head unclosed. After all measures, unclosed or zero-length
 * sustained notes are dropped and each dropped head counts in
 * skipped_symbols; unmatched '3' symbols count there too. Any other symbol is
 * skipped and counted in skipped_symbols. */
SimError sim_parse(const char *text, size_t len, Chart *out);

/* Parses every dance-single chart in text[0..len) into out[0..max_charts-1].
 * out[0..max_charts-1] is cleared on entry and *out_count is set to 0; on
 * SIM_OK *out_count holds the number of charts written (1..max_charts) and
 * each chart has the shared metadata/keysound files copied, its own
 * difficulty, meter, effective timing, notes and converted note times. In
 * .ssc each chart maps its notes/events with its own effective timing. Charts
 * are ordered by standard difficulty rank (Beginner, Easy, Medium, Hard,
 * Challenge, Edit; unknown labels keep file order after known ones); charts
 * beyond max_charts or after SIM_MAX_CHARTS are ignored. Errors and limits are
 * the same as sim_parse. */
SimError sim_parse_charts(const char *text, size_t len, Chart *out,
                          int max_charts, int *out_count);

/* Maps a beat to a song time in seconds.
 *
 * time(0) is -offset (StepMania convention: beat 0 occurs at second -OFFSET).
 * The first BPM segment is in effect at beat 0 regardless of its listed beat;
 * segments with beat <= 0 only set the starting BPM. Playing time before beat
 * 0 uses the first listed BPM and ignores stops. A stop at beat b is added for
 * beats greater than b, so notes exactly at b are not delayed. */
float chart_beat_to_time(const Chart *c, float beat);

#endif
