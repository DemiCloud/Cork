# Data

Measurements that set the runtime's scope. Empty until phase 0
(`docs/plan.md`).

No game files here: only what is measured from them (names, imports,
results). Game executables and archives stay outside the repository.

## Planned layout

- `census/<game>.toml`: one game's measurements: title, executables, each
  executable's imports (`dll`, function name or ordinal), DirectX version,
  threads used.
- `census/summary.csv`: function, DLL, number of games importing it.
- `hx/<game>.toml`: phase 1 results under HX (starts, video, sound, input,
  failure and where).
