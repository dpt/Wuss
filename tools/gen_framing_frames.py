#!/usr/bin/env python3
# gen_framing_frames.py -- draw the Framing task's stock frame artwork
#
# Writes one RGBA PNG per frame below to resources/wuss-tasks/framing/. Each is
# a grid of square cells with a clear middle: 3x3 (a 9-patch) or 5x5 (a
# 17-patch, whose middle edge cells are drawn once, centred on the edge). Hand-
# drawn artwork in the same directory is left alone.
#
# A frame is a function of a pixel's place in the border:
#
#   d      depth from the outer edge, 0 .. cell - 1
#   t      distance along the edge from its left or top end
#   side   0 top, 1 left, 2 bottom, 3 right; corners are mitred
#   x, y   position in the whole image
#
# It returns a colour (0xRRGGBB, or an (r, g, b, a) tuple), or None for clear.
# Edges are tiled, so a pattern along t must repeat within one cell.
#
# Usage: tools/gen_framing_frames.py [name ...]    (from the repo root)

import math
import os
import struct
import sys
import zlib

OUT = "resources/wuss-tasks/framing"
FRAMES = {}


def frame(cell, grid=3):
    """Register the decorated function as the frame of the same name."""
    # Framing takes any multiple of 5 for a 17-patch
    assert grid == 5 or cell % 5, "9-patch size is a multiple of 15"

    def register(fn):
        FRAMES[fn.__name__.replace("_", "-")] = (fn, cell, grid)
        return fn
    return register


def shade(colour, amount):
    """Lighten (amount > 0) or darken (amount < 0) a colour, -1 .. 1."""
    to = 255 if amount > 0 else 0
    f = abs(amount)
    return sum(int(((colour >> s) & 255) * (1 - f) + to * f) << s
               for s in (16, 8, 0))


def lit(colour, side, amount):
    """Shade a face that slopes outward, lit from the top left."""
    return shade(colour, amount if side < 2 else -amount)


def moulding(profile, d, side):
    """Pick (colour, slope) by depth; slope > 0 faces outward."""
    colour, slope = profile[d]
    return lit(colour, side, slope)


def corner(x, y, size):
    """Distances in from the nearest corner."""
    return min(x, size - 1 - x), min(y, size - 1 - y)


# ----- picture mouldings


@frame(16)
def gilt(d, t, side, x, y):
    g, h = 0xC8962E, 0xE8C050
    return moulding([(0x5A3A10, 0), (g, .4), (h, .5), (h, .3), (g, 0),
                     (g, -.25), (0x8A6018, 0), (0x8A6018, -.3), (g, .3),
                     (h, .4), (g, 0), (g, -.3), (0x704A14, 0), (h, .4),
                     (g, -.2), (0x5A3A10, 0)], d, side)


@frame(12)
def silver(d, t, side, x, y):
    s = 0xB4BCC8
    return moulding([(0x4A5060, 0), (s, .7), (s, .4), (s, .1), (s, 0),
                     (s, -.2), (0x7C8494, 0), (0x5C6474, 0), (s, -.3),
                     (s, .5), (s, .2), (0x4A5060, 0)], d, side)


@frame(16)
def walnut(d, t, side, x, y):
    if d in (0, 15):
        return 0x24120A
    if d in (12, 13):
        return lit(0xD0A048, side, .3 if d == 12 else -.3)
    grain = math.sin(d * 2.1 + 1.2 * math.sin(2 * math.pi * t / 16))
    return shade(lit(0x6A3A20, side, .15 if d < 6 else -.1), grain * .16)


@frame(12)
def ebony(d, t, side, x, y):
    if d == 8:
        return 0xE0B850
    return moulding([(0x101014, 0), (0x34343C, .3), (0x34343C, .15)]
                    + [(0x202026, 0)] * 4 + [(0x101014, 0)] * 2
                    + [(0x34343C, -.3), (0x202026, 0), (0x101014, 0)],
                    d, side)


@frame(16)
def gallery(d, t, side, x, y):
    if d < 4:
        return [0x101010, 0x383838, 0x202020, 0x101010][d]
    if d < 14:
        return 0xF4F0E4
    return lit(0xD0C8B4, side, -.25 if d == 14 else -.1)


