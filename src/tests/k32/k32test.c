/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* K32TEST.EXE: exercises KERNEL32 heap, global memory, error, string, locale
 * and file functions. Prints "K32 <group> OK|FAIL" and "K32 ALL OK" at the end. */
typedef void *HANDLE;
#define API(t) __declspec(dllimport) t __stdcall
API(HANDLE) GetStdHandle(unsigned long);
API(int) WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
API(void) ExitProcess(unsigned);
API(HANDLE) HeapCreate(unsigned long, unsigned long, unsigned long);
API(int) HeapDestroy(HANDLE);
API(void *) HeapAlloc(HANDLE, unsigned long, unsigned long);
API(void *) HeapReAlloc(HANDLE, unsigned long, void *, unsigned long);
API(unsigned long) HeapSize(HANDLE, unsigned long, const void *);
API(int) HeapFree(HANDLE, unsigned long, void *);
API(HANDLE) GlobalAlloc(unsigned, unsigned long);
API(void *) GlobalLock(HANDLE);
API(int) GlobalUnlock(HANDLE);
API(HANDLE) GlobalFree(HANDLE);
API(unsigned long) GetLastError(void);
API(void) SetLastError(unsigned long);
API(unsigned long) GetVersion(void);
API(int) MultiByteToWideChar(unsigned, unsigned long, const char *, int, unsigned short *, int);
API(int) WideCharToMultiByte(unsigned, unsigned long, const unsigned short *, int, char *, int, const char *, int *);
API(int) CompareStringA(unsigned long, unsigned long, const char *, int, const char *, int);
API(int) CompareStringW(unsigned long, unsigned long, const unsigned short *, int, const unsigned short *, int);
API(int) LCMapStringA(unsigned long, unsigned long, const char *, int, char *, int);
API(int) GetStringTypeW(unsigned long, const unsigned short *, int, unsigned short *);
API(int) lstrlenA(const char *);
API(int) lstrcmpiA(const char *, const char *);
API(unsigned) GetACP(void);
API(unsigned) GetOEMCP(void);
API(HANDLE) CreateFileA(const char *, unsigned long, unsigned long, void *, unsigned long, unsigned long, HANDLE);
API(int) ReadFile(HANDLE, void *, unsigned long, unsigned long *, void *);
API(int) CloseHandle(HANDLE);
API(unsigned long) SetFilePointer(HANDLE, long, long *, unsigned long);
API(int) SetEndOfFile(HANDLE);
API(int) FlushFileBuffers(HANDLE);
API(unsigned long) GetFileType(HANDLE);
API(unsigned long) GetFileAttributesA(const char *);
API(int) DeleteFileA(const char *);
API(int) MoveFileA(const char *, const char *);
API(unsigned long) GetCurrentDirectoryA(unsigned long, char *);
API(int) SetCurrentDirectoryA(const char *);
API(unsigned long) GetFullPathNameA(const char *, unsigned long, char *, char **);
API(unsigned long) SearchPathA(const char *, const char *, const char *, unsigned long, char *, char **);
typedef struct {
	unsigned long attr, ct[2], at[2], mt[2], size_hi, size_lo, res0, res1;
	char name[260], alt[14];
} FIND_DATA;
API(HANDLE) FindFirstFileA(const char *, FIND_DATA *);
API(int) FindNextFileA(HANDLE, FIND_DATA *);
API(int) FindClose(HANDLE);
API(int) GetDiskFreeSpaceA(const char *, unsigned long *, unsigned long *, unsigned long *, unsigned long *);
API(unsigned) GetDriveTypeA(const char *);
API(int) GetVolumeInformationA(const char *, char *, unsigned long, unsigned long *, unsigned long *, unsigned long *, char *, unsigned long);

#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define GENERIC_READ 0x80000000ul
#define GENERIC_WRITE 0x40000000ul
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5

#define HEAP_ZERO_MEMORY 8
#define GMEM_FIXED 0
#define GMEM_MOVEABLE 2
#define GMEM_ZEROINIT 0x40
#define LOCALE_USER_DEFAULT 0x400
#define NORM_IGNORECASE 1
#define LCMAP_LOWERCASE 0x100
#define LCMAP_UPPERCASE 0x200
#define CT_CTYPE1 1
#define C1_UPPER 1
#define C1_LOWER 2
#define C1_DIGIT 4
#define C1_SPACE 8

