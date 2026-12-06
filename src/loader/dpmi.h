/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DPMI 1.0 memory services for the loader (INT 31h, flat 32-bit model). */
#ifndef CORK_LOADER_DPMI_H
#define CORK_LOADER_DPMI_H

void *dpmi_alloc(unsigned size);
void *dpmi_alloc_at(unsigned addr, unsigned size);
/* Largest free block in bytes (AX=0500h); *free_pages gets free linear pages. */
unsigned dpmi_largest_free(unsigned *free_pages);

/* Real-mode call structure of INT 31h AX=0300h (offsets: EDI 0, ESI 4, EBP 8,
 * EBX 16, EDX 20, ECX 24, EAX 28, flags 32, ES 34, DS 36). */
struct dpmi_rmregs {
	unsigned edi, esi, ebp, res, ebx, edx, ecx, eax;
	unsigned short flags, es, ds, fs, gs, ip, cs, sp, ss;
};
/* Simulate a real-mode INT n; 0 on success. */
int dpmi_rm_int(unsigned char n, struct dpmi_rmregs *r);
/* Allocate DOS memory (AX=0100h); returns the real-mode segment (linear
 * address seg*16 under the flat base-0 selectors), or 0 on failure. */
unsigned dpmi_dos_alloc(unsigned paras);
/* Map physical memory to linear (AX=0800h); NULL on failure. */
void *dpmi_map_phys(unsigned phys, unsigned size);

/* New LDT data selector (AX=0000h/0007h/0008h); 0 on failure. */
unsigned dpmi_selector(unsigned base, unsigned limit);

#endif
