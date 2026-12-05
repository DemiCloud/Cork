/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* U32TEST.EXE: exercises USER32 windows, messages, metrics and cursors.
 * Prints "U32 <group> OK|FAIL" and "U32 ALL OK" at the end. */
typedef void *HANDLE;
#define API(t) __declspec(dllimport) t __stdcall
API(HANDLE) GetStdHandle(unsigned long);
API(int) WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
API(void) ExitProcess(unsigned);
API(unsigned long) GetLastError(void);

typedef struct { long x, y; } POINT;
typedef struct { long left, top, right, bottom; } RECT;
typedef struct { HANDLE hwnd; unsigned message, wParam; long lParam; unsigned time; POINT pt; } MSG;
typedef long (__stdcall *WNDPROC)(HANDLE, unsigned, unsigned, long);
typedef struct {
	unsigned style; WNDPROC proc; int cbCls, cbWnd; HANDLE inst, icon, cursor, brush;
	const char *menu, *cls;
} WNDCLASS;

API(unsigned short) RegisterClassA(const WNDCLASS *);
API(HANDLE) CreateWindowExA(unsigned, const char *, const char *, unsigned, int, int, int, int, HANDLE, HANDLE, HANDLE, void *);
API(int) DestroyWindow(HANDLE);
API(long) DefWindowProcA(HANDLE, unsigned, unsigned, long);
API(long) SendMessageA(HANDLE, unsigned, unsigned, long);
API(int) PeekMessageA(MSG *, HANDLE, unsigned, unsigned, unsigned);
API(long) DispatchMessageA(const MSG *);
API(int) TranslateMessage(const MSG *);
API(int) ShowWindow(HANDLE, int);
API(int) UpdateWindow(HANDLE);
API(int) InvalidateRect(HANDLE, const RECT *, int);
API(int) GetWindowRect(HANDLE, RECT *);
API(int) GetClientRect(HANDLE, RECT *);
API(int) ClientToScreen(HANDLE, POINT *);
API(int) ScreenToClient(HANDLE, POINT *);
API(int) AdjustWindowRect(RECT *, unsigned, int);
API(int) MoveWindow(HANDLE, int, int, int, int, int);
API(int) SetWindowPos(HANDLE, HANDLE, int, int, int, int, unsigned);
API(HANDLE) FindWindowA(const char *, const char *);
API(int) GetSystemMetrics(int);
API(HANDLE) BeginPaint(HANDLE, void *);
API(HANDLE) GetDC(HANDLE);
API(int) ReleaseDC(HANDLE, HANDLE);
API(int) GetDeviceCaps(HANDLE, int);
API(int) EndPaint(HANDLE, const void *);
API(HANDLE) SetFocus(HANDLE);
API(HANDLE) GetFocus(void);
API(HANDLE) GetActiveWindow(void);
API(HANDLE) SetCapture(HANDLE);
API(int) ReleaseCapture(void);
API(int) ShowCursor(int);
API(HANDLE) SetCursor(HANDLE);
API(HANDLE) LoadCursorA(HANDLE, const char *);
API(int) GetCursorPos(POINT *);
API(int) SetCursorPos(int, int);
API(int) GetKeyboardState(unsigned char *);
API(short) GetKeyState(int);
API(void) CorkInjectScancode(unsigned);  /* cork test hook */
API(int) MessageBoxA(HANDLE, const char *, const char *, unsigned);
API(long) DialogBoxParamA(HANDLE, const char *, HANDLE, void *, long);
API(int) GetWindowPlacement(HANDLE, unsigned *);

