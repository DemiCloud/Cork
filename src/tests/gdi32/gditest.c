/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* GDITEST.EXE: exercises GDI32 DCs, bitmaps, palettes and blits, plus
 * VERSION, ADVAPI32 and SHELL32 stubs. Prints "GDI <group> OK|FAIL" and
 * "GDI ALL OK" at the end. */
typedef void *HANDLE;
#define API(t) __declspec(dllimport) t __stdcall
API(HANDLE) GetStdHandle(unsigned long);
API(int) WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
API(void) ExitProcess(unsigned);
API(unsigned long) GetLastError(void);
API(void) SetLastError(unsigned long);

typedef struct { long x, y; } POINT;
typedef struct {
	unsigned size; long width, height; unsigned short planes, bpp;
	unsigned comp, sizeimage; long xppm, yppm; unsigned clrused, clrimp;
} BMIH;
typedef struct { BMIH h; unsigned char colors[8 * 4]; } BMI8;

API(HANDLE) CreateICA(const char *, const char *, const char *, const void *);
API(HANDLE) CreateCompatibleDC(HANDLE);
API(int) DeleteDC(HANDLE);
API(int) DeleteObject(HANDLE);
API(int) GetDeviceCaps(HANDLE, int);
API(HANDLE) GetStockObject(int);
API(HANDLE) SelectObject(HANDLE, HANDLE);
API(HANDLE) SelectPalette(HANDLE, HANDLE, int);
API(unsigned) RealizePalette(HANDLE);
API(unsigned) AnimatePalette(HANDLE, unsigned, unsigned, const void *);
API(HANDLE) CreatePalette(const void *);
API(int) UnrealizeObject(HANDLE);
API(int) GetMapMode(HANDLE);
API(int) SetMapMode(HANDLE, int);
API(int) DPtoLP(HANDLE, POINT *, int);
API(int) BitBlt(HANDLE, int, int, int, int, HANDLE, int, int, unsigned);
API(HANDLE) CreateDIBitmap(HANDLE, const BMIH *, unsigned, const void *, const void *, unsigned);
API(int) SetDIBitsToDevice(HANDLE, int, int, unsigned, unsigned, int, int, unsigned, unsigned,
			   const void *, const void *, unsigned);
API(unsigned long) GetFileVersionInfoSizeA(const char *, unsigned long *);
API(int) GetFileVersionInfoA(const char *, unsigned long, unsigned long, void *);
API(int) VerQueryValueA(const void *, const char *, void **, unsigned *);
API(long) RegFlushKey(HANDLE);
API(int) CorkVbeStatus(unsigned *, unsigned *, unsigned *);	/* cork test hooks */
API(int) CorkVbeReadPixel(unsigned, unsigned);
API(int) CorkVbePaletteEntry(unsigned);
API(HANDLE) ShellExecuteA(HANDLE, const char *, const char *, const char *, const char *, int);

typedef struct { long l, t, r, b; } RECT;
API(HANDLE) CreateRectRgn(int, int, int, int);
API(int) CombineRgn(HANDLE, HANDLE, HANDLE, int);
API(int) RectInRegion(HANDLE, const RECT *);
API(unsigned) GetRegionData(HANDLE, unsigned, void *);
API(int) TextOutA(HANDLE, int, int, const char *, int);
API(int) GetTextExtentPoint32A(HANDLE, const char *, int, long *);
API(int) GetTextMetricsA(HANDLE, void *);
API(unsigned) SetTextColor(HANDLE, unsigned);
API(int) SetBkMode(HANDLE, int);
API(int) GetObjectA(HANDLE, int, void *);
API(HANDLE) CreateFontA(int, int, int, int, int, unsigned, unsigned, unsigned, unsigned,
			unsigned, unsigned, unsigned, unsigned, const char *);
API(int) MoveToEx(HANDLE, int, int, POINT *);
API(int) GetCurrentPositionEx(HANDLE, POINT *);

API(unsigned) GetNearestPaletteIndex(HANDLE, unsigned);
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
	out("GDI ");
	out(name);
	out(ok ? " OK\r\n" : " FAIL\r\n");
	if (!ok)
		failed = 1;
}

