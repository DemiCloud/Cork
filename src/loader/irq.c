/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* RTC periodic interrupt hooked through DPMI 0204h/0205h. The handler runs
 * on the host's interrupt stack with the interrupted code's selectors, so it
 * loads the flat data selector from a CS-relative variable. */
#include "irq.h"
#include "guard.h"
#include "k32.h"
#include "dos.h"
#include "trace.h"
#include "util.h"

volatile unsigned irq_ticks;

static unsigned short old_cs;
static unsigned old_eip;
static unsigned char saved_a, saved_b, saved_pic1, saved_pic2;
static int started;
static unsigned short old_x_cs;
static unsigned old_x_eip;

/* Read through %cs: in the handler, so they live next to the code. */
unsigned short irq_dsel;
unsigned short irq_csel;
/* Loader image range [irq_klo, irq_khi): never preempted inside it. */
unsigned irq_klo, irq_khi;

/* EIP sampling (tracing only): 64-byte buckets of the loader image, and
 * 1 MB regions elsewhere (guest code, DLLs). */
unsigned prof_on;
unsigned prof_loader[16384];
unsigned prof_out[4096];

void prof_dump(void)
{
	int k, i;
	unsigned total = 0;
	for (i = 0; i < 16384; i++)
		total += prof_loader[i];
	for (i = 0; i < 4096; i++)
		total += prof_out[i];
	dos_puts("PROF samples ");
	put_dec(total);
	dos_puts("\r\n");
	for (k = 0; k < 10; k++) {
		unsigned best = 0;
		int bi = -1;
		for (i = 0; i < 16384; i++)
			if (prof_loader[i] > best) { best = prof_loader[i]; bi = i; }
		if (bi < 0)
			break;
		dos_puts("PROF loader ");
		put_hex(irq_klo + ((unsigned)bi << 6));
		dos_puts(" ");
		put_dec(best);
		dos_puts("\r\n");
		prof_loader[bi] = 0;
	}
	for (k = 0; k < 6; k++) {
		unsigned best = 0;
		int bi = -1;
		for (i = 0; i < 4096; i++)
			if (prof_out[i] > best) { best = prof_out[i]; bi = i; }
		if (bi < 0)
			break;
		dos_puts("PROF region ");
		put_hex((unsigned)bi << 20);
		dos_puts(" ");
		put_dec(best);
		dos_puts("\r\n");
		prof_out[bi] = 0;
	}
}

/* Trace-mode watchdog: at tick wd_limit the interrupted guest is redirected
 * into wd_exit, which reports where it was and exits. */
unsigned wd_limit, wd_eip;
void wd_tramp(void);
void wd_exit(void)
{
	{
		char buf[40], *o = buf;
		const char *p;
		unsigned k;
		for (p = "watchdog: hung at eip="; *p; p++)
			*o++ = *p;
		for (k = 8; k--; )
			*o++ = "0123456789abcdef"[(wd_eip >> (4 * k)) & 15];
		*o = 0;
		guard_note(buf);
	}
	trace_flush();
	dos_puts("WDOG eip=");
	put_hex(wd_eip);
	dos_puts("\r\n");
	thr_dump();
	prof_dump();
	dos_exit(9);
}
__asm__(".text\n.globl _wd_tramp\n_wd_tramp:\n\tcall _wd_exit\n");

/* Set once a second thread exists; irq_want: a preemption is overdue. */
volatile unsigned irq_active, irq_want;

/*
 * Preemption without switching stacks in the handler (it runs on the host's
 * interrupt stack): every 16th tick the handler sets TF in the interrupted
 * EFLAGS.  After one more instruction the CPU raises exception 01 in the
 * thread's own context; the exception handler then builds an iret frame on
 * the thread's stack and redirects the thread into sw_entry.  Only guest
 * code is preempted; loader code (allocator, DOS calls) is atomic.
 */
