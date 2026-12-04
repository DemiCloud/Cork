/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Developer breakpoint logger. If CORK.BPT exists, each line
 *     ADDR LIMIT [ARG [LEN]]  (ADDR hex, rest decimal; ARG 1..8 or 0; LEN = byte
 * length of the instruction(s) at ADDR, default 1: the step-over INT3)
 * plants an INT3 at guest address ADDR once a loaded module covers it. Each
 * hit logs "B ADDR #n ret=.. a1..a8 [*aARG=8 dwords]" to stdout, restores
 * the original byte, single-steps, and re-arms until LIMIT hits. Used to
 * see the arguments of guest-internal functions (cdecl/stdcall: a1 is the
 * first stack argument above the return address). Uses DPMI exceptions 1
 * and 3 (0203h); the handler runs on a private stack. */
#include "bpt.h"
#include "dos.h"
#include "pe.h"
#include "util.h"

#define MAXBP 8

struct bp {
	unsigned addr, limit, hits, arg, len;
	unsigned char orig, orig2;
	int armed;
};
static struct bp bps[MAXBP];
static unsigned nbp;
static int loaded, cur = -1;

struct bframe {
	unsigned es, ds;
	unsigned edi, esi, ebp, esp0, ebx, edx, ecx, eax;
	unsigned vec;
	unsigned ret_eip, ret_cs, err, eip, cs, eflags, esp, ss;
};

unsigned char bp_stack[8192] __attribute__((aligned(16)));
unsigned short bp_dsel;
unsigned bp_hesp;
unsigned short bp_hss;

void bp_x1(void);
void bp_x3(void);
__asm__(
	".text\n"
	".globl _bp_x1\n_bp_x1:\n\tpushl $1\n\tjmp _bp_common\n"
	".globl _bp_x3\n_bp_x3:\n\tpushl $3\n\tjmp _bp_common\n"
	".globl _bp_common\n_bp_common:\n\t"
	"pushal\n\t"
	"pushl %ds\n\t"
	"pushl %es\n\t"			/* esp -> struct bframe (19 dwords) */
	"cld\n\t"
	"movl %esp, %esi\n\t"
	"pushl %ss\n\t"
	"popl %ds\n\t"			/* source: the host's exception stack */
	"movw %cs:_bp_dsel, %ax\n\t"
	"movw %ax, %es\n\t"
	"movl $_bp_stack+8000, %edi\n\t"
	"movl $19, %ecx\n\t"
	"rep movsl\n\t"
	"movw %ax, %ds\n\t"
	"movl %esp, _bp_hesp\n\t"
	"movw %ss, _bp_hss\n\t"
	"movw %ax, %ss\n\t"
	"movl $_bp_stack+8000, %esp\n\t"
	"pushl %esp\n\t"
	"call _bp_handle\n\t"
	"addl $4, %esp\n\t"
	"movl %esp, %esi\n\t"		/* copy the (modified) frame back */
	"movw _bp_hss, %ax\n\t"
	"movw %ax, %es\n\t"
	"movl _bp_hesp, %edi\n\t"
	"movl $19, %ecx\n\t"
	"rep movsl\n\t"
	"movw %ax, %ss\n\t"
	"movl _bp_hesp, %esp\n\t"
	"popl %es\n\t"
	"popl %ds\n\t"
	"popal\n\t"
	"addl $4, %esp\n\t"		/* vector */
	"lret\n"
);

/* Log text is buffered and rewritten to CORK.BPL after each event: a file
 * is only visible to the probe once closed. */
static char lbuf[98304];
static unsigned llen;

static void lputs(const char *s)
{
	while (*s && llen < sizeof lbuf - 1)
		lbuf[llen++] = *s++;
}

static void lhex(unsigned v)
{
	int i;
	for (i = 7; i >= 0 && llen < sizeof lbuf - 2; i--) {
		unsigned d = (v >> (4 * i)) & 0xf;
		lbuf[llen++] = (char)(d + (d < 10 ? '0' : 'a' - 10));
	}
	lbuf[llen++] = ' ';
}

static void ldec(unsigned v)
{
	char t[12];
	int n = 0;
	do {
		t[n++] = (char)('0' + v % 10);
		v /= 10;
	} while (v && n < 11);
	while (n && llen < sizeof lbuf - 1)
		lbuf[llen++] = t[--n];
}

static void lflush(void)
{
	struct dosregs r;
	int h;
	r.ax = 0x3c00;
	r.cx = 0;
	r.dx = (unsigned)"CORK.BPL";
	if (dos_call(&r) != 0)
		return;
	h = (int)r.ax;
	r.ax = 0x4000;
	r.bx = (unsigned)h;
	r.cx = llen;
	r.dx = (unsigned)lbuf;
	dos_call(&r);
	r.ax = 0x3e00;
	r.bx = (unsigned)h;
	dos_call(&r);
}

static void lwrite(const char *name, const void *p, unsigned n)
{
	struct dosregs r;
	int h;
	r.ax = 0x3c00;
	r.cx = 0;
	r.dx = (unsigned)name;
	if (dos_call(&r) != 0)
		return;
	h = (int)r.ax;
	r.ax = 0x4000;
	r.bx = (unsigned)h;
	r.cx = n;
	r.dx = (unsigned)p;
	dos_call(&r);
	r.ax = 0x3e00;
	r.bx = (unsigned)h;
	dos_call(&r);
}

static void hx(unsigned v)
{
	lhex(v);
}

