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
API(HANDLE) CreateThread(void *, unsigned long, unsigned long (__stdcall *)(void *), void *, unsigned long, unsigned long *);
API(unsigned long) ResumeThread(HANDLE);
API(unsigned long) SuspendThread(HANDLE);
API(int) SetThreadPriority(HANDLE, int);
API(HANDLE) CreateMutexA(void *, int, const char *);
API(HANDLE) CreateEventA(void *, int, int, const char *);
API(HANDLE) CreateSemaphoreA(void *, long, long, const char *);
API(int) SetEvent(HANDLE);
API(int) ResetEvent(HANDLE);
API(int) ReleaseMutex(HANDLE);
API(int) ReleaseSemaphore(HANDLE, long, long *);
API(unsigned long) WaitForSingleObject(HANDLE, unsigned long);
API(unsigned long) WaitForMultipleObjects(unsigned long, const HANDLE *, int, unsigned long);
API(void) Sleep(unsigned long);
API(unsigned long) GetTickCount(void);
API(void) InitializeCriticalSection(void *);
API(void) EnterCriticalSection(void *);
API(void) LeaveCriticalSection(void *);
API(void) DeleteCriticalSection(void *);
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
int __cdecl _stricmp(const char *, const char *);
long __cdecl strtol(const char *, char **, int);
unsigned long __cdecl strtoul(const char *, char **, int);
void __cdecl qsort(void *, unsigned, unsigned, int (__cdecl *)(const void *, const void *));
int __cdecl _vsnprintf(char *, unsigned, const char *, __builtin_va_list);
char *__cdecl strstr(const char *, const char *);
void __cdecl _CIpow(void);
API(int) MulDiv(int, int, int);
API(long) InterlockedIncrement(long *);
API(long) InterlockedDecrement(long *);
API(unsigned long) TlsAlloc(void);
API(void *) TlsGetValue(unsigned long);
API(int) TlsSetValue(unsigned long, void *);
API(int) TlsFree(unsigned long);
API(void *) VirtualAlloc(void *, unsigned long, unsigned long, unsigned long);
API(int) VirtualFree(void *, unsigned long, unsigned long);
API(void) GetSystemInfo(void *);
API(int) GetLocaleInfoA(unsigned long, unsigned long, char *, int);
API(int) SystemTimeToFileTime(const void *, unsigned long *);
API(int) FileTimeToSystemTime(const unsigned long *, unsigned short *);
API(HANDLE) CreateFileMappingA(HANDLE, void *, unsigned long, unsigned long, unsigned long, const char *);
API(void *) MapViewOfFile(HANDLE, unsigned long, unsigned long, unsigned long, unsigned long);
API(int) UnmapViewOfFile(void *);
API(unsigned long) GetCurrentThreadId(void);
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
API(HANDLE) GetModuleHandleA(const char *);
API(unsigned long) GetModuleFileNameA(HANDLE, char *, unsigned long);
API(HANDLE) LoadLibraryA(const char *);
API(int) FreeLibrary(HANDLE);
API(void *) GetProcAddress(HANDLE, const char *);
API(void *) FindResourceA(HANDLE, const char *, const char *);
API(HANDLE) LoadResource(HANDLE, void *);
API(void *) LockResource(HANDLE);
API(unsigned long) SizeofResource(HANDLE, void *);
API(char *) GetCommandLineA(void);
API(HANDLE) GetCurrentProcess(void);
API(void) GetStartupInfoA(unsigned long *);
API(char *) GetEnvironmentStrings(void);
API(unsigned short *) GetEnvironmentStringsW(void);
API(int) FreeEnvironmentStringsA(char *);
API(int) FreeEnvironmentStringsW(unsigned short *);
API(int) SetEnvironmentVariableA(const char *, const char *);
API(unsigned long) GetEnvironmentVariableA(const char *, char *, unsigned long);
API(unsigned long) GetPrivateProfileStringA(const char *, const char *, const char *, char *, unsigned long, const char *);
API(unsigned) GetPrivateProfileIntA(const char *, const char *, int, const char *);
API(int) WritePrivateProfileStringA(const char *, const char *, const char *, const char *);
API(long) UnhandledExceptionFilter(void *);
typedef struct {
	unsigned short year, month, dow, day, hour, minute, second, ms;
} SYSTEMTIME;
API(void) GetLocalTime(SYSTEMTIME *);
API(void) GetSystemTime(SYSTEMTIME *);
API(unsigned long) GetTimeZoneInformation(void *);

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

