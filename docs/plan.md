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
  `tools/census`; until it lands in doszer, the draft runs directly.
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

- Done 2026-12-02: DPMI stub (HDPMI32), C loader, PE loading at the
  preferred base or relocated, imports bound to built-in KERNEL32
  functions; HELLO.EXE runs in DOSBox Pure.
- A PE loader on a DPMI host: relocations, imports, TLS, the
  `kernel32` basics (memory, files over INT 21h, time).
- Target: Win32 console test programs give the same output as on real
  Windows 98 (compared through doszer's headless probe). The test programs
  are our own, with cases drawn from Wine's tests (which assume NT).

## Phase 3: first game

- First game: Betrayal in Antara (census 2026-12-01: 207 functions from
  KERNEL32 97, USER32 58, WINMM 29, GDI32 18, VERSION 3, SHELL32 1,
  ADVAPI32 1; no DirectX; all files 8.3). It draws with GDI into one window
  with a 256-colour palette (`SetDIBitsToDevice`, `BitBlt`,
  `AnimatePalette`), plays MIDI streams and waveOut, and uses threads,
  critical sections and `timeSetEvent`. DirectDraw/DirectSound come with a
  later game.
- Window and message loop on one fullscreen 640x480x8 VESA surface, GDI
  palette drawing, WINMM MIDI and waveOut over the SB16 (and OPL), a
  scheduler for its threads and multimedia timers, keyboard and mouse.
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
