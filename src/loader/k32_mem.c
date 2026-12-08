/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 mem functions: heaps, global memory, pointer probes. */
#include "guard.h"
#include "k32.h"
#include "dpmi.h"

#define STD __attribute__((stdcall))

#define HEAP_ZERO_MEMORY 0x8
#define GMEM_ZEROINIT 0x40
#define CHUNK_MIN (1024 * 1024)
#define HDR 8
#define MINBLK 16

/*
 * One shared arena serves every heap and GlobalAlloc: big chunks from
 * dpmi_alloc, first-fit free list sorted by address (coalescing on free),
 * 8-byte aligned payloads behind an 8-byte header { size, next-or-tag }.
 * size includes the header; bit 0 set means in use.  A HeapCreate handle is
 * just a distinct small block, and HeapDestroy releases only that block:
 * allocations made from the heap are not reclaimed (games rarely destroy
 * heaps, and a per-heap arena is not worth the complexity here).
 */
struct blk {
	unsigned size;
	struct blk *next;	/* free: next free block; used: requested size */
};

static struct blk *free_list;

static void insert_free(struct blk *b)
{
	struct blk **pp = &free_list;
	struct blk *p;

	while ((p = *pp) != 0 && p < b)
		pp = &p->next;
	b->next = p;
	*pp = b;
	/* merge with next */
	if (p && (char *)b + b->size == (char *)p) {
		b->size += p->size;
		b->next = p->next;
	}
	/* merge with previous */
	if (pp != &free_list) {
		struct blk *prev = (struct blk *)((char *)pp - __builtin_offsetof(struct blk, next));
		if ((char *)prev + prev->size == (char *)b) {
			prev->size += b->size;
			prev->next = b->next;
		}
	}
}

static unsigned heap_live, heap_grown, next_rep = 1u << 20;

/* TEMP footprint instrumentation (CORK.E9): live count/bytes per size
 * bucket (log2), big-allocation log, caller of the exported wrapper. */
static unsigned bk_n[32], bk_bytes[32];
static unsigned mem_caller;
#define CALLER() (mem_caller = (unsigned)__builtin_return_address(0))

static unsigned bucket(unsigned n)
{
	unsigned b = 0;
	while (n > 1) {
		n >>= 1;
		b++;
	}
	return b;
}

static void bucket_dump(void)
{
	unsigned i;
	for (i = 0; i < 32; i++)
		if (bk_n[i])
			guard_e9_line("bk 2^n cnt", i, bk_n[i]), guard_e9_line("bk bytes", i, bk_bytes[i]);
}

/* CORK.E9: largest free DPMI block (bytes) and free pages. */
void mem_report(const char *tag)
{
	unsigned buf[12];
	if (!guard_e9)
		return;
	__asm__ volatile ("int $0x31" : "=m"(buf) : "a"(0x0500), "D"(buf) : "cc", "memory");
	guard_e9_line(tag, buf[0], buf[5]);
	guard_e9_line("heap live grown", heap_live, heap_grown);
	bucket_dump();
}

static int grow(unsigned need)
{
	unsigned sz = need + 16 > CHUNK_MIN ? need + 16 : CHUNK_MIN;
	char *p;
	unsigned long a;

	sz = (sz + 4095) & ~4095u;
	p = dpmi_alloc(sz);
	if (!p && sz > ((need + 16 + 4095) & ~4095u)) {
		/* Nearly out of memory: the 1 MB minimum chunk may not fit
		 * where the request itself does. */
		sz = (need + 16 + 4095) & ~4095u;
		p = dpmi_alloc(sz);
	}
	if (!p) {
		mem_report("nomem");
		return 0;
	}
	a = ((unsigned long)p + 7) & ~7UL;
	heap_grown += sz;
	mem_report("grow");
	sz -= a - (unsigned long)p;
	sz &= ~7u;
	((struct blk *)a)->size = sz;
	insert_free((struct blk *)a);
	return 1;
}

static void *mem_alloc(unsigned n, int zero)
{
	struct blk *b, **pp;
	unsigned need;
	int tries;

	if (n > 0x7FFFFFF0u)
		return 0;
	need = (n + HDR + 7) & ~7u;
	if (need < MINBLK)
		need = MINBLK;
	for (tries = 0; tries < 2; tries++) {
		for (pp = &free_list; (b = *pp) != 0; pp = &b->next) {
			if (b->size < need)
				continue;
			if (b->size - need >= MINBLK) {
				struct blk *r = (struct blk *)((char *)b + need);
				r->size = b->size - need;
				r->next = b->next;
				*pp = r;
				b->size = need;
			} else {
				*pp = b->next;
			}
			b->size |= 1;
			heap_live += b->size & ~1u;
			b->next = (struct blk *)(unsigned long)n;
			{	/* TEMP */
				unsigned k = bucket(n);
				bk_n[k]++;
				bk_bytes[k] += n;
			}
			if (n >= 0x10000) {	/* TEMP */
				guard_e9_line("big n", n, mem_caller);
				mem_caller = 0;
			}
			if (heap_live >= next_rep) {	/* TEMP */
				next_rep = (heap_live & ~0xFFFFFu) + 0x100000u;
				mem_report("live");
			}
			if (zero) {
				unsigned *w = (unsigned *)((char *)b + HDR);
				unsigned i, words = ((b->size & ~1u) - HDR) / 4;
				for (i = 0; i < words; i++)
					w[i] = 0;
			}
			return (char *)b + HDR;
		}
		if (!grow(need)) {
			guard_e9_line("allocfail", n, 0);
			return 0;
		}
	}
	guard_e9_line("allocfail2", n, 0);
	return 0;
}

