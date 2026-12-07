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

/* Real-mode IVT (linear 0, reachable through the flat selectors). HDPMI
 * reflects protected-mode interrupts through it; a stray write there sends
 * the reflection into garbage and resets the machine. Watch and repair. */
static unsigned ivt_ref[256];
static unsigned ivt_cnt, ivt_logged, ivt_logged2;
unsigned guard_e9;		/* CORK.E9: every import name goes to port 0xE9 */
static int ivt_ro;		/* CORK.NUL: page 0 is read-only, no repair */

static void ivt_hex(char *o, unsigned v)
{
	unsigned d;
	for (d = 8; d--; )
		*o++ = "0123456789abcdef"[(v >> (4 * d)) & 15];
}

static void ivt_check(void)
{
	volatile unsigned *iv = (volatile unsigned *)0;
	unsigned i;
	/* Vector 0 every call (a stray write there is the known case), the rest
	 * every 128th. */
	if (ivt_ro)
		return;
	if ((++ivt_cnt & 15) && iv[0] == ivt_ref[0] && iv[8] == ivt_ref[8])
		return;
	for (i = 0; i < 256; i++) {
		if (iv[i] == ivt_ref[i])
			continue;
		if (iv[i] == 0xFFC50000u || (i < 8 ? ivt_logged < 12 : ivt_logged2 < 60)) {
			char m[80] = "IVT 00 xxxxxxxx->xxxxxxxx ";
			char *o = m + 26;
			const char *n;
			unsigned k;
			m[4] = "0123456789abcdef"[i >> 4];
			m[5] = "0123456789abcdef"[i & 15];
			ivt_hex(m + 7, ivt_ref[i]);
			ivt_hex(m + 17, iv[i]);
			m[15] = '-'; m[16] = '>';
			for (k = 0; k < 3; k++) {
				for (n = crash_recent(k); *n && o < m + 76; )
					*o++ = *n++;
				if (k < 2)
					*o++ = '<';
			}
			*o = 0;
			if (i < 8)
				ivt_logged++;
			else
				ivt_logged2++;
			guard_note(m);
		}
		/* Only the CPU-exception vectors can never change legitimately;
		 * DOS, HDPMI and the video BIOS move the others. */
		if (i <= 8)
			iv[i] = ivt_ref[i];
		else
			ivt_ref[i] = iv[i];
	}
}

/* CORK.NUL (cwd or C:\): make linear page 0 read-only (DPMI 0507h) so the
 * first stray write through a NULL-based pointer faults and the crash dump
 * names the writing EIP. A debugging aid; turns the IVT repair off. */
static void null_page_ro(void)
{
	static const unsigned short attr = 0x0001;	/* committed, read-only */
	unsigned char cf;
	unsigned ax;
	int h = dos_open("CORK.NUL");
	if (h < 0)
		h = dos_open("C:\\CORK.NUL");
	if (h < 0)
		return;
	dos_close(h);
	__asm__ volatile (
		"int $0x31\n\t"
		"setc %1"
		: "=a"(ax), "=m"(cf)
		: "0"(0x0507), "S"(0), "c"(1), "d"(&attr)
		: "memory", "cc"
	);
	ivt_ro = !cf;
	guard_note(cf ? "CORK.NUL: page 0 read-only FAILED" : "CORK.NUL: page 0 read-only");
}

