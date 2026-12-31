#ifndef D2R_RENDER_H
#define D2R_RENDER_H

#include <stdint.h>
#include <tamtypes.h>

#include "core/gameplay.h"

#define RENDER_WIDTH 640
#define RENDER_HEIGHT 448

/* Color as 0xAABBGGRR (matches the GS RGBAQ register layout). Alpha is the GS
 * 7-bit scale: 0x80 is fully opaque. 0xFF would over-blend (>1.0), making the
 * framebuffer clear oscillate and leaving ghost trails on real hardware. */
#define RENDER_RGB(r, g, b) \
    ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | ((u32)0x80 << 24))

void render_init(void);
void render_init_display(void);
void render_init_assets(void);
void render_splash_prepare(void);
void render_splash_screen(void);
void render_begin(void);
void render_end(void);

/* Draws formatted text with the embedded display font. Scale is a height
 * multiplier relative to the reference 8-pixel size (2 is 16 px tall); newlines
 * advance to the next line at x. Used for the test-mode indicator. */
void render_text(int x, int y, int scale, u32 color, const char *format, ...);

/* Pack browser: plaque, "All songs" + pack rows with song counts, footer hints. */
void render_pack_list(int selected);

/* Song list: pack plaque, up to 5 visible rows around the selection, footer
 * hints. */
void render_song_list(int count, int selected, const char *pack_title);

/* Difficulty list for the chosen song: plaque, song name, up to 5 visible
 * difficulty/meter rows, footer hints. */
void render_difficulty(const char *title, const Chart *charts, int count,
                       int selected);

/* Gameplay: HUD background, title/score/dance gauge, silver hold and amber
 * chevroned roll bodies, grey receptors with white hit flash and held
 * highlight, scrolling notes timing-colored by quantization (lifts with
 * cyan/green markers, mines as red spiky markers, fakes ghosted and hidden
 * once passed), held/let-go/missed and mine-hit feedback, combo, judgement
 * flash, footer hints and an optional pre-song countdown (countdown > 0 shows
 * 3/2/1 and scrolls notes at -countdown). hold_outcome/hold_flash/mine_flash
 * may be NULL. */
void render_gameplay(const char *title, const Chart *chart, const Gameplay *play,
                     float now, float countdown, uint32_t held,
                     const float *lane_flash, const uint8_t *hold_outcome,
                     const float *hold_flash, const float *mine_flash);

/* Translucent pause overlay with RESUME / RESTART / EXIT options. */
void render_pause_menu(int selected);

/* Translucent settings overlay with the ordered settings rows and current
 * values; Up/Down selects, Left/Right changes the value. */
void render_settings_menu(int selected);

/* Results: plaque, song info, 9-digit score, max combo, judgement counts,
 * Held/Lifts/Fakes and Mines stats lines, and FULL COMBO when the chart was
 * played without a Good/Boo/Miss or Let Go. Mine counters show hit/avoided. */
void render_results(const char *title, const Chart *chart, const Gameplay *play);

/* Failure screen shown when the dance gauge reaches zero: red plaque, song
 * info, 9-digit score and footer hint. */
void render_failure(const char *title, const Chart *chart, const Gameplay *play);

/* Centered message screen with a title plaque and wrapped detail text over the
 * menu background. show_continue draws the dismiss hint when songs can be
 * returned to. */
void render_message(const char *title, const char *detail, int show_continue);

#endif