API(unsigned long) WaitForSingleObjectEx(HANDLE, unsigned long, int);
API(int) SetConsoleCtrlHandler(void *, int);
API(HANDLE) LocalAlloc(unsigned, unsigned long);
API(void *) LocalLock(HANDLE);
API(int) LocalUnlock(HANDLE);
API(unsigned) LocalSize(HANDLE);
API(HANDLE) LocalReAlloc(HANDLE, unsigned long, unsigned);
API(HANDLE) LocalHandle(const void *);
API(HANDLE) LocalFree(HANDLE);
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

/* The main thread needs a Windows-sized stack (1 MB), not the 64K stub one. */
static int __attribute__((noinline)) deep(int n)
{
	volatile unsigned char frame[2048];
	frame[0] = (unsigned char)n;
	frame[2047] = (unsigned char)(n + 1);
	if (n > 0 && !deep(n - 1))
		return 0;
	return frame[0] == (unsigned char)n && frame[2047] == (unsigned char)(n + 1);
}

static int t_mainstack(void)
{
	return deep(150);	/* ~300 KB of stack */
}

/* FS points at a per-thread TEB: self pointer at fs:[0x18], SEH chain at
 * fs:[0] must not alias the real-mode vector table. */
static int t_teb(void)
{
	unsigned self, chain, old;
	__asm__ volatile ("movl %%fs:0x18, %0" : "=r"(self));
	if (self == 0)
		return 0;
	__asm__ volatile ("movl %%fs:0x0, %0" : "=r"(old));
	chain = 0x12345678;
	__asm__ volatile ("movl %0, %%fs:0x0" : : "r"(chain));
	if (*(volatile unsigned *)0 == chain)
		return 0;
	__asm__ volatile ("movl %0, %%fs:0x0" : : "r"(old));
	return 1;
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
	SetLastError(0);
	if (GetFileAttributesA("NOSUCHD\\X.TMP") != 0xFFFFFFFFul || GetLastError() != 3)
		return 0;
	SetLastError(0);
	if (CreateFileA("NOSUCHD\\X.TMP", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0) != INVALID_HANDLE_VALUE
	    || GetLastError() != 3)
		return 0;
	SetLastError(0);
	if (CreateFileA("NOSUCH.TMP", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0) != INVALID_HANDLE_VALUE
	    || GetLastError() != 2)
		return 0;
	SetLastError(0);
	if (CreateFileA("", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0) != INVALID_HANDLE_VALUE
	    || GetLastError() != 3)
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
	SetLastError(0);
	if (FindFirstFileA("NOSUCHD\\*.*", &fd) != INVALID_HANDLE_VALUE || GetLastError() != 3)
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

static int ieq(const char *a, const char *b)
{
	for (; *a && *b; a++, b++) {
		char x = *a, y = *b;
		if (x >= 'a' && x <= 'z')
			x -= 32;
		if (y >= 'a' && y <= 'z')
			y -= 32;
		if (x != y)
			return 0;
	}
	return *a == *b;
}

static int ends_with(const char *s, const char *suf)
{
	unsigned long n = 0, m = 0;
	while (s[n])
		n++;
	while (suf[m])
		m++;
	return n >= m && ieq(s + n - m, suf);
}

static int t_module(void)
{
	char b[300];
	unsigned long n;
	HANDLE k;
	if (!GetModuleHandleA(0))
		return 0;
	k = GetModuleHandleA("kernel32");
	if (!k || k != GetModuleHandleA("KERNEL32.DLL"))
		return 0;
	SetLastError(0);
	if (GetModuleHandleA("nosuch.dll") || GetLastError() != 126)
		return 0;
	n = GetModuleFileNameA(0, b, sizeof b);
	if (n < 12 || n != (unsigned long)lstrlenA(b))
		return 0;
	if (b[1] != ':' || b[2] != '\\' || !ends_with(b, "\\K32TEST.EXE"))
		return 0;
	if (GetModuleFileNameA(GetModuleHandleA(0), b, 5) != 4 || b[4])
		return 0;
	if (GetModuleHandleA("k32test.exe") != GetModuleHandleA(0))
		return 0;
	return 1;
}

typedef int (__stdcall *binop)(int, int);

static int t_loadlib(void)
{
	HANDLE h, h2;
	binop add;
	void *byord;
	h = LoadLibraryA("glib");
	if (!h || GetModuleHandleA("GLIB.DLL") != h || GetModuleHandleA("glib") != h)
		return 0;
	{
		char b[300];
		if (!GetModuleFileNameA(h, b, sizeof b) || !ends_with(b, "\\GLIB.DLL"))
			return 0;
	}
	add = (binop)GetProcAddress(h, "GlibAdd");
	byord = GetProcAddress(h, (const char *)5);
	if (!add || (void *)add != byord || add(40, 2) != 42)
		return 0;
	SetLastError(0);
	if (GetProcAddress(h, "NoSuchFn") || GetLastError() != 127)
		return 0;
	SetLastError(0);
	if (GetProcAddress(h, (const char *)77) || GetLastError() != 127)
		return 0;
	h2 = LoadLibraryA("GLIB.DLL");		/* refcount 2 */
	if (h2 != h || !FreeLibrary(h) || GetModuleHandleA("GLIB.DLL") != h)
		return 0;
	if (!FreeLibrary(h) || GetModuleHandleA("GLIB.DLL"))	/* detached */
		return 0;
	h = LoadLibraryA("glib.dll");		/* attaches again */
	if (!h || ((binop)GetProcAddress(h, "GlibAdd"))(1, 2) != 3)
		return 0;
	SetLastError(0);
	if (LoadLibraryA("nosuch") || GetLastError() != 126)
		return 0;
	return FreeLibrary(h);
}

static int t_getproc_k32(void)
{
	HANDLE k = LoadLibraryA("KERNEL32.DLL");
	unsigned long (__stdcall *gv)(void);
	if (!k)
		return 0;
	gv = (unsigned long (__stdcall *)(void))GetProcAddress(k, "GetVersion");
	if (!gv || gv() != GetVersion())
		return 0;
	SetLastError(0);
	if (GetProcAddress(k, "NoSuchKernelFn") || GetLastError() != 127)
		return 0;
	return FreeLibrary(k);
}

static int t_resource(void)
{
	void *r;
	HANDLE h;
	const char *p;
	SetLastError(0);
	r = FindResourceA(0, (const char *)100, (const char *)10);	/* RT_RCDATA */
	if (!r)
		return 0;
	h = LoadResource(0, r);
	p = LockResource(h);
	if (!p || SizeofResource(0, r) < 8 || p[0] != 'R' || p[7] != 'A')
		return 0;
	r = FindResourceA(GetModuleHandleA(0), "MYRES", "MYTYPE");
	if (!r)
		return 0;
	p = LockResource(LoadResource(0, r));
	if (!p || SizeofResource(0, r) != 6 || !eq(p, "NAMED"))
		return 0;
	r = FindResourceA(0, "myres", "mytype");	/* names compare case-insensitively */
	if (!r)
		return 0;
	SetLastError(0);
	if (FindResourceA(0, (const char *)101, (const char *)10) || !GetLastError())
		return 0;
	if (FindResourceA(0, (const char *)100, (const char *)99) || !GetLastError())
		return 0;
	return 1;
}

static int env_has(const char *want)
{
	char *e = GetEnvironmentStrings(), *p;
	int found = 0;
	if (!e)
		return 0;
	for (p = e; *p; p += lstrlenA(p) + 1)
		if (eq(p, want))
			found = 1;
	return FreeEnvironmentStringsA(e) && found;
}

static int envw_has(const char *want)
{
	unsigned short *e = GetEnvironmentStringsW(), *p;
	int found = 0;
	if (!e)
		return 0;
	for (p = e; *p;) {
		const unsigned short *q = p;
		const char *w = want;
		while (*q && *w && *q == (unsigned char)*w)
			q++, w++;
		if (!*q && !*w)
			found = 1;
		while (*p)
			p++;
		p++;
	}
	return FreeEnvironmentStringsW(e) && found;
}

static int t_env(void)
{
	char b[64];
	if (!SetEnvironmentVariableA("CORK_T", "hello"))
		return 0;
	if (GetEnvironmentVariableA("cork_t", b, sizeof b) != 5 || !eq(b, "hello"))
		return 0;
	if (GetEnvironmentVariableA("CORK_T", b, 3) != 6)
		return 0;
	if (!env_has("CORK_T=hello") || !envw_has("CORK_T=hello"))
		return 0;
	if (!SetEnvironmentVariableA("CORK_U", "two") || !SetEnvironmentVariableA("CORK_T", "x"))
		return 0;
	if (!env_has("CORK_T=x") || env_has("CORK_T=hello") || !env_has("CORK_U=two"))
		return 0;
	if (!SetEnvironmentVariableA("CORK_T", 0))
		return 0;
	SetLastError(0);
	if (GetEnvironmentVariableA("CORK_T", b, sizeof b) != 0 || env_has("CORK_T=x"))
		return 0;
	if (!envw_has("CORK_U=two"))
		return 0;
	return SetEnvironmentVariableA("CORK_U", 0) && !env_has("CORK_U=two");
}

static int list_is(const char *buf, unsigned long n, const char *want, unsigned long wn)
{
	unsigned long i;
	if (n != wn)
		return 0;
	for (i = 0; i <= wn; i++)
		if (buf[i] != want[i])
			return 0;
	return 1;
}

static int t_ini(void)
{
	const char *f = ".\\K32INI.TMP";
	char b[100];
	int ok = 0;
	DeleteFileA(f);
	if (GetPrivateProfileIntA("Sec", "N", 9, f) != 9)
		goto out;
	if (GetPrivateProfileStringA("Sec", "Key", "dflt", b, sizeof b, f) != 4 || !eq(b, "dflt"))
		goto out;
	if (!WritePrivateProfileStringA("Sec", "Key", "Val", f) ||
	    !WritePrivateProfileStringA("Sec", "N", "42", f) ||
	    !WritePrivateProfileStringA("Other", "a", "b", f))
		goto out;
	if (GetPrivateProfileStringA("sec", "KEY", "", b, sizeof b, f) != 3 || !eq(b, "Val"))
		goto out;
	if (GetPrivateProfileIntA("Sec", "N", 7, f) != 42 || GetPrivateProfileIntA("Sec", "M", 7, f) != 7)
		goto out;
	/* new key goes into its section, not the end of the file */
	if (!WritePrivateProfileStringA("Sec", "Third", "3", f))
		goto out;
	if (GetPrivateProfileStringA("Sec", 0, "", b, sizeof b, f) != 12 ||
	    !list_is(b, 12, "Key\0N\0Third\0", 12))
		goto out;
	if (GetPrivateProfileStringA(0, 0, "", b, sizeof b, f) != 10 ||
	    !list_is(b, 10, "Sec\0Other\0", 10))
		goto out;
	/* truncated list: size-2 characters, double NUL */
	if (GetPrivateProfileStringA("Sec", 0, "", b, 6, f) != 4 || b[4] || b[5])
		goto out;
	/* truncated value */
	if (GetPrivateProfileStringA("Sec", "Key", "", b, 3, f) != 2 || !eq(b, "Va"))
		goto out;
	/* replace, then delete a key */
	if (!WritePrivateProfileStringA("Sec", "key", "New", f) ||
	    GetPrivateProfileStringA("Sec", "Key", "", b, sizeof b, f) != 3 || !eq(b, "New"))
		goto out;
	if (!WritePrivateProfileStringA("Sec", "N", 0, f) ||
	    GetPrivateProfileIntA("Sec", "N", 5, f) != 5)
		goto out;
	if (GetPrivateProfileStringA("Other", "a", "", b, sizeof b, f) != 1)
		goto out;
	/* delete a section */
	if (!WritePrivateProfileStringA("Sec", 0, 0, f))
		goto out;
	if (GetPrivateProfileStringA("Sec", "Key", "gone", b, sizeof b, f) != 4)
		goto out;
	if (GetPrivateProfileStringA(0, 0, "", b, sizeof b, f) != 6 || !list_is(b, 6, "Other\0", 6))
		goto out;
	ok = 1;
out:
	DeleteFileA(f);
	return ok;
}

static int t_time(void)
{
	SYSTEMTIME a, b;
	unsigned char tz[172];
	GetLocalTime(&a);
	GetSystemTime(&b);
	if (a.year < 1980 || a.year > 2200 || a.month < 1 || a.month > 12 || a.day < 1 || a.day > 31)
		return 0;
	if (a.hour > 23 || a.minute > 59 || a.second > 59 || a.ms > 999 || a.dow > 6)
		return 0;
	if (b.year < 1980 || b.month < 1 || b.month > 12)
		return 0;
	return GetTimeZoneInformation(tz) != 0xFFFFFFFFul;
}

static int t_ext(void)
{
	long n = 5;
	unsigned long tls, si[9], ft[2];
	unsigned short st[8] = { 1970, 1, 4, 1, 0, 0, 0, 0 };
	char loc[8];
	unsigned char *p, *q;
	HANDLE m;
	if (MulDiv(10, 3, 4) != 8 || MulDiv(-10, 3, 4) != -8 || MulDiv(1, 1, 0) != -1)
		return 0;
	if (InterlockedIncrement(&n) != 6 || InterlockedDecrement(&n) != 5 || n != 5)
		return 0;
	tls = TlsAlloc();
	if (tls == 0xFFFFFFFFul || TlsGetValue(tls) != 0 || !TlsSetValue(tls, &n) || TlsGetValue(tls) != &n)
		return 0;
	TlsFree(tls);
	p = VirtualAlloc(0, 5000, 0x3000, 4);
	if (!p || ((unsigned long)p & 4095) || p[0] || p[4999])
		return 0;
	p[4999] = 1;
	if (!VirtualFree(p, 0, 0x8000))
		return 0;
	GetSystemInfo(si);
	if (si[1] != 4096 || si[7] != 0x10000)
		return 0;
	if (GetLocaleInfoA(0x409, 0x0E, loc, sizeof loc) != 2 || loc[0] != '.')
		return 0;
	if (!SystemTimeToFileTime(st, ft) || ft[1] != 0x019DB1DEul || ft[0] != 0xD53E8000ul)
		return 0;
	{
		unsigned short rt[8];
		int i;
		if (!FileTimeToSystemTime(ft, rt))
			return 0;
		for (i = 0; i < 8; i++)
			if (rt[i] != st[i])
				return 0;
	}
	m = CreateFileMappingA((HANDLE)-1, 0, 4, 0, 8192, 0);
	if (!m)
		return 0;
	q = MapViewOfFile(m, 2, 0, 0, 0);
	if (!q || q[0] || q[8191])
		return 0;
	q[10] = 7;
	CloseHandle(m);
	if (q[10] != 7 || !UnmapViewOfFile(q))
		return 0;
	return GetCurrentThreadId() != 0;
}

static int fmt(char *buf, int n, const char *f, ...)
{
	__builtin_va_list ap;
	int r;
	__builtin_va_start(ap, f);
	r = _vsnprintf(buf, n, f, ap);
	__builtin_va_end(ap);
	return r;
}

static int cmpint(const void *a, const void *b)
{
	return *(const int *)a - *(const int *)b;
}

static int same(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return *a == *b;
}

static double ci_pow(double x, double y)
{
	double r;
	__asm__ volatile ("fldl %1\n\tfldl %2\n\tcall *%3\n\tfstpl %0"
			  : "=m"(r) : "m"(x), "m"(y), "r"(_CIpow) : "memory", "cc", "eax", "ecx", "edx");
	return r;
}

static int t_crt(int step)
{
	char b[32], *e;
	int v[6] = { 5, -2, 9, 0, 3, 3 };
	switch (step) {
	case 0:
		return _stricmp("Abc", "aBC") == 0 && _stricmp("a", "b") < 0 && strstr("hello world", "o w") != 0 &&
		       strstr("abc", "zz") == 0;
	case 1:
		return strtol("  -123x", &e, 10) == -123 && *e == 'x' && strtol("0x1F", 0, 0) == 31 &&
		       strtoul("4294967295", 0, 10) == 0xFFFFFFFFul && strtoul("077", 0, 0) == 63;
	case 2:
		qsort(v, 6, 4, cmpint);
		return v[0] == -2 && v[1] == 0 && v[2] == 3 && v[5] == 9;
	case 3:
		return fmt(b, sizeof b, "%d|%5s|%-4x|%03u|%c", -7, "ab", 255, 5, 'z') == 19 &&
		       same(b, "-7|   ab|ff  |005|z");
	case 4:
		return fmt(b, 4, "abcdef") == -1 && fmt(b, sizeof b, "%.2f", 2.5) == 4 && same(b, "2.50");
	}
	return ci_pow(2.0, 10.0) == 1024.0 && ci_pow(-2.0, 3.0) == -8.0 && ci_pow(9.0, 0.5) == 3.0 &&
	       ci_pow(2.0, -1.0) == 0.5 && ci_pow(10.0, 0.0) == 1.0;
}

static int t_process(void)
{
	unsigned long si[17];
	const char *c = GetCommandLineA();
	int i, j, found = 0;
	if (!c || !*c)
		return 0;
	for (i = 0; c[i]; i++) {
		for (j = 0; "K32TEST"[j] && c[i + j]; j++)
			if ((c[i + j] & ~0x20) != "K32TEST"[j] && c[i + j] != "K32TEST"[j])
				break;
		if (!"K32TEST"[j])
			found = 1;
	}
	if (!found || !GetCurrentProcess())
		return 0;
	for (i = 0; i < 17; i++)
		si[i] = 0xAAAAAAAA;
	si[0] = 68;
	GetStartupInfoA(si);
	if (si[0] != 68)
		return 0;
	return UnhandledExceptionFilter(0) == 1;
}


static volatile unsigned cnt[3], stopf, shared;
static volatile double fsum[2];
static unsigned cs[6];

static unsigned long __stdcall spin_worker(void *p)
{
	unsigned i = (unsigned)p;
	while (!stopf)
		cnt[i]++;
	return 0;
}

static unsigned long __stdcall cs_worker(void *p)
{
	int i;
	(void)p;
	for (i = 0; i < 20000; i++) {
		unsigned v;
		EnterCriticalSection(cs);
		EnterCriticalSection(cs);
		v = shared;
		if ((i & 127) == 0) {
			unsigned k = 0;
			while (k < 3000)
				k++;
		}
		shared = v + 1;
		LeaveCriticalSection(cs);
		LeaveCriticalSection(cs);
	}
	cnt[2]++;
	return 0;
}

static unsigned long __stdcall fpu_worker(void *p)
{
	double x = 0;
	unsigned i, id = (unsigned)p;
	for (i = 0; i < 400000; i++)
		x += 0.5;
	fsum[id] = x;
	cnt[2]++;
	return 0;
}

static int t_thread(void)
{
	unsigned long tid;
	HANDLE a, b, m1, m2;
	unsigned t0;
	double y = 0;
	unsigned i;

	/* preemption: workers run while main spins without calling anything */
	stopf = 0;
	cnt[0] = cnt[1] = 0;
	a = CreateThread(0, 0, spin_worker, (void *)0, 0, &tid);
	b = CreateThread(0, 0, spin_worker, (void *)1, 0, 0);
	if (!a || !b || !tid)
		return 0;
	for (t0 = 0; t0 < 400000000u && (cnt[0] < 1000 || cnt[1] < 1000); t0++)
		;
	stopf = 1;
	if (cnt[0] < 1000 || cnt[1] < 1000)
		return 0;
	/* suspend/resume */
	stopf = 0;
	cnt[0] = 0;
	a = CreateThread(0, 0, spin_worker, (void *)0, 4, 0);
	if (!a)
		return 0;
	for (t0 = 0; t0 < 3000000u; t0++)
		;
	if (cnt[0] != 0)
		return 0;
	if (ResumeThread(a) != 1)
		return 0;
	for (t0 = 0; t0 < 400000000u && cnt[0] < 1000; t0++)
		;
	if (cnt[0] < 1000)
		return 0;
	if (SuspendThread(a) != 0)
		return 0;
	t0 = cnt[0];
	for (i = 0; i < 3000000u; i++)
		;
	if (cnt[0] - t0 > 100000000u)
		return 0;
	if (ResumeThread(a) != 1 || !SetThreadPriority(a, 1))
		return 0;
	stopf = 1;
	/* critical sections serialise a read-modify-write across threads */
	InitializeCriticalSection(cs);
	shared = 0;
	cnt[2] = 0;
	a = CreateThread(0, 0, cs_worker, 0, 0, 0);
	b = CreateThread(0, 0, cs_worker, 0, 0, 0);
	if (!a || !b)
		return 0;
	cs_worker(0);
	while (cnt[2] < 3)
		;
	if (shared != 60000)
		return 0;
	DeleteCriticalSection(cs);
	/* each thread keeps its own FPU state */
	cnt[2] = 0;
	a = CreateThread(0, 0, fpu_worker, (void *)0, 0, 0);
	b = CreateThread(0, 0, fpu_worker, (void *)1, 0, 0);
	if (!a || !b)
		return 0;
	for (i = 0; i < 400000; i++)
		y += 0.25;
	while (cnt[2] < 2)
		;
	if (fsum[0] != 200000.0 || fsum[1] != 200000.0 || y != 100000.0)
		return 0;
	/* mutex */
	SetLastError(0);
	m1 = CreateMutexA(0, 0, "K32TEST_MUTEX");
	if (!m1 || GetLastError() == 183)
		return 0;
	m2 = CreateMutexA(0, 0, "K32TEST_MUTEX");
	if (m2 != m1 || GetLastError() != 183)
		return 0;
	return CloseHandle(m1) != 0;
}

static HANDLE g_ev[3];

static unsigned long __stdcall sync_worker(void *p)
{
	unsigned long i, mode = (unsigned long)p;

	if (mode == 0) {		/* set event 0 after a delay */
		Sleep(30);
		SetEvent(g_ev[0]);
	} else if (mode == 1) {		/* take the mutex in ev[2], die holding it */
		WaitForSingleObject(g_ev[2], 5000);
		SetEvent(g_ev[0]);
		WaitForSingleObject(g_ev[1], 5000);	/* set by main */
	} else if (mode == 2) {		/* blocked on a semaphore, then count */
		if (WaitForSingleObject(g_ev[2], 5000) == 0)
			cnt[2]++;
	}
	for (i = 0; i < 1000; i++)
		;
	return 7;
}

#define TMO 258ul

static int t_sync(void)
{
	HANDLE ev, ae, sem, mx, th, h2[2];
	unsigned long t0, t1, tid;
	long prev;

	/* manual-reset event */
	ev = CreateEventA(0, 1, 0, 0);
	if (!ev || WaitForSingleObject(ev, 0) != TMO)
		return 0;
	if (!SetEvent(ev) || WaitForSingleObject(ev, 0) != 0 || WaitForSingleObject(ev, 0) != 0)
		return 0;
	if (!ResetEvent(ev) || WaitForSingleObject(ev, 0) != TMO)
		return 0;
	/* auto-reset event, initially set */
	ae = CreateEventA(0, 0, 1, 0);
	if (!ae || WaitForSingleObject(ae, 0) != 0 || WaitForSingleObject(ae, 0) != TMO)
		return 0;
	/* named event reports 183 on the second create */
	SetLastError(0);
	h2[0] = CreateEventA(0, 1, 0, "K32TEST_EVENT");
	if (!h2[0] || GetLastError() == 183)
		return 0;
	h2[1] = CreateEventA(0, 1, 0, "K32TEST_EVENT");
	if (!h2[1] || GetLastError() != 183)
		return 0;
	CloseHandle(h2[1]);
	CloseHandle(h2[0]);
	/* semaphore */
	sem = CreateSemaphoreA(0, 1, 2, 0);
	if (!sem || WaitForSingleObject(sem, 0) != 0 || WaitForSingleObject(sem, 0) != TMO)
		return 0;
	prev = -1;
	if (!ReleaseSemaphore(sem, 2, &prev) || prev != 0)
		return 0;
	SetLastError(0);
	if (ReleaseSemaphore(sem, 1, 0) || GetLastError() != 298)
		return 0;
	if (WaitForSingleObject(sem, 0) != 0 || WaitForSingleObject(sem, 0) != 0 ||
	    WaitForSingleObject(sem, 0) != TMO)
		return 0;
	/* mutex: recursive, not-owner error */
	mx = CreateMutexA(0, 1, 0);
	if (!mx || WaitForSingleObject(mx, 0) != 0)
		return 0;
	if (!ReleaseMutex(mx) || !ReleaseMutex(mx))
		return 0;
	SetLastError(0);
	if (ReleaseMutex(mx) || GetLastError() != 288)
		return 0;
	/* invalid handle */
	SetLastError(0);
	if (WaitForSingleObject((HANDLE)0, 0) != 0xFFFFFFFFul || GetLastError() != 6)
		return 0;
	/* multiple: any returns the index, all needs every one */
	h2[0] = ev;
	h2[1] = ae;
	SetEvent(ae);
	if (WaitForMultipleObjects(2, h2, 0, 0) != 1)
		return 0;
	if (WaitForMultipleObjects(2, h2, 1, 0) != TMO)
		return 0;
	SetEvent(ev);
	SetEvent(ae);
	if (WaitForMultipleObjects(2, h2, 1, 0) != 0 || WaitForSingleObject(ae, 0) != TMO)
		return 0;
	ResetEvent(ev);
	/* Sleep takes about the requested time */
	t0 = GetTickCount();
	Sleep(100);
	t1 = GetTickCount() - t0;
	if (t1 < 90 || t1 > 600)
		return 0;
	/* a thread sets an event while main blocks in the wait */
	g_ev[0] = ev;
	th = CreateThread(0, 0, sync_worker, (void *)0, 0, &tid);
	if (!th || WaitForSingleObject(ev, 5000) != 0)
		return 0;
	if (WaitForSingleObject(th, 5000) != 0)	/* thread handle signals at exit */
		return 0;
	CloseHandle(th);
	ResetEvent(ev);
	/* mutex held by another thread: timeout; when that thread dies, abandoned */
	g_ev[1] = ae;
	ResetEvent(ae);
	g_ev[2] = CreateMutexA(0, 0, 0);
	th = CreateThread(0, 0, sync_worker, (void *)1, 0, 0);
	if (!th || WaitForSingleObject(ev, 5000) != 0)	/* worker owns the mutex now */
		return 0;
	if (WaitForSingleObject(g_ev[2], 20) != TMO)
		return 0;
	SetEvent(ae);
	if (WaitForSingleObject(th, 5000) != 0)
		return 0;
	if (WaitForSingleObject(g_ev[2], 0) != 0x80)
		return 0;
	ReleaseMutex(g_ev[2]);
	CloseHandle(g_ev[2]);
	/* two threads blocked on one semaphore each get one release */
	cnt[2] = 0;
	g_ev[2] = CreateSemaphoreA(0, 0, 4, 0);
	th = CreateThread(0, 0, sync_worker, (void *)2, 0, 0);
	h2[0] = CreateThread(0, 0, sync_worker, (void *)2, 0, 0);
	if (!th || !h2[0])
		return 0;
	Sleep(20);
	if (cnt[2] != 0)
		return 0;
	ReleaseSemaphore(g_ev[2], 2, 0);
	if (WaitForSingleObject(th, 5000) != 0 || WaitForSingleObject(h2[0], 5000) != 0)
		return 0;
	return cnt[2] == 2;
}

static int t_local(void)
{
	HANDLE ev = CreateEventA(0, 1, 1, 0), h;
	unsigned char *p;
	int i;

	if (WaitForSingleObjectEx(ev, 0, 1) != 0 || !SetConsoleCtrlHandler(0, 1))
		return 0;
	h = LocalAlloc(0x40, 16);
	if (!h || !(p = LocalLock(h)) || LocalHandle(p) != h || LocalSize(h) < 16)
		return 0;
	for (i = 0; i < 16; i++)
		if (p[i])
			return 0;
	for (i = 0; i < 16; i++)
		p[i] = (unsigned char)(i + 1);
	LocalUnlock(h);
	h = LocalReAlloc(h, 64, 0x42);
	if (!h || LocalSize(h) < 64)
		return 0;
	p = LocalLock(h);
	for (i = 0; i < 16; i++)
		if (p[i] != i + 1)
			return 0;
	for (i = 16; i < 64; i++)
		if (p[i])
			return 0;
	return LocalFree(h) == 0;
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
	report("mainstack", t_mainstack());
	report("teb", t_teb());
	report("file", t_file_rw());
	report("filedispo", t_file_dispo());
	report("filenames", t_file_names());
	report("find", t_find());
	report("curdir", t_curdir());
	report("fullpath", t_fullpath());
	report("drive", t_drive());
	report("module", t_module());
	report("loadlib", t_loadlib());
	report("getproc", t_getproc_k32());
	report("resource", t_resource());
	report("env", t_env());
	report("ini", t_ini());
	report("time", t_time());
	report("ext", t_ext());
	report("crt-str", t_crt(0));
	report("crt-strtol", t_crt(1));
	report("crt-qsort", t_crt(2));
	report("crt-printf", t_crt(3));
	report("crt-printf2", t_crt(4));
	report("crt-pow", t_crt(5));
	report("process", t_process());
	report("thread", t_thread());
	report("sync", t_sync());
	report("local", t_local());
	if (!failed)
		out("K32 ALL OK\r\n");
	ExitProcess(failed);
}
