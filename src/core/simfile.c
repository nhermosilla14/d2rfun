#include "simfile.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *p;
    const char *end;
} Cursor;

typedef struct {
    char symbol[4];
    int16_t keysound[4];
    int count;
} Row;

typedef struct {
    const char *name_begin;
    const char *name_end;
    const char *value_begin;
    const char *value_end;
} Tag;

typedef enum {
    TAG_OK = 0,
    TAG_EOF,
    TAG_SYNTAX
} TagResult;

typedef struct {
    float offset;
    BpmSegment bpms[SIM_MAX_BPM_SEGMENTS];
    int bpm_count;
    StopSegment stops[SIM_MAX_STOPS];
    int stop_count;
} Timing;

typedef struct {
    bool active;
    bool is_dance;
    bool has_offset;
    bool has_bpms;
    bool has_stops;
    char difficulty[SIM_DIFFICULTY_LEN];
    int meter;
    Timing timing;
} SscBlock;

static bool is_space(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\v' ||
           ch == '\f';
}

static bool is_finite_f(float value)
{
    /* NaN fails the self comparison; +/-inf makes value - value NaN. */
    return value == value && (value - value) == 0.0f;
}

static char lower_ascii(char ch)
{
    if (ch >= 'A' && ch <= 'Z') {
        return (char)(ch - 'A' + 'a');
    }
    return ch;
}

