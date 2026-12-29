#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <gsKit.h>

#include "core/input.h"
#include "ps2/font8x8.h"
#include "ps2/render.h"
#include "ps2/storage.h"

#define FONT_ATLAS_WIDTH 128
#define FONT_ATLAS_HEIGHT 64
#define FONT_COLUMNS 16
#define GLYPH_SIZE 8
#define ARROW_SIZE 64

#define RENDER_RGBA(r, g, b, a) \
    ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | ((u32)(a) << 24))

#define COLOR_BACKGROUND RENDER_RGB(16, 20, 40)
#define COLOR_TITLE RENDER_RGB(255, 224, 102)
#define COLOR_TEXT RENDER_RGB(235, 235, 235)
#define COLOR_DIM RENDER_RGB(140, 145, 160)
#define COLOR_WARN RENDER_RGB(255, 200, 80)
#define COLOR_HIGHLIGHT RENDER_RGB(46, 70, 130)
#define COLOR_LANE_LEFT RENDER_RGB(255, 70, 220)
#define COLOR_LANE_DOWN RENDER_RGB(70, 220, 255)
#define COLOR_LANE_UP RENDER_RGB(90, 230, 110)
#define COLOR_LANE_RIGHT RENDER_RGB(255, 160, 50)
#define COLOR_LANE_STRIPE RENDER_RGBA(80, 100, 150, 40)
#define COLOR_RECEPTOR_LIT RENDER_RGB(255, 255, 255)
#define COLOR_JUDGE_MARVELOUS RENDER_RGB(255, 215, 0)
#define COLOR_JUDGE_PERFECT RENDER_RGB(255, 240, 80)
#define COLOR_JUDGE_GREAT RENDER_RGB(80, 230, 110)
#define COLOR_JUDGE_GOOD RENDER_RGB(90, 160, 255)
#define COLOR_JUDGE_BOO RENDER_RGB(255, 160, 50)
#define COLOR_JUDGE_MISS RENDER_RGB(255, 70, 70)

#define TITLE_SCALE 3
#define TITLE_Y 24
#define FOOTER_Y 412

#define LIST_VISIBLE_ROWS 8
#define LIST_ROW_HEIGHT 38
#define LIST_BAR_X 32
#define LIST_BAR_WIDTH 576
#define LIST_TEXT_X 56
#define LIST_MAX_CHARS 34
#define DIFFICULTY_VISIBLE_ROWS 6
#define DIFFICULTY_ROW_HEIGHT 36
#define DIFFICULTY_LIST_TOP 108
#define DIFFICULTY_LIST_BOTTOM 388
#define DIFFICULTY_SONG_Y 68

#define MESSAGE_MARGIN_X 24
#define MESSAGE_TITLE_SCALE 3
#define MESSAGE_TITLE_Y 150
#define MESSAGE_DETAIL_Y 210

#define LANE_WIDTH 72
#define LANE_GAP 12
#define LANE_FIRST_X 158
#define RECEPTOR_Y 56
#define RECEPTOR_SIZE 72
#define SCROLL_SPEED 300.0f
#define NOTE_MIN_Y (-(float)RECEPTOR_SIZE)
#define NOTE_MAX_Y ((float)RENDER_HEIGHT)
#define RECEPTOR_FLASH_SEC 0.15f
#define RECEPTOR_DIM_PERCENT 55

#define HUD_TITLE_X 12
#define HUD_TITLE_Y 10
#define HUD_TITLE_SCALE 2
#define HUD_TITLE_MAX_CHARS 24
#define HUD_SCORE_Y 10
#define HUD_SCORE_SCALE 2
#define HUD_SCORE_MARGIN 12
#define COMBO_Y 205
#define COMBO_SCALE 3
#define JUDGEMENT_Y 140
#define JUDGEMENT_SCALE 3
#define JUDGEMENT_FLASH_SEC 0.4f

#define RESULTS_TITLE_Y 86
#define RESULTS_SCORE_Y 126
#define RESULTS_COMBO_Y 164
#define RESULTS_LINES_Y 210
#define RESULTS_LINE_SPACING 26

static const u32 g_lane_colors[SIM_LANES] = {
    COLOR_LANE_LEFT, COLOR_LANE_DOWN, COLOR_LANE_UP, COLOR_LANE_RIGHT
};