static void init(void);
static void status_file(void);
static void note_open(void);
void guard_init(void)
{
	unsigned i;
	for (i = 0; i < 256; i++)
		ivt_ref[i] = ((volatile unsigned *)0)[i];
	{
		int h = dos_open("CORK.E9");
		if (h < 0)
			h = dos_open("C:\\CORK.E9");
		if (h >= 0) {
			dos_close(h);
			guard_e9 = 1;
		}
	}
	init();
	status_file();
	note_open();
	null_page_ro();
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

	/* CORK.HST (cwd or C:\): opt in to the host-structure watch. It reads
	 * HDPMI's GDT/TSS from ring 3, which faults on a CPU core that enforces
	 * supervisor pages (DOSBox Pure does), so it is off by default. */
	{
		int h = dos_open("CORK.HST");
		if (h < 0)
			h = dos_open("C:\\CORK.HST");
		if (h < 0)
			return;
		dos_close(h);
	}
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
	unsigned char now[8];
	unsigned a;
	if ((a = thr_guard(now)) != 0) {
		static const unsigned char pat[8] = { 0xA5, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5 };
		crash_guard(a == 1 ? "thread ESP outside its stack (now: esp, stack base)"
				   : "thread stack canary", a, pat, now);
	}
	ivt_check();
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

/* C:\\CORKGRD.TXT: whether the guard is on, one line per boot, appended. */
static void status_file(void)
{
	char line[96];
	char *o = line;
	const char *s = nw ? "guard on GDT=" : "guard off";
	struct dosregs r;
	unsigned v[3], k, d;

	while (*s)
		*o++ = *s++;
	if (nw) {
		v[0] = guard_gdt; v[1] = guard_tss; v[2] = guard_ss0;
		for (k = 0; k < 3; k++) {
			if (k) {
				s = k == 1 ? " TSS=" : " SS0=";
				while (*s)
					*o++ = *s++;
			}
			for (d = 8; d--; )
				*o++ = "0123456789abcdef"[(v[k] >> (4 * d)) & 15];
		}
	}
	*o++ = '\r';
	*o++ = '\n';
	*o = 0;
	/* Append: a machine reset restarts the boot, and the earlier boot's
	 * breadcrumbs are the evidence. */
	r.ax = 0x3d01;
	r.dx = (unsigned)"C:\\CORKGRD.TXT";
	if (dos_call(&r)) {
		r.ax = 0x3c00;
		r.cx = 0;
		r.dx = (unsigned)"C:\\CORKGRD.TXT";
		if (dos_call(&r))
			return;
	}
	{
		unsigned h = r.ax;
		r.ax = 0x4202;
		r.bx = h;
		r.cx = 0;
		r.dx = 0;
		dos_call(&r);
		r.ax = 0x4000;
		r.bx = h;
		r.cx = (unsigned)(o - line);
		r.dx = (unsigned)line;
		dos_call(&r);
		r.ax = 0x3e00;
		r.bx = h;
		dos_call(&r);
	}
}

/* The note handle stays open from start-up: a game that has used every DOS
 * handle would otherwise make the exit note's open fail silently. */
static unsigned note_h;

static void note_open(void)
{
	struct dosregs r;
	r.ax = 0x3d01;
	r.dx = (unsigned)"C:\\CORKGRD.TXT";
	if (dos_call(&r) == 0)
		note_h = r.ax;
}

/* Append a breadcrumb line to C:\CORKGRD.TXT (survives a native process death). */
void guard_note(const char *msg)
{
	char line[80];
	char *o = line;
	struct dosregs r;

	char *e9;
	if (!note_h)
		note_open();
	while (*msg && o < line + 76)
		*o++ = *msg++;
	/* Debug console port 0xE9 (doszer diag core logs it to core.log, an
	 * old core ignores it): survives a native crash of the host. */
	for (e9 = line; e9 < o; e9++)
		__asm__ volatile ("outb %b0, $0xe9" : : "a"(*e9));
	__asm__ volatile ("outb %b0, $0xe9" : : "a"('\n'));
	if (!note_h)
		return;
	*o++ = '\r';
	*o++ = '\n';
	r.ax = 0x4202;
	r.bx = note_h;
	r.cx = 0;
	r.dx = 0;
	dos_call(&r);
	r.ax = 0x4000;
	r.bx = note_h;
	r.cx = (unsigned)(o - line);
	r.dx = (unsigned)line;
	dos_call(&r);
}

/* Debug-console line "<tag> <a> <b>" (hex) when CORK.E9 is on. */
void guard_e9_line(const char *tag, unsigned a, unsigned b)
{
	char m[48], *o = m;
	unsigned d;
	if (!guard_e9)
		return;
	while (*tag && o < m + 16)
		*o++ = *tag++;
	*o++ = ' ';
	for (d = 8; d--; )
		*o++ = "0123456789abcdef"[(a >> (4 * d)) & 15];
	*o++ = ' ';
	for (d = 8; d--; )
		*o++ = "0123456789abcdef"[(b >> (4 * d)) & 15];
	*o++ = '\n';
	for (d = 0; m + d < o; d++)
		__asm__ volatile ("outb %b0, $0xe9" : : "a"(m[d]));
}
