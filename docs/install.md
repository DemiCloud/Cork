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

User: insert disc → compute media identity → fetch the matching manifest
from the catalogue → extract → replay → pack (`cork-pack`, long names) →
`.dosz`.

Maintainer: record an installer run (Cork install mode; doszer's DOS-level
headless recorder for DOS and Windows 3.x installers; a Windows 98 guest
once doszer can boot one) → draft manifest → review by hand → publish.
All recorders emit the same format. The headless recorder can emit a
file-list draft as soon as the schema is frozen.

## Ownership

| Piece | Owner |
|---|---|
| Manifest schema, semantics, conformance vectors (this document) | cork |
| Replayer and extractors (pure Go library and CLI) | `cork-install`, its own repository and Go module (imports `namemap` from `cork-pack` for case folding) |
| Disc detection and mounting, media identity, user flow, archive assembly | doszer |
| Recorders (file, registry and INI diff to a draft manifest) | doszer (DOS-level now; Win98 blocked until it boots a guest) |
| Cork install mode (persist the registry and file delta) | cork runtime |
| Manifest catalogue | its own repository (see Catalogue) |

`cork-pack` stays only the packer (long names). doszer imports both modules.

## The replayer contract

A pure function: `(manifest, source trees via extractors) → run result`.
Another implementation conforms if it satisfies this section and the
conformance vectors.

- Pure Go, no cgo, no external programs. Output is deterministic.
- Module hygiene: `cork-install` depends only on `namemap` from
  `cork-pack` and never on doszer; Go version 1.24 or lower in both
  modules; no `replace` directives in tagged releases. doszer vendors the
  conformance vectors under `testdata/cork-install/<vector>/`.
- **Run result**: the output tree, `INSTALL.REG`, the list of INI files,
  the output hash, and a warnings list. Validation errors are all
  reported together, not just the first.
- Source hashes are checked before anything is written. A mismatch fails
  the whole run.
- Placeholders must be resolved or the run fails. Unknown manifest keys are
  errors, always: there is no "optional" marker. A new field needs a
  `schema_version` bump, so an old replayer rejects a manifest it would
  otherwise half-apply. `[meta]` is the one free-form table and is ignored
  (except `title` and `start`, which must be strings).
- **Input** is a `[]fs.FS` indexed by disc number (extractors open archives
  through it), so the caller supplies disc content and the replayer never
  opens images. **Output** goes through a supplied writer interface. The
  replayer never touches the host filesystem otherwise, so both sides test
  without disc images.
- **Semantics** (`install.Replay`):
  - `Discs[0]` is disc 1. The replayer does not check media identity;
    the caller did that.
  - Verification happens first: each selected file is read, its size and
    every declared hash checked, all failures reported together; only then
    is anything written. A second read while writing must match the first.
  - Components: unless the caller names some, those marked `default` are
    selected; a file with no `component` is always installed. Registry,
    INI and shortcut entries do not depend on components.
  - `[[skip]]` removes a file when `name` equals the base name of its `to`
    (ASCII-folded) and, if the entry has `sha1` or `sha256`, the file
    declares the same value. Skipped files are not read and give a warning.
  - `cleanup` files are verified but never written (the net effect).
  - `target` is informational in v1: `to` is already the output path.
  - An `ini` whose `file` is a file the manifest copies edits that file;
    otherwise it creates one. Sections and keys match with ASCII folding;
    an existing key is edited in place, a new key goes after the last
    non-blank line of its section, a new section at the end, with no blank
    lines added (a convention, not measured on Win98). Output lines end CRLF.
    A duplicate key is edited at its first match. An existing section or
    key keeps the file's own case; the manifest's case is used only for new
    entries. Values are written verbatim as the manifest's bytes (UTF-8, no
    ANSI conversion, no trimming or quoting), so non-ASCII values and values
    with edge spaces or quotes are unspecified for now: a reader such as
    GetPrivateProfileString may trim or unquote them. Unmeasured on Win98:
    where a key lands after a trailing comment, and the profile API's file
    size limit (the replayer caps an edited INI at 16 MiB).
  - `INSTALL.REG` exists only when the manifest has `[[reg]]` entries, at
    the root of the tree; a file with that name is an error.
  - A placeholder with an empty default must be supplied; the caller may
    supply the empty string.
  - `[output] hash` is asserted only when every placeholder took its default
    and the default components are selected.

