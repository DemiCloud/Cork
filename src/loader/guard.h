/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef CORK_LOADER_GUARD_H
#define CORK_LOADER_GUARD_H
void guard_init(void);
void guard_check(void);
void guard_note(const char *msg);
unsigned thr_guard(unsigned char *now);	/* k32_thread.c */
extern unsigned guard_gdt, guard_tss, guard_ss0;	/* 0 when disabled */
extern unsigned guard_e9;
void guard_e9_line(const char *tag, unsigned a, unsigned b);						/* CORK.E9 present */
#endif
