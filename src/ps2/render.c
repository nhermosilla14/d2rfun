#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <gsKit.h>

#include "core/input.h"
#include "ps2/assets_meta.h"
#include "ps2/font.h"
#include "ps2/render.h"
#include "ps2/settings.h"
#include "ps2/storage.h"
#include "ps2/texupload.h"

#define RENDER_RGBA(r, g, b, a) \
    ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | ((u32)(a) << 24))

#define COLOR_BACKGROUND RENDER_RGB(8, 6, 24)
#define COLOR_WHITE RENDER_RGB(255, 255, 255)
#define COLOR_YELLOW RENDER_RGB(255, 236, 0)
#define COLOR_CYAN RENDER_RGB(80, 240, 255)
#define COLOR_SOFT RENDER_RGB(220, 224, 245)
#define COLOR_DIM RENDER_RGB(165, 170, 205)
#define COLOR_BLACK RENDER_RGB(0, 0, 0)
#define COLOR_PLAQUE RENDER_RGB(15, 9, 42)
#define COLOR_PLAQUE_EDGE RENDER_RGB(105, 78, 210)
#define COLOR_SELECT_FILL RENDER_RGBA(12, 38, 130, 0x54)
#define COLOR_ROW_FILL RENDER_RGBA(8, 10, 34, 0x34)
#define COLOR_SELECT_BORDER RENDER_RGB(255, 235, 0)
#define COLOR_GAUGE_RED RENDER_RGB(255, 48, 48)
#define COLOR_GAUGE_YELLOW RENDER_RGB(255, 220, 0)
#define COLOR_GAUGE_GREEN RENDER_RGB(45, 240, 65)
#define COLOR_RECEPTOR_DIM RENDER_RGB(115, 120, 160)

#define HOLD_BODY_FILL RENDER_RGB(196, 198, 206)
#define HOLD_BODY_HIGHLIGHT RENDER_RGB(232, 234, 240)
#define HOLD_BODY_EDGE RENDER_RGB(120, 124, 136)
#define ROLL_BODY_FILL RENDER_RGB(255, 176, 48)
#define ROLL_BODY_HIGHLIGHT RENDER_RGB(255, 214, 120)
#define ROLL_BODY_EDGE RENDER_RGB(150, 88, 20)
#define ROLL_BODY_BAND RENDER_RGB(126, 70, 14)
#define LIFT_MARKER_LIGHT RENDER_RGB(80, 255, 190)
#define LIFT_MARKER_DARK RENDER_RGB(30, 190, 140)
#define MINE_MARKER_FILL RENDER_RGB(112, 20, 34)
#define MINE_MARKER_EDGE RENDER_RGB(255, 72, 72)
#define MINE_MARKER_HIGHLIGHT RENDER_RGB(255, 150, 120)

#define JUDGE_MARVELOUS_COLOR RENDER_RGB(255, 214, 40)
#define JUDGE_PERFECT_COLOR RENDER_RGB(120, 242, 255)
#define JUDGE_GREAT_COLOR RENDER_RGB(110, 255, 90)
#define JUDGE_GOOD_COLOR RENDER_RGB(110, 175, 255)
#define JUDGE_BOO_COLOR RENDER_RGB(255, 160, 50)
#define JUDGE_MISS_COLOR RENDER_RGB(255, 80, 80)

#define TITLE_Y 24
#define FOOTER_Y 425

#define LIST_VISIBLE_ROWS 5
#define LIST_ROW_HEIGHT 46
#define LIST_BOX_HEIGHT 44
#define LIST_BOX_X 36
#define LIST_BOX_W 568
#define LIST_TEXT_X (LIST_BOX_X + 22)
#define LIST_TOP 150
#define LIST_BOTTOM 405

#define DIFF_VISIBLE_ROWS 5
#define DIFF_ROW_HEIGHT 42
#define DIFF_BOX_HEIGHT 38
#define DIFF_BOX_X 100
#define DIFF_BOX_W 440
#define DIFF_TEXT_X (DIFF_BOX_X + 22)
#define DIFF_TOP 176
#define DIFF_BOTTOM 405

#define PACK_VISIBLE_ROWS 5
#define PACK_ROW_HEIGHT 42
#define PACK_BOX_HEIGHT 38
#define PACK_BOX_X 100
#define PACK_BOX_W 440
#define PACK_TEXT_X (PACK_BOX_X + 22)
#define PACK_TOP 176
#define PACK_BOTTOM 405

#define LANE_FIRST_X 167
#define LANE_WIDTH 76
#define ARROW_INSET 6
#define ARROW_SIZE ASSET_ARROW_SIZE
#define NOTE_COLOR_COUNT ASSET_NOTE_COLOR_COUNT
#define ARROW_NOTE_FIRST SIM_LANES
#define ARROW_FLASH_FIRST (ARROW_NOTE_FIRST + SIM_LANES * NOTE_COLOR_COUNT)
#define ARROW_TEXTURE_COUNT (ARROW_FLASH_FIRST + SIM_LANES)
#define RECEPTOR_Y 78
#define PLAYFIELD_TOP 66
#define PLAYFIELD_BOTTOM 419
#define SCROLL_SPEED 300.0f
#define RECEPTOR_FLASH_SEC 0.20f
#define JUDGEMENT_FLASH_SEC 0.4f
#define HOLD_JUDGEMENT_FLASH_SEC 0.5f
#define JUDGEMENT_Y 143
#define COMBO_Y 188

#define HOLD_BODY_WIDTH 40.0f
#define HOLD_BODY_EDGE_WIDTH 3.0f
#define HOLD_BODY_HIGHLIGHT_WIDTH 5.0f
#define HOLD_CAP_HEIGHT 10.0f

#define RESULTS_SCORE_Y 194
#define RESULTS_COMBO_Y 238
#define RESULTS_LINES_Y 266
#define RESULTS_LINE_STEP 15
#define RESULTS_STATS_Y 367
#define RESULTS_MINES_Y 383
#define RESULTS_FULL_COMBO_Y 399

/* Dance gauge slots measured from the HUD background. */
#define GAUGE_SLOT_COUNT 19
static const unsigned char g_gauge_slots[GAUGE_SLOT_COUNT][2] = {
    {17, 24}, {29, 37}, {42, 49}, {54, 62}, {67, 75}, {80, 87},
    {92, 100}, {105, 113}, {118, 125}, {130, 138}, {143, 150},
    {155, 162}, {167, 175}, {180, 187}, {191, 199}, {204, 213},
    {218, 226}, {231, 239}, {245, 253}
};

static const u32 g_lane_bits[SIM_LANES] = {
    INPUT_LEFT, INPUT_DOWN, INPUT_UP, INPUT_RIGHT
};

static const u32 g_judgement_colors[JUDGE_COUNT] = {
    JUDGE_MARVELOUS_COLOR, JUDGE_PERFECT_COLOR, JUDGE_GREAT_COLOR,
    JUDGE_GOOD_COLOR, JUDGE_BOO_COLOR, JUDGE_MISS_COLOR
};

extern const unsigned char asset_stage_bg[];
extern const unsigned char asset_menu_bg[];
extern const unsigned char asset_splash_bg[];
extern const unsigned char asset_arrows[];

enum {
    BG_STAGE = 0,
    BG_MENU = 1
};

static GSGLOBAL *g_gs;
static GSTEXTURE g_bg_tex[ASSET_TILE_COUNT];
static GSTEXTURE g_splash_tex[ASSET_TILE_COUNT];
static GSTEXTURE g_arrow_tex[ARROW_TEXTURE_COUNT];
static int g_bg_loaded = -1;

static u64 to_rgbaq(u32 color)
{
    return GS_SETREG_RGBAQ(color & 0xFF, (color >> 8) & 0xFF,
                           (color >> 16) & 0xFF, (color >> 24) & 0xFF, 0);
}

/* Full-intensity vertex color for textures whose pixels already hold the
 * final RGB and alpha values (backgrounds and arrow sprites). */