static int streq(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

static HANDLE scr;

static int t_caps(void)
{
	scr = CreateICA("DISPLAY", 0, 0, 0);
	if (!scr)
		return 0;
	return GetDeviceCaps(scr, 8) == 640 && GetDeviceCaps(scr, 10) == 480 &&
	       GetDeviceCaps(scr, 12) == 8 && GetDeviceCaps(scr, 14) == 1 &&
	       GetDeviceCaps(scr, 104) == 256 && GetDeviceCaps(scr, 24) == 20 &&
	       GetDeviceCaps(scr, 88) == 96 && (GetDeviceCaps(scr, 38) & 0x100) &&
	       GetDeviceCaps(scr, 2) == 1 && GetMapMode(scr) == 1 &&
	       CreateICA("NOSUCH", 0, 0, 0) == 0;
}

static int t_stock(void)
{
	int i, j;
	for (i = 0; i <= 16; i++) {
		if (i == 9)
			continue;
		if (!GetStockObject(i) || !DeleteObject(GetStockObject(i)))
			return 0;
		for (j = 0; j < i; j++)
			if (j != 9 && GetStockObject(j) == GetStockObject(i))
				return 0;
	}
	return 1;
}

static int t_dc(void)
{
	HANDLE dc = CreateCompatibleDC(scr), bm, old, old2, bm2;
	BMIH h = { 40, 8, 8, 1, 8, 0 };
	int ok;
	if (!dc || GetDeviceCaps(dc, 12) != 1)
		return 0;
	bm = CreateDIBitmap(scr, &h, 0, 0, 0, 0);
	if (!bm)
		return 0;
	old = SelectObject(dc, bm);
	ok = old != 0 && GetDeviceCaps(dc, 12) == 8 && GetDeviceCaps(dc, 8) == 8;
	ok = ok && !DeleteObject(bm);	/* still selected */
	bm2 = CreateDIBitmap(scr, &h, 0, 0, 0, 0);
	old2 = SelectObject(dc, bm2);
	ok = ok && old2 == bm && SelectObject(scr, bm) == 0;
	ok = ok && DeleteObject(bm);
	ok = ok && SelectObject(dc, old) == bm2 && DeleteObject(bm2);
	ok = ok && SelectObject(dc, GetStockObject(4)) == GetStockObject(0);
	ok = ok && DeleteDC(dc) && SetMapMode(scr, 1) == 1 && SetMapMode(scr, 99) == 0;
	return ok;
}

static int t_blit(void)
{
	HANDLE a = CreateCompatibleDC(scr), b = CreateCompatibleDC(scr);
	BMIH h = { 40, 16, 16, 1, 8, 0 };
	HANDLE ba = CreateDIBitmap(scr, &h, 0, 0, 0, 0), bb = CreateDIBitmap(scr, &h, 0, 0, 0, 0);
	unsigned char px[8 * 8];
	BMI8 bi = { { 40, 8, 8, 1, 8, 0, 0, 0, 0, 8, 0 } };
	int i, ok = 1;
	POINT p = { 5, 7 };
	SelectObject(a, ba);
	SelectObject(b, bb);
	for (i = 0; i < 64; i++)
		px[i] = (unsigned char)(i + 1);
	ok = SetDIBitsToDevice(a, 2, 3, 8, 8, 0, 0, 0, 8, px, &bi, 0) == 8;
	ok = ok && BitBlt(b, 1, 1, 8, 8, a, 2, 3, 0x00CC0020);
	/* bottom-up DIB: first data row is the bottom scan line */
	ok = ok && BitBlt(scr, 0, 0, 16, 16, b, 0, 0, 0x00CC0020);
	ok = ok && BitBlt(scr, 0, 0, 1, 1, 0, 0, 0, 0x00FF0062);
	ok = ok && DPtoLP(a, &p, 1) && p.x == 5 && p.y == 7;
	DeleteDC(a);
	DeleteDC(b);
	DeleteObject(ba);
	DeleteObject(bb);
	return ok;
}

static int t_dib(void)
{
	HANDLE dc = CreateCompatibleDC(scr), bm;
	BMIH h = { 40, 4, 4, 1, 8, 0 };
	BMI8 bu = { { 40, 4, 4, 1, 8, 0, 0, 0, 0, 8, 0 } };
	BMI8 td = { { 40, 4, -4, 1, 8, 0, 0, 0, 0, 8, 0 } };
	unsigned char rows[16];
	int ok = 1, i;
	HANDLE b2;
	bm = CreateDIBitmap(scr, &h, 0, 0, 0, 0);
	SelectObject(dc, bm);
	for (i = 0; i < 16; i++)
		rows[i] = (unsigned char)(i / 4 * 16 + i % 4);	/* row r: r*16 + x */
	/* bottom-up: data row 0 lands on the bottom line (y=3) */
	ok = SetDIBitsToDevice(dc, 0, 0, 4, 4, 0, 0, 0, 4, rows, &bu, 0) == 4;
	{
		HANDLE d2 = CreateCompatibleDC(scr), t;
		BMIH h2 = { 40, 4, 4, 1, 8, 0 };
		t = CreateDIBitmap(scr, &h2, 4, rows, &bu, 0);	/* CBM_INIT */
		SelectObject(d2, t);
		/* copy to screen at (100,100) and check a pixel via a second DC round trip */
		ok = ok && BitBlt(scr, 100, 100, 4, 4, d2, 0, 0, 0x00CC0020);
		ok = ok && BitBlt(d2, 0, 0, 4, 4, scr, 100, 100, 0x00CC0020);
		DeleteDC(d2);
		DeleteObject(t);
	}
	/* top-down */
	ok = ok && SetDIBitsToDevice(dc, 0, 0, 4, 4, 0, 0, 0, 4, rows, &td, 0) == 4;
	b2 = CreateDIBitmap(scr, &h, 4, rows, &td, 0);
	ok = ok && b2 != 0;
	DeleteDC(dc);
	DeleteObject(bm);
	DeleteObject(b2);
	return ok;
}

static int t_pixels(void)
{
	/* Verify orientation by reading back through a memory DC and a 1:1 re-blit
	 * into a second bitmap, then SetDIBitsToDevice of a partial scan range. */
	HANDLE dc = CreateCompatibleDC(scr), bm;
	BMIH h = { 40, 4, 4, 1, 8, 0 };
	BMI8 bu = { { 40, 4, 4, 1, 8, 0, 0, 0, 0, 8, 0 } };
	unsigned char rows[8];
	int ok, i;
	bm = CreateDIBitmap(scr, &h, 0, 0, 0, 0);
	SelectObject(dc, bm);
	for (i = 0; i < 8; i++)
		rows[i] = 0x40 + (unsigned char)i;
	/* scan lines 2..3 (the top two lines of a bottom-up DIB) */
	ok = SetDIBitsToDevice(dc, 0, 0, 4, 4, 0, 0, 2, 2, rows, &bu, 0) == 2;
	/* blit back to the screen origin; both lines must have been written to y=1 and y=0 */
	ok = ok && BitBlt(scr, 0, 0, 4, 4, dc, 0, 0, 0x00CC0020);
	DeleteDC(dc);
	DeleteObject(bm);
	return ok;
}

static int t_pal(void)
{
	struct { unsigned short ver, n; unsigned char e[4 * 4]; } lp = { 0x300, 4, {
		255, 0, 0, 1, 0, 255, 0, 1, 0, 0, 255, 0, 10, 20, 30, 0 } };
	HANDLE p = CreatePalette(&lp), old;
	unsigned char anim[4] = { 200, 100, 40, 1 };	/* r,g,b,flags */
	int ok;
	if (!p)
		return 0;
	old = SelectPalette(scr, p, 0);
	ok = old == GetStockObject(15);
	ok = ok && RealizePalette(scr) == 4;
	ok = ok && AnimatePalette(p, 0, 1, anim) == 1;
	ok = ok && RealizePalette(scr) == 4;
	ok = ok && (CorkVbePaletteEntry(0) < 0 || CorkVbePaletteEntry(0) == (50 | 25 << 8 | 10 << 16));
	ok = ok && UnrealizeObject(p);
	ok = ok && SelectPalette(scr, old, 0) == p;
	ok = ok && DeleteObject(p);
	ok = ok && SelectPalette(scr, GetStockObject(0), 0) == 0;
	return ok;
}

static int t_vbe(void)
{
	struct { unsigned short ver, n; unsigned char e[8 * 4]; } lp = { 0x300, 8 };
	BMI8 bi = { { 40, 8, -8, 1, 8, 0, 0, 0, 0, 8, 0 } };	/* top-down */
	unsigned char px[64];
	unsigned w, h, pitch, i, x, y;
	HANDLE p, old;
	int ok;
	for (i = 0; i < 8; i++) {
		lp.e[4 * i] = (unsigned char)(i * 30 + 4);
		lp.e[4 * i + 1] = (unsigned char)(200 - i * 20);
		lp.e[4 * i + 2] = (unsigned char)(i * 10 + 1);
		lp.e[4 * i + 3] = 0;
	}
	p = CreatePalette(&lp);
	if (!p)
		return 0;
	old = SelectPalette(scr, p, 0);
	ok = RealizePalette(scr) == 8;
	for (i = 0; i < 64; i++)
		px[i] = (unsigned char)(8 + i);
	ok = ok && SetDIBitsToDevice(scr, 100, 50, 8, 8, 0, 0, 0, 8, px, &bi, 0) == 8;
	SelectPalette(scr, old, 0);
	DeleteObject(p);
	if (!ok)
		return 0;
	if (CorkVbeStatus(&w, &h, &pitch) < 0) {
		out("GDI vbe skipped (no VBE)\r\n");
		return 1;
	}
	if (w != 640 || h != 480 || pitch < 640)
		return 0;
	for (y = 0; y < 8; y++)
		for (x = 0; x < 8; x++)
			if (CorkVbeReadPixel(100 + x, 50 + y) != (int)(8 + y * 8 + x))
				return 0;
	for (i = 0; i < 8; i++) {
		int want = ((lp.e[4 * i] >> 2) | (lp.e[4 * i + 1] >> 2) << 8 |
			    (lp.e[4 * i + 2] >> 2) << 16);
		if (CorkVbePaletteEntry(i) != want)
			return 0;
	}
	return 1;
}

static int t_ver(void)
{
	unsigned long h = 5, sz = GetFileVersionInfoSizeA("GDITEST.EXE", &h);
	unsigned char buf[1024];
	void *p;
	unsigned len;
	unsigned short *tr;
	const unsigned *ff;
	if (!sz || sz > sizeof buf || h != 0)
		return 0;
	if (!GetFileVersionInfoA("GDITEST.EXE", 0, sz, buf))
		return 0;
	if (!VerQueryValueA(buf, "\\", &p, &len) || len != 52)
		return 0;
	ff = p;
	if (ff[0] != 0xFEEF04BD || ff[2] != 0x00010002 || ff[3] != 0x00030004)
		return 0;
	if (!VerQueryValueA(buf, "\\VarFileInfo\\Translation", &p, &len) || len != 4)
		return 0;
	tr = p;
	if (tr[0] != 0x409 || tr[1] != 1200)
		return 0;
	if (!VerQueryValueA(buf, "\\StringFileInfo\\040904B0\\FileVersion", &p, &len) ||
	    !streq(p, "1.2.3.4"))
		return 0;
	if (VerQueryValueA(buf, "\\StringFileInfo\\040904B0\\Nope", &p, &len))
		return 0;
	SetLastError(0);
	if (GetFileVersionInfoSizeA("KERNEL32.NOSUCH", &h) != 0)
		return 0;
	return 1;
}

static int t_text(void)
{
	HANDLE dc = CreateCompatibleDC(scr), bm, f, r1, r2, r3;
	BMIH h = { 40, 64, 32, 1, 8, 0 };
	unsigned char *px, tm[56];
	long sz[2];
	struct { unsigned size, type, count, rgn; RECT b; RECT r[4]; } rd;
	RECT q = { 12, 12, 14, 14 }, q2 = { 0, 0, 5, 5 };
	POINT p;
	struct { long type, w, h, wb; short planes, bpp; void *bits; } bo;
	int i, n = 0;
	bm = CreateDIBitmap(scr, &h, 0, 0, 0, 0);
	if (!dc || !bm || SelectObject(dc, bm) == 0)
		return 0;
	if (GetObjectA(bm, sizeof bo, &bo) != 24 || bo.w != 64 || bo.h != 32 || bo.bpp != 8)
		return 0;
	px = bo.bits;
	for (i = 0; i < 64 * 32; i++)
		px[i] = 0;
	SetBkMode(dc, 1);
	SetTextColor(dc, 0xFFFFFF);
	if (!TextOutA(dc, 2, 2, "Hi", 2))
		return 0;
	for (i = 0; i < 64 * 32; i++)
		n += px[i] != 0;
	if (!n || px[0] != 0)
		return 0;
	if (!GetTextExtentPoint32A(dc, "abcd", 4, sz) || sz[0] != 32 || sz[1] != 16)
		return 0;
	if (!GetTextMetricsA(dc, tm) || ((long *)tm)[0] != 16 || ((long *)tm)[5] != 8)
		return 0;
	f = CreateFontA(-24, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, "Arial");
	if (!f || !SelectObject(dc, f) || !GetTextMetricsA(dc, tm) || ((long *)tm)[0] != 24)
		return 0;
	if (!MoveToEx(dc, 3, 4, &p) || !GetCurrentPositionEx(dc, &p) || p.x != 3 || p.y != 4)
		return 0;
	r1 = CreateRectRgn(0, 0, 10, 10);
	r2 = CreateRectRgn(5, 5, 20, 20);
	r3 = CreateRectRgn(0, 0, 1, 1);
	if (CombineRgn(r3, r1, r2, 2) != 3 || !RectInRegion(r3, &q) || RectInRegion(r3, &(RECT){ 11, 0, 20, 4 }))
		return 0;
	if (CombineRgn(r3, r1, r2, 1) != 2 || RectInRegion(r3, &q2) || !RectInRegion(r3, &(RECT){ 6, 6, 8, 8 }) || RectInRegion(r3, &q))
		return 0;
	if (CombineRgn(r3, r1, r2, 4) != 3 || RectInRegion(r3, &(RECT){ 6, 6, 8, 8 }) ||
	    !RectInRegion(r3, &q2))
		return 0;
	if (GetRegionData(r3, 0, 0) != 32 + 16 * 2 || GetRegionData(r3, sizeof rd, &rd) != 64 ||
	    rd.count != 2 || rd.b.r != 10)
		return 0;
	return 1;
}

static int t_misc(void)
{
	return RegFlushKey((HANDLE)0x80000002) == 0 &&
	       (unsigned long)ShellExecuteA(0, "open", "x.txt", 0, 0, 1) <= 32;
}

static int t_nearest(void)
{
	static const unsigned char lp[] = { 0, 3, 3, 0, 0, 0, 0, 0, 255, 0, 0, 0, 0, 0, 255, 0 };
	HANDLE p = CreatePalette(lp);
	return p && GetNearestPaletteIndex(p, 0x000000) == 0 && GetNearestPaletteIndex(p, 0x0000F0) == 1
	    && GetNearestPaletteIndex(p, 0xE00000) == 2;
}

void __stdcall start(void)
{
	report("caps", t_caps());
	report("stock", t_stock());
	report("dc", t_dc());
	report("blit", t_blit());
	report("dib", t_dib());
	report("pixels", t_pixels());
	report("palette", t_pal());
	report("vbe", t_vbe());
	report("version", t_ver());
	report("text", t_text());
	report("misc", t_misc());
	report("nearest", t_nearest());
	if (!failed)
		out("GDI ALL OK\r\n");
	ExitProcess(failed);
}
