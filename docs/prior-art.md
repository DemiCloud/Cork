# Prior art and references

Facts marked **check** are from memory and need confirming before anything
depends on them.

## HX DOS Extender

- Japheth's DOS extender. It runs some Win32 console programs and some
  DirectDraw/GDI programs on plain DOS: a PE loader, a DPMI host (HDPMI32),
  and Win32 DLL emulation (DKRNL32, DUSER32, DGDI32, DDDRAW, DSOUND, ...).
- Closest existing thing to this project's goal. Phase 1 tests it on real
  games in DOSBox Pure.
- Source: github.com/Baron-von-Riedesel/HX (active; last push 2026-11-25).
  No licence file: the docs call it freeware; HDPMI "may be used for any
  purpose" (`Src/HDPMI/HDPMI.TXT`); DOSX, EDITPE, JHDPMI are public domain.
  The runtime package's `HXRT.TXT` (release v2.24, section 8): "freeware
  and may be used for any purpose ... can be freely distributed with any
  application."
  This project reads HX as a reference and copies none of it
  (`decisions.md`); HDPMI32 ships beside the runtime as a separate binary.
- Assembly (JWasm/JWlink). Coverage (`SrcEmu/*.DEF`): KERNEL32 588 exports,
  USER32 330, GDI32 213, WINMM 83.
- How it works (notes T23-T28 in `.scratch`): PE loader allocates through
  DPMI 0501h/0504h; preemptive threads on the RTC (1024 Hz, 20 ms slice);
  DDRAW is software over a VESA LFB (IDirectDraw 1-7); DSOUND runs over its
  WINMM waveOut, which drives the SB16 through SB16.DLL; file APIs try the
  long-name calls, then pass the long name to the 8.3 call (no mapping).
- HDPMI: DPMI 0.9 plus much of 1.0; 4088 MB client address space; `-x`
  caps reported free memory (256 MB default). Lists DOSBox >= 0.70 as
  compatible (`HDPMI.TXT`).

## Wine

- Win32 API implementation, LGPL 2.1. Its user-mode DLLs (user32, gdi32,
  ddraw, dsound, winmm, kernelbase) are written over its ntdll and a Unix
  side (drivers such as winex11, winealsa).
- Here, the candidate source of API behaviour: either reuse its DLLs over a
  new DOS side (files through INT 21h, VESA, SB16, a scheduler, memory), or
  use them as the readable reference for a smaller implementation.
- Its conformance tests (`dlls/*/tests`) are written for NT: kernel32's
  heap, time and TLS tests call `Nt*`/`Rtl*` directly, and Win9x appears only
  in a few `broken()` results. They won't run unchanged on Windows 98: mine
  them for cases (`test_CreateFileA`, `test_FindFirstFileA`,
  `test_GetTickCount`, ...) and write our own small tests.

## DPMI and DOS extenders

- DPMI 0.9 specification (DOS Protected Mode Interface).
- HDPMI32 (HX), CWSDPMI (DJGPP): DPMI hosts a runtime could bring along.
- DOS/4GW, PMODE/W: the extenders DOS games already use under DOSBox Pure,
  so DPMI-style protected mode is known to work there.

## Documentation

- PE/COFF specification (Microsoft, public).
- Win32 SDK and DirectX SDK documentation (DirectX 3 to 6 era for the first
  targets).
- VESA BIOS Extensions (VBE) 2.0/3.0 specifications.
- Sound Blaster 16 hardware programming documentation.

## Considered and set aside

| Option | Why not |
|---|---|
| ReactOS image | No ATA in DOSBox Pure: no disk after boot. Slow on an emulated Pentium; Wine-level compatibility anyway. |
| Linux + Wine image | Same disk problem: game only on an ATAPI ISO, no saves. Needs an i586 userland. |
| Other libretro cores | Bochs has IDE but is slow, old and has no `.dosz` support; DOSBox-SVN has no IDE disks; DOSBox-X's libretro port is believed abandoned (**unchecked**, T10); 86Box, PCem, QEMU have no libretro core (**unchecked**). |
| A Windows 9x clone | Years of work (VxDs, 16-bit Windows, thunking, shell); risky legally if built from Microsoft's binaries. |

## Related projects

Not used as a source. Listed so nobody mistakes them for Cork.

- **uwin** (Rust, WIP): Win32 runtime aimed at games from about 1999. Runs
  x86 code through a static recompiler with an interpreter fallback, so it
  targets non-x86 hosts; Cork runs guest code natively under DPMI. No
  licence file at the time of checking, so its code cannot be reused.
  Its crate split (core layer plus per-DLL crates) is a reasonable layout
  pattern. Not read for API behaviour (unknown provenance).
- **retrowin32**, **RetroTick**, **Boxedwine**: same space, not examined.