API(int) SetRect(RECT *, int, int, int, int);
API(int) OffsetRect(RECT *, int, int);
API(int) IntersectRect(RECT *, const RECT *, const RECT *);
API(int) PtInRect(const RECT *, POINT);
int __cdecl wsprintfA(char *, const char *, ...);
API(long) GetWindowLongA(HANDLE, int);
API(long) SetWindowLongA(HANDLE, int, long);
API(int) SetPropA(HANDLE, const char *, HANDLE);
API(HANDLE) GetPropA(HANDLE, const char *);
API(HANDLE) RemovePropA(HANDLE, const char *);
API(int) SetWindowTextA(HANDLE, const char *);
API(int) GetWindowTextA(HANDLE, char *, int);
API(int) GetWindowTextLengthA(HANDLE);
API(int) IsWindow(HANDLE);
API(int) IsWindowEnabled(HANDLE);
API(int) EnableWindow(HANDLE, int);
API(long) CallWindowProcA(WNDPROC, HANDLE, unsigned, unsigned, long);
API(int) PostMessageA(HANDLE, unsigned, unsigned, long);
API(HANDLE) GetModuleHandleA(const char *);
API(HANDLE) LoadIconA(HANDLE, const char *);
API(int) DrawIcon(HANDLE, int, int, HANDLE);
API(int) DrawIconEx(HANDLE, int, int, HANDLE, int, int, unsigned, HANDLE, unsigned);
API(int) DestroyIcon(HANDLE);
API(HANDLE) CreateCompatibleDC(HANDLE);
API(int) DeleteDC(HANDLE);
API(int) DeleteObject(HANDLE);
API(HANDLE) SelectObject(HANDLE, HANDLE);
API(HANDLE) CreateDIBSection(HANDLE, const void *, unsigned, void **, HANDLE, unsigned);

#define WS_OVERLAPPEDWINDOW 0x00CF0000u
#define WS_POPUP 0x80000000u
API(unsigned) RegisterWindowMessageA(const char *);
static int failed;
static int n_create, n_paint, n_destroy, n_user, n_ncdestroy;

static void out(const char *s)
{
	unsigned long w, n = 0;
	while (s[n])
		n++;
	WriteFile(GetStdHandle((unsigned long)-11), s, n, &w, 0);
}

static void report(const char *name, int ok)
{
	out("U32 ");
	out(name);
	out(ok ? " OK\r\n" : " FAIL\r\n");
	if (!ok)
		failed = 1;
}

static long __stdcall wp(HANDLE h, unsigned msg, unsigned w, long l)
{
	switch (msg) {
	case 1: n_create++; return 0;
	case 2: n_destroy++; return 0;
	case 0x82: n_ncdestroy++; return DefWindowProcA(h, msg, w, l);
	case 0x0F: {
		char ps[64];
		n_paint++;
		BeginPaint(h, ps);
		EndPaint(h, ps);
		return 0;
	}
	case 0x400: n_user++; return (long)w + l;
	}
	return DefWindowProcA(h, msg, w, l);
}

static long __stdcall wp_fail(HANDLE h, unsigned msg, unsigned w, long l)
{
	if (msg == 1)
		return -1;
	return DefWindowProcA(h, msg, w, l);
}

static const WNDCLASS cls = { 0, wp, 0, 0, 0, 0, 0, 0, 0, "U32Class" };

static int t_class(void)
{
	WNDCLASS bad = cls;
	WNDCLASS f = cls;
	if (!RegisterClassA(&cls))
		return 0;
	if (RegisterClassA(&bad) != 0)
		return 0;
	f.proc = wp_fail;
	f.cls = "U32Fail";
	if (!RegisterClassA(&f))
		return 0;
	if (CreateWindowExA(0, "U32Fail", "x", 0, 0, 0, 10, 10, 0, 0, 0, 0) != 0)
		return 0;
	return CreateWindowExA(0, "NoSuchClass", "x", 0, 0, 0, 10, 10, 0, 0, 0, 0) == 0;
}

static HANDLE win;

