# Fit with doszer

doszer (`../doszer`, the reference implementation of the DOSZ Manifest
Specification) builds `.dosz` archives for DOSBox Pure. This project would be
one of its **runtimes**.

## doszer's runtimes, as agreed (2026-11-30, not yet implemented)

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

- A **parent `.dosz`** holding the loader, the DPMI host and the runtime's
  DLLs, with a `RUNTIME.TOML` in its root. This is the shell model, not the
  OS image model: no system-directory image, nothing to install.
- A game is a **child archive**: its parent marker names the runtime's
  archive, and its `AUTOBOOT.DBP` line 1 runs the loader with the game's
  executable. DOSBox Pure layers the two (parent chain), so the game sees
  the loader on C:.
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
