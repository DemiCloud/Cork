/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Host-structure guard. DOSBox Pure aborts with "Stack segment not writable"
 * when the host's ring-0 stack descriptor (TSS SS0) is damaged, and nothing of
 * ours runs afterwards. So at start-up note where the GDT, the TSS and the
 * SS0 descriptor are and copy the bytes that must never change; guard_check
 * (called from import calls) compares them and, on a mismatch, dumps the
 * recent-call ring and exits before the host dies. Disabled when the
 * structures are not readable or do not look as expected. */
#include "crash.h"
#include "dos.h"
#include "guard.h"
#include "trace.h"
#include "util.h"

struct watch {
	const unsigned char *p;
	unsigned char mask[8], ref[8], raw[8];
	const char *name;
};

static struct watch w[3];
static unsigned nw;
unsigned guard_gdt, guard_tss, guard_ss0;

static void add(const char *name, const unsigned char *p, unsigned char accmask, unsigned n)
{
	unsigned i;
	struct watch *x = &w[nw++];
	x->p = p;
	x->name = name;
	for (i = 0; i < 8; i++) {
		x->mask[i] = i < n ? 0xff : 0;
		x->ref[i] = x->raw[i] = p[i];
	}
	x->mask[5] &= (unsigned char)~accmask;	/* accessed / busy bit */
	for (i = 0; i < 8; i++)
		x->ref[i] &= x->mask[i];
}

static void init(void);
void guard_init(void)
{
	init();
	if (trace_on) {
		dos_puts(nw ? "guard: on GDT=" : "guard: off");
		if (nw) {
			put_hex(guard_gdt);
			dos_puts(" TSS=");
			put_hex(guard_tss);
			dos_puts(" SS0=");
			put_hex(guard_ss0);
		}
		dos_puts("\r\n");
	}
}

static void init(void)
{
	struct { unsigned short lim; unsigned base; } __attribute__((packed)) g;
	unsigned short tr;
	const unsigned char *gdt, *t, *tss, *ss0;
	unsigned tbase, ssel;

	__asm__ volatile("sgdt %0" : "=m"(g));
	__asm__ volatile("str %0" : "=r"(tr));
	if (!tr || (tr & 7) || tr > g.lim || g.base < 0x1000)
		return;
	gdt = (const unsigned char *)g.base;
	t = gdt + tr;
	if ((t[5] & 0x1d) != 0x09)		/* S=0, type 9 or 0xB: 32-bit TSS */
		return;
	tbase = t[2] | t[3] << 8 | t[4] << 16 | (unsigned)t[7] << 24;
	if (tbase < 0x1000)
		return;
	tss = (const unsigned char *)tbase;
	ssel = *(const unsigned short *)(tss + 8);
	if (!ssel || (ssel & 4) || ssel > g.lim)
		return;
	ss0 = gdt + (ssel & ~7u);
	if ((ss0[5] & 0x1a) != 0x12)		/* writable data segment */
		return;
	guard_gdt = g.base;
	guard_tss = tbase;
	guard_ss0 = ssel;
	add("TSS descriptor", t, 0x02, 8);
	add("SS0 descriptor", ss0, 0x01, 8);
	add("TSS ss0 field", tss + 8, 0, 2);
}

void guard_check(void)
{
	unsigned i, j;
	if (!nw)
		return;
	for (i = 0; i < nw; i++)
		for (j = 0; j < 8; j++)
			if ((w[i].p[j] & w[i].mask[j]) != w[i].ref[j]) {
				unsigned char now[8];
				volatile unsigned char *d = (volatile unsigned char *)w[i].p;
				for (j = 0; j < 8; j++) {
					now[j] = d[j];
					if (w[i].mask[j])
						d[j] = w[i].raw[j];
				}
				/* Repaired first: the dump needs INT 21h, which needs
				 * the host's stack descriptor. */
				crash_guard(w[i].name, (unsigned)w[i].p, w[i].raw, now);
			}
}
