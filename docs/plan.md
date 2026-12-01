# Plan

Each phase ends with a decision, recorded in `decisions.md`.

## Phase 0: import census (scope from data)

Measure what games actually need before writing a loader.

- Scan the executables (and their own DLLs) of local Win95/98-era test games:
  every import, by DLL and function, including imports by ordinal.
- Record per game: executable, imports, DirectX interfaces requested (from
  `DirectDrawCreate`/`DirectSoundCreate` use; deeper COM use only shows at
  run time), whether it uses threads (`CreateThread`), and its DirectX
  version.
- Output in `data/` (see `data/README.md`): one file per game, plus a
  frequency table across games.
- Tool: doszer's import census (doszer next step 11), drafted here in
  `.scratch/tools/T8`; until it lands in doszer, the draft runs directly.
- Decision: how many functions cover how many games. Does a shared runtime
  converge, or does each game pull in its own corner?

## Phase 1: HX on real games (the ceiling)

- Run a handful of the census games under HX in DOSBox Pure (a plain doszer
  archive with HDPMI32 and HX's DLLs alongside the game, started from
  `AUTOBOOT.DBP`).
- Record per game: starts, draws, sound, input, crashes, and where.
- Decision: extend HX, build on Wine's DLLs, or write a minimal
  implementation, using HX and Wine as references.

## Phase 2: loader prototype

- A PE loader on a DPMI host: relocations, imports, TLS, the
  `kernel32` basics (memory, files over INT 21h, time).
- Target: Win32 console test programs give the same output as on real
  Windows 98 (compared through doszer's headless probe). The test programs
  are our own, with cases drawn from Wine's tests (which assume NT).

## Phase 3: first game

- Pick the census game with the smallest import set that uses DirectDraw and
  DirectSound.
- Window and message loop on one fullscreen surface, DirectDraw (surfaces,
  palettes, blits, flips) over VESA, DirectSound over the SB16, a scheduler
  for its threads, input from the keyboard and mouse.
- Target: playable start to finish in DOSBox Pure, built with doszer as a
  child of the runtime archive.

## Phase 4: grow by game

- Add games in census order (most shared imports first). Each addition
  extends the runtime, and every earlier game is re-checked (probe
  screenshots as regression tests).
- Settle the runtime manifest and tags with doszer's specification.

## Open questions

- Long names: none in DOSBox Pure; the runtime maps them (`longnames.md`).
- DPMI host: HDPMI32 (freeware, any purpose; shipped as a separate binary).
- Toolchain: zig cc (`-target x86-windows-gnu -mcpu=pentium_mmx`, `.def`
  exports, subsystem forced to 4.0, `-nostdlib`: zig's default UCRT doesn't
  exist on Windows 98). The loader's own entry from DOS is open.
- Licence: decided, LGPL-2.1-or-later (`decisions.md`).
- Performance budget: what an emulated Pentium MMX can do for a 640x480 8-bit
  game at full speed on a Steam Deck.
- Which games are the first targets (census output plus what testers ask
  for).
