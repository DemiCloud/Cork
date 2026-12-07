# DOSBox Pure constraints

What the runtime can rely on. Verified against DOSBox Pure 1.0 Preview 8
(`codeberg.org/schelling/dosbox-pure`, commit 519226d, 2026-11-06) unless
marked **unverified**. Re-check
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
| CPU | Pentium (`cpu_type = generic_pentium`, the best available): CPUID "GenuineIntel", EAX 0x513 (family 5, model 1, stepping 3), EDX FPU, TSC, CMPXCHG8B; **no MMX** (`C_MMX 0` in `include/config.h`, so `generic_pentium_mmx` is rejected), **no CMOV bit**. RDTSC implemented. | `src/cpu/cpu.cpp` `CPU_CPUID`; `include/config.h`; `dosbox_pure_run.h` `ProcessKey`; `src/cpu/core_normal/prefix_0f.h` |
| Memory | `dosbox_pure_memory_size` up to 1024 MB; 16 MB by default. Set per game through `DOS.YML` `mem_size`. | `core_options.h`; `dosbox_pure_run.h`, `DOSYMLLoader` |
| XMS | XMS 3.00, on by default (EMS too). Function 89h (allocate >64 MB) masks the size to 16 bits and falls through to 09h: one XMS block is at most 64 MB. | `src/ints/xms.cpp`; `src/dosbox.cpp` |
| Video | `svga_s3` (S3 Trio64, default) reports VBE 2.0; `vesa_oldvbe` reports 1.2. Linear framebuffer at 0xC0000000 unless `vesa_nolfb`. 4F0Ah (protected-mode interface) implemented. Modes: 0x101 640x480x8, 0x103 800x600x8, 0x110/0x111 640x480x15/16, 0x112 640x480x32, 0x113/0x114 800x600x15/16. DOS.YML `video_card` `svga_s3_trio` and `generic_svga` both map to `svga_s3`. | `src/ints/int10_vesa.cpp`; `src/ints/int10.h` (S3_LFB_BASE); `src/ints/int10.cpp` (4F0Ah); `src/ints/int10_modes.cpp`; `dosbox_pure_run.h` |
| Sound | SB16 reports DSP 4.05. Auto-init 8- and 16-bit DMA (1Ch, 90h, Bxh/Cxh, D9h/DAh), 41h sample rate, 48h block size handled. Defaults 220h, IRQ 7, DMA 1, HDMA 5 (DOS.YML `sound_port`, `sound_irq`, `sound_dma`, `sound_hdma`). A `BLASTER` variable is set. | `src/hardware/sblaster.cpp`; `src/dosbox.cpp`; `dosbox_pure_run.h` |
| Timers | PIT channel 0 takes any divisor 1-65536 (1193182/div Hz), reprogrammable at any time. RTC periodic interrupt (IRQ 8, register A rate) emulated. Either can drive a thread scheduler. | `src/hardware/timer.cpp` `write_latch`; `src/hardware/cmos.cpp` `cmos_timerevent` |
| Input | Keyboard, mouse (INT 33h), joystick port; gamepads map onto these. | `dosbox_pure_pad.h` |
| Mouse | INT 33h broadly implemented, including 0Ch (event handler), 0Bh (motion counters), sensitivity. | `src/ints/mouse.cpp` `INT33_Handler` |
| Power-off | An APM power-off resets the core and closes it under `menu_time` 0. A DOS program can also simply exit; doszer's archives end the session when the program ends. | `dosbox_pure_libretro.cpp`, `DBP_OnBIOSPoweroff` |

## DOS services

- DOSBox's DOS is not MS-DOS: INT 21h is DOSBox's own (`src/dos/dos.cpp`,
  `DOS_21Handler`).
- **No long file names.** AH=71h returns AX=7100h with CF set, "not
  supported". Zip drives show long names under 8.3 names DOSBox Pure makes
  up. The runtime maps names itself (`longnames.md`).
- File-layer functions present: 36h, 3Ch-47h, 4Eh/4Fh, 56h, 57h, 5Ah, 5Bh,
  67h, 68h, 6Ch. **5Ch (record locking) always fails** with "invalid
  function". 73h (FAT32) is absent.
- **The PSP handle table holds 20 files.** Win32 games open more (Betrayal in
  Antara failed with DOS error 4 and crashed on the unchecked result). The
  loader calls AH=67h with BX=128 at startup (`loader.c`).
- **Unhandled functions above 6Ch fail silently**: `default` zeroes AL only,
  leaves CF clear, logs nothing. Don't detect features by calling them.
- **No DPMI server** (no INT 2Fh 1687h handler, no DPMI code). The runtime
  brings HDPMI32 (`prior-art.md`).
- No threads. Win32 games create threads (audio, timers), so the runtime
  needs its own scheduler, driven by the PIT or RTC interrupt.

## doszer facts that apply

doszer's `AGENTS.md` ("DOSBox Pure facts") is the reference for archive
behaviour: parent markers and chains, `AUTOBOOT.DBP`, `DOS.YML` (hardware
keys, `run_input`), the `.pure.zip` save, the start menu.
