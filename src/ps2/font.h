#ifndef D2R_FONT_H
#define D2R_FONT_H

#include <gsKit.h>

#define FONT_ALIGN_LEFT 0
#define FONT_ALIGN_CENTER 1
#define FONT_ALIGN_RIGHT 2

/* Uploads the packed T8 font atlas into VRAM. Call once after gsKit init. */
void font_init(GSGLOBAL *gs);
GSTEXTURE *font_texture(void);

/* Pixel width and line height for text drawn at px_height (em height). */
int font_text_width(const char *text, int px_height);
int font_line_height(int px_height);

/* Draws text with the baseline metrics of the atlas. y is the top of the
 * line box (not the cap top); x is the left/center/right anchor by align.
 * color uses the GS RGBA layout with alpha 0..0x80 (0x80 opaque). */
void font_draw(int x, int y, int px_height, u32 color, int align,
               const char *text);

#endif
