/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* dospe loader entry. The DPMI stub loads this PE image at any address,
 * applies its base relocations and calls start() with flat 32-bit
 * selectors in CS/DS/ES/SS (base 0, limit 4 GB). DOS calls go through the
 * DPMI host's INT 21h translation (DS:EDX buffers). */

static void dos_print(const char *dollar_terminated)
{
	__asm__ volatile ("int $0x21" : : "a"(0x0900), "d"(dollar_terminated) : "memory");
}

static void dos_exit(unsigned char code)
{
	__asm__ volatile ("int $0x21" : : "a"(0x4c00 | code));
	for (;;) {}
}

void __stdcall start(void)
{
	dos_print("C OK\r\n$");
	dos_exit(0);
}
