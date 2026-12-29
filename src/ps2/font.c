#include <string.h>
#include <tamtypes.h>

#include "ps2/assets_meta.h"
#include "ps2/font.h"
#include "ps2/texupload.h"

extern const unsigned char asset_font_atlas[];

static GSGLOBAL *g_gs;
static GSTEXTURE g_font_tex;

static u64 font_vertex_color(u32 color)
{
    u32 r = (((color >> 0) & 0xFF) + 1) >> 1;
    u32 g = (((color >> 8) & 0xFF) + 1) >> 1;
    u32 b = (((color >> 16) & 0xFF) + 1) >> 1;
    u32 a = (color >> 24) & 0xFF;

    return GS_SETREG_RGBAQ(r, g, b, a, 0);
}

void font_init(GSGLOBAL *gs)
{
    g_gs = gs;
    memset(&g_font_tex, 0, sizeof(g_font_tex));
    g_font_tex.Width = ASSET_FONT_ATLAS_W;
    g_font_tex.Height = ASSET_FONT_ATLAS_H;
    g_font_tex.PSM = GS_PSM_CT32;
    g_font_tex.Mem = (u32 *)asset_font_atlas;
    g_font_tex.Filter = GS_FILTER_LINEAR;
    g_font_tex.Vram = gsKit_vram_alloc(
        gs, gsKit_texture_size(ASSET_FONT_ATLAS_W, ASSET_FONT_ATLAS_H,
                               GS_PSM_CT32),
        GSKIT_ALLOC_USERBUFFER);
}

GSTEXTURE *font_texture(void)
{
    return &g_font_tex;
}

int font_line_height(int px_height)
{
    if (px_height <= 0) {
        return 0;
    }
    return (int)(((float)(ASSET_FONT_ASCENT + ASSET_FONT_DESCENT) *
                  (float)px_height / (float)ASSET_FONT_REF_SIZE) + 0.5f);
}

int font_text_width(const char *text, int px_height)
{
    int total_q4 = 0;
    int width;

    if (!text || px_height <= 0) {
        return 0;
    }
    for (; *text != '\0'; text++) {
        unsigned char ch = (unsigned char)*text;
        if (ch == '\n') {
            continue;
        }
        if (ch < 32 || ch > 126) {
            ch = '?';
        }
        total_q4 += ASSET_FONT_GLYPHS[ch - 32].advance_q4;
    }
    width = (int)(((float)total_q4 / 16.0f) *
                  (float)px_height / (float)ASSET_FONT_REF_SIZE + 0.5f);
    return width;
}

void font_draw(int x, int y, int px_height, u32 color, int align,
               const char *text)
{
    float scale;
    float start_x;
    float pen_x;
    int pen_y;
    int width;
    u64 rgbaq;

    if (!g_gs || !text || px_height <= 0) {
        return;
    }
    scale = (float)px_height / (float)ASSET_FONT_REF_SIZE;
    width = font_text_width(text, px_height);
    if (align == FONT_ALIGN_CENTER) {
        start_x = (float)x - (float)width * 0.5f;
    } else if (align == FONT_ALIGN_RIGHT) {
        start_x = (float)x - (float)width;
    } else {
        start_x = (float)x;
    }
    pen_x = start_x;
    pen_y = y;
    rgbaq = font_vertex_color(color);

    for (; *text != '\0'; text++) {
        unsigned char ch = (unsigned char)*text;
        const FontGlyphMeta *g;

        if (ch == '\n') {
            pen_x = start_x;
            pen_y += font_line_height(px_height);
            continue;
        }
        if (ch < 32 || ch > 126) {
            ch = '?';
        }
        g = &ASSET_FONT_GLYPHS[ch - 32];
        if (g->w != 0 && g->h != 0) {
            float gx = pen_x + (float)g->xoff * scale;
            float gy = (float)pen_y +
                       (float)(ASSET_FONT_ASCENT + g->yoff) * scale;
            float gw = (float)g->w * scale;
            float gh = (float)g->h * scale;

            gsKit_prim_sprite_texture(g_gs, &g_font_tex, gx, gy,
                                      (float)g->x, (float)g->y, gx + gw,
                                      gy + gh, (float)(g->x + g->w),
                                      (float)(g->y + g->h), 1, rgbaq);
        }
        pen_x += (float)g->advance_q4 * scale / 16.0f;
    }
}
