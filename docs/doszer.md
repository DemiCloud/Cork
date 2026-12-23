# Fit with doszer

## What doszer, a dosz and the manifest are

- A **dosz** is a zip archive DOSBox Pure loads as content. It is the
  artefact: files, plus optional `DOS.YML`/`AUTOBOOT.DBP` that DOSBox Pure
  itself reads. Anything a game needs at run time lives in the dosz.
- The **DOSZ manifest** (`DOSZ.TOML`) is a build recipe: how to assemble a
  dosz from source files. It is not read by the emulator or by this runtime.
- **doszer** is the reference implementation of the manifest and a build
  tool, plus a headless probe we use for testing. It is not a launcher, a
  runtime or a configuration service.
- Consequence: settings such as memory size are properties of the dosz
  (a `DOS.YML` inside it), not requests to doszer. A manifest key may emit
  such a file at build time, but the dosz is what carries it. cork asks
  nothing of doszer at run time.
- Cork's `RUNTIME.TOML` carries `[machine] mem_size = 262144` and `cpu_type = "generic_pentium"` (DOSBox Pure's `auto` is a 486DX) (spec 13.3);
  `doszer build` merges it into each game's `DOS.YML`. A `DOS.YML` inside the
  shell is never read (DOSBox Pure reads it from the loaded game dosz), so
  rebuild the game dosz after changing it. At the default 16 MB the heap runs
  out and games that ignore a NULL `LocalAlloc` (Neverhood) corrupt the IVT.

doszer (`../doszer`, the reference implementation of the DOSZ Manifest
Specification) builds `.dosz` archives for DOSBox Pure. This project is
one of its **runtimes**.

## doszer's runtimes, as agreed (2026-11-30; spec section 13)

- Runtimes: built-in DOS (implicit), shell (a Windows 3.x archive), OS image
  (Windows 9x VHD or IMG).
- A runtime is named, and the name is the contract. A runtime manifest,
  `RUNTIME.TOML` (never `DOSZ.TOML`), records its name, the platform tags it
  provides, its licence, and how it was made: a recipe (an unattended
  install from the user's media) or an `[image]` with a SHA-1 (a prebuilt,
  free runtime).
- A game declares `[runtime] name` and `needs`.
- Standard names and tags in the specification: DOS (`dos`), Windows 3.1
  shell (`win31`, `dos`), Windows 95 (`win95`, `dos`), Windows 98 (`win98`,
  `win95`, `dos`). Other names are allowed but not interchangeable.

## Where this project fits

- A **shell**: an archive in the system directory holding the loader, the
  DPMI host and the runtime's DLLs, with a `RUNTIME.TOML` in its root. The
  shell model, not the OS image model: no disk image, nothing to install.
  doszer's export puts shells in the system (bios) directory.
- A game names it with the manifest's `shell` key (system-directory path,
  no extension; doszer `spec/MANIFEST.md`). DOSBox Pure layers the game's
  content over the shell and, when the shell starts, runs the first of
  `WINDOWS.BAT`, `AUTOEXEC.BAT`, `WINDOWS\WIN.COM` it finds in the content:
  the game's `WINDOWS.BAT` runs the loader with the game's executable.
  The shell zip is mounted on C: beneath the content (content files win).
  Verified: DOSBox Pure `dosbox_pure_run.h`, `RunShell` (`AddUnder`, and
  the `C:\WINDOWS.BAT`, `C:\AUTOEXEC.BAT`, `C:\WINDOWS\WIN.COM` order).
- The shell itself must not contain `WINDOWS.BAT`, or it would start in
  every game without one of its own.
- Its tag would not be `win95`: it provides only what has been implemented.
  Proposed: its own name and a tag such as `win32-min`, with the
  compatibility claim per game (the game's manifest records the runtime
  version it was tested on). To settle with the specification.
- doszer's `internal/platform` already reads PE headers (imports could be
  added there for the census), and its headless probe (`TestProbe`) runs
  content and saves screenshots: the harness for comparing this runtime
  against real Windows 98.

## Not this project

These stay in doszer:

- The Windows 98 SE unattended install recipe and the probe for it.
- Building a Win9x image straight from the CD's CABs instead of running
  Setup (deterministic, fast; risk: the state Setup generates, possibly
  VMM32.VXD).
