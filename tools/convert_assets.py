#!/usr/bin/env python3
"""
Crumpy's Chess asset converter.

Turns the source PNGs in graphics/ into the indexed BMP + JSON pairs Butano
expects, also in graphics/. Re-run it whenever the source art changes:

    python3 tools/convert_assets.py

Needs Pillow (pip install pillow).

Outputs:
    chess_board.bmp   regular BG: 20px-square board, rank-label gutter, sidebar
    pieces.bmp        12 x 32x32 sprites: white P N B R Q K, black P N B R Q K
    marks.bmp         7 x 32x32 sprites: cursor (2 frames), selected, move dot,
                      capture corners, last move, check
    labels.bmp        16 x 8x16 sprites: ranks 1-8 then files A-H (from
                      numbers.png / text.png)
    crumpy_font.bmp   8x8 variable-width sprite font (Butano's common font,
                      recoloured to the board palette)
"""
import json
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GFX = os.path.join(ROOT, "graphics")

# Palette taken from the source art
CREAM = (252, 244, 225)
GREEN = (5, 113, 55)
DARK = (29, 64, 45)
AMBER = (242, 176, 53)
AMBER_DARK = (166, 98, 22)
RED = (204, 52, 52)
MINT = (122, 186, 128)
TRANSPARENT = (255, 0, 255)

SPRITE_PALETTE = [TRANSPARENT, CREAM, GREEN, DARK, AMBER, AMBER_DARK, RED, MINT]

SQUARE = 20
BOARD_X = 12          # left gutter holds the rank labels
SIDEBAR_X = BOARD_X + 8 * SQUARE


def load(name):
    return Image.open(os.path.join(GFX, name)).convert("RGBA")


def nearest(colour, palette):
    best, best_d = 1, None
    for i, p in enumerate(palette):
        if i == 0:
            continue
        d = sum((a - b) ** 2 for a, b in zip(colour, p))
        if best_d is None or d < best_d:
            best, best_d = i, d
    return best


def to_indexed(rgba, palette, transparent_index=0):
    """Map an RGBA image to palette indices (alpha < 128 -> transparent)."""
    out = Image.new("P", rgba.size, transparent_index)
    flat = []
    for p in palette:
        flat.extend(p)
    flat.extend([0, 0, 0] * (256 - len(palette)))
    out.putpalette(flat)
    px = rgba.load()
    opx = out.load()
    for y in range(rgba.height):
        for x in range(rgba.width):
            r, g, b, a = px[x, y]
            opx[x, y] = transparent_index if a < 128 else nearest((r, g, b), palette)
    return out


def save(img, name, info):
    img.save(os.path.join(GFX, name + ".bmp"))
    with open(os.path.join(GFX, name + ".json"), "w") as f:
        json.dump(info, f, indent=4)
        f.write("\n")
    print("wrote", name + ".bmp")


def blank(w, h, palette):
    return to_indexed(Image.new("RGBA", (w, h), (0, 0, 0, 0)), palette)


# ---------------------------------------------------------------------------
# Board background
# ---------------------------------------------------------------------------
def make_board():
    palette = [GREEN, CREAM, GREEN, DARK, MINT]
    img = Image.new("RGBA", (256, 256), DARK + (255,))   # dark gutter so edge squares read
    px = img.load()

    # 8x8 board, a8 (top-left) is a light square
    for r in range(8):
        for c in range(8):
            colour = CREAM if (r + c) % 2 == 0 else GREEN
            for y in range(SQUARE):
                for x in range(SQUARE):
                    px[BOARD_X + c * SQUARE + x, r * SQUARE + y] = colour + (255,)

    # Sidebar: dark panel with a cream rule, and the dithered bands from
    # board_alt.png across the top and bottom
    for y in range(160):
        for x in range(SIDEBAR_X, 240):
            px[x, y] = DARK + (255,)
        px[SIDEBAR_X, y] = CREAM + (255,)

    alt = load("board_alt.png")
    band = find_dither_band(alt)
    if band:
        bx, by, bh = band
        for y in range(bh):
            for x in range(SIDEBAR_X + 1, 240):
                src = alt.getpixel((bx + (x - SIDEBAR_X - 1) % 64, by + y))
                if src[:3] == CREAM:
                    px[x, 1 + y] = CREAM + (255,)
                    px[x, 157 - y] = CREAM + (255,)

    save(to_indexed(img, palette), "chess_board", {"type": "regular_bg", "bpp_mode": "bpp_4"})