static bool str_equals_ci(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (lower_ascii(*a) != lower_ascii(*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool span_equals_ci(const char *begin, const char *end, const char *lit)
{
    while (begin < end && is_space(*begin)) {
        begin++;
    }
    while (end > begin && is_space(end[-1])) {
        end--;
    }
    size_t len = (size_t)(end - begin);
    if (len != strlen(lit)) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (lower_ascii(begin[i]) != lower_ascii(lit[i])) {
            return false;
        }
    }
    return true;
}

/* Character source that skips // line comments. Returns -1 at end. */
static int cursor_next(Cursor *cur)
{
    while (cur->p < cur->end) {
        if (cur->p + 1 < cur->end && cur->p[0] == '/' && cur->p[1] == '/') {
            cur->p += 2;
            while (cur->p < cur->end && *cur->p != '\n') {
                cur->p++;
            }
            continue;
        }
        return (unsigned char)*cur->p++;
    }
    return -1;
}

/* Reads the next #NAME:value; tag, skipping comments and non-tag text. */
static TagResult next_tag(const char **cursor, const char *end, Tag *tag)
{
    const char *p = *cursor;

    while (p < end) {
        if (is_space(*p)) {
            p++;
            continue;
        }
        if (p + 1 < end && p[0] == '/' && p[1] == '/') {
            p += 2;
            while (p < end && *p != '\n') {
                p++;
            }
            continue;
        }
        if (*p != '#') {
            p++;
            continue;
        }
        p++;
        tag->name_begin = p;
        while (p < end && *p != ':' && *p != ';' && *p != '\n' && *p != '\r') {
            p++;
        }
        if (p >= end || *p != ':') {
            *cursor = p;
            return TAG_SYNTAX;
        }
        tag->name_end = p;
        p++;
        tag->value_begin = p;
        Cursor scan = { p, end };
        const char *semi = NULL;
        for (;;) {
            int ch = cursor_next(&scan);
            if (ch < 0) {
                break;
            }
            if (ch == ';') {
                semi = scan.p - 1;
                break;
            }
        }
        if (semi == NULL) {
            *cursor = p;
            return TAG_SYNTAX;
        }
        tag->value_end = semi;
        p = semi + 1;
        *cursor = p;
        return TAG_OK;
    }
    *cursor = p;
    return TAG_EOF;
}

/* Copies the trimmed, comment-stripped value into dst, truncating and keeping
 * NUL termination. Returns true when the value did not fit. */
static bool copy_value(const char *begin, const char *end, char *dst,
                       size_t dst_size)
{
    if (dst_size == 0) {
        return true;
    }
    bool truncated = false;
    bool started = false;
    size_t n = 0;
    const char *p = begin;
    while (p < end) {
        if (p + 1 < end && p[0] == '/' && p[1] == '/') {
            p += 2;
            while (p < end && *p != '\n') {
                p++;
            }
            continue;
        }
        char ch = *p++;
        if (!started && is_space(ch)) {
            continue;
        }
        started = true;
        if (n < dst_size - 1) {
            dst[n++] = ch;
        } else {
            truncated = true;
        }
    }
    while (n > 0 && is_space(dst[n - 1])) {
        n--;
    }
    dst[n] = '\0';
    return truncated;
}

static const char *music_basename(const char *begin, const char *end)
{
    const char *base = begin;
    const char *p = begin;
    while (p < end) {
        if (p + 1 < end && p[0] == '/' && p[1] == '/') {
            p += 2;
            while (p < end && *p != '\n') {
                p++;
            }
            continue;
        }
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
        p++;
    }
    return base;
}

/* Parses a trimmed NUL-terminated finite float, rejecting trailing junk. */
static bool parse_float(const char *s, float *out)
{
    if (*s == '\0') {
        return false;
    }
    char *endp = NULL;
    float value = strtof(s, &endp);
    if (endp == s || *endp != '\0' || !is_finite_f(value)) {
        return false;
    }
    *out = value;
    return true;
}

/* Reads the next comma-separated segment of a tag value, ignoring comments and
 * surrounding whitespace. Returns false once only whitespace/end remains. */
static bool next_segment(Cursor *cur, char *dst, size_t dst_size,
                         bool *too_long)
{
    size_t n = 0;
    bool has_chars = false;
    *too_long = false;
    for (;;) {
        int ch = cursor_next(cur);
        if (ch < 0 || ch == ',') {
            while (n > 0 && is_space(dst[n - 1])) {
                n--;
            }
            dst[n] = '\0';
            return ch == ',' || has_chars;
        }
        if (!has_chars && is_space((char)ch)) {
            continue;
        }
        has_chars = true;
        if (n < dst_size - 1) {
            dst[n++] = (char)ch;
        } else {
            *too_long = true;
        }
    }
}

static void trim_in_place(char *s)
{
    char *start = s;
    while (is_space(*start)) {
        start++;
    }
    size_t len = strlen(start);
    while (len > 0 && is_space(start[len - 1])) {
        len--;
    }
    if (start != s) {
        memmove(s, start, len);
    }
    s[len] = '\0';
}

/* Splits "a=b" and parses both sides as finite floats. */
static bool parse_pair(char *token, float *a, float *b)
{
    char *eq = strchr(token, '=');
    if (eq == NULL) {
        return false;
    }
    *eq = '\0';
    trim_in_place(token);
    trim_in_place(eq + 1);
    return parse_float(token, a) && parse_float(eq + 1, b);
}

static SimError add_bpm(BpmSegment *bpms, int *count, float beat, float bpm)
{
    if (!(bpm > 0.0f)) {
        return SIM_ERR_BAD_VALUE;
    }
    for (int i = 0; i < *count; i++) {
        if (bpms[i].beat == beat) {
            /* Duplicate beat: the last entry wins. */
            bpms[i].bpm = bpm;
            return SIM_OK;
        }
    }
    if (*count >= SIM_MAX_BPM_SEGMENTS) {
        return SIM_ERR_TOO_MANY_EVENTS;
    }
    int pos = *count;
    while (pos > 0 && bpms[pos - 1].beat > beat) {
        bpms[pos] = bpms[pos - 1];
        pos--;
    }
    bpms[pos].beat = beat;
    bpms[pos].bpm = bpm;
    (*count)++;
    return SIM_OK;
}

static SimError add_stop(StopSegment *stops, int *count, float beat,
                         float seconds)
{
    if (beat < 0.0f) {
        /* Negative-beat stops are ignored in v1. */
        return SIM_OK;
    }
    for (int i = 0; i < *count; i++) {
        if (stops[i].beat == beat) {
            stops[i].seconds += seconds;
            return SIM_OK;
        }
    }
    if (*count >= SIM_MAX_STOPS) {
        return SIM_ERR_TOO_MANY_EVENTS;
    }
    int pos = *count;
    while (pos > 0 && stops[pos - 1].beat > beat) {
        stops[pos] = stops[pos - 1];
        pos--;
    }
    stops[pos].beat = beat;
    stops[pos].seconds = seconds;
    (*count)++;
    return SIM_OK;
}

static SimError parse_offset_tag(const char *begin, const char *end,
                                 float *out)
{
    char buf[64];
    float value = 0.0f;

    if (copy_value(begin, end, buf, sizeof buf) || !parse_float(buf, &value)) {
        return SIM_ERR_BAD_VALUE;
    }
    *out = value;
    return SIM_OK;
}

static SimError parse_bpms_tag(const char *begin, const char *end,
                               BpmSegment *bpms, int *count)
{
    Cursor seg_cur = { begin, end };
    char token[64];
    bool too_long = false;

    while (next_segment(&seg_cur, token, sizeof token, &too_long)) {
        if (too_long) {
            return SIM_ERR_BAD_VALUE;
        }
        if (token[0] == '\0') {
            continue;
        }
        float beat = 0.0f;
        float bpm = 0.0f;
        if (!parse_pair(token, &beat, &bpm)) {
            return SIM_ERR_BAD_VALUE;
        }
        SimError err = add_bpm(bpms, count, beat, bpm);
        if (err != SIM_OK) {
            return err;
        }
    }
    return SIM_OK;
}

static SimError parse_stops_tag(const char *begin, const char *end,
                                StopSegment *stops, int *count)
{
    Cursor seg_cur = { begin, end };
    char token[64];
    bool too_long = false;

    while (next_segment(&seg_cur, token, sizeof token, &too_long)) {
        if (too_long) {
            return SIM_ERR_BAD_VALUE;
        }
        if (token[0] == '\0') {
            continue;
        }
        float beat = 0.0f;
        float seconds = 0.0f;
        if (!parse_pair(token, &beat, &seconds)) {
            return SIM_ERR_BAD_VALUE;
        }
        SimError err = add_stop(stops, count, beat, seconds);
        if (err != SIM_OK) {
            return err;
        }
    }
    return SIM_OK;
}

static void parse_keysounds_tag(const char *begin, const char *end,
                                char files[][SIM_KEYSOUND_NAME_LEN],
                                int *count)
{
    Cursor ks_cur = { begin, end };
    char token[SIM_KEYSOUND_NAME_LEN];
    bool too_long = false;

    while (next_segment(&ks_cur, token, sizeof token, &too_long)) {
        if (token[0] == '\0') {
            continue;
        }
        if (*count >= SIM_MAX_KEYSOUNDS) {
            continue;
        }
        int index = (*count)++;
        size_t length = strlen(token) + 1;

        memcpy(files[index], token, length);
    }
}

/* Parses the body of a bracket keysound suffix after the opening '['. A
 * malformed or unterminated suffix consumes through ']' or end of row and
 * yields -1 without failing the chart. */
static int16_t parse_keysound_suffix(const char **cursor, const char *end)
{
    const char *q = *cursor;
    int value = 0;
    bool digits = false;
    bool valid = true;
    bool closed = false;

    while (q < end) {
        char ch = *q++;

        if (ch == ']') {
            closed = true;
            break;
        }
        if (ch < '0' || ch > '9') {
            valid = false;
            continue;
        }
        if (!valid) {
            continue;
        }
        digits = true;
        int digit = ch - '0';
        if (value > (32767 - digit) / 10) {
            valid = false;
        } else {
            value = value * 10 + digit;
        }
    }
    *cursor = q;
    if (closed && valid && digits) {
        return (int16_t)value;
    }
    return -1;
}

/* Reads the next non-empty row of a raw measure, stripping whitespace and //
 * comments and parsing optional immediate [n] keysound suffixes. Returns
 * false at end of the measure; *too_long is set when the row has more than 4
 * symbol columns. */
static bool next_row(Cursor *cur, Row *row, bool *too_long)
{
    *too_long = false;
    row->count = 0;
    while (cur->p < cur->end) {
        const char *line_start = cur->p;
        const char *line_end = line_start;
        const char *eff_end;
        const char *q;

        while (line_end < cur->end && *line_end != '\n') {
            line_end++;
        }
        eff_end = line_end;
        for (q = line_start; q + 1 < line_end; q++) {
            if (q[0] == '/' && q[1] == '/') {
                eff_end = q;
                break;
            }
        }
        cur->p = (line_end < cur->end) ? line_end + 1 : cur->end;

        q = line_start;
        while (q < eff_end) {
            char sym;
            int16_t keysound = -1;

            while (q < eff_end && is_space(*q)) {
                q++;
            }
            if (q >= eff_end) {
                break;
            }
            if (row->count >= 4) {
                *too_long = true;
                row->count = 0;
                return true;
            }
            sym = *q++;
            if (q < eff_end && *q == '[') {
                q++;
                keysound = parse_keysound_suffix(&q, eff_end);
            }
            row->symbol[row->count] = sym;
            row->keysound[row->count] = keysound;
            row->count++;
        }
        if (row->count == 0) {
            continue;
        }
        return true;
    }
    return false;
}

static const char *find_measure_end(const char *start, const char *end)
{
    Cursor cur = { start, end };
    while (cur.p < cur.end) {
        if (cur.p + 1 < cur.end && cur.p[0] == '/' && cur.p[1] == '/') {
            cur.p += 2;
            while (cur.p < cur.end && *cur.p != '\n') {
                cur.p++;
            }
            continue;
        }
        if (*cur.p == ',') {
            return cur.p;
        }
        cur.p++;
    }
    return end;
}

static Note *append_note(Chart *out)
{
    if (out->note_count >= CHART_MAX_NOTES) {
        return NULL;
    }
    Note *note = &out->notes[out->note_count++];
    memset(note, 0, sizeof(*note));
    note->state = NOTE_UNJUDGED;
    note->kind = NOTE_KIND_TAP;
    note->hold_state = HOLD_IDLE;
    note->keysound_index = -1;
    return note;
}

static SimError append_keysound_event(Chart *out, float beat, int16_t index)
{
    if (out->keysound_event_count >= SIM_MAX_KEYSOUND_EVENTS) {
        return SIM_ERR_TOO_MANY_EVENTS;
    }
    KeySoundEvent *event = &out->keysound_events[out->keysound_event_count++];

    event->time = beat;
    event->index = index;
    return SIM_OK;
}

static SimError parse_measure(Chart *out, const char *begin, const char *end,
                              int measure, int open_heads[SIM_LANES])
{
    Row row;
    bool too_long = false;

    Cursor count_cur = { begin, end };
    int rows = 0;
    while (next_row(&count_cur, &row, &too_long)) {
        if (too_long) {
            return SIM_ERR_SYNTAX;
        }
        rows++;
    }
    if (rows == 0) {
        return SIM_OK;
    }

    float measure_beat = (float)measure * 4.0f;
    float step = 4.0f / (float)rows;
    Cursor emit_cur = { begin, end };
    int index = 0;
    while (next_row(&emit_cur, &row, &too_long)) {
        float beat = measure_beat + (float)index * step;
        for (int col = 0; col < row.count; col++) {
            char sym = row.symbol[col];
            int16_t keysound = row.keysound[col];
            Note *note;

            if (sym == '0') {
                continue;
            }
            if (sym == '1') {
                note = append_note(out);
                if (note == NULL) {
                    return SIM_ERR_TOO_MANY_NOTES;
                }
                /* Holds the beat until timing is complete. */
                note->time = beat;
                note->end_time = beat;
                note->lane = (uint8_t)col;
                note->kind = NOTE_KIND_TAP;
                note->keysound_index = keysound;
            } else if (sym == '2' || sym == '4') {
                note = append_note(out);
                if (note == NULL) {
                    return SIM_ERR_TOO_MANY_NOTES;
                }
                note->time = beat;
                note->end_time = -1.0f;
                note->lane = (uint8_t)col;
                note->kind = sym == '2' ? NOTE_KIND_HOLD : NOTE_KIND_ROLL;
                note->keysound_index = keysound;
                open_heads[col] = out->note_count - 1;
            } else if (sym == '3') {
                if (open_heads[col] >= 0) {
                    out->notes[open_heads[col]].end_time = beat;
                    open_heads[col] = -1;
                } else {
                    out->skipped_symbols++;
                }
            } else if (sym == 'F' || sym == 'L' || sym == 'M') {
                note = append_note(out);
                if (note == NULL) {
                    return SIM_ERR_TOO_MANY_NOTES;
                }
                note->time = beat;
                note->end_time = beat;
                note->lane = (uint8_t)col;
                note->kind = sym == 'F' ? NOTE_KIND_FAKE
                            : sym == 'L' ? NOTE_KIND_LIFT
                                         : NOTE_KIND_MINE;
                note->keysound_index = keysound;
            } else if (sym == 'K') {
                SimError err = append_keysound_event(out, beat, keysound);

                if (err != SIM_OK) {
                    return err;
                }
            } else {
                out->skipped_symbols++;
            }
        }
        index++;
    }
    return SIM_OK;
}

static SimError parse_note_data(Chart *out, const char *begin, const char *end)
{
    const char *measure_start = begin;
    int open_heads[SIM_LANES];
    int measure = 0;

    for (int lane = 0; lane < SIM_LANES; lane++) {
        open_heads[lane] = -1;
    }
    for (;;) {
        const char *measure_end = find_measure_end(measure_start, end);
        SimError err =
            parse_measure(out, measure_start, measure_end, measure, open_heads);
        if (err != SIM_OK) {
            return err;
        }
        if (measure_end >= end) {
            break;
        }
        measure_start = measure_end + 1;
        measure++;
    }

    int kept = 0;
    for (int i = 0; i < out->note_count; i++) {
        Note *note = &out->notes[i];

        if ((note->kind == NOTE_KIND_HOLD || note->kind == NOTE_KIND_ROLL) &&
            (note->end_time < 0.0f || note->end_time <= note->time)) {
            out->skipped_symbols++;
            continue;
        }
        if (kept != i) {
            out->notes[kept] = *note;
        }
        kept++;
    }
    out->note_count = kept;
    return SIM_OK;
}

static int parse_meter(const char *begin, const char *end)
{
    char buf[32];
    char *endp = NULL;
    long value;

    copy_value(begin, end, buf, sizeof buf);
    if (buf[0] == '\0') {
        return 0;
    }
    value = strtol(buf, &endp, 10);
    if (endp == buf || *endp != '\0' || value < 0 || value > 9999) {
        return 0;
    }
    return (int)value;
}

static SimError parse_notes_block(Chart *out, int max_charts, int *chart_count,
                                  const char *begin, const char *end)
{
    const char *colons[5];
    Cursor cur = { begin, end };
    char type_buf[32];
    Chart *chart;

    for (int i = 0; i < 5; i++) {
        int ch = cursor_next(&cur);
        while (ch >= 0 && ch != ':') {
            ch = cursor_next(&cur);
        }
        if (ch < 0) {
            return SIM_ERR_SYNTAX;
        }
        colons[i] = cur.p - 1;
    }

    copy_value(begin, colons[0], type_buf, sizeof type_buf);
    if (!str_equals_ci(type_buf, "dance-single")) {
        return SIM_OK;
    }
    if (*chart_count >= max_charts) {
        return SIM_OK;
    }
    chart = &out[*chart_count];
    copy_value(colons[1] + 1, colons[2], chart->difficulty,
               sizeof chart->difficulty);
    chart->meter = parse_meter(colons[2] + 1, colons[3]);
    SimError err = parse_note_data(chart, colons[4] + 1, end);
    if (err != SIM_OK) {
        return err;
    }
    (*chart_count)++;
    return SIM_OK;
}

static int difficulty_rank(const char *name)
{
    if (str_equals_ci(name, "beginner") || str_equals_ci(name, "novice")) {
        return 0;
    }
    if (str_equals_ci(name, "easy") || str_equals_ci(name, "basic")) {
        return 1;
    }
    if (str_equals_ci(name, "medium") || str_equals_ci(name, "another")) {
        return 2;
    }
    if (str_equals_ci(name, "hard") || str_equals_ci(name, "maniac")) {
        return 3;
    }
    if (str_equals_ci(name, "challenge") || str_equals_ci(name, "smaniac") ||
        str_equals_ci(name, "expert")) {
        return 4;
    }
    if (str_equals_ci(name, "edit")) {
        return 5;
    }
    return 6;
}

static void sort_charts(Chart *charts, int count)
{
    for (int i = 1; i < count; i++) {
        Chart current = charts[i];
        int rank = difficulty_rank(current.difficulty);
        int j = i - 1;

        while (j >= 0 && difficulty_rank(charts[j].difficulty) > rank) {
            charts[j + 1] = charts[j];
            j--;
        }
        charts[j + 1] = current;
    }
}

static void copy_chart_metadata(Chart *dst, const Chart *src)
{
    memcpy(dst->title, src->title, sizeof dst->title);
    memcpy(dst->artist, src->artist, sizeof dst->artist);
    memcpy(dst->music, src->music, sizeof dst->music);
    memcpy(dst->keysound_files, src->keysound_files,
           sizeof dst->keysound_files);
    dst->keysound_file_count = src->keysound_file_count;
}

static void map_chart_times(Chart *chart)
{
    for (int note = 0; note < chart->note_count; note++) {
        Note *entry = &chart->notes[note];

        entry->time = chart_beat_to_time(chart, entry->time);
        entry->end_time = chart_beat_to_time(chart, entry->end_time);
    }
    for (int event = 0; event < chart->keysound_event_count; event++) {
        KeySoundEvent *entry = &chart->keysound_events[event];

        entry->time = chart_beat_to_time(chart, entry->time);
    }
}

static bool is_ssc_text(const char *text, size_t len)
{
    const char *p = text;
    const char *end = text + len;
    Tag tag;

    for (;;) {
        TagResult result = next_tag(&p, end, &tag);

        if (result != TAG_OK) {
            return false;
        }
        if (span_equals_ci(tag.name_begin, tag.name_end, "notedata")) {
            return true;
        }
    }
}

static void reset_ssc_block(SscBlock *block)
{
    block->active = true;
    block->is_dance = false;
    block->has_offset = false;
    block->has_bpms = false;
    block->has_stops = false;
    memset(block->difficulty, 0, sizeof block->difficulty);
    block->meter = 0;
    block->timing.offset = 0.0f;
    block->timing.bpm_count = 0;
    block->timing.stop_count = 0;
}

static SimError finalize_ssc_block(SscBlock *block, const Timing *global,
                                   bool split_timing, Chart *out,
                                   int max_charts, int *chart_count,
                                   const char *notes_begin,
                                   const char *notes_end)
{
    Chart *chart;
    bool use_chart_timing;

    if (!block->is_dance || *chart_count >= max_charts) {
        return SIM_OK;
    }
    chart = &out[*chart_count];
    if (*chart_count > 0) {
        copy_chart_metadata(chart, &out[0]);
    }
    memcpy(chart->difficulty, block->difficulty, sizeof chart->difficulty);
    chart->meter = block->meter;

    use_chart_timing = split_timing &&
                       (block->has_offset || block->has_bpms ||
                        block->has_stops);
    if (use_chart_timing && block->has_offset) {
        chart->offset = block->timing.offset;
    } else {
        chart->offset = global->offset;
    }
    if (use_chart_timing && block->has_bpms) {
        chart->bpm_count = block->timing.bpm_count;
        if (chart->bpm_count > 0) {
            memcpy(chart->bpms, block->timing.bpms,
                   sizeof(BpmSegment) * (size_t)chart->bpm_count);
        }
    } else {
        chart->bpm_count = global->bpm_count;
        if (chart->bpm_count > 0) {
            memcpy(chart->bpms, global->bpms,
                   sizeof(BpmSegment) * (size_t)chart->bpm_count);
        }
    }
    if (use_chart_timing && block->has_stops) {
        chart->stop_count = block->timing.stop_count;
        if (chart->stop_count > 0) {
            memcpy(chart->stops, block->timing.stops,
                   sizeof(StopSegment) * (size_t)chart->stop_count);
        }
    } else {
        chart->stop_count = global->stop_count;
        if (chart->stop_count > 0) {
            memcpy(chart->stops, global->stops,
                   sizeof(StopSegment) * (size_t)chart->stop_count);
        }
    }

    SimError err = parse_note_data(chart, notes_begin, notes_end);
    if (err != SIM_OK) {
        return err;
    }
    (*chart_count)++;
    return SIM_OK;
}

static SimError parse_ssc_body(const char *text, size_t len, Chart *out,
                               int max_charts, int *out_count)
{
    const char *end = text + len;
    const char *p = text;
    Timing global;
    SscBlock block;
    float version = 0.0f;
    bool seen_notedata = false;
    int count = 0;
    Tag tag;

    global.offset = 0.0f;
    global.bpm_count = 0;
    global.stop_count = 0;
    block.active = false;

    for (;;) {
        TagResult result = next_tag(&p, end, &tag);

        if (result == TAG_EOF) {
            break;
        }
        if (result == TAG_SYNTAX) {
            return SIM_ERR_SYNTAX;
        }
        if (!seen_notedata) {
            if (span_equals_ci(tag.name_begin, tag.name_end, "notedata")) {
                seen_notedata = true;
                reset_ssc_block(&block);
            } else if (span_equals_ci(tag.name_begin, tag.name_end,
                                      "title")) {
                copy_value(tag.value_begin, tag.value_end, out[0].title,
                           sizeof out[0].title);
            } else if (span_equals_ci(tag.name_begin, tag.name_end,
                                      "artist")) {
                copy_value(tag.value_begin, tag.value_end, out[0].artist,
                           sizeof out[0].artist);
            } else if (span_equals_ci(tag.name_begin, tag.name_end,
                                      "music")) {
                const char *base =
                    music_basename(tag.value_begin, tag.value_end);

                copy_value(base, tag.value_end, out[0].music,
                           sizeof out[0].music);
            } else if (span_equals_ci(tag.name_begin, tag.name_end,
                                      "offset")) {
                SimError err = parse_offset_tag(tag.value_begin,
                                                tag.value_end, &global.offset);

                if (err != SIM_OK) {
                    return err;
                }
            } else if (span_equals_ci(tag.name_begin, tag.name_end, "bpms")) {
                SimError err = parse_bpms_tag(
                    tag.value_begin, tag.value_end, global.bpms,
                    &global.bpm_count);

                if (err != SIM_OK) {
                    return err;
                }
            } else if (span_equals_ci(tag.name_begin, tag.name_end,
                                      "stops")) {
                SimError err = parse_stops_tag(
                    tag.value_begin, tag.value_end, global.stops,
                    &global.stop_count);

                if (err != SIM_OK) {
                    return err;
                }
            } else if (span_equals_ci(tag.name_begin, tag.name_end,
                                      "keysounds")) {
                parse_keysounds_tag(tag.value_begin, tag.value_end,
                                    out[0].keysound_files,
                                    &out[0].keysound_file_count);
            } else if (span_equals_ci(tag.name_begin, tag.name_end,
                                      "version")) {
                char buf[64];
                float value = 0.0f;

                if (!copy_value(tag.value_begin, tag.value_end, buf,
                                sizeof buf) &&
                    parse_float(buf, &value)) {
                    version = value;
                } else {
                    version = 0.0f;
                }
            }
            continue;
        }
        if (span_equals_ci(tag.name_begin, tag.name_end, "notedata")) {
            reset_ssc_block(&block);
            continue;
        }
        if (!block.active) {
            continue;
        }
        if (span_equals_ci(tag.name_begin, tag.name_end, "stepstype")) {
            char type_buf[32];

            copy_value(tag.value_begin, tag.value_end, type_buf,
                       sizeof type_buf);
            block.is_dance = str_equals_ci(type_buf, "dance-single");
        } else if (span_equals_ci(tag.name_begin, tag.name_end,
                                  "difficulty")) {
            copy_value(tag.value_begin, tag.value_end, block.difficulty,
                       sizeof block.difficulty);
        } else if (span_equals_ci(tag.name_begin, tag.name_end, "meter")) {
            block.meter = parse_meter(tag.value_begin, tag.value_end);
        } else if (span_equals_ci(tag.name_begin, tag.name_end, "offset")) {
            SimError err = parse_offset_tag(tag.value_begin, tag.value_end,
                                            &block.timing.offset);

            if (err != SIM_OK) {
                return err;
            }
            block.has_offset = true;
        } else if (span_equals_ci(tag.name_begin, tag.name_end, "bpms")) {
            SimError err = parse_bpms_tag(
                tag.value_begin, tag.value_end, block.timing.bpms,
                &block.timing.bpm_count);

            if (err != SIM_OK) {
                return err;
            }
            block.has_bpms = true;
        } else if (span_equals_ci(tag.name_begin, tag.name_end, "stops")) {
            SimError err = parse_stops_tag(
                tag.value_begin, tag.value_end, block.timing.stops,
                &block.timing.stop_count);

            if (err != SIM_OK) {
                return err;
            }
            block.has_stops = true;
        } else if (span_equals_ci(tag.name_begin, tag.name_end, "notes")) {
            SimError err = finalize_ssc_block(
                &block, &global, version >= 0.70f, out, max_charts, &count,
                tag.value_begin, tag.value_end);

            if (err != SIM_OK) {
                return err;
            }
            block.active = false;
        }
    }

    if (out[0].music[0] == '\0') {
        return SIM_ERR_NO_MUSIC;
    }
    if (count == 0) {
        return SIM_ERR_NO_CHART;
    }
    for (int index = 0; index < count; index++) {
        if (out[index].bpm_count == 0) {
            return SIM_ERR_NO_BPM;
        }
    }
    for (int index = 0; index < count; index++) {
        map_chart_times(&out[index]);
    }
    sort_charts(out, count);
    *out_count = count;
    return SIM_OK;
}

static SimError parse_song(const char *text, size_t len, Chart *out,
                           int max_charts, int *out_count)
{
    const char *end;
    const char *p;
    int count = 0;
    int index;

    if (out_count != NULL) {
        *out_count = 0;
    }
    if (text == NULL || out == NULL || out_count == NULL || max_charts <= 0) {
        return SIM_ERR_SYNTAX;
    }
    if (len > SIM_MAX_TEXT_SIZE) {
        return SIM_ERR_TOO_LARGE;
    }
    memset(out, 0, sizeof(Chart) * (size_t)max_charts);

    end = text + len;
    if (is_ssc_text(text, len)) {
        return parse_ssc_body(text, len, out, max_charts, out_count);
    }

    p = text;
    for (;;) {
        Tag tag;
        TagResult result = next_tag(&p, end, &tag);

        if (result == TAG_EOF) {
            break;
        }
        if (result == TAG_SYNTAX) {
            return SIM_ERR_SYNTAX;
        }
        const char *name_begin = tag.name_begin;
        const char *name_end = tag.name_end;
        const char *value_begin = tag.value_begin;
        const char *value_end = tag.value_end;

        if (span_equals_ci(name_begin, name_end, "title")) {
            copy_value(value_begin, value_end, out[0].title,
                       sizeof out[0].title);
        } else if (span_equals_ci(name_begin, name_end, "artist")) {
            copy_value(value_begin, value_end, out[0].artist,
                       sizeof out[0].artist);
        } else if (span_equals_ci(name_begin, name_end, "music")) {
            const char *base = music_basename(value_begin, value_end);
            copy_value(base, value_end, out[0].music, sizeof out[0].music);
        } else if (span_equals_ci(name_begin, name_end, "offset")) {
            SimError err =
                parse_offset_tag(value_begin, value_end, &out[0].offset);
            if (err != SIM_OK) {
                return err;
            }
        } else if (span_equals_ci(name_begin, name_end, "bpms")) {
            SimError err = parse_bpms_tag(value_begin, value_end, out[0].bpms,
                                          &out[0].bpm_count);
            if (err != SIM_OK) {
                return err;
            }
        } else if (span_equals_ci(name_begin, name_end, "stops")) {
            SimError err = parse_stops_tag(value_begin, value_end,
                                           out[0].stops, &out[0].stop_count);
            if (err != SIM_OK) {
                return err;
            }
        } else if (span_equals_ci(name_begin, name_end, "keysounds")) {
            parse_keysounds_tag(value_begin, value_end,
                                out[0].keysound_files,
                                &out[0].keysound_file_count);
        } else if (span_equals_ci(name_begin, name_end, "notes")) {
            SimError err = parse_notes_block(out, max_charts, &count,
                                             value_begin, value_end);
            if (err != SIM_OK) {
                return err;
            }
        }
        /* Any other tag is ignored. */
    }

    if (out[0].music[0] == '\0') {
        return SIM_ERR_NO_MUSIC;
    }
    if (count == 0) {
        return SIM_ERR_NO_CHART;
    }
    if (out[0].bpm_count == 0) {
        return SIM_ERR_NO_BPM;
    }

    for (index = 1; index < count; index++) {
        Chart *chart = &out[index];

        copy_chart_metadata(chart, &out[0]);
        chart->offset = out[0].offset;
        chart->bpm_count = out[0].bpm_count;
        memcpy(chart->bpms, out[0].bpms, sizeof chart->bpms);
        chart->stop_count = out[0].stop_count;
        memcpy(chart->stops, out[0].stops, sizeof chart->stops);
    }
    for (index = 0; index < count; index++) {
        map_chart_times(&out[index]);
    }
    sort_charts(out, count);
    *out_count = count;
    return SIM_OK;
}

SimError sim_parse(const char *text, size_t len, Chart *out)
{
    int count = 0;

    return parse_song(text, len, out, 1, &count);
}

SimError sim_parse_charts(const char *text, size_t len, Chart *out,
                          int max_charts, int *out_count)
{
    if (max_charts < 1) {
        if (out_count != NULL) {
            *out_count = 0;
        }
        return SIM_ERR_SYNTAX;
    }
    if (max_charts > SIM_MAX_CHARTS) {
        max_charts = SIM_MAX_CHARTS;
    }
    return parse_song(text, len, out, max_charts, out_count);
}

float chart_beat_to_time(const Chart *c, float beat)
{
    if (c == NULL) {
        return 0.0f;
    }
    float base = -c->offset;
    int bpm_count = c->bpm_count;
    if (bpm_count < 0) {
        bpm_count = 0;
    }
    if (bpm_count > SIM_MAX_BPM_SEGMENTS) {
        bpm_count = SIM_MAX_BPM_SEGMENTS;
    }
    if (bpm_count == 0) {
        return base;
    }
    if (beat < 0.0f) {
        /* Before beat 0: linear with the first listed BPM, no stops. */
        return base + beat * 60.0f / c->bpms[0].bpm;
    }
    if (beat == 0.0f) {
        return base;
    }

    /* Segments with beat <= 0 only establish the BPM in effect at beat 0. */
    float cur_bpm = c->bpms[0].bpm;
    int idx = 0;
    while (idx < bpm_count && c->bpms[idx].beat <= 0.0f) {
        cur_bpm = c->bpms[idx].bpm;
        idx++;
    }

    float time = base;
    float cur_beat = 0.0f;
    while (idx < bpm_count && c->bpms[idx].beat < beat) {
        float next_beat = c->bpms[idx].beat;
        time += (next_beat - cur_beat) * 60.0f / cur_bpm;
        cur_beat = next_beat;
        cur_bpm = c->bpms[idx].bpm;
        idx++;
    }
    time += (beat - cur_beat) * 60.0f / cur_bpm;

    int stop_count = c->stop_count;
    if (stop_count < 0) {
        stop_count = 0;
    }
    if (stop_count > SIM_MAX_STOPS) {
        stop_count = SIM_MAX_STOPS;
    }
    for (int i = 0; i < stop_count; i++) {
        float stop_beat = c->stops[i].beat;
        /* A stop at b delays beats strictly after b. */
        if (stop_beat >= 0.0f && stop_beat < beat) {
            time += c->stops[i].seconds;
        }
    }
    return time;
}
