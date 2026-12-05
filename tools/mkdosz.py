#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""usage: mkdosz.py OUT.dosz DIR

Zip DIR as a .dosz per the DOSZ manifest spec section 8: entries sorted by
UTF-8 path, 1980-01-01 timestamps, no extra fields, no directory entries,
and DOSZ.TOML padded to a multiple of 4096 bytes.
"""
import os, sys, zipfile

def pad(data):
    n = len(data) % 4096
    if n == 0:
        return data
    need = 4096 - n
    if need < 2:
        need += 4096
    return data + b"#" + b" " * (need - 2) + b"\n"

def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__.strip().split("\n")[0])
    out, src = sys.argv[1:]
    files = {}
    for d, _, names in os.walk(src):
        for n in names:
            p = os.path.join(d, n)
            files[os.path.relpath(p, src).replace(os.sep, "/")] = p
    if "DOSZ.TOML" not in files or "RUNTIME.TOML" not in files:
        sys.exit("mkdosz: DOSZ.TOML and RUNTIME.TOML are required")
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in sorted(files, key=lambda s: s.encode()):
            data = open(files[name], "rb").read()
            if name == "DOSZ.TOML":
                data = pad(data)
            zi = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            zi.external_attr = 0
            zi.create_system = 0
            zi.compress_type = zipfile.ZIP_DEFLATED
            with z.open(zi, "w") as f:
                f.write(data)
            # zipfile forces 0o600<<16 onto a zero value while writing; the
            # central directory is written at close, so reset it here.
            zi.external_attr = 0

main()
