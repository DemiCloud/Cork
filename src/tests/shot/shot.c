/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* CORK.SHT test: run with CORK.SHT = "1 e". Presents one frame to the screen
 * DC, then checks that SHOT0001.PPM has the P6 header and full size. Prints
 * "SHT OK" or "SHT FAIL". (SHOTEND.PPM is checked by the Makefile.) */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) int __stdcall ReadFile(HANDLE, void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) HANDLE __stdcall CreateFileA(const char *, unsigned long, unsigned long, void *, unsigned long, unsigned long, HANDLE);
__declspec(dllimport) unsigned long __stdcall GetFileSize(HANDLE, unsigned long *);
__declspec(dllimport) int __stdcall CloseHandle(HANDLE);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);
__declspec(dllimport) HANDLE __stdcall GetDC(HANDLE);
__declspec(dllimport) int __stdcall PatBlt(HANDLE, int, int, int, int, unsigned long);

#define HDR "P6\n640 480\n255\n"

void __stdcall start(void)
{
	static const char ok[] = "SHT OK\r\n", bad[] = "SHT FAIL\r\n";
	char b[16];
	unsigned long n = 0, w, sz;
	int good = 0, i;
	HANDLE dc = GetDC(0), f;
	if (dc)
		PatBlt(dc, 0, 0, 100, 100, 0x00FF0062);	/* WHITENESS */
	f = CreateFileA("SHOT0001.PPM", 0x80000000, 1, 0, 3, 0, 0);
	if (f != (HANDLE)-1) {
		sz = GetFileSize(f, 0);
		ReadFile(f, b, 15, &n, 0);
		good = n == 15 && sz == 15 + 640 * 480 * 3;
		for (i = 0; good && i < 15; i++)
			good = b[i] == HDR[i];
		CloseHandle(f);
	}
	if (good)
		WriteFile(GetStdHandle((unsigned long)-11), ok, sizeof ok - 1, &w, 0);
	else
		WriteFile(GetStdHandle((unsigned long)-11), bad, sizeof bad - 1, &w, 0);
	ExitProcess(0);
}
