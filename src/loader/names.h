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
 * replaced by the 8.3 name DOSBox Pure shows for it. Never grows the path. */
void names_xlate(char *path);
void names_back(char *path);

#endif
