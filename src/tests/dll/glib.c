/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* GLIB.DLL: test DLL with a DllMain and two exports; imports KERNEL32. */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);

static void say(const char *s, unsigned long n)
{
	unsigned long w;
	WriteFile(GetStdHandle((unsigned long)-11), s, n, &w, 0);
}

int __stdcall DllMain(void *inst, unsigned long reason, void *res)
{
	(void)inst; (void)res;
	if (reason == 1)
		say("GLIB ATTACH\r\n", 13);
	return 1;
}

void __stdcall GlibSay(void)
{
	say("GLIB SAY\r\n", 10);
}

int __stdcall GlibAdd(int a, int b)
{
	return a + b;
}