static u64 tex_full_color(void)
{
    return GS_SETREG_RGBAQ(0x80, 0x80, 0x80, 0x80, 0);
}

/* Neutral white modulation and vertex alpha for overlays. Alpha is 0..0x80. */
static u64 white_alpha_color(int alpha)
{
    if (alpha < 0) {
        alpha = 0;
    }
    if (alpha > 0x80) {
        alpha = 0x80;
    }
    return GS_SETREG_RGBAQ(0x80, 0x80, 0x80, (u8)alpha, 0);
}

/* Ghosted translucent modulation that keeps the timing color visible. */
static u64 fake_note_color(void)
{
    return white_alpha_color(0x40);
}

static int note_arrow_index(uint8_t lane, uint8_t note_type)
{
    int color = note_type;

    if (color >= NOTE_COLOR_COUNT) {
        color = NOTE_COLOR_COUNT - 1;
    }
    return ARROW_NOTE_FIRST + (int)lane * NOTE_COLOR_COUNT + color;
}

static void draw_solid(float x1, float y1, float x2, float y2, u32 color)
{
    gsKit_prim_sprite(g_gs, x1, y1, x2, y2, 0, to_rgbaq(color));
}

static void draw_texture(const GSTEXTURE *tex, float x, float y, float w,
                         float h, u64 color)
{
    gsKit_prim_sprite_texture(g_gs, tex, x, y, 0.0f, 0.0f, x + w, y + h,
                              (float)tex->Width, (float)tex->Height, 1,
                              color);
}

static void draw_texture_clipped(const GSTEXTURE *tex, float x, float y,
                                 float size, float clip_top, float clip_bottom,
                                 u64 color)
{
    float top = y;
    float bottom = y + size;
    float v1 = 0.0f;
    float v2 = (float)tex->Height;

    if (bottom <= clip_top || top >= clip_bottom) {
        return;
    }
    if (top < clip_top) {
        v1 = (clip_top - top) * (float)tex->Height / size;
        top = clip_top;
    }
    if (bottom > clip_bottom) {
        v2 = (float)tex->Height -
             (bottom - clip_bottom) * (float)tex->Height / size;
        bottom = clip_bottom;
    }
    if (top >= bottom) {
        return;
    }
    gsKit_prim_sprite_texture(g_gs, tex, x, top, 0.0f, v1, x + size, bottom,
                              (float)tex->Width, v2, 1, color);
}

static void draw_text_shadow(int x, int y, int size, u32 color, int align,
                             const char *text)
{
    int d = size >= 24 ? 2 : 1;

    font_draw(x + d, y + d, size, COLOR_BLACK, align, text);
    font_draw(x, y, size, color, align, text);
}

static void draw_text_outline(int x, int y, int size, u32 color, int align,
                              const char *text)
{
    int d = size >= 24 ? 2 : 1;

    font_draw(x - d, y, size, COLOR_BLACK, align, text);
    font_draw(x + d, y, size, COLOR_BLACK, align, text);
    font_draw(x, y - d, size, COLOR_BLACK, align, text);
    font_draw(x, y + d, size, COLOR_BLACK, align, text);
    font_draw(x + d, y + d, size, COLOR_BLACK, align, text);
    font_draw(x, y, size, color, align, text);
}

static void fit_text(char *dst, size_t capacity, const char *src, int px,
                     int max_width)
{
    char work[128];
    size_t length;

    if (capacity == 0) {
        return;
    }
    if (!src) {
        src = "";
    }
    if (font_text_width(src, px) <= max_width) {
        snprintf(dst, capacity, "%s", src);
        return;
    }
    length = strlen(src);
    if (length > sizeof(work) - 4) {
        length = sizeof(work) - 4;
    }
    memcpy(work, src, length);
    work[length] = '\0';
    while (length > 0) {
        work[length] = '\0';
        {
            size_t copy = length;
            if (copy > capacity - 1) {
                copy = capacity - 1;
            }
            if (copy > 3) {
                memcpy(dst, work, copy - 3);
                memcpy(dst + copy - 3, "...", 3);
                dst[copy] = '\0';
            } else {
                memcpy(dst, work, copy);
                dst[copy] = '\0';
            }
            if (font_text_width(dst, px) <= max_width) {
                return;
            }
        }
        length--;
    }
    dst[0] = '\0';
}

static void draw_footer(const char *text)
{
    int size = 18;
    int y;

    while (size > 12 && font_text_width(text, size) > RENDER_WIDTH - 36) {
        size--;
    }
    y = FOOTER_Y + (18 - size) / 2;
    draw_text_shadow(RENDER_WIDTH / 2, y, size, COLOR_WHITE,
                     FONT_ALIGN_CENTER, text);
}

static void draw_title_plaque(const char *text, int size, u32 color)
{
    int text_w = font_text_width(text, size);
    int width = text_w + 64;
    int x;
    int y = 96;
    int height = 40;

    if (width < 340) {
        width = 340;
    }
    if (width > 580) {
        width = 580;
    }
    x = (RENDER_WIDTH - width) / 2;
    draw_solid((float)x, (float)y, (float)(x + width), (float)(y + height),
               COLOR_PLAQUE);
    draw_solid((float)x, (float)y, (float)(x + width), (float)(y + 2),
               COLOR_PLAQUE_EDGE);
    draw_solid((float)x, (float)(y + height - 2), (float)(x + width),
               (float)(y + height), COLOR_PLAQUE_EDGE);
    draw_solid((float)x, (float)y, (float)(x + 2), (float)(y + height),
               COLOR_PLAQUE_EDGE);
    draw_solid((float)(x + width - 2), (float)y, (float)(x + width),
               (float)(y + height), COLOR_PLAQUE_EDGE);
    draw_text_shadow(RENDER_WIDTH / 2, y + 4, size, color, FONT_ALIGN_CENTER,
                     text);
}

static void draw_row_box(int x, int y, int w, int h, int selected)
{
    if (selected) {
        draw_solid((float)x, (float)y, (float)(x + w), (float)(y + h),
                   COLOR_SELECT_FILL);
        draw_solid((float)x, (float)y, (float)(x + w), (float)(y + 2),
                   COLOR_SELECT_BORDER);
        draw_solid((float)x, (float)(y + h - 2), (float)(x + w), (float)(y + h),
                   COLOR_SELECT_BORDER);
        draw_solid((float)x, (float)y, (float)(x + 2), (float)(y + h),
                   COLOR_SELECT_BORDER);
        draw_solid((float)(x + w - 2), (float)y, (float)(x + w), (float)(y + h),
                   COLOR_SELECT_BORDER);
    } else {
        draw_solid((float)x, (float)y, (float)(x + w), (float)(y + h),
                   COLOR_ROW_FILL);
    }
}

static void assign_background_tiles(int bg)
{
    const unsigned char *src = bg == BG_STAGE ? asset_stage_bg : asset_menu_bg;
    size_t offset = 0;
    int i;

    for (i = 0; i < ASSET_TILE_COUNT; i++) {
        const AssetTile *tile = &ASSET_BG_TILES[i];

        g_bg_tex[i].Mem = (u32 *)(src + offset);
        offset += (size_t)tile->w * (size_t)tile->h * 2;
    }
}

static void draw_background(int bg)
{
    int i;

    /* Both background sets cannot stay in VRAM alongside all arrow sprites,
     * so upload the selected set when the screen switches. */
    if (g_bg_loaded != bg) {
        GSTEXTURE *items[ASSET_TILE_COUNT];

        assign_background_tiles(bg);
        for (i = 0; i < ASSET_TILE_COUNT; i++) {
            items[i] = &g_bg_tex[i];
        }
        ps2_texture_upload_batch(items, ASSET_TILE_COUNT);
        g_bg_loaded = bg;
    }
    for (i = 0; i < ASSET_TILE_COUNT; i++) {
        const AssetTile *tile = &ASSET_BG_TILES[i];

        gsKit_prim_sprite_texture(g_gs, &g_bg_tex[i], (float)tile->x,
                                  (float)tile->y, 0.0f, 0.0f,
                                  (float)(tile->x + tile->w),
                                  (float)(tile->y + tile->h), (float)tile->w,
                                  (float)tile->h, 1, tex_full_color());
    }
}