static const u32 g_lane_bits[SIM_LANES] = {
    INPUT_LEFT, INPUT_DOWN, INPUT_UP, INPUT_RIGHT
};

static const u32 g_judgement_colors[JUDGE_COUNT] = {
    COLOR_JUDGE_MARVELOUS, COLOR_JUDGE_PERFECT, COLOR_JUDGE_GREAT,
    COLOR_JUDGE_GOOD, COLOR_JUDGE_BOO, COLOR_JUDGE_MISS
};

static GSGLOBAL *g_gs;
static GSTEXTURE g_font_tex;
static GSTEXTURE g_arrow_tex[SIM_LANES];
static u32 g_font_pixels[FONT_ATLAS_WIDTH * FONT_ATLAS_HEIGHT] __attribute__((aligned(64)));
static u32 g_arrow_pixels[SIM_LANES][ARROW_SIZE * ARROW_SIZE] __attribute__((aligned(64)));

/* Opaque texel: white RGB (modulated down by tint_rgbaq) with alpha 0x80, the
 * GS full-opacity value. Opaque texels and vertex alpha 0x80 then modulate to
 * alpha 0x80, so drawn pixels replace the framebuffer instead of over-blending. */
#define TEXEL_OPAQUE_WHITE 0x80FFFFFFu

static u64 to_rgbaq(u32 color)
{
    return GS_SETREG_RGBAQ(color & 0xFF, (color >> 8) & 0xFF, (color >> 16) & 0xFF,
                           (color >> 24) & 0xFF, 0);
}

/* White textures are modulated as texel * color / 128, so halve the vertex
 * RGB to get the requested color back from a 255 texel. */
static u64 tint_rgbaq(u32 color)
{
    return GS_SETREG_RGBAQ((color & 0xFF) >> 1, ((color >> 8) & 0xFF) >> 1,
                           ((color >> 16) & 0xFF) >> 1, (color >> 24) & 0xFF, 0);
}

static void build_font_atlas(void)
{
    int code;
    int row;
    int col;

    memset(g_font_pixels, 0, sizeof(g_font_pixels));
    for (code = 32; code < 127; code++) {
        int glyph = code - 32;
        int cell_x = (glyph % FONT_COLUMNS) * GLYPH_SIZE;
        int cell_y = (glyph / FONT_COLUMNS) * GLYPH_SIZE;
        for (row = 0; row < GLYPH_SIZE; row++) {
            unsigned char bits = font8x8_basic[code][row];
            for (col = 0; col < GLYPH_SIZE; col++) {
                if (bits & (1u << col)) {
                    g_font_pixels[(cell_y + row) * FONT_ATLAS_WIDTH + cell_x + col] =
                        TEXEL_OPAQUE_WHITE;
                }
            }
        }
    }
}

/* Pixel for the lane's arrow texture, rotated so the arrow points in the lane
 * direction: lane 0 left, 1 down, 2 up, 3 right. The base shape points up. */
static u32 arrow_pixel(const u32 *base, int lane, int x, int y)
{
    const int last = ARROW_SIZE - 1;

    switch (lane) {
    case 0: /* left: 90 degrees counter-clockwise */
        return base[x * ARROW_SIZE + (last - y)];
    case 1: /* down: 180 degrees */
        return base[(last - y) * ARROW_SIZE + (last - x)];
    case 3: /* right: 90 degrees clockwise */
        return base[(last - x) * ARROW_SIZE + y];
    case 2:
    default: /* up */
        return base[y * ARROW_SIZE + x];
    }
}

static void build_arrow_textures(void)
{
    int lane;
    int x;
    int y;

    /* Build the base up arrow in the up lane first, then rotate into the rest. */
    u32 *up = g_arrow_pixels[2];

    memset(g_arrow_pixels, 0, sizeof(g_arrow_pixels));
    for (y = 4; y <= 60; y++) {
        for (x = 0; x < ARROW_SIZE; x++) {
            int inside = 0;
            if (y <= 34) {
                int half = (y - 4) * 28 / 30;
                inside = x >= 32 - half && x <= 32 + half;
            } else if (y <= 60 && x >= 24 && x <= 40) {
                inside = 1;
            }
            if (inside) {
                up[y * ARROW_SIZE + x] = TEXEL_OPAQUE_WHITE;
            }
        }
    }
    for (lane = 0; lane < SIM_LANES; lane++) {
        if (lane == 2) {
            continue;
        }
        for (y = 0; y < ARROW_SIZE; y++) {
            for (x = 0; x < ARROW_SIZE; x++) {
                g_arrow_pixels[lane][y * ARROW_SIZE + x] = arrow_pixel(up, lane, x, y);
            }
        }
    }
}