static int failed;

static void out(const char *s)
{
	unsigned long w, n = 0;
	while (s[n])
		n++;
	WriteFile(GetStdHandle((unsigned long)-11), s, n, &w, 0);
}

static void report(const char *name, int ok)
{
	out("K32 ");
	out(name);
	out(ok ? " OK\r\n" : " FAIL\r\n");
	if (!ok)
		failed = 1;
}

static int eq(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

static int zeroed(const unsigned char *p, unsigned long n)
{
	unsigned long i;
	for (i = 0; i < n; i++)
		if (p[i])
			return 0;
	return 1;
}

static unsigned rng = 12345;
static unsigned rnd(void)
{
	rng = rng * 1103515245u + 12345u;
	return (rng >> 16) & 0x7FFF;
}

static int t_heap(void)
{
	HANDLE h = HeapCreate(0, 0x10000, 0);
	unsigned char *p, *q;
	unsigned long i;
	if (!h)
		return 0;
	p = HeapAlloc(h, 0, 100);
	if (!p || ((unsigned long)p & 7) || HeapSize(h, 0, p) < 100)
		return 0;
	for (i = 0; i < 100; i++)
		p[i] = (unsigned char)(i * 7 + 1);
	q = HeapReAlloc(h, 0, p, 5000);
	if (!q || HeapSize(h, 0, q) < 5000)
		return 0;
	for (i = 0; i < 100; i++)
		if (q[i] != (unsigned char)(i * 7 + 1))
			return 0;
	if (!HeapFree(h, 0, q))
		return 0;
	/* dirty a block, free it, then expect zeros from HEAP_ZERO_MEMORY */
	p = HeapAlloc(h, 0, 256);
	if (!p)
		return 0;
	for (i = 0; i < 256; i++)
		p[i] = 0xAA;
	HeapFree(h, 0, p);
	p = HeapAlloc(h, HEAP_ZERO_MEMORY, 256);
	if (!p || !zeroed(p, 256) || HeapSize(h, 0, p) < 256)
		return 0;
	q = HeapReAlloc(h, HEAP_ZERO_MEMORY, p, 1024);
	if (!q || !zeroed(q, 1024))
		return 0;
	HeapFree(h, 0, q);
	return HeapDestroy(h) != 0;
}

#define NA 1000
static int t_heap_stress(void)
{
	static unsigned char *ptr[NA];
	static unsigned sz[NA], order[NA];
	HANDLE h = HeapCreate(0, 0, 0);
	unsigned i, j, k;
	unsigned char *big;
	if (!h)
		return 0;
	for (i = 0; i < NA; i++) {
		sz[i] = 16 + rnd() % 1400;
		ptr[i] = HeapAlloc(h, 0, sz[i]);
		if (!ptr[i])
			return 0;
		for (j = 0; j < sz[i]; j++)
			ptr[i][j] = (unsigned char)(i + j);
		order[i] = i;
	}
	for (i = NA - 1; i > 0; i--) {
		j = rnd() % (i + 1);
		k = order[i], order[i] = order[j], order[j] = k;
	}
	for (i = 0; i < NA; i++) {
		k = order[i];
		for (j = 0; j < sz[k]; j++)
			if (ptr[k][j] != (unsigned char)(k + j))
				return 0;
		if (!HeapFree(h, 0, ptr[k]))
			return 0;
	}
	big = HeapAlloc(h, 0, 700 * 1024);
	if (!big)
		return 0;
	big[0] = 1;
	big[700 * 1024 - 1] = 2;
	HeapFree(h, 0, big);
	/* repeated cycles must not leak */
	for (i = 0; i < 2000; i++) {
		unsigned char *a = HeapAlloc(h, 0, 100000);
		if (!a)
			return 0;
		a[0] = a[99999] = 1;
		HeapFree(h, 0, a);
	}
	return 1;
}

static int t_heap_big(void)
{
	HANDLE h = HeapCreate(0, 0, 0);
	unsigned long n = 3ul * 1024 * 1024 + 123, i;
	unsigned char *p = HeapAlloc(h, 0, n);
	if (!p || HeapSize(h, 0, p) < n)
		return 0;
	for (i = 0; i < n; i += 4096)
		p[i] = (unsigned char)(i >> 12);
	p[n - 1] = 0x5A;
	for (i = 0; i < n; i += 4096)
		if (p[i] != (unsigned char)(i >> 12))
			return 0;
	if (p[n - 1] != 0x5A)
		return 0;
	return HeapFree(h, 0, p) != 0;
}

static int t_heap_size(void)
{
	HANDLE h = HeapCreate(0, 0, 0);
	void *p = HeapAlloc(h, 0, 37);
	return p && HeapSize(h, 0, p) == 37;
}

static int t_global(void)
{
	HANDLE g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 300);
	unsigned char *p;
	int i;
	if (!g)
		return 0;
	p = GlobalLock(g);
	if (!p || !zeroed(p, 300))
		return 0;
	for (i = 0; i < 300; i++)
		p[i] = (unsigned char)i;
	GlobalUnlock(g);
	p = GlobalLock(g);
	for (i = 0; i < 300; i++)
		if (p[i] != (unsigned char)i)
			return 0;
	GlobalUnlock(g);
	if (GlobalFree(g) != 0)
		return 0;
	g = GlobalAlloc(GMEM_FIXED, 64);
	if (!g)
		return 0;
	((char *)g)[63] = 1;
	return GlobalFree(g) == 0;
}

