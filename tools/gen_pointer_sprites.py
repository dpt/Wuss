#!/usr/bin/env python3
# gen_pointer_sprites.py -- draw some of the pointer shapes as PNGs
#
# Draws the resize, horizontal resize, crosshair, pointing hand, no entry and
# eyedropper pointers in each pointer size, in the colours of the hand-drawn
# arrow, caret, menu and grab. Hotspots are in apps/wuss/pointer.c: the centre, except for the hand's
# fingertip and the eyedropper's bottom left corner.
#
# Usage: tools/gen_pointer_sprites.py   (from the repo root)

import struct
import zlib

OUT = "resources/wuss/iconpool/pointers"

PALETTE = {
    ".": (0, 0, 0, 0),
    "a": (0, 187, 255, 255),  # outline
    "b": (0, 68, 153, 255),   # body
}

HANDS = {
    11: """
..aaa...
..aba...
..abaaa.
..ababaa
aaabbbba
ababbbba
abbbbbba
aabbbbba
.aabbbaa
..aaaaa.
""",
    14: """
...aaa.....
...aba.....
...aba.....
...aba.....
...abaaa...
...ababaaa.
...abababaa
aaababababa
abababbbbba
abbabbbbbba
aabbbbbbbba
.aabbbbbbaa
..abbbbbba.
..aaaaaaaa.
""",
    17: """
...aaa.....
...aba.....
...aba.....
...aba.....
...aba.....
...abaaa...
...ababaaa.
...abababaa
aaababababa
abababababa
abbabbbbbba
abbbbbbbbba
aabbbbbbbba
.abbbbbbbaa
.aabbbbbba.
..aaaaaaaa.
""",
    20: """
...aaaa.........
...abba.........
...abba.........
...abba.........
...abba.........
...abba.........
...abbaaaa......
...abbabbaaaa...
...abbabbabbaaaa
...abbabbabbabba
aaaabbabbabbabba
abbabbabbabbabba
abbabbbbbbbbbbba
abbbbbbbbbbbbbba
aabbbbbbbbbbbbba
.abbbbbbbbbbbbba
.aabbbbbbbbbbbaa
..abbbbbbbbbbba.
..aabbbbbbbbbaa.
...aaaaaaaaaaa..
""",
    23: """
...aaaa.........
...abba.........
...abba.........
...abba.........
...abba.........
...abba.........
...abba.........
...abbaaaa......
...abbabbaaaa...
...abbabbabbaaaa
...abbabbabbabba
...abbabbabbabba
aaaabbabbabbabba
abbabbabbabbabba
abbabbbbbbbbbbba
abbbbbbbbbbbbbba
abbbbbbbbbbbbbba
aabbbbbbbbbbbbba
.abbbbbbbbbbbbba
.aabbbbbbbbbbbaa
..abbbbbbbbbbba.
..aabbbbbbbbbaa.
...aaaaaaaaaaa..
""",
}

# the bigger eyedroppers come from dropper
DROPPERS = {
    11: """
.......aaa.
......abbba
....aabbbba
...abbbbbba
....abbbba.
...ababba..
..abababa..
.ababa.a...
ababa......
abba.......
.aa........
""",
    14: """
.........aaa.
........abbba
......aabbbba
.....abbbbbba
......abbbba.
.....ababba..
....abababa..
...ababa.a...
..ababa......
.ababa.......
ababa........
abba.........
.aa..........
""",
}


def outlined(size, body):
    """A size x size grid of the body pixels with an outline around them."""
    near = [(x + dx, y + dy) for x, y in body
            for dx, dy in ((0, -1), (-1, 0), (1, 0), (0, 1))]
    return ["".join("b" if (x, y) in body else "a" if (x, y) in near else "."
                    for x in range(size)) for y in range(size)]


def resize(size, head, thick):
    """A double-headed arrow from top left to bottom right."""
    end = size - 1
    body = set()
    for y in range(1, end):
        for x in range(1, end):
            if (x + y - 2 < head or 2 * end - 2 - x - y < head or
                    abs(x - y) <= thick):
                body.add((x, y))
    return outlined(size, body)


def hresize(size, head, thick):
    """A double-headed arrow from left to right."""
    mid = size // 2
    body = set()
    for x in range(1, size - 1):
        along = min(x - 1, size - 2 - x)
        reach = along if along <= head else thick
        body |= {(x, mid + dy) for dy in range(-reach, reach + 1)}
    return outlined(size, body)[mid - head - 1:mid + head + 2]


def cross(size):
    """A crosshair, open at the centre to show the pixel there."""
    mid = size // 2
    body = set()
    for i in range(1, size - 1):
        if abs(i - mid) >= 2:
            body |= {(i, mid), (mid, i)}
    return outlined(size, body)


def noentry(size, thick):
    """A ring with a bar from top left to bottom right."""
    mid = size // 2
    outer = (mid - 0.5) ** 2
    inner = (mid - 0.5 - thick) ** 2
    body = set()
    for y in range(size):
        for x in range(size):
            d = (x - mid) ** 2 + (y - mid) ** 2
            if d <= outer and (d > inner or abs(x - y) <= thick // 2):
                body.add((x, y))
    return outlined(size, body)


def dropper(size, tube, bulb):
    """An eyedropper with its tip at bottom left. The very corner is clear, to
    show the pixel there."""
    end = 2 * (size - 3)
    collar = end * 11 // 20
    body = set()
    for y in range(1, size - 1):
        for x in range(1, size - 1):
            along = x - 1 + size - 2 - y
            across = abs(x - 1 - (size - 2 - y))
            if along < collar:
                # a hollow glass tube, closed at the tip
                inside = across <= tube and (across >= tube - 1 or along < 3)
            elif along < collar + 2 + tube // 3:
                inside = across <= bulb + 2
            else:
                inside = across <= bulb and along <= end - bulb // 2
            if inside:
                body.add((x, y))
    return outlined(size, body)


def write(name, rows):
    w, h = len(rows[0]), len(rows)
    assert all(len(row) == w for row in rows), name

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data)))

    raw = b"".join(b"\0" + b"".join(bytes(PALETTE[c]) for c in row)
                   for row in rows)
    with open(f"{OUT}/ptr_{name}.png", "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" +
                chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


# nominal size: (grid, arrow head, arrow half thickness, ring thickness, tube
# half width, bulb half width); the last two are unused if hand-drawn. The grids
# are odd, so that the centre is a pixel
for nominal, (size, head, half, ring, tube, bulb) in {
        11: (11, 4, 0, 1, 0, 0),
        14: (13, 5, 1, 1, 0, 0),
        17: (17, 7, 1, 2, 2, 3),
        20: (19, 8, 1, 2, 3, 4),
        23: (23, 10, 1, 3, 3, 5)}.items():
    write(f"resize{nominal}", resize(size, head, half))
    write(f"hresize{nominal}", hresize(size, size // 4, half))
    write(f"cross{nominal}", cross(size))
    write(f"noentry{nominal}", noentry(size, ring))
    write(f"point{nominal}", HANDS[nominal].split())
    write(f"dropper{nominal}", DROPPERS[nominal].split()
          if nominal in DROPPERS else dropper(size, tube, bulb))
