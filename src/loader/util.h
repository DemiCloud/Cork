/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Small freestanding utilities for the loader. Lengths are `unsigned`
 * (not size_t) so the compiler does not recognise these as builtins and
 * substitute its own, possibly SSE, expansions. */
#ifndef DOSPE_LOADER_UTIL_H
#define DOSPE_LOADER_UTIL_H

void *memcpy(void *dst, const void *src, unsigned n);
void *memset(void *dst, int c, unsigned n);
int memcmp(const void *a, const void *b, unsigned n);
unsigned strlen(const char *s);
int strcmp(const char *a, const char *b);
void put_hex(unsigned v);
void put_dec(unsigned v);

#endif
