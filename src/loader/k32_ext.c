/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 odds and ends: file mappings (in memory), VirtualAlloc, locale
 * info, system info, temp names, interlocked ops, MulDiv, process stubs. */
#include "guard.h"
#include "k32.h"
#include "util.h"
#include "names.h"
#include "dos.h"
#include "trace.h"

#define STD __attribute__((stdcall))
#define INVALID_HANDLE ((void *)-1)
#define HEAP_ZERO_MEMORY 0x8

STD unsigned long SetFilePointer(void *h, long lo, long *hi, unsigned long method);
STD unsigned long GetEnvironmentVariableA(const char *name, char *buf, unsigned long size);

/* ---- file mappings: the whole file is read into memory ---- */

struct fmap {
	int used;	/* slot in use */
	int open;	/* handles not yet closed */
	char name[64];	/* named mappings are shared by every creator */
	int views;
	unsigned char *data;
	unsigned long size;
};

static struct fmap maps[16];

static unsigned long file_size(void *h)
{
	unsigned long cur, end;

	cur = SetFilePointer(h, 0, 0, 1);
	if (cur == 0xFFFFFFFFul)
		return 0xFFFFFFFFul;
	end = SetFilePointer(h, 0, 0, 2);
	SetFilePointer(h, (long)cur, 0, 0);
	return end;
}

STD unsigned long GetFileSize(void *h, unsigned long *hi)
{
	if (hi)
		*hi = 0;
	return file_size(h);
}

static void map_release(struct fmap *m)
{
	if (m->open <= 0 && m->views == 0) {
		HeapFree(0, 0, m->data);
		m->used = 0;
	}
}

int k32_map_close(void *h)
{
	struct fmap *m = h;

	if (m < maps || m >= maps + 16 || !m->used || m->open <= 0)
		return 0;
	m->open--;
	map_release(m);
	return 1;
}

STD void *CreateFileMappingA(void *file, void *sa, unsigned long prot, unsigned long hi,
			     unsigned long lo, const char *name)
{
	struct fmap *m;
	unsigned long fsz = 0, size = lo, got, pos, i;

	(void)sa; (void)prot;
	if (hi) {
		SetLastError(8);
		return 0;
	}
	if (name && *name) {
		for (m = maps; m < maps + 16; m++)
			if (m->used && m->open > 0 && strcmp(m->name, name) == 0) {
				m->open++;
				SetLastError(0xB7);	/* ERROR_ALREADY_EXISTS */
				return m;
			}
	}
	for (m = maps; m < maps + 16 && m->used; m++)
		;
	if (m == maps + 16) {
		SetLastError(8);
		return 0;
	}
	if (file != INVALID_HANDLE) {
		fsz = file_size(file);
		if (fsz == 0xFFFFFFFFul) {
			SetLastError(6);
			return 0;
		}
		if (size < fsz)
			size = fsz;
	}
	if (size == 0) {
		SetLastError(87);
		return 0;
	}
	m->data = HeapAlloc(0, HEAP_ZERO_MEMORY, size);
	if (!m->data) {
		SetLastError(8);
		return 0;
	}
	if (fsz) {
		pos = SetFilePointer(file, 0, 0, 1);
		SetFilePointer(file, 0, 0, 0);
		for (i = 0; i < fsz;) {
			unsigned long c = fsz - i;
			if (c > 0x10000)
				c = 0x10000;
			if (!ReadFile(file, m->data + i, c, &got, 0) || got == 0)
				break;
			i += got;
		}
		SetFilePointer(file, (long)pos, 0, 0);
	}
	m->used = 1;
	m->open = 1;
	m->views = 0;
	m->size = size;
	m->name[0] = 0;
	if (name && strlen(name) < sizeof m->name) {
		unsigned long k;
		for (k = 0; (m->name[k] = name[k]) != 0; k++)
			;
	}
	SetLastError(0);
	return m;
}

STD void *MapViewOfFile(void *h, unsigned long access, unsigned long hi, unsigned long lo,
			unsigned long len)
{
	struct fmap *m = h;

	(void)access; (void)len;
	if (m < maps || m >= maps + 16 || !m->used || m->open <= 0 || hi || lo >= m->size) {
		SetLastError(6);
		return 0;
	}
	m->views++;
	return m->data + lo;
}

STD int UnmapViewOfFile(void *p)
{
	struct fmap *m;

	for (m = maps; m < maps + 16; m++) {
		if (m->used && m->views > 0 && (unsigned char *)p >= m->data &&
		    (unsigned char *)p < m->data + m->size) {
			m->views--;
			map_release(m);
			return 1;
		}
	}
	SetLastError(487);	/* ERROR_INVALID_ADDRESS */
	return 0;
}

/* ---- VirtualAlloc: 64K-aligned, zeroed, from the heap arena ---- */

#define MEM_RELEASE 0x8000
#define MEM_DECOMMIT 0x4000
#define VA_MAGIC 0x5641504Du

STD void *VirtualAlloc(void *addr, unsigned long size, unsigned long type, unsigned long prot)
{
	unsigned char *raw, *p;

	(void)prot;
	if (trace_on) {
		dos_puts("  VirtualAlloc size="); put_hex(size);
		dos_puts(" type="); put_hex(type); dos_puts("\r\n");
	}
	if (addr)	/* committing inside a region we already handed out */
		return addr;
	if (size == 0 || size > 0x70000000ul || !(type & 0x3000)) {
		SetLastError(87);
		return 0;
	}
	size = (size + 4095) & ~4095ul;
	raw = HeapAlloc(0, HEAP_ZERO_MEMORY, size + 65536 + 8);
	if (!raw) {
		if (trace_on)
			dos_puts("  VirtualAlloc FAILED\r\n");
		SetLastError(8);
		return 0;
	}
	/* Win32 allocation granularity is 64 KiB; Storm's heap headers
	 * store the block address >> 16 */
	p = (unsigned char *)(((unsigned long)raw + 8 + 65535) & ~65535ul);
	((unsigned long *)p)[-2] = (unsigned long)raw;
	((unsigned long *)p)[-1] = VA_MAGIC;
	return p;
}

STD int VirtualFree(void *p, unsigned long size, unsigned long type)
{
	unsigned long *h = p;

	if (!p)
		return 0;
	if (type & MEM_DECOMMIT)
		return 1;
	if (!(type & MEM_RELEASE) || size != 0 || ((unsigned long)p & 4095) || h[-1] != VA_MAGIC) {
		SetLastError(487);
		return 0;
	}
	h[-1] = 0;
	HeapFree(0, 0, (void *)h[-2]);
	return 1;
}

STD int VirtualLock(void *p, unsigned long n)
{
	(void)p; (void)n;
	return 1;
}

STD int VirtualUnlock(void *p, unsigned long n)
{
	(void)p; (void)n;
	SetLastError(158);	/* ERROR_NOT_LOCKED */
	return 0;
}

/* ---- process, system, misc ---- */

extern void loader_restart(void) __attribute__((noreturn));
const char *pe_module_path(unsigned base);
unsigned pe_main_base(void);