### Paths and case

- Every output path is relative and validated: reject `..`, absolute
  paths, drive letters and device names.
- DOS and Win9x paths are case-insensitive. Folding is **ASCII only**
  (A-Z to a-z). `from` matches case-insensitively; `to` keeps the
  manifest's case. Two `to` paths that fold together are an error.
- 8.3 short-name generation is out of scope; `cork-pack` long names handle
  it.
- Output uses the Cork layout: content on C:, the disc on D:, install paths
  rewritten accordingly (`doszer.md`).

### Determinism

- Stable ordering everywhere; no timestamps. The output tree carries no
  mtimes or attributes (doszer stamps fixed values at build time).
- INI files: CRLF line endings, no BOM. Section and key order follow the
  manifest operations; new keys are appended, existing keys edited in
  place.
- `INSTALL.REG` is REGEDIT4 and matches doszer's `w9xreg.WriteReg` byte for
  byte (`internal/w9xreg/w9xreg.go`, the reference). The shared fixtures
  test this. The rules:
  - Starts with `REGEDIT4\r\n`; every line ends CRLF, including the last;
    no BOM, no trailing blank line.
  - `WriteReg` does not sort, so **the replayer sorts**: keys, then values
    within a key (the default value first, then by ASCII-folded name);
    manifest order only breaks ties.
    A key header `\r\n[ROOT\key]\r\n` is written once per key; a key with
    no values is just the header.
  - Default value is `@`. Names and string data are quoted with `\` doubled
    and `"` as `\"`, nothing else escaped, so strings must not contain
    control characters (rejected).
  - The default value must be a `string`. Measured on Win98: `REGEDIT /S`
    silently drops `@=hex:...` (and so any non-string default), with no
    error, so the schema rejects it.
  - `string` (no embedded NUL): `"name"="text"`. `dword` (4 bytes):
    `name=dword:%08x`, lowercase. `binary`: `name=hex:aa,bb,...`.
  - Any other type, including `expand_string` and `multi_string`:
    `name=hex(T):...`, T lowercase hex, no padding (`hex(2)`, `hex(7)`),
    as raw bytes. The replayer builds the bytes: Win9x ANSI, with the
    trailing NULs the registry stores (a `multi_string` is its strings each
    NUL-terminated plus a final NUL). Pass-through text would not match.
    An empty list is the single byte `hex(7):00`. Measured on Win98 with
    `REGEDIT /S`: `hex(7):00`, `hex(7):00,00` and `hex(7):` are all
    accepted and stored byte for byte, with no normalisation, so this form
    is a convention and not something REGEDIT enforces. What REGEDIT
    exports for an empty list has not been measured.
  - Hex lines wrap exactly as `hexLine` does: a trailing `\` and CRLF, the
    continuation indented two spaces, once column plus the next token
    (including its comma) would exceed 77; the first byte never wraps and
    a token never splits. The vectors include long binaries and the
    77-column boundary.
  - Registry deletes (`[-key]`, `name=-`) are **unsupported in v1**: a
    manifest records an installer's net effect on a clean machine. They
    can be added later with vectors on both sides.

### Output hash

Normative: sha256 over entries sorted bytewise by ASCII-folded path, each
entry `path NUL size NUL sha256-of-content LF`, covering the output files
plus `INSTALL.REG` and the INI files. `path` keeps the case of the output
tree (`to`), uses `/` and is relative to the tree root; `size` is decimal
ASCII; the content hash is 64 lowercase hex digits. No entries (an empty
run) hashes the empty input. Two entries that fold together are an error.
The result is written `sha256:<hex>`. An optional `[output] hash` in the
manifest asserts the result; doszer compares it to its own `[install]
expect`. The `outhash` package implements this.

### Hostile input

Manifests and archives are untrusted.

- Extractors check the declared uncompressed size against a cap before
  allocating, detect cyclic or overlapping CAB spans, verify CAB and
  MSZIP checksums, and fail on trailing garbage.
- Manifests have limits (file count, string length), checked before
  processing.
- The conformance vectors include malicious cases: a `..` path, a
  decompression bomb, a bad checksum, a case-fold collision.

## Media identity

Never hash image bytes: the same disc arrives as ISO, BIN/CUE or a mounted
drive, and audio tracks differ. The identity is sha256 over the volume
label, then the sorted ISO9660 directory listing of the data track, each
entry as case-folded path, size and CRC-32. doszer computes it (it has the
reader, `internal/iso9660`). Multi-disc games list one `[[media]]` per
disc.

Serialization (normative; sha256 over these bytes, written `sha256:<hex>`):

```
cork-media-v1 LF
<label> LF
<path> NUL <size> NUL <crc32> LF        one line per file, sorted
```

- `label`: the primary volume descriptor's volume identifier, trailing
  spaces removed, case kept. It must contain no NUL or LF.
- Names come from the plain ISO9660 directory tree of the first data
  track (2048-byte user sectors). Joliet and Rock Ridge are ignored, so
  the result does not depend on which extensions a reader prefers.
- `path`: directory names joined by `/`, from the root, no leading slash;
  the `;version` suffix and a trailing `.` stripped from file names;
  ASCII-folded to lowercase.
- Only files are listed. Directories, empty or not, are not. Zero-length
  files are listed.
- `size`: decimal ASCII, no padding. `crc32`: IEEE CRC-32 of the file
  content, 8 lowercase hex digits. For multi-extent files the extents are
  concatenated. Interleaved files are not supported in v1.
- Order is bytewise on the folded path; two files with the same folded
  path make the disc unidentifiable (error).
- Audio tracks are ignored.

## Manifest

TOML, like `RUNTIME.TOML`. Sketch, not final:

```toml
schema_version = 1
cleanup = ["game/setup.tmp"]    # removed at the end of install; top-level
                                # keys must precede the first table

