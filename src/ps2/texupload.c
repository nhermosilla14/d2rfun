#include <kernel.h>
#include <stddef.h>
#include <tamtypes.h>

#include <dmaKit.h>
#include <gsKit.h>

#include "ps2/texupload.h"

/* Max GIF image qwords per strip. */
#define UPLOAD_CHUNK_QWORDS 8192
#define UPLOAD_CHAIN_U64 1536

static u64 g_chain[UPLOAD_CHAIN_U64] __attribute__((aligned(64)));

static void setup_tbw(GSTEXTURE *tex)
{
    tex->TBW = (tex->Width + GS_VRAM_TBWALIGN - 1) & ~(GS_VRAM_TBWALIGN - 1);
    if (tex->TBW / 64 > 0) {
        tex->TBW /= 64;
    } else {
        tex->TBW = 1;
    }
}

static u64 *append_packed1(u64 *p, u64 value)
{
    *p++ = DMA_TAG(2, 0, DMA_CNT, 0, 0, 0);
    *p++ = 0;
    *p++ = GIF_TAG(1, 1, 0, 0, GSKIT_GIF_FLG_PACKED, 1);
    *p++ = GIF_AD;
    *p++ = 0;
    *p++ = value;
    return p;
}

static u64 *append_strip(u64 *p, GSTEXTURE *tex, const u8 *pixels, int dst_y,
                         int rows)
{
    int bpp = tex->PSM == GS_PSM_CT32 ? 4 : 2;
    int qwc = (int)tex->Width * rows * bpp / 16;

    /* Preamble: 4 GS registers (BITBLTBUF, TRXPOS, TRXREG, TRXDIR). */
    *p++ = DMA_TAG(5, 0, DMA_CNT, 0, 0, 0);
    *p++ = 0;
    *p++ = GIF_TAG(4, 0, 0, 0, GSKIT_GIF_FLG_PACKED, 1);
    *p++ = GIF_AD;
    *p++ = GS_SETREG_BITBLTBUF(0, 0, 0, tex->Vram / 256, tex->TBW, tex->PSM);
    *p++ = GS_BITBLTBUF;
    *p++ = GS_SETREG_TRXPOS(0, 0, 0, dst_y, 0);
    *p++ = GS_TRXPOS;
    *p++ = GS_SETREG_TRXREG((u32)tex->Width, (u32)rows);
    *p++ = GS_TRXREG;
    *p++ = GS_SETREG_TRXDIR(0);
    *p++ = GS_TRXDIR;

    /* Image data. */
    *p++ = DMA_TAG(1, 0, DMA_CNT, 0, 0, 0);
    *p++ = 0;
    *p++ = GIF_TAG(qwc, 0, 0, 0, GSKIT_GIF_FLG_IMAGE, 0);
    *p++ = 0;
    *p++ = DMA_TAG(qwc, 1, DMA_REF, 0, (u32)pixels, 0);
    *p++ = 0;
    return p;
}

void ps2_texture_upload_batch(GSTEXTURE *const *textures, int count)
{
    u64 *p = g_chain;
    int i;
    u32 chain_qwords;

    if (!textures || count <= 0) {
        return;
    }
    FlushCache(0);
    for (i = 0; i < count; i++) {
        GSTEXTURE *tex = textures[i];
        const u8 *pixels;
        int bytes_per_row;
        int rows_per_strip;
        int y = 0;

        if (!tex || !tex->Mem || tex->Width == 0 || tex->Height == 0) {
            continue;
        }
        setup_tbw(tex);
        pixels = (const u8 *)tex->Mem;
        bytes_per_row = (int)tex->Width * (tex->PSM == GS_PSM_CT32 ? 4 : 2);
        rows_per_strip = (UPLOAD_CHUNK_QWORDS * 16) / bytes_per_row;
        rows_per_strip &= ~7;
        if (rows_per_strip < 8) {
            rows_per_strip = 8;
        }
        while (y < (int)tex->Height) {
            int rows = rows_per_strip;

            if (y + rows > (int)tex->Height) {
                rows = (int)tex->Height - y;
            }
            p = append_strip(p, tex, pixels + (size_t)y * (size_t)bytes_per_row,
                             y, rows);
            y += rows;
        }
        p = append_packed1(p, GS_TEXFLUSH);
    }
    *p++ = DMA_TAG(0, 0, DMA_END, 0, 0, 0);
    *p++ = 0;
    chain_qwords = (u32)((p - g_chain) / 2) + 4;
    dmaKit_wait_fast();
    FlushCache(0);
    dmaKit_send_chain(DMA_CHANNEL_GIF, g_chain, chain_qwords);
    dmaKit_wait_fast();
}
