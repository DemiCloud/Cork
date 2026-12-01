/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* dospe loader entry. The DPMI stub loads this PE image at any address,
 * applies its base relocations and calls start() with flat 32-bit
 * selectors in CS/DS/ES/SS (base 0, limit 4 GB). DOS calls go through the
 * DPMI host's INT 21h translation (DS:EDX buffers). */
#include "dos.h"
#include "dpmi.h"
#include "util.h"
#include "pe.h"

void __stdcall start(void)
{
	unsigned char magic[4];
	unsigned char *p;
	int h;
	int n;
	unsigned entry;

	dos_puts("C OK\r\n");

	h = dos_open("LOADER.BIN");
	if (h >= 0) {
		n = dos_read(h, magic, 4);
		dos_close(h);
		if (n == 4 && memcmp(magic, "DLDR", 4) == 0)
			dos_puts("MAGIC OK\r\n");
	}

	p = (unsigned char *)dpmi_alloc(65536);
	if (p != 0) {
		memset(p, 0x55, 65536);
		if (p[0] == 0x55 && p[65535] == 0x55) {
			dos_puts("ALLOC OK ");
			put_hex((unsigned)p);
			dos_puts("\r\n");
		}
	}

	entry = pe_load("HELLO.EXE");
	if (entry != 0)
		((void (*)(void))entry)();
	dos_exit(0);
}
