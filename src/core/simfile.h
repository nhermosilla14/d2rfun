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
#define SIM_LANES 4
#define SIM_MAX_TEXT_SIZE (512 * 1024)

/* A note that has not been judged yet. */
#define NOTE_UNJUDGED 0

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
    uint8_t lane;
    uint8_t state;
} Note;

typedef struct {
    char title[SIM_TITLE_LEN];
    char artist[SIM_ARTIST_LEN];
    char music[SIM_MUSIC_NAME_LEN];
    float offset;
    BpmSegment bpms[SIM_MAX_BPM_SEGMENTS];
    int bpm_count;
    StopSegment stops[SIM_MAX_STOPS];
    int stop_count;
    Note notes[CHART_MAX_NOTES];
    int note_count;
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

/* Parses the supported StepMania .sm subset from text[0..len).
 *
 * The input buffer does not need to be NUL terminated; the parser never reads
 * past text + len. On entry *out is cleared. On SIM_OK *out holds the metadata,
 * sorted timing events and tap notes of the first dance-single chart, with each
 * note's time already mapped from its beat. Notes are in ascending beat order.
 *
 * On error *out may be partially filled and must not be used.
 *
 * Error mapping:
 * - SIM_ERR_TOO_LARGE: len > SIM_MAX_TEXT_SIZE.
 * - SIM_ERR_SYNTAX: NULL argument, malformed tag (missing ':' or ';'),
 *   malformed #NOTES block (fewer than six fields) or a note row with more
 *   than 4 symbols.
 * - SIM_ERR_BAD_VALUE: invalid or non-finite number in #OFFSET, #BPMS or
 *   #STOPS, a timing entry without '=', or a BPM <= 0.
 * - SIM_ERR_TOO_MANY_EVENTS: more than SIM_MAX_BPM_SEGMENTS distinct BPM
 *   entries or SIM_MAX_STOPS distinct stops.
 * - SIM_ERR_TOO_MANY_NOTES: more than CHART_MAX_NOTES tap notes.
 * - SIM_ERR_NO_MUSIC, SIM_ERR_NO_CHART, SIM_ERR_NO_BPM: checked after tag
 *   parsing, in that order; music must be non-empty, a dance-single block
 *   must exist and at least one BPM is required.
 *
 * Tag names are matched case-insensitively and values are trimmed. '//' line
 * comments are skipped between tags, inside tag values and in note rows.
 * #MUSIC is reduced to its basename after the last '/' or '\\'. #BPMS and
 * #STOPS are sorted ascending by beat; duplicate BPM beats keep the last
 * entry, same-beat stops are summed and stops with beat < 0 are ignored.
 * Unknown tags are ignored. A note row's '0' is empty and '1' is a tap; any
 * other symbol is skipped and counted in skipped_symbols. */
SimError sim_parse(const char *text, size_t len, Chart *out);

/* Maps a beat to a song time in seconds.
 *
 * time(0) is -offset (StepMania convention: beat 0 occurs at second -OFFSET).
 * The first BPM segment is in effect at beat 0 regardless of its listed beat;
 * segments with beat <= 0 only set the starting BPM. Playing time before beat
 * 0 uses the first listed BPM and ignores stops. A stop at beat b is added for
 * beats greater than b, so notes exactly at b are not delayed. */
float chart_beat_to_time(const Chart *c, float beat);

#endif
