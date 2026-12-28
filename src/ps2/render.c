#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <gsKit.h>

#include "ps2/boot.h"
#include "ps2/font8x8.h"
#include "ps2/render.h"

#define FONT_ATLAS_WIDTH 128
#define FONT_ATLAS_HEIGHT 64
#define FONT_COLUMNS 16
#define GLYPH_SIZE 8
#define ARROW_SIZE 64

#define COLOR_BACKGROUND RENDER_RGB(16, 20, 40)
#define COLOR_TITLE RENDER_RGB(255, 224, 102)
#define COLOR_TEXT RENDER_RGB(235, 235, 235)
#define COLOR_DIM RENDER_RGB(140, 145, 160)
#define COLOR_OK RENDER_RGB(120, 230, 120)
#define COLOR_FAIL RENDER_RGB(255, 100, 100)
#define COLOR_WARN RENDER_RGB(255, 200, 80)
#define COLOR_ARROW RENDER_RGB(90, 200, 255)

#define TITLE_SCALE 3
#define TITLE_Y 24
#define ARROW_DRAW_SIZE 48
#define ARROW_X 216
#define ARROW_Y 24
#define STATUS_Y 72
#define MODULES_Y 108
#define MODULE_LINE_HEIGHT 18
#define MODULE_NAME_X 56
#define MODULE_STATE_X 360
#define USB_Y 344
#define FOOTER_Y 412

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

void render_boot_screen(void)
{
    const int title_width = 3 * GLYPH_SIZE * TITLE_SCALE;
    int index;
    int y;

    render_text((RENDER_WIDTH - title_width) / 2, TITLE_Y, TITLE_SCALE, COLOR_TITLE, "D2R");
    gsKit_prim_sprite_texture(g_gs, &g_arrow_tex, (float)ARROW_X, (float)ARROW_Y, 0.0f, 0.0f,
                              (float)(ARROW_X + ARROW_DRAW_SIZE),
                              (float)(ARROW_Y + ARROW_DRAW_SIZE), (float)ARROW_SIZE,
                              (float)ARROW_SIZE, 1, tint_rgbaq(COLOR_ARROW));

    render_text_centered(STATUS_Y, 2, boot_ok() ? COLOR_OK : COLOR_FAIL, boot_status_text());

    y = MODULES_Y;
    for (index = 0; index < boot_module_count(); index++) {
        const struct boot_module_result *module = boot_module(index);
        if (!module) {
            continue;
        }
        render_text(MODULE_NAME_X, y, 2, COLOR_TEXT, "%s", module->name);
        if (module->ok) {
            render_text(MODULE_STATE_X, y, 2, COLOR_OK, "ok");
        } else {
            render_text(MODULE_STATE_X, y, 2, COLOR_FAIL, "fail %d/%d", module->id,
                        module->result);
        }
        y += MODULE_LINE_HEIGHT;
    }

    if (boot_usb_mounted()) {
        render_text_centered(USB_Y, 2, COLOR_OK, "USB mounted");
    } else {
        render_text_centered(USB_Y, 2, COLOR_WARN, "No USB drive");
    }
    render_text_centered(FOOTER_Y, 2, COLOR_DIM, "Boot status");
}
