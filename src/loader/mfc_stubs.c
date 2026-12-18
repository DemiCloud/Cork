/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Imports of statically linked MFC programs (measured by probing Star Wars:
 * Yoda Stories) for USER32, GDI32, ADVAPI32, SHELL32 and COMDLG32. Cork has no
 * menus, scroll bars, printers, shell or ACLs: these succeed or fail the way
 * Win98 does with nothing to show, and draw nothing. All are stdcall. */
#include "k32.h"
#include "util.h"

#define STD __attribute__((stdcall))
#define E(n) { #n, (void *)n }

struct point { long x, y; };

STD void SetLastError(unsigned long e);
STD int ClientToScreen(void *hwnd, struct point *p);
STD int ScreenToClient(void *hwnd, struct point *p);
STD int InvalidateRect(void *hwnd, const void *r, int erase);
STD unsigned GetSysColor(int i);
STD void *CreateSolidBrush(unsigned rgb);
STD void *GetStockObject(int i);
STD int TextOutA(void *hdc, int x, int y, const char *s, int n);
STD int GetTextExtentPoint32A(void *hdc, const char *s, int n, long *sz);
STD int MoveToEx(void *hdc, int x, int y, struct point *prev);
STD int LineTo(void *hdc, int x, int y);
STD int Rectangle(void *hdc, int l, int t, int r, int b);
STD long RegOpenKeyExA(void *h, const char *sub, unsigned opt, unsigned sam, void **out);
STD long RegCloseKey(void *h);
STD long RegQueryValueExA(void *h, const char *name, unsigned *reserved, unsigned *type,
			  unsigned char *data, unsigned long *cb);
STD long RegSetValueExA(void *h, const char *name, unsigned reserved, unsigned type,
			const unsigned char *data, unsigned long cb);
STD long RegCreateKeyExA(void *h, const char *sub, unsigned reserved, char *cls, unsigned opt,
			 unsigned sam, void *sa, void **out, unsigned *disp);

/* ---- USER32 ---- */

STD long MapWindowPoints(void *from, void *to, struct point *p, unsigned n)
{
	unsigned i;

	for (i = 0; i < n; i++) {
		if (from)
			ClientToScreen(from, &p[i]);
		if (to)
			ScreenToClient(to, &p[i]);
	}
	return 0;
}

STD int SetRectEmpty(long *r)
{
	r[0] = r[1] = r[2] = r[3] = 0;
	return 1;
}

/* Menus and accelerator tables are placeholders: there is no menu bar. */
static char menu_tok, accel_tok;

STD void *LoadAcceleratorsA(void *hinst, const char *name)
{
	(void)hinst;
	(void)name;
	return &accel_tok;
}

STD int TranslateAcceleratorA(void *hwnd, void *tbl, void *msg)
{
	(void)hwnd;
	(void)tbl;
	(void)msg;
	return 0;
}

STD void *LoadMenuA(void *hinst, const char *name)
{
	(void)hinst;
	(void)name;
	return &menu_tok;
}

STD int DestroyMenu(void *m) { (void)m; return 1; }
STD int SetMenu(void *hwnd, void *m) { (void)hwnd; (void)m; return 1; }
STD void *GetMenu(void *hwnd) { (void)hwnd; return 0; }
STD void *GetSubMenu(void *m, int pos) { (void)m; (void)pos; return 0; }
STD int GetMenuItemCount(void *m) { (void)m; return 0; }
STD unsigned GetMenuItemID(void *m, int pos) { (void)m; (void)pos; return (unsigned)-1; }
STD unsigned GetMenuState(void *m, unsigned id, unsigned flags)
{
	(void)m;
	(void)id;
	(void)flags;
	return (unsigned)-1;
}

STD int ModifyMenuA(void *m, unsigned pos, unsigned flags, unsigned id, const char *s)
{
	(void)m; (void)pos; (void)flags; (void)id; (void)s;
	return 0;
}

STD unsigned CheckMenuItem(void *m, unsigned id, unsigned flags)
{
	(void)m; (void)id; (void)flags;
	return (unsigned)-1;
}

STD int EnableMenuItem(void *m, unsigned id, unsigned flags)
{
	(void)m; (void)id; (void)flags;
	return -1;
}

STD int SetMenuItemBitmaps(void *m, unsigned pos, unsigned flags, void *a, void *b)
{
	(void)m; (void)pos; (void)flags; (void)a; (void)b;
	return 1;
}

STD long GetMenuCheckMarkDimensions(void) { return 0x000F000F; }

