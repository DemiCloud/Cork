/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 odds and ends: file mappings (in memory), VirtualAlloc, locale
 * info, system info, temp names, interlocked ops, MulDiv, process stubs. */
#include "k32.h"
#include "util.h"

#define STD __attribute__((stdcall))
#define INVALID_HANDLE ((void *)-1)
#define HEAP_ZERO_MEMORY 0x8

STD unsigned long SetFilePointer(void *h, long lo, long *hi, unsigned long method);
STD unsigned long GetEnvironmentVariableA(const char *name, char *buf, unsigned long size);

/* ---- file mappings: the whole file is read into memory ---- */

struct fmap {
	int used;	/* slot in use */
	int open;	/* handle not yet closed */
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
	if (!m->open && m->views == 0) {
		HeapFree(0, 0, m->data);
		m->used = 0;
	}
}

int k32_map_close(void *h)
{
	struct fmap *m = h;

	if (m < maps || m >= maps + 16 || !m->used || !m->open)
		return 0;
	m->open = 0;
	map_release(m);
	return 1;
}

STD void *CreateFileMappingA(void *file, void *sa, unsigned long prot, unsigned long hi,
			     unsigned long lo, const char *name)
{
	struct fmap *m;
	unsigned long fsz = 0, size = lo, got, pos, i;

	(void)sa; (void)prot; (void)name;
	if (hi) {
		SetLastError(8);
		return 0;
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
	return m;
}

STD void *MapViewOfFile(void *h, unsigned long access, unsigned long hi, unsigned long lo,
			unsigned long len)
{
	struct fmap *m = h;

	(void)access; (void)len;
	if (m < maps || m >= maps + 16 || !m->used || !m->open || hi || lo >= m->size) {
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

/* ---- VirtualAlloc: page-aligned, zeroed, from the heap arena ---- */

#define MEM_RELEASE 0x8000
#define MEM_DECOMMIT 0x4000
#define VA_MAGIC 0x5641504Du

STD void *VirtualAlloc(void *addr, unsigned long size, unsigned long type, unsigned long prot)
{
	unsigned char *raw, *p;

	(void)prot;
	if (addr)	/* committing inside a region we already handed out */
		return addr;
	if (size == 0 || size > 0x70000000ul || !(type & 0x3000)) {
		SetLastError(87);
		return 0;
	}
	size = (size + 4095) & ~4095ul;
	raw = HeapAlloc(0, HEAP_ZERO_MEMORY, size + 4096 + 8);
	if (!raw) {
		SetLastError(8);
		return 0;
	}
	p = (unsigned char *)(((unsigned long)raw + 8 + 4095) & ~4095ul);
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

STD int CreateProcessA(const char *app, char *cmd, void *pa, void *ta, int inherit,
		       unsigned long flags, void *env, const char *dir, void *si, void *pi)
{
	(void)app; (void)cmd; (void)pa; (void)ta; (void)inherit; (void)flags;
	(void)env; (void)dir; (void)si; (void)pi;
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

const struct k32_entry k32_ext_table[] = {
	{ "GetFileSize", (void *)GetFileSize },
	{ "CreateFileMappingA", (void *)CreateFileMappingA },
	{ "MapViewOfFile", (void *)MapViewOfFile },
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
	{ "InterlockedDecrement", (void *)InterlockedDecrement },
	{ "MulDiv", (void *)MulDiv },
	{ "SystemTimeToFileTime", (void *)SystemTimeToFileTime },
	{ "GetLocaleInfoA", (void *)GetLocaleInfoA },
	{ "GetLocaleInfoW", (void *)GetLocaleInfoW },
	{ "FormatMessageA", (void *)FormatMessageA },
	{ "GetTempPathA", (void *)GetTempPathA },
	{ "GetTempFileNameA", (void *)GetTempFileNameA },
	{ 0, 0 }
};
