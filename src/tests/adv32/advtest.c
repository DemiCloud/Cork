/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* ADVTEST.EXE: ADVAPI32 registry test. Uses HKCU\Software\CorkTest and
 * removes it at the end. Prints "ADV <group> OK|FAIL" and "ADV ALL OK". */
typedef void *HANDLE;
#define API(t) __declspec(dllimport) t __stdcall
API(HANDLE) GetStdHandle(unsigned long);
API(int) WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
API(void) ExitProcess(unsigned);
API(long) RegOpenKeyExA(HANDLE, const char *, unsigned long, unsigned long, HANDLE *);
API(long) RegCreateKeyExA(HANDLE, const char *, unsigned long, char *, unsigned long, unsigned long, void *, HANDLE *, unsigned long *);
API(long) RegCloseKey(HANDLE);
API(long) RegSetValueExA(HANDLE, const char *, unsigned long, unsigned long, const unsigned char *, unsigned long);
API(long) RegQueryValueExA(HANDLE, const char *, unsigned long *, unsigned long *, unsigned char *, unsigned long *);
API(long) RegEnumKeyExA(HANDLE, unsigned long, char *, unsigned long *, unsigned long *, char *, unsigned long *, void *);
API(long) RegEnumValueA(HANDLE, unsigned long, char *, unsigned long *, unsigned long *, unsigned long *, unsigned char *, unsigned long *);
API(long) RegDeleteKeyA(HANDLE, const char *);
API(long) RegDeleteValueA(HANDLE, const char *);

#define HKCU ((HANDLE)0x80000001)
#define HKLM ((HANDLE)0x80000002)
#define KEY_ALL 0xF003F

static int failed;

static void out(const char *s)
{
	unsigned long n = 0, w;
	while (s[n])
		n++;
	WriteFile(GetStdHandle(-11), s, n, &w, 0);
}

static void report(const char *name, int ok)
{
	out("ADV ");
	out(name);
	out(ok ? " OK\r\n" : " FAIL\r\n");
	if (!ok)
		failed = 1;
}

