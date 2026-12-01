/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DOS INT 21h services. The DPMI host translates INT 21h with DS:EDX
 * pointing at flat linear buffers. Every register the asm touches is
 * declared an output or clobber, plus "memory" and "cc". */
#include "dos.h"
#include "util.h"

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

void dos_puts(const char *s)
{
	dos_write(s, strlen(s));
}

void dos_exit(int code)
{
	__asm__ volatile (
		"int $0x21"
		:
		: "a"(0x4c00 | (unsigned)code)
		: "memory", "cc"
	);
	for (;;)
		;
}
