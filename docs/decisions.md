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
- **Ship it as a parent `.dosz`**, with games as children (`doszer.md`).
- **Clean implementation**: documentation, Wine and observed behaviour, never
  Microsoft's binaries (`legal.md`).
- **Order:** census, then HX as the ceiling, then build.
