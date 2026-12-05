#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Generate test.ico (16x16 4bpp) and test.cur (32x32 1bpp, hotspot 5,7).
Run: python3 -I genres.py"""
import struct, os

here = os.path.dirname(os.path.abspath(__file__))


def dib(w, h, bpp, pal, rows, androws):
    hdr = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, bpp, 0, 0, 0, 0, len(pal), 0)
    return hdr + b"".join(struct.pack("<BBBB", b, g, r, 0) for r, g, b in pal) + rows + androws


def write(name, typ, w, h, bpp, ncol, hot, image):
    hd = struct.pack("<HHH", 0, typ, 1)
    ent = struct.pack("<BBBBHHII", w % 256, h % 256, ncol, 0, hot[0], hot[1], len(image), 22)
    open(os.path.join(here, name), "wb").write(hd + ent + image)


# Icon: left half palette 1 (red), right half palette 2 (green); (0,0) transparent.
pal = [(0, 0, 0), (255, 0, 0), (0, 255, 0)] + [(0, 0, 0)] * 13
rows = b""
for y in range(16):  # bottom-up, all rows identical
    rows += bytes([0x11] * 4 + [0x22] * 4)
androws = b""
for y in range(16):  # bottom-up: file row 15 is image row 0
    m = 0x80 if y == 15 else 0
    androws += bytes([m, 0, 0, 0])
write("test.ico", 1, 16, 16, 4, 16, (1, 4), dib(16, 16, 4, pal, rows, androws))

# Cursor: 32x32 1bpp, XOR all white, AND mask clear; hotspot (5,7).
pal = [(0, 0, 0), (255, 255, 255)]
rows = bytes([0xFF] * 4) * 32
androws = bytes(4) * 32
write("test.cur", 2, 32, 32, 1, 2, (5, 7), dib(32, 32, 1, pal, rows, androws))
