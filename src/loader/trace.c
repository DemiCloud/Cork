/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Import call tracer. Each bound import gets a thunk:
 *   pushal; push name; call trace_log; add esp,4; popal; jmp real
 * The tail jmp leaves the caller's stdcall frame, args and eax untouched.
 * Thunks live in dpmi_alloc'd memory, executable because CS and DS are both
 * flat base 0. Some file/drive functions get a wrapper that also logs
 * arguments and the return value. */
#include "trace.h"
#include "dos.h"
#include "dpmi.h"
#include "util.h"
#include "irq.h"

#define STD __attribute__((stdcall))
#define THUNK 24
#define POOL 65536
#define MAXLINES 150000

int trace_on;
void trace_log(const char *name);

static const char *pend;	/* collapsed name awaiting output */
static unsigned pend_n;
static unsigned lines;
static int busy;

/* Per-name call counts (by name pointer). A name seen more than HOTMAX
 * times is only logged every HOTEVERY calls, as "T name #N". */
#define HOTMAX 100
#define HOTEVERY 200000
#define HOTSLOTS 512
static const char *hot_name[HOTSLOTS];
static unsigned hot_cnt[HOTSLOTS];

static unsigned hot_count(const char *name)
{
	unsigned i = ((unsigned)name >> 2) * 2654435761u >> 23;
	while (hot_name[i % HOTSLOTS] && hot_name[i % HOTSLOTS] != name)
		i++;
	i %= HOTSLOTS;
	hot_name[i] = name;
	return ++hot_cnt[i];
}

void trace_init(void)
{
#ifdef DOSPE_TRACE
	trace_on = 1;
	prof_on = 1;
	wd_limit = 12 * 1024;
#else
	int h = dos_open("DOSPE.TRC");
	if (h >= 0) {
		dos_close(h);
		trace_on = 1;
		prof_on = 1;
	wd_limit = 12 * 1024;
	}
#endif
}

void trace_flush(void)
{
	if (!pend)
		return;
	dos_puts("T ");
	dos_puts(pend);
	if (pend_n > 1) {
		dos_puts(" x");
		put_dec(pend_n);
	}
	dos_puts(" @");
	put_dec(irq_ticks);
	dos_puts("\r\n");
	pend = 0;
	pend_n = 0;
}

void trace_log(const char *name)
{
	if (busy)
		return;
	busy = 1;
	if (pend != name) {
		unsigned n = hot_count(name);
		if (n > HOTMAX) {
			if (n % HOTEVERY == 0) {
				trace_flush();
				dos_puts("T ");
				dos_puts(name);
				dos_puts(" #");
				put_dec(n);
				dos_puts("\r\n");
			}
			busy = 0;
			return;
		}
	}
	if (pend == name) {
		pend_n++;
	} else {
		trace_flush();
		if (lines < MAXLINES) {
			lines++;
			pend = name;
			pend_n = 1;
		}
	}
	busy = 0;
}

/* ---- detail wrappers ---- */

static void dstr(const char *s)
{
	unsigned i;
	if (!s) {
		dos_puts("NULL");
		return;
	}
	dos_write("\"", 1);
	for (i = 0; i < 100 && s[i]; i++)
		dos_write(s + i, 1);
	dos_write("\"", 1);
}

static void dhex(unsigned v)
{
	dos_puts("0x");
	put_hex(v);
}

static void dbegin(const char *name)
{
	trace_flush();
	dos_puts("  ");
	dos_puts(name);
	dos_puts("(");
}

static void dend(unsigned ret)
{
	dos_puts(") = ");
	dhex(ret);
	dos_puts("\r\n");
}

extern unsigned GetDriveTypeA(const char *) STD;
extern int GetVolumeInformationA(const char *, char *, unsigned long, unsigned long *,
				 unsigned long *, unsigned long *, char *, unsigned long) STD;
extern void *CreateFileA(const char *, unsigned long, unsigned long, void *, unsigned long,
			 unsigned long, void *) STD;
extern void *FindFirstFileA(const char *, void *) STD;
extern unsigned long GetFileAttributesA(const char *) STD;
extern int SetCurrentDirectoryA(const char *) STD;
extern unsigned long GetPrivateProfileStringA(const char *, const char *, const char *, char *,
					      unsigned long, const char *) STD;
extern unsigned GetPrivateProfileIntA(const char *, const char *, int, const char *) STD;
extern unsigned long SearchPathA(const char *, const char *, const char *, unsigned long, char *,
				 char **) STD;

static STD unsigned w_GetDriveTypeA(const char *r)
{
	unsigned v = GetDriveTypeA(r);
	dbegin("GetDriveTypeA"); dstr(r); dend(v);
	return v;
}

static STD int w_GetVolumeInformationA(const char *root, char *label, unsigned long ls,
	unsigned long *ser, unsigned long *mc, unsigned long *fl, char *fs, unsigned long fss)
{
	int v = GetVolumeInformationA(root, label, ls, ser, mc, fl, fs, fss);
	dbegin("GetVolumeInformationA"); dstr(root);
	dos_puts(" label="); if (v && label && ls) dstr(label); else dos_puts("-");
	dos_puts(" fs="); if (v && fs && fss) dstr(fs); else dos_puts("-");
	dend((unsigned)v);
	return v;
}

static STD void *w_CreateFileA(const char *n, unsigned long a, unsigned long s, void *sa,
			       unsigned long d, unsigned long f, void *t)
{
	void *v = CreateFileA(n, a, s, sa, d, f, t);
	dbegin("CreateFileA"); dstr(n);
	dos_puts(" access="); dhex(a);
	dos_puts(" disp="); dhex(d);
	dend((unsigned)v);
	return v;
}

