#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <gsKit.h>

#include "ps2/font8x8.h"
#include "ps2/render.h"
#include "ps2/storage.h"

#define FONT_ATLAS_WIDTH 128
#define FONT_ATLAS_HEIGHT 64
#define FONT_COLUMNS 16
#define GLYPH_SIZE 8
#define ARROW_SIZE 64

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

#define TITLE_SCALE 3
#define TITLE_Y 24
#define FOOTER_Y 412

#define LIST_VISIBLE_ROWS 8
#define LIST_ROW_HEIGHT 38
#define LIST_BAR_X 32
#define LIST_BAR_WIDTH 576
#define LIST_TEXT_X 56
#define LIST_MAX_CHARS 34

#define MESSAGE_MARGIN_X 24
#define MESSAGE_TITLE_SCALE 3
#define MESSAGE_TITLE_Y 150
#define MESSAGE_DETAIL_Y 210

#define LANE_WIDTH 72
#define LANE_GAP 12
#define LANE_FIRST_X 158
#define RECEPTOR_Y 56
#define RECEPTOR_SIZE 72

static GSGLOBAL *g_gs;
static GSTEXTURE g_font_tex;
static GSTEXTURE g_arrow_tex;
static u32 g_font_pixels[FONT_ATLAS_WIDTH * FONT_ATLAS_HEIGHT] __attribute__((aligned(64)));
static u32 g_arrow_pixels[ARROW_SIZE * ARROW_SIZE] __attribute__((aligned(64)));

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
                        0xFFFFFFFFu;
                }
            }
        }
    }
}

static void build_arrow_texture(void)
{
    int x;
    int y;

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
                g_arrow_pixels[y * ARROW_SIZE + x] = 0xFFFFFFFFu;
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
    build_arrow_texture();
    upload_texture(&g_font_tex, g_font_pixels, FONT_ATLAS_WIDTH, FONT_ATLAS_HEIGHT);
    upload_texture(&g_arrow_tex, g_arrow_pixels, ARROW_SIZE, ARROW_SIZE);
}

void render_begin(void)
{
    u32 background = COLOR_BACKGROUND;
    gsKit_clear(g_gs, to_rgbaq(background));
}

void render_end(void)
{
    gsKit_queue_exec(g_gs);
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

void render_gameplay(const char *title)
{
    static const u32 lane_colors[4] = {
        COLOR_LANE_LEFT, COLOR_LANE_DOWN, COLOR_LANE_UP, COLOR_LANE_RIGHT
    };
    char truncated[40];
    int lane;

    format_truncated(truncated, sizeof(truncated), title, LIST_MAX_CHARS + 2);
    render_text(24, 16, 2, COLOR_TEXT, "%s", truncated);

    for (lane = 0; lane < 4; lane++) {
        int x = LANE_FIRST_X + lane * (LANE_WIDTH + LANE_GAP);
        gsKit_prim_sprite_texture(g_gs, &g_arrow_tex, (float)x, (float)RECEPTOR_Y,
                                  0.0f, 0.0f, (float)(x + RECEPTOR_SIZE),
                                  (float)(RECEPTOR_Y + RECEPTOR_SIZE),
                                  (float)ARROW_SIZE, (float)ARROW_SIZE, 1,
                                  tint_rgbaq(lane_colors[lane]));
    }
    render_text_centered(FOOTER_Y, 2, COLOR_DIM, "Circle: back");
}

void render_message(const char *title, const char *detail)
{
    int y = MESSAGE_DETAIL_Y;

    render_text_centered(MESSAGE_TITLE_Y, MESSAGE_TITLE_SCALE, COLOR_WARN, title);
    render_text_centered_wrapped(&y, 2, COLOR_TEXT, detail);
}
