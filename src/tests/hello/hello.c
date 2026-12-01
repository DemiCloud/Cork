/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Smallest Win32 console test: three KERNEL32 imports, no C library. */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);

void __stdcall start(void)
{
	static const char msg[] = "HELLO WIN32\r\n";
	unsigned long written;
	WriteFile(GetStdHandle((unsigned long)-11), msg, sizeof msg - 1, &written, 0);
	ExitProcess(0);
}
