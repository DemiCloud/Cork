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
- Output uses the Cork layout (`doszer.md`). A game starts through `START`,
  which shows it the archive as D: and the CD as E:, so the paths a scan
  writes into registry and INI values use those letters: installed files
  under `D:\game\`, the disc as `E:\`.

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
extractor = "installshield"     # or "cab", "inno", "sierra", "loose"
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
value = "D:\\game"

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
- **`[[skip]]`** lists redistributables Cork provides itself: its built-in
  DLLs (DDRAW, DSOUND, DINPUT) and the DirectX setup stubs. A library Cork
  does not build in (MSVCRT, MFC, COMCTL32, CTL3D) is the game's own and
  stays in the output, or the game stops at `MISSING DLL`. A name alone is
  fragile (a game may ship its own version), so an entry may carry a hash.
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
3. Inno Setup 5.x and 6.x (LZMA via `github.com/ulikunitz/xz`, BSD-3).
4. Sierra setup (`SIERRA.INF`, PKWARE DCL payloads).
5. InstallShield 3 `.Z`, Wise: only if the census shows demand.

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
disc seen yet. Own installers: Diablo, Neverhood, Betrayal in Antara,
Space Hulk VotBA.

### Inno Setup

Format facts, from innoextract (zlib licence, reference only). All
integers little-endian. `S` = u32 byte length + bytes (UTF-16LE in
Unicode builds, else a codepage; names are decoded with cp1252 when ANSI).
Flag sets are bit-packed 8 per byte, in declaration order; a total of
exactly 3 bytes is padded to 4.

Supported: 5.x and 6.x, ANSI and Unicode, stored/zlib/LZMA1/LZMA2 chunks
(bzip2 and 4.x are `ErrUnsupported`). Encrypted installs (header flag
`EncryptionUsed`, or a data entry with `ChunkEncrypted`) are
`ErrUnsupported`. `Open` verifies the entry checksum.

**Loader.** Parse the PE resource tree of `setup.exe`: type 10
(RT_RCDATA), name 11111, first language. It holds the loader header:
12-byte magic (`rDlPtS\xcd\xe6\xd7{\x0b*` or `nS5W7dT\x83\xaa\x1b\x0fj`),
then u32 revision (1), u32 ignored, `exe_offset`, `exe_uncompressed_size`,
`exe_checksum`, `header_offset`, `data_offset`, and a CRC32 of everything
before it (innoextract only warns on a mismatch; here it is an error). `header_offset` is where the setup
header starts in `setup.exe`; `data_offset` is where slice 0 starts when
the data is embedded, `0` when it lives in `setup-N.bin`. Installers
older than 5.1.5 (offset table at file offset 0x30, "Inno" magic) are
unsupported. A file without a loader whose first 64 bytes are a version
string is a bare `setup.0`, header offset 0.

**Version.** At `header_offset`, 64 bytes NUL-padded:
`Inno Setup Setup Data (X.Y.Z)`, `" (u)"` appended for Unicode. Parse the
last `(a.b.c[.d])` group; Unicode when `(u)` is present or the version is
6.3.0 or later. Strings 5.3.10, 5.4.2, 5.5.0, 5.5.7 are ambiguous (the
data version was not bumped); parse with each candidate and keep the
first that reaches the data entries without error (5.5.0: try 5.5.0, 5.5.6; 5.5.7: try 5.5.7, 5.6.0, 5.6.1).
Four-part "BlackBox"
versions (5.3.10.1, 5.4.2.1, 5.5.0.1) have one extra header byte before
the option flags.

**Blocks.** After the version string: u32 CRC32 (of the next 5 bytes),
u32 `stored_size`, u8 compressed. The `stored_size` bytes are framed as
repeated `[u32 CRC32 of data][up to 4096 data bytes]`; a mismatch is an
error. Compressed = LZMA1: 5-byte header (props byte <= 224, lc=p%9,
lp=(p/9)%5, pb=p/45; u32 dictionary size), then a raw LZMA1 stream with
no size field and, in real installers, often no end marker: treat
end of input as the end of the stream and let the checksums catch
truncation. Block 1 holds the header and entry lists up to the
decrypt DLL; block 2 (its own block header) holds the data entries.

**Header field order** (gte = at or after that version; only the
compression kind, EncryptionUsed, counts, `slices_per_disk` and lead
bytes are kept, the rest is skipped):
1. Strings: app name, versioned name, app id, copyright, publisher,
   publisher URL, support phone (>= 5.1.13), support URL, updates URL,
   version, default dir, default group, base filename; license, info
   before, info after (cp1252 `S`) here when < 5.2.5; uninstall files
   dir, uninstall name, uninstall icon, app mutex, default user name,
   default organisation, default serial; compiled code (< 5.2.5); (>=
   4.2.4) readme file, contact, comments, modify path; (>= 5.3.8)
   create-uninstall-registry-key; (>= 5.3.10) uninstallable; (>= 5.5.0)
   close-applications filter; (>= 5.5.6) setup mutex; (>= 5.6.1) changes
   environment, changes associations; (>= 6.3.0) architectures allowed
   expr, architectures installed in 64-bit mode expr; (>= 5.2.5)
   license, info before, info after (cp1252 `S`), then (5.2.1 to <
   5.3.10) uninstaller signature, then compiled code.
2. ANSI only: 32-byte lead-byte bitset.
3. Counts, u32 each: languages, messages (>= 4.2.1), permissions
   (>= 4.1.0), types, components, tasks, directories, files, data
   entries, icons, ini, registry, delete, uninstall-delete, run,
   uninstall-run.
4. Windows version range (20 bytes).
5. Colours u32: back, back2 (both < 6.4.0.1), image back (< 5.5.7),
   small image back (< 5.0.4). (>= 6.0.0) u8 wizard style, u32 x2 resize
   percents; (>= 5.5.7) u8 image alpha format.
6. Password hash: 4 bytes (>= 6.4.0), 20 (>= 5.3.9), 16 (>= 4.2.0). Salt:
   44 bytes (>= 6.4.0), 8 (>= 4.2.2). i64 extra disk space; u32
   `slices_per_disk`.
6b. u8 install mode (>= 2.0.0, < 5.0.0), u8 uninstall log mode (>= 1.3.0),
   u8 uninstall style (>= 2.0.0, < 5.0.0), u8 dir exists warning (>=
   1.3.6); u8 auto bool for 3.0.0 to < 3.0.3.
7. u8 privileges required (>= 3.0.4; 5.7.0 adds a 2-bit flag set); (>=
   4.0.10) u8 show language dialog, u8 language detection; u8 compression
   (>= 5.3.9: stored 0, zlib 1, bzip2 2, lzma1 3, lzma2 4; 4.2.6 to
   < 5.3.9: no lzma2); architectures: two 5-bit flag sets (>= 5.6.0) or
   two 3-bit sets (>= 5.1.0), none >= 6.3.0.
8. (5.2.1 to < 5.3.10) u32 signed uninstaller original size, u32 header
   checksum; (>= 5.3.3) u8 disable dir page, u8 disable program group
   page; uninstall display size u64 (>= 5.5.0) or u32 (>= 5.3.6); the
   BlackBox versions add one byte here.
9. Option flag set, in order (flags absent for the version are not
   stored): DisableStartupPrompt, Uninstallable (< 5.3.10), CreateUninstallRegKey (< 5.3.8), CreateAppDir,
   DisableDirPage (< 5.3.3), DisableProgramGroupPage (< 5.3.3),
   AllowNoIcons, AlwaysRestart, AlwaysUsePersonalGroup, WindowVisible,
   WindowShowCaption, WindowResizable, WindowStartMaximized (those four
   < 6.4.0.1), EnableDirDoesntExistWarning, Password, AllowRootDirectory,
   DisableFinishedPage, ChangesAssociations (< 5.6.1), UsePreviousAppDir,
   BackColorHorizontal (< 6.4.0.1), UsePreviousGroup,
   UpdateUninstallLogAppName, UsePreviousSetupType, DisableReadyMemo,
   AlwaysShowComponentsList, FlatComponentsList, ShowComponentSizes,
   UsePreviousTasks, DisableReadyPage, AlwaysShowDirOnReadyPage,
   AlwaysShowGroupOnReadyPage, AllowUNCPath, UserInfoPage,
   UsePreviousUserInfo, UninstallRestartComputer, RestartIfNeededByRun,
   ShowTasksTreeLines, AllowCancelDuringInstall, WizardImageStretch,
   AppendDefaultDirName, AppendDefaultGroupName, EncryptionUsed,
   ChangesEnvironment (5.0.4 to < 5.6.1), ShowUndisplayableLanguages
   (>= 5.1.7, ANSI only), SetupLogging, SignedUninstaller (>= 5.2.1),
   UsePreviousLanguage (>= 5.3.8), DisableWelcomePage (>= 5.3.9),
   CloseApplications, RestartApplications, AllowNetworkDrive (>= 5.5.0),
   ForceCloseApplications (>= 5.5.7), AppNameHasConsts,
   UsePreviousPrivileges, WizardResizable (>= 6.0.0), UninstallLogging
   (>= 6.3.0).

Registry types (>= 5.2.5): none, string, expand string, dword, binary,
multi string, qword. File flags, in order (32 = 4 bytes): ConfirmOverwrite,
NeverUninstall, RestartReplace, DeleteAfterInstall, RegisterServer,
RegisterTypeLib, SharedFile, CompareTimeStamp, FontIsNotTrueType,
SkipIfSourceDoesntExist, OverwriteReadOnly, OverwriteSameVersion,
CustomDestName, OnlyIfDestFileExists, NoRegError, UninsRestartDelete,
OnlyIfDoesntExist, IgnoreVersion, PromptIfOlder, DontCopy,
UninsRemoveReadOnly, RecurseSubDirsExternal,
ReplaceSameVersionIfContentsDiffer, DontVerifyChecksum,
UninsNoSharedFilePrompt, CreateAllSubDirs, Bits32, Bits64,
ExternalSizePreset, SetNtfsCompression, UnsetNtfsCompression, GacInstall.
Icon flags: NeverUninstall, CreateOnlyIfFileExists, UseAppPaths,
FolderShortcut (5.0.3 to < 6.3.0), ExcludeFromShowInNewInstall (>= 5.4.2),
PreventPinning (>= 5.5.0), HasAppUserModelToastActivatorCLSID (>= 6.1.0).
Run flags: ShellExec, SkipIfDoesntExist, PostInstall, Unchecked,
SkipIfSilent, SkipIfNotSilent, HideWizard, Bits32, Bits64 (those two >=
5.1.10), RunAsOriginalUser (>= 5.2.0), DontLogParameters (>= 6.1.0),
LogOutput (>= 6.3.0). Type, component and task entries are not in the
spec's notes: fetch innoextract `setup/type.cpp`, `component.cpp`,
`task.cpp` for them.

**Block 1 order.** Header, then language, message, permission, type,
component, task, directory, file, icon, ini, registry, delete,
uninstall-delete, run, uninstall-run lists, then wizard images (u32
count when >= 5.6.0, else 1; each a binary string, large then small),
then the decompressor DLL string (when compression is bzip2, or zlib
and >= 4.2.6) and the decrypt DLL string (when EncryptionUsed and
< 6.4.0). Counts come from the header. The header is a long
version-gated sequence (strings, counts, windows version range,
colours, password hash and salt, sizes, compression enum, architecture
flag sets, option flag set); the implementation follows innoextract's
`setup/header.cpp` field order, and only the compression kind,
`EncryptionUsed`, the entry counts, `slices_per_disk` and the lead-byte
table (ANSI) are kept.

Entry skippers (5.x/6.x). Condition data = six `S`: components, tasks,
languages, check, after_install, before_install. A windows version
range is 20 bytes.
- icon: 6 `S` (name, filename, parameters, working dir, icon file,
  comment); condition; `S` app user model id (>= 5.3.5); 16 bytes (>=
  6.1.0); range; i32 icon index; i32 show command; u8 close-on-exit; u16
  hotkey; flags (1 byte).
- ini: 4 `S`; condition; range; flags (1 byte).
- registry: 2 `S`, binary `S`; condition; range; u32 hive; i16
  permission; u8 type; flags (2 bytes).
- delete / uninstall-delete: `S`; condition; range; u8 type.
- run / uninstall-run: 5 `S` (name, parameters, working dir, run-once id,
  status message), `S` verb (>= 5.1.13), `S` description; condition;
  range; i32 show command; u8 wait; flags (2 bytes).
- directory: `S` name; condition; u32 attributes; range; i16 permission;
  flags.
- language: `S` name, `S` language name, `S` x4 fonts, binary `S`, `S` x3
  (license, info before, info after), u32 id, u32 codepage (ANSI builds; Unicode builds before 5.3.0 skip one
  u32, later ones have none), u32 x4 font
  sizes, bool right-to-left (>= 5.2.3); 5.5.7.1 adds one `S` and one
  u32. message: `S`, binary `S`, i32. permission: binary `S`. type,
  component, task: as in innoextract `setup/type.cpp`, `component.cpp`,
  `task.cpp`.
- file: `S` source, destination, install font name, strong assembly
  name (>= 5.2.5); condition; range; u32 location (index into data
  entries; out of range means external, skipped); u32 attributes; u64
  external size; i16 permission; flags (4 bytes); u8 type (1 =
  uninstaller, skipped).

**Data entry** (block 2): u32 first slice, u32 last slice, u32 chunk
offset, u64 file offset (inside the decompressed chunk), u64 file size,
u64 chunk size, checksum (SHA-256 32 bytes >= 6.4.0; SHA-1 20 >= 5.3.9;
MD5 16 >= 4.2.0; else CRC32 u32), i64 FILETIME, u32 version ms, u32
version ls, flags: VersionInfoValid, VersionInfoNotValid, TimeStampInUTC,
IsUninstallerExe, CallInstructionOptimized, Touch, ChunkEncrypted,
ChunkCompressed, SolidBreak, Sign, SignOnce (the last two only 5.5.7 to
< 6.3.0); u8 sign mode (>= 6.3.0).

**Chunks.** A chunk starts at `data_offset + chunk offset` (embedded) or
at `chunk offset` from the start of `setup-N.bin` (the 12-byte slice
header `idska16\x1a`/`idska32\x1a` + u32 size counts toward the offset).
Slice file names: `base-N.bin` when `slices_per_disk` is 1, else
`base-<disk+1><letter>.bin`. Chunk = `zlb\x1a` magic, then `chunk size`
payload bytes (the magic is not counted). Payload is stored, zlib or
LZMA1 (5-byte header as above) or LZMA2 (1 property byte, 40 = 4 GiB
dictionary, else `(2|(p&1))<<(p/2+11)`) per header compression and the
ChunkCompressed flag. A file is `file size` bytes at `file offset` of the
decompressed chunk; several files share a chunk, so decode a chunk once
and cache nothing larger than the cap below. When CallInstructionOptimized
is set the bytes are x86 call-filtered; undo the filter, then verify the
checksum over the result (innoextract chain order). Filters: 4108 (< 5.2.0), 5200
(5.2.0 to < 5.3.9), 5309 (>= 5.3.9); see innoextract `stream/exefilter.hpp`
for the exact transforms.

**Names.** Destinations use `{const}` prefixes. `{app}` maps to the
archive root; every other constant becomes a top-level directory named
after it without braces (`{commonappdata}` to `commonappdata/`). `{{` is
a literal brace. Split on both slash kinds, drop empty and `.`
segments, `..` pops, characters below 32 and `<>:"|?*` become `$`.
Duplicate destinations get `#1`, `#2`, ... appended to the full name. Names are listed sorted.

**Hostile input.** Cap block and entry sizes by the file size; cap list
counts (65536 files); cap a decompressed chunk (256 MiB) and a file
size; check every CRC; reject a chunk range outside its slice.

Open questions: `{app}` defaulting to the root loses `{sys}`, `{win}`
and `{pf}` semantics; the replayer only needs relative paths, so that
is accepted for now. Unconfirmed in innoextract's docs: the CRC32 init
and final XOR (standard assumed) and the 5.7.0 header changes.

### Sierra setup

`source.archive` names `SIERRA.INF` (beside `SETUP.SOL`). Its `[Files]`
rows list the group 1 (always installed) files: `name,archive,size,group`
for a member of a payload archive, `name,NOARCHIVE,disc,size,group` for a
plain file on the disc. `*DESTDIR\` is stripped; other `*` variables skip
the row. A loose row is read from its path on the disc, else from the disc
root by base name. Install-option groups are not listed.

A group 0 row is listed only if an uncommented line of the script names
it: `TOGGLEON(name)` (the script switches the file on for one Windows
version, a program for Windows 3.1 and another for Windows 95), or a path
under `*DESTDIR\` anywhere in the line (`ADDPROGMANITEM *DESTDIR\GAME.EXE`).
Lines starting with `;` are comments. Every named file is listed, whichever
branch names it; the script is not evaluated.

A loose row whose name has `*` or `?` in its last component is a pattern:
it stands for every file of the disc directory it names (the disc root
without one) that matches, ASCII case-insensitively, and each is listed
under its own name. A name starting with `*` and letters, then `\`
(`*DESTDIR\`, `*SYSTEMDIR\`) is a variable, not a pattern. A pattern
matching nothing lists nothing.

A scan names the install directory `SIERRA\<name>`: `name` is the section
the script's `SIERRA.INI` lines write, else the registry product key, else
`DirName` in the `[Sierra]` section of the `AUTORUN.INF` beside `SIERRA.INF`
(older discs have neither of the first two).

An archive is `DISK01`, records `DH91` + name + NUL + a 9 to 12 byte body
ending with the compressed size (u32), DOS date and DOS time (u16 each),
the record `THE_END` plus 14 bytes, then the members as PKWARE DCL
("implode") streams back to back in record order. The data start is the
file length minus the sum of the compressed sizes. Members are matched by
base name; the output size must equal the INF size.

**Hostile input.** Cap the table walk and record body (24 bytes), cap a
member's output (1 GiB), reject a stream that runs past the file, a match
distance beyond the output, or a size mismatch.

A scan writes the drive letters the game sees under `START` (`doszer.md`, "Windows 98 drive view"): `*DESTDIR` is `D:\game\<dir>`, and `*SOURCEDIR` and `*CDROMDRIVES` (the `CD:` INI value) are `E:`. Without that the game looks for its data on the archive and shows "insert the CD".

A scan of a Sierra disc sets `[meta] disc = true`: the games read their data from the CD, so the build keeps the disc image beside the files.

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
