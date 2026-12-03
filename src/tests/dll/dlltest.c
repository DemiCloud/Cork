/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DLLTEST.EXE: imports GLIB.DLL/GLIB2.DLL (by name, by ordinal, forwarders)
 * and exercises LoadLibrary/GetProcAddress/FreeLibrary and DLL search. */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);
__declspec(dllimport) void *__stdcall GetModuleHandleA(const char *);
__declspec(dllimport) void *__stdcall LoadLibraryA(const char *);
__declspec(dllimport) int __stdcall FreeLibrary(void *);
__declspec(dllimport) void *__stdcall GetProcAddress(void *, const char *);
__declspec(dllimport) unsigned long __stdcall GetLastError(void);
__declspec(dllimport) int __stdcall SetCurrentDirectoryA(const char *);
__declspec(dllimport) int __stdcall SetEnvironmentVariableA(const char *, const char *);
__declspec(dllimport) void __stdcall GlibSay(void);
__declspec(dllimport) int __stdcall GlibAdd(int, int);
__declspec(dllimport) int __stdcall G2Val(void);
__declspec(dllimport) int __stdcall Ord1(void);	/* by ordinal, from GLIB2 */
__declspec(dllimport) int __stdcall FwdAdd(int, int);
__declspec(dllimport) int __stdcall FwdVal3(void);
__declspec(dllimport) unsigned long __stdcall FwdTick(void);
__declspec(dllimport) int __stdcall FwdOrd(void);

static void out(const char *s)
{
	unsigned long w, n = 0;
	while (s[n])
		n++;
	WriteFile(GetStdHandle((unsigned long)-11), s, n, &w, 0);
}

static int fails;
static void check(int ok, const char *line)
{
	if (ok)
		out(line);
	else {
		out("FAIL ");
		out(line);
		fails++;
	}
}

typedef int (__stdcall *fn0)(void);

void __stdcall start(void)
{
	void *g = GetModuleHandleA("GLIB"), *g2 = GetModuleHandleA("GLIB2.DLL");
	void *h, *h2, *p;

	GlibSay();
	check(GlibAdd(40, 2) == 42, "ADD OK\r\n");

	/* GLIB and GLIB2 share a preferred base: one is relocated */
	check(g && g2 && g != g2 && G2Val() == 2 && GlibAdd(1, 1) == 2, "RELOC OK\r\n");

	/* ordinal import (GLIB2 ordinal 1) and GetProcAddress by ordinal */
	check(Ord1() == 1002 && GetProcAddress(g2, (const char *)1) == (void *)Ord1, "ORD OK\r\n");

	/* forwarders: to a loaded DLL, to a DLL loaded on demand, to KERNEL32 */
	check(FwdAdd(1, 2) == 3 && FwdVal3() == 3 && FwdOrd() == 1003 && FwdTick() != 0 &&
	      GetProcAddress(g2, "FwdAdd") == GetProcAddress(g, "GlibAdd") &&
	      GetProcAddress(GetModuleHandleA("GLIB3"), "G3Val") != 0, "FWD OK\r\n");

	/* missing DLL / export */
	h = LoadLibraryA("NOSUCH.DLL");
	check(h == 0 && GetLastError() == 126, "NODLL OK\r\n");
	p = GetProcAddress(g2, "Nope");
	check(p == 0 && GetLastError() == 127, "NOEXP OK\r\n");
	p = GetProcAddress(g2, (const char *)99);
	check(p == 0 && GetLastError() == 127, "NOORD OK\r\n");

	/* refcount, ordinal base 7, re-attach after the last FreeLibrary */
	h = LoadLibraryA("GDYN");
	h2 = LoadLibraryA("gdyn.dll");
	check(h && h == h2 && GetProcAddress(h, (const char *)7) != 0 &&
	      GetProcAddress(h, (const char *)1) == 0, "DYN OK\r\n");
	check(FreeLibrary(h) && GetModuleHandleA("GDYN") == h, "REF1 OK\r\n");
	check(FreeLibrary(h) && GetModuleHandleA("GDYN") == 0, "REF0 OK\r\n");
	h = LoadLibraryA("GDYN");
	p = GetProcAddress(h, (const char *)7);
	check(h && p && ((fn0)p)() == 1004, "REATT OK\r\n");

	/* search: current directory (SUB lacks GEXE), then EXE dir, then PATH */
	check(SetCurrentDirectoryA("SUB"), "CD OK\r\n");
	h = LoadLibraryA("GEXE");
	p = h ? GetProcAddress(h, (const char *)3) : 0;
	check(p && ((fn0)p)() == 1005, "EXEDIR OK\r\n");
	h = LoadLibraryA("GPATH");
	check(h != 0, "SUBCWD OK\r\n");	/* cwd hit */
	SetCurrentDirectoryA("\\");
	check(LoadLibraryA("GPATH2") == 0 && GetLastError() == 126, "NOPATH OK\r\n");
	SetEnvironmentVariableA("PATH", "C:\\NOWHERE;C:\\SUB");
	h = LoadLibraryA("GPATH2");
	p = h ? GetProcAddress(h, (const char *)2) : 0;
	check(p && ((fn0)p)() == 1006, "PATH OK\r\n");

	if (!fails)
		out("DLL ALL OK\r\n");
	ExitProcess(fails ? 1 : 0);
}