void irq_handler(void);
__asm__(
	".text\n"
	".globl _irq_handler\n"
	"_irq_handler:\n\t"
	"pushal\n\t"
	"push %ds\n\t"
	"push %es\n\t"
	"movw %cs:_irq_dsel, %ax\n\t"
	"movw %ax, %ds\n\t"
	"movw %ax, %es\n\t"
	"movb $0x0c, %al\n\t"	/* acknowledge: read register C */
	"outb %al, $0x70\n\t"
	"inb $0x71, %al\n\t"
	"incl _irq_ticks\n\t"
	"cmpl $0, _prof_on\n\t"	/* tracing: sample the interrupted eip */
	"je 10f\n\t"
	"movw _irq_csel, %ax\n\t"
	"cmpw %ax, 44(%esp)\n\t"
	"jne 11f\n\t"
	"movl 40(%esp), %edx\n\t"
	"movl $40, %ebx\n\t"
	"jmp 12f\n"
	"11:\tcmpw %ax, 56(%esp)\n\t"
	"jne 10f\n\t"
	"movl 52(%esp), %edx\n\t"
	"movl $52, %ebx\n"
	"12:\tcmpl $0, _wd_limit\n\t"	/* watchdog: abort a hung guest */
	"je 14f\n\t"
	"movl _irq_ticks, %ecx\n\t"
	"cmpl _wd_limit, %ecx\n\t"
	"jne 14f\n\t"
	"movl %edx, _wd_eip\n\t"
	"movl $_wd_tramp, (%esp,%ebx)\n"
	"14:\tmovl %edx, %ecx\n\t"
	"subl _irq_klo, %ecx\n\t"
	"cmpl $0x100000, %ecx\n\t"
	"jae 13f\n\t"
	"shrl $6, %ecx\n\t"
	"incl _prof_loader(,%ecx,4)\n\t"
	"jmp 10f\n"
	"13:\tshrl $20, %edx\n\t"
	"andl $0xfff, %edx\n\t"
	"incl _prof_out(,%edx,4)\n"
	"10:\t"
	"cmpl $0, _irq_active\n\t"
	"je 1f\n\t"
	"cmpl $0, _irq_want\n\t"
	"jne 2f\n\t"
	"testb $15, _irq_ticks\n\t"
	"jne 1f\n"
	"2:\tmovw _irq_csel, %ax\n\t"	/* HDPMI enters the handler through a stub */
	"cmpw %ax, 44(%esp)\n\t"	/* frame (eip, its own cs, flags) with the real */
	"jne 5f\n\t"			/* eip, cs of the interrupted code above it */
	"movl 40(%esp), %ecx\n\t"
	"movl $40, %edx\n\t"		/* where the return eip lives */
	"jmp 6f\n"
	"5:\tcmpw %ax, 56(%esp)\n\t"
	"jne 4f\n\t"
	"movl 52(%esp), %ecx\n\t"
	"movl $52, %edx\n"
	"6:\tcmpl _irq_klo, %ecx\n\t"	/* only trap in guest code: a trap while */
	"jb 3f\n\t"			/* loader code is inside a DOS call (host */
	"cmpl _irq_khi, %ecx\n\t"	/* stubs running) faults in ring 0 */
	"jae 3f\n"
	"4:\tmovl $1, _irq_want\n\t"
	"jmp 1f\n"
	"3:\tmovl %ecx, _irq_ret_eip\n\t"	/* redirect the return into irq_tramp */
	"movl $_irq_tramp, (%esp,%edx)\n\t"
	"movl $0, _irq_want\n"
	"1:\tmovb $0x20, %al\n\t"	/* EOI to slave then master */
	"outb %al, $0xa0\n\t"
	"outb %al, $0x20\n\t"
	"pop %es\n\t"
	"pop %ds\n\t"
	"popal\n\t"
	"iretl\n"
);

