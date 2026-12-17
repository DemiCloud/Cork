# Recording an installer

Status: `cork-install merge` and the report parser are implemented; the
recorder (`doszer record`) is not (design below, open questions at the end of Flow). For installers that `cork-install scan`
cannot read (own and DOS installers) and for the registry, INI and path
mapping that no static scan recovers (InstallShield scripts, MSI custom
actions).

## Idea

Run the real installer in the Windows 98 guest (doszer, headless) and diff
the machine before and after. The diff is the manifest. The recorder
observes behaviour only; it never reads Microsoft binaries.

1. Snapshot: file tree of the install volume (path, size, SHA-256), the
   registry (REGEDIT4 text), and every `*.ini` under the Windows directory
   and the game directory.
2. Run the installer with scripted input (`[meta] input`, a keystroke/click
   script stored as provenance, never executed by the replayer).
3. Snapshot again and diff.

The recorder is part of doszer (it owns the guest); the pure data steps
(shortcut parsing, merge) are in `cork-install`.

## Flow

`doszer record` reuses `doszer install` (guest, `[install] input`, each `[[install.step]]` exec,
`WAITEXE`), so the input script may use keys and the host mouse commands
(`(mouse:X,Y)`, `(click)`). Per run:

1. Boot a copy of the prepared Windows 98 image; take the baseline: file
   tree of `C:`, `*.ini`, and the registry dumped through `w9xreg` (the
   same reader `doszer install` uses for its change list).
2. Run the `[[install.step]]` execs in order with the `[install]` input;
   wait for the installer process to end.
3. Take the same snapshot and diff. Files: added or changed paths with
   SHA-256. Registry: every added or changed value, with a wider filter
   than the install summary's `registryAdded` (which keeps application
   keys only); the volatile set below is dropped afterwards. INI: per key.
   Shortcuts: new `.lnk` files under the Start menu, parsed by
   `cork-install`'s `shortcut` package.
4. Repeat from a fresh copy for `--runs N` (default 2) and keep only what
   every run produced with equal values.

The report is written with `cork-install`'s `record` package, so the
format has one implementation.

Limits: an installer that spawns the real setup and exits (its first
process ends within seconds, nothing changed) makes step 2 return early;
the step's `wait_for` (the follow-on process's file name) is the fix
(doszer `spec/MANIFEST.md` 5.14). A program that
renders a permanently black screen under the guest cannot be driven by
screenshot-guided input.

## Open questions

- **What is `${root}`?** The guest installs to a Windows path
  (`C:\Program Files\Example`) while the replay root is a cork directory.
  Options: (a) the recorder takes the longest common directory of the
  new files, and `${root}` is that path, so `to` paths are relative to it;
  (b) the manifest names the root (`[meta] root = "Program Files/Example"`)
  and the recorder only checks it; (c) the user passes `--root` and the
  recorder fails when no new file is under it. (a) needs no input but
  guesses wrong for installers that also write to `Windows\System` or a
  second drive directory; (c) is exact and costs one flag. Undecided.
- **Where do non-root files go?** DLLs in `Windows\System`, fonts: dropped,
  kept under a `system/` prefix, or listed in the merge report only.
- **Run count default.** 2 doubles the time of a 5-minute install; 1 keeps
  timestamps and random ids in the report.

## Recording report

The recorder writes a TOML report. It is not a manifest: it holds
observations, including ones the manifest must not contain.

```toml
[meta]
input = "..."            # the script that drove the installer
runs = 2                 # runs that agreed

[[file]]                 # new or changed files under the game directory
path = "game/data.pak"   # installed path, slash-separated, relative to root
size = 1234
sha256 = "..."           # 64 lowercase hex

[[reg]]                  # one REGEDIT4 value, as the registry diff gives it
key = "HKEY_LOCAL_MACHINE\\SOFTWARE\\Example\\Game"
name = "InstallDir"
type = "sz"
value = "${root}"

[[ini]]                  # one key of a changed INI file
file = "WINDOWS/example.ini"
section = "Game"
key = "Path"
value = "${root}"

[[shortcut]]             # from a new Start menu .lnk
name = "Example Game"
target = "game/example.exe"
args = ""
workdir = "game"

[[deleted]]              # files present before, gone after (temp)
path = "game/setup.tmp"
```

`${root}` stands for the install directory; the recorder rewrites every
occurrence of it in values, as install does for registry files.

## Rules

- **Two runs must agree**: record twice from the same clean state and keep
  only operations present in both with equal values (drops timestamps,
  random IDs). `--runs 1` is allowed and says so in `[meta] runs`.
- **Volatile registry set** is dropped: `Uninstall` keys, `MRU` and
  `RecentDocs` keys, `Explorer\Streams`, `Installer\` bookkeeping, `Shell
  Folders` caches, and anything under `HKEY_USERS` or `HKEY_CURRENT_USER`
  that is per-user data (not application settings under `Software\<vendor>`).
- **Placeholders**: any recorded value (registry, INI, shortcut argument)
  equal to a string typed by `[meta] input` becomes `${name}`, with `name`
  taken from the input script's label for that field, else `input1`, `input2`.
  This catches CD keys, serials and user names without heuristics. Values
  matching the volatile patterns are dropped, not turned into placeholders.
- **Windows 98 outcome is the truth**: conditionals are resolved by the run
  (see Manifest, Conditionals).
- **Deleted files** go to `cleanup` only when the merged manifest also writes
  them; otherwise they are ignored.

## Merge with scan

`scan` supplies the complete file list (hashes, disc paths); the recorder
supplies `to` paths, registry, INI and shortcuts. `cork-install merge` takes
the scan listing and a report and produces the manifest:

- `[[file]]` matched by SHA-256 to a disc file: `from` is the disc path, `to`
  the installed path. This also fixes the `game/<archive name>` mapping that
  `scan` guesses.
- no match: the installer compressed or generated the file. It is listed in
  the merge report, not in the manifest; the game needs an extractor for
  that format, or the file is a log/temp file to drop. Contents are never
  embedded (manifest rule).
- `[[reg]]`, `[[ini]]`, `[[shortcut]]` are copied; `[meta] start` comes from
  the first shortcut whose target is under the game directory.
- `[[skip]]`: redistributables, as `scan` reports them.
- The result is validated with the manifest validator before it is written.

DOS installers have no registry, so for them the recording is only the path
mapping.

## Commands

- `doszer record -d DISC --exec PROG --input SCRIPT [--runs N] OUT` runs the
  installer and writes the report.
- `cork-install merge SCAN-LISTING REPORT` writes the manifest.
- `doszer replay --record ...` chains scan, record, merge and replay.
