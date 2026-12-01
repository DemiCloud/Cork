#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Flatten LOADER.EXE into LOADER.BIN for the DPMI stub.

LOADER.BIN = 16-byte header + memory image of the PE from ImageBase:
  "DLDR", u32 load address (ImageBase), u32 entry address, u32 image size.
The image covers SizeOfImage, headers and sections at their RVAs, gaps and
uninitialised data zeroed, so the stub only reads it to the load address.
The loader is linked at a fixed base, so no relocations are applied.
"""
import struct, sys

def main(src, dst):
    pe = open(src, "rb").read()
    off = struct.unpack_from("<I", pe, 0x3C)[0]
    if pe[off:off + 4] != b"PE\0\0":
        sys.exit("mkbin: not a PE file")
    nsec = struct.unpack_from("<H", pe, off + 6)[0]
    optsz = struct.unpack_from("<H", pe, off + 20)[0]
    opt = off + 24
    if struct.unpack_from("<H", pe, opt)[0] != 0x10B:
        sys.exit("mkbin: not PE32")
    entry, = struct.unpack_from("<I", pe, opt + 16)
    base, = struct.unpack_from("<I", pe, opt + 28)
    size, hdrs = struct.unpack_from("<II", pe, opt + 56)
    img = bytearray(size)
    img[:hdrs] = pe[:hdrs]
    sec = opt + optsz
    for i in range(nsec):
        vsize, va, rsize, roff = struct.unpack_from("<IIII", pe, sec + 40 * i + 8)
        n = min(rsize, vsize or rsize)
        img[va:va + n] = pe[roff:roff + n]
    open(dst, "wb").write(b"DLDR" + struct.pack("<III", base, base + entry, size) + img)

if __name__ == "__main__":
    main(*sys.argv[1:3])
