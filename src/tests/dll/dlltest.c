/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DLLTEST.EXE: imports GLIB.DLL (by name) and uses it. */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);
__declspec(dllimport) void __stdcall GlibSay(void);
__declspec(dllimport) int __stdcall GlibAdd(int, int);

void __stdcall start(void)
{
	unsigned long w;
	GlibSay();
	if (GlibAdd(40, 2) == 42)
		WriteFile(GetStdHandle((unsigned long)-11), "ADD OK\r\n", 8, &w, 0);
	ExitProcess(0);
}
