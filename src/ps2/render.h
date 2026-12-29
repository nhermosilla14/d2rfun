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
void render_begin(void);
void render_end(void);

/* Draws formatted text with the 8x8 bitmap font. Scale is a pixel multiplier
 * (2 or 3 for normal text); newlines advance to the next line at x. */
void render_text(int x, int y, int scale, u32 color, const char *format, ...);

/* Song list: header, up to 8 visible rows around the selection, hints. */
void render_song_list(int count, int selected);

/* Difficulty list for the chosen song: title, song name, difficulty/meter rows. */
void render_difficulty(const char *title, const Chart *charts, int count,
                       int selected);

/* Gameplay: lanes, receptors, scrolling notes, HUD, judgement flash. */
void render_gameplay(const char *title, const Chart *chart, const Gameplay *play,
                     float now, uint32_t held, const float *lane_flash);

/* Results: score, max combo and judgement counts for the finished song. */
void render_results(const char *title, const Gameplay *play);

/* Centered message screen with a warn title and wrapped detail text. */
void render_message(const char *title, const char *detail);

#endif
