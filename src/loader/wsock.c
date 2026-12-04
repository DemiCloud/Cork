/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* WSOCK32 built-in: there is no network. Every call fails (SOCKET_ERROR) and
 * WSAStartup reports WSASYSNOTREADY, so network providers load but find no
 * adapter. Imports are by ordinal; each stub pops the right argument count. */
#include "k32.h"

#define STUB(n) \
	__asm__(".text\n.globl _wsock_fail" #n "\n_wsock_fail" #n ":\n\t" \
		"movl $-1, %eax\n\tret $" #n "\n"); \
	extern char wsock_fail##n[]
STUB(0); STUB(4); STUB(8); STUB(12); STUB(16); STUB(20); STUB(24);
__asm__(".text\n.globl _wsock_startup\n_wsock_startup:\n\t"
	"movl $10091, %eax\n\tret $8\n");
extern char wsock_startup[];

static const struct { unsigned short ord, bytes; } ords[] = {
	{ 1, 12 }, { 2, 12 }, { 3, 4 }, { 4, 12 }, { 5, 12 }, { 6, 12 }, { 7, 20 },
	{ 8, 4 }, { 9, 4 }, { 10, 12 }, { 11, 4 }, { 12, 4 }, { 13, 8 }, { 14, 4 },
	{ 15, 4 }, { 16, 16 }, { 17, 24 }, { 18, 20 }, { 19, 16 }, { 20, 24 },
	{ 21, 20 }, { 22, 8 }, { 23, 12 }, { 51, 12 }, { 52, 4 }, { 53, 4 },
	{ 54, 4 }, { 55, 12 }, { 56, 12 }, { 57, 8 }, { 101, 16 }, { 102, 12 },
	{ 103, 4 }, { 104, 8 }, { 105, 12 }, { 106, 4 }, { 107, 16 }, { 108, 8 },
	{ 109, 4 }, { 110, 8 }, { 111, 0 }, { 112, 4 }, { 113, 4 }, { 114, 0 },
	{ 116, 0 }, { 151, 8 }, { 1000, 0 },
};

void *wsock_ordinal(unsigned ord)
{
	static char *const f[] = { wsock_fail0, wsock_fail4, wsock_fail8, wsock_fail12,
		wsock_fail16, wsock_fail20, wsock_fail24 };
	unsigned i;
	if (ord == 115)
		return wsock_startup;
	for (i = 0; i < sizeof ords / sizeof ords[0]; i++)
		if (ords[i].ord == ord)
			return f[ords[i].bytes / 4];
	return 0;
}