static int t_lasterror(void)
{
	SetLastError(0x1234);
	if (GetLastError() != 0x1234)
		return 0;
	SetLastError(0);
	return GetLastError() == 0;
}

static int t_version(void)
{
	unsigned long v = GetVersion();
	return (v & 0xFF) >= 4 && (v & 0x80000000ul);	/* Windows 9x */
}

static int t_codepage(void)
{
	return GetACP() != 0 && GetOEMCP() != 0;
}

static int t_mbwc(void)
{
	static const char s[] = "Hello, K32!";
	unsigned short w[32];
	char back[32];
	int n, i;
	n = MultiByteToWideChar(0, 0, s, -1, 0, 0);
	if (n != 12)
		return 0;
	n = MultiByteToWideChar(0, 0, s, -1, w, 32);
	if (n != 12 || w[0] != 'H' || w[10] != '!' || w[11] != 0)
		return 0;
	n = WideCharToMultiByte(0, 0, w, -1, 0, 0, 0, 0);
	if (n != 12)
		return 0;
	n = WideCharToMultiByte(0, 0, w, -1, back, 32, 0, 0);
	if (n != 12 || !eq(back, s))
		return 0;
	/* explicit length, no terminator */
	for (i = 0; i < 32; i++)
		back[i] = 'x';
	n = MultiByteToWideChar(0, 0, "abc", 3, w, 32);
	if (n != 3 || w[2] != 'c')
		return 0;
	/* too-small buffer fails */
	SetLastError(0);
	if (MultiByteToWideChar(0, 0, s, -1, w, 4) != 0)
		return 0;
	return GetLastError() == 122;	/* ERROR_INSUFFICIENT_BUFFER */
}

static int t_compare(void)
{
	static const unsigned short a[] = { 'a', 'b', 'c', 0 };
	static const unsigned short b[] = { 'A', 'B', 'D', 0 };
	if (CompareStringA(LOCALE_USER_DEFAULT, 0, "abc", -1, "abc", -1) != 2)
		return 0;
	if (CompareStringA(LOCALE_USER_DEFAULT, 0, "abc", -1, "abd", -1) != 1)
		return 0;
	if (CompareStringA(LOCALE_USER_DEFAULT, 0, "abd", -1, "abc", -1) != 3)
		return 0;
	if (CompareStringA(LOCALE_USER_DEFAULT, NORM_IGNORECASE, "ABC", -1, "abc", -1) != 2)
		return 0;
	if (CompareStringA(LOCALE_USER_DEFAULT, 0, "ab", -1, "abc", -1) != 1)
		return 0;
	if (CompareStringA(LOCALE_USER_DEFAULT, 0, "abcdef", 3, "abc", -1) != 2)
		return 0;
	if (CompareStringW(LOCALE_USER_DEFAULT, 0, a, -1, a, -1) != 2)
		return 0;
	if (CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE, a, -1, b, -1) != 1)
		return 0;
	return CompareStringW(LOCALE_USER_DEFAULT, 0, b, -1, a, -1) != 0;
}

