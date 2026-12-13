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
#include "crash.h"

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

/* Marker file: optional decimal seconds for the watchdog (default 60, 0 off). */
static int marker(unsigned *secs)
{
	char b[12];
	int h = dos_open("CORK.TRC"), n, i;
	unsigned v = 0;
	*secs = 60;
	if (h < 0)
		h = dos_open("C:\\CORK.TRC");	/* shell batches change drive */
	if (h < 0)
		return 0;
	n = dos_read(h, b, sizeof b);
	dos_close(h);
	for (i = 0; i < n && b[i] >= '0' && b[i] <= '9'; i++)
		v = v * 10 + (unsigned)(b[i] - '0');
	if (i > 0)
		*secs = v;
	return 1;
}

void trace_init(void)
{
#ifdef CORK_TRACE
	trace_on = 1;
	prof_on = 1;
	wd_limit = 60 * 1024;
#else
	unsigned secs;
	int h;
	if (marker(&secs)) {
		trace_on = 1;
		prof_on = 1;
		wd_limit = secs * 1024;
	}
	h = dos_open("CORK.WDG");
	if (h < 0)
		h = dos_open("C:\\CORK.WDG");
	if (h >= 0) {
		dos_close(h);
		wd_limit = 60 * 1024;	/* hang watchdog only, no trace */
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
	crash_note(name);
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

/* A traced event line (a string literal) with the same repeat limits as
 * import calls: the first HOTMAX are printed, then one "line #N" per
 * HOTEVERY. Returns nonzero when printed in full, so the caller may add
 * detail lines. */
int trace_event(const char *line)
{
	unsigned n;
	if (!trace_on || busy)
		return 0;
	busy = 1;
	trace_flush();
	n = hot_count(line);
	if (n <= HOTMAX && lines < MAXLINES) {
		lines++;
		dos_puts(line);
		dos_puts("\r\n");
		busy = 0;
		return 1;
	}
	if (n > HOTMAX && n % HOTEVERY == 0) {
		dos_puts(line);
		dos_puts(" #");
		put_dec(n);
		dos_puts("\r\n");
	}
	busy = 0;
	return 0;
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

extern unsigned long GetFullPathNameA(const char *, unsigned long, char *, char **) STD;
extern unsigned long GetModuleFileNameA(void *, char *, unsigned long) STD;
extern char *GetCommandLineA(void) STD;

static STD unsigned long w_GetFullPathNameA(const char *n, unsigned long sz, char *buf, char **fp)
{
	unsigned long v = GetFullPathNameA(n, sz, buf, fp);
	dbegin("GetFullPathNameA"); dstr(n);
	dos_puts(" -> "); if (v && v < sz) dstr(buf); else dos_puts("-");
	dend((unsigned)v);
	return v;
}

static STD char *w_GetCommandLineA(void)
{
	char *v = GetCommandLineA();
	dbegin("GetCommandLineA");
	dos_puts("-> "); dstr(v);
	dend((unsigned)v);
	return v;
}

static STD unsigned long w_GetModuleFileNameA(void *m, char *buf, unsigned long sz)
{
	unsigned long v = GetModuleFileNameA(m, buf, sz);
	dbegin("GetModuleFileNameA"); dhex((unsigned)m);
	dos_puts(" -> "); if (v && sz) dstr(buf); else dos_puts("-");
	dend((unsigned)v);
	return v;
}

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

extern int TextOutA(void *, int, int, const char *, int) STD;
extern int DrawTextA(void *, const char *, int, void *, unsigned) STD;

static STD int w_TextOutA(void *dc, int x, int y, const char *s, int n)
{
	int v = TextOutA(dc, x, y, s, n);
	dbegin("TextOutA"); dstr(s); dend((unsigned)v);
	return v;
}

static STD int w_DrawTextA(void *dc, const char *s, int n, void *r, unsigned f)
{
	int v = DrawTextA(dc, s, n, r, f);
	dbegin("DrawTextA"); dstr(s); dend((unsigned)v);
	return v;
}

extern void *CreateWindowExA(unsigned, const char *, const char *, unsigned, int, int, int, int,
			     void *, void *, void *, void *) STD;
extern int LoadStringA(void *, unsigned, char *, int) STD;

static STD void *w_CreateWindowExA(unsigned ex, const char *cls, const char *title, unsigned st,
				   int x, int y, int w, int h, void *par, void *menu, void *inst,
				   void *prm)
{
	void *v = CreateWindowExA(ex, cls, title, st, x, y, w, h, par, menu, inst, prm);
	dbegin("CreateWindowExA");
	if ((unsigned)cls > 0xFFFF) dstr(cls); else dhex((unsigned)cls);
	dos_puts(" "); if ((unsigned)title > 0xFFFF) dstr(title); else dos_puts("-");
	dos_puts(" style="); dhex(st);
	dos_puts(" "); put_dec((unsigned)w); dos_puts("x"); put_dec((unsigned)h);
	dos_puts(" at "); dhex((unsigned)x); dos_puts(","); dhex((unsigned)y);
	dend((unsigned)v);
	return v;
}

static STD int w_LoadStringA(void *inst, unsigned id, char *buf, int n)
{
	int v = LoadStringA(inst, id, buf, n);
	dbegin("LoadStringA"); dhex(id); dos_puts(" "); dstr(buf); dend((unsigned)v);
	return v;
}

extern int GetDiskFreeSpaceA(const char *, unsigned long *, unsigned long *, unsigned long *,
			     unsigned long *) STD;

static STD int w_GetDiskFreeSpaceA(const char *r, unsigned long *a, unsigned long *b,
				   unsigned long *c, unsigned long *d)
{
	int v = GetDiskFreeSpaceA(r, a, b, c, d);
	dbegin("GetDiskFreeSpaceA"); dstr(r);
	if (v && a && b && c && d) {
		dos_puts(" spc="); put_dec(*a); dos_puts(" bps="); put_dec(*b);
		dos_puts(" free="); put_dec(*c); dos_puts(" total="); put_dec(*d);
	}
	dend((unsigned)v);
	return v;
}

extern unsigned long SetFilePointer(void *, long, long *, unsigned long) STD;
extern int ReadFile(void *, void *, unsigned long, unsigned long *, void *) STD;

static STD unsigned long w_SetFilePointer(void *h, long lo, long *hi, unsigned long m)
{
	long hv = hi ? *hi : 0;
	unsigned long v = SetFilePointer(h, lo, hi, m);
	dbegin("SetFilePointer"); dhex((unsigned)h); dos_puts(" lo="); dhex((unsigned)lo);
	dos_puts(" hi="); dhex((unsigned)hv); dos_puts(" m="); dhex(m);
	dend((unsigned)v);
	return v;
}

static STD int w_ReadFile(void *h, void *b, unsigned long n, unsigned long *got, void *ov)
{
	int v = ReadFile(h, b, n, got, ov);
	dbegin("ReadFile"); dhex((unsigned)h); dos_puts(" n="); dhex(n);
	dos_puts(" got="); dhex(got ? *got : 0);
	if (v && got && *got >= 8) {
		unsigned i, sum = 0;
		for (i = 0; i < *got; i++)
			sum = (sum << 1 | sum >> 31) ^ ((unsigned char *)b)[i];
		dos_puts(" ["); dhex(((unsigned *)b)[0]); dos_puts(" "); dhex(((unsigned *)b)[1]); dos_puts("] rolxor=");
		dhex(sum);
	}
	dend((unsigned)v);
	return v;
}

extern int WriteFile(void *, const void *, unsigned long, unsigned long *, void *) STD;

static STD int w_WriteFile(void *h, const void *b, unsigned long n, unsigned long *put, void *ov)
{
	int v = WriteFile(h, b, n, put, ov);
	dbegin("WriteFile"); dhex((unsigned)h); dos_puts(" n="); dhex(n);
	if (h == (void *)1 || h == (void *)2 || n < 4096) {
		unsigned i;
		dos_puts(" \"");
		for (i = 0; i < n && i < 100; i++) {
			char c = ((const char *)b)[i];
			char t[2] = { c >= 32 && c < 127 ? c : '.', 0 };
			dos_puts(t);
		}
		dos_puts("\"");
	}
	dend((unsigned)v);
	return v;
}

extern int wvsprintfA(char *, const char *, void *) STD;

static STD int w_wvsprintfA(char *buf, const char *fmt, void *args)
{
	int v = wvsprintfA(buf, fmt, args);
	dbegin("wvsprintfA"); dstr(buf); dend((unsigned)v);
	return v;
}

extern unsigned long GetFileSize(void *, unsigned long *) STD;

static STD unsigned long w_GetFileSize(void *h, unsigned long *hi)
{
	unsigned long v = GetFileSize(h, hi);
	dbegin("GetFileSize"); dhex((unsigned)h); dend(v);
	return v;
}

extern void *FindResourceA(void *, const char *, const char *) STD;

static STD void *w_FindResourceA(void *m, const char *n, const char *t)
{
	void *v = FindResourceA(m, n, t);
	dbegin("FindResourceA"); dhex((unsigned)m); dos_puts(" ");
	if ((unsigned)n >= 0x10000) dstr(n); else dhex((unsigned)n);
	dos_puts(" "); if ((unsigned)t >= 0x10000) dstr(t); else dhex((unsigned)t);
	dend((unsigned)v);
	return v;
}

extern int PostMessageA(void *, unsigned, unsigned, long) STD;

static STD int w_PostMessageA(void *h, unsigned m, unsigned w, long l)
{
	int v = PostMessageA(h, m, w, l);
	dos_puts("POST "); dhex((unsigned)h); dos_puts(" "); dhex(m); dos_puts(" "); dhex(w);
	dos_puts(" = "); dhex((unsigned)v); dos_puts("\r\n");
	return v;
}

extern void SetLastError(unsigned long) STD;

static STD void w_SetLastError(unsigned long e)
{
	SetLastError(e);
	dbegin("SetLastError"); dhex(e); dend(0);
}

struct crit;
extern void EnterCriticalSection(struct crit *) STD;

static STD void w_EnterCriticalSection(struct crit *c)
{
	dbegin("EnterCS"); dhex((unsigned)c); dos_puts(" ret="); dhex((unsigned)__builtin_return_address(0)); dend(0);
	EnterCriticalSection(c);
}

static const struct { const char *name; void *fn; } wrappers[] = {
	{ "EnterCriticalSection", (void *)w_EnterCriticalSection },
	{ "SetLastError", (void *)w_SetLastError },
	{ "PostMessageA", (void *)w_PostMessageA },
	{ "FindResourceA", (void *)w_FindResourceA },
	{ "GetFileSize", (void *)w_GetFileSize },
	{ "wvsprintfA", (void *)w_wvsprintfA },
	{ "SetFilePointer", (void *)w_SetFilePointer },
	{ "ReadFile", (void *)w_ReadFile },
	{ "WriteFile", (void *)w_WriteFile },
	{ "GetDiskFreeSpaceA", (void *)w_GetDiskFreeSpaceA },
	{ "CreateWindowExA", (void *)w_CreateWindowExA },
	{ "LoadStringA", (void *)w_LoadStringA },
	{ "TextOutA", (void *)w_TextOutA },
	{ "DrawTextA", (void *)w_DrawTextA },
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
	{ "GetFullPathNameA", (void *)w_GetFullPathNameA },
	{ "GetModuleFileNameA", (void *)w_GetModuleFileNameA },
	{ "GetCommandLineA", (void *)w_GetCommandLineA },
	/* RegOpenKeyExA / RegQueryValueExA: not built in yet; add wrappers with them */
};

void *trace_hook(const char *name, void *fn)
{
	static unsigned char *pool;
	static unsigned used = POOL;
	unsigned char *t;
	unsigned i, v;

	if (!fn)
		return fn;
	/* Without CORK.TRC the thunk only records the name in the crash ring. */
	if (trace_on)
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
	v = (unsigned)(trace_on ? (void *)trace_log : (void *)crash_note) - ((unsigned)t + 11);
	memcpy(t + 7, &v, 4);
	t[11] = 0x83; t[12] = 0xC4; t[13] = 0x04;	/* add esp,4 */
	t[14] = 0x61;				/* popal */
	t[15] = 0xE9;				/* jmp fn */
	v = (unsigned)fn - ((unsigned)t + 20);
	memcpy(t + 16, &v, 4);
	return t;
}