STD void *LoadBitmapA(void *hinst, const char *name)
{
	(void)hinst;
	(void)name;
	SetLastError(1814);	/* ERROR_RESOURCE_NAME_NOT_FOUND */
	return 0;
}

STD unsigned long ReuseDDElParam(unsigned long l, unsigned in, unsigned out,
				 unsigned long lo, unsigned long hi)
{
	(void)l; (void)in; (void)out; (void)lo; (void)hi;
	return 0;
}

STD int UnpackDDElParam(unsigned msg, unsigned long l, unsigned long *lo, unsigned long *hi)
{
	(void)msg; (void)l;
	if (lo)
		*lo = 0;
	if (hi)
		*hi = 0;
	return 0;
}

STD long TabbedTextOutA(void *hdc, int x, int y, const char *s, int n, int ntabs,
			const int *tabs, int origin)
{
	long sz[2] = { 0, 0 };

	(void)ntabs; (void)tabs; (void)origin;
	TextOutA(hdc, x, y, s, n);
	GetTextExtentPoint32A(hdc, s, n, sz);
	return (sz[0] & 0xFFFF) | (sz[1] << 16);
}

STD int GrayStringA(void *hdc, void *br, void *fn, long data, int n, int x, int y, int w, int h)
{
	(void)hdc; (void)br; (void)fn; (void)data; (void)n; (void)x; (void)y; (void)w; (void)h;
	return 0;
}

STD void *GetSysColorBrush(int i)
{
	static void *cache[32];

	if (i < 0 || i >= 32)
		return GetStockObject(0);
	if (!cache[i])
		cache[i] = CreateSolidBrush(GetSysColor(i));
	return cache[i];
}

/* Window hooks: only the CBT hook fires (HCBT_CREATEWND, from CreateWindowExA),
 * which is what MFC uses to attach a C++ object to a new window. */
#define MAX_HOOKS 8
static struct { int type; void *proc; } hooks[MAX_HOOKS];

STD void *SetWindowsHookExA(int type, void *proc, void *hinst, unsigned long tid)
{
	unsigned i;

	(void)hinst;
	(void)tid;
	for (i = 0; i < MAX_HOOKS; i++)
		if (!hooks[i].proc) {
			hooks[i].type = type;
			hooks[i].proc = proc;
			return &hooks[i];
		}
	SetLastError(8);
	return 0;
}

STD int UnhookWindowsHookEx(void *h)
{
	unsigned i;

	for (i = 0; i < MAX_HOOKS; i++)
		if (h == &hooks[i] && hooks[i].proc) {
			hooks[i].proc = 0;
			return 1;
		}
	return 0;
}

STD long CallNextHookEx(void *h, int code, unsigned wp, long lp)
{
	/* hook_call() already visits every installed hook of the type in turn,
	 * so there is nothing further to chain to. */
	(void)h; (void)code; (void)wp; (void)lp;
	return 0;
}

/* Calls each hook of type, newest slot first is not needed: slot order. A
 * nonzero return from a CBT hook cancels the operation. */
long hook_call(int type, int code, unsigned wp, long lp)
{
	unsigned i;

	for (i = 0; i < MAX_HOOKS; i++)
		if (hooks[i].proc && hooks[i].type == type) {
			long r = ((long (STD *)(int, unsigned, long))hooks[i].proc)(code, wp, lp);
			if (r)
				return r;
		}
	return 0;
}

STD void *CreateDialogIndirectParamA(void *hinst, const void *tmpl, void *parent, void *proc,
				     long param)
{
	(void)hinst; (void)tmpl; (void)parent; (void)proc; (void)param;
	SetLastError(1813);	/* ERROR_RESOURCE_TYPE_NOT_FOUND */
	return 0;
}

STD char *CharUpperA(char *s)
{
	if (((unsigned long)s >> 16) == 0) {
		unsigned c = (unsigned long)s & 0xFF;
		if (c >= 'a' && c <= 'z')
			c -= 32;
		return (char *)(unsigned long)c;
	}
	for (char *p = s; *p; p++)
		if (*p >= 'a' && *p <= 'z')
			*p -= 32;
	return s;
}

STD int ShowOwnedPopups(void *hwnd, int show) { (void)hwnd; (void)show; return 1; }

STD int RedrawWindow(void *hwnd, const void *r, void *rgn, unsigned flags)
{
	(void)rgn;
	(void)flags;
	return InvalidateRect(hwnd, r, 1);
}

