/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef CORK_LOADER_GUARD_H
#define CORK_LOADER_GUARD_H
void guard_init(void);
void guard_check(void);
extern unsigned guard_gdt, guard_tss, guard_ss0;	/* 0 when disabled */
#endif
