/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Minimal KERNEL32 API surface for the loader's bound imports. */
#ifndef DOSPE_LOADER_K32_H
#define DOSPE_LOADER_K32_H

void *GetStdHandle(unsigned long n) __attribute__((stdcall));
int WriteFile(void *h, const void *buf, unsigned long n,
	      unsigned long *written, void *ovl) __attribute__((stdcall));
void ExitProcess(unsigned code) __attribute__((stdcall));
void SetLastError(unsigned long e) __attribute__((stdcall));

struct k32_entry {
	const char *name;
	void *fn;
};

/* Per-area tables, each ended by { 0, 0 }; one file per area. */
extern const struct k32_entry k32_misc_table[];
extern const struct k32_entry k32_mem_table[];
extern const struct k32_entry k32_str_table[];
extern const struct k32_entry k32_file_table[];
extern const struct k32_entry k32_mod_table[];

/* Resolve a KERNEL32 import by (dll, name); NULL if unknown. */
void *k32_lookup(const char *dll, const char *name);

/* Nonzero if `dll` is implemented by the loader itself. */
int k32_is_builtin(const char *dll);

#endif