void render_init_display(void)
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
}

void render_init_assets(void)
{
    int index;

    /* Reuse the texture arena; pre-boot splash tiles are no longer needed
     * once their pixels are in the displayed framebuffer. */
    g_gs->CurrentPointer = g_gs->TexturePointer;
    g_bg_loaded = -1;
    for (index = 0; index < ASSET_TILE_COUNT; index++) {
        GSTEXTURE *tex = &g_bg_tex[index];
        const AssetTile *tile = &ASSET_BG_TILES[index];

        memset(tex, 0, sizeof(*tex));
        tex->Width = tile->w;
        tex->Height = tile->h;
        tex->PSM = GS_PSM_CT16;
        tex->Filter = GS_FILTER_NEAREST;
        tex->Vram = gsKit_vram_alloc(
            g_gs, gsKit_texture_size(tile->w, tile->h, GS_PSM_CT16),
            GSKIT_ALLOC_USERBUFFER);
    }

    for (index = 0; index < ARROW_TEXTURE_COUNT; index++) {
        GSTEXTURE *tex = &g_arrow_tex[index];

        memset(tex, 0, sizeof(*tex));
        tex->Width = ARROW_SIZE;
        tex->Height = ARROW_SIZE;
        tex->PSM = GS_PSM_CT32;
        tex->Filter = GS_FILTER_NEAREST;
        tex->Mem = (u32 *)(asset_arrows +
                           (size_t)index * ARROW_SIZE * ARROW_SIZE * 4);
        tex->Vram = gsKit_vram_alloc(
            g_gs, gsKit_texture_size(ARROW_SIZE, ARROW_SIZE, GS_PSM_CT32),
            GSKIT_ALLOC_USERBUFFER);
    }

    font_init(g_gs);

    {
        GSTEXTURE *items[ARROW_TEXTURE_COUNT + 1 + ASSET_TILE_COUNT];
        int count = 0;

        for (index = 0; index < ARROW_TEXTURE_COUNT; index++) {
            items[count++] = &g_arrow_tex[index];
        }
        items[count++] = font_texture();
        assign_background_tiles(BG_MENU);
        for (index = 0; index < ASSET_TILE_COUNT; index++) {
            items[count++] = &g_bg_tex[index];
        }
        ps2_texture_upload_batch(items, count);
        g_bg_loaded = BG_MENU;
    }
}

void render_init(void)
{
    render_init_display();
    render_init_assets();
}

void render_splash_prepare(void)
{
    GSTEXTURE *items[ASSET_TILE_COUNT];
    size_t offset = 0;
    int index;

    for (index = 0; index < ASSET_TILE_COUNT; index++) {
        GSTEXTURE *tex = &g_splash_tex[index];
        const AssetTile *tile = &ASSET_BG_TILES[index];

        memset(tex, 0, sizeof(*tex));
        tex->Width = tile->w;
        tex->Height = tile->h;
        tex->PSM = GS_PSM_CT16;
        tex->Filter = GS_FILTER_NEAREST;
        tex->Mem = (u32 *)(asset_splash_bg + offset);
        offset += (size_t)tile->w * (size_t)tile->h * 2;
        tex->Vram = gsKit_vram_alloc(
            g_gs, gsKit_texture_size(tile->w, tile->h, GS_PSM_CT16),
            GSKIT_ALLOC_USERBUFFER);
        items[index] = tex;
    }
    ps2_texture_upload_batch(items, ASSET_TILE_COUNT);
}

void render_splash_screen(void)
{
    int index;

    for (index = 0; index < ASSET_TILE_COUNT; index++) {
        const AssetTile *tile = &ASSET_BG_TILES[index];

        gsKit_prim_sprite_texture(g_gs, &g_splash_tex[index],
                                  (float)tile->x, (float)tile->y, 0.0f, 0.0f,
                                  (float)(tile->x + tile->w),
                                  (float)(tile->y + tile->h), (float)tile->w,
                                  (float)tile->h, 1, tex_full_color());
    }
}

void render_begin(void)
{
    gsKit_clear(g_gs, to_rgbaq(COLOR_BACKGROUND));
}

void render_end(void)
{
    gsKit_queue_exec(g_gs);
    gsKit_finish();
    gsKit_sync_flip(g_gs);
}

void render_text(int x, int y, int scale, u32 color, const char *format, ...)
{
    char text[512];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    font_draw(x, y, scale * 8, color, FONT_ALIGN_LEFT, text);
}

void render_pack_list(int selected)
{
    int count = storage_pack_count() + 1;
    int visible = count < PACK_VISIBLE_ROWS ? count : PACK_VISIBLE_ROWS;
    int first = 0;
    int top;
    int row;

    draw_background(BG_MENU);
    draw_title_plaque("SELECT PACK", 25, COLOR_WHITE);

    if (count > PACK_VISIBLE_ROWS) {
        first = selected - (PACK_VISIBLE_ROWS - 1);
        if (first < 0) {
            first = 0;
        }
        if (first > count - PACK_VISIBLE_ROWS) {
            first = count - PACK_VISIBLE_ROWS;
        }
    }
    top = PACK_TOP + (PACK_BOTTOM - PACK_TOP - visible * PACK_ROW_HEIGHT) / 2;

    for (row = 0; row < visible; row++) {
        int index = first + row;
        const char *name = index == 0 ? "All songs"
                                      : storage_pack_name(index - 1);
        int songs = index == 0 ? storage_total_count()
                               : storage_pack_song_count(index - 1);
        char label[96];
        char count_buf[24];
        int y = top + row * PACK_ROW_HEIGHT;
        int is_selected = index == selected;

        if (!name) {
            continue;
        }
        draw_row_box(PACK_BOX_X, y, PACK_BOX_W, PACK_BOX_HEIGHT, is_selected);
        fit_text(label, sizeof(label), name, 22, PACK_BOX_W - 160);
        snprintf(count_buf, sizeof(count_buf), "%d %s", songs,
                 songs == 1 ? "song" : "songs");
        if (is_selected) {
            draw_text_shadow(PACK_TEXT_X, y + 4, 22, COLOR_WHITE,
                             FONT_ALIGN_LEFT, label);
        } else {
            font_draw(PACK_TEXT_X, y + 4, 22, COLOR_SOFT, FONT_ALIGN_LEFT,
                      label);
        }
        if (is_selected) {
            draw_text_shadow(PACK_BOX_X + PACK_BOX_W - 18, y + 6, 19,
                             COLOR_CYAN, FONT_ALIGN_RIGHT, count_buf);
        } else {
            font_draw(PACK_BOX_X + PACK_BOX_W - 18, y + 6, 19, COLOR_DIM,
                      FONT_ALIGN_RIGHT, count_buf);
        }
    }
    draw_footer("UP/DOWN: MOVE   CROSS: OPEN   SELECT: SETTINGS");
}

