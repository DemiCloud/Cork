# Data

Measurements that set the runtime's scope (`docs/plan.md`).

No game files here: only what is measured from them (names, imports,
results). Game executables and archives stay outside the repository.

## Layout

- `census/<game>.toml`: one game's measurements: title, executables, each
  executable's imports (`dll`, function name or ordinal), DirectX version,
  threads used.
  Keys: `files`, `long_names`, `long_name_examples` (from `-tree`), then one
  `[[exe]]` per file with `path` (relative to the game folder), `format`
  (`pe` or `ne`), machine, subsystem, `threads`/`ddraw`/`dsound`, and
  `imports` (`dll` with `name` or `ordinal`, `delay`).
  Optional top-level `installer` (`-installer` flag): `none` (no installer),
  `own` (game's own setup), `cab` (plain MS CAB), `installshield` (ISc),
  `is3` (16-bit IS3 `.Z`), `inno`, `wise`, `other`. Drives extractor priority
  (`docs/install.md`).
- Per-game files (`census/*.toml`, `census/summary-games.csv`) are not
  committed (gitignored); regenerate them with `tools/census` from your own
  game files. Only the two aggregate CSVs below are tracked.
- `census/summary.csv`: DLL, function, number of games importing it. Only
  what the runtime must provide: imports from DLLs a game ships are left out.
- `census/summary-dlls.csv`: per system DLL, distinct functions and games.
- Made with `tools/census` (to move into doszer); run on a game's own
  files only, never on bundled Microsoft DLLs.
- `manifests/<game>.toml`: install manifests (`docs/install.md`), tracked.
  File names, sizes and hashes only, no game content. `MDK.toml` sets
  `[meta] disc = true` and copies `MISC/FONTE.FTI` to `MDKFONT.FTI`.
- `hx/<game>.toml`: phase 1 results under HX (starts, video, sound, input,
  failure and where).