[[media]]
disc = 1
label = "EXAMPLE_GAME"
identity = "sha256:..."

[source]
extractor = "installshield"     # or "cab", "inno", "loose"
archive = "data1.cab"

[[component]]
name = "main"
default = true

[[file]]
component = "main"
media = 1
from = "Program_Executable_Files/game.exe"   # installer-internal path
size = 1234567
sha256 = "..."                  # at least one of sha1, sha256, crc32;
                                # if several, all are checked
to = "game/game.exe"
target = "gamedir"              # or "root"; optional

[[dir]]                         # an output directory with no file in it
component = "main"              # optional
to = "game/SCRATCH"

[[skip]]                        # redistributables Cork replaces
name = "mfc42.dll"
sha1 = "..."                    # optional: skip only this exact file

[[reg]]
key = 'HKEY_LOCAL_MACHINE\SOFTWARE\Example Co\Example Game'
name = "InstallPath"            # "@" is the default value
type = "string"
value = "C:\\game"

[[ini]]
file = "game/game.ini"
section = "Video"
key = "Mode"
value = "${resolution}"

[[shortcut]]
name = "Example Game"
target = "game/game.exe"
args = ""
workdir = "game"

[placeholder.resolution]
description = "Screen mode"
default = "640x480"

[output]
hash = "sha256:..."             # optional assertion

