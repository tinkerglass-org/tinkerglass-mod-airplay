#!/usr/bin/env python3
"""Draws tile.rgba, the AirPlay tile of Select Aircraft: NC01 ("NC01", width, height as little endian u32, then
straight RGBA). The AirPlay symbol (a screen open at the bottom, a triangle in front of it) at its own proportions,
in the middle of the tile, as strokes of one light grey. Standard library only; run it in this folder:
python3 gen_tile.py"""
import math
import pathlib
import struct

W, H, SS = 200, 120, 5      # the size of the tile and the samples per pixel in each direction
SCALE = 0.17                # tile pixels per unit of the symbol's 768 unit square: it is drawn 109 x 98 pixels
CENTER = (384, 416)         # the middle of what is drawn, in symbol units
STROKE = 64
COLOR = (0xe6, 0xe7, 0xea)


def tile(p):
    return (W / 2 + (p[0] - CENTER[0]) * SCALE, H / 2 + (p[1] - CENTER[1]) * SCALE)


def arc(cx, cy, r, a0, a1, n=10):
    pts = []
    for i in range(n + 1):
        a = math.radians(a0 + (a1 - a0) * i / n)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


# the centre lines of the strokes, in symbol units (y down): the screen starts at the end of its left hook, goes
# round the left corner, over the top and down the right side to the end of the right hook
SCREEN = ([(160, 544)] + arc(160, 480, 64, 90, 180) + arc(160, 224, 64, 180, 270)
          + arc(608, 224, 64, 270, 360) + arc(608, 480, 64, 0, 90))
TRIANGLE = [(384, 480), (548, 672), (220, 672), (384, 480)]


def segments(path):
    pts = [tile(p) for p in path]
    return [(a, b) for a, b in zip(pts, pts[1:]) if a != b]    # an arc's end is the next one's start


SEGS = segments(SCREEN) + segments(TRIANGLE)
HALF = STROKE / 2 * SCALE
BOX = [(min(a[0], b[0]) - HALF - 1, min(a[1], b[1]) - HALF - 1, max(a[0], b[0]) + HALF + 1, max(a[1], b[1]) + HALF + 1) for a, b in SEGS]


def dist2(x, y, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    t = max(0.0, min(1.0, ((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy)))
    return (x - a[0] - t * dx) ** 2 + (y - a[1] - t * dy) ** 2


def covered(x, y):
    h2 = HALF * HALF
    for (a, b), box in zip(SEGS, BOX):
        if box[0] <= x <= box[2] and box[1] <= y <= box[3] and dist2(x, y, a, b) <= h2:
            return True
    return False


def main():
    out = bytearray()
    for py in range(H):
        for px in range(W):
            n = 0
            for sy in range(SS):
                for sx in range(SS):
                    n += covered(px + (sx + 0.5) / SS, py + (sy + 0.5) / SS)
            out += bytes((*COLOR, round(255 * n / (SS * SS))))
    (pathlib.Path(__file__).parent / "tile.rgba").write_bytes(b"NC01" + struct.pack("<II", W, H) + bytes(out))


main()
