# dospe

A completely open-source runtime for a subset of Win32 APIs that happens to
be sufficient for many Windows 9x games.

It runs on DOS, so those games run in DOSBox Pure's built-in DOS: no Windows
licence, no OS image, and the stock libretro core (RetroArch, RetroDECK).
"dospe" is a working name.

Status: planning. No code yet. This repository holds the goals, the
constraints and the plan, so work can start from here later.

## Goal

A loader (`LOADER.EXE` or similar) that runs on a DPMI host under DOSBox
Pure's DOS. It loads a game's PE executable and provides the Win32 API
subset that game imports: KERNEL32, USER32, GDI32, WINMM, DDRAW and DSOUND
first. It draws to one fullscreen VESA surface and plays sound through the
SB16.

It ships as one ready-to-use file, `dospe.dosz` (`make` builds
`dist/dospe.dosz`; a tagged GitHub release attaches it). Drop it in the
system (bios) directory. It is a doszer runtime (a shell) providing
`win98`, `win95` and `dospe`; see `src/stub/runtime/RUNTIME.TOML`. A game's archive names the shell, and its
`WINDOWS.BAT` runs `LOADER.EXE GAME.EXE`. See `docs/doszer.md`.

## Why

- DOSBox Pure is the only libretro core that makes "one file, runs in
  RetroArch" work.
- It exposes hard disks only through BIOS INT 13h, with no ATA emulation, so
  ReactOS and Linux runtimes can't use its disks. See `docs/constraints.md`.
- Windows 98 works, but every user needs their own CD and licence, and an
  install or image recipe.
- Games don't need the 9x kernel. They need the API surface they import, and
  that can be measured. See `docs/plan.md`, phase 0.

## Non-goals

- A Windows 9x clone: no VxDs, no 16-bit Windows, no shell, no Plug and Play.
- Running anything. The scope is what measured games import, grown one game
  at a time.
- Direct3D or Glide, at least at first.
- Any code derived from Microsoft binaries. See `docs/legal.md`.

## Licence

LGPL-2.1-or-later (`COPYING`), the same as Wine.

## Documents

- `docs/plan.md`: phases, first steps, open questions
- `docs/constraints.md`: what DOSBox Pure provides, with source citations
- `docs/legal.md`: clean-implementation rules
- `docs/longnames.md`: how long file names work without DOS support
- `docs/doszer.md`: how this fits doszer's runtimes
- `docs/prior-art.md`: HX, Wine, DOS extenders, specs
- `docs/decisions.md`: what was decided and why
- `data/`: measurements (the import census), once collected
