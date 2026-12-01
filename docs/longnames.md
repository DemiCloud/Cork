# Long file names

Win32 games use long file names (`Saved Games\Slot 1.sav`). DOSBox Pure's
DOS has only 8.3 names (`SAVEGA~1`), and no long-name API. The runtime
handles long names itself, inside its file layer. Nothing outside dospe
(doszer included) is involved.

## Facts

- INT 21h AX=71xxh (the DOS long-name API) returns AX=7100h with CF set:
  not supported (`src/dos/dos.cpp`, `DOS_21Handler`, case 0x71).
- A long name inside a zip drive is shown under an 8.3 name DOSBox Pure
  makes up (`src/dos/drive_zip.cpp`, `IncrementName`). The long name is not
  reachable from DOS.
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
- **The map** is a text file on C:, `C:\DOSPE\NAMES.MAP`, one line per
  renamed entry: `short path <TAB> long path`. Names that are already
  valid 8.3 are not listed.
- **The loader's file layer** translates every path a game passes in
  (CreateFileA, FindFirstFileA, GetFileAttributesA, MoveFileA, ...), case-
  insensitively, and translates names coming back (FindNextFileA,
  GetFullPathNameA) the other way.
- **Files the game creates** with long names get a new short name and a new
  map line, appended to `NAMES.MAP` straight away. The map sits on C:, so it
  is saved with the game's other changes in DOSBox Pure's `.pure.zip`.
- **Shipped files** with long names are renamed before the game is
  archived, by a small dospe tool (`dospe-pack`, planned): it copies a game
  directory, renames long entries to their hashed short names and writes
  `NAMES.MAP`. The loader cannot do this itself, because DOS never shows it
  the long names.

## Open

- Hash and collision rule (e.g. base-32 of a hash of the upper-cased long
  path, next value on collision, recorded in the map).
- Behaviour for names that differ only by case, and for 8.3 names that a
  game asks for directly but which were renamed (a game passing `SAVEGA~1`).
- Phase 1: HX will fail on long-named files. Test it with games whose
  files are all 8.3, or packed with `dospe-pack`, to separate this from
  other failures.
