# AGENTS.md

Cork: a completely open-source runtime for a subset of Win32 APIs that
happens to be sufficient for many Windows 9x games, running on DOS under
DOSBox Pure. Read `README.md` and `docs/` first.

## Collaboration philosophy

Agents are expected to use independent technical judgment, not passive
agreement. When a different approach fits the specifications (PE/COFF,
DPMI, VBE, Win32 behaviour on Windows 98) or the project's goals better,
say so and argue for it.

## Ground rules

- **Never read, disassemble or decompile Microsoft binaries** (KERNEL32.DLL,
  USER32.DLL, DDRAW.DLL, VMM32.VXD, DirectX redistributables bundled with
  games, ...), and never paste output derived from them here. Work from
  public documentation, Wine's source (LGPL), the API's declarations, and
  behaviour observed by running test programs. See `docs/legal.md`.
- **HX is a reference, not a source.** Read it to learn; don't copy its code
  (no FOSS licence). Wine code may be reused (same licence).
- **Scope comes from data.** Implement a function because a measured game
  imports or calls it (`data/`), not because Windows has it.
- **Check behaviour against real Windows 98**, running in DOSBox Pure through
  doszer's headless probe: same test program on both, compare output.
- **Verify DOSBox Pure behaviour against its source**, not forum posts. Cite
  the file and function. A checkout is in `../doszer/thirdparty/dosbox-pure`.
- **Guest code runs on an emulated Pentium (no MMX, DOSBox Pure builds with `C_MMX 0`)**: no CMOV, no SSE. Build with
  `-mcpu=pentium` (zig) and check output with `objdump -d`.
- **Independent of doszer at run time.** doszer may package the runtime as a
  shell; nothing in the runtime may need doszer.

## Git workflow

- **Commit locally after every meaningful change**: docs, decisions, code,
  tests, build changes. Run the tests first once there are any; don't commit
  failing tests.
- **Never push** unless asked. Releases are built and tested locally with
  `tools/release` (CI only runs unit tests and a build); `--publish` tags,
  pushes the tag and creates the GitHub release.
- Conventional commits: `feat:`, `fix:`, `refactor:`, `docs:`, `build:`,
  `test:`, `chore:`.
- New source files start with `SPDX-License-Identifier: LGPL-2.1-or-later`.

## Local models

Reading-heavy research and small code tasks go to a local Ollama model
through `../local-agent` (see its README).

- Tasks are `### <id>:` sections in `.scratch/README.md`. Keep them narrow:
  name files, line ranges and greps. Split anything that needs more than a
  few hundred lines of reading.
- Queue: append `TASK [flags]` to `.scratch/queue.txt`, run
  `../local-agent/queue.sh .scratch/agent.toml`. Results: `.scratch/notes/`,
  status in `.scratch/done.txt`.
- Every quoted line is checked automatically; claims are not. Spot-check the
  claims a decision rests on before promoting anything to `docs/`.

## Privacy

- No real names, personal email addresses, home paths or hostnames in
  anything committed. Use placeholders (`Example Game`, `example.com`,
  `/path/to/system`).

## Layout

- `docs/`: goals, constraints, decisions, designs (`longnames.md`).
- `data/`: measurements (census), no game files.
- `.scratch/`: gitignored agent work area (notes, proposals, draft tools).
- `.wiki/`: gitignored, its own git repo (no remote). Win32 contract status in `Win32-Contracts.md`; update it when a contract changes status.

## Status

Phase 2. Boot chain works in DOSBox Pure: `src/stub` (DPMI.COM, 16-bit
asm) enters 32-bit mode through HDPMI32 and loads `src/loader` (C, flat
model) at 0x60000000, which loads a PE (`src/tests/hello`), binds its
KERNEL32 imports to built-in functions and runs it. `make test` in
`src/loader` runs the chain headless (`EXPECT=` string). Census tool:
`tools/census`; one game measured (`data/census`). See `.scratch/STATUS.md`.

Low-level asm (descriptors, mode switches) is written by Claude; C with a
`make test` check delegates well. Review inline asm in delegated code:
registers changed by INT 21h/31h must be outputs or clobbers.
