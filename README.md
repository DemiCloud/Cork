# Cork

An open-source runtime for a subset of Win32 that is enough for many
Windows 9x games, running on DOS under
[DOSBox Pure](https://github.com/schellingb/dosbox-pure). Pre-release
(`VERSION`); expect gaps.

A DOS stub (`src/stub`) enters 32-bit mode through HDPMI32 and starts a
loader (`src/loader`) that runs a PE executable against built-in Win32
functions. The product is `Cork.dosz`, a [doszer](docs/doszer.md) shell.

## Build

Needs `zig`, `python3` and `make`.

```
make -C src/stub dosz     # src/stub/build/Cork.dosz
make -C src/loader unit   # host unit tests
make -C src/loader test   # boot test; needs doszer checked out at ../doszer
```

## More

Tested games, Win32 coverage and design notes are on the
[wiki](https://github.com/DemiCloud/Cork/wiki). Design and legal background
are in `docs/`.

No Microsoft binaries are read or shipped and no game files are included
(`docs/legal.md`).

## Related

- [cork-pack](https://github.com/DemiCloud/cork-pack): packs a game folder
  for the runtime, keeping its long file names.
- [cork-install](https://github.com/DemiCloud/cork-install): installs a game
  from its disc without Windows.

## Licence

LGPL-2.1-or-later (`COPYING`). `third_party/hx/` is the unmodified HX DPMI
host under its own terms (`third_party/hx/README.md`).
