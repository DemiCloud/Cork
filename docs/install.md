# Installation

Goal: a user with a legally owned game disc, and no Microsoft software,
turns it into a playable `.dosz` archive. Cork supplies the runtime;
this document defines how the disc's installer is turned into data and
replayed.

## Principles

- **Users never need Windows.** Building an archive runs on the host (Linux,
  macOS, Windows) and uses only the disc and free tools.
- **Installers are described, not run.** A *manifest* records what an
  installer does to a clean machine. A *replayer* applies it to the files
  on the disc. Maintainers write manifests once per game; everyone replays.
- **Manifests are data.** They contain no game bytes, no installer scripts
  and no Microsoft code (see Exclusions). They may be published.
- **Fallback.** A game without a manifest can be installed by running its
  real installer on Cork (install mode); the run emits a manifest.

## Flow

User: insert disc → detect → select manifest by media identity → extract →
replay → pack (`cork-pack`, long names) → `.dosz`.

Maintainer: record an installer run (Cork install mode, or a Windows 98
guest once doszer can boot one) → draft manifest → review by hand → publish.
Both recorders emit the same format.

## Ownership

| Piece | Owner |
|---|---|
| Manifest schema, semantics, conformance vectors (this document) | cork |
| Replayer and extractors (pure Go library and CLI) | the tools module (today `cork-pack`, next to `namemap`) |
| Disc detection and mounting, user flow, archive assembly | doszer |
| Win98 recorder (file and registry diff to a draft manifest) | doszer, blocked until it boots a Win98 guest |
| Cork install mode (persist the registry and file delta) | cork runtime |

doszer imports the tools module, as it does for `namemap`.

## The replayer contract

A pure function: `(manifest, source tree via extractor) → (output tree,
INSTALL.REG, INI files)`. Another implementation conforms if it satisfies
this section and the conformance vectors.

- Pure Go, no cgo, no external programs. Output is deterministic: stable
  ordering, no timestamps.
- Every output path is relative and validated: reject `..`, absolute paths,
  drive letters, device names and names that fold to a collision.
- Source hashes are checked before anything is written. A mismatch fails
  the whole run.
- Placeholders must be resolved or the run fails. Unknown manifest keys are
  errors unless the manifest marks them optional. `[meta]` is ignored.
- `INSTALL.REG` is REGEDIT4. The writer's output matches doszer's
  `w9xreg.WriteReg` byte for byte on the same input (header, key and value
  order, escaping), so either side can read the other's file. The shared
  fixtures test this.
- Paths follow the Cork layout: content on C:, the disc on D:, install
  paths rewritten accordingly (`doszer.md`).

## Manifest

TOML, like `RUNTIME.TOML`. Sketch, not final:

```toml
schema_version = 1

[media]
label = "EXAMPLE_GAME"          # volume label
identity = "sha1:..."           # hash over a defined set of disc entries

[source]
extractor = "installshield"     # or "cab", "inno", "loose"
archive = "data1.cab"

[[component]]
name = "main"
default = true

[[file]]
component = "main"
from = "Program_Executable_Files/game.exe"   # installer-internal path
size = 1234567
sha1 = "..."
to = "game/game.exe"
target = "gamedir"              # or "root"; optional

[[reg]]
key = 'HKEY_LOCAL_MACHINE\SOFTWARE\Example Co\Example Game'
name = "InstallPath"
type = "string"
value = "C:\\game"

[[ini]]
file = "game/game.ini"
section = "Video"
key = "Mode"
value = "640x480"

skip = ["msvcrt.dll", "mfc42.dll"]  # redistributables Cork replaces
cleanup = ["game/setup.tmp"]        # removed at the end of install

[meta]                           # ignored by the replayer
title = "Example Game"
```

- **Components** model Typical/Compact/Custom and language choices. The
  default selection is declared; others can be chosen by name.
- **Operations**, not snapshots: registry set, INI set-key and
  add-section, file copy. No operation embeds file contents.
- **Per-user values** (CD keys, serials, user names) are placeholders
  filled in at replay time, or omitted.
- **Conditionals** are resolved at record time to the Windows 98 outcome.
- Redistributables that Cork provides itself (MSVCRT, MFC, COMCTL32,
  DirectX and its setup stubs) are listed in `skip` and never written.

## Exclusions (what a manifest must not contain)

- Compiled installer scripts (InstallShield `.INS`, Wise scripts) or any
  transcription of them. Record observed effects only.
- File contents, binary patches or deltas of game files. An installer that
  patches bytes inside a file is unsupported, or decided case by case.
- Microsoft binaries or data derived from them. Recording on Windows 98
  observes behaviour; it does not read Microsoft code, in line with
  `legal.md`.
- Real personal data of any kind.

This reasoning (facts about a setup, like a compatibility database) is the
project's legal position. It has not been reviewed by a lawyer; do that
before publishing manifests.

## Extractors

Interface: list entries, open an entry as a stream. Selected by the
manifest's `extractor`. Pure Go, written from format documentation and
permissively licensed references (check each licence before porting).
Priority:

1. MS CAB (MSZIP via `compress/flate`, then LZX).
2. InstallShield 5/6 `data1.cab` (`ISc(`; raw deflate).
3. Inno Setup (needs LZMA; a pure-Go library with a compatible licence).
4. InstallShield 3 `.Z`, Wise: only if the census shows demand.

`loose` handles discs that already hold plain files.

## Cork install mode (fallback and recorder)

Running a real installer on Cork needs more than the runtime has today: a
USER32/GDI surface for dialogs (or a headless auto-answer mode), shell
links, child processes and a *persisted registry delta* (the registry is
otherwise rebuilt from `.reg` files and never saved back). Scope comes from
the installer census, not from Windows. DSETUP and similar are stubbed to
succeed. 16-bit installers (InstallShield 3) are not run; they get
hand-written manifests.

## Open items

- Installer census: family, silent-mode support and bitness per game
  (`tools/census`).
- Media identity: which disc entries are hashed; multi-disc games.
- Manifest schema review with doszer; conformance vectors from synthetic
  fixtures (dummy files in self-made CAB/Inno archives).
- Name and layout of the tools repository.
