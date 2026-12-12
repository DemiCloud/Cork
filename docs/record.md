# Recording an installer (design)

Status: proposal, not implemented. For installers that `cork-install scan`
cannot read (own and DOS installers) and for the registry, INI and path
mapping that no static scan recovers (InstallShield scripts, MSI custom
actions).

## Idea

Run the real installer once in the Windows 98 guest (doszer, headless), and
diff the machine before and after. The diff is the manifest.

1. Snapshot: file tree of the install volume (path, size, SHA-256), the
   registry (exported as text), and every `*.ini` under the Windows directory.
2. Run the installer with scripted input (keystroke/click script per game,
   stored with the manifest as `[meta]` provenance, never executed by the
   replayer).
3. Snapshot again and diff.

## Output

A normal v1 manifest, so the replayer is unchanged:

- `[[file]]`: each new or changed file under the game directory. The
  recorder matches its SHA-256 against the files on the disc (the
  `cork-install scan` listing, extractor `loose`, or the cab extractor):
  - match: `from` is the disc path and `to` the installed path. This also
    fixes the `game/<archive name>` mapping that `scan` guesses.
  - no match: the installer compressed or generated it. Listed in the
    recorder report, not in the manifest; the game needs an extractor for
    that format, or the file is a log/temp file to drop. Never embed
    contents (manifest rule).
- `[[reg]]`: new or changed values, minus the volatile set (installer
  bookkeeping, `Uninstall`, MRU keys, per-user data). CD keys, serials and
  user names become `${placeholder}` entries.
- `[[ini]]`: key-level diff of changed INI files, same placeholder rule.
- `[[shortcut]]`: from the Start menu `.lnk` files created (target, args,
  working directory), which also yields `[meta] start`.
- `[[skip]]`: redistributables, as in `scan`.

## Rules

- Two runs must agree: record twice, keep only operations present in both
  (drops timestamps, random IDs).
- Windows 98 outcome is the truth: conditionals are resolved by the run
  (see Manifest, Conditionals).
- Files the installer deletes again (temp) go to `cleanup`, if the manifest
  also writes them; otherwise they are ignored.
- The recorder never reads Microsoft binaries; it only observes behaviour.

## Merge with scan

`scan` supplies the complete file list (hashes, disc paths); the recorder
supplies `to` paths, registry, INI and shortcuts. A `cork-install merge`
step (draft + recording report, matched by SHA-256) produces the final
manifest. DOS installers have no registry, so for them the recording is
only the path mapping.
