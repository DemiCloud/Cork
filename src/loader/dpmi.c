/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DPMI 1.0 memory services via INT 31h. The HDPMI32 host saves all
 * registers (pushad) and returns only the documented outputs, so the
 * clobbers below are exactly the registers the call may change, plus
 * "memory" and "cc". */
#include "dpmi.h"

void *dpmi_alloc(unsigned size)
{
	unsigned ax, bx, cx;
	unsigned char cf;
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %3"
		: "=&a"(ax), "=b"(bx), "=c"(cx), "=m"(cf)
		: "0"(0x0501), "1"(size >> 16), "2"(size)
		: "si", "di", "memory", "cc"
	);
	return cf ? 0 : (void *)(((bx & 0xffffu) << 16) | (cx & 0xffffu));
}

void *dpmi_alloc_at(unsigned addr, unsigned size)
{
	unsigned ax, bx, cx, dx;
	unsigned char cf;
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %2"
		: "=&a"(ax), "=b"(bx), "=m"(cf), "=c"(cx), "=d"(dx)
		: "0"(0x0504), "1"(addr), "3"(size), "4"(1)
		: "si", "di", "memory", "cc"
	);
	return (cf || bx != addr) ? 0 : (void *)addr;
}

int dpmi_rm_int(unsigned char n, struct dpmi_rmregs *r)
{
	unsigned ax;
	unsigned char cf;
	r->ss = 0;
	r->sp = 0;
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %1"
		: "=&a"(ax), "=m"(cf)
		: "0"(0x0300), "b"((unsigned)n), "c"(0), "D"(r)
		: "si", "memory", "cc"
	);
	return cf;
}

unsigned dpmi_dos_alloc(unsigned paras)
{
	unsigned ax, dx;
	unsigned char cf;
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %2"
		: "=a"(ax), "=d"(dx), "=m"(cf)
		: "0"(0x0100), "b"(paras)
		: "si", "di", "memory", "cc"
	);
	return cf ? 0 : (ax & 0xffffu);
}

void *dpmi_map_phys(unsigned phys, unsigned size)
{
	unsigned ax, bx, cx;
	unsigned char cf;
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %3"
		: "=&a"(ax), "=b"(bx), "=c"(cx), "=m"(cf)
		: "0"(0x0800), "1"(phys >> 16), "2"(phys & 0xffffu), "S"(size >> 16), "D"(size & 0xffffu)
		: "memory", "cc"
	);
	return cf ? 0 : (void *)(((bx & 0xffffu) << 16) | (cx & 0xffffu));
}

/* AX=0500h: largest free block and free linear/physical pages (0 on error). */
unsigned dpmi_largest_free(unsigned *free_pages)
{
	unsigned info[12];
	unsigned ax;
	unsigned char cf;
	int i;
	for (i = 0; i < 12; i++)
		info[i] = 0xffffffffu;
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %1"
		: "=a"(ax), "=m"(cf)
		: "0"(0x0500), "D"(info)
		: "memory", "cc"
	);
	if (cf)
		return 0;
	if (free_pages)
		*free_pages = info[5];	/* free pages of memory (linear space) */
	return info[0];
}

/* New LDT data selector with the given base and byte limit; 0 on failure. */
unsigned dpmi_selector(unsigned base, unsigned limit)
{
	unsigned ax, sel;
	unsigned char cf;
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %1"
		: "=a"(ax), "=m"(cf)
		: "0"(0x0000), "c"(1)
		: "memory", "cc"
	);
	if (cf)
		return 0;
	sel = ax & 0xffff;
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %0"
		: "=m"(cf)
		: "a"(0x0007), "b"(sel), "c"(base >> 16), "d"(base & 0xffff)
		: "memory", "cc"
	);
	if (cf)
		return 0;
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %0"
		: "=m"(cf)
		: "a"(0x0008), "b"(sel), "c"(limit >> 16), "d"(limit & 0xffff)
		: "memory", "cc"
	);
	return cf ? 0 : sel;
}