static int t_create(void)
{
	RECT r;
	POINT p;
	win = CreateWindowExA(0, "U32Class", "Title", WS_OVERLAPPEDWINDOW, 10, 20, 200, 100, 0, 0, 0, 0);
	if (!win || (unsigned long)win < 0x1000 || n_create != 1)
		return 0;
	GetWindowRect(win, &r);
	if (r.left != 10 || r.top != 20 || r.right != 210 || r.bottom != 120)
		return 0;
	GetClientRect(win, &r);
	if (r.left || r.top || r.right >= 200 || r.right < 180 || r.bottom >= 100 || r.bottom < 60)
		return 0;
	p.x = 0; p.y = 0;
	ClientToScreen(win, &p);
	if (p.x <= 10 || p.y <= 20)
		return 0;
	ScreenToClient(win, &p);
	if (p.x != 0 || p.y != 0)
		return 0;
	MoveWindow(win, 0, 0, 300, 200, 0);
	GetWindowRect(win, &r);
	if (r.right != 300 || r.bottom != 200)
		return 0;
	SetWindowPos(win, 0, 5, 6, 0, 0, 1 | 4);
	GetWindowRect(win, &r);
	if (r.left != 5 || r.top != 6 || r.right != 305)
		return 0;
	return 1;
}

static int t_adjust(void)
{
	RECT r = { 0, 0, 100, 100 };
	AdjustWindowRect(&r, WS_POPUP, 0);
	if (r.left != 0 || r.right != 100 || r.top != 0 || r.bottom != 100)
		return 0;
	AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, 0);
	return r.left < 0 && r.top < r.left && r.right > 100 && r.bottom > 100;
}

static int t_metrics(void)
{
	return GetSystemMetrics(0) == 640 && GetSystemMetrics(1) == 480 && GetSystemMetrics(2) == 16 &&
	       GetSystemMetrics(4) == 19 && GetSystemMetrics(43) == 2 && GetSystemMetrics(999) == 0;
}

static int t_send(void)
{
	return SendMessageA(win, 0x400, 3, 4) == 7 && n_user == 1 && SendMessageA(0, 0x400, 1, 1) == 0;
}

static int t_paint(void)
{
	MSG m;
	int before = n_paint;
	if (PeekMessageA(&m, 0, 0, 0, 1))
		return 0;	/* hidden window: nothing to paint */
	ShowWindow(win, 5);
	InvalidateRect(win, 0, 1);
	if (!PeekMessageA(&m, 0, 0, 0, 0) || m.message != 0x0F || m.hwnd != win)
		return 0;
	if (!PeekMessageA(&m, 0, 0, 0, 1))
		return 0;
	TranslateMessage(&m);
	DispatchMessageA(&m);
	if (n_paint != before + 1)
		return 0;
	return !PeekMessageA(&m, 0, 0, 0, 1);
}

static int t_update(void)
{
	int before = n_paint;
	InvalidateRect(win, 0, 0);
	UpdateWindow(win);
	return n_paint == before + 1;
}

static int t_find(void)
{
	return FindWindowA("U32Class", 0) == win && FindWindowA(0, "Title") == win &&
	       FindWindowA("U32Class", "Nope") == 0 && FindWindowA("Nope", 0) == 0;
}

static int t_focus(void)
{
	POINT p;
	if (SetFocus(win) == 0 && GetFocus() != win)
		return 0;
	if (GetFocus() != win || GetActiveWindow() != win)
		return 0;
	SetCapture(win);
	ReleaseCapture();
	(void)p;
	return 1;
}

static int t_cursor(void)
{
	POINT p;
	HANDLE c = LoadCursorA(0, (const char *)32512);
	if (!c || LoadCursorA(0, (const char *)32513) == c)
		return 0;
	if (ShowCursor(0) != -1 || ShowCursor(1) != 0 || ShowCursor(1) != 1)
		return 0;
	SetCursor(c);
	if (SetCursor(0) != c)
		return 0;
	SetCursorPos(11, 22);
	GetCursorPos(&p);
	return p.x == 11 && p.y == 22;
}

/* ICON/CURSOR resources from u32test.rc: group 10 (16x16 4bpp, red left half,
 * green right half, pixel (0,0) transparent) and cursor group 20 (32x32 mono). */
