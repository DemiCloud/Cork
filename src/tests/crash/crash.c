/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Calls through a garbage pointer: the loader must print a crash dump. */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) unsigned long __stdcall GetTickCount(void);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);

static void __attribute__((noinline)) call_bad(void (*fn)(void))
{
	fn();
}

void __stdcall start(void)
{
	GetStdHandle((unsigned long)-11);
	GetTickCount();
	call_bad((void (*)(void))0x0DEAD000);
	ExitProcess(0);
}
