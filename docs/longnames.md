# Long file names

Win32 games use long file names (`Saved Games\Slot 1.sav`). DOSBox Pure's
DOS has only 8.3 names (`SAVEGA~1`), and no long-name API. The runtime
handles long names itself, inside its file layer. Nothing outside cork
(doszer included) is involved.

## Facts

- INT 21h AX=71xxh (the DOS long-name API) returns AX=7100h with CF set:
  not supported (`src/dos/dos.cpp`, `DOS_21Handler`, case 0x71).
- A long name inside a zip drive is shown under an 8.3 name DOSBox Pure
  makes up (`src/dos/drive_zip.cpp`, `IncrementName`). The long name is not
  reachable from DOS.
- A directory listing (INT 21h 4Eh/4Fh, i.e. `DIR`) returns only 8.3 names:
  the DTA's name field holds 13 characters.
- DOSBox Pure keeps long names internally (`DOS_Drive::GetLongFileName`),
  but only its own host-side code uses them: `FindAndOpenDosFile`
  (`src/dos/drives.cpp`, for CD images and config files) and the FAT disk
  it synthesizes from C: with long-name entries (`src/ints/bios_disk.cpp`,
  `fatFromDOSDrive`), which exists only when booting an OS image or boot disk
  (`dosbox_pure_run.h`, `BootOS`), not in a plain DOS or shell session. No
  DOS call reaches them, so the runtime can't list long names itself.
- HX tries the long-name call, then passes the long name unchanged to the
  8.3 call (HX `SrcEmu/DKRNL32/CREFILE.ASM`). Long-named files fail.

## Design

The game only ever sees long names. DOS only ever sees 8.3 names. A map
joins them.

- **Short names are arbitrary.** Nothing but the runtime sees them, so they
  only have to be valid 8.3 and unique in their directory. They are derived
  from a hash of the long path (e.g. `K7Q2M9XA.SAV`), not random, so the same
  game always packs to the same names and saves stay valid across rebuilds.
  The extension is kept where it is valid 8.3, to help debugging.
- **The map** is a text file on C:, `C:\CORK\NAMES.MAP`, one line per
  renamed entry: `short path <TAB> long path`. Names that are already
  valid 8.3 are not listed.
- **The loader's file layer** translates every path a game passes in
  (CreateFileA, FindFirstFileA, GetFileAttributesA, MoveFileA, ...), case-
  insensitively, and translates names coming back (FindNextFileA,
  GetFullPathNameA) the other way.
- **Files the game creates** with long names get a new short name and a new
  map line, appended to `NAMES.MAP` straight away. The map sits on C:, so it
  is saved with the game's other changes in DOSBox Pure's `.pure.zip`.
- **Shipped files** with long names need the long names, and only the
  packer has them: DOSBox Pure never shows them to DOS, so the loader can't
  rebuild the map at run time. Whatever packs the game (doszer's build, or
  a small cork tool) renames long entries to their hashed short names and
  writes `NAMES.MAP`. cork owns the format and the hash; packers follow
  it. The archive already names this runtime (its `shell` and
  `WINDOWS.BAT`), so one more file adds no new coupling.

- **No map is not an error.** An archive that was never packed (no
  `C:\CORK\NAMES.MAP`) still starts. The loader logs one line saying the
  archive has no name map, creates an empty map, and carries on: 8.3 names
  work as usual, files the game creates are mapped as normal, and a long
  name that matches no file gets the ordinary "file not found" a game
  already handles. Games whose files are all 8.3 (e.g. Betrayal in Antara)
  need no packing at all.

So the map has two halves: lines written at pack time for shipped files,
and lines the loader appends for files the game creates. The second half
lands in DOSBox Pure's save (C: is a layer over the archive), so the
archive itself never changes after packing.

A fallback with no pack step was considered: given a long name the game
asks for, compute the short name DOSBox Pure would have made
(`IncrementName`) and probe for it. It breaks when several long names
shorten to the same stem (which one got `~1`?) and ties the runtime to an
emulator internal, so it is not the plan.

## Specification (version 1)

Shared by every packer and the loader. The reference implementation is
the Go module in the separate `cork-pack` repository (package `namemap`,
command `cork-pack`).

- **Paths** are relative to C:\, components separated by `\`, compared
  case-insensitively (ASCII upper-casing). Names are bytes in the game's
  ANSI code page, passed through unchanged.
- **Valid 8.3 component**: base 1-8 characters, optional `.` and extension
  1-3 characters, characters `A-Z 0-9 ! # $ % & ' ( ) - @ ^ _ ` { } ~` after
  upper-casing. Valid components are kept as they are (upper-cased).
- **Short name for any other component**: base = the first 8 characters of
  the base-32 encoding (RFC 4648 alphabet `A-Z2-7`, no padding) of the
  8 bytes, big-endian, of the 64-bit FNV-1a hash of the upper-cased long relative path of that
  component (parent's long path + `\` + name). Extension = the long name's
  last extension upper-cased, if it is 1-3 valid characters; otherwise
  none. Example: `K7Q2M9XA.SAV`.
- **Collisions** (the short name already exists in that directory, mapped
  or not): hash the long path followed by a NUL byte and a decimal counter
  (1, 2, ...) until the name is free.
- **Map file** `C:\CORK\NAMES.MAP`: first line `CORK-NAMES 1`, then one
  line per renamed component, `<short path><TAB><long path>`, lines ending
  CR LF. Both paths are full relative paths (the short path uses short
  names for every component). Parents come before children. Lines the
  loader adds at run time are appended in the same form.

## Decisions

- **Case.** Names are case-insensitive, as on Windows 98; map lookups
  already fold case. cork-pack rejects a source tree with siblings that
  differ only in case. At run time a game creating `Save.dat` and opening
  `SAVE.DAT` gets one file. Valid 8.3 names are stored upper-cased, so
  `FindNextFileA` returns `SAVE.DAT` where Windows 98 would keep the
  creation case; accepted until a game breaks on it.
- **Short names a game passes in (`SAVEGA~1`).** Windows 98 hands a game
  such a name through `cAlternateFileName` or `GetShortPathNameA`, and
  accepts it back. cork does the same with its hashed short names (not
  `~N` aliases): both calls return the hashed name, and a name that is
  already a short name in the map resolves to itself, never translated
  twice. A hardcoded `~1` literal is not emulated (fragile on Windows too);
  handle it only if a measured game does it.

## Open

- Loader half built, not yet run on a packed game (host tests only:
  `src/loader/test/namemap_test.c`, hashes checked against cork-pack).
  `names.c` reads `C:\CORK\NAMES.MAP` at START (`names_glue.c`); with a map,
  long names go through it, unmapped ones get the hashed short name, and
  `CreateFileA`/`CreateDirectoryA`/`MoveFileA` append the new line.
  `FindFirstFileA`/`FindNextFileA`, `GetCurrentDirectoryA` and
  `GetFullPathNameA` give long names back, with the short name in
  `cAlternateFileName`.
- Deviation from the spec text above: with no `NAMES.MAP` the loader keeps
  DOSBox Pure's own shortening rule (`shorten` in `names.c`), because an
  unpacked archive of long names is already shortened that way at mount time.
  No empty map is created.
- Gaps: wildcards with long names (`Slot*.sav`) match DOS short names, so they
  find nothing; `GetShortPathNameA` is not implemented (no measured game
  imports it); a renamed or moved file leaves its old map line behind; the
  hashed-name collision check sees only the map, not unmapped files.
- Phase 1: HX will fail on long-named files. Test it with games whose
  files are all 8.3, or packed with cork-pack, to separate this from
  other failures.