STD int ShowScrollBar(void *hwnd, int bar, int show) { (void)hwnd; (void)bar; (void)show; return 1; }

STD int GetScrollRange(void *hwnd, int bar, int *lo, int *hi)
{
	(void)hwnd; (void)bar;
	if (lo)
		*lo = 0;
	if (hi)
		*hi = 0;
	return 1;
}

STD int GetScrollPos(void *hwnd, int bar) { (void)hwnd; (void)bar; return 0; }

STD int SetScrollRange(void *hwnd, int bar, int lo, int hi, int redraw)
{
	(void)hwnd; (void)bar; (void)lo; (void)hi; (void)redraw;
	return 1;
}

STD int SetScrollPos(void *hwnd, int bar, int pos, int redraw)
{
	(void)hwnd; (void)bar; (void)pos; (void)redraw;
	return 0;
}

/* ---- GDI32: no coordinate transforms (identity), no curves ---- */

STD int Polygon(void *hdc, const struct point *p, int n)
{
	int i;

	if (!p || n < 2)
		return 0;
	MoveToEx(hdc, (int)p[0].x, (int)p[0].y, 0);
	for (i = 1; i < n; i++)
		LineTo(hdc, (int)p[i].x, (int)p[i].y);
	LineTo(hdc, (int)p[0].x, (int)p[0].y);
	return 1;
}

STD int RoundRect(void *hdc, int l, int t, int r, int b, int w, int h)
{
	(void)w; (void)h;
	return Rectangle(hdc, l, t, r, b);
}

STD int Pie(void *hdc, int a, int b, int c, int d, int e, int f, int g, int h)
{
	(void)hdc; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h;
	return 1;
}

STD int Chord(void *hdc, int a, int b, int c, int d, int e, int f, int g, int h)
{
	return Pie(hdc, a, b, c, d, e, f, g, h);
}

STD void *CreateHalftonePalette(void *hdc)
{
	(void)hdc;
	return GetStockObject(15);	/* DEFAULT_PALETTE */
}

STD unsigned SetDIBColorTable(void *hdc, unsigned start, unsigned n, const void *rgb)
{
	(void)hdc; (void)start; (void)rgb;
	return n;
}

STD long GetBitmapBits(void *bm, long n, void *bits)
{
	(void)bm; (void)n; (void)bits;
	return 0;
}

STD long SetBitmapBits(void *bm, unsigned n, const void *bits)
{
	(void)bm; (void)n; (void)bits;
	return 0;
}

static int xform_prev(struct point *prev)
{
	if (prev)
		prev->x = prev->y = 0;
	return 1;
}

STD int SetViewportOrgEx(void *hdc, int x, int y, struct point *prev)
{
	(void)hdc; (void)x; (void)y;
	return xform_prev(prev);
}

STD int OffsetViewportOrgEx(void *hdc, int x, int y, struct point *prev)
{
	return SetViewportOrgEx(hdc, x, y, prev);
}

STD int SetWindowExtEx(void *hdc, int x, int y, struct point *prev)
{
	(void)hdc; (void)x; (void)y;
	return xform_prev(prev);
}

STD int SetViewportExtEx(void *hdc, int x, int y, struct point *prev)
{
	return SetWindowExtEx(hdc, x, y, prev);
}

STD int ScaleWindowExtEx(void *hdc, int a, int b, int c, int d, struct point *prev)
{
	(void)a; (void)b; (void)c; (void)d;
	return SetWindowExtEx(hdc, 0, 0, prev);
}

STD int ScaleViewportExtEx(void *hdc, int a, int b, int c, int d, struct point *prev)
{
	return ScaleWindowExtEx(hdc, a, b, c, d, prev);
}

STD int RectVisible(void *hdc, const void *r) { (void)hdc; (void)r; return 1; }
STD int PtVisible(void *hdc, int x, int y) { (void)hdc; (void)x; (void)y; return 1; }

STD int Escape(void *hdc, int code, int n, const void *in, void *out)
{
	(void)hdc; (void)code; (void)n; (void)in; (void)out;
	return 0;
}

/* ---- ADVAPI32 ---- */

STD long RegSetValueA(void *key, const char *sub, unsigned type, const char *data, unsigned cb)
{
	void *k = key;
	long r;

	if (type != 1)		/* REG_SZ only */
		return 87;
	if (sub && *sub) {
		r = RegCreateKeyExA(key, sub, 0, 0, 0, 0xF003F, 0, &k, 0);
		if (r)
			return r;
	}
	r = RegSetValueExA(k, 0, 0, 1, (const unsigned char *)data,
			   (unsigned long)strlen(data) + 1);
	(void)cb;
	if (k != key)
		RegCloseKey(k);
	return r;
}