@frame(20, 5)
def baroque(d, t, side, x, y):
    # a gilt moulding with a rosette at each corner and mid-edge
    size = 100
    for cx, cy, r in ((9.5, 9.5, 9.6), (49.5, 9.5, 9.6), (9.5, 49.5, 9.6)):
        dx = (min(x, size - 1 - x) if cx < 40 else x) - cx
        dy = (min(y, size - 1 - y) if cy < 40 else y) - cy
        r2 = math.hypot(dx, dy)
        petal = r - 1.8 + 1.8 * math.cos(8 * math.atan2(dy, dx))
        if r2 <= petal:
            if r2 > petal - 1.2:
                return 0x5A3A10
            if r2 < 2.6:
                return 0xFFF0B0 if r2 < 1.5 else 0x8A6018
            return shade(0xD8A83C, .35 * math.cos(8 * math.atan2(dy, dx)))
    if 4 <= d < 16:
        return moulding([(0x5A3A10, 0), (0xD8A83C, .5), (0xD8A83C, .2),
                         (0xB88828, 0), (0x8A6018, 0), (0x8A6018, 0),
                         (0xB88828, 0), (0xD8A83C, -.1), (0xD8A83C, .3),
                         (0xD8A83C, -.2), (0xB88828, -.3), (0x5A3A10, 0)],
                        d - 4, side)
    return None


@frame(16, 5)
def deco(d, t, side, x, y):
    # stepped corners, with a sunburst fan on the middle of each edge
    u, v = corner(x, y, 80)
    gold, ink = 0xD8B048, 0x18202C
    if abs(t - 39.5) < 8 and d < 16:
        r = math.hypot(t - 39.5, d - 15.5)
        if r > 15.6:
            return None
        if r > 14 or d == 15:
            return gold
        ray = int((math.atan2(15.5 - d, t - 39.5) / math.pi) * 14)
        return gold if ray % 2 and r > 4 else ink
    if d < 3 or u + v < 10:
        return None
    if u + v < 12 or d in (3, 4, 13):
        return gold
    return ink if d < 15 else None


# ----- materials


@frame(16)
def bamboo(d, t, side, x, y):
    u, v = corner(x, y, 48)
    if d < 3 or d > 12:
        return None
    if u < 13 and v < 13:       # one pole crosses over the other
        side, d, t = 0, v, x
    c = [0x5C6418, 0x98A030, 0xC4C850, 0xE0E080, 0xC4C850,
         0xACB040, 0x98A030, 0x808828, 0x687020, 0x485010][d - 3]
    return {7: 0x485010, 8: 0xE8E898}.get(t % 16, c)


@frame(12)
def rope(d, t, side, x, y):
    if d < 2 or d > 9:
        return None
    if d in (2, 9):
        return 0x5A3C1C
    phase = (t + d if side in (0, 3) else t - d) % 6
    return [0x5A3C1C, 0xA87C44, 0xC89C5C, 0xE4C088, 0xC89C5C,
            0xA87C44][phase]