def find_dither_band(alt):
    """Locate the dithered strip above the board in board_alt.png."""
    w, h = alt.size
    mid = w // 2
    rows = []
    for y in range(h // 3):
        line = [alt.getpixel((x, y))[:3] for x in range(mid - 32, mid + 32)]
        creams = sum(1 for p in line if p == CREAM)
        if 0 < creams < 64:
            rows.append(y)
    if not rows:
        return None
    return (mid - 32, rows[0], min(len(rows), 16))


# ---------------------------------------------------------------------------
# Pieces
# ---------------------------------------------------------------------------
PIECES = ["pawn", "knight", "bishop", "rook", "queen", "king"]


def make_pieces():
    sheet = Image.new("RGBA", (32, 32 * 12), (0, 0, 0, 0))
    for side_index, side in enumerate(["white", "black"]):
        for i, name in enumerate(PIECES):
            src = load("%s_%s.png" % (side, name))
            # centre the piece in the 20x20 square, which sits at (6,6) in the
            # 32x32 sprite
            ox = 6 + (SQUARE - src.width) // 2
            oy = 6 + (SQUARE - src.height + 1) // 2
            sheet.alpha_composite(src, (ox, (side_index * 6 + i) * 32 + oy))
    save(to_indexed(sheet, SPRITE_PALETTE), "pieces", {"type": "sprite", "height": 32, "bpp_mode": "bpp_4"})


# ---------------------------------------------------------------------------
# Board markers
# ---------------------------------------------------------------------------
def frame(px, x0, y0, size, thickness, colour, corners_only=False, corner_len=6):
    for t in range(thickness):
        for i in range(size):
            if corners_only and corner_len <= i < size - corner_len:
                continue
            for x, y in ((x0 + i, y0 + t), (x0 + i, y0 + size - 1 - t),
                         (x0 + t, y0 + i), (x0 + size - 1 - t, y0 + i)):
                px[x, y] = colour + (255,)


def make_marks():
    n = 7
    img = Image.new("RGBA", (32, 32 * n), (0, 0, 0, 0))
    px = img.load()
    o = 6   # top-left of the 20x20 square inside the 32x32 sprite

    # 0, 1: cursor brackets (two frames for a pulse), dark outline for contrast
    for f, grow in enumerate((1, 0)):
        base = f * 32
        frame(px, o - 1 - grow, base + o - 1 - grow, SQUARE + 2 + grow * 2, 3, DARK, True, 7)
        frame(px, o - grow, base + o - grow, SQUARE + grow * 2, 1, AMBER, True, 6)

    # 2: selected square, solid amber frame
    base = 2 * 32
    frame(px, o, base + o, SQUARE, 2, AMBER)

    # 3: quiet move dot
    base = 3 * 32
    for y in range(32):
        for x in range(32):
            d = (x - 15.5) ** 2 + (y - 15.5) ** 2
            if d <= 3.6 ** 2:
                px[x, base + y] = (AMBER if d <= 2.6 ** 2 else DARK) + (255,)

    # 4: capture, corner triangles
    base = 4 * 32
    for y in range(5):
        for x in range(5 - y):
            for cx, cy in ((o + x, o + y), (o + SQUARE - 1 - x, o + y),
                           (o + x, o + SQUARE - 1 - y), (o + SQUARE - 1 - x, o + SQUARE - 1 - y)):
                px[cx, base + cy] = AMBER + (255,)

    # 5: last move, dotted mint frame
    base = 5 * 32
    for i in range(0, SQUARE, 2):
        for x, y in ((o + i, o), (o + i, o + SQUARE - 1), (o, o + i), (o + SQUARE - 1, o + i)):
            px[x, base + y] = MINT + (255,)

    # 6: king in check, red frame
    base = 6 * 32
    frame(px, o, base + o, SQUARE, 2, RED)

    save(to_indexed(img, SPRITE_PALETTE), "marks", {"type": "sprite", "height": 32, "bpp_mode": "bpp_4"})


# ---------------------------------------------------------------------------
# Rank / file labels
# ---------------------------------------------------------------------------
def glyph_runs(img, axis):
    """Return (start, end) runs of non-transparent columns (axis 0) or rows (1)."""
    w, h = img.size
    n = w if axis == 0 else h
    occ = []
    for i in range(n):
        if axis == 0:
            occ.append(any(img.getpixel((i, y))[3] >= 128 for y in range(h)))
        else:
            occ.append(any(img.getpixel((x, i))[3] >= 128 for x in range(w)))
    runs, start = [], None
    for i, o in enumerate(occ + [False]):
        if o and start is None:
            start = i
        elif not o and start is not None:
            runs.append((start, i))
            start = None
    return runs


def make_labels():
    sheet = Image.new("RGBA", (8, 16 * 16), (0, 0, 0, 0))

    numbers = load("numbers.png")            # 8 at the top, 1 at the bottom
    rows = glyph_runs(numbers, 1)
    assert len(rows) == 8, rows
    for i, (y0, y1) in enumerate(rows):
        digit = 8 - i                        # '8' first
        g = numbers.crop((0, y0, numbers.width, y1))
        sheet.alpha_composite(g, ((8 - g.width) // 2, (digit - 1) * 16 + (16 - g.height) // 2))

    letters = load("text.png")               # A..H left to right
    cols = glyph_runs(letters, 0)
    assert len(cols) == 8, cols
    for i, (x0, x1) in enumerate(cols):
        g = letters.crop((x0, 0, x1, letters.height))
        sheet.alpha_composite(g, ((8 - g.width) // 2, (8 + i) * 16 + (16 - g.height) // 2))

    save(to_indexed(sheet, SPRITE_PALETTE), "labels", {"type": "sprite", "height": 16, "bpp_mode": "bpp_4"})


# ---------------------------------------------------------------------------
# Font
# ---------------------------------------------------------------------------
def make_font():
    src = os.path.join(ROOT, "tools", "font", "common_variable_8x8_font.bmp")
    font = Image.open(src)
    pal = font.getpalette()
    # glyph body (index 14) -> cream, shadow (index 12) -> dark green
    pal[14 * 3:14 * 3 + 3] = list(CREAM)
    pal[12 * 3:12 * 3 + 3] = list(DARK)
    font.putpalette(pal)
    save(font, "crumpy_font", {"type": "sprite", "height": 8})


if __name__ == "__main__":
    os.makedirs(GFX, exist_ok=True)
    make_board()
    make_pieces()
    make_marks()
    make_labels()
    make_font()
    sys.exit(0)