void bp_handle(struct bframe *f) __attribute__((used));
void bp_handle(struct bframe *f)
{
	unsigned i;
	if (f->vec == 3) {
		unsigned a = f->eip - 1;
		if (cur >= 0 && a == bps[cur].addr + bps[cur].len) {
			struct bp *b = &bps[cur];	/* step-over breakpoint: re-arm */
			*(unsigned char *)a = b->orig2;
			if (b->hits < b->limit)
				*(unsigned char *)b->addr = 0xCC;
			else
				b->armed = 0;
			f->eip = a;
			cur = -1;
			return;
		}
		for (i = 0; i < nbp; i++)
			if (bps[i].armed && bps[i].addr == a)
				break;
		if (i == nbp || cur >= 0) {
			lputs("BP: stray int3\r\n");
			lflush();
			dos_exit(3);
		}
		{
			const unsigned *s = (const unsigned *)f->esp;
			unsigned k;
			bps[i].hits++;
			lputs("B ");
			hx(a);
			lputs("#");
			ldec(bps[i].hits);
			lputs(" ret=");
			hx(s[0]);
			for (k = 1; k <= 8; k++)
				hx(s[k]);
			hx(f->eax); hx(f->ecx); hx(f->edx);
			if (bps[i].arg >= 1 && bps[i].arg <= 8) {
				unsigned p = s[bps[i].arg];
				lputs("*a");
				ldec(bps[i].arg);
				lputs("=");
				if (p >= 0x1000 && p < 0xf0000000u) {
					const unsigned *q = (const unsigned *)p;
					for (k = 0; k < 8; k++)
						hx(q[k]);
				} else {
					lputs("bad");
				}
			}
			if (bps[i].arg == 9) {	/* esi -> {buf, w, h}: count non-zero bytes */
				const unsigned *d = (const unsigned *)f->esi;
				const unsigned char *q = (const unsigned char *)d[0];
				unsigned nz = 0, n = d[1] * d[2], j;
				for (j = 0; j < n && j < 0x400000; j++)
					nz = nz * 31 + q[j];
				lputs("*esi=");
				hx(d[0]); hx(d[1]); hx(d[2]);
				lputs("h=");
				hx(nz);
				if (bps[i].hits == 30 && d[1] * d[2] <= 0x40000)
					lwrite(i ? "CORK.BP1" : "CORK.BP0", q, d[1] * d[2]);
			}
			lputs("\r\n");
			lflush();
		}
		*(unsigned char *)a = bps[i].orig;
		bps[i].orig2 = *(unsigned char *)(a + bps[i].len);
		*(unsigned char *)(a + bps[i].len) = 0xCC;
		f->eip = a;
		cur = (int)i;
	}
}

static int set_exc(unsigned char n, void (*h)(void))
{
	unsigned short cs;
	unsigned ax, cx, dx = (unsigned)h;
	unsigned char cf;
	__asm__ volatile ("movw %%cs, %0" : "=r"(cs));
	cx = cs;
	__asm__ volatile (
		"int $0x31\n\tsetc %1"
		: "=&a"(ax), "=m"(cf), "+c"(cx), "+d"(dx)
		: "0"(0x0203u), "b"((unsigned)n)
		: "memory", "cc"
	);
	return cf;
}

static void load(void)
{
	static char buf[1024];
	unsigned n, i, v[4], k = 0, have = 0, isx = 1;
	int h = dos_open("CORK.BPT");
	loaded = 1;
	lputs("BPT load\r\n");
	if (h < 0) {
		lputs("BPT open failed\r\n");
		lflush();
		return;
	}
	n = (unsigned)dos_read(h, buf, sizeof buf - 1);
	dos_close(h);
	if ((int)n < 0)
		return;
	v[0] = v[1] = v[2] = v[3] = 0;
	for (i = 0; i <= n; i++) {
		char c = i < n ? buf[i] : '\n';
		int d = -1;
		if (c >= '0' && c <= '9')
			d = c - '0';
		else if (isx && c >= 'a' && c <= 'f')
			d = c - 'a' + 10;
		else if (isx && c >= 'A' && c <= 'F')
			d = c - 'A' + 10;
		if (d >= 0 && k < 4) {
			v[k] = v[k] * (k == 0 ? 16u : 10u) + (unsigned)d;
			have = 1;
		} else {
			if (have)
				k++;
			have = 0;
			isx = k == 0;
			if (c == '\n') {
				if (k >= 2 && nbp < MAXBP) {
					bps[nbp].addr = v[0];
					bps[nbp].limit = v[1];
					bps[nbp].arg = k >= 3 ? v[2] : 0;
					bps[nbp].len = k >= 4 ? v[3] : 1;
					nbp++;
				}
				k = 0;
				v[0] = v[1] = v[2] = v[3] = 0;
				isx = 1;
			}
		}
	}
	if (nbp) {
		__asm__ volatile ("movw %%ds, %0" : "=m"(bp_dsel));
		set_exc(1, bp_x1);
		set_exc(3, bp_x3);
		lputs("BPT armed\r\n");
		lflush();
	}
}

/* Loader-side debug line: "L tag a b c d", flushed at once (first 60 only). */
void bpt_log(const char *tag, unsigned a, unsigned b, unsigned c, unsigned d)
{
	static unsigned n;
	if (n++ >= 60)
		return;
	lputs("L ");
	lputs(tag);
	lputs(" ");
	hx(a); hx(b); hx(c); hx(d);
	lputs("\r\n");
	lflush();
}

void bpt_poll(void)
{
	unsigned i, base;
	if (!loaded)
		load();
	for (i = 0; i < nbp; i++) {
		struct bp *b = &bps[i];
		if (b->armed || b->hits >= b->limit || b->orig)
			continue;
		if (pe_module_at(b->addr, &base) == 0)
			continue;
		b->orig = *(unsigned char *)b->addr;
		if (b->orig == 0)
			continue;
		*(unsigned char *)b->addr = 0xCC;
		b->armed = 1;
		lputs("BPT planted ");
		hx(b->addr);
		lputs("\r\n");
		lflush();
	}
}