@frame(16)
def brick(d, t, side, x, y):
    row, col = y // 4, (x + (4 if (y // 4) % 2 else 0)) % 8
    if y % 4 == 3 or col == 7:
        return 0xC8BCA8
    tone = ((x + (4 if row % 2 else 0)) // 8 % 2 * 2 + row) % 4
    return [0xA84430, 0x983828, 0xB85038, 0xA03C2C][tone]


@frame(16)
def steel(d, t, side, x, y):
    if d in (0, 15):
        return 0x30363E
    dx, dy = x % 16 - 7.5, y % 16 - 7.5
    r = math.hypot(dx, dy)
    if r < 3.6:
        if r > 2.8:
            return 0x4A525C
        return 0xE8F0F8 if dx + dy < -1.5 else 0xA0AAB4
    if d in (1, 14):
        return lit(0x808A94, side, .4 if d == 1 else -.3)
    return 0x808A94


@frame(12)
def leather(d, t, side, x, y):
    if d in (0, 11):
        return 0x3A1C10
    if d in (3, 8):
        return 0xF0D8A0 if t % 4 < 2 else 0x5A2C18
    return lit(0x8A4828, side, .2) if d == 1 else 0x8A4828


# ----- paper and post


@frame(8)
def stamp(d, t, side, x, y):
    r = math.hypot((x if side % 2 == 0 else y) % 8 - 3.5, d + .5)
    if r < 2.6:
        return None
    if r < 3.6 or d == 0:
        return 0xA8A090
    return 0xC8C4B8 if d == 7 else 0xF8F6EC


@frame(12)
def airmail(d, t, side, x, y):
    if d >= 8:
        return 0xF8F4E8
    phase = (x + y) % 12
    return 0xD03038 if phase < 3 else 0x2850A8 if 6 <= phase < 9 else 0xF8F4E8


@frame(16)
def film(d, t, side, x, y):
    if 5 <= d < 11 and 2 <= t % 8 < 6:
        return 0xE8E8E0
    return 0x181818


@frame(12)
def doily(d, t, side, x, y):
    along = (x if side % 2 == 0 else y) % 12 - 5.5
    u, v = corner(x, y, 36)
    r = math.hypot(u - 5.5, v - 5.5) if u < 12 and v < 12 \
        else math.hypot(along, d - 5.5)
    if d < 6 and r > 6:
        return None
    if r < 1.6 or (d > 6 and (x % 4, y % 4) == (1, 1)):
        return None
    return 0xD8D0E0 if (d < 6 and r > 5) or 2.8 < r < 3.8 else 0xFFFFFF


@frame(16)
def photo_corners(d, t, side, x, y):
    u, v = corner(x, y, 48)
    if u >= 16 or v >= 16 or u + v > 19:
        return None
    if u + v > 17 or min(u, v) == 0:
        return 0x101010
    return 0x484850 if min(u, v) == 1 else 0x2C2C34


@frame(12)
def pinked(d, t, side, x, y):
    tooth = int(abs(t % 6 - 2.5))
    if d < tooth:
        return None
    if d == tooth:
        return 0x7C2040
    return 0xF0C0D0 if d in (5, 6) else 0xD04878


# ----- signs and stripes


@frame(12)
def hazard(d, t, side, x, y):
    if d in (0, 11):
        return 0x181818
    return 0xF8C818 if (x + y) % 12 < 6 else 0x181818


@frame(12)
def candy(d, t, side, x, y):
    if d in (0, 11):
        return 0x901828
    c = 0xE83048 if (x - y) % 12 < 6 else 0xFFFFFF
    return shade(c, .5 if d in (2, 3) else -.18 if d > 8 else 0)


@frame(12)
def chequer(d, t, side, x, y):
    return 0x181818 if (x // 4 + y // 4) % 2 else 0xF8F8F8


@frame(16)
def marquee(d, t, side, x, y):
    if d in (0, 15):
        return 0x500810
    if 4 <= d < 12:
        # bulbs run along the middle of the band
        along = (t % 8) - 3.5
        r = math.hypot(along, d - 7.5)
        if r < 1.6:
            return 0xFFFFF0
        if r < 2.6:
            return 0xFFE060
        if r < 3.6:
            return 0xF08020
    return 0xF0C040 if d in (2, 13) else 0xB01828


@frame(16)
def neon(d, t, side, x, y):
    # rounded tube with a falling-off glow
    u, v = corner(x, y, 48)
    r = 15.5 - math.hypot(15.5 - u, 15.5 - v) if u < 16 and v < 16 else d
    off = abs(r - 7.5)
    if off < 1.1:
        return 0xFFF0FF
    if off < 2.2:
        return 0xFF50D8
    if off < 7.5:
        return (255, 40, 200, int(150 * (1 - off / 7.5) ** 1.5))
    return None


@frame(16)
def rainbow(d, t, side, x, y):
    u, v = corner(x, y, 48)
    r = 15.5 - math.hypot(15.5 - u, 15.5 - v) if u < 16 and v < 16 else d
    if r < 0:
        return None
    return [0xE83840, 0xF89030, 0xF8E040, 0x40B850, 0x3888E0, 0x5048B8,
            0x9040A8, 0x9040A8][min(int(r) // 2, 7)]


# ----- patterns


@frame(12)
def greek_key(d, t, side, x, y):
    rows = ("############", "############", "............", "#########...",
            "#.......#...", "#.#####.#...", "#.#...#.#...", "#.###.#.#...",
            "#.....#.####", "............", "############", "############")
    u, v = corner(x, y, 36)
    if u < 12 and v < 12:
        m = min(u, v)
        on = m < 2 or (u, v) == (max(u, 10), max(v, 10)) or \
            (4 <= u < 9 and 4 <= v < 9)
    else:
        on = rows[d][t % 12] == "#"
    return 0x204878 if on else 0xF0E8D0


@frame(12)
def pearls(d, t, side, x, y):
    dx, dy = x % 12 - 5.5, y % 12 - 5.5
    r = math.hypot(dx, dy)
    if r > 5.9:
        return None
    if math.hypot(dx + 1.8, dy + 1.8) < 1.5:
        return 0xFFFFFF
    return 0x9890A8 if r > 5 else 0xC8C0D0 if dx + dy > 3 else 0xECE6F0


@frame(12)
def hearts(d, t, side, x, y):
    rows = ("............", "..###..###..", ".#oo#######.", ".#o########.",
            ".##########.", ".##########.", "..########..", "...######...",
            "....####....", ".....##.....", "............", "............")
    return {"#": 0xE02850, "o": 0xFFA8C0}.get(rows[y % 12][x % 12])


@frame(16)
def ivy(d, t, side, x, y):
    k = 2 * math.pi / 16
    stem = 7.5 + 2.2 * math.sin(k * t)
    for ct, cd, tone in ((4, 4.2, 0x3C9040), (12, 11, 0x2C7834)):
        a, b = t % 16 - ct, d - cd
        if abs(a) + abs(b) * 1.1 < 4.2:
            return shade(tone, .35) if abs(a - b) < .7 else tone
    return 0x5C4020 if abs(d - stem) < 1.1 else None


@frame(12)
def gingham(d, t, side, x, y):
    if d == 11:
        return 0x903040
    return [0xFFFFFF, 0xF0A0A8, 0xD83848][(x % 6 < 3) + (y % 6 < 3)]


# ----- screens


@frame(6)
def button(d, t, side, x, y):
    if d == 0:
        return 0xFFFFFF if side < 2 else 0x404040
    if d == 1:
        return 0xE0E0E0 if side < 2 else 0x808080
    if d == 4:
        return 0x808080 if side < 2 else 0xE0E0E0
    if d == 5:
        return 0x404040 if side < 2 else 0xFFFFFF
    return 0xC0C0C0


@frame(16)
def viewfinder(d, t, side, x, y):
    u, v = corner(x, y, 48)
    if u < 16 and v < 16 and 3 <= min(u, v) < 6:
        return 0xE82030
    return None


@frame(8)
def ants(d, t, side, x, y):
    if d not in (3, 4):
        return None
    return 0x000000 if (x + y) % 8 < 4 else 0xFFFFFF


@frame(8)
def pixels(d, t, side, x, y):
    # an 8-bit dialogue box with notched corners
    u, v = corner(x, y, 24)
    if u + v < 4 and max(u, v) < 4 and (u // 2, v // 2) == (0, 0):
        return None
    if d < 2 or (u // 2, v // 2) == (1, 1):
        return 0x101830
    return 0xF8F8F8 if d < 4 else 0x3860C8 if d < 6 else 0x101830


# -----


def render(fn, cell, grid):
    size = cell * grid
    rows = []
    for y in range(size):
        row = bytearray([0])            # PNG filter: none
        for x in range(size):
            depths = (y, x, size - 1 - y, size - 1 - x)
            d = min(depths)
            side = depths.index(d)
            c = None
            if d < cell:
                c = fn(d, x if side % 2 == 0 else y, side, x, y)
            if c is None:
                c = (0, 0, 0, 0)
            elif isinstance(c, int):
                c = (c >> 16, c >> 8 & 255, c & 255, 255)
            row += bytes(c)
        rows.append(bytes(row))
    return size, b"".join(rows)


def write_png(path, size, raw):
    def chunk(tag, data):
        body = tag + data
        return struct.pack(">I", len(data)) + body \
            + struct.pack(">I", zlib.crc32(body))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n"
                + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size,
                                             8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9))
                + chunk(b"IEND", b""))


def main():
    for name in sys.argv[1:] or FRAMES:
        if name not in FRAMES:
            sys.exit("no such frame: %s" % name)
        write_png(os.path.join(OUT, name + ".png"), *render(*FRAMES[name]))


if __name__ == "__main__":
    main()
