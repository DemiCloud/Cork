/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Minimal KERNEL32 implementations for the loader's bound imports.
 * WriteFile goes straight to INT 21h AH=40h on the caller's handle. */
#include "k32.h"
#include "pe.h"
#include "dos.h"
#include "trace.h"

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
	struct dosregs r;
	unsigned long total = 0;
	int err;
	(void)ovl;
	k32_rc_sync();
	/* chunked: INT 21h goes through the DPMI host's transfer buffer */
	while (total < n) {
		unsigned long c = n - total;
		if (c > 0x4000)
			c = 0x4000;
		r.ax = 0x4000;
		r.bx = (unsigned)(int)h;
		r.cx = (unsigned)c;
		r.dx = (unsigned)buf + (unsigned)total;
		err = dos_call(&r);
		if (err) {
			SetLastError((unsigned long)err);
			if (written)
				*written = total;
			return 0;
		}
		total += r.ax;
		if (r.ax < c) {
			SetLastError(112);	/* ERROR_DISK_FULL */
			if (written)
				*written = total;
			return 0;
		}
	}
	if (written)
		*written = total;
	return 1;
}

void ExitProcess(unsigned code)
{
	pe_process_detach();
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

static void *lookup_raw(const char *dll, const char *name)
{
	const struct k32_entry *tabs[] = { k32_base_table, k32_misc_table, k32_mem_table, k32_str_table,
		k32_file_table, k32_mod_table, k32_time_table, k32_thread_table, k32_ext_table };
	const struct k32_entry *e;
	unsigned i;
	{
		static const struct { const char *dll; const struct k32_entry *tab, *tab2; } other[] = {
			{ "USER32.dll", u32_table, u32x_table }, { "GDI32.dll", gdi_table, gdix_table },
			{ "VERSION.dll", ver_table }, { "ADVAPI32.dll", adv_table, advx_table },
			{ "SHELL32.dll", shl_table, shlx_table }, { "WINMM.dll", winmm_table },
			{ "CRTDLL.dll", crtdll_table }, { "COMDLG32.dll", comdlg_table, comdlgx_table },
			{ "DDRAW.dll", ddraw_table }, { "DSOUND.dll", dsound_table }, { "DINPUT.dll", dinput_table },
			{ "COMCTL32.dll", comctl_table }, { "WINSPOOL.DRV", winspool_table },
			{ "ole32.dll", ole32_table }, { "DPLAYX.dll", dplayx_table }, { "DPLAY.dll", dplayx_table },
		};
		for (i = 0; i < sizeof other / sizeof other[0]; i++) {
			if (!ci_eq(dll, other[i].dll))
				continue;
			for (e = other[i].tab; e->name; e++)
				if (ci_eq(name, e->name))
					return e->fn;
			for (e = other[i].tab2; e && e->name; e++)
				if (ci_eq(name, e->name))
					return e->fn;
			return 0;
		}
	}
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

void *k32_lookup(const char *dll, const char *name)
{
	return trace_hook(name, lookup_raw(dll, name));
}

void *wsock_ordinal(unsigned ord);
void *dplayx_ordinal(unsigned ord);
void *dplay_ordinal(unsigned ord);
void *k32_lookup_ord(const char *dll, unsigned ord)
{
	if (ci_eq(dll, "DSOUND.dll") && (ord == 1 || ord == 2))
		return lookup_raw(dll, ord == 1 ? "DirectSoundCreate" : "DirectSoundEnumerateA");
	if (ci_eq(dll, "DPLAYX.dll"))
		return dplayx_ordinal(ord);
	if (ci_eq(dll, "DPLAY.dll"))
		return dplay_ordinal(ord);
	if (ci_eq(dll, "COMCTL32.dll"))
		return comctl_ordinal(ord);
	return ci_eq(dll, "WSOCK32.dll") ? wsock_ordinal(ord) : 0;
}

int k32_is_builtin(const char *dll)
{
	return ci_eq(dll, "WSOCK32.dll") || ci_eq(dll, "KERNEL32.dll") || ci_eq(dll, "USER32.dll") ||
	       ci_eq(dll, "GDI32.dll") || ci_eq(dll, "VERSION.dll") ||
	       ci_eq(dll, "ADVAPI32.dll") || ci_eq(dll, "SHELL32.dll") ||
	       ci_eq(dll, "WINMM.dll") ||
	       ci_eq(dll, "CRTDLL.dll") || ci_eq(dll, "COMDLG32.dll") ||
	       ci_eq(dll, "DDRAW.dll") || ci_eq(dll, "DSOUND.dll") || ci_eq(dll, "DINPUT.dll") ||
	       ci_eq(dll, "COMCTL32.dll") || ci_eq(dll, "WINSPOOL.DRV") ||
	       ci_eq(dll, "ole32.dll") || ci_eq(dll, "DPLAYX.dll") || ci_eq(dll, "DPLAY.dll");
}