void render_song_list(int count, int selected, const char *pack_title)
{
    int visible = count < LIST_VISIBLE_ROWS ? count : LIST_VISIBLE_ROWS;
    int first = 0;
    int top;
    int row;
    char title[LIST_BOX_W / 8];
    char artist[LIST_BOX_W / 8];
    char pack_buf[96];

    draw_background(BG_MENU);
    fit_text(pack_buf, sizeof(pack_buf), pack_title ? pack_title : "All songs",
             22, 560);
    draw_title_plaque(pack_buf, 22, COLOR_WHITE);

    if (count > LIST_VISIBLE_ROWS) {
        first = selected - (LIST_VISIBLE_ROWS - 1);
        if (first < 0) {
            first = 0;
        }
        if (first > count - LIST_VISIBLE_ROWS) {
            first = count - LIST_VISIBLE_ROWS;
        }
    }
    top = LIST_TOP + (LIST_BOTTOM - LIST_TOP - visible * LIST_ROW_HEIGHT) / 2;

    for (row = 0; row < visible; row++) {
        int index = first + row;
        const SongEntry *song = storage_song(index);
        int y;
        int is_selected = index == selected;

        if (!song) {
            continue;
        }
        y = top + row * LIST_ROW_HEIGHT;
        draw_row_box(LIST_BOX_X, y, LIST_BOX_W, LIST_BOX_HEIGHT, is_selected);
        fit_text(title, sizeof(title), song->title, 21, LIST_BOX_W - 44);
        fit_text(artist, sizeof(artist), song->artist, 14, LIST_BOX_W - 44);
        if (is_selected) {
            draw_text_shadow(LIST_TEXT_X, y + 1, 21, COLOR_WHITE,
                             FONT_ALIGN_LEFT, title);
            if (artist[0] != '\0') {
                draw_text_shadow(LIST_TEXT_X, y + 21, 14, COLOR_SOFT,
                                 FONT_ALIGN_LEFT, artist);
            }
        } else {
            font_draw(LIST_TEXT_X, y + 1, 21, COLOR_DIM, FONT_ALIGN_LEFT,
                      title);
            if (artist[0] != '\0') {
                font_draw(LIST_TEXT_X, y + 21, 14, COLOR_DIM, FONT_ALIGN_LEFT,
                          artist);
            }
        }
    }
    draw_footer("UP/DOWN: MOVE   CROSS: PLAY   CIRCLE: BACK   SELECT: SETTINGS");
}

void render_difficulty(const char *title, const Chart *charts, int count,
                       int selected)
{
    int visible = count < DIFF_VISIBLE_ROWS ? count : DIFF_VISIBLE_ROWS;
    int first = 0;
    int top;
    int row;
    char song_title[80];
    char name[48];
    char meter[16];

    draw_background(BG_MENU);
    draw_title_plaque("SELECT DIFFICULTY", 25, COLOR_WHITE);

    fit_text(song_title, sizeof(song_title), title ? title : "", 22, 560);
    draw_text_shadow(RENDER_WIDTH / 2, 141, 22, COLOR_WHITE,
                     FONT_ALIGN_CENTER, song_title);

    if (count > DIFF_VISIBLE_ROWS) {
        first = selected - (DIFF_VISIBLE_ROWS - 1);
        if (first < 0) {
            first = 0;
        }
        if (first > count - DIFF_VISIBLE_ROWS) {
            first = count - DIFF_VISIBLE_ROWS;
        }
    }
    top = DIFF_TOP + (DIFF_BOTTOM - DIFF_TOP - visible * DIFF_ROW_HEIGHT) / 2;

    for (row = 0; row < visible; row++) {
        int index = first + row;
        const Chart *chart = charts ? &charts[index] : NULL;
        const char *label = (chart && chart->difficulty[0] != '\0')
                                ? chart->difficulty
                                : "Normal";
        int y = top + row * DIFF_ROW_HEIGHT;
        int is_selected = index == selected;

        draw_row_box(DIFF_BOX_X, y, DIFF_BOX_W, DIFF_BOX_HEIGHT, is_selected);
        fit_text(name, sizeof(name), label, 22, DIFF_BOX_W - 160);
        if (is_selected) {
            draw_text_shadow(DIFF_TEXT_X, y + 4, 22, COLOR_WHITE,
                             FONT_ALIGN_LEFT, name);
        } else {
            font_draw(DIFF_TEXT_X, y + 4, 22, COLOR_SOFT, FONT_ALIGN_LEFT,
                      name);
        }
        if (chart && chart->meter > 0) {
            snprintf(meter, sizeof(meter), "Lv %d", chart->meter);
            if (is_selected) {
                draw_text_shadow(DIFF_BOX_X + DIFF_BOX_W - 18, y + 6, 19,
                                 COLOR_CYAN, FONT_ALIGN_RIGHT, meter);
            } else {
                font_draw(DIFF_BOX_X + DIFF_BOX_W - 18, y + 6, 19, COLOR_DIM,
                          FONT_ALIGN_RIGHT, meter);
            }
        }
    }
    draw_footer("UP/DOWN: MOVE   CROSS: PLAY   CIRCLE: BACK   SELECT: SETTINGS");
}

static u32 mix_color(u32 from, u32 to, int amount)
{
    int fr = (int)(from & 0xFF);
    int fg = (int)((from >> 8) & 0xFF);
    int fb = (int)((from >> 16) & 0xFF);
    int tr = (int)(to & 0xFF);
    int tg = (int)((to >> 8) & 0xFF);
    int tb = (int)((to >> 16) & 0xFF);

    if (amount < 0) {
        amount = 0;
    }
    if (amount > 256) {
        amount = 256;
    }
    return RENDER_RGB(fr + (tr - fr) * amount / 256,
                      fg + (tg - fg) * amount / 256,
                      fb + (tb - fb) * amount / 256);
}

static u32 scale_color(u32 color, int scale)
{
    int r;
    int g;
    int b;

    if (scale < 0) {
        scale = 0;
    }
    if (scale > 256) {
        scale = 256;
    }
    r = (int)(color & 0xFF) * scale / 256;
    g = (int)((color >> 8) & 0xFF) * scale / 256;
    b = (int)((color >> 16) & 0xFF) * scale / 256;
    return RENDER_RGB(r, g, b);
}

static u32 hold_life_color(u32 color, float life)
{
    int scale;

    if (life <= 0.0f) {
        return scale_color(color, 64);
    }
    if (life >= 1.0f) {
        return scale_color(color, 256);
    }
    scale = 64 + (int)(life * 192.0f + 0.5f);
    return scale_color(color, scale);
}

static void draw_solid_clipped(float x1, float y1, float x2, float y2,
                               float clip_top, float clip_bottom, u32 color)
{
    if (x2 <= x1) {
        return;
    }
    if (y1 < clip_top) {
        y1 = clip_top;
    }
    if (y2 > clip_bottom) {
        y2 = clip_bottom;
    }
    if (y2 <= y1) {
        return;
    }
    draw_solid(x1, y1, x2, y2, color);
}

static void draw_roll_chevrons(float center_x, float top, float bottom,
                               u32 band_color)
{
    float clip_top = top > (float)PLAYFIELD_TOP ? top : (float)PLAYFIELD_TOP;
    float clip_bottom =
        bottom < (float)PLAYFIELD_BOTTOM ? bottom : (float)PLAYFIELD_BOTTOM;
    float max_y = clip_bottom - 9.0f;
    float y = bottom - 10.0f;

    if (max_y < clip_top || bottom - top < 10.0f) {
        return;
    }
    if (y > max_y) {
        int steps = (int)((y - max_y) / 20.0f);

        y -= (float)steps * 20.0f;
        if (y > max_y) {
            y -= 20.0f;
        }
    }
    for (; y >= clip_top; y -= 20.0f) {
        draw_solid_clipped(center_x - 15.0f, y, center_x - 9.0f, y + 2.0f,
                           clip_top, clip_bottom, band_color);
        draw_solid_clipped(center_x + 9.0f, y, center_x + 15.0f, y + 2.0f,
                           clip_top, clip_bottom, band_color);
        draw_solid_clipped(center_x - 11.0f, y + 3.0f, center_x - 5.0f,
                           y + 5.0f, clip_top, clip_bottom, band_color);
        draw_solid_clipped(center_x + 5.0f, y + 3.0f, center_x + 11.0f,
                           y + 5.0f, clip_top, clip_bottom, band_color);
        draw_solid_clipped(center_x - 5.0f, y + 6.0f, center_x + 5.0f,
                           y + 8.0f, clip_top, clip_bottom, band_color);
    }
}

