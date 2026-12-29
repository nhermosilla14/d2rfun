#ifndef D2R_TEXUPLOAD_H
#define D2R_TEXUPLOAD_H

#include <gsKit.h>

/* Uploads one or more CT32 (alpha) or CT16 (background) textures from
 * Texture->Mem into their already allocated Texture->Vram. All strips and all
 * textures are sent as a single GIF DMA chain so the GS never receives a second
 * host-to-local transfer while the previous one is still draining. */
void ps2_texture_upload_batch(GSTEXTURE *const *textures, int count);

#endif