[meta]                          # ignored by the replayer
title = "Example Game"
start = "game/game.exe"         # path in the output tree
```

- **Components** model Typical/Compact/Custom and language choices. The
  default selection is declared; others are chosen by name.
- **`[[dir]]`** names an output directory to create even when no file
  lands in it (a scratch or save directory the installer made). `to` is a
  valid path (no placeholders) and `component` is optional. Directories
  that hold files exist anyway. A `dir` may not equal, or lie inside, a
  written file, and two `dir` entries may not collide after case folding.
  Directories are not part of `[output] hash`. A replayer reports them
  (cork-install: `Result.Dirs`); the consumer creates them. doszer writes
  them to `CORK.DIR` (an archive keeps no empty directory), and its
  `WINDOWS.BAT` makes each with `MKDIR` before the game starts.
- **Operations**, not snapshots. Files: copy only (no delete, rename or
  attributes; use `cleanup` for temporary files). Registry: set only (no
  deletes in v1); types `string`, `dword` (integer 0 to 0xFFFFFFFF), `binary` (a string of
  hex digits, even length, no separators), `multi_string` (array of
  strings), `expand_string` (string). INI:
  set-key and add-section. No operation embeds file contents.
- **Shortcuts** (`.lnk`, Start menu entries) are not written to the output
  tree. They are recorded as `[[shortcut]]` so a front end can pick the
  start program.
- **Placeholders** use `${name}`, declared in `[placeholder.name]` with a
  description and optional default, so a front end can prompt. Unresolved
  placeholders fail. Per-user values (CD keys, serials, user names) are
  always placeholders or omitted. Rules:
  - A name is `[A-Za-z_][A-Za-z0-9_]*`, case-sensitive.
  - They are allowed only in data values: `reg` values of type `string` and
    `expand_string` (and each `multi_string` element), `ini` `value` and
    `shortcut` `args`. They are rejected everywhere else (paths, keys,
    names, hashes), so the file set and output layout never depend on a
    supplied value.
  - In those fields `$$` is a literal `$`; a `$` followed by anything but
    `{name}` or `$` is an error. A declared default is literal text, not
    expanded.
  - Using an undeclared name is an error, and so is declaring a name that
    nothing uses (a typo guard).
  - A supplied value follows the same string rules as manifest strings (no
    control characters, at most 4096 bytes). A placeholder with no default
    must be supplied.
  - `[output] hash` is asserted only when every placeholder took its
    default; with other values the output legitimately differs.

  Other fields are checked as well: `ini` `file` is a valid output path,
  `section` and `key` are non-empty without control characters, brackets
  (section) or `=` (key), and `value` has no control characters, so no
  injected lines. `shortcut` `target` and `workdir` are valid paths (`workdir`
  may also be `.`, the install root) and `name` has no `/ \ :`. `cleanup` paths must be valid and name a file the
  manifest writes (`file` or `ini`). `skip` names are bare file names.
  Component names are unique and non-empty. `media[].identity` is required
  (`sha256:` and 64 lowercase hex digits), as is `[output] hash` when
  present. `from` is a valid relative path. A file may not also be a
  directory, counting INI files.
- **Conditionals** are resolved at record time to the Windows 98 outcome.
- **`[[skip]]`** lists redistributables Cork provides itself (MSVCRT, MFC,
  COMCTL32, DirectX and its setup stubs). A name alone is fragile (a game
  may ship its own version), so an entry may carry a hash.
- **`[meta]`** holds `title`, `start` and `disc`, which doszer reads to fill
  `DOSZ.TOML` and to decide what the build keeps.
  - `disc` (boolean, default false): the game checks for its CD. doszer
    then imports the discs given with `--from` into the build beside the
    replayed files, so the game finds a CD drive.
  - `start` is a relative output path with forward slashes (the same path
    rules as `to`). The consumer matches it against the replayed tree with
    ASCII-only case folding (A-Z to a-z), the rule used for `from`, and
    uses the tree's own spelling, so `Game/GAME.EXE` finds `Game/game.exe`.
    It is an error if nothing matches or if two entries fold together.
  - The validator and the replayer check only that `start` is a valid
    path. Neither checks that it names a file the manifest writes: `[meta]`
    stays advisory, a component or `[[skip]]` may legitimately remove the
    file, and the consumer already has the tree to resolve against.

## Catalogue

Manifests live outside this repository and the tool modules, in their own
catalogue (repository or directory), fetched at run time into the user's
cache and never built in, like doszer's PureDOS DAT. The legal review
below then applies per publication.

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

### InstallShield `ISc(`

Implemented (`extract/installshield.go`), measured byte-identical to
unshield (MIT, reference only) on a v5 `.hdr`+`.cab` set and a major-0
set whose header lives in the cab. Layout facts:

- Header in `data1.hdr`, or inside `data1.cab` when no `.hdr` exists.
  Majors 0, 5 and 6 are handled; v6 (MD5 check, volume number from the
  file descriptor) is untested on real data. v5 and major 0 find the
  volume from each volume header's first/last file index.
- `cab_descriptor_size` does not cover the file table; size the read
  from the descriptor's own table sizes.
- Obfuscation runs over the whole raw stream, including the chunk
  length prefixes.
- Entry names are install-directory based (`<dir>/<file>`), not
  file-group based. Duplicates get a `#<index>` suffix.
- Unsupported: split files across volumes, v6 MD5 failure paths beyond
  an error.

Disc survey (local collection): `ISc(` on Hellfire, Return to Krondor,
Recoil, Descent 3. MDK and Yoda Stories ship only `SETUP.INS` +
`_INST32I.EX_` (not examined). Arcanum uses multi-cabinet MS CAB
(`Setup1-4.cab`): four independent cabinets (one folder each, no
spanning, same set ID), so the cab extractor takes a glob in `archive`
(`Setup?.cab`, matched ASCII case-insensitively) and merges them; a name
in two cabinets is an error. Measured byte-identical to cabextract on
all 72 files. Folders that continue across cabinets (including a data block
split between two) are decoded as one stream when every cabinet of the
chain is in the glob. Synthetic tests only. Inno: no
demand seen. Own installers: Diablo, Neverhood, Betrayal in Antara,
Space Hulk VotBA.

## Conformance vectors

One directory per vector, in `cork-install` (`testdata/conformance/`):
`manifest.toml`, `source/` (small synthetic files, or a self-made CAB),
`expected/` (the output tree, `INSTALL.REG`, INI files) and `HASH` (the
output hash). Other implementations copy them with a pointer to the
commit. A vector that must be rejected has an `ERROR` file instead of
`expected/`: each line is a substring the error text contains, so wording
can differ between implementations only if they keep these phrases (or
they match on the vector name alone). Registry-only vectors (no `[[file]]`
that needs extraction) carry just `expected/INSTALL.REG`; `go test -update`
regenerates it, and it is then checked by hand and against `w9xreg`. REGEDIT4 vectors that fit `WriteReg`'s rules also round-trip
through `w9xreg.ParseReg` and `WriteReg` byte for byte.

## Where Cork reads the registry

`CORK.REG` in the current directory is read at run time, and
`REGEDIT /S file` in the game's `WINDOWS.BAT` queues a file through
`C:\CORK\REGS.LST` (`doszer.md`). The loader today reads only
`"name"="string"`, `name=dword:`, `@="default"` and `name=hex:`/`hex(T):`
(byte for byte, with `\` line continuations; `@=hex:` is dropped, as
REGEDIT does on Win98). `INSTALL.REG` goes next to the content; the build step names it from
`WINDOWS.BAT` (`REGEDIT /S INSTALL.REG`, as a Win98 package does) or ships
it as `CORK.REG`.

## Cork install mode (fallback and recorder)

Running a real installer on Cork needs more than the runtime has today: a
USER32/GDI surface for dialogs (or a headless auto-answer mode), shell
links, child processes and a *persisted registry delta* (the registry is
otherwise rebuilt from `.reg` files and never saved back). Scope comes from
the installer census, not from Windows. DSETUP and similar are stubbed to
succeed. 16-bit installers (InstallShield 3) are not run; they get
hand-written manifests.

## Open items

- Installer census: family is recorded (`installer` key, `census -installer`,
  values in `data/README.md`); silent-mode support and bitness per game are
  still open.
- Manifest schema freeze, then conformance vectors from synthetic fixtures
  (dummy files in self-made CAB/Inno archives).
- Create the `cork-install` repository (name proposed). `cork-pack` is not
  renamed and does only packing. Location of the catalogue is open.
