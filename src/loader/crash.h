/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Crash reporting: CPU exceptions in the guest write a dump (registers,
 * module+RVA of EIP and of the call chain, last imports called) to the
 * screen/stdout and to CORKCRSH.TXT in the current directory, then exit. */
#ifndef CORK_LOADER_CRASH_H
#define CORK_LOADER_CRASH_H

void crash_init(void);
/* Record an import call in the ring of recent calls (name is a static string). */
const char *crash_recent(unsigned k);
void crash_note(const char *name);
void crash_exit_note(int code, unsigned caller);

/* Record a failed file open (DOS path, Win32 error) for the dump. */
void crash_note_open(const char *path, int err);

/* A watched host structure changed (guard.c): dump and exit. */
void crash_guard(const char *what, unsigned addr, const unsigned char *was,
		 const unsigned char *now) __attribute__((noreturn));

#endif
