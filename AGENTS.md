# AGENTS.md

Guidance for AI coding agents working in this repository. Read `README.md`
and `docs/` first.

## Ground rules

- **Never read, disassemble or decompile Microsoft binaries** (KERNEL32.DLL,
  USER32.DLL, DDRAW.DLL, VMM32.VXD, ...), and never paste output derived
  from them into this repository or a session working on it. Work from
  public documentation, Wine's source (LGPL), the API's declarations, and
  behaviour observed by running test programs. See `docs/legal.md`.
- **Scope comes from data.** Implement a function because a measured game
  imports or calls it (`data/`), not because Windows has it.
- **Check behaviour against real Windows 98**, running in DOSBox Pure through
  doszer's headless probe (`TestProbe` in doszer's `internal/libretro`):
  run the same test program on both and compare screenshots and logs.
- **Verify DOSBox Pure behaviour against its source**, not forum posts. Cite
  the file and function. A checkout is in doszer's `thirdparty/dosbox-pure`.
- **Guest code runs on an emulated Pentium MMX**: no CMOV, no SSE. Set the
  compiler's target CPU to i586 explicitly.
- No commits or pushes to a remote: this repository has no upstream yet.

## Privacy

- No real names, personal email addresses, home paths or hostnames in
  anything committed. Use placeholders (`Example Game`, `example.com`,
  `/path/to/system`).

## Status

Planning. No code. Next step: `docs/plan.md`, phase 0.