static void draw_sustain_body(float center_x, float top, float bottom,
                              float brightness, uint8_t kind)
{
    static const float cap_widths[3] = { 34.0f, 24.0f, 14.0f };
    int is_roll = kind == NOTE_KIND_ROLL;
    u32 edge = hold_life_color(is_roll ? ROLL_BODY_EDGE : HOLD_BODY_EDGE,
                               brightness);
    u32 fill = hold_life_color(is_roll ? ROLL_BODY_FILL : HOLD_BODY_FILL,
                               brightness);
    u32 highlight =
        hold_life_color(is_roll ? ROLL_BODY_HIGHLIGHT : HOLD_BODY_HIGHLIGHT,
                        brightness);
    u32 band = hold_life_color(ROLL_BODY_BAND, brightness);
    float left = center_x - HOLD_BODY_WIDTH * 0.5f;
    float right = center_x + HOLD_BODY_WIDTH * 0.5f;
    float cap_height;
    float body_bottom;

    if (bottom <= top) {
        return;
    }
    cap_height = HOLD_CAP_HEIGHT;
    if (cap_height > bottom - top) {
        cap_height = bottom - top;
    }
    body_bottom = bottom - cap_height;
    if (body_bottom > top) {
        draw_solid_clipped(left, top, right, body_bottom, (float)PLAYFIELD_TOP,
                           (float)PLAYFIELD_BOTTOM, edge);
        draw_solid_clipped(left + HOLD_BODY_EDGE_WIDTH, top,
                           right - HOLD_BODY_EDGE_WIDTH, body_bottom,
                           (float)PLAYFIELD_TOP, (float)PLAYFIELD_BOTTOM, fill);
        draw_solid_clipped(left + HOLD_BODY_EDGE_WIDTH +
                               HOLD_BODY_HIGHLIGHT_WIDTH,
                           top,
                           left + HOLD_BODY_EDGE_WIDTH +
                               HOLD_BODY_HIGHLIGHT_WIDTH * 2.0f,
                           body_bottom, (float)PLAYFIELD_TOP,
                           (float)PLAYFIELD_BOTTOM, highlight);
        if (is_roll) {
            draw_roll_chevrons(center_x, top, body_bottom, band);
        }
    }
    for (int i = 0; i < 3; i++) {
        float y0 = bottom - cap_height +
                   cap_height * (float)i / 3.0f;
        float y1 = bottom - cap_height +
                   cap_height * (float)(i + 1) / 3.0f;
        float half = cap_widths[i] * 0.5f;

        draw_solid_clipped(center_x - half, y0, center_x + half, y1,
                           (float)PLAYFIELD_TOP, (float)PLAYFIELD_BOTTOM, edge);
        draw_solid_clipped(center_x - half + HOLD_BODY_EDGE_WIDTH, y0,
                           center_x + half - HOLD_BODY_EDGE_WIDTH, y1,
                           (float)PLAYFIELD_TOP, (float)PLAYFIELD_BOTTOM, fill);
    }
}

static void draw_mine_marker(float center_x, float center_y)
{
    float clip_top = (float)PLAYFIELD_TOP;
    float clip_bottom = (float)PLAYFIELD_BOTTOM;

    /* Four spikes plus a stepped diamond core. */
    draw_solid_clipped(center_x - 3.0f, center_y - 18.0f, center_x + 3.0f,
                       center_y - 9.0f, clip_top, clip_bottom,
                       MINE_MARKER_EDGE);
    draw_solid_clipped(center_x - 3.0f, center_y + 9.0f, center_x + 3.0f,
                       center_y + 18.0f, clip_top, clip_bottom,
                       MINE_MARKER_EDGE);
    draw_solid_clipped(center_x - 18.0f, center_y - 3.0f, center_x - 9.0f,
                       center_y + 3.0f, clip_top, clip_bottom,
                       MINE_MARKER_EDGE);
    draw_solid_clipped(center_x + 9.0f, center_y - 3.0f, center_x + 18.0f,
                       center_y + 3.0f, clip_top, clip_bottom,
                       MINE_MARKER_EDGE);

    draw_solid_clipped(center_x - 6.0f, center_y - 16.0f, center_x + 6.0f,
                       center_y - 10.0f, clip_top, clip_bottom,
                       MINE_MARKER_EDGE);
    draw_solid_clipped(center_x - 12.0f, center_y - 10.0f, center_x + 12.0f,
                       center_y - 5.0f, clip_top, clip_bottom,
                       MINE_MARKER_EDGE);
    draw_solid_clipped(center_x - 16.0f, center_y - 5.0f, center_x + 16.0f,
                       center_y + 5.0f, clip_top, clip_bottom,
                       MINE_MARKER_EDGE);
    draw_solid_clipped(center_x - 12.0f, center_y + 5.0f, center_x + 12.0f,
                       center_y + 10.0f, clip_top, clip_bottom,
                       MINE_MARKER_EDGE);
    draw_solid_clipped(center_x - 6.0f, center_y + 10.0f, center_x + 6.0f,
                       center_y + 16.0f, clip_top, clip_bottom,
                       MINE_MARKER_EDGE);

    draw_solid_clipped(center_x - 5.0f, center_y - 13.0f, center_x + 5.0f,
                       center_y - 8.0f, clip_top, clip_bottom,
                       MINE_MARKER_FILL);
    draw_solid_clipped(center_x - 10.0f, center_y - 8.0f, center_x + 10.0f,
                       center_y - 4.0f, clip_top, clip_bottom,
                       MINE_MARKER_FILL);
    draw_solid_clipped(center_x - 13.0f, center_y - 4.0f, center_x + 13.0f,
                       center_y + 4.0f, clip_top, clip_bottom,
                       MINE_MARKER_FILL);
    draw_solid_clipped(center_x - 9.0f, center_y + 4.0f, center_x + 9.0f,
                       center_y + 9.0f, clip_top, clip_bottom,
                       MINE_MARKER_FILL);
    draw_solid_clipped(center_x - 4.0f, center_y + 9.0f, center_x + 4.0f,
                       center_y + 13.0f, clip_top, clip_bottom,
                       MINE_MARKER_FILL);

    draw_solid_clipped(center_x - 6.0f, center_y - 5.0f, center_x + 1.0f,
                       center_y - 2.0f, clip_top, clip_bottom,
                       MINE_MARKER_HIGHLIGHT);
    draw_solid_clipped(center_x - 9.0f, center_y - 2.0f, center_x - 2.0f,
                       center_y + 1.0f, clip_top, clip_bottom,
                       MINE_MARKER_HIGHLIGHT);
}

static void draw_lift_marker(float arrow_x, float arrow_y)
{
    float center_x = arrow_x + (float)ARROW_SIZE * 0.5f;

    for (int i = 0; i < 2; i++) {
        float base_y = arrow_y - 4.0f - (float)i * 8.0f;

        draw_solid_clipped(center_x - 18.0f, base_y, center_x - 6.0f,
                           base_y + 3.0f, (float)PLAYFIELD_TOP,
                           (float)PLAYFIELD_BOTTOM, LIFT_MARKER_DARK);
        draw_solid_clipped(center_x + 6.0f, base_y, center_x + 18.0f,
                           base_y + 3.0f, (float)PLAYFIELD_TOP,
                           (float)PLAYFIELD_BOTTOM, LIFT_MARKER_DARK);
        draw_solid_clipped(center_x - 6.0f, base_y - 3.0f, center_x + 6.0f,
                           base_y, (float)PLAYFIELD_TOP,
                           (float)PLAYFIELD_BOTTOM, LIFT_MARKER_LIGHT);
    }
}

static void draw_mine_labels(const float *mine_flash, float now)
{
    if (!mine_flash) {
        return;
    }
    for (int lane = 0; lane < SIM_LANES; lane++) {
        int x;

        if (!(now - mine_flash[lane] <= HOLD_JUDGEMENT_FLASH_SEC)) {
            continue;
        }
        x = LANE_FIRST_X + ARROW_INSET + lane * LANE_WIDTH + ARROW_SIZE / 2;
        draw_text_outline(x, RECEPTOR_Y + ARROW_SIZE + 8, 15, JUDGE_MISS_COLOR,
                          FONT_ALIGN_CENTER, "MINE");
    }
}