static int t_lcmap(void)
{
	char o[32];
	if (LCMapStringA(LOCALE_USER_DEFAULT, LCMAP_UPPERCASE, "Hello 1z", -1, o, 32) != 9
	    || !eq(o, "HELLO 1Z"))
		return 0;
	if (LCMapStringA(LOCALE_USER_DEFAULT, LCMAP_LOWERCASE, "Hello 1Z", -1, o, 32) != 9
	    || !eq(o, "hello 1z"))
		return 0;
	return LCMapStringA(LOCALE_USER_DEFAULT, LCMAP_UPPERCASE, "abc", -1, 0, 0) == 4;
}

static int t_stringtype(void)
{
	static const unsigned short s[] = { 'A', 'b', '5', ' ' };
	unsigned short t[4];
	if (!GetStringTypeW(CT_CTYPE1, s, 4, t))
		return 0;
	return (t[0] & C1_UPPER) && !(t[0] & C1_LOWER)
	    && (t[1] & C1_LOWER) && (t[2] & C1_DIGIT) && (t[3] & C1_SPACE);
}

static int t_lstr(void)
{
	return lstrlenA("") == 0 && lstrlenA("hello") == 5
	    && lstrcmpiA("Hello", "hELLO") == 0
	    && lstrcmpiA("abc", "abd") < 0 && lstrcmpiA("abd", "abc") > 0
	    && lstrcmpiA("ab", "abc") < 0;
}

#define F1 "K32T1.TMP"
#define F2 "K32T2.TMP"

