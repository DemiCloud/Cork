/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Regression: under "START /W ARGTEST.EXE one two" GetCommandLineA must be
 * "<path>\ARGTEST.EXE one two": START's own /W switch is not the program
 * name and must not leak the real name into the arguments. */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) char *__stdcall GetCommandLineA(void);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);

static unsigned slen(const char *s)
{
	unsigned n = 0;
	while (s[n])
		n++;
	return n;
}

static int ends(const char *s, const char *suf)
{
	unsigned a = slen(s), b = slen(suf), i;
	if (a < b)
		return 0;
	for (i = 0; i < b; i++)
		if ((s[a - b + i] & ~0x20) != (suf[i] & ~0x20) && s[a - b + i] != suf[i])
			return 0;
	return 1;
}

static int ends_at(const char *s, const char *p)
{
	unsigned i;
	for (i = 0; p[i]; i++)
		if (!s[i] || ((s[i] & ~0x20) != (p[i] & ~0x20)))
			return 0;
	return 1;
}

void __stdcall start(void)
{
	static const char ok[] = "ARGS OK\r\n", bad[] = "ARGS BAD\r\n";
	const char *c = GetCommandLineA();
	unsigned long w;
	int good = c && ends(c, "ARGTEST.EXE one two");
	unsigned i;

	/* the program name appears once, as argv[0], never again as an argument */
	for (i = 0; good && c[i]; i++)
		if (i && c[i - 1] != '\\' && ends_at(c + i, "ARGTEST.EXE"))
			good = 0;
	if (good)
		WriteFile(GetStdHandle((unsigned long)-11), ok, sizeof ok - 1, &w, 0);
	else
		WriteFile(GetStdHandle((unsigned long)-11), bad, sizeof bad - 1, &w, 0);
	ExitProcess(0);
}