static void draw_hold_labels(const uint8_t *hold_outcome,
                             const float *hold_flash, float now)
{
    int lane;

    if (!hold_outcome || !hold_flash) {
        return;
    }
    for (lane = 0; lane < SIM_LANES; lane++) {
        const char *label = NULL;
        u32 color = COLOR_WHITE;
        int x;

        if (!(now - hold_flash[lane] <= HOLD_JUDGEMENT_FLASH_SEC)) {
            continue;
        }
        switch (hold_outcome[lane]) {
        case HOLD_OUTCOME_HELD:
            label = "HELD";
            color = RENDER_RGB(90, 255, 170);
            break;
        case HOLD_OUTCOME_LETGO:
            label = "LET GO";
            color = RENDER_RGB(255, 190, 60);
            break;
        case HOLD_OUTCOME_MISSED:
            label = "MISSED";
            color = JUDGE_MISS_COLOR;
            break;
        default:
            break;
        }
        if (!label) {
            continue;
        }
        x = LANE_FIRST_X + ARROW_INSET + lane * LANE_WIDTH + ARROW_SIZE / 2;
        draw_text_outline(x, RECEPTOR_Y + ARROW_SIZE + 8, 15, color,
                          FONT_ALIGN_CENTER, label);
    }
}

static u32 gauge_color(float position)
{
    if (position < 0.0f) {
        position = 0.0f;
    }
    if (position > 1.0f) {
        position = 1.0f;
    }
    if (position <= 0.5f) {
        return mix_color(COLOR_GAUGE_RED, COLOR_GAUGE_YELLOW,
                         (int)(position * 2.0f * 256.0f + 0.5f));
    }
    return mix_color(COLOR_GAUGE_YELLOW, COLOR_GAUGE_GREEN,
                     (int)((position - 0.5f) * 2.0f * 256.0f + 0.5f));
}

static void draw_gauge(float gauge)
{
    int filled;
    int i;

    if (gauge < 0.0f) {
        gauge = 0.0f;
    }
    if (gauge > 1.0f) {
        gauge = 1.0f;
    }
    filled = (int)(gauge * (float)GAUGE_SLOT_COUNT + 0.5f);
    if (filled > GAUGE_SLOT_COUNT) {
        filled = GAUGE_SLOT_COUNT;
    }
    for (i = 0; i < filled; i++) {
        int x0 = g_gauge_slots[i][0];
        int x1 = g_gauge_slots[i][1] + 1;
        float position = (float)i / (float)(GAUGE_SLOT_COUNT - 1);
        u32 color = gauge_color(position);

        draw_solid((float)x0, 47.0f, (float)x1, 58.0f, color);
        draw_solid((float)x0, 47.0f, (float)x1, 49.0f,
                   mix_color(color, COLOR_WHITE, 110));
    }
}

void render_gameplay(const char *title, const Chart *chart, const Gameplay *play,
                     float now, float countdown, uint32_t held,
                     const float *lane_flash, const uint8_t *hold_outcome,
                     const float *hold_flash, const float *mine_flash)
{
    char title_buf[64];
    char score_buf[24];
    char combo_buf[24];
    char countdown_buf[16];
    float timeline = countdown > 0.0f ? -countdown : now;
    float receptor_center_y = (float)RECEPTOR_Y + (float)ARROW_SIZE * 0.5f;
    int lane;
    int index;

    draw_background(BG_STAGE);
    draw_gauge(play ? (float)play->gauge / (float)GAMEPLAY_GAUGE_MAX : 0.0f);

    /* HUD labels and dynamic text. */
    font_draw(RENDER_WIDTH / 2, 3, 18, RENDER_RGB(22, 20, 32),
              FONT_ALIGN_CENTER, "STAGE");
    draw_text_shadow(RENDER_WIDTH / 2, 27, 25, COLOR_CYAN, FONT_ALIGN_CENTER,
                     "1st");

    fit_text(title_buf, sizeof(title_buf), title ? title : "", 27, 228);
    draw_text_outline(26, 3, 27, COLOR_WHITE, FONT_ALIGN_LEFT, title_buf);

    snprintf(score_buf, sizeof(score_buf), "%09d", play ? play->score : 0);
    draw_text_outline(RENDER_WIDTH - 12, 3, 27, COLOR_YELLOW, FONT_ALIGN_RIGHT,
                      score_buf);
    draw_text_outline(RENDER_WIDTH - 12 - font_text_width(score_buf, 27) - 12,
                      7, 21, COLOR_WHITE, FONT_ALIGN_RIGHT, "SCORE");

    /* Sustained bodies stay behind the note heads and receptors. */
    if (chart) {
        for (index = 0; index < chart->note_count; index++) {
            const Note *note = &chart->notes[index];
            float center_x;
            float head_y;
            float tail_y;
            float brightness;

            if ((note->kind != NOTE_KIND_HOLD &&
                 note->kind != NOTE_KIND_ROLL) ||
                note->lane >= SIM_LANES) {
                continue;
            }
            center_x = (float)LANE_FIRST_X + ARROW_INSET +
                       (float)note->lane * LANE_WIDTH +
                       (float)ARROW_SIZE * 0.5f;
            head_y = receptor_center_y +
                     (note->time - timeline) * SCROLL_SPEED;
            tail_y = receptor_center_y +
                     (note->end_time - timeline) * SCROLL_SPEED;
            switch (note->hold_state) {
            case HOLD_IDLE:
                draw_sustain_body(center_x, head_y, tail_y, 1.0f, note->kind);
                break;
            case HOLD_ACTIVE:
                draw_sustain_body(center_x, receptor_center_y, tail_y,
                                  note->life, note->kind);
                break;
            case HOLD_PENDING_MISS:
            case HOLD_LETGO:
            case HOLD_MISSED:
                brightness = note->life;
                draw_sustain_body(center_x, head_y, tail_y, brightness,
                                  note->kind);
                break;
            case HOLD_HELD:
            default:
                break;
            }
        }
    }

    /* Receptors: grey base, held overlay and white hit flash. */
    for (lane = 0; lane < SIM_LANES; lane++) {
        int x = LANE_FIRST_X + ARROW_INSET + lane * LANE_WIDTH;
        float center_x = (float)x + (float)ARROW_SIZE * 0.5f;

        draw_texture(&g_arrow_tex[lane], (float)x, (float)RECEPTOR_Y,
                     (float)ARROW_SIZE, (float)ARROW_SIZE, tex_full_color());
        if ((held & g_lane_bits[lane]) != 0) {
            draw_texture(&g_arrow_tex[ARROW_FLASH_FIRST + lane], (float)x,
                         (float)RECEPTOR_Y, (float)ARROW_SIZE,
                         (float)ARROW_SIZE, white_alpha_color(0x20));
        }
        if (lane_flash) {
            float elapsed = now - lane_flash[lane];

            if (elapsed >= 0.0f && elapsed <= RECEPTOR_FLASH_SEC) {
                float t = elapsed / RECEPTOR_FLASH_SEC;
                float size = (float)ARROW_SIZE * (1.0f + 0.25f * t);
                int alpha = (int)((1.0f - t) * 128.0f + 0.5f);

                if (alpha > 0) {
                    draw_texture(
                        &g_arrow_tex[ARROW_FLASH_FIRST + lane],
                        center_x - size * 0.5f,
                        receptor_center_y - size * 0.5f, size, size,
                        white_alpha_color(alpha));
                }
            }
        }
    }

    /* Scrolling notes, clipped below the HUD and above the footer. */
    if (chart) {
        for (index = 0; index < chart->note_count; index++) {
            const Note *note = &chart->notes[index];
            float y;
            int x;

            if (note->state != NOTE_UNJUDGED || note->lane >= SIM_LANES) {
                continue;
            }
            y = (float)RECEPTOR_Y + (note->time - timeline) * SCROLL_SPEED;
            x = LANE_FIRST_X + ARROW_INSET + (int)note->lane * LANE_WIDTH;
            if (note->kind == NOTE_KIND_MINE) {
                draw_mine_marker((float)x + (float)ARROW_SIZE * 0.5f,
                                 y + (float)ARROW_SIZE * 0.5f);
                continue;
            }
            if (note->kind != NOTE_KIND_TAP &&
                note->kind != NOTE_KIND_HOLD &&
                note->kind != NOTE_KIND_ROLL &&
                note->kind != NOTE_KIND_LIFT &&
                note->kind != NOTE_KIND_FAKE) {
                continue;
            }
            if (note->kind == NOTE_KIND_FAKE) {
                if (note->time < timeline) {
                    continue;
                }
                draw_texture_clipped(
                    &g_arrow_tex[note_arrow_index(note->lane,
                                                  note->note_type)],
                    (float)x, y, (float)ARROW_SIZE, (float)PLAYFIELD_TOP,
                    (float)PLAYFIELD_BOTTOM, fake_note_color());
                continue;
            }
            draw_texture_clipped(
                &g_arrow_tex[note_arrow_index(note->lane, note->note_type)],
                (float)x, y, (float)ARROW_SIZE, (float)PLAYFIELD_TOP,
                (float)PLAYFIELD_BOTTOM, tex_full_color());
            if (note->kind == NOTE_KIND_LIFT) {
                draw_lift_marker((float)x, y);
            }
        }
    }

    draw_hold_labels(hold_outcome, hold_flash, now);
    draw_mine_labels(mine_flash, now);

    if (play && play->combo > 0) {
        snprintf(combo_buf, sizeof(combo_buf), "%d COMBO", play->combo);
        draw_text_outline(RENDER_WIDTH / 2, COMBO_Y, 36, COLOR_YELLOW,
                          FONT_ALIGN_CENTER, combo_buf);
    }
    if (play && play->last_judgement >= 0 &&
        play->last_judgement < JUDGE_COUNT &&
        now - play->last_judgement_time <= JUDGEMENT_FLASH_SEC) {
        const char *name = judgement_name(play->last_judgement);

        if (name) {
            draw_text_outline(RENDER_WIDTH / 2, JUDGEMENT_Y, 35,
                              g_judgement_colors[play->last_judgement],
                              FONT_ALIGN_CENTER, name);
        }
    }

    if (countdown > 0.0f) {
        int value = (int)countdown;

        if ((float)value < countdown) {
            value++;
        }
        if (value < 1) {
            value = 1;
        }
        snprintf(countdown_buf, sizeof(countdown_buf), "%d", value);
        draw_text_shadow(RENDER_WIDTH / 2, 126, 22, COLOR_CYAN,
                         FONT_ALIGN_CENTER, "GET READY");
        draw_text_outline(RENDER_WIDTH / 2, 154, 64, COLOR_YELLOW,
                          FONT_ALIGN_CENTER, countdown_buf);
    }

    draw_footer("ARROWS: HIT   SELECT: SETTINGS   START: PAUSE");
}