static void upload_texture(GSTEXTURE *texture, u32 *pixels, u32 width, u32 height)
{
    memset(texture, 0, sizeof(*texture));
    texture->Width = width;
    texture->Height = height;
    texture->PSM = GS_PSM_CT32;
    texture->Mem = pixels;
    texture->Filter = GS_FILTER_NEAREST;
    texture->Vram = gsKit_vram_alloc(g_gs, gsKit_texture_size((int)width, (int)height,
                                                             GS_PSM_CT32),
                                     GSKIT_ALLOC_USERBUFFER);
    gsKit_texture_upload(g_gs, texture);
}

static void render_text_centered(int y, int scale, u32 color, const char *text)
{
    int width = (int)strlen(text) * GLYPH_SIZE * scale;
    render_text((RENDER_WIDTH - width) / 2, y, scale, color, "%s", text);
}

static void render_text_right(int right_x, int y, int scale, u32 color,
                              const char *text)
{
    int width = (int)strlen(text) * GLYPH_SIZE * scale;
    render_text(right_x - width, y, scale, color, "%s", text);
}

static u32 scale_rgb(u32 color, int percent)
{
    u32 r = ((color & 0xFF) * (u32)percent) / 100;
    u32 g = (((color >> 8) & 0xFF) * (u32)percent) / 100;
    u32 b = (((color >> 16) & 0xFF) * (u32)percent) / 100;

    return r | (g << 8) | (b << 16) | (color & 0xFF000000u);
}

static void format_truncated(char *dst, size_t size, const char *src, int max_chars)
{
    size_t length = strlen(src);

    if (size == 0) {
        return;
    }
    if (length <= (size_t)max_chars) {
        snprintf(dst, size, "%s", src);
        return;
    }
    if (max_chars <= 3) {
        snprintf(dst, size, "%.*s", max_chars, src);
        return;
    }
    snprintf(dst, size, "%.*s...", max_chars - 3, src);
}

/* Centers words greedily below *y and advances *y past the last line. */
static void render_text_centered_wrapped(int *y, int scale, u32 color,
                                         const char *text)
{
    int char_width = GLYPH_SIZE * scale;
    int max_chars = (RENDER_WIDTH - 2 * MESSAGE_MARGIN_X) / char_width;
    int line_height = char_width + 6;
    char line[128];
    size_t length = 0;
    const char *cursor = text;

    if (max_chars < 1) {
        max_chars = 1;
    }
    while (*cursor != '\0') {
        const char *word;
        size_t word_len;

        if (*cursor == '\n') {
            if (length > 0) {
                line[length] = '\0';
                render_text_centered(*y, scale, color, line);
                *y += line_height;
                length = 0;
            }
            cursor++;
            continue;
        }
        while (*cursor == ' ' || *cursor == '\t') {
            cursor++;
        }
        if (*cursor == '\0') {
            break;
        }
        word = cursor;
        while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t' &&
               *cursor != '\n') {
            cursor++;
        }
        word_len = (size_t)(cursor - word);
        if (length > 0 && length + 1 + word_len > (size_t)max_chars) {
            line[length] = '\0';
            render_text_centered(*y, scale, color, line);
            *y += line_height;
            length = 0;
        }
        if (word_len > (size_t)max_chars) {
            word_len = (size_t)max_chars;
        }
        if (length > 0) {
            line[length++] = ' ';
        }
        memcpy(line + length, word, word_len);
        length += word_len;
    }
    if (length > 0) {
        line[length] = '\0';
        render_text_centered(*y, scale, color, line);
    }
}

