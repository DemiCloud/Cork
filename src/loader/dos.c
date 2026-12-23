/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DOS INT 21h services. The DPMI host translates INT 21h with DS:EDX
 * pointing at flat linear buffers. Every register the asm touches is
 * declared an output or clobber, plus "memory" and "cc". */
#include "dos.h"
#include "trace.h"
#include "shot.h"
#include "util.h"
#include "irq.h"
#include "dpmi.h"
#include "input.h"
#include "vbe.h"
#include "crash.h"

int dos_open(const char *path)
{
	unsigned handle;
	unsigned char cf;
	__asm__ volatile (
		"int $0x21\n\t"
		"setc %1"
		: "=a"(handle), "=m"(cf)
		: "0"(0x3d00), "d"(path)
		: "memory", "cc"
	);
	return cf ? -1 : (int)handle;
}

int dos_read(int h, void *buf, unsigned n)
{
	unsigned bytes;
	unsigned char cf;
	__asm__ volatile (
		"int $0x21\n\t"
		"setc %1"
		: "=a"(bytes), "=m"(cf)
		: "0"(0x3f00), "b"(h), "c"(n), "d"(buf)
		: "memory", "cc"
	);
	return cf ? -1 : (int)bytes;
}

long dos_seek(int h, long off, int whence)
{
	unsigned ax, dx;
	unsigned char cf;
	__asm__ volatile (
		"int $0x21\n\t"
		"setc %2"
		: "=a"(ax), "=d"(dx), "=m"(cf)
		: "0"(0x4200 | (unsigned)whence), "c"((unsigned)(off >> 16)),
		  "1"((unsigned)off), "b"(h)
		: "memory", "cc"
	);
	return cf ? -1 : (long)(((dx & 0xffffu) << 16) | (ax & 0xffffu));
}

void dos_close(int h)
{
	unsigned ax;
	__asm__ volatile (
		"int $0x21"
		: "=a"(ax)
		: "0"(0x3e00), "b"(h)
		: "memory", "cc"
	);
}

void dos_write(const char *s, unsigned n)
{
	unsigned ax;
	__asm__ volatile (
		"int $0x21"
		: "=a"(ax)
		: "0"(0x4000), "b"(1), "c"(n), "d"(s)
		: "memory", "cc"
	);
}

int dos_create(const char *path)
{
	unsigned ax;
	unsigned char cf;
	__asm__ volatile (
		"int $0x21\n\t"
		"setc %1"
		: "=a"(ax), "=m"(cf)
		: "0"(0x3c00), "c"(0), "d"(path)
		: "memory", "cc"
	);
	return cf ? -1 : (int)(ax & 0xffffu);
}

void dos_write_h(int h, const char *s, unsigned n)
{
	unsigned ax;
	__asm__ volatile (
		"int $0x21"
		: "=a"(ax)
		: "0"(0x4000), "b"(h), "c"(n), "d"(s)
		: "memory", "cc"
	);
}

void dos_puts(const char *s)
{
	dos_write(s, strlen(s));
}

/* Tracing: DPMI free memory, printed at start and exit. */
void dos_report_mem(const char *when)
{
	unsigned pg = 0, big = dpmi_largest_free(&pg);
	dos_puts("DPMI ");
	dos_puts(when);
	dos_puts(" largest free ");
	put_dec(big);
	dos_puts(" pages ");
	put_dec(pg);
	dos_puts("\r\n");
}

void dos_exit(int code)
{
	int restored;
	crash_exit_note(code, (unsigned)__builtin_return_address(0));
	trace_flush();
	shot_exit();
	restored = vbe_shutdown();
	if (trace_on) {
		unsigned t0 = irq_ticks;
		prof_dump();
		dos_report_mem("exit");
		dos_puts("EXIT ");
		put_dec((unsigned)code);
		dos_puts("\r\n");
		if (restored)
			dos_puts("VBE restored\r\n");
		/* Linger ~2 s so a headless probe can capture the final screen. */
		while (irq_running() && irq_ticks - t0 < 2048)
			;
	}
	input_stop();
	irq_stop();
	__asm__ volatile (
		"int $0x21"
		:
		: "a"(0x4c00 | (unsigned)code)
		: "memory", "cc"
	);
	for (;;)
		;
}

int dos_call(struct dosregs *r)
{
	unsigned ax, bx, cx, dx;
	unsigned char cf;
	__asm__ volatile (
		"int $0x21\n\t"
		"setc %4"
		: "=a"(ax), "=b"(bx), "=c"(cx), "=d"(dx), "=m"(cf)
		: "0"(r->ax), "1"(r->bx), "2"(r->cx), "3"(r->dx)
		: "si", "di", "memory", "cc"
	);
	r->ax = ax & 0xffffu;
	r->bx = bx & 0xffffu;
	r->cx = cx & 0xffffu;
	r->dx = dx & 0xffffu;
	if (!cf)
		return 0;
	return r->ax ? (int)r->ax : 1;
}

int dos_rename(const char *from, const char *to)
{
	unsigned ax;
	unsigned char cf;
	__asm__ volatile (
		"int $0x21\n\t"
		"setc %1"
		: "=a"(ax), "=m"(cf)
		: "0"(0x5600), "d"(from), "D"(to)
		: "bx", "cx", "si", "memory", "cc"
	);
	if (!cf)
		return 0;
	return (ax & 0xffffu) ? (int)(ax & 0xffffu) : 1;
}

int dos_getcwd(unsigned drive, char *buf64)
{
	unsigned ax;
	unsigned char cf;
	__asm__ volatile (
		"int $0x21\n\t"
		"setc %1"
		: "=a"(ax), "=m"(cf)
		: "0"(0x4700), "d"(drive), "S"(buf64)
		: "bx", "cx", "di", "memory", "cc"
	);
	if (!cf)
		return 0;
	return (ax & 0xffffu) ? (int)(ax & 0xffffu) : 1;
}

void dos_setdta(void *dta)
{
	unsigned ax;
	__asm__ volatile (
		"int $0x21"
		: "=a"(ax)
		: "0"(0x1a00), "d"(dta)
		: "bx", "cx", "si", "di", "memory", "cc"
	);
}

unsigned dos_getdrive(void)
{
	unsigned ax;
	__asm__ volatile (
		"int $0x21"
		: "=a"(ax)
		: "0"(0x1900)
		: "bx", "cx", "dx", "si", "di", "memory", "cc"
	);
	return ax & 0xffu;
}