/* Nonzero when app names a program other than the running one. */
static int cmd_is_other(const char *app)
{
	const char *me = pe_module_path(pe_main_base()), *a, *b;
	if (!me)
		return 1;
	for (a = app, b = app; *a; a++)
		if (*a == '\\' || *a == '/')
			b = a + 1;
	app = b;
	for (a = me, b = me; *a; a++)
		if (*a == '\\' || *a == '/')
			b = a + 1;
	for (; *app && *b; app++, b++)
		if ((*app | 32) != (*b | 32))
			return 1;
	return *app != *b;
}

STD int CreateProcessA(const char *app, char *cmd, void *pa, void *ta, int inherit,
		       unsigned long flags, void *env, const char *dir, void *si, void *pi)
{
	if (trace_on) {
		dos_puts("CreateProcessA app=");
		dos_puts(app ? app : "(null)");
		dos_puts(" cmd=");
		dos_puts(cmd ? cmd : "(null)");
		dos_puts("\r\n");
	}
	(void)pa; (void)ta; (void)inherit; (void)flags;
	(void)env; (void)dir; (void)si;
	{
		char n[80] = "CreateProcessA app=";
		unsigned o = 19, i;
		const char *q = app ? app : "(null)";
		for (i = 0; q[i] && o < 50; i++)
			n[o++] = q[i];
		for (q = " cmd="; *q; q++)
			n[o++] = *q;
		q = cmd ? cmd : "(null)";
		for (i = 0; q[i] && o < 76; i++)
			n[o++] = q[i];
		n[o] = 0;
		guard_note(n);
	}
	if (app && !cmd_is_other(app)) {
		/* One process only: a program starting a copy of itself (Diablo
		 * does, to get a clean address space) becomes that copy. */
		if (pi)
			((unsigned long *)pi)[0] = ((unsigned long *)pi)[1] = 0x1000;
		loader_restart();
	}
	SetLastError(2);
	return 0;
}

STD unsigned long GetCurrentProcessId(void)
{
	return 0x200;
}

STD int GetExitCodeProcess(void *h, unsigned long *code)
{
	(void)h;
	if (!code) {
		SetLastError(87);
		return 0;
	}
	*code = 259;	/* STILL_ACTIVE */
	return 1;
}

STD void *GetProcessHeap(void)
{
	static char heap[8];
	return heap;
}

struct sysinfo {
	unsigned short arch, reserved;
	unsigned long page, min_addr, max_addr, mask, ncpu, type, gran;
	unsigned short level, rev;
};

STD void GetSystemInfo(struct sysinfo *si)
{
	memset(si, 0, sizeof *si);
	si->arch = 0;	/* PROCESSOR_ARCHITECTURE_INTEL */
	si->page = 4096;
	si->min_addr = 0x10000;
	si->max_addr = 0x7FFEFFFF;
	si->mask = 1;
	si->ncpu = 1;
	si->type = 586;
	si->gran = 0x10000;
	si->level = 5;
	si->rev = 0x0401;
}

STD long InterlockedIncrement(long *p)
{
	long v = 1;
	__asm__ volatile ("lock xaddl %0, %1" : "+r"(v), "+m"(*p) : : "memory", "cc");
	return v + 1;
}

STD long InterlockedExchange(long *p, long v)
{
	__asm__ volatile ("xchgl %0, %1" : "+r"(v), "+m"(*p) : : "memory");
	return v;
}

STD long InterlockedExchangeAdd(long *p, long v)
{
	__asm__ volatile ("lock xaddl %0, %1" : "+r"(v), "+m"(*p) : : "memory", "cc");
	return v;
}

STD long InterlockedCompareExchange(long *p, long x, long c)
{
	long old;
	__asm__ volatile ("lock cmpxchgl %2, %1" : "=a"(old), "+m"(*p) : "r"(x), "0"(c) : "memory", "cc");
	return old;
}

STD long InterlockedDecrement(long *p)
{
	long v = -1;
	__asm__ volatile ("lock xaddl %0, %1" : "+r"(v), "+m"(*p) : : "memory", "cc");
	return v - 1;
}

/* a * b / c rounded to nearest; -1 on c == 0 or overflow */
STD int MulDiv(int a, int b, int c)
{
	unsigned ua, ub, uc, lo, hi, q, r, half;
	int neg = 0;

	if (c == 0)
		return -1;
	if (a < 0) { ua = 0u - (unsigned)a; neg ^= 1; } else ua = (unsigned)a;
	if (b < 0) { ub = 0u - (unsigned)b; neg ^= 1; } else ub = (unsigned)b;
	if (c < 0) { uc = 0u - (unsigned)c; neg ^= 1; } else uc = (unsigned)c;
	__asm__ ("mull %3" : "=a"(lo), "=d"(hi) : "0"(ua), "r"(ub) : "cc");
	half = uc / 2;
	lo += half;
	if (lo < half)
		hi++;
	if (hi >= uc)
		return -1;
	__asm__ ("divl %4" : "=a"(q), "=d"(r) : "0"(lo), "1"(hi), "r"(uc) : "cc");
	if (q > (neg ? 0x80000000u : 0x7FFFFFFFu))
		return -1;
	return neg ? (int)(0u - q) : (int)q;
}

struct systime {
	unsigned short year, month, dow, day, hour, minute, second, ms;
};

