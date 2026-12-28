#ifndef D2R_RENDER_H
#define D2R_RENDER_H

#include <tamtypes.h>

#define RENDER_WIDTH 640
#define RENDER_HEIGHT 448

/* Color as 0xAABBGGRR (matches the GS RGBAQ register layout). */
#define RENDER_RGB(r, g, b) \
    ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | ((u32)0xFF << 24))

void render_init(void);
void render_begin(void);
void render_end(void);

/* Draws formatted text with the 8x8 bitmap font. Scale is a pixel multiplier
 * (2 or 3 for normal text); newlines advance to the next line at x. */
void render_text(int x, int y, int scale, u32 color, const char *format, ...);

/* Song list: header, up to 8 visible rows around the selection, hints. */
void render_song_list(int count, int selected);

/* Gameplay placeholder: title, four tinted lane receptors and footer. */
void render_gameplay(const char *title);

/* Centered message screen with a warn title and wrapped detail text. */
void render_message(const char *title, const char *detail);

#endif