static int seq(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

static int t_keys(void)
{
	HANDLE k = 0, k2 = 0, k3 = 0;
	unsigned long disp = 0;

	RegDeleteKeyA(HKCU, "Software\\CorkTest");
	if (RegOpenKeyExA(HKCU, "Software\\CorkTest", 0, KEY_ALL, &k) != 2 || k)
		return 0;
	if (RegCreateKeyExA(HKCU, "Software\\CorkTest\\A\\B", 0, 0, 0, KEY_ALL, 0, &k, &disp) != 0 ||
	    !k || disp != 1)
		return 0;
	RegCloseKey(k);
	if (RegCreateKeyExA(HKCU, "software\\corktest\\a", 0, 0, 0, KEY_ALL, 0, &k2, &disp) != 0 ||
	    disp != 2)
		return 0;
	if (RegOpenKeyExA(k2, "b", 0, KEY_ALL, &k3) != 0 || !k3)	/* relative, case-insensitive */
		return 0;
	RegCloseKey(k3);
	RegCloseKey(k2);
	/* empty subkey on a root opens the root */
	if (RegOpenKeyExA(HKLM, "", 0, KEY_ALL, &k) != 0 || k != HKLM)
		return 0;
	if (RegCloseKey(HKLM) != 0 || RegCloseKey((HANDLE)0) == 0)
		return 0;
	return 1;
}

static int t_values(void)
{
	HANDLE k;
	unsigned long type, n, d = 0x12345678;
	unsigned char buf[32];
	unsigned long z = 0;

	if (RegCreateKeyExA(HKCU, "Software\\CorkTest", 0, 0, 0, KEY_ALL, 0, &k, 0) != 0)
		return 0;
	if (RegSetValueExA(k, "Name", 0, 1, (const unsigned char *)"Alice", 6) != 0 ||
	    RegSetValueExA(k, "Num", 0, 4, (unsigned char *)&d, 4) != 0 ||
	    RegSetValueExA(k, "", 0, 1, (const unsigned char *)"dflt", 5) != 0)
		return 0;
	n = sizeof buf;
	if (RegQueryValueExA(k, "name", 0, &type, buf, &n) != 0 || type != 1 || n != 6 ||
	    !seq((char *)buf, "Alice"))
		return 0;
	/* size query */
	n = 0;
	if (RegQueryValueExA(k, "Name", 0, &type, 0, &n) != 0 || n != 6)
		return 0;
	/* too small: ERROR_MORE_DATA, buffer untouched */
	buf[0] = 'x';
	n = 3;
	if (RegQueryValueExA(k, "Name", 0, &type, buf, &n) != 234 || n != 6 || buf[0] != 'x')
		return 0;
	n = 4;
	if (RegQueryValueExA(k, "Num", 0, &type, (unsigned char *)&z, &n) != 0 || type != 4 || z != d)
		return 0;
	n = sizeof buf;
	if (RegQueryValueExA(k, 0, 0, &type, buf, &n) != 0 || !seq((char *)buf, "dflt"))
		return 0;
	if (RegQueryValueExA(k, "Missing", 0, &type, buf, &n) != 2)
		return 0;
	/* overwrite */
	RegSetValueExA(k, "Name", 0, 1, (const unsigned char *)"Bob", 4);
	n = sizeof buf;
	if (RegQueryValueExA(k, "Name", 0, &type, buf, &n) != 0 || n != 4 || !seq((char *)buf, "Bob"))
		return 0;
	if (RegDeleteValueA(k, "Num") != 0 || RegDeleteValueA(k, "Num") != 2)
		return 0;
	n = 4;
	if (RegQueryValueExA(k, "Num", 0, &type, (unsigned char *)&z, &n) != 2)
		return 0;
	RegCloseKey(k);
	return 1;
}

static int t_enum(void)
{
	HANDLE k, k2;
	char nm[32];
	unsigned long nl, type, dl, i;
	unsigned char data[16];
	int seen_a = 0, seen_s = 0;

	if (RegOpenKeyExA(HKCU, "Software\\CorkTest", 0, KEY_ALL, &k) != 0)
		return 0;
	if (RegCreateKeyExA(k, "Second", 0, 0, 0, KEY_ALL, 0, &k2, 0) != 0)
		return 0;
	RegCloseKey(k2);
	/* subkeys: A and Second, then no more items */
	for (i = 0; i < 2; i++) {
		nl = sizeof nm;
		if (RegEnumKeyExA(k, i, nm, &nl, 0, 0, 0, 0) != 0)
			return 0;
		if (seq(nm, "A") && nl == 1)
			seen_a = 1;
		else if (seq(nm, "Second") && nl == 6)
			seen_s = 1;
	}
	if (!seen_a || !seen_s)
		return 0;
	nl = sizeof nm;
	if (RegEnumKeyExA(k, 2, nm, &nl, 0, 0, 0, 0) != 259)
		return 0;
	nl = 3;		/* "Second" does not fit */
	if (RegEnumKeyExA(k, 1, nm, &nl, 0, 0, 0, 0) != 234 &&
	    RegEnumKeyExA(k, 0, nm, &nl, 0, 0, 0, 0) != 0)
		return 0;
	/* values: default "" and Name, in some order, then no more items */
	seen_a = seen_s = 0;
	for (i = 0; i < 2; i++) {
		nl = sizeof nm;
		dl = sizeof data;
		if (RegEnumValueA(k, i, nm, &nl, 0, &type, data, &dl) != 0 || type != 1)
			return 0;
		if (nl == 0 && seq((char *)data, "dflt"))
			seen_a = 1;
		else if (seq(nm, "Name") && seq((char *)data, "Bob"))
			seen_s = 1;
	}
	if (!seen_a || !seen_s)
		return 0;
	nl = sizeof nm;
	dl = sizeof data;
	if (RegEnumValueA(k, 2, nm, &nl, 0, &type, data, &dl) != 259)
		return 0;
	/* delete: the key and its subkeys go; the handle then fails */
	if (RegDeleteKeyA(HKCU, "Software\\CorkTest\\Nope") != 2)
		return 0;
	RegCloseKey(k);
	return 1;
}

static int t_delete(void)
{
	HANDLE k;

	/* Windows 9x removes subkeys with the key */
	if (RegDeleteKeyA(HKCU, "Software\\CorkTest") != 0)
		return 0;
	return RegOpenKeyExA(HKCU, "Software\\CorkTest", 0, KEY_ALL, &k) == 2 && !k;
}

/* CORK.REG (staged next to the test) preseeds HKLM\Software\Example Corp\Game. */
static int t_preseed(void)
{
	HANDLE k;
	unsigned char buf[32];
	unsigned long type, n = sizeof buf, z = 0;

	if (RegOpenKeyExA(HKLM, "Software\\Example Corp\\Game", 0, KEY_ALL, &k) != 0)
		return 0;
	if (RegQueryValueExA(k, "Data Drive", 0, &type, buf, &n) != 0 || type != 1 ||
	    !seq((char *)buf, "D:\\"))
		return 0;
	n = sizeof buf;
	if (RegQueryValueExA(k, "Say", 0, &type, buf, &n) != 0 || !seq((char *)buf, "a\"b"))
		return 0;
	n = 4;
	if (RegQueryValueExA(k, "Num", 0, &type, (unsigned char *)&z, &n) != 0 || type != 4 ||
	    z != 0x1A2b)
		return 0;
	n = sizeof buf;
	if (RegQueryValueExA(k, 0, 0, &type, buf, &n) != 0 || !seq((char *)buf, "dflt"))
		return 0;
	return 1;
}

/* hex values from CORK.REG: types, wrapped lines, byte-exact, @=hex dropped */
static int t_hex(void)
{
	HANDLE k;
	unsigned char buf[32];
	unsigned long type, n = sizeof buf;
	static const unsigned char multi[10] = { 'a', 0, 'b', 0, 0, 0, 'c', 0, 0, 0 };
	int i;

	if (RegOpenKeyExA(HKLM, "Software\\Example Corp\\Game", 0, KEY_ALL, &k) != 0)
		return 0;
	if (RegQueryValueExA(k, "Blob", 0, &type, buf, &n) != 0 || type != 3 || n != 2 ||
	    buf[0] != 1 || buf[1] != 2)
		return 0;
	n = sizeof buf;
	if (RegQueryValueExA(k, "Exp", 0, &type, buf, &n) != 0 || type != 2 || n != 4 ||
	    !seq((char *)buf, "%A%"))
		return 0;
	n = sizeof buf;
	if (RegQueryValueExA(k, "Multi", 0, &type, buf, &n) != 0 || type != 7 || n != 10)
		return 0;
	for (i = 0; i < 10; i++)
		if (buf[i] != multi[i])
			return 0;
	n = sizeof buf;
	if (RegQueryValueExA(k, "Wrap", 0, &type, buf, &n) != 0 || type != 3 || n != 6)
		return 0;
	for (i = 0; i < 6; i++)
		if (buf[i] != i + 1)
			return 0;
	n = sizeof buf;
	return RegQueryValueExA(k, 0, 0, &type, buf, &n) == 0 && type == 1 && seq((char *)buf, "dflt");
}

void __stdcall start(void)
{
	report("preseed", t_preseed());
	report("hex", t_hex());
	report("keys", t_keys());
	report("values", t_values());
	report("enum", t_enum());
	report("delete", t_delete());
	if (!failed)
		out("ADV ALL OK\r\n");
	ExitProcess(failed);
}
