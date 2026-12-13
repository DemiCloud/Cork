/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Regression: a .bss section with SizeOfRawData set and PointerToRawData 0
 * (Watcom-linked games) must load, zeroed. Makefile patches the header. */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);

static volatile unsigned char buf[4096];

void __stdcall start(void)
{
	static const char ok[] = "BSS OK\r\n", bad[] = "BSS BAD\r\n";
	unsigned long written;
	unsigned i, nz = 0;

	for (i = 0; i < sizeof buf; i++)
		nz |= buf[i];
	buf[sizeof buf - 1] = 1;
	if (buf[sizeof buf - 1] != 1)
		nz = 1;
	if (nz)
		WriteFile(GetStdHandle((unsigned long)-11), bad, sizeof bad - 1, &written, 0);
	else
		WriteFile(GetStdHandle((unsigned long)-11), ok, sizeof ok - 1, &written, 0);
	ExitProcess(0);
}
