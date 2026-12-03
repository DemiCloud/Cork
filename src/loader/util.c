/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Freestanding string/memory helpers. memcpy/memset use rep movsb/stosb
 * so the emitted code is plain Pentium MMX (no CMOV, no SSE). */
#include "util.h"
#include "dos.h"

void *memcpy(void *dst, const void *src, unsigned n)
{
	__asm__ volatile (
		"cld\n\trep movsb"
		: "+D"(dst), "+S"(src), "+c"(n)
		:
		: "memory"
	);
	return dst;
}

void *memset(void *dst, int c, unsigned n)
{
	__asm__ volatile (
		"cld\n\trep stosb"
		: "+D"(dst), "+c"(n)
		: "a"(c)
		: "memory"
	);
	return dst;
}

int memcmp(const void *a, const void *b, unsigned n)
{
	const unsigned char *x = a;
	const unsigned char *y = b;
	while (n-- != 0) {
		if (*x != *y)
			return *x - *y;
		x++;
		y++;
	}
	return 0;
}

unsigned strlen(const char *s)
{
	const char *e = s;
	while (*e != 0)
		e++;
	return (unsigned)(e - s);
}

void put_hex(unsigned v)
{
	char b[8];
	unsigned i;
	for (i = 0; i < 8; i++) {
		unsigned d = (v >> (28 - 4 * i)) & 0xfu;
		b[i] = (char)(d + (d < 10 ? '0' : 'a' - 10));
	}
	dos_write(b, 8);
}

int strcmp(const char *a, const char *b)
{
	while (*a != 0 && *a == *b) {
		a++;
		b++;
	}
	return (unsigned char)*a - (unsigned char)*b;
}

void put_dec(unsigned v)
{
	char b[12];
	int i = 12;
	do {
		b[--i] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	dos_write(b + i, (unsigned)(12 - i));
}