void render_pause_menu(int selected)
{
    static const char *const options[] = {
        "RESUME", "RESTART", "EXIT TO MENU"
    };
    const int panel_x = 150;
    const int panel_y = 100;
    const int panel_w = 340;
    const int panel_h = 224;
    int index;

    /* Darken the frozen gameplay frame without hiding it. */
    draw_solid(0.0f, 0.0f, (float)RENDER_WIDTH, (float)RENDER_HEIGHT,
               RENDER_RGBA(4, 2, 16, 0x58));
    draw_solid((float)panel_x, (float)panel_y, (float)(panel_x + panel_w),
               (float)(panel_y + panel_h), RENDER_RGBA(12, 8, 34, 0x70));
    draw_solid((float)panel_x, (float)panel_y, (float)(panel_x + panel_w),
               (float)(panel_y + 2), COLOR_PLAQUE_EDGE);
    draw_solid((float)panel_x, (float)(panel_y + panel_h - 2),
               (float)(panel_x + panel_w), (float)(panel_y + panel_h),
               COLOR_PLAQUE_EDGE);
    draw_solid((float)panel_x, (float)panel_y, (float)(panel_x + 2),
               (float)(panel_y + panel_h), COLOR_PLAQUE_EDGE);
    draw_solid((float)(panel_x + panel_w - 2), (float)panel_y,
               (float)(panel_x + panel_w), (float)(panel_y + panel_h),
               COLOR_PLAQUE_EDGE);
    draw_text_outline(RENDER_WIDTH / 2, panel_y + 14, 28, COLOR_YELLOW,
                      FONT_ALIGN_CENTER, "PAUSED");
    for (index = 0; index < 3; index++) {
        int y = panel_y + 66 + index * 46;

        draw_row_box(panel_x + 30, y, panel_w - 60, 38, index == selected);
        if (index == selected) {
            draw_text_shadow(RENDER_WIDTH / 2, y + 6, 22, COLOR_WHITE,
                             FONT_ALIGN_CENTER, options[index]);
        } else {
            font_draw(RENDER_WIDTH / 2, y + 6, 22, COLOR_SOFT,
                      FONT_ALIGN_CENTER, options[index]);
        }
    }
    draw_footer("UP/DOWN: MOVE   CROSS: OK   CIRCLE: RESUME   SELECT: SETTINGS");
}

void render_results(const char *title, const Chart *chart, const Gameplay *play)
{
    char song_title[80];
    char line[64];
    char info[48];
    int y = RESULTS_LINES_Y;
    int index;

    draw_background(BG_MENU);
    draw_title_plaque("RESULTS", 26, COLOR_YELLOW);

    fit_text(song_title, sizeof(song_title), title ? title : "", 22, 560);
    draw_text_shadow(RENDER_WIDTH / 2, 141, 22, COLOR_WHITE,
                     FONT_ALIGN_CENTER, song_title);

    if (chart) {
        const char *name = chart->difficulty[0] != '\0'
                               ? chart->difficulty
                               : "Normal";
        if (chart->meter > 0) {
            snprintf(info, sizeof(info), "%s   Lv %d", name, chart->meter);
        } else {
            snprintf(info, sizeof(info), "%s", name);
        }
        draw_text_shadow(RENDER_WIDTH / 2, 166, 15, COLOR_CYAN,
                         FONT_ALIGN_CENTER, info);
    }

    snprintf(line, sizeof(line), "%09d", play ? play->score : 0);
    draw_text_outline(RENDER_WIDTH / 2, RESULTS_SCORE_Y, 38, COLOR_YELLOW,
                      FONT_ALIGN_CENTER, line);
    snprintf(line, sizeof(line), "MAX COMBO   %d",
             play ? play->max_combo : 0);
    draw_text_shadow(RENDER_WIDTH / 2, RESULTS_COMBO_Y, 20, COLOR_WHITE,
                     FONT_ALIGN_CENTER, line);

    for (index = 0; index < JUDGE_COUNT; index++) {
        const char *name = judgement_name(index);

        snprintf(line, sizeof(line), "%s: %d", name ? name : "",
                 play ? play->counts[index] : 0);
        draw_text_shadow(RENDER_WIDTH / 2, y, 15, g_judgement_colors[index],
                         FONT_ALIGN_CENTER, line);
        y += RESULTS_LINE_STEP;
    }
    snprintf(line, sizeof(line), "Held: %d/%d  Lifts: %d/%d  Fakes: %d",
             play ? play->sustained_held : 0,
             play ? play->sustained_total : 0,
             play ? play->lifts_hit : 0,
             play ? play->lifts_total : 0,
             play ? play->fakes_total : 0);
    draw_text_shadow(RENDER_WIDTH / 2, RESULTS_STATS_Y, 15, COLOR_SOFT,
                     FONT_ALIGN_CENTER, line);
    snprintf(line, sizeof(line), "Mines: %d hit  %d avoided",
             play ? play->mines_hit : 0,
             play ? play->mines_avoided : 0);
    draw_text_shadow(RENDER_WIDTH / 2, RESULTS_MINES_Y, 15, COLOR_SOFT,
                     FONT_ALIGN_CENTER, line);
    if (play && play->notes_total > 0 && play->full_combo) {
        draw_text_shadow(RENDER_WIDTH / 2, RESULTS_FULL_COMBO_Y, 15,
                         COLOR_YELLOW, FONT_ALIGN_CENTER, "FULL COMBO");
    }
    draw_footer("CROSS: CONTINUE   SELECT: SETTINGS");
}

