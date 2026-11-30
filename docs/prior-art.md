# Prior art and references

Facts marked **check** are from memory and need confirming before anything
depends on them.

## HX DOS Extender

- Japheth's DOS extender. It runs some Win32 console programs and some
  DirectDraw/GDI programs on plain DOS: a PE loader, a DPMI host (HDPMI32),
  and Win32 DLL emulation (DKRNL32, DUSER32, DGDI32, DDDRAW, DSOUND, ...).
- Closest existing thing to this project's goal. Phase 1 tests it on real
  games in DOSBox Pure.
- **Check:** licence and source availability (believed freeware, with source
  published; a maintained continuation is believed to exist on GitHub), and
  whether it can be reused or extended, or only learned from.

## Wine

- Win32 API implementation, LGPL 2.1. Its user-mode DLLs (user32, gdi32,
  ddraw, dsound, winmm, kernelbase) are written over its ntdll and a Unix
  side (drivers such as winex11, winealsa).
- Here, the candidate source of API behaviour: either reuse its DLLs over a
  new DOS side (files through INT 21h, VESA, SB16, a scheduler, memory), or
  use them as the readable reference for a smaller implementation.
- Its conformance tests (`dlls/*/tests`) are a source of test programs to
  run on both real Windows 98 and this runtime.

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
| Other libretro cores | Bochs has IDE but is slow, old and has no `.dosz` support; DOSBox-SVN has no IDE disks; DOSBox-X's libretro port is believed abandoned (**check**); 86Box, PCem, QEMU have no libretro core (**check**). |
| A Windows 9x clone | Years of work (VxDs, 16-bit Windows, thunking, shell); risky legally if built from Microsoft's binaries. |
