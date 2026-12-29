#!/usr/bin/env python3
"""mkcursors.py OUTDIR: draws the cursors Windows 98's USER32 has and Windows 95's lacks (GPL v2, own drawings).
IDC_HAND and the eleven panning cursors (32652-32662); the hot spots are Windows 98 SE's (verify/k98sysr.c)."""
import struct, sys, os

HAND = """
.....##.........
....#oo#........
....#oo#........
....#oo#........
....#oo#........
....#oo#........
....#oo###......
....#oo#oo###...
....#oo#oo#oo##.
.##.#oo#oo#oo#o#
#oo##oo#oo#oo#o#
#ooo#ooooooooo#.
.#oo#ooooooooo#.
..#ooooooooooo#.
..#ooooooooooo#.
...#oooooooooo#.
...#ooooooooo#..
....#oooooooo#..
....#ooooooo#...
.....#oooooo#...
.....########...
""".split()

def hand():
    g = [['.'] * 32 for _ in range(32)]
    for y, l in enumerate(HAND):
        for x, c in enumerate(l): g[y][x] = c
    return g

def pan(cx, cy, dirs):
    """a dot with a triangle for each direction (dx, dy), black with a white edge"""
    black = set()
    for y in range(-2, 3):
        for x in range(-2, 3):
            if x * x + y * y <= 5: black.add((cx + x, cy + y))
    for dx, dy in dirs:
        for k in range(5):                      # rows of the triangle, from the tip inwards
            if dx and dy:                       # a corner: right-angled triangle
                for j in range(5 - k): black.add((cx + dx * (9 - k), cy + dy * (9 - j)))
            else:
                for w in range(-k, k + 1): black.add((cx + dx * (11 - k) + dy * w, cy + dy * (11 - k) + dx * w))
    g = [['.'] * 32 for _ in range(32)]
    for x, y in black:
        for ex in (-1, 0, 1):
            for ey in (-1, 0, 1):
                if 0 <= x + ex < 32 and 0 <= y + ey < 32: g[y + ey][x + ex] = 'o'
    for x, y in black:
        if 0 <= x < 32 and 0 <= y < 32: g[y][x] = '#'
    return g

N, S, W, E = (0, -1), (0, 1), (-1, 0), (1, 0)
CURSORS = {32649: (5, 0, None), 32652: (16, 15, [N, S]), 32653: (16, 15, [W, E]), 32654: (16, 15, [N, S, W, E]),
           32655: (15, 20, [N]), 32656: (16, 8, [S]), 32657: (21, 14, [W]), 32658: (10, 14, [E]),
           32659: (20, 18, [(-1, -1)]), 32660: (12, 18, [(1, -1)]), 32661: (19, 10, [(-1, 1)]), 32662: (12, 11, [(1, 1)])}

def cur(g, hx, hy):
    def bits(white):
        out = b''
        for row in reversed(g):                 # bottom-up; XOR 1 = white, AND 1 = transparent
            v = 0
            for c in row: v = v << 1 | (c == white)
            out += struct.pack('>I', v)
        return out
    img = struct.pack('<IiiHHIIiiII', 40, 32, 64, 1, 1, 0, 256, 0, 0, 2, 0) + b'\0\0\0\0\xff\xff\xff\0' + bits('o') + bits('.')
    return struct.pack('<HHH', 0, 2, 1) + struct.pack('<BBBBHHII', 32, 32, 2, 0, hx, hy, len(img), 22) + img

if __name__ == '__main__':
    os.makedirs(sys.argv[1], exist_ok=True)
    for i, (hx, hy, d) in CURSORS.items():
        g = hand() if d is None else pan(hx, hy, d)
        open(os.path.join(sys.argv[1], '%d.cur' % i), 'wb').write(cur(g, hx, hy))
        if len(sys.argv) > 2: print(i); print('\n'.join(''.join(r) for r in g))
