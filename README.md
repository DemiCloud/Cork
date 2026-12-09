# Cork

An open-source runtime for a subset of Win32 that is enough for many
Windows 9x games, running on DOS under
[DOSBox Pure](https://github.com/schellingb/dosbox-pure). One archive, no
Windows install.

Cork is pre-release (version in `VERSION`). Expect gaps.

## How it works

- `src/stub`: `DPMI.COM`, a 16-bit DOS program that enters 32-bit protected
  mode through HDPMI32 and loads the loader.
- `src/loader`: the loader and the Win32 subset (KERNEL32, USER32, GDI32,
  DirectDraw, DirectSound, ...) as built-in functions. It loads a PE
  executable, binds its imports to those functions and runs it.
- The product is `Cork.dosz`, a doszer shell that a
  game archive is combined with.

Scope comes from data: a function is implemented because a measured game
imports or calls it (`data/`), not because Windows has it.

## Build

Requirements: `zig`, `python3`, `make`, a host C compiler (for unit tests).

```
make -C src/stub dosz      # build src/stub/build/Cork.dosz
make -C src/loader unit    # host unit tests
make -C src/loader test    # boot test in DOSBox Pure (needs doszer's probe)
```

Guest code targets a Pentium without MMX, CMOV or SSE.

## Documentation

- `docs/`: goals, constraints, decisions, designs.
- `docs/legal.md`: how the project keeps its output free to redistribute.
- The project wiki lists tested games and the status of each Win32 contract.

## Clean implementation

Cork is written from public documentation, Wine's source and observed
behaviour. No Microsoft binary is read, disassembled or shipped, and no game
files are included in this repository.

## Licence

LGPL-2.1-or-later, see `COPYING`. `third_party/hx/` is the unmodified HX
DPMI host (HDPMI32), redistributable under its own terms; see
`third_party/hx/README.md`.