void render_init(void)
{
    int lane;

    g_gs = gsKit_init_global();
    g_gs->Mode = GS_MODE_NTSC;
    g_gs->Interlace = GS_INTERLACED;
    g_gs->Field = GS_FIELD;
    g_gs->Width = RENDER_WIDTH;
    g_gs->Height = RENDER_HEIGHT;
    g_gs->PSM = GS_PSM_CT32;
    g_gs->PSMZ = GS_PSMZ_32;
    g_gs->DoubleBuffering = GS_SETTING_ON;
    g_gs->ZBuffering = GS_SETTING_OFF;
    g_gs->PrimAlphaEnable = GS_SETTING_ON;

    gsKit_init_screen(g_gs);
    gsKit_mode_switch(g_gs, GS_ONESHOT);
    gsKit_set_primalpha(g_gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);
    gsKit_set_clamp(g_gs, GS_CMODE_CLAMP);

    build_font_atlas();
    build_arrow_textures();
    upload_texture(&g_font_tex, g_font_pixels, FONT_ATLAS_WIDTH, FONT_ATLAS_HEIGHT);
    for (lane = 0; lane < SIM_LANES; lane++) {
        upload_texture(&g_arrow_tex[lane], g_arrow_pixels[lane], ARROW_SIZE, ARROW_SIZE);
    }
}

void render_begin(void)
{
    u32 background = COLOR_BACKGROUND;
    gsKit_clear(g_gs, to_rgbaq(background));
}

void render_end(void)
{
    gsKit_queue_exec(g_gs);
    /* Let the GS finish drawing this frame before the flip can show it, so a
     * delayed frame never puts a half-drawn buffer (old screen residue) on
     * screen. */
    gsKit_finish();
    gsKit_sync_flip(g_gs);
}

void render_text(int x, int y, int scale, u32 color, const char *format, ...)
{
    char text[512];
    va_list args;
    const char *cursor;
    int start_x = x;
    int cursor_x = x;
    int cursor_y = y;
    int cell;
    u64 rgbaq;

    if (scale <= 0) {
        return;
    }
    cell = GLYPH_SIZE * scale;
    rgbaq = tint_rgbaq(color);

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    for (cursor = text; *cursor != '\0'; cursor++) {
        unsigned char ch = (unsigned char)*cursor;
        if (ch == '\n') {
            cursor_x = start_x;
            cursor_y += cell + (cell >> 2);
            continue;
        }
        if (ch < 32 || ch == 127) {
            continue;
        }
        if (ch >= 0x80) {
            ch = '?';
        }
        if (cursor_x >= 0 && cursor_y >= 0 && cursor_x + cell <= RENDER_WIDTH &&
            cursor_y + cell <= RENDER_HEIGHT) {
            int glyph = ch - 32;
            float u = (float)((glyph % FONT_COLUMNS) * GLYPH_SIZE);
            float v = (float)((glyph / FONT_COLUMNS) * GLYPH_SIZE);
            gsKit_prim_sprite_texture(g_gs, &g_font_tex, (float)cursor_x, (float)cursor_y,
                                      u, v, (float)(cursor_x + cell),
                                      (float)(cursor_y + cell), u + GLYPH_SIZE,
                                      v + GLYPH_SIZE, 1, rgbaq);
        }
        cursor_x += cell;
    }
}

void render_song_list(int count, int selected)
{
    int visible = count < LIST_VISIBLE_ROWS ? count : LIST_VISIBLE_ROWS;
    int first = 0;
    int top;
    int row;
    char title[LIST_MAX_CHARS + 4];
    char artist[LIST_MAX_CHARS + 4];

    render_text_centered(TITLE_Y, TITLE_SCALE, COLOR_TITLE, "D2R");

    if (count > LIST_VISIBLE_ROWS) {
        first = selected - (LIST_VISIBLE_ROWS - 1);
        if (first < 0) {
            first = 0;
        }
        if (first > count - LIST_VISIBLE_ROWS) {
            first = count - LIST_VISIBLE_ROWS;
        }
    }
    top = (RENDER_HEIGHT - visible * LIST_ROW_HEIGHT) / 2;

    for (row = 0; row < visible; row++) {
        int index = first + row;
        const SongEntry *song = storage_song(index);
        int y;

        if (!song) {
            continue;
        }
        y = top + row * LIST_ROW_HEIGHT;
        if (index == selected) {
            gsKit_prim_sprite(g_gs, (float)LIST_BAR_X, (float)y,
                              (float)(LIST_BAR_X + LIST_BAR_WIDTH),
                              (float)(y + LIST_ROW_HEIGHT), 0,
                              to_rgbaq(COLOR_HIGHLIGHT));
        }
        format_truncated(title, sizeof(title), song->title, LIST_MAX_CHARS);
        format_truncated(artist, sizeof(artist), song->artist, LIST_MAX_CHARS);
        render_text(LIST_TEXT_X, y + 2, 2, COLOR_TEXT, "%s", title);
        if (artist[0] != '\0') {
            render_text(LIST_TEXT_X, y + 20, 2, COLOR_DIM, "%s", artist);
        }
    }
    render_text_centered(FOOTER_Y, 2, COLOR_DIM, "Up/Down: select   Cross: play");
}

