/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* The Windows 98 view of the file system (see docs/longnames.md). */
#ifndef CORK_LOADER_NAMES_H
#define CORK_LOADER_NAMES_H

/* Nonzero once START has launched a program: paths use the layout the game's
 * WINDOWS.BAT assumes on Windows 98 (D: = the archive, E: = the CD). */
extern int names_win98;

/* Drive number (1 = A) the game's drive d really is. */
int names_drive(int d);

/* Rewrites a path in place for DOS: drive letter mapped, each long component
 * replaced by the 8.3 name DOSBox Pure shows for it. Without the map it never
 * grows the path; with it a short name can be longer than its input, so the
 * buffer must hold NAMES_MAXP bytes. */
void names_xlate(char *path);
void names_back(char *path);

/* The name map (docs/longnames.md). Paths handed to names_xlate and
 * names_longpath live in buffers of NAMES_MAXP bytes. */
#define NAMES_MAXP 260

/* Parses a CORK/NAMES.MAP image; 0 on success. Turns map mode on: long names
 * go through the map, unmapped ones get a hashed short name. Without a map the
 * plain DOSBox Pure 8.3 rule applies. */
int names_map_load(const char *data, unsigned len);
unsigned names_map_count(void);
extern int names_map_on;

/* Set by the loader: the DOS current directory ("C:\\dir"; 0 on success), and
 * a sink for lines to append to NAMES.MAP. */
extern int (*names_cwd)(char *out);
extern void (*names_persist)(const char *short_path, const char *long_path);

/* The last names_xlate gave a new long name a hashed short name; call after
 * the file or directory was created to record it in the map. */
void names_commit(void);

/* Long name for `name` in DOS directory `dir` (1 if the map has one). */
int names_longname(const char *dir, const char *name, char *out);

/* Short names in a DOS path back to long names where the map has them. */
void names_longpath(char *path, unsigned size);

/* Loads the map and installs the hooks (names_glue.c); call once. */
void names_glue_load(void);

#endif
