#!/usr/bin/env python3
"""Draws tile.rgba, the AirPlay tile of Select Aircraft: NC01 ("NC01", width, height as little endian u32, then
straight RGBA). A screen with a triangle under it, in the greys of DJI's aircraft pictures. Standard library only;
run it in this folder: python3 gen_tile.py"""
import pathlib
import struct

W, H, SS = 200, 120, 6      # the size of the tile and the samples per pixel in each direction


def lerp(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def rrect(x, y, x0, y0, x1, y1, r):
    if not (x0 <= x <= x1 and y0 <= y <= y1):
        return False
    cx = min(max(x, x0 + r), x1 - r)
    cy = min(max(y, y0 + r), y1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r


def triangle(x, y, p, q, r):
    def side(a, b):
        return (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])
    s = (side(p, q), side(q, r), side(r, p))
    return all(v >= 0 for v in s) or all(v <= 0 for v in s)


def grad(top, bottom, y0, y1, y):
    return lerp(top, bottom, min(max((y - y0) / (y1 - y0), 0), 1))


BODY = ((0x7a, 0x7c, 0x80), (0x24, 0x25, 0x28))
PANEL = ((0x1f, 0x20, 0x23), (0x0c, 0x0d, 0x0e))
LIGHT = ((0xc4, 0xc6, 0xca), (0x6a, 0x6c, 0x70))
TRI = ((100, 60), (66, 106), (134, 106))
GAP = ((100, 52), (56, 111), (144, 111))       # the dark margin around the triangle, over the screen only


def sample(x, y):
    """(r, g, b, a) at a point, or None for nothing: later shapes cover earlier ones."""
    c = None
    if rrect(x, y, 24, 12, 176, 84, 9):
        c = grad(*BODY, 12, 84, y)
        if rrect(x, y, 31, 19, 169, 77, 4):
            c = grad(*PANEL, 19, 77, y)
            if triangle(x, y, *GAP):
                c = (0x0f, 0x10, 0x11)
    if triangle(x, y, *TRI):
        c = grad(*LIGHT, 60, 106, y)
    return c


def main():
    out = bytearray()
    for py in range(H):
        for px in range(W):
            r = g = b = a = 0.0
            for sy in range(SS):
                for sx in range(SS):
                    c = sample(px + (sx + 0.5) / SS, py + (sy + 0.5) / SS)
                    if c:
                        r, g, b, a = r + c[0], g + c[1], b + c[2], a + 1
            if a:
                out += bytes((round(r / a), round(g / a), round(b / a), round(255 * a / (SS * SS))))
            else:
                out += b"\0\0\0\0"
    (pathlib.Path(__file__).parent / "tile.rgba").write_bytes(b"NC01" + struct.pack("<II", W, H) + bytes(out))


main()