void render_difficulty(const char *title, const Chart *charts, int count,
                       int selected)
{
    int visible = count < DIFFICULTY_VISIBLE_ROWS ? count : DIFFICULTY_VISIBLE_ROWS;
    int first = 0;
    int available = DIFFICULTY_LIST_BOTTOM - DIFFICULTY_LIST_TOP;
    int top;
    int row;
    char song_title[LIST_MAX_CHARS + 4];
    char diff[LIST_MAX_CHARS + 4];
    char level[16];

    render_text_centered(TITLE_Y, TITLE_SCALE, COLOR_TITLE, "DIFFICULTY");
    format_truncated(song_title, sizeof(song_title), title ? title : "",
                     LIST_MAX_CHARS);
    render_text_centered(DIFFICULTY_SONG_Y, 2, COLOR_TEXT, song_title);

    if (count > DIFFICULTY_VISIBLE_ROWS) {
        first = selected - (DIFFICULTY_VISIBLE_ROWS - 1);
        if (first < 0) {
            first = 0;
        }
        if (first > count - DIFFICULTY_VISIBLE_ROWS) {
            first = count - DIFFICULTY_VISIBLE_ROWS;
        }
    }
    top = DIFFICULTY_LIST_TOP + (available - visible * DIFFICULTY_ROW_HEIGHT) / 2;

    for (row = 0; row < visible; row++) {
        int index = first + row;
        const Chart *chart = charts ? &charts[index] : NULL;
        const char *label = chart && chart->difficulty[0] != '\0'
                                ? chart->difficulty
                                : "Normal";
        int y = top + row * DIFFICULTY_ROW_HEIGHT;

        if (index == selected) {
            gsKit_prim_sprite(g_gs, (float)LIST_BAR_X, (float)y,
                              (float)(LIST_BAR_X + LIST_BAR_WIDTH),
                              (float)(y + DIFFICULTY_ROW_HEIGHT), 0,
                              to_rgbaq(COLOR_HIGHLIGHT));
        }
        format_truncated(diff, sizeof(diff), label, LIST_MAX_CHARS);
        render_text(LIST_TEXT_X, y + 10, 2, COLOR_TEXT, "%s", diff);
        if (chart && chart->meter > 0) {
            snprintf(level, sizeof(level), "Lv %d", chart->meter);
            render_text_right(LIST_BAR_X + LIST_BAR_WIDTH - 16, y + 10, 2,
                              COLOR_DIM, level);
        }
    }
    render_text_centered(FOOTER_Y, 2, COLOR_DIM, "Up/Down: select   Cross: play");
}