static int t_icon(void)
{
	HANDLE inst = GetModuleHandleA(0), ic, ic2, cu, cu2, dc, bm, old;
	struct { unsigned sz; int w, h; unsigned short pl, bpp; unsigned c, si, xp, yp, cu, ci; } bi =
		{ 40, 32, -32, 1, 32, 0, 0, 0, 0, 0, 0 };
	unsigned *px = 0, i;
	long r;
	ic = LoadIconA(inst, (const char *)10);
	ic2 = LoadIconA(inst, (const char *)10);
	cu = LoadCursorA(inst, (const char *)20);
	cu2 = LoadCursorA(inst, (const char *)20);
	if (!ic || !ic2 || ic == ic2 || !cu || !cu2 || cu == cu2)
		return 0;
	bm = CreateDIBSection(0, &bi, 0, (void **)&px, 0, 0);
	dc = CreateCompatibleDC(0);
	if (!bm || !px || !dc)
		return 0;
	old = SelectObject(dc, bm);
	for (i = 0; i < 32 * 32; i++)
		px[i] = 0x00123456;
	if (!DrawIcon(dc, 4, 4, ic))
		return 0;
	if (px[4 * 32 + 4] != 0x00123456 ||		/* transparent */
	    px[5 * 32 + 5] != 0x00FF0000 ||		/* red, left half */
	    px[5 * 32 + 11] != 0x00FF0000 ||
	    px[5 * 32 + 12] != 0x0000FF00 ||		/* green, right half */
	    px[19 * 32 + 19] != 0x0000FF00 ||
	    px[3 * 32 + 3] != 0x00123456 || px[20 * 32 + 20] != 0x00123456)
		return 0;
	for (i = 0; i < 32 * 32; i++)
		px[i] = 0x00123456;
	if (!DrawIconEx(dc, 10, 12, ic, 0, 0, 0, 0, 3) || px[12 * 32 + 10] != 0x00123456 ||
	    px[13 * 32 + 10] != 0x00FF0000 || px[13 * 32 + 25] != 0x0000FF00)
		return 0;
	SelectObject(dc, old);
	DeleteDC(dc);
	DeleteObject(bm);
	/* WM_SETICON / WM_GETICON: small (0) and big (1) slots are independent */
	if (SendMessageA(win, 0x7F, 1, 0) != 0 || SendMessageA(win, 0x80, 1, (long)ic) != 0 ||
	    SendMessageA(win, 0x7F, 1, 0) != (long)ic || SendMessageA(win, 0x7F, 0, 0) != 0 ||
	    SendMessageA(win, 0x80, 0, (long)cu) != 0 || SendMessageA(win, 0x7F, 0, 0) != (long)cu ||
	    SendMessageA(win, 0x80, 1, 0) != (long)ic || SendMessageA(win, 0x7F, 1, 0) != 0)
		return 0;
	SendMessageA(win, 0x80, 0, 0);
	r = DestroyIcon(ic);
	return r && DestroyIcon(ic2);
}

static int t_misc(void)
{
	unsigned char ks[256];
	unsigned pl[11];
	unsigned i;
	for (i = 0; i < 256; i++)
		ks[i] = 1;
	if (!GetKeyboardState(ks))
		return 0;
	for (i = 0; i < 256; i++)
		if (ks[i] & 0x80)
			return 0;
	pl[0] = 44;
	if (!GetWindowPlacement(win, pl) || pl[2] != 1)
		return 0;
	if (DialogBoxParamA(0, "X", 0, 0, 0) != -1 || GetLastError() != 1813)
		return 0;
	return MessageBoxA(0, "hello", "cap", 0) == 1;
}