- Probing whether DOSBox Pure works with `C_DBP_ENABLE_IDE_ATA` turned on
  (the only route to ReactOS or Linux runtimes; any change must come from
  upstream, which is the user's call to raise).

## What Cork.dosz declares

- `RUNTIME.TOML`: `name = "cork"`, `provides = ["win98", "win95", "cork"]`,
  `license = "LGPL-2.1-or-later"`, `version` (the `VERSION` file at the repo
  root, substituted into `@VERSION@` by `src/stub/Makefile`) and
  `redistributable = true` (so doszer may embed it with `--embed`). cork targets Windows 98 behaviour (`win98`
  implies `win95`), so doszer accepts games whose PE header asks for 4.0 or
  4.10. The custom `cork` tag marks it as a subset. It does not claim `win31`.
- Archive per spec section 8: sorted entries, 1980-01-01 timestamps, no
  directory entries or extra fields, `DOSZ.TOML` padded to 4096 bytes.
  `tools/mkdosz.py` writes it, so equal inputs give an identical file.
- No `WINDOWS.BAT` or `AUTOEXEC.BAT`: the game's archive supplies them.

## Crash dumps

A CPU exception in the guest (#DE, #UD, #SS, #GP, #PF) prints a dump to
stdout and writes `CORKCRSH.TXT` in the current directory, then exits with
code 3. Contents: registers, module+RVA of EIP, code bytes at EIP, return
addresses found on the stack (module+RVA; only the page holding ESP is
read), loaded modules, and the last 32 imports called. Resolve RVAs with
`objdump -d` on the game's own file. A shell that keeps the guest's save
(`doszer`: `guest/` in the run folder) therefore captures it.

## CORK.REG (registry preseed)

If `CORK.REG` exists in the current directory at run time, the loader reads it
(REGEDIT4 text) into the in-memory registry before the game's first registry
call: `[HKEY_...\path]` headers, `"name"="string"` (with `\\` and `\"`),
`"name"=dword:XXXXXXXX` and `@="default"`. Other lines (`hex:` etc.) are
ignored. Games that look up their install or CD drive in the registry need it.
It mirrors the `REGEDIT /S INSTALL.REG` step of a Win98 install package. The
registry is rebuilt from the file on every run and never saved back (the OS
side is read-only). Under `START` the game sees the dosz content as D: and the
CD as E: (see the drive view below), so a Cork copy says `"Data Drive"="E:\\"`
and install paths on D:.

## Shell commands (unmodified WINDOWS.BAT)

The shell runs the game's own `WINDOWS.BAT`. `REGEDIT.COM`, `START.COM` and
`RUNDLL.COM` are copies of the stub; the loader reads the program name
(`src/loader/cmd.c`). `REGEDIT /S file` records the path in `C:\CORK\REGS.LST`
(imported at the first registry use), `START /W prog` runs the program in the
directory the batch last `CD`ed to, `RUNDLL` is a no-op. The stub loads
HDPMI32 (`C:\CORK\HDPMI32.EXE -r`) when no DPMI host is present and appends
`;C:\` to PATH.

Windows 98 drive view (START only): the game's D: is the archive (DOSBox C:)
and E: the CD (DOSBox D:). Paths the game passes in are mapped and shortened
(`src/loader/names.c`, DBP 8.3 rule); GetCurrentDirectory maps back;
GetFullPathName is pure string work in the game's view.

## Host guard

`src/loader/guard.c` records the TSS descriptor, the TSS SS0 descriptor and the
TSS SS0 field at start and compares them on every import call. DOSBox Pure
aborts with `Stack segment not writable` (`cpu.cpp`, `CPU_Interrupt`) when SS0 is
damaged, and the next timer interrupt does it within a millisecond, so the
guard repairs the bytes first, then writes the usual dump (`host structure
overwritten`, was/now bytes, last imports) and exits with code 3. The dump is
also written to `C:\CORKCRSH.TXT` when the current directory is read-only.
Reading HDPMI's GDT/TSS from ring 3 page-faults on DOSBox Pure (it enforces
supervisor pages), so this watch is off by default; create `CORK.HST` (cwd or
`C:\`) to enable it.
Test: `make -C src/loader test PROG=GUARD.EXE EXPECT=overwritten`.

## Building a game with Cork (verified 2026-12-07 with Neverhood)

- Static: `doszer build --flatten --embed <source dir> out.dosz`, with
  `shell = 'cork/Cork'` in the source's `DOSZ.TOML`. Linked (no `--embed`)
  uses `system/cork/Cork.dosz` at run time.
- `--flatten` rewrites `.reg` files itself (doubled backslashes, values only,
  key names untouched); no hand-written `[[layout.rewrite]]` is needed.
- No `CORK.*` marker files belong in a shipped game. They are debugging
  switches (`CORK.E9`, `CORK.TRC`, `CORK.WDG`, `CORK.NUL`, `CORK.HST`, `CORK.SHT`: see `shot.md`).
  `CORK.TRC` may hold decimal seconds for the trace-mode watchdog
  (default 60, `0` disables it). Repeated trace lines (import calls, DirectDraw
  events) are thinned: the first 100 of each print, then one `#N` count per 200000.
- Memory size and CPU come from Cork's `RUNTIME.TOML [machine]` (256 MB,
  `generic_pentium`), merged into the game's `DOS.YML` at build time. Rebuild
  game dosz files after changing them.
- After changing the runtime, delete the game's `.pure.zip` save overlay: it
  layers over the dosz and can hold stale files and crash dumps.
