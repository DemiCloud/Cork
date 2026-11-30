# DOSBox Pure constraints

What the runtime can rely on. Verified against DOSBox Pure 1.0 Preview 8
(`codeberg.org/schelling/dosbox-pure`) unless marked **unverified**. Re-check
these against the source when the pinned version changes.

## Why not an NT or Linux runtime

| Fact | Source |
|---|---|
| IDE is built with the ATAPI CD-ROM only. `IDEATADevice` (hard disks) needs `C_DBP_ENABLE_IDE_ATA`, which `include/config.h` doesn't define (it defines `C_DBP_ENABLE_IDE`). The code, from DOSBox-X, is present. | `src/hardware/ide.cpp`, `IDE_SetupControllers`; `include/config.h` |
| Hard disks (an OS image as C:, the synthesized D:) are therefore reachable only through BIOS INT 13h. Windows 9x copes with this (compatibility mode); NT-class kernels and Linux need a protected-mode disk driver and see no disk. | as above |
| Saves record INT 13h sector writes (`.sav` diffs) and C: file changes (`.pure.zip`). A kernel that bypasses the BIOS has nowhere persistent to write. | `src/ints/bios_disk.cpp`, `differencingDisk` |

A DOS-hosted runtime avoids all of this: it does file I/O through INT 21h
on DOSBox Pure's own DOS drives, and C: changes land in the content's
`.pure.zip` save as for any DOS game.

## The machine

| Topic | Fact | Source |
|---|---|---|
| CPU | Up to Pentium MMX (`dosbox_pure_cpu_type`: `pentium_mmx`). No CMOV, no SSE. | `core_options.h`; `src/cpu/cpu.cpp` |
| Memory | `dosbox_pure_memory_size` up to 1024 MB; 16 MB by default. Set per game through `DOS.YML` `mem_size`. | `core_options.h`; `dosbox_pure_run.h`, `DOSYMLLoader` |
| Video | `video_card` choices include `svga_s3_trio` and `generic_svga`; VESA BIOS. **Unverified:** VBE version and linear framebuffer details. | `DOS.YML` keys in doszer's AGENTS.md |
| Sound | SB16 by default (`sound_card`), ports and IRQ configurable; OPL; GUS optional. | `dosbox_pure_run.h`, `DOSYMLLoader` |
| Input | Keyboard, mouse (INT 33h), joystick port; gamepads map onto these. | `dosbox_pure_pad.h` |
| Power-off | An APM power-off resets the core and closes it under `menu_time` 0. A DOS program can also simply exit; doszer's archives end the session when the program ends. | `dosbox_pure_libretro.cpp`, `DBP_OnBIOSPoweroff` |

## DOS services

- DOSBox's DOS is not MS-DOS: INT 21h is DOSBox's own implementation.
  **Unverified:** long file name (LFN, INT 21h AX=71xxh) support, and which
  INT 21h functions are missing. Win32 games use long names, so this
  matters: the loader may have to map them itself.
- **No built-in DPMI server** (DOSBox provides XMS/EMS, not DPMI; check that
  DOSBox Pure hasn't added one). The runtime brings its own: HX's HDPMI32,
  or CWSDPMI. See `prior-art.md`.
- No threads. Win32 games create threads (audio, timers), so the runtime
  needs its own scheduler, driven by the PIT or RTC interrupt.

## doszer facts that apply

doszer's `AGENTS.md` ("DOSBox Pure facts") is the reference for archive
behaviour: parent markers and chains, `AUTOBOOT.DBP`, `DOS.YML` (hardware
keys, `run_input`), the `.pure.zip` save, the start menu.