/* GetDC/BeginPaint must hand out a DC that GDI32 accepts (the screen). */
static int t_dc(void)
{
	char ps[64];
	HANDLE dc = GetDC(win), dc0 = GetDC(0), pdc;
	if (!dc || !dc0 || GetDeviceCaps(dc, 8) != 640 || GetDeviceCaps(dc0, 10) != 480)
		return 0;
	pdc = BeginPaint(win, ps);
	EndPaint(win, ps);
	return pdc && GetDeviceCaps(pdc, 8) == 640 && ReleaseDC(win, dc) && ReleaseDC(0, dc0);
}

static int next_msg(MSG *m)
{
	return PeekMessageA(m, win, 0x100, 0x109, 1);
}

static int expect(unsigned msg, unsigned wparam)
{
	MSG m;
	return next_msg(&m) && m.message == msg && m.wParam == wparam;
}

static int t_keys(void)
{
	MSG m;
	while (PeekMessageA(&m, 0, 0, 0, 1))
		;
	SetFocus(win);
	/* a */
	CorkInjectScancode(0x1e);
	if (!(GetKeyState('A') & 0x8000))
		return 0;
	if (!next_msg(&m) || m.message != 0x100 || m.wParam != 'A' || m.hwnd != win ||
	    m.lParam != (long)(1 | (0x1e << 16)))
		return 0;
	if (!expect(0x102, 'a'))
		return 0;
	CorkInjectScancode(0x9e);
	if (GetKeyState('A') & 0x8000)
		return 0;
	if (!next_msg(&m) || m.message != 0x101 || m.wParam != 'A' || (unsigned long)m.lParam >> 30 != 3)
		return 0;
	/* Shift+A */
	CorkInjectScancode(0x2a);
	if (!(GetKeyState(0x10) & 0x8000) || !expect(0x100, 0x10))
		return 0;
	CorkInjectScancode(0x1e);
	if (!expect(0x100, 'A') || !expect(0x102, 'A'))
		return 0;
	CorkInjectScancode(0x9e);
	CorkInjectScancode(0xaa);
	if (!expect(0x101, 'A') || !expect(0x101, 0x10) || (GetKeyState(0x10) & 0x8000))
		return 0;
	/* F1 */
	CorkInjectScancode(0x3b);
	CorkInjectScancode(0xbb);
	if (!expect(0x100, 0x70) || !expect(0x101, 0x70))
		return 0;
	/* Left arrow: E0 4B, extended bit in lParam */
	CorkInjectScancode(0xe0);
	CorkInjectScancode(0x4b);
	if (!next_msg(&m) || m.message != 0x100 || m.wParam != 0x25 || !((m.lParam >> 24) & 1))
		return 0;
	CorkInjectScancode(0xe0);
	CorkInjectScancode(0xcb);
	if (!expect(0x101, 0x25))
		return 0;
	/* Alt+A -> SYSKEY, no WM_CHAR */
	CorkInjectScancode(0x38);
	if (!expect(0x104, 0x12))
		return 0;
	CorkInjectScancode(0x1e);
	if (!next_msg(&m) || m.message != 0x104 || m.wParam != 'A' || !((m.lParam >> 29) & 1))
		return 0;
	CorkInjectScancode(0x9e);
	if (!expect(0x105, 'A'))
		return 0;
	CorkInjectScancode(0xb8);
	if (!expect(0x105, 0x12) || next_msg(&m))
		return 0;
	/* CapsLock toggles; with it on, a -> 'A' */
	CorkInjectScancode(0x3a);
	CorkInjectScancode(0xba);
	if (!(GetKeyState(0x14) & 1) || GetKeyState(0x14) < 0)
		return 0;
	while (next_msg(&m))
		;
	CorkInjectScancode(0x1e);
	CorkInjectScancode(0x9e);
	if (!expect(0x100, 'A') || !expect(0x102, 'A'))
		return 0;
	CorkInjectScancode(0x3a);
	CorkInjectScancode(0xba);
	if (GetKeyState(0x14) & 1)
		return 0;
	while (next_msg(&m))
		;
	return 1;
}

