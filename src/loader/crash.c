/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Guest crash dump. DPMI exception handlers (0203h) for #DE #UD #SS #GP #PF
 * run on a private stack, format the dump into a buffer and write it to the
 * screen and CORKCRSH.TXT, then exit with code 3.  The dump has no
 * Windows semantics: it is for cork developers, so it prints module+RVA
 * (resolve with objdump on the game's own file), not symbols. */
#include "bpt.h"
#include "crash.h"
#include "dos.h"
#include "guard.h"
#include "pe.h"
#include "util.h"
#include "vbe.h"

#define RING 32
#define SCAN 512		/* stack dwords scanned for return addresses */
#define MAXRET 24

#define NFAIL 6
static const char *ring[RING];
static unsigned ring_pos;
static char fail_path[NFAIL][80];
static int fail_err[NFAIL];
static unsigned fail_pos;

/* The k-th most recent import name (0 = latest), for the guard's notes. */
const char *crash_recent(unsigned k)
{
	const char *n = ring[(ring_pos - 1 - k) % RING];
	return n ? n : "-";
}

void crash_note(const char *name)
{
	ring[ring_pos++ % RING] = name;
	if (guard_e9) {
		/* Debug console: lands in doszer's core.log even if the host dies. */
		const char *p;
		for (p = name; *p; p++)
			__asm__ volatile ("outb %b0, $0xe9" : : "a"(*p));
		/* Caller's return address: the thunk pushed 8 registers above the
		 * name argument. */
		{
			unsigned ra = ((volatile unsigned *)&name)[9], d;
			__asm__ volatile ("outb %b0, $0xe9" : : "a"(' '));
			for (d = 8; d--; )
				__asm__ volatile ("outb %b0, $0xe9" : : "a"("0123456789abcdef"[(ra >> (4 * d)) & 15]));
		}
		__asm__ volatile ("outb %b0, $0xe9" : : "a"('\n'));
	}
	guard_check();
	bpt_poll();
}

/* Breadcrumb for every process exit: code, caller, last imports and failed
 * opens, into C:\\CORKGRD.TXT (an exit with no dump is otherwise unexplained). */
void crash_exit_note(int code, unsigned caller)
{
	char line[80], *o = line;
	const char *m = "exit code=";
	unsigned i, k;

	while (*m)
		*o++ = *m++;
	*o++ = '0' + (code / 100) % 10;
	*o++ = '0' + (code / 10) % 10;
	*o++ = '0' + code % 10;
	m = " from=";
	while (*m)
		*o++ = *m++;
	for (i = 8; i--; )
		*o++ = "0123456789abcdef"[(caller >> (4 * i)) & 15];
	*o = 0;
	guard_note(line);
	o = line;
	m = "last:";
	while (*m)
		*o++ = *m++;
	for (i = 6; i >= 1 && i <= 6; i--) {
		const char *s = ring[(ring_pos - i) % RING];
		if (!s)
			continue;
		if (o - line + 1 + 24 > 76) {
			*o = 0;
			guard_note(line);
			o = line;
		}
		*o++ = ' ';
		for (k = 0; *s && k < 24; k++)
			*o++ = *s++;
	}
	*o = 0;
	guard_note(line);
	for (i = 0; i < NFAIL; i++) {
		k = (fail_pos + i) % NFAIL;
		if (fail_path[k][0]) {
			const char *p = fail_path[k];
			o = line;
			m = "failed open: ";
			while (*m)
				*o++ = *m++;
			while (*p && o < line + 76)
				*o++ = *p++;
			*o = 0;
			guard_note(line);
		}
	}
}


void crash_note_open(const char *path, int err)
{
	unsigned k = fail_pos++ % NFAIL, i;
	for (i = 0; i < 79 && path[i]; i++)
		fail_path[k][i] = path[i];
	fail_path[k][i] = 0;
	fail_err[k] = err;
}

/* ---- text buffer ---- */

static char buf[8192];
static unsigned blen;

static void ch(char c)
{
	if (blen < sizeof buf - 1)
		buf[blen++] = c;
}

static void str(const char *s)
{
	while (s && *s)
		ch(*s++);
}

static void hex(unsigned v, unsigned digits)
{
	while (digits--) {
		unsigned d = (v >> (4 * digits)) & 0xfu;
		ch((char)(d + (d < 10 ? '0' : 'a' - 10)));
	}
}

static void nl(void)
{
	ch('\r');
	ch('\n');
}

/* Readable guest memory: below the flat 4 GB limit all mapped memory is
 * not guaranteed, so only dereference addresses inside a loaded module or
 * the faulting stack. */
static int in_module(unsigned a)
{
	unsigned b;
	return pe_module_at(a, &b) != 0;
}

static void where(unsigned a)
{
	unsigned base;
	const char *m = pe_module_at(a, &base);
	hex(a, 8);
	if (m) {
		str(" ");
		str(m);
		str("+");
		hex(a - base, 8);
	} else if (a >= 0x60000000u && a < 0x60200000u) {
		str(" LOADER");
	}
}

/* A return address: the bytes before it are a call (E8 rel32, FF /2). */
static int after_call(unsigned a)
{
	const unsigned char *p = (const unsigned char *)a;
	if (!in_module(a - 6) || !in_module(a))
		return 0;
	return p[-5] == 0xE8 || (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) ||
	       (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) ||
	       (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10);
}

/* Frame as built by the asm stub: pushal (edi esi ebp esp ebx edx ecx eax),
 * vector, then the DPMI frame: ret eip, ret cs, error code, eip, cs,
 * eflags, esp, ss. */
struct frame {
	unsigned edi, esi, ebp, esp0, ebx, edx, ecx, eax;
	unsigned vec;
	unsigned ret_eip, ret_cs, err, eip, cs, eflags, esp, ss;
};

static const char *vecname(unsigned v)
{
	switch (v) {
	case 0: return "divide error";
	case 6: return "invalid opcode";
	case 12: return "stack fault";
	case 13: return "general protection";
	case 14: return "page fault";
	case 0x18: return "INT 18h (BIOS reboot)";
	case 0x19: return "INT 19h (BIOS reboot)";
	}
	return "exception";
}

static void reg(const char *n, unsigned v)
{
	str(n);
	ch('=');
	hex(v, 8);
	ch(' ');
}

static void dump_tail(void)
{
	unsigned i;
	str("modules:");
	nl();
	{
		unsigned a;
		for (a = 0; a < 2; a++) {
			unsigned base = a ? 0 : pe_main_base();
			if (base) {
				str("  ");
				hex(base, 8);
				str(" ");
				str(pe_module_path(base));
				nl();
			}
		}
	}
	str("last imports called (oldest first):");
	nl();
	for (i = 0; i < RING; i++) {
		const char *s = ring[(ring_pos + i) % RING];
		if (s) {
			str("  ");
			str(s);
			nl();
		}
	}
	str("last failed file opens (oldest first):");
	nl();
	for (i = 0; i < NFAIL; i++) {
		unsigned k = (fail_pos + i) % NFAIL;
		if (fail_path[k][0]) {
			str("  ");
			str(fail_path[k]);
			str(" err=");
			hex((unsigned)fail_err[k], 2);
			nl();
		}
	}
}

static void write_file(const char *path)
{
	struct dosregs r;
	r.ax = 0x3c00;
	r.cx = 0;
	r.dx = (unsigned)path;
	if (dos_call(&r) == 0) {
		unsigned h = r.ax;
		r.ax = 0x4000;
		r.bx = h;
		r.cx = blen;
		r.dx = (unsigned)buf;
		dos_call(&r);
		r.ax = 0x3e00;
		r.bx = h;
		dos_call(&r);
	}
}

/* Print the dump, write it to CORKCRSH.TXT (cwd, then C:\: the cwd may be a
 * read-only archive) and exit with code 3. */
/* Interactive runs close the window the moment we exit, so the dump is never
 * seen: after a guard hit keep it on screen until a key or ~30 s. */
static void wait_key(void)
{
	struct dosregs r;
	unsigned t0, s, n;
	r.ax = 0x0c00;		/* drop keys typed during play */
	dos_call(&r);
	r.ax = 0x2c00;
	dos_call(&r);
	t0 = (r.dx >> 8) & 0xff;
	for (;;) {
		r.ax = 0x0b00;
		dos_call(&r);
		if ((r.ax & 0xff) == 0xff)
			break;
		r.ax = 0x2c00;
		dos_call(&r);
		s = (r.dx >> 8) & 0xff;
		n = (s + 60 - t0) % 60;
		if (n >= 30)
			break;
	}
}

static int pause_exit;

static void finish(void) __attribute__((noreturn));
static void finish(void)
{
	buf[blen] = 0;
	vbe_shutdown();
	dos_puts(buf);
	write_file("CORKCRSH.TXT");
	write_file("C:\\CORKCRSH.TXT");
	if (pause_exit)
		wait_key();
	dos_exit(3);
	for (;;)
		;
}

/* Host structure changed under us (see guard.c). */
void crash_guard(const char *what, unsigned addr, const unsigned char *was,
		 const unsigned char *now)
{
	unsigned i;
	if (blen)
		dos_exit(3);
	dos_puts("\r\nCORK CRASH\r\n");
	str("CORK CRASH: host structure overwritten: ");
	str(what);
	str(" at ");
	hex(addr, 8);
	nl();
	str("was:");
	for (i = 0; i < 8; i++) {
		ch(' ');
		hex(was[i], 2);
	}
	nl();
	str("now:");
	for (i = 0; i < 8; i++) {
		ch(' ');
		hex(now[i], 2);
	}
	nl();
	str("GDT="); hex(guard_gdt, 8);
	str(" TSS="); hex(guard_tss, 8);
	str(" SS0="); hex(guard_ss0, 4);
	nl();
	dump_tail();
	pause_exit = 1;
	finish();
}

void crash_report(struct frame *f) __attribute__((noreturn, used));
void crash_report(struct frame *f)
{
	static int busy;
	unsigned i, n;
	const unsigned *sp = (const unsigned *)f->esp;
	int h;
	struct dosregs r;

	if (busy)
		dos_exit(3);
	busy = 1;
	dos_puts("\r\nCORK CRASH\r\n");

	str("CORK CRASH: exception ");
	hex(f->vec, 2);
	str(" (");
	str(vecname(f->vec));
	str(") err=");
	hex(f->err, 4);
	nl();
	reg("EAX", f->eax); reg("EBX", f->ebx); reg("ECX", f->ecx);
	reg("EDX", f->edx); nl();
	reg("ESI", f->esi); reg("EDI", f->edi); reg("EBP", f->ebp);
	reg("ESP", f->esp); nl();
	reg("EIP", f->eip); reg("EFL", f->eflags);
	str("CS="); hex(f->cs, 4); str(" SS="); hex(f->ss, 4);
	nl();
	str("EIP in: ");
	where(f->eip);
	nl();
	if (in_module(f->eip)) {
		const unsigned char *p = (const unsigned char *)f->eip;
		str("code at EIP:");
		for (i = 0; i < 16; i++) {
			ch(' ');
			hex(p[i], 2);
		}
		nl();
	}
	if (f->esp >= 0x1000 && f->esp < 0xfffff000u) {
		/* Only the page holding ESP is known to be mapped; reading past
		 * it could fault again inside the handler. */
		unsigned avail = (0x1000 - (f->esp & 0xfff)) / 4;
		if (avail > SCAN)
			avail = SCAN;
		str("stack:");
		for (i = 0; i < 8 && i < avail; i++) {
			ch(' ');
			hex(sp[i], 8);
		}
		nl();
		str("return addresses on stack (module+RVA, offset from ESP):");
		nl();
		for (i = 0, n = 0; i < avail && n < MAXRET; i++) {
			if (!after_call(sp[i]))
				continue;
			str("  +");
			hex(i * 4, 4);
			ch(' ');
			where(sp[i]);
			nl();
			n++;
		}
	}
	dump_tail();
	finish();
}

/* One stub per vector pushes its number and joins the common entry, which
 * switches to a private stack (the fault may be a stack overflow) and
 * calls crash_report with the frame. */
unsigned char crash_stack[16384] __attribute__((aligned(16)));
unsigned short crash_dsel;

void crash_common(void);
void crash_x0(void); void crash_x6(void); void crash_x12(void);
void crash_x13(void); void crash_x14(void);
void crash_x3(void); void crash_x4(void); void crash_x5(void); void crash_x7(void);
void crash_x8(void); void crash_x10(void); void crash_x11(void); void crash_x16(void);
void crash_x17(void); void crash_i24(void); void crash_i25(void);
#define XSTUB(n) ".globl _crash_x" #n "\n_crash_x" #n ":\n\tpushl $" #n "\n\tjmp _crash_common\n"
/* A plain interrupt frame (eip, cs, eflags) is padded out to the exception
 * layout below (ret eip, ret cs, err, eip, cs, eflags, esp, ss). */
#define ISTUB(n) ".globl _crash_i" #n "\n_crash_i" #n ":\n\t" \
	"popl %eax\n\tpopl %ecx\n\tpopl %edx\n\t" \
	"pushl %ss\n\tpushl %esp\n\tpushl %edx\n\tpushl %ecx\n\tpushl %eax\n\t" \
	"pushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $" #n "\n\tjmp _crash_common\n"
__asm__(
	XSTUB(3) XSTUB(4) XSTUB(5) XSTUB(7) XSTUB(8) XSTUB(10) XSTUB(11)
	XSTUB(16) XSTUB(17) ISTUB(24) ISTUB(25)
	".text\n"
	".globl _crash_x0\n_crash_x0:\n\tpushl $0\n\tjmp _crash_common\n"
	".globl _crash_x6\n_crash_x6:\n\tpushl $6\n\tjmp _crash_common\n"
	".globl _crash_x12\n_crash_x12:\n\tpushl $12\n\tjmp _crash_common\n"
	".globl _crash_x13\n_crash_x13:\n\tpushl $13\n\tjmp _crash_common\n"
	".globl _crash_x14\n_crash_x14:\n\tpushl $14\n\tjmp _crash_common\n"
	".globl _crash_common\n_crash_common:\n\t"
	"pushal\n\t"
	"movb $2, %ah\n\tmovb $'!', %dl\n\tint $0x21\n\t"	/* entry marker */
	"cld\n\t"
	"movl %esp, %esi\n\t"
	"pushl %ss\n\t"
	"popl %ds\n\t"			/* source: the host's exception stack */
	"movw %cs:_crash_dsel, %ax\n\t"
	"movw %ax, %es\n\t"
	"movl $_crash_stack+16288, %edi\n\t"
	"movl $17, %ecx\n\t"
	"rep movsl\n\t"
	"movw %ax, %ds\n\t"
	"movw %ax, %ss\n\t"
	"movl $_crash_stack+16288, %esp\n\t"
	"pushl $_crash_stack+16288\n\t"
	"call _crash_report\n"
);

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

static void set_int(unsigned char n, void (*h)(void))
{
	unsigned short cs;
	unsigned ax, cx, dx = (unsigned)h;
	__asm__ volatile ("movw %%cs, %0" : "=r"(cs));
	cx = cs;
	__asm__ volatile (
		"int $0x31"
		: "=&a"(ax), "+c"(cx), "+d"(dx)
		: "0"(0x0205u), "b"((unsigned)n)
		: "memory", "cc"
	);
}

void crash_init(void)
{
	__asm__ volatile ("movw %%ds, %0" : "=m"(crash_dsel));
	set_exc(0, crash_x0);
	set_exc(6, crash_x6);
	set_exc(12, crash_x12);
	set_exc(13, crash_x13);
	set_exc(14, crash_x14);
	set_exc(3, crash_x3);
	set_exc(4, crash_x4);
	set_exc(5, crash_x5);
	set_exc(7, crash_x7);
	set_exc(8, crash_x8);
	set_exc(10, crash_x10);
	set_exc(11, crash_x11);
	set_exc(16, crash_x16);
	set_exc(17, crash_x17);
	set_int(0x18, crash_i24);
	set_int(0x19, crash_i25);
}
