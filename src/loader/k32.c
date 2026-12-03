/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Minimal KERNEL32 implementations for the loader's bound imports.
 * WriteFile goes straight to INT 21h AH=40h on the caller's handle. */
#include "k32.h"
#include "dos.h"

void *GetStdHandle(unsigned long n)
{
	if (n == (unsigned long)-11)
		return (void *)1;
	if (n == (unsigned long)-12)
		return (void *)2;
	if (n == (unsigned long)-10)
		return (void *)0;
	return (void *)0;
}

int WriteFile(void *h, const void *buf, unsigned long n,
	      unsigned long *written, void *ovl)
{
	unsigned ax;
	(void)ovl;
	unsigned char cf;
	__asm__ volatile (
		"int $0x21\n\tsetc %1"
		: "=a"(ax), "=m"(cf)
		: "0"(0x4000), "b"((unsigned)(int)h), "c"((unsigned)n), "d"(buf)
		: "memory", "cc"
	);
	if (written)
		*written = cf ? 0 : (ax & 0xFFFFu);
	return !cf;
}

void ExitProcess(unsigned code)
{
	dos_exit(code & 0xFF);
}

/* Case-insensitive string equality (ASCII). */
static int ci_eq(const char *a, const char *b)
{
	while (*a != 0 && *b != 0) {
		char ca = *a, cb = *b;
		if (ca >= 'a' && ca <= 'z')
			ca = (char)(ca - 'a' + 'A');
		if (cb >= 'a' && cb <= 'z')
			cb = (char)(cb - 'a' + 'A');
		if (ca != cb)
			return 0;
		a++;
		b++;
	}
	return *a == *b;
}

static const struct k32_entry k32_base_table[] = {
	{ "GetStdHandle", (void *)GetStdHandle },
	{ "WriteFile", (void *)WriteFile },
	{ "ExitProcess", (void *)ExitProcess },
	{ 0, 0 }
};

void *k32_lookup(const char *dll, const char *name)
{
	const struct k32_entry *tabs[] = { k32_base_table, k32_misc_table, k32_mem_table, k32_str_table,
		k32_file_table, k32_mod_table };
	const struct k32_entry *e;
	unsigned i;
	if (!ci_eq(dll, "KERNEL32.dll"))
		return 0;
	for (i = 0; i < sizeof tabs / sizeof tabs[0]; i++) {
		for (e = tabs[i]; e->name; e++) {
			if (ci_eq(name, e->name))
				return e->fn;
		}
	}
	return 0;
}

int k32_is_builtin(const char *dll)
{
	return ci_eq(dll, "KERNEL32.dll");
}