void render_gameplay(const char *title, const Chart *chart, const Gameplay *play,
                     float now, uint32_t held, const float *lane_flash)
{
    char truncated[40];
    char line[40];
    int lane;
    int index;

    for (lane = 0; lane < SIM_LANES; lane++) {
        int x = LANE_FIRST_X + lane * (LANE_WIDTH + LANE_GAP);
        gsKit_prim_sprite(g_gs, (float)x, 0.0f, (float)(x + LANE_WIDTH),
                          (float)RENDER_HEIGHT, 0, to_rgbaq(COLOR_LANE_STRIPE));
    }
    for (lane = 0; lane < SIM_LANES; lane++) {
        int x = LANE_FIRST_X + lane * (LANE_WIDTH + LANE_GAP);
        int lit = (held & g_lane_bits[lane]) != 0;
        u32 color;

        if (lane_flash != NULL && now - lane_flash[lane] <= RECEPTOR_FLASH_SEC) {
            lit = 1;
        }
        color = lit ? COLOR_RECEPTOR_LIT
                    : scale_rgb(g_lane_colors[lane], RECEPTOR_DIM_PERCENT);
        gsKit_prim_sprite_texture(g_gs, &g_arrow_tex[lane], (float)x, (float)RECEPTOR_Y,
                                  0.0f, 0.0f, (float)(x + RECEPTOR_SIZE),
                                  (float)(RECEPTOR_Y + RECEPTOR_SIZE),
                                  (float)ARROW_SIZE, (float)ARROW_SIZE, 1,
                                  tint_rgbaq(color));
    }
    if (chart != NULL) {
        for (index = 0; index < chart->note_count; index++) {
            const Note *note = &chart->notes[index];
            float y;
            int x;

            if (note->state != NOTE_UNJUDGED || note->lane >= SIM_LANES) {
                continue;
            }
            y = (float)RECEPTOR_Y + (note->time - now) * SCROLL_SPEED;
            if (y <= NOTE_MIN_Y || y >= NOTE_MAX_Y) {
                continue;
            }
            lane = note->lane;
            x = LANE_FIRST_X + lane * (LANE_WIDTH + LANE_GAP);
            gsKit_prim_sprite_texture(g_gs, &g_arrow_tex[lane], (float)x, y, 0.0f,
                                      0.0f, (float)(x + RECEPTOR_SIZE),
                                      y + (float)RECEPTOR_SIZE,
                                      (float)ARROW_SIZE, (float)ARROW_SIZE, 1,
                                      tint_rgbaq(g_lane_colors[lane]));
        }
    }

    format_truncated(truncated, sizeof(truncated), title ? title : "",
                     HUD_TITLE_MAX_CHARS);
    render_text(HUD_TITLE_X, HUD_TITLE_Y, HUD_TITLE_SCALE, COLOR_TEXT, "%s",
                truncated);
    snprintf(line, sizeof(line), "SCORE %d", play ? play->score : 0);
    render_text_right(RENDER_WIDTH - HUD_SCORE_MARGIN, HUD_SCORE_Y,
                      HUD_SCORE_SCALE, COLOR_TEXT, line);
    if (play != NULL && play->combo > 0) {
        snprintf(line, sizeof(line), "%d COMBO", play->combo);
        render_text_centered(COMBO_Y, COMBO_SCALE, COLOR_TITLE, line);
    }
    if (play != NULL && play->last_judgement >= 0 &&
        play->last_judgement < JUDGE_COUNT &&
        now - play->last_judgement_time <= JUDGEMENT_FLASH_SEC) {
        const char *name = judgement_name(play->last_judgement);
        if (name != NULL) {
            render_text_centered(JUDGEMENT_Y, JUDGEMENT_SCALE,
                                 g_judgement_colors[play->last_judgement], name);
        }
    }
    render_text_centered(FOOTER_Y, 2, COLOR_DIM, "Arrows: hit   Start: quit");
}

void render_results(const char *title, const Gameplay *play)
{
    char truncated[LIST_MAX_CHARS + 4];
    char line[48];
    int y = RESULTS_LINES_Y;
    int index;

    render_text_centered(TITLE_Y, TITLE_SCALE, COLOR_TITLE, "RESULTS");
    format_truncated(truncated, sizeof(truncated), title ? title : "",
                     LIST_MAX_CHARS);
    render_text_centered(RESULTS_TITLE_Y, 2, COLOR_TEXT, truncated);
    snprintf(line, sizeof(line), "Score: %d", play ? play->score : 0);
    render_text_centered(RESULTS_SCORE_Y, 3, COLOR_TEXT, line);
    snprintf(line, sizeof(line), "Max combo: %d", play ? play->max_combo : 0);
    render_text_centered(RESULTS_COMBO_Y, 2, COLOR_TEXT, line);
    for (index = 0; index < JUDGE_COUNT; index++) {
        const char *name = judgement_name(index);
        snprintf(line, sizeof(line), "%s: %d", name ? name : "",
                 play ? play->counts[index] : 0);
        render_text_centered(y, 2, g_judgement_colors[index], line);
        y += RESULTS_LINE_SPACING;
    }
    render_text_centered(FOOTER_Y, 2, COLOR_DIM, "Cross: continue");
}

void render_message(const char *title, const char *detail)
{
    int y = MESSAGE_DETAIL_Y;

    render_text_centered(MESSAGE_TITLE_Y, MESSAGE_TITLE_SCALE, COLOR_WARN, title);
    render_text_centered_wrapped(&y, 2, COLOR_TEXT, detail);
}
