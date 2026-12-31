#!/usr/bin/env python3
"""Generate embedded UI assets for the PS2 build from the source artwork.

Requires Pillow (only needed when regenerating assets, not for `make`).
Outputs raw CT16/CT32 texture binaries under assets/generated/ and the
glyph/tile metrics header src/ps2/assets_meta.h.
"""

from collections import deque
from pathlib import Path
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

REPO = Path(__file__).resolve().parents[1]
SRC = REPO / "assets" / "source"
OUT = REPO / "assets" / "generated"
PREVIEW = REPO / "build" / "asset-previews"
META = REPO / "src" / "ps2" / "assets_meta.h"

WIDTH, HEIGHT = 640, 448
ARROW_SIZE = 64
# Backgrounds are split into power-of-two tiles so gsKit's TW/TH setup and
# texture sampling stay exact on the GS.
BG_TILES = (
    (0, 0, 512, 256),
    (512, 0, 128, 256),
    (0, 256, 512, 128),
    (512, 256, 128, 128),
    (0, 384, 512, 64),
    (512, 384, 128, 64),
)
FONT_PATH = REPO / "assets" / "fonts" / "Montserrat-BlackItalic.ttf"
FONT_REF_SIZE = 40
FONT_ATLAS_W = 512
SPLASH_CREDIT = "by @nhermosilla14"


def to_gs_alpha(a):
    return (a * 128 + 127) // 255


def image_to_gs_rgba(im):
    """Convert an RGBA PIL image to raw PS2 GS CT32 bytes (alpha 0..128)."""
    im = im.convert("RGBA")
    raw = im.tobytes()
    out = bytearray(len(raw))
    for i in range(0, len(raw), 4):
        out[i] = raw[i]
        out[i + 1] = raw[i + 1]
        out[i + 2] = raw[i + 2]
        out[i + 3] = to_gs_alpha(raw[i + 3])
    return bytes(out)


DITHER_4X4 = (-4, 2, -3, 3, 0, -2, 1, -1, -3, 3, -4, 2, 1, -1, 0, -2)


def rgb_to_psm16_bytes(im):
    """Convert RGB image to GS CT16 (A1B5G5R5) little-endian bytes with dithering."""
    out = bytearray()
    px = im.convert("RGB").load()
    for y in range(im.height):
        for x in range(im.width):
            r, g, b = px[x, y]
            dither = DITHER_4X4[(y & 3) * 4 + (x & 3)]
            def q(v):
                v = v + dither
                if v > 255:
                    v = 255
                elif v < 0:
                    v = 0
                return (v >> 3) & 0x1F
            value = 0x8000 | (q(b) << 10) | (q(g) << 5) | q(r)
            out.extend(struct.pack("<H", value))
    return bytes(out)