static int t_file_rw(void)
{
	static unsigned char wbuf[70000], rbuf[70000];
	HANDLE h;
	unsigned long n, i, pos;
	DeleteFileA(F1);
	h = CreateFileA(F1, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	/* a second CREATE_NEW must fail with ERROR_FILE_EXISTS */
	SetLastError(0);
	if (CreateFileA(F1, GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0) != INVALID_HANDLE_VALUE
	    || GetLastError() != 80)
		return 0;
	if (GetFileType(h) != 1)
		return 0;
	for (i = 0; i < sizeof wbuf; i++)
		wbuf[i] = (unsigned char)(i * 13 + (i >> 8));
	if (!WriteFile(h, wbuf, sizeof wbuf, &n, 0) || n != sizeof wbuf)
		return 0;
	if (SetFilePointer(h, 0, 0, 1) != sizeof wbuf)
		return 0;
	if (SetFilePointer(h, 0, 0, 0) != 0)
		return 0;
	if (!ReadFile(h, rbuf, sizeof rbuf, &n, 0) || n != sizeof rbuf)
		return 0;
	for (i = 0; i < sizeof wbuf; i++)
		if (rbuf[i] != wbuf[i])
			return 0;
	/* read at EOF: success, zero bytes */
	if (!ReadFile(h, rbuf, 10, &n, 0) || n != 0)
		return 0;
	/* seek relative and read a slice */
	if (SetFilePointer(h, 100, 0, 0) != 100)
		return 0;
	if (SetFilePointer(h, -50, 0, 1) != 50)
		return 0;
	if (!ReadFile(h, rbuf, 20, &n, 0) || n != 20 || rbuf[0] != wbuf[50] || rbuf[19] != wbuf[69])
		return 0;
	if (SetFilePointer(h, -10, 0, 2) != sizeof wbuf - 10)
		return 0;
	if (!ReadFile(h, rbuf, 100, &n, 0) || n != 10 || rbuf[9] != wbuf[sizeof wbuf - 1])
		return 0;
	/* truncate to 1000 bytes */
	if (SetFilePointer(h, 1000, 0, 0) != 1000 || !SetEndOfFile(h))
		return 0;
	if (SetFilePointer(h, 0, 0, 2) != 1000)
		return 0;
	if (!FlushFileBuffers(h))
		return 0;
	if (!CloseHandle(h))
		return 0;
	/* closed handle is invalid now */
	SetLastError(0);
	if (CloseHandle(h) || GetLastError() != 6)
		return 0;
	/* reopen read-only, contents survive */
	h = CreateFileA(F1, GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	pos = SetFilePointer(h, 0, 0, 2);
	if (pos != 1000 || SetFilePointer(h, 0, 0, 0) != 0)
		return 0;
	if (!ReadFile(h, rbuf, 2000, &n, 0) || n != 1000 || rbuf[999] != wbuf[999])
		return 0;
	CloseHandle(h);
	return 1;
}

static int t_file_dispo(void)
{
	HANDLE h;
	unsigned long n;
	char c;
	SetLastError(0);
	if (CreateFileA("NOSUCH.TMP", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0) != INVALID_HANDLE_VALUE
	    || GetLastError() != 2)
		return 0;
	/* OPEN_ALWAYS on existing sets ERROR_ALREADY_EXISTS but succeeds */
	SetLastError(0);
	h = CreateFileA(F1, GENERIC_READ, 0, 0, OPEN_ALWAYS, 0, 0);
	if (h == INVALID_HANDLE_VALUE || GetLastError() != 183)
		return 0;
	CloseHandle(h);
	/* CREATE_ALWAYS truncates */
	SetLastError(0);
	h = CreateFileA(F1, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
	if (h == INVALID_HANDLE_VALUE || GetLastError() != 183)
		return 0;
	if (!WriteFile(h, "abcdef", 6, &n, 0) || n != 6)
		return 0;
	CloseHandle(h);
	/* TRUNCATE_EXISTING empties */
	h = CreateFileA(F1, GENERIC_WRITE, 0, 0, TRUNCATE_EXISTING, 0, 0);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	if (SetFilePointer(h, 0, 0, 2) != 0)
		return 0;
	CloseHandle(h);
	/* OPEN_ALWAYS creates a missing file */
	DeleteFileA(F2);
	SetLastError(99);
	h = CreateFileA(F2, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_ALWAYS, 0, 0);
	if (h == INVALID_HANDLE_VALUE || GetLastError() == 183)
		return 0;
	WriteFile(h, "xyz", 3, &n, 0);
	SetFilePointer(h, 1, 0, 0);
	if (!ReadFile(h, &c, 1, &n, 0) || n != 1 || c != 'y')
		return 0;
	CloseHandle(h);
	DeleteFileA(F2);
	return 1;
}

static int t_file_names(void)
{
	HANDLE h;
	unsigned long n;
	DeleteFileA(F1);
	DeleteFileA(F2);
	h = CreateFileA(F1, GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	WriteFile(h, "data", 4, &n, 0);
	CloseHandle(h);
	if (GetFileAttributesA(F1) == 0xFFFFFFFFul || (GetFileAttributesA(F1) & 0x10))
		return 0;
	SetLastError(0);
	if (GetFileAttributesA("NOSUCH.TMP") != 0xFFFFFFFFul || GetLastError() != 2)
		return 0;
	if (!(GetFileAttributesA("C:\\") & 0x10))
		return 0;
	if (!MoveFileA(F1, F2))
		return 0;
	if (GetFileAttributesA(F1) != 0xFFFFFFFFul || GetFileAttributesA(F2) == 0xFFFFFFFFul)
		return 0;
	/* renaming onto an existing file fails */
	h = CreateFileA(F1, GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0);
	CloseHandle(h);
	if (MoveFileA(F1, F2))
		return 0;
	if (!DeleteFileA(F1) || !DeleteFileA(F2))
		return 0;
	SetLastError(0);
	if (DeleteFileA(F2) || GetLastError() != 2)
		return 0;
	/* '/' separators are accepted */
	return GetFileAttributesA("C:/") == 0x10;
}

static int t_find(void)
{
	FIND_DATA fd;
	HANDLE h;
	int count = 0, found = 0;
	h = FindFirstFileA("*.BIN", &fd);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	do {
		if (lstrcmpiA(fd.name, "LOADER.BIN") == 0) {
			found = 1;
			if (fd.size_lo == 0 || fd.size_hi != 0 || (fd.attr & 0x10) || fd.mt[1] == 0)
				return 0;
		}
	} while (FindNextFileA(h, &fd));
	if (GetLastError() != 18 || !found)
		return 0;
	if (!FindClose(h))
		return 0;
	h = FindFirstFileA("*.*", &fd);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	do {
		count++;
	} while (FindNextFileA(h, &fd));
	FindClose(h);
	if (count < 4)
		return 0;
	SetLastError(0);
	if (FindFirstFileA("NOSUCH.*", &fd) != INVALID_HANDLE_VALUE || GetLastError() != 2)
		return 0;
	h = FindFirstFileA("C:\\LOADER.BIN", &fd);
	if (h == INVALID_HANDLE_VALUE || lstrcmpiA(fd.name, "LOADER.BIN") != 0)
		return 0;
	return FindClose(h) != 0;
}

static int t_curdir(void)
{
	char a[300], b[300];
	unsigned long n = GetCurrentDirectoryA(300, a);
	if (n < 3 || n != (unsigned long)lstrlenA(a) || a[1] != ':' || a[2] != '\\')
		return 0;
	if (GetCurrentDirectoryA(2, b) != n + 1)
		return 0;
	if (!SetCurrentDirectoryA(a))
		return 0;
	GetCurrentDirectoryA(300, b);
	if (!eq(a, b))
		return 0;
	if (!SetCurrentDirectoryA("C:\\"))
		return 0;
	GetCurrentDirectoryA(300, b);
	if (!eq(b, "C:\\"))
		return 0;
	SetLastError(0);
	if (SetCurrentDirectoryA("C:\\NO\\SUCH\\DIR") || GetLastError() != 3)
		return 0;
	return SetCurrentDirectoryA(a) != 0;
}

static int t_fullpath(void)
{
	char b[300], cwd[300];
	char *fp;
	unsigned long n;
	n = GetFullPathNameA("C:\\a\\..\\b\\.\\c.txt", 300, b, &fp);
	if (n != 10 || !eq(b, "C:\\b\\c.txt") || fp != b + 5 || !eq(fp, "c.txt"))
		return 0;
	n = GetFullPathNameA("c:/x/y/", 300, b, &fp);
	if (!eq(b, "C:\\x\\y\\") || fp != 0)
		return 0;
	GetCurrentDirectoryA(300, cwd);
	n = GetFullPathNameA("foo.txt", 300, b, &fp);
	if (n < 10 || !eq(fp, "foo.txt") || fp != b + n - 7 || fp[-1] != '\\')
		return 0;
	if (fp - b == 3)
		fp[0] = 0;	/* root: keep the backslash */
	else
		fp[-1] = 0;
	if (!eq(b, cwd))
		return 0;
	if (GetFullPathNameA("\\q\\..\\..\\z", 300, b, &fp) != 4 || !eq(b + 2, "\\z"))
		return 0;
	if (GetFullPathNameA("C:\\verylongname.ext", 5, b, &fp) != 20)
		return 0;
	/* SearchPath finds a file in the current directory */
	n = SearchPathA(0, "LOADER", ".BIN", 300, b, &fp);
	if (n == 0 || !eq(fp, "LOADER.BIN"))
		return 0;
	SetLastError(0);
	return SearchPathA(0, "NOSUCH.BIN", 0, 300, b, &fp) == 0 && GetLastError() == 2;
}

static int t_drive(void)
{
	unsigned long spc, bps, fr, tot, serial, maxc, fl;
	char label[40], fs[20];
	if (GetDriveTypeA("C:\\") != 3)
		return 0;
	if (GetDriveTypeA(0) != 3)
		return 0;
	if (GetDriveTypeA("Q:\\") != 1)
		return 0;
	if (!GetDiskFreeSpaceA("C:\\", &spc, &bps, &fr, &tot))
		return 0;
	if (spc == 0 || bps == 0 || tot == 0 || fr > tot)
		return 0;
	if (!GetVolumeInformationA("C:\\", label, 40, &serial, &maxc, &fl, fs, 20))
		return 0;
	if (!eq(fs, "FAT") || maxc == 0)
		return 0;
	SetLastError(0);
	return !GetVolumeInformationA("Q:\\", 0, 0, 0, 0, 0, 0, 0) && GetLastError() == 3;
}

void __stdcall start(void)
{
	report("heap", t_heap());
	report("heapstress", t_heap_stress());
	report("heapbig", t_heap_big());
	report("heapsize", t_heap_size());
	report("global", t_global());
	report("lasterror", t_lasterror());
	report("version", t_version());
	report("codepage", t_codepage());
	report("mbwc", t_mbwc());
	report("compare", t_compare());
	report("lcmap", t_lcmap());
	report("stringtype", t_stringtype());
	report("lstr", t_lstr());
	report("file", t_file_rw());
	report("filedispo", t_file_dispo());
	report("filenames", t_file_names());
	report("find", t_find());
	report("curdir", t_curdir());
	report("fullpath", t_fullpath());
	report("drive", t_drive());
	if (!failed)
		out("K32 ALL OK\r\n");
	ExitProcess(failed);
}
