/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Makes the host's ring-0 stack descriptor read-only through a flat pointer:
 * the loader's guard must report it and exit before the host dies. */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);

void __stdcall start(void)
{
	struct { unsigned short lim; unsigned base; } __attribute__((packed)) g;
	unsigned short tr;
	unsigned char *gdt, *tss;
	unsigned ss0, i;

	__asm__ volatile("sgdt %0" : "=m"(g));
	__asm__ volatile("str %0" : "=r"(tr));
	gdt = (unsigned char *)g.base;
	tss = (unsigned char *)(gdt[tr + 2] | gdt[tr + 3] << 8 | gdt[tr + 4] << 16 |
				(unsigned)gdt[tr + 7] << 24);
	ss0 = *(unsigned short *)(tss + 8);
	gdt[(ss0 & ~7u) + 5] &= (unsigned char)~0x02;	/* not writable */
	for (i = 0; i < 64; i++)
		GetStdHandle((unsigned long)-11);
	ExitProcess(0);
}
