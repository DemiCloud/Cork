/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Crash reporting: CPU exceptions in the guest write a dump (registers,
 * module+RVA of EIP and of the call chain, last imports called) to the
 * screen/stdout and to CORKCRSH.TXT in the current directory, then exit. */
#ifndef CORK_LOADER_CRASH_H
#define CORK_LOADER_CRASH_H

void crash_init(void);
/* Record an import call in the ring of recent calls (name is a static string). */
void crash_note(const char *name);

/* Record a failed file open (DOS path, Win32 error) for the dump. */
void crash_note_open(const char *path, int err);

#endif