STD long RegQueryValueA(void *key, const char *sub, char *buf, long *cb)
{
	void *k = key;
	unsigned long n = cb ? (unsigned long)*cb : 0;
	unsigned type;
	long r;

	if (sub && *sub) {
		r = RegOpenKeyExA(key, sub, 0, 0x20019, &k);
		if (r)
			return r;
	}
	r = RegQueryValueExA(k, 0, 0, &type, (unsigned char *)buf, &n);
	if (cb)
		*cb = (long)n;
	if (k != key)
		RegCloseKey(k);
	return r;
}

STD int GetFileSecurityA(const char *f, unsigned info, void *sd, unsigned n, unsigned *need)
{
	(void)f; (void)info; (void)sd; (void)n; (void)need;
	SetLastError(120);	/* Win98: not implemented */
	return 0;
}

STD int SetFileSecurityA(const char *f, unsigned info, void *sd)
{
	(void)f; (void)info; (void)sd;
	SetLastError(120);
	return 0;
}

/* ---- SHELL32 ---- */

STD void DragFinish(void *h) { (void)h; }
STD unsigned DragQueryFileA(void *h, unsigned i, char *buf, unsigned n)
{
	(void)h; (void)i; (void)buf; (void)n;
	return 0;
}

STD unsigned long SHGetFileInfoA(const char *path, unsigned attr, void *fi, unsigned cb, unsigned flags)
{
	(void)path; (void)attr; (void)fi; (void)cb; (void)flags;
	return 0;
}

STD void *ExtractIconA(void *hinst, const char *file, unsigned idx)
{
	(void)hinst; (void)file; (void)idx;
	return 0;
}

/* ---- COMDLG32 ---- */

STD int GetFileTitleA(const char *path, char *buf, unsigned short size)
{
	const char *t = path, *p;
	unsigned n;

	for (p = path; *p; p++)
		if (*p == '\\' || *p == '/' || *p == ':')
			t = p + 1;
	n = (unsigned)strlen(t);
	if (size < n + 1)
		return (int)n + 1;
	memcpy(buf, t, n + 1);
	return 0;
}

const struct k32_entry u32x_table[] = {
	E(MapWindowPoints), E(SetRectEmpty), E(LoadAcceleratorsA), E(TranslateAcceleratorA),
	E(LoadMenuA), E(DestroyMenu), E(SetMenu), E(GetMenu), E(GetSubMenu), E(GetMenuItemCount),
	E(GetMenuItemID), E(GetMenuState), E(ModifyMenuA), E(CheckMenuItem), E(EnableMenuItem),
	E(SetMenuItemBitmaps), E(GetMenuCheckMarkDimensions), E(LoadBitmapA), E(ReuseDDElParam),
	E(UnpackDDElParam), E(TabbedTextOutA), E(GrayStringA), E(GetSysColorBrush),
	E(SetWindowsHookExA), E(UnhookWindowsHookEx), E(CallNextHookEx),
	E(CreateDialogIndirectParamA), E(CharUpperA), E(ShowOwnedPopups), E(RedrawWindow),
	E(ShowScrollBar), E(GetScrollRange), E(GetScrollPos), E(SetScrollRange), E(SetScrollPos),
	{ 0, 0 }
};

const struct k32_entry gdix_table[] = {
	E(Polygon), E(RoundRect), E(Pie), E(Chord), E(CreateHalftonePalette), E(SetDIBColorTable),
	E(GetBitmapBits), E(SetBitmapBits), E(SetViewportOrgEx), E(OffsetViewportOrgEx),
	E(SetWindowExtEx), E(SetViewportExtEx), E(ScaleWindowExtEx), E(ScaleViewportExtEx),
	E(RectVisible), E(PtVisible), E(Escape),
	{ 0, 0 }
};

const struct k32_entry advx_table[] = {
	E(RegSetValueA), E(RegQueryValueA), E(GetFileSecurityA), E(SetFileSecurityA),
	{ 0, 0 }
};

const struct k32_entry shlx_table[] = {
	E(DragFinish), E(DragQueryFileA), E(SHGetFileInfoA), E(ExtractIconA),
	{ 0, 0 }
};

const struct k32_entry comdlgx_table[] = {
	E(GetFileTitleA),
	{ 0, 0 }
};