/* Return target of a preemption: runs in guest context (stack, flags and
 * registers as interrupted), builds an iret frame and enters sw_entry.
 * Lives inside the loader image, so it is never redirected again.  A trap
 * flag would do the same, but HDPMI dies if the trap lands in its ring 0
 * (exception 01 in ring 0) when a TF iret meets its int 30h stub. */
unsigned irq_ret_eip;
void irq_tramp(void);
__asm__(
	".text\n"
	".globl _irq_tramp\n"
	"_irq_tramp:\n\t"
	"pushfl\n\t"
	"pushl %cs\n\t"
	"pushl _irq_ret_eip\n\t"
	"jmp _sw_entry\n"
);

/* Exception 01 handler.  Frame above pushal+ds: ret eip,cs; error code;
 * then eip(48) cs(52) eflags(56) esp(60) ss(64). */
void irq_exc01(void);
__asm__(
	".text\n"
	".globl _irq_exc01\n"
	"_irq_exc01:\n\t"
	"pushal\n\t"
	"push %ds\n\t"
	"movw %cs:_irq_dsel, %ax\n\t"
	"movw %ax, %ds\n\t"
	"andb $0xfe, 57(%esp)\n\t"	/* clear TF */
	"cmpl $0, _irq_active\n\t"
	"je 9f\n\t"
	"movw 52(%esp), %ax\n\t"
	"cmpw _irq_csel, %ax\n\t"
	"jne 8f\n\t"
	"movl 48(%esp), %eax\n\t"
	"cmpl _irq_klo, %eax\n\t"
	"jb 7f\n\t"
	"cmpl _irq_khi, %eax\n\t"
	"jb 8f\n"
	"7:\tmovl 60(%esp), %ecx\n\t"
	"subl $12, %ecx\n\t"
	"movl 48(%esp), %eax\n\t"
	"movl %eax, (%ecx)\n\t"
	"movl 52(%esp), %eax\n\t"
	"movl %eax, 4(%ecx)\n\t"
	"movl 56(%esp), %eax\n\t"
	"movl %eax, 8(%ecx)\n\t"
	"movl %ecx, 60(%esp)\n\t"
	"movl $_sw_entry, 48(%esp)\n\t"
	"movl $0, _irq_want\n\t"
	"jmp 9f\n"
	"8:\tmovl $1, _irq_want\n"
	"9:\tpop %ds\n\t"
	"popal\n\t"
	"lret\n"
);

/* Runs on the thread's stack with an iret frame (eip, cs, eflags) on top:
 * saves the context into sched_cur, lets sched_pick choose, resumes it. */
void sw_entry(void);
__asm__(
	".text\n"
	".globl _sw_entry\n"
	"_sw_entry:\n\t"
	"pushal\n\t"
	"cld\n\t"
	"movl _sched_cur, %eax\n\t"
	"movl %esp, (%eax)\n\t"
	"fnsave 4(%eax)\n\t"
	"call _sched_pick\n\t"
	"frstor 4(%eax)\n\t"
	"movl 112(%eax), %ecx\n\t"
	"testl %ecx, %ecx\n\t"
	"jz 1f\n\t"
	"movw %cx, %fs\n"
	"1:\tmovl (%eax), %esp\n\t"
	"popal\n\t"
	"iretl\n"
);

static unsigned char cmos_read(unsigned char reg)
{
	unsigned char v;
	__asm__ volatile ("outb %1, $0x70\n\tinb $0x71, %0"
			  : "=a"(v) : "a"(reg) : "memory");
	return v;
}

static void cmos_write(unsigned char reg, unsigned char v)
{
	__asm__ volatile ("outb %%al, $0x70\n\tmovb %1, %%al\n\toutb %%al, $0x71"
			  : : "a"(reg), "q"(v) : "memory");
}

static unsigned char inb(unsigned short p)
{
	unsigned char v;
	__asm__ volatile ("inb %1, %0" : "=a"(v) : "Nd"(p));
	return v;
}

