# Decisions

## 2026-11-30: a DOS-hosted Win32 runtime, not an OS

From a discussion while planning doszer's runtimes.

- **DOSBox Pure is the core.** It's the only libretro core that delivers
  "one file, runs in RetroArch". Other cores were set aside (`prior-art.md`).
- **No ReactOS or Linux runtime** on the stock core: no ATA hard disks, so no
  disk after boot and no saves (`constraints.md`). Revisit if upstream ever
  enables ATA.
- **No Windows 9x clone.** Games need the API surface they import, not the
  9x kernel. Scope it by measuring imports and grow it one game at a time.
- **Host it on DOS.** It uses only INT 21h and INT 13h-backed drives, so it
  works on the stock core and C: changes save like any DOS game's.
- **Ship it as a shell** in the system directory; games name it with
  `shell` (`doszer.md`). (Corrected 2026-11-30: earlier text said parent.)
- **Clean implementation**: documentation, Wine and observed behaviour, never
  Microsoft's binaries (`legal.md`).
- **Order:** census, then HX as the ceiling, then build.

## 2026-12-01: licence LGPL-2.1-or-later

- The project is free software for everyone. LGPL-2.1-or-later is Wine's
  licence, so Wine code can be reused as is, with no licence mixing.
- Games are separate programs that load the runtime's DLLs; the LGPL puts
  no terms on them.
- HX has no FOSS licence file (freeware, "may be used for any purpose" for
  HDPMI). Its code is a reference only, never copied in. HDPMI32 ships
  beside the runtime as a separate binary: HX release v2.24's `HXRT.TXT`
  says the runtime "can be freely distributed with any application".
- Full text in `COPYING`. Source files carry an SPDX line:
  `SPDX-License-Identifier: LGPL-2.1-or-later`.

## 2026-12-01: long file names are the runtime's job

- DOSBox Pure has no long-name API, and HX doesn't map names
  (`longnames.md`).
- The runtime's file layer maps long names to arbitrary 8.3 names through a
  map file on C:. Shipped long-named files are renamed by a cork packing
  tool. cork does not depend on doszer for this, or for anything else at
  run time.

## 2026-12-01: compatibility is a list of tested games

- The runtime supports what tested games use, not Windows. A game is
  compatible when its `.dosz` has been tested on a runtime version; that
  list is the compatibility claim. Other games use another runtime (e.g. a
  Windows 98 image). Each added game widens the runtime.
- Unimplemented calls fail loudly (log the DLL and function, stop), so a
  game is either on the list or clearly not; no half-working states outside
  testing.
- The import census moves into doszer as a packaging feature (doszer
  `AGENTS.md`, next step 11): per-archive dependency lists in local
  metadata. cork's draft (`tools/census`) is its starting point.

## 2026-12-01: one packer, used by cork and doszer

- Shipped long names are mapped at pack time (`longnames.md`). The format
  and hash live in one Go module, the separate `cork-pack` repository (package
  `namemap`, command `cork-pack`). doszer imports it rather than re-implementing it,
  so the two can't drift. Moved to its own repository on 2026-12-02.

## 2026-12-04: Win16 (Windows 3.1) is deferred

- cork loads PE only. Win3.1 programs are NE: segmented 16-bit code, far
  pointers, Pascal calls, a different API (KERNEL/USER/GDI, many by
  ordinal). Supporting them means a second loader, LDT selector handling
  and 16-to-32 thunks. Wine's NE loader and 16-bit thunk code (LGPL) is the
  starting point if it is ever done.
- Most notable games shipped a DOS or Win32 version, and Win95-era hybrid
  CDs carry a 32-bit exe beside the 16-bit one. The games that need Win16
  are mostly casual, edutainment and Director 4 titles.
- Not promised. `census summary` writes `summary-games.csv` (`pe`, `ne`,
  `ne_only` per game). Revisit if `ne_only` games turn out to matter.

## 2026-12-09: installation is manifest replay, built in pure Go

- Users must not need Windows. Installer effects are recorded once as a
  data manifest (no game bytes, scripts or Microsoft code) and replayed on
  the host by a pure Go library (`install.md`). Pure Go because doszer
  builds with CGO_ENABLED=0 and allows no external programs; C or Rust
  would need cgo or a subprocess, and the shared module (`namemap`) is Go
  already.
- Running a real installer on Cork is the fallback and the recorder, not
  the main path.