def make_backgrounds():
    stage = Image.open(SRC / "background_with_hud.jpeg").convert("RGB")
    stage = stage.resize((WIDTH, HEIGHT), Image.Resampling.LANCZOS)
    menu = Image.open(SRC / "menu_background.jpeg").convert("RGB")
    menu = menu.resize((WIDTH, HEIGHT), Image.Resampling.LANCZOS)

    # Copy the footer bar strip from the gameplay HUD background so both
    # screens share the same bottom bar.
    strip = stage.crop((0, 419, WIDTH, HEIGHT))
    menu.paste(strip, (0, 419))

    splash_src = Image.open(SRC / "splash.jpeg").convert("RGB")
    crop_w = int(round(splash_src.height * WIDTH / HEIGHT))
    left = max(0, (splash_src.width - crop_w) // 2)
    splash_src = splash_src.crop((left, 0, left + crop_w, splash_src.height))
    splash = splash_src.resize((WIDTH, HEIGHT), Image.Resampling.LANCZOS)
    splash_draw = ImageDraw.Draw(splash)
    splash_font = ImageFont.truetype(str(FONT_PATH), 22)
    splash_draw.text(
        (WIDTH // 2, HEIGHT - 16),
        SPLASH_CREDIT,
        font=splash_font,
        anchor="ms",
        fill=(255, 255, 255),
        stroke_width=2,
        stroke_fill=(0, 0, 0),
    )

    stage.save(PREVIEW / "preview_stage.png")
    menu.save(PREVIEW / "preview_menu.png")
    splash.save(PREVIEW / "preview_splash.png")
    for name, im in (("stage_bg", stage), ("menu_bg", menu),
                     ("splash_bg", splash)):
        blob = bytearray()
        for (tx, ty, tw, th) in BG_TILES:
            tile = im.crop((tx, ty, tx + tw, ty + th))
            blob.extend(rgb_to_psm16_bytes(tile))
        (OUT / f"{name}.bin").write_bytes(bytes(blob))


# --- Arrow sprites extracted from the reference design -----------------------

ARROW_LANES = ("left", "down", "up", "right")
RECEPTOR_GREY = (118, 120, 124)
STEPMANIA_NOTE_COLORS = (
    (224, 48, 16),    # 4th
    (0, 104, 224),    # 8th
    (88, 224, 16),    # 12th
    (224, 192, 0),    # 16th
    (112, 0, 224),    # 24th
    (0, 224, 128),    # 32nd
    (224, 0, 96),     # 48th
    (112, 144, 96),   # 64th and 192nd (clamped)
)
ARROW_SPRITE_COUNT = len(ARROW_LANES) * (2 + len(STEPMANIA_NOTE_COLORS))
CONTENT_BOX = (8, 146, 8 + 1238, 146 + 905)
ARROW_BOXES = {
    "receptor_left": (342, 158, 465, 285),
    "receptor_down": (486, 158, 610, 283),
    "receptor_up": (631, 158, 757, 283),
    "receptor_right": (775, 158, 898, 285),
    "note_down": (490, 642, 610, 770),
}


def extract_cutout(content, box, pad=3):
    """Use the white outline as a closed barrier to cut the sprite out."""
    x0, y0, x1, y1 = box
    x0 -= pad
    y0 -= pad
    x1 += pad
    y1 += pad
    w = x1 - x0 + 1
    h = y1 - y0 + 1
    region = content.crop((x0, y0, x0 + w, y0 + h)).convert("RGBA")
    px = region.load()

    white = bytearray(w * h)
    for y in range(h):
        for x in range(w):
            r, g, b, _ = px[x, y]
            if r > 180 and g > 180 and b > 180:
                white[y * w + x] = 1
    barrier = bytearray(white)
    for y in range(1, h - 1):
        for x in range(1, w - 1):
            if white[y * w + x]:
                barrier[y * w + x] = 1
                barrier[(y - 1) * w + x] = 1
                barrier[(y + 1) * w + x] = 1
                barrier[y * w + x - 1] = 1
                barrier[y * w + x + 1] = 1
    outside = bytearray(w * h)
    q = deque()
    for x in range(w):
        for y in (0, h - 1):
            i = y * w + x
            if not barrier[i] and not outside[i]:
                outside[i] = 1
                q.append((x, y))
    for y in range(h):
        for x in (0, w - 1):
            i = y * w + x
            if not barrier[i] and not outside[i]:
                outside[i] = 1
                q.append((x, y))
    while q:
        x, y = q.popleft()
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if 0 <= nx < w and 0 <= ny < h:
                i = ny * w + nx
                if not barrier[i] and not outside[i]:
                    outside[i] = 1
                    q.append((nx, ny))

    out = Image.new("RGBA", (w, h))
    op = out.load()
    for y in range(h):
        for x in range(w):
            r, g, b, _ = px[x, y]
            op[x, y] = (r, g, b, 0 if outside[y * w + x] else 255)
    return out


def pad_square(im):
    w, h = im.size
    side = max(w, h)
    pad = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    pad.paste(im, ((side - w) // 2, (side - h) // 2))
    return pad


def colorize_note(im, rgb):
    src = im.convert("RGBA")
    out = Image.new("RGBA", src.size)
    sp = src.load()
    op = out.load()
    tr, tg, tb = rgb
    for y in range(src.height):
        for x in range(src.width):
            r, g, b, a = sp[x, y]
            if a == 0:
                op[x, y] = (0, 0, 0, 0)
                continue
            if min(r, g, b) > 165 and max(r, g, b) - min(r, g, b) < 90:
                op[x, y] = (r, g, b, a)
                continue
            scale = max(r, g, b) / 255.0
            op[x, y] = (
                min(255, int(tr * scale)),
                min(255, int(tg * scale)),
                min(255, int(tb * scale)),
                a,
            )
    return out


def make_white_silhouette(im):
    """White sprite with the cutout's alpha, used for receptor overlays."""
    src = im.convert("RGBA")
    out = Image.new("RGBA", src.size, (255, 255, 255, 0))
    sp = src.load()
    op = out.load()
    for y in range(src.height):
        for x in range(src.width):
            _, _, _, a = sp[x, y]
            if a:
                op[x, y] = (255, 255, 255, a)
    return out


def resize_arrow(im):
    return pad_square(im).resize((ARROW_SIZE, ARROW_SIZE), Image.Resampling.LANCZOS)


def make_arrows():
    designer = Image.open(SRC / "Designer.png").convert("RGBA")
    content = designer.crop(CONTENT_BOX)

    raw = {}
    for name, box in ARROW_BOXES.items():
        raw[name] = extract_cutout(content, box)

    receptors = {}
    flashes = {}
    for lane in ARROW_LANES:
        cutout = raw[f"receptor_{lane}"]
        receptors[lane] = resize_arrow(colorize_note(cutout, RECEPTOR_GREY))
        flashes[lane] = resize_arrow(make_white_silhouette(cutout))

    # Pillow's rotate is counter-clockwise: down arrow -> right arrow at 90.
    note_shapes = {
        "down": raw["note_down"],
        "right": raw["note_down"].rotate(
            90, expand=True, resample=Image.Resampling.BICUBIC
        ),
        "left": raw["note_down"].rotate(
            -90, expand=True, resample=Image.Resampling.BICUBIC
        ),
        "up": raw["note_down"].rotate(
            180, expand=True, resample=Image.Resampling.BICUBIC
        ),
    }
    notes = {}
    for lane in ARROW_LANES:
        for color_index, rgb in enumerate(STEPMANIA_NOTE_COLORS):
            notes[(lane, color_index)] = resize_arrow(
                colorize_note(note_shapes[lane], rgb)
            )

    # Blob layout: 4 grey receptors, 4 lanes x 8 color notes, 4 flash.
    order = []
    blob = bytearray()
    for lane in ARROW_LANES:
        order.append(f"receptor_{lane}")
        blob.extend(image_to_gs_rgba(receptors[lane]))
    for lane in ARROW_LANES:
        for color_index in range(len(STEPMANIA_NOTE_COLORS)):
            order.append(f"note_{lane}_{color_index}")
            blob.extend(image_to_gs_rgba(notes[(lane, color_index)]))
    for lane in ARROW_LANES:
        order.append(f"flash_{lane}")
        blob.extend(image_to_gs_rgba(flashes[lane]))

    (OUT / "arrows.bin").write_bytes(bytes(blob))

    # Preview montage on the dark blue background for visual checks.
    columns = len(STEPMANIA_NOTE_COLORS)
    gap = 10
    margin = 10
    width = margin * 2 + columns * ARROW_SIZE + (columns - 1) * gap
    height = margin * 2 + 5 * ARROW_SIZE + 4 * gap
    montage = Image.new("RGBA", (width, height), (20, 20, 50, 255))
    for index, lane in enumerate(ARROW_LANES):
        montage.alpha_composite(
            receptors[lane],
            (margin + index * (ARROW_SIZE + gap), margin),
        )
        montage.alpha_composite(
            flashes[lane],
            (
                margin + (index + len(ARROW_LANES)) * (ARROW_SIZE + gap),
                margin,
            ),
        )
    for row, lane in enumerate(ARROW_LANES):
        y = margin + (row + 1) * (ARROW_SIZE + gap)
        for color_index in range(columns):
            montage.alpha_composite(
                notes[(lane, color_index)],
                (margin + color_index * (ARROW_SIZE + gap), y),
            )
    montage.save(PREVIEW / "preview_arrows.png")
    return order


# --- CT32 font atlas ----------------------------------------------------------

GLYPH_STRUCT = """typedef struct {
    uint16_t x;
    uint16_t y;
    uint8_t w;
    uint8_t h;
    int8_t xoff;
    int8_t yoff;
    uint16_t advance_q4;
} FontGlyphMeta;"""


def make_font():
    font = ImageFont.truetype(str(FONT_PATH), FONT_REF_SIZE)
    ascent, descent = font.getmetrics()

    glyphs = []
    atlas_w = FONT_ATLAS_W
    gap = 1
    x = gap
    y = gap
    row_h = 0

    for code in range(32, 127):
        ch = chr(code)
        advance = font.getlength(ch)
        bbox = font.getbbox(ch, anchor="ls")
        left, top, right, bottom = bbox
        w = max(0, right - left)
        h = max(0, bottom - top)
        if w == 0 or h == 0:
            glyphs.append(
                {
                    "ch": ch,
                    "x": 0,
                    "y": 0,
                    "w": 0,
                    "h": 0,
                    "xoff": 0,
                    "yoff": 0,
                    "advance_q4": int(round(advance * 16)),
                }
            )
            continue
        if x + w + gap > atlas_w:
            x = gap
            y += row_h + gap
            row_h = 0
        glyphs.append(
            {
                "ch": ch,
                "x": x,
                "y": y,
                "w": w,
                "h": h,
                "xoff": left,
                "yoff": top,
                "advance_q4": int(round(advance * 16)),
                "img": None,
            }
        )
        x += w + gap
        row_h = max(row_h, h)

    used_h = y + row_h + gap
    atlas_h = 1
    while atlas_h < used_h:
        atlas_h <<= 1
    if atlas_h > 512:
        raise SystemExit(f"font atlas too tall: {atlas_h}")

    atlas = Image.new("L", (atlas_w, atlas_h), 0)
    for g in glyphs:
        if g["w"] == 0:
            continue
        tmp = Image.new("L", (g["w"], g["h"]), 0)
        d = ImageDraw.Draw(tmp)
        d.text((-g["xoff"], -g["yoff"]), g["ch"], font=font, fill=255, anchor="ls")
        atlas.paste(tmp, (g["x"], g["y"]))

    # CT32 atlas: white RGB with alpha in the GS 0..0x80 scale.
    preview = Image.new("RGBA", (atlas_w, atlas_h), (15, 15, 40, 255))
    raw = bytearray()
    ap = atlas.load()
    pp = preview.load()
    for yy in range(atlas_h):
        for xx in range(atlas_w):
            v = ap[xx, yy]
            a = to_gs_alpha(v)
            raw.extend((255, 255, 255, a))
            if v:
                pp[xx, yy] = (255, 255, 255, a)
    preview.save(PREVIEW / "preview_font_atlas.png")
    (OUT / "font_atlas.bin").write_bytes(bytes(raw))

    # Emit metadata header.
    lines = []
    lines.append("/* Generated by tools/build_assets.py; do not edit. */")
    lines.append("#ifndef D2R_ASSETS_META_H")
    lines.append("#define D2R_ASSETS_META_H")
    lines.append("")
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append(f"#define ASSET_FONT_ATLAS_W {atlas_w}")
    lines.append(f"#define ASSET_FONT_ATLAS_H {atlas_h}")
    lines.append(f"#define ASSET_FONT_REF_SIZE {FONT_REF_SIZE}")
    lines.append(f"#define ASSET_FONT_ASCENT {ascent}")
    lines.append(f"#define ASSET_FONT_DESCENT {descent}")
    lines.append(f"#define ASSET_ARROW_SIZE {ARROW_SIZE}")
    lines.append(
        f"#define ASSET_NOTE_COLOR_COUNT {len(STEPMANIA_NOTE_COLORS)}"
    )
    lines.append(f"#define ASSET_ARROW_COUNT {ARROW_SPRITE_COUNT}")
    lines.append(f"#define ASSET_TILE_COUNT {len(BG_TILES)}")
    lines.append("")
    lines.append("typedef struct { uint16_t x, y, w, h; } AssetTile;")
    lines.append("static const AssetTile ASSET_BG_TILES[ASSET_TILE_COUNT] = {")
    for (tx, ty, tw, th) in BG_TILES:
        lines.append(f"    {{{tx}, {ty}, {tw}, {th}}},")
    lines.append("};")
    lines.append("")
    lines.append(GLYPH_STRUCT)
    lines.append("")
    lines.append("static const FontGlyphMeta ASSET_FONT_GLYPHS[95] = {")
    for g in glyphs:
        lines.append(
            "    {%d, %d, %d, %d, %d, %d, %d}, /* %r */"
            % (
                g["x"],
                g["y"],
                g["w"],
                g["h"],
                g["xoff"],
                g["yoff"],
                g["advance_q4"],
                g["ch"],
            )
        )
    lines.append("};")
    lines.append("")
    lines.append("#endif")
    META.write_text("\n".join(lines) + "\n")
    print(f"font atlas {atlas_w}x{atlas_h}, ascent {ascent}, descent {descent}")


def write_blob_asm():
    blobs = [
        "stage_bg",
        "menu_bg",
        "splash_bg",
        "arrows",
        "font_atlas",
    ]
    lines = ["/* Generated resource blobs linked into the EE ELF. */", ".section .rodata"]
    for name in blobs:
        lines.append(".balign 64")
        lines.append(f".global asset_{name}")
        lines.append(f".type asset_{name}, @object")
        lines.append(f"asset_{name}:")
        lines.append(f'.incbin "assets/generated/{name}.bin"')
        lines.append(f".global asset_{name}_end")
        lines.append(f"asset_{name}_end:")
    (REPO / "src" / "ps2" / "assets_blob.S").write_text("\n".join(lines) + "\n")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    PREVIEW.mkdir(parents=True, exist_ok=True)
    make_backgrounds()
    make_arrows()
    make_font()
    write_blob_asm()
    print("assets generated in", OUT)


if __name__ == "__main__":
    sys.exit(main())