STD int SystemTimeToFileTime(const struct systime *st, unsigned long *ft)
{
	static const unsigned short cum[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
	unsigned long long t;
	unsigned long y = st->year, y1, days;
	int leap;

	if (st->year < 1601 || st->month < 1 || st->month > 12 || st->day < 1 || st->day > 31 ||
	    st->hour > 23 || st->minute > 59 || st->second > 59 || st->ms > 999) {
		SetLastError(87);
		return 0;
	}
	leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
	y1 = y - 1;
	days = y1 * 365 + y1 / 4 - y1 / 100 + y1 / 400 - 584388ul;
	days += cum[st->month - 1] + (leap && st->month > 2) + st->day - 1;
	t = (unsigned long long)days * 86400 + st->hour * 3600ul + st->minute * 60ul + st->second;
	t = (t * 1000 + st->ms) * 10000;
	ft[0] = (unsigned long)t;
	ft[1] = (unsigned long)(t >> 32);
	return 1;
}

/* ---- locale: en-US only ---- */

static const char *locale_str(unsigned long type)
{
	switch (type & 0xFFFF) {
	case 0x01: return "0409";	/* LOCALE_ILANGUAGE */
	case 0x05: return "1";		/* ICOUNTRY */
	case 0x0B: return "437";	/* IDEFAULTCODEPAGE */
	case 0x0C: return ",";		/* SLIST */
	case 0x0E: return ".";		/* SDECIMAL */
	case 0x0F: return ",";		/* STHOUSAND */
	case 0x11: return "2";		/* IDIGITS */
	case 0x14: return "$";		/* SCURRENCY */
	case 0x1D: return "/";		/* SDATE */
	case 0x1E: return ":";		/* STIME */
	case 0x1004: return "1252";	/* IDEFAULTANSICODEPAGE */
	}
	return "";
}

STD int GetLocaleInfoA(unsigned long lcid, unsigned long type, char *buf, int n)
{
	const char *s = locale_str(type);
	int len = (int)strlen(s) + 1;

	(void)lcid;
	if (n == 0)
		return len;
	if (!buf || n < len) {
		SetLastError(122);
		return 0;
	}
	memcpy(buf, s, (unsigned)len);
	return len;
}

/* Only the US English locale is installed (see locale_str). */
STD int IsValidLocale(unsigned long lcid, unsigned long flags)
{
	(void)flags;
	return lcid == 0x0409 || lcid == 0x0009 || lcid == 0x0400 || lcid == 0x0800;
}

STD int GetLocaleInfoW(unsigned long lcid, unsigned long type, unsigned short *buf, int n)
{
	const char *s = locale_str(type);
	int i, len = (int)strlen(s) + 1;

	(void)lcid;
	if (n == 0)
		return len;
	if (!buf || n < len) {
		SetLastError(122);
		return 0;
	}
	for (i = 0; i < len; i++)
		buf[i] = (unsigned char)s[i];
	return len;
}

/* ---- FormatMessage: "Error N" for system messages ---- */

#define FM_ALLOCATE_BUFFER 0x100
#define FM_FROM_STRING 0x400
#define FM_FROM_SYSTEM 0x1000

STD unsigned long FormatMessageA(unsigned long flags, const void *src, unsigned long id,
				 unsigned long lang, char *buf, unsigned long size, void *args)
{
	char tmp[64];
	char dig[12];
	const char *s;
	unsigned n, i = 12;

	(void)lang; (void)args;
	if (flags & FM_FROM_STRING) {
		s = src;
	} else if (flags & FM_FROM_SYSTEM) {
		unsigned v = (unsigned)id;
		do {
			dig[--i] = (char)('0' + v % 10);
			v /= 10;
		} while (v);
		memcpy(tmp, "Error ", 6);
		memcpy(tmp + 6, dig + i, 12 - i);
		memcpy(tmp + 6 + 12 - i, "\r\n", 3);
		s = tmp;
	} else {
		SetLastError(87);
		return 0;
	}
	if (!s)
		return 0;
	n = strlen(s);
	if (flags & FM_ALLOCATE_BUFFER) {
		char *p = HeapAlloc(0, 0, n + 1);
		if (!p) {
			SetLastError(8);
			return 0;
		}
		memcpy(p, s, n + 1);
		*(char **)buf = p;
		return n;
	}
	if (!buf || size < n + 1) {
		SetLastError(122);
		return 0;
	}
	memcpy(buf, s, n + 1);
	return n;
}

/* ---- temp files ---- */

STD unsigned long GetTempPathA(unsigned long n, char *buf)
{
	char t[260];
	unsigned len;

	len = (unsigned)GetEnvironmentVariableA("TEMP", t, sizeof t - 2);
	if (len == 0 || len >= sizeof t - 2) {
		memcpy(t, "C:\\TEMP", 8);
		len = 7;
	}
	if (t[len - 1] != '\\')
		t[len++] = '\\';
	t[len] = 0;
	if (n < len + 1)
		return len + 1;
	memcpy(buf, t, len + 1);
	return len;
}

STD unsigned GetTempFileNameA(const char *path, const char *prefix, unsigned unique, char *out)
{
	static unsigned counter;
	unsigned len, i, u, k;
	char *p;

	if (!path || !out || strlen(path) > 240) {
		SetLastError(87);
		return 0;
	}
	len = strlen(path);
	memcpy(out, path, len + 1);
	if (len && out[len - 1] != '\\')
		out[len++] = '\\';
	p = out + len;
	for (i = 0; i < 3 && prefix && prefix[i]; i++)
		*p++ = prefix[i];
	u = unique;
	for (k = 0; k < 0xFFFF; k++) {
		char *q = p;
		unsigned v;
		void *h;
		if (unique == 0) {
			if (counter == 0)
				counter = (GetTickCount() & 0x7FFF) + 1;
			u = counter = (counter % 0xFFFF) + 1;
		}
		for (v = 0; v < 4; v++) {
			unsigned d = (u >> (12 - 4 * v)) & 0xF;
			*q++ = (char)(d + (d < 10 ? '0' : 'A' - 10));
		}
		memcpy(q, ".tmp", 5);
		if (unique)
			return u;
		h = CreateFileA(out, 0x40000000ul, 0, 0, 1 /* CREATE_NEW */, 0x80, 0);
		if (h != INVALID_HANDLE) {
			CloseHandle(h);
			return u;
		}
	}
	SetLastError(80);
	return 0;
}

/* ---- second Diablo round: small environment and file helpers ---- */

STD void *CreateFileA(const char *name, unsigned long access, unsigned long share,
		      void *sa, unsigned long disp, unsigned long flags, void *tmpl);
STD int ReadFile(void *h, void *buf, unsigned long n, unsigned long *got, void *ovl);
STD int CloseHandle(void *h);
STD unsigned long GetFileAttributesA(const char *name);

STD char *lstrcpyA(char *dst, const char *src)
{
	char *d = dst;
	while ((*d++ = *src++) != 0)
		;
	return dst;
}

STD unsigned GetProfileIntA(const char *sec, const char *key, int def)
{
	(void)sec; (void)key;
	return (unsigned)def;
}

STD unsigned LoadModule(const char *name, void *params)
{
	(void)name; (void)params;
	return 2;	/* ERROR_FILE_NOT_FOUND (<32 means failure) */
}

STD char *lstrcpynA(char *dst, const char *src, int n)
{
	int i;
	if (n <= 0)
		return dst;
	for (i = 0; i < n - 1 && src[i]; i++)
		dst[i] = src[i];
	dst[i] = 0;
	return dst;
}

STD void *GetCurrentThread(void) { return (void *)-2; }

STD unsigned long VirtualQuery(const void *addr, unsigned long *mbi, unsigned long len)
{
	unsigned long base = (unsigned long)addr & ~0xFFFul;
	if (len < 28)
		return 0;
	mbi[0] = base;		/* BaseAddress */
	mbi[1] = base;		/* AllocationBase */
	mbi[2] = 4;		/* AllocationProtect: PAGE_READWRITE */
	mbi[3] = 0x1000;	/* RegionSize */
	mbi[4] = 0x1000;	/* State: MEM_COMMIT */
	mbi[5] = 4;		/* Protect */
	mbi[6] = 0x20000;	/* Type: MEM_PRIVATE */
	return 28;
}

static unsigned long put_str(char *buf, unsigned long size, const char *s)
{
	unsigned long n = strlen(s);
	if (size < n + 1)
		return 0;
	memcpy(buf, s, n + 1);
	return n;
}

STD unsigned GetWindowsDirectoryA(char *buf, unsigned size)
{
	unsigned long n = strlen("C:\\WINDOWS");
	if (size < n + 1)
		return (unsigned)n + 1;
	return (unsigned)put_str(buf, size, "C:\\WINDOWS");
}

STD unsigned GetSystemDirectoryA(char *buf, unsigned size)
{
	unsigned long n = strlen("C:\\WINDOWS\\SYSTEM");
	if (size < n + 1)
		return (unsigned)n + 1;
	return (unsigned)put_str(buf, size, "C:\\WINDOWS\\SYSTEM");
}

STD void GetSystemTime(void *st);

STD void GetSystemTimeAsFileTime(unsigned long *ft)
{
	struct systime st;

	GetSystemTime(&st);
	SystemTimeToFileTime(&st, ft);
}

STD unsigned GetProcessVersion(unsigned pid) { (void)pid; return 0x0004000A; }
/* Atoms: one table for the global and the per-process calls. */
#define ATOMS 64
static struct { char name[256]; unsigned ref; } atoms[ATOMS];
STD int lstrcmpiA(const char *a, const char *b);

static unsigned atom_find(const char *name)
{
	unsigned i;

	for (i = 0; i < ATOMS; i++)
		if (atoms[i].ref && lstrcmpiA(atoms[i].name, name) == 0)
			return i;
	return ATOMS;
}

STD unsigned short GlobalFindAtomA(const char *name)
{
	unsigned i;

	if (!name || ((unsigned long)name >> 16) == 0)
		return (unsigned short)(unsigned long)name;
	i = atom_find(name);
	if (i == ATOMS) {
		SetLastError(2);
		return 0;
	}
	return (unsigned short)(0xC000 + i);
}

STD unsigned short GlobalAddAtomA(const char *name)
{
	unsigned i;

	if (!name || ((unsigned long)name >> 16) == 0)
		return (unsigned short)(unsigned long)name;
	if (strlen(name) > 255) {
		SetLastError(87);
		return 0;
	}
	i = atom_find(name);
	if (i == ATOMS) {
		for (i = 0; i < ATOMS && atoms[i].ref; i++)
			;
		if (i == ATOMS) {
			SetLastError(8);
			return 0;
		}
		memcpy(atoms[i].name, name, strlen(name) + 1);
	}
	atoms[i].ref++;
	return (unsigned short)(0xC000 + i);
}

STD unsigned short GlobalDeleteAtom(unsigned short a)
{
	if (a >= 0xC000 && a < 0xC000 + ATOMS && atoms[a - 0xC000].ref)
		atoms[a - 0xC000].ref--;
	return 0;
}

STD unsigned GlobalGetAtomNameA(unsigned short a, char *buf, int size)
{
	unsigned n;

	if (a < 0xC000 || a >= 0xC000 + ATOMS || !atoms[a - 0xC000].ref ||
	    size <= 0) {
		SetLastError(6);
		return 0;
	}
	n = (unsigned)strlen(atoms[a - 0xC000].name);
	if (n > (unsigned)size - 1)
		n = (unsigned)size - 1;
	memcpy(buf, atoms[a - 0xC000].name, n);
	buf[n] = 0;
	return n;
}

STD int IsDebuggerPresent(void) { return 0; }
STD void DebugBreak(void) { }

STD void FatalAppExitA(unsigned action, const char *msg)
{
	(void)action;
	dos_puts(msg ? msg : "FatalAppExit");
	dos_puts("\r\n");
	ExitProcess(1);
}

STD int lstrcmpA(const char *a, const char *b)
{
	for (; *a && *a == *b; a++, b++)
		;
	return (unsigned char)*a < (unsigned char)*b ? -1 :
	       (unsigned char)*a > (unsigned char)*b;
}

STD char *lstrcatA(char *dst, const char *src)
{
	char *d = dst;

	while (*d)
		d++;
	while ((*d++ = *src++))
		;
	return dst;
}

STD unsigned GetSystemDefaultLangID(void) { return 0x0409; }

STD void *OpenEventA(unsigned access, int inherit, const char *name)
{
	(void)access;
	(void)inherit;
	(void)name;
	SetLastError(2);
	return 0;
}

STD void *LoadLibraryA(const char *name);
STD void *LoadLibraryExA(const char *name, void *file, unsigned flags)
{
	(void)file;
	(void)flags;
	return LoadLibraryA(name);
}

STD unsigned GetShortPathNameA(const char *in, char *out, unsigned size)
{
	unsigned n = (unsigned)strlen(in);

	if (size < n + 1)
		return n + 1;
	memcpy(out, in, n + 1);
	return n;
}

STD unsigned ExpandEnvironmentStringsA(const char *in, char *out, unsigned size)
{
	unsigned n = 0;

	while (*in) {
		if (*in == '%') {
			const char *e = in + 1;
			char name[64], val[260];
			unsigned k = 0, v = 0;

			while (*e && *e != '%' && k < sizeof name - 1)
				name[k++] = *e++;
			name[k] = 0;
			if (*e == '%') {
				v = (unsigned)GetEnvironmentVariableA(name, val, sizeof val);
				if (v && v < sizeof val) {
					unsigned i;
					for (i = 0; i < v; i++, n++)
						if (n < size)
							out[n] = val[i];
					in = e + 1;
					continue;
				}
			}
		}
		if (n < size)
			out[n] = *in;
		n++;
		in++;
	}
	if (n < size)
		out[n] = 0;
	return n + 1;
}

STD int GetComputerNameA(char *buf, unsigned long *size)
{
	unsigned long n = put_str(buf, *size, "CORK");
	if (!n) {
		*size = 6;
		SetLastError(111);	/* ERROR_BUFFER_OVERFLOW */
		return 0;
	}
	*size = n;
	return 1;
}

int k32_drive_exists(int d);

STD unsigned long GetLogicalDriveStringsA(unsigned long n, char *buf)
{
	unsigned long cnt = 0, i;
	char found[26];
	for (i = 2; i < 26; i++) {	/* C: onward; INT 21h/4408h fails on an absent drive */
		found[i] = k32_drive_exists(names_drive((int)i + 1));
		cnt += found[i];
	}
	if (n < cnt * 4 + 1)
		return cnt * 4 + 1;
	for (i = 2, cnt = 0; i < 26; i++) {
		if (!found[i])
			continue;
		buf[cnt * 4] = (char)('A' + i);
		buf[cnt * 4 + 1] = ':';
		buf[cnt * 4 + 2] = '\\';
		buf[cnt * 4 + 3] = 0;
		cnt++;
	}
	buf[cnt * 4] = 0;
	return cnt * 4;
}

STD unsigned long GetLogicalDrives(void)
{
	unsigned long m = 0, i;
	for (i = 2; i < 26; i++)
		if (k32_drive_exists(names_drive((int)i + 1)))
			m |= 1ul << i;
	return m;
}

STD int SetFileAttributesA(const char *name, unsigned long attr)
{
	(void)attr;
	return GetFileAttributesA(name) != 0xFFFFFFFFul;
}

STD int CopyFileA(const char *src, const char *dst, int fail_exists)
{
	static char buf[4096];
	void *in, *out;
	unsigned long got, wrote;
	in = CreateFileA(src, 0x80000000ul, 1, 0, 3, 0, 0);
	if (in == INVALID_HANDLE)
		return 0;
	out = CreateFileA(dst, 0x40000000ul, 0, 0, fail_exists ? 1 : 2, 0, 0);
	if (out == INVALID_HANDLE) {
		CloseHandle(in);
		return 0;
	}
	while (ReadFile(in, buf, sizeof buf, &got, 0) && got) {
		if (!WriteFile(out, buf, got, &wrote, 0) || wrote != got)
			break;
	}
	CloseHandle(in);
	CloseHandle(out);
	return 1;
}

/* OFSTRUCT: BYTE cBytes, fFixedDisk; WORD nErrCode; WORD res[2]; char szPathName[128] */
STD int OpenFile(const char *name, unsigned char *of, unsigned style)
{
	void *h;
	unsigned long access = 0x80000000ul, disp = 3;
	unsigned n = strlen(name);
	of[0] = 136;
	of[1] = 1;
	of[2] = of[3] = 0;
	if (n > 127)
		n = 127;
	memcpy(of + 8, name, n);
	of[8 + n] = 0;
	if (style & 0x4000) {		/* OF_EXIST */
		if (GetFileAttributesA(name) == 0xFFFFFFFFul) {
			of[2] = 2;
			return -1;
		}
		return 1;
	}
	if (style & 0x1000) {		/* OF_CREATE */
		access = 0xC0000000ul;
		disp = 2;
	} else if (style & 3) {		/* OF_WRITE / OF_READWRITE */
		access = (style & 2) ? 0xC0000000ul : 0x40000000ul;
	}
	h = CreateFileA(name, access, 1, 0, disp, 0, 0);
	if (h == INVALID_HANDLE) {
		of[2] = 2;
		return -1;
	}
	return (int)h;
}

STD int FileTimeToLocalFileTime(const unsigned long *in, unsigned long *out)
{
	out[0] = in[0];		/* the clock is UTC */
	out[1] = in[1];
	return 1;
}

/* 64-bit / 32-bit divide without libgcc: *hi:*lo /= d, returns the remainder. */
static unsigned div64(unsigned *hi, unsigned *lo, unsigned d)
{
	unsigned qh = *hi / d, r = *hi % d, ql;
	__asm__ ("divl %4" : "=a"(ql), "=d"(r) : "a"(*lo), "d"(r), "r"(d));
	*hi = qh;
	*lo = ql;
	return r;
}

STD int FileTimeToSystemTime(const unsigned long *ft, unsigned short *st)
{
	unsigned hi = ft[1], lo = ft[0], r, ms, rem, days;
	r = div64(&hi, &lo, 10000);	/* ms since 1601 */
	(void)r;
	ms = div64(&hi, &lo, 1000);	/* seconds */
	rem = div64(&hi, &lo, 86400);	/* days in lo */
	days = lo;
	unsigned y = 1601, m;
	static const unsigned char mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	st[2] = (unsigned short)((days + 1) % 7);	/* 1601-01-01 was a Monday */
	for (;;) {
		unsigned yl = ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 366 : 365;
		if (days < yl)
			break;
		days -= yl;
		y++;
	}
	for (m = 0; m < 12; m++) {
		unsigned d = mdays[m] + (m == 1 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
		if (days < d)
			break;
		days -= d;
	}
	st[0] = (unsigned short)y;
	st[1] = (unsigned short)(m + 1);
	st[3] = (unsigned short)(days + 1);
	st[4] = (unsigned short)(rem / 3600);
	st[5] = (unsigned short)(rem % 3600 / 60);
	st[6] = (unsigned short)(rem % 60);
	st[7] = (unsigned short)ms;
	return 1;
}

STD int LocalFileTimeToFileTime(const unsigned long *in, unsigned long *out)
{
	out[0] = in[0];		/* the clock is UTC */
	out[1] = in[1];
	return 1;
}

/* DOS date: year-1980 (7 bits), month (4), day (5); time: hour (5),
 * minute (6), second/2 (5). */
STD int FileTimeToDosDateTime(const unsigned long *ft, unsigned short *date, unsigned short *time)
{
	unsigned short st[8];

	if (!FileTimeToSystemTime(ft, st) || st[0] < 1980 || st[0] > 2107) {
		SetLastError(87);
		return 0;
	}
	if (date)
		*date = (unsigned short)((st[0] - 1980) << 9 | st[1] << 5 | st[3]);
	if (time)
		*time = (unsigned short)(st[4] << 11 | st[5] << 5 | st[6] >> 1);
	return 1;
}

STD int DosDateTimeToFileTime(unsigned short date, unsigned short time, unsigned long *ft)
{
	struct systime st;

	st.year = (unsigned short)(1980 + (date >> 9));
	st.month = date >> 5 & 15;
	st.day = date & 31;
	st.hour = time >> 11;
	st.minute = time >> 5 & 63;
	st.second = (unsigned short)((time & 31) * 2);
	st.ms = 0;
	st.dow = 0;
	return SystemTimeToFileTime(&st, ft);
}

/* ---- VirtualProtect: one flat address space, nothing is protected ---- */

STD int VirtualProtect(void *addr, unsigned long size, unsigned long prot, unsigned long *old)
{
	(void)addr;
	(void)size;
	(void)prot;
	if (old)
		*old = 4;	/* PAGE_READWRITE */
	return 1;
}

/* ---- console: only what a game's debug output touches. The handles are
 * DOS's (GetStdHandle), so a write goes to the file and there is no input. ---- */

STD int GetConsoleMode(void *h, unsigned long *mode)
{
	(void)h;
	if (mode)
		*mode = 0;
	return 1;
}

STD int SetConsoleMode(void *h, unsigned long mode)
{
	(void)h;
	(void)mode;
	return 1;
}

STD int WriteConsoleA(void *h, const void *buf, unsigned long n, unsigned long *written, void *reserved)
{
	(void)reserved;
	return WriteFile(h, buf, n, written, 0);
}

STD int ReadConsoleInputA(void *h, void *rec, unsigned long n, unsigned long *read)
{
	(void)h;
	(void)rec;
	(void)n;
	if (read)
		*read = 0;	/* no console events */
	return 1;
}

/* ---- small stubs wanted by Blizzard's network providers (*.SNP) ---- */

STD void *GlobalAlloc(unsigned flags, unsigned long n);
STD void *GlobalFree(void *h);

STD void *LocalAlloc(unsigned flags, unsigned long n)
{
	return GlobalAlloc(flags, n);	/* LMEM_ZEROINIT == GMEM_ZEROINIT */
}

STD void *LocalFree(void *h)
{
	return GlobalFree(h);
}

STD void *HeapReAlloc(void *h, unsigned long flags, void *p, unsigned long n);
STD unsigned long HeapSize(void *h, unsigned long flags, void *p);

/* LMEM_MOVEABLE is treated as fixed: the handle is the pointer. */
STD void *LocalLock(void *h) { return h; }
STD int LocalUnlock(void *h) { (void)h; return 0; }
STD void *LocalHandle(void *p) { return p; }
STD unsigned LocalFlags(void *h) { (void)h; return 0; }
STD void *GlobalHandle(void *p) { return p; }
STD unsigned GlobalFlags(void *h) { (void)h; return 0; }
STD unsigned GlobalSize(void *h) { return h ? (unsigned)HeapSize(0, 0, h) : 0; }

STD void *GlobalReAlloc(void *h, unsigned long n, unsigned flags)
{
	if (!h)
		return 0;
	if (flags & 0x80)	/* GMEM_MODIFY */
		return h;
	return HeapReAlloc(0, (flags & 0x40) ? 8 : 0, h, n);
}
STD unsigned LocalSize(void *h) { return h ? (unsigned)HeapSize(0, 0, h) : 0; }

STD void *LocalReAlloc(void *h, unsigned long n, unsigned flags)
{
	if (!h)
		return 0;
	if (flags & 0x80)	/* LMEM_MODIFY */
		return h;
	return HeapReAlloc(0, (flags & 0x40) ? 8 : 0, h, n);
}

STD int SetConsoleCtrlHandler(void *fn, int add)
{
	(void)fn;
	(void)add;
	return 1;
}

STD int QueryPerformanceFrequency(unsigned long long *f)
{
	*f = 1193182;
	return 1;
}

STD int QueryPerformanceCounter(unsigned long long *c)
{
	*c = (unsigned long long)GetTickCount() * 1193;
	return 1;
}

STD int DuplicateHandle(void *sp, void *src, void *tp, void **dst, unsigned acc, int inh, unsigned opt)
{
	(void)sp; (void)tp; (void)acc; (void)inh; (void)opt;
	if (dst)
		*dst = src;
	return 1;
}

STD long CompareFileTime(const unsigned *a, const unsigned *b)
{
	if (a[1] != b[1])
		return a[1] < b[1] ? -1 : 1;
	return a[0] == b[0] ? 0 : (a[0] < b[0] ? -1 : 1);
}

STD int GetFileTime(void *h, void *c, void *a, void *w)
{
	(void)h; (void)c; (void)a; (void)w;
	SetLastError(1);
	return 0;
}

STD int SetFileTime(void *h, const void *c, const void *a, const void *w)
{
	(void)h; (void)c; (void)a; (void)w;
	return 1;
}

STD int GetCommState(void *h, void *dcb)
{
	(void)h; (void)dcb;
	SetLastError(6);	/* no serial ports */
	return 0;
}

STD int SetCommState(void *h, void *dcb)
{
	return GetCommState(h, dcb);
}

STD int SetCommTimeouts(void *h, void *t)
{
	return GetCommState(h, t);
}

STD int GetOverlappedResult(void *h, void *ov, unsigned long *n, int wait)
{
	(void)h; (void)ov; (void)wait;
	if (n)
		*n = 0;
	SetLastError(6);
	return 0;
}

/* Windows 98 exports the wide-character file API but does not implement
 * it: each fails with ERROR_CALL_NOT_IMPLEMENTED. Libraries that import them
 * (the C runtime) still have to bind. Argument counts match the real
 * signatures, so stdcall cleanup stays balanced. */
STD void *FindFirstFileW(const void *name, void *data)
{ (void)name; (void)data; SetLastError(120); return (void *)-1; }
STD unsigned short *GetCommandLineW(void)
{ SetLastError(120); return 0; }
STD int SetEnvironmentVariableW(const void *name, const void *val)
{ (void)name; (void)val; SetLastError(120); return 0; }
STD unsigned long GetEnvironmentVariableW(const void *name, void *buf, unsigned long n)
{ (void)name; (void)buf; (void)n; SetLastError(120); return 0; }
STD void *GetModuleHandleW(const void *name)
{ (void)name; SetLastError(120); return 0; }
STD void *LoadLibraryW(const void *name)
{ (void)name; SetLastError(120); return 0; }
/* The installed code pages: ANSI 1252, OEM 437 and 850 (cf. GetACP). */
STD int IsValidCodePage(unsigned cp)
{ return cp == 1252 || cp == 437 || cp == 850; }
/* No speaker: the call succeeds and makes no sound. */
STD int Beep(unsigned long freq, unsigned long ms)
{ (void)freq; (void)ms; return 1; }
STD unsigned GetDriveTypeW(const void *root)
{ (void)root; SetLastError(120); return 0; }
STD int GetDiskFreeSpaceW(const void *root, unsigned long *spc, unsigned long *bps,
			  unsigned long *free, unsigned long *total)
{ (void)root; (void)spc; (void)bps; (void)free; (void)total; SetLastError(120); return 0; }
STD int GetVolumeInformationW(const void *root, void *name, unsigned long nn, unsigned long *serial,
			      unsigned long *maxc, unsigned long *flags, void *fs, unsigned long nf)
{ (void)root; (void)name; (void)nn; (void)serial; (void)maxc; (void)flags; (void)fs; (void)nf;
  SetLastError(120); return 0; }
STD int CreateProcessW(const void *app, void *cmd, void *pa, void *ta, int inh, unsigned long fl,
		       void *env, const void *dir, void *si, void *pi)
{ (void)app; (void)cmd; (void)pa; (void)ta; (void)inh; (void)fl; (void)env; (void)dir; (void)si;
  (void)pi; SetLastError(120); return 0; }
/* Heaps here are not walkable; validation always passes. */
STD int HeapValidate(void *heap, unsigned long flags, const void *mem)
{ (void)heap; (void)flags; (void)mem; return 1; }
/* One thread allocates at a time, so there is nothing to lock. */
STD int HeapLock(void *heap) { (void)heap; return 1; }
STD int HeapUnlock(void *heap) { (void)heap; return 1; }
STD unsigned HeapCompact(void *heap, unsigned long flags) { (void)heap; (void)flags; return 0; }
STD int HeapWalk(void *heap, void *entry) { (void)heap; (void)entry; SetLastError(120); return 0; }
/* Console input: a Win32 game has no console, so reads find no input. */
STD int ReadConsoleA(void *h, void *buf, unsigned long n, unsigned long *got, void *rsv)
{ (void)h; (void)buf; (void)n; (void)rsv; if (got) *got = 0; SetLastError(6); return 0; }
STD int ReadConsoleW(void *h, void *buf, unsigned long n, unsigned long *got, void *rsv)
{ (void)h; (void)buf; (void)n; (void)rsv; if (got) *got = 0; SetLastError(120); return 0; }
STD int WriteConsoleW(void *h, const void *buf, unsigned long n, unsigned long *put, void *rsv)
{ (void)h; (void)buf; (void)n; (void)rsv; if (put) *put = 0; SetLastError(120); return 0; }
STD unsigned GetConsoleCP(void) { return 437; }
STD unsigned GetConsoleOutputCP(void) { return 437; }
STD int PeekConsoleInputA(void *h, void *rec, unsigned long n, unsigned long *got)
{ (void)h; (void)rec; (void)n; if (got) *got = 0; SetLastError(6); return 0; }
STD int GetNumberOfConsoleInputEvents(void *h, unsigned long *n)
{ (void)h; if (n) *n = 0; return 1; }
STD int FlushConsoleInputBuffer(void *h) { (void)h; return 1; }
STD int GetConsoleScreenBufferInfo(void *h, void *info)
{ (void)h; (void)info; SetLastError(6); return 0; }
STD int SetConsoleTitleA(const char *t) { (void)t; return 1; }
STD int GetFileInformationByHandle(void *h, void *info)
{ (void)h; (void)info; SetLastError(6); return 0; }
/* No other process shares a file here, so a lock always succeeds. */
STD int LockFile(void *h, unsigned long lo, unsigned long hi, unsigned long nlo, unsigned long nhi)
{ (void)h; (void)lo; (void)hi; (void)nlo; (void)nhi; return 1; }
STD int UnlockFile(void *h, unsigned long lo, unsigned long hi, unsigned long nlo, unsigned long nhi)
{ (void)h; (void)lo; (void)hi; (void)nlo; (void)nhi; return 1; }
STD int PeekNamedPipe(void *h, void *buf, unsigned long n, unsigned long *got, unsigned long *avail,
		      unsigned long *left)
{ (void)h; (void)buf; (void)n; (void)got; (void)avail; (void)left; SetLastError(109); return 0; }
STD int CreatePipe(void **r, void **w, void *sa, unsigned long n)
{ (void)r; (void)w; (void)sa; (void)n; SetLastError(120); return 0; }
STD unsigned GetThreadLocale(void) { return 0x409; }
STD int lstrlenW(const unsigned short *s)
{ int n = 0; if (!s) return 0; while (s[n]) n++; return n; }
/* The guest clock is the host's; setting it is refused. */
STD int SetLocalTime(const void *t) { (void)t; SetLastError(5); return 0; }
STD int SetSystemTime(const void *t) { (void)t; SetLastError(5); return 0; }
STD int FindNextFileW(void *h, void *data)
{ (void)h; (void)data; SetLastError(120); return 0; }
STD unsigned long GetFileAttributesW(const void *name)
{ (void)name; SetLastError(120); return 0xFFFFFFFFu; }
STD int SetFileAttributesW(const void *name, unsigned long a)
{ (void)name; (void)a; SetLastError(120); return 0; }
STD void *CreateFileW(const void *name, unsigned long acc, unsigned long share, void *sa,
		      unsigned long disp, unsigned long fl, void *tmpl)
{ (void)name; (void)acc; (void)share; (void)sa; (void)disp; (void)fl; (void)tmpl;
  SetLastError(120); return (void *)-1; }
STD int DeleteFileW(const void *name)
{ (void)name; SetLastError(120); return 0; }
STD int CreateDirectoryW(const void *name, void *sa)
{ (void)name; (void)sa; SetLastError(120); return 0; }
STD int RemoveDirectoryW(const void *name)
{ (void)name; SetLastError(120); return 0; }
STD int MoveFileW(const void *from, const void *to)
{ (void)from; (void)to; SetLastError(120); return 0; }
STD unsigned long GetFullPathNameW(const void *name, unsigned long n, void *buf, void **part)
{ (void)name; (void)n; (void)buf; (void)part; SetLastError(120); return 0; }
STD unsigned long GetCurrentDirectoryW(unsigned long n, void *buf)
{ (void)n; (void)buf; SetLastError(120); return 0; }
STD int SetCurrentDirectoryW(const void *name)
{ (void)name; SetLastError(120); return 0; }
STD unsigned long GetTempPathW(unsigned long n, void *buf)
{ (void)n; (void)buf; SetLastError(120); return 0; }
STD unsigned GetTempFileNameW(const void *dir, const void *pre, unsigned unique, void *buf)
{ (void)dir; (void)pre; (void)unique; (void)buf; SetLastError(120); return 0; }

STD int GetDateFormatA(unsigned lcid, unsigned long fl, const void *t, const char *fmt, char *buf, int n)
{
	(void)lcid; (void)fl; (void)t; (void)fmt; (void)buf; (void)n;
	SetLastError(120);	/* not implemented */
	return 0;
}

STD int GetTimeFormatA(unsigned lcid, unsigned long fl, const void *t, const char *fmt, char *buf, int n)
{
	(void)lcid; (void)fl; (void)t; (void)fmt; (void)buf; (void)n;
	SetLastError(120);	/* not implemented */
	return 0;
}

/* a view at a requested address cannot be honoured: the data stays where it is */
STD void *MapViewOfFileEx(void *h, unsigned long access, unsigned long hi, unsigned long lo,
			  unsigned long len, void *base)
{
	void *p = MapViewOfFile(h, access, hi, lo, len);

	if (p && base && p != base) {
		UnmapViewOfFile(p);
		SetLastError(487);	/* ERROR_INVALID_ADDRESS */
		return 0;
	}
	return p;
}

STD unsigned GetSystemDefaultLCID(void) { return 0x409; }
STD unsigned GetUserDefaultLCID(void) { return 0x409; }
STD unsigned short GetUserDefaultLangID(void) { return 0x409; }

const struct k32_entry k32_ext_table[] = {
	{ "lstrcpynA", (void *)lstrcpynA },
	{ "lstrcpyA", (void *)lstrcpyA },
	{ "GetProfileIntA", (void *)GetProfileIntA },
	{ "LoadModule", (void *)LoadModule },
	{ "GetCurrentThread", (void *)GetCurrentThread },
	{ "VirtualQuery", (void *)VirtualQuery },
	{ "GetWindowsDirectoryA", (void *)GetWindowsDirectoryA },
	{ "GetSystemTimeAsFileTime", (void *)GetSystemTimeAsFileTime },
	{ "IsDebuggerPresent", (void *)IsDebuggerPresent },
	{ "GlobalFindAtomA", (void *)GlobalFindAtomA },
	{ "GlobalAddAtomA", (void *)GlobalAddAtomA },
	{ "GlobalDeleteAtom", (void *)GlobalDeleteAtom },
	{ "GlobalGetAtomNameA", (void *)GlobalGetAtomNameA },
	{ "FindAtomA", (void *)GlobalFindAtomA },
	{ "AddAtomA", (void *)GlobalAddAtomA },
	{ "DeleteAtom", (void *)GlobalDeleteAtom },
	{ "GetAtomNameA", (void *)GlobalGetAtomNameA },
	{ "GetProcessVersion", (void *)GetProcessVersion },
	{ "DebugBreak", (void *)DebugBreak },
	{ "FatalAppExitA", (void *)FatalAppExitA },
	{ "lstrcmpA", (void *)lstrcmpA },
	{ "lstrcatA", (void *)lstrcatA },
	{ "GetSystemDefaultLangID", (void *)GetSystemDefaultLangID },
	{ "OpenEventA", (void *)OpenEventA },
	{ "LoadLibraryExA", (void *)LoadLibraryExA },
	{ "GetShortPathNameA", (void *)GetShortPathNameA },
	{ "ExpandEnvironmentStringsA", (void *)ExpandEnvironmentStringsA },
	{ "GetSystemDirectoryA", (void *)GetSystemDirectoryA },
	{ "GetComputerNameA", (void *)GetComputerNameA },
	{ "GetLogicalDriveStringsA", (void *)GetLogicalDriveStringsA },
	{ "SetFileAttributesA", (void *)SetFileAttributesA },
	{ "CopyFileA", (void *)CopyFileA },
	{ "OpenFile", (void *)OpenFile },
	{ "FileTimeToLocalFileTime", (void *)FileTimeToLocalFileTime },
	{ "FileTimeToSystemTime", (void *)FileTimeToSystemTime },
	{ "LocalFileTimeToFileTime", (void *)LocalFileTimeToFileTime },
	{ "FileTimeToDosDateTime", (void *)FileTimeToDosDateTime },
	{ "DosDateTimeToFileTime", (void *)DosDateTimeToFileTime },
	{ "VirtualProtect", (void *)VirtualProtect },
	{ "GetConsoleMode", (void *)GetConsoleMode },
	{ "SetConsoleMode", (void *)SetConsoleMode },
	{ "WriteConsoleA", (void *)WriteConsoleA },
	{ "ReadConsoleInputA", (void *)ReadConsoleInputA },
	{ "GetFileSize", (void *)GetFileSize },
	{ "CreateFileMappingA", (void *)CreateFileMappingA },
	{ "MapViewOfFile", (void *)MapViewOfFile },
	{ "MapViewOfFileEx", (void *)MapViewOfFileEx },
	{ "GetTimeFormatA", (void *)GetTimeFormatA },
	{ "UnmapViewOfFile", (void *)UnmapViewOfFile },
	{ "VirtualAlloc", (void *)VirtualAlloc },
	{ "VirtualFree", (void *)VirtualFree },
	{ "VirtualLock", (void *)VirtualLock },
	{ "VirtualUnlock", (void *)VirtualUnlock },
	{ "CreateProcessA", (void *)CreateProcessA },
	{ "GetCurrentProcessId", (void *)GetCurrentProcessId },
	{ "GetExitCodeProcess", (void *)GetExitCodeProcess },
	{ "GetProcessHeap", (void *)GetProcessHeap },
	{ "GetSystemInfo", (void *)GetSystemInfo },
	{ "InterlockedIncrement", (void *)InterlockedIncrement },
	{ "InterlockedExchange", (void *)InterlockedExchange },
	{ "InterlockedExchangeAdd", (void *)InterlockedExchangeAdd },
	{ "InterlockedCompareExchange", (void *)InterlockedCompareExchange },
	{ "GetLogicalDrives", (void *)GetLogicalDrives },
	{ "InterlockedDecrement", (void *)InterlockedDecrement },
	{ "MulDiv", (void *)MulDiv },
	{ "SystemTimeToFileTime", (void *)SystemTimeToFileTime },
	{ "GetLocaleInfoA", (void *)GetLocaleInfoA },
	{ "GetLocaleInfoW", (void *)GetLocaleInfoW },
	{ "IsValidLocale", (void *)IsValidLocale },
	{ "FindFirstFileW", (void *)FindFirstFileW },
	{ "FindNextFileW", (void *)FindNextFileW },
	{ "SetLocalTime", (void *)SetLocalTime },
	{ "SetSystemTime", (void *)SetSystemTime },
	{ "GetFileInformationByHandle", (void *)GetFileInformationByHandle },
	{ "LockFile", (void *)LockFile },
	{ "UnlockFile", (void *)UnlockFile },
	{ "PeekNamedPipe", (void *)PeekNamedPipe },
	{ "CreatePipe", (void *)CreatePipe },
	{ "GetThreadLocale", (void *)GetThreadLocale },
	{ "lstrlenW", (void *)lstrlenW },
	{ "ReadConsoleA", (void *)ReadConsoleA },
	{ "ReadConsoleW", (void *)ReadConsoleW },
	{ "WriteConsoleW", (void *)WriteConsoleW },
	{ "GetConsoleCP", (void *)GetConsoleCP },
	{ "GetConsoleOutputCP", (void *)GetConsoleOutputCP },
	{ "PeekConsoleInputA", (void *)PeekConsoleInputA },
	{ "GetNumberOfConsoleInputEvents", (void *)GetNumberOfConsoleInputEvents },
	{ "FlushConsoleInputBuffer", (void *)FlushConsoleInputBuffer },
	{ "GetConsoleScreenBufferInfo", (void *)GetConsoleScreenBufferInfo },
	{ "SetConsoleTitleA", (void *)SetConsoleTitleA },
	{ "HeapLock", (void *)HeapLock },
	{ "HeapUnlock", (void *)HeapUnlock },
	{ "HeapCompact", (void *)HeapCompact },
	{ "HeapWalk", (void *)HeapWalk },
	{ "HeapValidate", (void *)HeapValidate },
	{ "GetDriveTypeW", (void *)GetDriveTypeW },
	{ "GetDiskFreeSpaceW", (void *)GetDiskFreeSpaceW },
	{ "GetVolumeInformationW", (void *)GetVolumeInformationW },
	{ "CreateProcessW", (void *)CreateProcessW },
	{ "Beep", (void *)Beep },
	{ "IsValidCodePage", (void *)IsValidCodePage },
	{ "SetEnvironmentVariableW", (void *)SetEnvironmentVariableW },
	{ "GetEnvironmentVariableW", (void *)GetEnvironmentVariableW },
	{ "GetModuleHandleW", (void *)GetModuleHandleW },
	{ "LoadLibraryW", (void *)LoadLibraryW },
	{ "GetCommandLineW", (void *)GetCommandLineW },
	{ "GetFileAttributesW", (void *)GetFileAttributesW },
	{ "SetFileAttributesW", (void *)SetFileAttributesW },
	{ "CreateFileW", (void *)CreateFileW },
	{ "DeleteFileW", (void *)DeleteFileW },
	{ "CreateDirectoryW", (void *)CreateDirectoryW },
	{ "RemoveDirectoryW", (void *)RemoveDirectoryW },
	{ "MoveFileW", (void *)MoveFileW },
	{ "GetFullPathNameW", (void *)GetFullPathNameW },
	{ "GetCurrentDirectoryW", (void *)GetCurrentDirectoryW },
	{ "SetCurrentDirectoryW", (void *)SetCurrentDirectoryW },
	{ "GetTempPathW", (void *)GetTempPathW },
	{ "GetTempFileNameW", (void *)GetTempFileNameW },
	{ "FormatMessageA", (void *)FormatMessageA },
	{ "GetTempPathA", (void *)GetTempPathA },
	{ "GetTempFileNameA", (void *)GetTempFileNameA },
	{ "LocalAlloc", (void *)LocalAlloc },
	{ "LocalFree", (void *)LocalFree },
	{ "LocalLock", (void *)LocalLock },
	{ "LocalUnlock", (void *)LocalUnlock },
	{ "LocalHandle", (void *)LocalHandle },
	{ "LocalFlags", (void *)LocalFlags },
	{ "GlobalHandle", (void *)GlobalHandle },
	{ "GlobalFlags", (void *)GlobalFlags },
	{ "GlobalSize", (void *)GlobalSize },
	{ "GlobalReAlloc", (void *)GlobalReAlloc },
	{ "LocalSize", (void *)LocalSize },
	{ "LocalReAlloc", (void *)LocalReAlloc },
	{ "SetConsoleCtrlHandler", (void *)SetConsoleCtrlHandler },
	{ "QueryPerformanceFrequency", (void *)QueryPerformanceFrequency },
	{ "QueryPerformanceCounter", (void *)QueryPerformanceCounter },
	{ "DuplicateHandle", (void *)DuplicateHandle },
	{ "CompareFileTime", (void *)CompareFileTime },
	{ "GetFileTime", (void *)GetFileTime },
	{ "SetFileTime", (void *)SetFileTime },
	{ "GetCommState", (void *)GetCommState },
	{ "SetCommState", (void *)SetCommState },
	{ "SetCommTimeouts", (void *)SetCommTimeouts },
	{ "GetOverlappedResult", (void *)GetOverlappedResult },
	{ "GetDateFormatA", (void *)GetDateFormatA },
	{ "GetSystemDefaultLCID", (void *)GetSystemDefaultLCID },
	{ "GetUserDefaultLCID", (void *)GetUserDefaultLCID },
	{ "GetUserDefaultLangID", (void *)GetUserDefaultLangID },
	{ 0, 0 }
};