void render_settings_menu(int selected)
{
    const int panel_x = 90;
    const int panel_w = 460;
    const int visible_rows = 5;
    const int row_height = 42;
    int count = settings_count();
    int visible = count < visible_rows ? count : visible_rows;
    int first = 0;
    int panel_h = 52 + visible * row_height + 18;
    int panel_y = (RENDER_HEIGHT - panel_h) / 2;
    int row;

    draw_solid(0.0f, 0.0f, (float)RENDER_WIDTH, (float)RENDER_HEIGHT,
               RENDER_RGBA(4, 2, 16, 0x58));
    draw_solid((float)panel_x, (float)panel_y, (float)(panel_x + panel_w),
               (float)(panel_y + panel_h), RENDER_RGBA(12, 8, 34, 0x70));
    draw_solid((float)panel_x, (float)panel_y, (float)(panel_x + panel_w),
               (float)(panel_y + 2), COLOR_PLAQUE_EDGE);
    draw_solid((float)panel_x, (float)(panel_y + panel_h - 2),
               (float)(panel_x + panel_w), (float)(panel_y + panel_h),
               COLOR_PLAQUE_EDGE);
    draw_solid((float)panel_x, (float)panel_y, (float)(panel_x + 2),
               (float)(panel_y + panel_h), COLOR_PLAQUE_EDGE);
    draw_solid((float)(panel_x + panel_w - 2), (float)panel_y,
               (float)(panel_x + panel_w), (float)(panel_y + panel_h),
               COLOR_PLAQUE_EDGE);
    draw_text_outline(RENDER_WIDTH / 2, panel_y + 10, 26, COLOR_YELLOW,
                      FONT_ALIGN_CENTER, "SETTINGS");

    if (count > visible_rows) {
        first = selected - (visible_rows - 1);
        if (first < 0) {
            first = 0;
        }
        if (first > count - visible_rows) {
            first = count - visible_rows;
        }
    }
    for (row = 0; row < visible; row++) {
        int index = first + row;
        int box_x = panel_x + 24;
        int box_w = panel_w - 48;
        int box_h = 34;
        int y = panel_y + 52 + row * row_height;
        int is_selected = index == selected;
        char value_buf[24];

        draw_row_box(box_x, y, box_w, box_h, is_selected);
        snprintf(value_buf, sizeof(value_buf), "%d %s",
                 settings_value(index), settings_unit(index));
        if (is_selected) {
            draw_text_shadow(box_x + 16, y + 3, 20, COLOR_WHITE,
                             FONT_ALIGN_LEFT, settings_label(index));
            draw_text_shadow(box_x + box_w - 16, y + 4, 19, COLOR_CYAN,
                             FONT_ALIGN_RIGHT, value_buf);
        } else {
            font_draw(box_x + 16, y + 3, 20, COLOR_SOFT, FONT_ALIGN_LEFT,
                      settings_label(index));
            font_draw(box_x + box_w - 16, y + 4, 19, COLOR_DIM,
                      FONT_ALIGN_RIGHT, value_buf);
        }
    }
    draw_footer("UP/DOWN: MOVE   LEFT/RIGHT: CHANGE   SELECT/CIRCLE: CLOSE");
}

void render_failure(const char *title, const Chart *chart, const Gameplay *play)
{
    char song_title[80];
    char line[48];
    char info[48];

    draw_background(BG_MENU);
    draw_title_plaque("FAILED", 28, JUDGE_MISS_COLOR);

    fit_text(song_title, sizeof(song_title), title ? title : "", 22, 560);
    draw_text_shadow(RENDER_WIDTH / 2, 141, 22, COLOR_WHITE,
                     FONT_ALIGN_CENTER, song_title);

    if (chart) {
        const char *name = chart->difficulty[0] != '\0'
                               ? chart->difficulty
                               : "Normal";
        if (chart->meter > 0) {
            snprintf(info, sizeof(info), "%s   Lv %d", name, chart->meter);
        } else {
            snprintf(info, sizeof(info), "%s", name);
        }
        draw_text_shadow(RENDER_WIDTH / 2, 166, 15, COLOR_CYAN,
                         FONT_ALIGN_CENTER, info);
    }

    draw_text_shadow(RENDER_WIDTH / 2, 208, 18, COLOR_SOFT,
                     FONT_ALIGN_CENTER, "SCORE");
    snprintf(line, sizeof(line), "%09d", play ? play->score : 0);
    draw_text_outline(RENDER_WIDTH / 2, 236, 38, COLOR_YELLOW,
                      FONT_ALIGN_CENTER, line);
    draw_text_shadow(RENDER_WIDTH / 2, 300, 18, JUDGE_MISS_COLOR,
                     FONT_ALIGN_CENTER, "DANCE GAUGE EMPTY");
    draw_footer("CROSS: CONTINUE   SELECT: SETTINGS");
}

static void draw_wrapped_centered(int start_y, int size, u32 color,
                                  int max_width, const char *text)
{
    char line[128];
    line[0] = '\0';
    int y = start_y;

    if (!text) {
        return;
    }
    for (;;) {
        const char *p = text;
        int line_len = 0;

        while (*p == ' ' || *p == '\n') {
            if (*p == '\n' && line_len == 0) {
                y += font_line_height(size) + 2;
            }
            p++;
        }
        if (*p == '\0') {
            break;
        }
        while (*p != '\0' && *p != '\n') {
            int word_len = 0;
            char candidate[128];

            while (*p != '\0' && *p != ' ' && *p != '\n') {
                if (word_len < (int)sizeof(candidate) - 2) {
                    candidate[word_len++] = *p;
                }
                p++;
            }
            candidate[word_len] = '\0';
            if (line_len == 0) {
                memcpy(line, candidate, (size_t)word_len + 1);
                line_len = word_len;
            } else if (font_text_width(line, size) + 5 +
                           font_text_width(candidate, size) <= max_width) {
                line[line_len++] = ' ';
                memcpy(line + line_len, candidate, (size_t)word_len + 1);
                line_len += word_len;
            } else {
                draw_text_shadow(RENDER_WIDTH / 2, y, size, color,
                                 FONT_ALIGN_CENTER, line);
                y += font_line_height(size) + 3;
                memcpy(line, candidate, (size_t)word_len + 1);
                line_len = word_len;
            }
            while (*p == ' ') {
                p++;
            }
            if (*p == '\n') {
                break;
            }
        }
        if (*p == '\n') {
            p++;
        }
        if (line_len > 0) {
            draw_text_shadow(RENDER_WIDTH / 2, y, size, color,
                             FONT_ALIGN_CENTER, line);
            y += font_line_height(size) + 3;
        }
        text = p;
    }
}

void render_message(const char *title, const char *detail, int show_continue)
{
    draw_background(BG_MENU);
    draw_title_plaque(title ? title : "", 25, COLOR_YELLOW);
    draw_wrapped_centered(178, 20, COLOR_WHITE, 520, detail ? detail : "");
    if (show_continue) {
        draw_footer("CROSS / CIRCLE: CONTINUE   SELECT: SETTINGS");
    } else {
        draw_footer("SELECT: SETTINGS");
    }
}