/* Usable bytes in the block (capacity), not the requested size. */
static unsigned mem_cap(void *p)
{
	struct blk *b = (struct blk *)((char *)p - HDR);
	return (b->size & ~1u) - HDR;
}

/* Size the caller asked for. */
static unsigned mem_size(void *p)
{
	struct blk *b = (struct blk *)((char *)p - HDR);
	return (unsigned)(unsigned long)b->next;
}

static void mem_free(void *p)
{
	struct blk *b = (struct blk *)((char *)p - HDR);

	heap_live -= b->size & ~1u;
	{
		unsigned k = bucket((unsigned)(unsigned long)b->next);
		if (bk_n[k]) {
			bk_n[k]--;
			bk_bytes[k] -= (unsigned)(unsigned long)b->next;
		}
	}
	b->size &= ~1u;
	insert_free(b);
}

STD void *HeapCreate(unsigned long opts, unsigned long init, unsigned long max)
{
	(void)opts;
	(void)init;
	(void)max;
	return mem_alloc(8, 0);
}

STD int HeapDestroy(void *h)
{
	if (!h)
		return 0;
	mem_free(h);
	return 1;
}

STD void *HeapAlloc(void *h, unsigned long flags, unsigned long n)
{
	(void)h;
	CALLER();
	return mem_alloc(n, flags & HEAP_ZERO_MEMORY);
}

STD int HeapFree(void *h, unsigned long flags, void *p)
{
	(void)h;
	(void)flags;
	if (!p)
		return 0;
	mem_free(p);
	return 1;
}

STD void *HeapReAlloc(void *h, unsigned long flags, void *p, unsigned long n)
{
	unsigned old, i;
	char *q;

	(void)h;
	CALLER();
	if (!p)
		return 0;
	old = mem_cap(p);
	if (n <= old) {
		struct blk *b = (struct blk *)((char *)p - HDR);
		b->next = (struct blk *)(unsigned long)n;
		return p;
	}
	q = mem_alloc(n, flags & HEAP_ZERO_MEMORY);
	if (!q)
		return 0;
	for (i = 0; i < old; i++)
		q[i] = ((char *)p)[i];
	mem_free(p);
	return q;
}

STD unsigned long HeapSize(void *h, unsigned long flags, void *p)
{
	(void)h;
	(void)flags;
	return p ? mem_size(p) : (unsigned long)-1;
}

/* GMEM_MOVEABLE is treated as fixed: the handle is the pointer. */
STD void *GlobalAlloc(unsigned flags, unsigned long n)
{
	CALLER();
	return mem_alloc(n, flags & GMEM_ZEROINIT);
}

STD void *GlobalFree(void *h)
{
	if (h)
		mem_free(h);
	return 0;
}

STD void *GlobalLock(void *h)
{
	return h;
}

STD int GlobalUnlock(void *h)
{
	(void)h;
	return 0;
}

struct memstatus {
	unsigned long dwLength, dwMemoryLoad, dwTotalPhys, dwAvailPhys,
	    dwTotalPageFile, dwAvailPageFile, dwTotalVirtual, dwAvailVirtual;
};

/* A 32 MB Windows 98 box. */
STD void GlobalMemoryStatus(struct memstatus *m)
{
	m->dwLength = sizeof(*m);
	m->dwMemoryLoad = 50;
	m->dwTotalPhys = 32UL << 20;
	m->dwAvailPhys = 16UL << 20;
	m->dwTotalPageFile = 80UL << 20;
	m->dwAvailPageFile = 60UL << 20;
	m->dwTotalVirtual = 0x7FFE0000UL;
	m->dwAvailVirtual = 0x7F000000UL;
}

static int bad_ptr(const void *p, unsigned long n)
{
	unsigned long a = (unsigned long)p;

	if (n == 0)
		return 0;
	return !p || a + n - 1 < a;
}

STD int IsBadReadPtr(const void *p, unsigned long n)
{
	return bad_ptr(p, n);
}

STD int IsBadWritePtr(void *p, unsigned long n)
{
	return bad_ptr(p, n);
}

STD int IsBadCodePtr(const void *p)
{
	return bad_ptr(p, 1);
}

const struct k32_entry k32_mem_table[] = {
	{ "HeapCreate", (void *)HeapCreate },
	{ "HeapDestroy", (void *)HeapDestroy },
	{ "HeapAlloc", (void *)HeapAlloc },
	{ "HeapFree", (void *)HeapFree },
	{ "HeapReAlloc", (void *)HeapReAlloc },
	{ "HeapSize", (void *)HeapSize },
	{ "GlobalAlloc", (void *)GlobalAlloc },
	{ "GlobalFree", (void *)GlobalFree },
	{ "GlobalLock", (void *)GlobalLock },
	{ "GlobalUnlock", (void *)GlobalUnlock },
	{ "GlobalMemoryStatus", (void *)GlobalMemoryStatus },
	{ "IsBadReadPtr", (void *)IsBadReadPtr },
	{ "IsBadWritePtr", (void *)IsBadWritePtr },
	{ "IsBadCodePtr", (void *)IsBadCodePtr },
	{ 0, 0 }
};