static void outb(unsigned short p, unsigned char v)
{
	__asm__ volatile ("outb %0, %1" : : "a"(v), "Nd"(p));
}

static int get_vector(unsigned char n, unsigned short *cs, unsigned *eip)
{
	unsigned ax, cx, dx;
	unsigned char cf;
	__asm__ volatile (
		"int $0x31\n\tsetc %3"
		: "=&a"(ax), "=c"(cx), "=d"(dx), "=m"(cf)
		: "0"(0x0204), "b"((unsigned)n)
		: "memory", "cc"
	);
	*cs = (unsigned short)cx;
	*eip = dx;
	return cf;
}

static int set_vector(unsigned char n, unsigned short cs, unsigned eip)
{
	unsigned ax;
	unsigned char cf;
	__asm__ volatile (
		"int $0x31\n\tsetc %1"
		: "=&a"(ax), "=m"(cf)
		: "0"(0x0205), "b"((unsigned)n), "c"((unsigned)cs), "d"(eip)
		: "memory", "cc"
	);
	return cf;
}

static int exc_vector(unsigned char which, unsigned char n, unsigned short *cs, unsigned *eip)
{
	/* which: 2 = get (0202h), 3 = set (0203h) */
	unsigned ax, cx = *cs, dx = *eip;
	unsigned char cf;
	__asm__ volatile (
		"int $0x31\n\tsetc %3"
		: "=&a"(ax), "+c"(cx), "+d"(dx), "=m"(cf)
		: "0"(0x0200u | which), "b"((unsigned)n)
		: "memory", "cc"
	);
	if (which == 2) {
		*cs = (unsigned short)cx;
		*eip = dx;
	}
	return cf;
}

int irq_running(void)
{
	return started;
}

int irq_start(void)
{
	unsigned short cs, ds;
	if (started)
		return 0;
	__asm__ volatile ("movw %%cs, %0\n\tmovw %%ds, %1" : "=r"(cs), "=r"(ds));
	irq_dsel = ds;
	irq_csel = cs;
	{
		/* PE headers of the loader itself: SizeOfImage. */
		const unsigned char *b = (const unsigned char *)0x60000000u;
		unsigned nt = *(const unsigned *)(b + 0x3c);
		irq_klo = 0x60000000u;
		irq_khi = irq_klo + *(const unsigned *)(b + nt + 0x50);
	}
	if (get_vector(0x70, &old_cs, &old_eip))
		return -1;
	if (exc_vector(2, 1, &old_x_cs, &old_x_eip))
		return -1;
	{
		unsigned short xcs = cs;
		unsigned xeip = (unsigned)irq_exc01;
		if (exc_vector(3, 1, &xcs, &xeip))
			return -1;
	}
	if (set_vector(0x70, cs, (unsigned)irq_handler))
		return -1;
	saved_a = cmos_read(0x0a);
	saved_b = cmos_read(0x0b);
	saved_pic1 = inb(0x21);
	saved_pic2 = inb(0xa1);
	irq_ticks = 0;
	cmos_write(0x0a, (unsigned char)((saved_a & 0xf0) | 6));	/* 1024 Hz */
	cmos_write(0x0b, (unsigned char)(saved_b | 0x40));	/* periodic enable */
	outb(0xa1, (unsigned char)(saved_pic2 & ~0x01));
	outb(0x21, (unsigned char)(saved_pic1 & ~0x04));
	(void)cmos_read(0x0c);
	started = 1;
	return 0;
}

void irq_stop(void)
{
	if (!started)
		return;
	started = 0;
	cmos_write(0x0b, saved_b);
	cmos_write(0x0a, saved_a);
	(void)cmos_read(0x0c);
	outb(0xa1, saved_pic2);
	outb(0x21, saved_pic1);
	set_vector(0x70, old_cs, old_eip);
	exc_vector(3, 1, &old_x_cs, &old_x_eip);
}
