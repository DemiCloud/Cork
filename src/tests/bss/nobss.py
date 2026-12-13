#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
# usage: nobss.py IN OUT - copy a PE, giving its section without file data
# (lld folds .bss into .data, SizeOfRawData 0) a nonzero SizeOfRawData and
# PointerToRawData 0, as Watcom-linked games have.
import struct, sys

d = bytearray(open(sys.argv[1], "rb").read())
pe = struct.unpack_from("<I", d, 0x3C)[0]
nsec = struct.unpack_from("<H", d, pe + 6)[0]
opt = struct.unpack_from("<H", d, pe + 20)[0]
sec = pe + 24 + opt
for i in range(nsec):
    o = sec + 40 * i
    vsize, _, raw, ptr = struct.unpack_from("<IIII", d, o + 8)
    if vsize and not raw and not ptr:
        struct.pack_into("<II", d, o + 16, (vsize + 0x1FF) & ~0x1FF, 0)
        open(sys.argv[2], "wb").write(d)
        sys.exit(0)
sys.exit("no section without file data")