static int streq(const char *a, const char *b)
{
	while (*a && *a == *b) { a++; b++; }
	return *a == *b;
}

static int t_more(void)
{
	RECT a, b, c;
	POINT p;
	char buf[64];
	long old;
	SetRect(&a, 1, 2, 11, 22);
	OffsetRect(&a, 5, -1);
	if (a.left != 6 || a.top != 1 || a.right != 16 || a.bottom != 21)
		return 0;
	p.x = 6; p.y = 1;
	if (!PtInRect(&a, p))
		return 0;
	p.x = 16;
	if (PtInRect(&a, p))
		return 0;
	SetRect(&b, 10, 10, 30, 30);
	if (!IntersectRect(&c, &a, &b) || c.left != 10 || c.top != 10 || c.right != 16 || c.bottom != 21)
		return 0;
	SetRect(&b, 40, 40, 50, 50);
	if (IntersectRect(&c, &a, &b) || c.right != 0)
		return 0;
	wsprintfA(buf, "%d|%5d|%-5d|%05d|%u|%x|%X|%c|%s|%.2s|%ld|%%", -42, 7, 7, 42, 3000000000u,
		  255, 255, 'z', "str", "abcdef", 123456L);
	if (!streq(buf, "-42|    7|7    |00042|3000000000|ff|FF|z|str|ab|123456|%"))
		return 0;
	if (wsprintfA(buf, "%08x %3s|%-4s|%02d", 0xbeef, "a", "b", 5) != 20 || !streq(buf, "0000beef   a|b   |05"))
		return 0;
	old = SetWindowLongA(win, -21, 1234);	/* GWL_USERDATA */
	if (old != 0 || GetWindowLongA(win, -21) != 1234)
		return 0;
	old = SetWindowLongA(win, -4, (long)wp);	/* GWL_WNDPROC returns the previous */
	if (old != (long)wp || GetWindowLongA(win, -4) != (long)wp)
		return 0;
	if (!SetPropA(win, "Prop1", (HANDLE)7) || GetPropA(win, "prop1") != (HANDLE)7)
		return 0;
	if (RemovePropA(win, "Prop1") != (HANDLE)7 || GetPropA(win, "Prop1") != 0)
		return 0;
	SetWindowTextA(win, "Hello");
	if (GetWindowTextLengthA(win) != 5 || GetWindowTextA(win, buf, 4) != 3 || !streq(buf, "Hel"))
		return 0;
	if (!IsWindow(win) || !IsWindowEnabled(win) || EnableWindow(win, 0) != 0 || IsWindowEnabled(win))
		return 0;
	EnableWindow(win, 1);
	if (!PostMessageA(win, 0x401, 0, 0))
		return 0;
	return 1;
}

static int t_destroy(void)
{
	if (!DestroyWindow(win))
		return 0;
	if (n_destroy != 1 || n_ncdestroy != 1)
		return 0;
	return FindWindowA("U32Class", 0) == 0 && GetFocus() == 0 && SendMessageA(win, 0x400, 1, 1) == 0;
}

static int t_regmsg(void)
{
	unsigned a = RegisterWindowMessageA("Cork Test A"), b = RegisterWindowMessageA("Cork Test B");
	return a >= 0xC000 && b >= 0xC000 && a != b && RegisterWindowMessageA("Cork Test A") == a;
}

void __stdcall start(void)
{
	report("class", t_class());
	report("create", t_create());
	report("adjust", t_adjust());
	report("metrics", t_metrics());
	report("send", t_send());
	report("paint", t_paint());
	report("update", t_update());
	report("find", t_find());
	report("focus", t_focus());
	report("cursor", t_cursor());
	report("dc", t_dc());
	report("icon", t_icon());
	report("misc", t_misc());
	report("keys", t_keys());
	report("more", t_more());
	report("destroy", t_destroy());
	report("regmsg", t_regmsg());
	if (!failed)
		out("U32 ALL OK\r\n");
	ExitProcess(failed);
}