static STD void *w_FindFirstFileA(const char *n, void *fd)
{
	void *v = FindFirstFileA(n, fd);
	dbegin("FindFirstFileA"); dstr(n); dend((unsigned)v);
	return v;
}

static STD unsigned long w_GetFileAttributesA(const char *n)
{
	unsigned long v = GetFileAttributesA(n);
	dbegin("GetFileAttributesA"); dstr(n); dend((unsigned)v);
	return v;
}

static STD int w_SetCurrentDirectoryA(const char *n)
{
	int v = SetCurrentDirectoryA(n);
	dbegin("SetCurrentDirectoryA"); dstr(n); dend((unsigned)v);
	return v;
}

static STD unsigned long w_GetPrivateProfileStringA(const char *sec, const char *key,
	const char *def, char *buf, unsigned long n, const char *file)
{
	unsigned long v = GetPrivateProfileStringA(sec, key, def, buf, n, file);
	dbegin("GetPrivateProfileStringA"); dstr(sec); dos_puts(" "); dstr(key);
	dos_puts(" "); dstr(file); dos_puts(" -> ");
	if (sec && key && n) dstr(buf); else dos_puts("-");
	dend((unsigned)v);
	return v;
}

static STD unsigned w_GetPrivateProfileIntA(const char *sec, const char *key, int def,
					    const char *file)
{
	unsigned v = GetPrivateProfileIntA(sec, key, def, file);
	dbegin("GetPrivateProfileIntA"); dstr(sec); dos_puts(" "); dstr(key);
	dos_puts(" "); dstr(file); dend(v);
	return v;
}

static STD unsigned long w_SearchPathA(const char *path, const char *file, const char *ext,
				       unsigned long n, char *buf, char **fp)
{
	unsigned long v = SearchPathA(path, file, ext, n, buf, fp);
	dbegin("SearchPathA"); dstr(path); dos_puts(" "); dstr(file); dos_puts(" "); dstr(ext);
	dos_puts(" -> "); if (v && v < n) dstr(buf); else dos_puts("-");
	dend((unsigned)v);
	return v;
}

extern void *HeapCreate(unsigned long, unsigned long, unsigned long) STD;
extern void *HeapAlloc(void *, unsigned long, unsigned long) STD;
extern void *GlobalAlloc(unsigned, unsigned long) STD;

static STD void *w_HeapCreate(unsigned long o, unsigned long i, unsigned long m)
{
	void *v = HeapCreate(o, i, m);
	dbegin("HeapCreate"); dhex(o); dos_puts(" init="); dhex(i);
	dos_puts(" max="); dhex(m); dend((unsigned)v);
	return v;
}

/* Only large allocations are worth a line. */
static STD void *w_HeapAlloc(void *h, unsigned long f, unsigned long n)
{
	void *v = HeapAlloc(h, f, n);
	if (n >= 0x10000) {
		dbegin("HeapAlloc"); dhex(n); dend((unsigned)v);
	}
	return v;
}

static STD void *w_GlobalAlloc(unsigned f, unsigned long n)
{
	void *v = GlobalAlloc(f, n);
	if (n >= 0x10000) {
		dbegin("GlobalAlloc"); dhex(n); dend((unsigned)v);
	}
	return v;
}

static const struct { const char *name; void *fn; } wrappers[] = {
	{ "HeapCreate", (void *)w_HeapCreate },
	{ "HeapAlloc", (void *)w_HeapAlloc },
	{ "GlobalAlloc", (void *)w_GlobalAlloc },
	{ "GetDriveTypeA", (void *)w_GetDriveTypeA },
	{ "GetVolumeInformationA", (void *)w_GetVolumeInformationA },
	{ "CreateFileA", (void *)w_CreateFileA },
	{ "FindFirstFileA", (void *)w_FindFirstFileA },
	{ "GetFileAttributesA", (void *)w_GetFileAttributesA },
	{ "SetCurrentDirectoryA", (void *)w_SetCurrentDirectoryA },
	{ "GetPrivateProfileStringA", (void *)w_GetPrivateProfileStringA },
	{ "GetPrivateProfileIntA", (void *)w_GetPrivateProfileIntA },
	{ "SearchPathA", (void *)w_SearchPathA },
	/* RegOpenKeyExA / RegQueryValueExA: not built in yet; add wrappers with them */
};

void *trace_hook(const char *name, void *fn)
{
	static unsigned char *pool;
	static unsigned used = POOL;
	unsigned char *t;
	unsigned i, v;

	if (!trace_on || !fn)
		return fn;
	for (i = 0; i < sizeof wrappers / sizeof wrappers[0]; i++)
		if (strcmp(name, wrappers[i].name) == 0) {
			fn = wrappers[i].fn;
			break;
		}
	if (used + THUNK > POOL) {
		pool = dpmi_alloc(POOL);
		if (!pool)
			return fn;
		used = 0;
	}
	t = pool + used;
	used += THUNK;
	t[0] = 0x60;				/* pushal */
	t[1] = 0x68;				/* push imm32 name */
	v = (unsigned)name;
	memcpy(t + 2, &v, 4);
	t[6] = 0xE8;				/* call trace_log */
	v = (unsigned)trace_log - ((unsigned)t + 11);
	memcpy(t + 7, &v, 4);
	t[11] = 0x83; t[12] = 0xC4; t[13] = 0x04;	/* add esp,4 */
	t[14] = 0x61;				/* popal */
	t[15] = 0xE9;				/* jmp fn */
	v = (unsigned)fn - ((unsigned)t + 20);
	memcpy(t + 16, &v, 4);
	return t;
}
