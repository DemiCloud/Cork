/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Headless USER32: window classes, a window table, a message queue and
 * input/cursor/clipboard stubs. Nothing is drawn; GDI comes later.
 * Windows 98 signatures; all functions are stdcall. */
#include "gdi32.h"
#include "k32.h"
#include "util.h"
#include "dos.h"
#include "trace.h"
#include "input.h"
#include "vbe.h"

#define STD __attribute__((stdcall))

typedef long (STD *wndproc_t)(void *hwnd, unsigned msg, unsigned wp, long lp);

struct point { long x, y; };
struct rect { long left, top, right, bottom; };
struct msg { void *hwnd; unsigned message, wparam; long lparam; unsigned time; struct point pt; };

enum {
	WM_CREATE = 1, WM_DESTROY = 2, WM_PAINT = 0x0F, WM_CLOSE = 0x10, WM_QUIT = 0x12,
	WM_ERASEBKGND = 0x14, WM_SHOWWINDOW = 0x18, WM_NCCREATE = 0x81, WM_NCDESTROY = 0x82,
	WS_BORDER = 0x800000, WS_CAPTION = 0xC00000, WS_THICKFRAME = 0x40000,
	CAPTION_H = 19,		/* 18 caption + 1 separator */
	FRAME_W = 4,
	NCLASS = 32, NWIN = 64, NMSG = 64, NAME_MAX = 64
};
#define CW_USEDEFAULT 0x80000000UL

/* ---- classes ---- */
struct wclass {
	int used;
	unsigned style;
	wndproc_t proc;
	char name[NAME_MAX];
};
static struct wclass classes[NCLASS];

/* ---- windows ---- */
struct wnd {
	int used;
	struct wclass *cls;
	wndproc_t proc;
	unsigned style, exstyle;
	struct rect rect;	/* screen coordinates */
	struct wnd *parent;
	int visible, invalid;
	char title[NAME_MAX];
};
static struct wnd wins[NWIN];
static struct wnd *focus_w, *active_w, *capture_w;

/* ---- input state ---- */
static struct msg queue[NMSG];
static unsigned qcount;
static struct point cursor_pos = { 320, 240 };
static long cursor_count;
static unsigned long cursor_cur;
static unsigned long next_cursor = 0x20000, next_icon = 0x30000;

static int ci_eq(const char *a, const char *b)
{
	for (; *a && *b; a++, b++) {
		char x = *a, y = *b;
		if (x >= 'A' && x <= 'Z') x += 32;
		if (y >= 'A' && y <= 'Z') y += 32;
		if (x != y)
			return 0;
	}
	return *a == *b;
}

static void copy_name(char *dst, const char *src)
{
	unsigned i;
	for (i = 0; src && src[i] && i < NAME_MAX - 1; i++)
		dst[i] = src[i];
	dst[i] = 0;
}

static struct wnd *W(void *h)
{
	struct wnd *w = h;
	if (w >= wins && w < wins + NWIN && ((char *)w - (char *)wins) % sizeof *w == 0 && w->used)
		return w;
	return 0;
}

/* ---- non-client geometry ---- */
static void nc_metrics(unsigned style, long *side, long *top)
{
	long b = (style & WS_BORDER) ? 1 : 0;
	if (style & WS_THICKFRAME)
		b += FRAME_W;
	*side = b;
	*top = b + (((style & WS_CAPTION) == WS_CAPTION) ? CAPTION_H : 0);
}

static void client_origin(struct wnd *w, struct point *p, long *cw, long *ch)
{
	long side, top;
	nc_metrics(w->style, &side, &top);
	p->x = w->rect.left + side;
	p->y = w->rect.top + top;
	*cw = w->rect.right - w->rect.left - 2 * side;
	*ch = w->rect.bottom - w->rect.top - top - side;
	if (*cw < 0) *cw = 0;
	if (*ch < 0) *ch = 0;
}

/* ---- message queue (non-exported API for input code) ---- */
int u32_post(void *hwnd, unsigned msg, unsigned wp, long lp);
void u32_post_quit(void);

int u32_post(void *hwnd, unsigned msg, unsigned wp, long lp)
{
	struct msg *m;
	if (qcount >= NMSG)
		return 0;
	m = &queue[qcount++];
	m->hwnd = hwnd; m->message = msg; m->wparam = wp; m->lparam = lp;
	m->time = 0; m->pt = cursor_pos;
	return 1;
}

void u32_post_quit(void)
{
	u32_post(0, WM_QUIT, 0, 0);
}

static int accepts(const struct msg *m, void *hwnd, unsigned lo, unsigned hi)
{
	if (hwnd && m->hwnd != hwnd)
		return 0;
	if ((lo || hi) && (m->message < lo || m->message > hi))
		return 0;
	return 1;
}

/* Fetch one message (queued first, then a synthesized WM_PAINT). */
static int fetch(struct msg *out, void *hwnd, unsigned lo, unsigned hi, int remove)
{
	unsigned i;
	struct msg m;
	for (i = 0; i < qcount; i++) {
		if (!accepts(&queue[i], hwnd, lo, hi))
			continue;
		*out = queue[i];
		if (remove) {
			for (; i + 1 < qcount; i++)
				queue[i] = queue[i + 1];
			qcount--;
		}
		return 1;
	}
	for (i = 0; i < NWIN; i++) {
		struct wnd *w = &wins[i];
		if (!w->used || !w->visible || !w->invalid)
			continue;
		m.hwnd = w; m.message = WM_PAINT; m.wparam = 0; m.lparam = 0;
		m.time = 0; m.pt = cursor_pos;
		if (!accepts(&m, hwnd, lo, hi))
			continue;
		*out = m;
		return 1;
	}
	return 0;
}

/* Lazily hook DOS input, then turn pending scancodes/mouse into messages. */
static void in_poll(void)
{
	input_start();
	input_poll();
}

void *u32_key_target(void)
{
	return focus_w ? (void *)focus_w : (void *)active_w;
}

/* Window for a mouse event at screen (x, y); returns client coordinates. */
void *u32_mouse_target(long x, long y, long *cx, long *cy)
{
	struct wnd *w = capture_w;
	struct point o;
	long cw, ch;
	int i;
	for (i = NWIN - 1; !w && i >= 0; i--) {
		struct wnd *c = &wins[i];
		if (c->used && c->visible && x >= c->rect.left && x < c->rect.right &&
		    y >= c->rect.top && y < c->rect.bottom)
			w = c;
	}
	if (!w)
		w = active_w;
	if (!w) {
		*cx = x; *cy = y;
		return 0;
	}
	client_origin(w, &o, &cw, &ch);
	*cx = x - o.x; *cy = y - o.y;
	return w;
}

void u32_set_cursor(long x, long y)
{
	cursor_pos.x = x; cursor_pos.y = y;
	vbe_cursor_move((int)x, (int)y);
}

/* Like u32_post, but replaces a trailing WM_MOUSEMOVE for the same window. */
void u32_post_move(void *hwnd, unsigned wp, long lp)
{
	if (qcount && queue[qcount - 1].message == 0x200 && queue[qcount - 1].hwnd == hwnd) {
		queue[qcount - 1].wparam = wp;
		queue[qcount - 1].lparam = lp;
		queue[qcount - 1].pt = cursor_pos;
		return;
	}
	u32_post(hwnd, 0x200, wp, lp);
}

/* Non-Win32 test hook: decode a raw set-1 scancode as if IRQ1 delivered it
 * (0xE0 prefix and break bit 7 included), so tests can drive input without
 * hardware. */
STD void DospeInjectScancode(unsigned scancode)
{
	input_inject(scancode);
}

STD int PeekMessageA(struct msg *m, void *hwnd, unsigned lo, unsigned hi, unsigned flags)
{
	in_poll();
	return fetch(m, hwnd, lo, hi, flags & 1);
}

STD int GetMessageA(struct msg *m, void *hwnd, unsigned lo, unsigned hi)
{
	for (;;) {
		in_poll();
		if (fetch(m, hwnd, lo, hi, 1))
			break;
		thr_yield();
	}
	return m->message != WM_QUIT;
}

STD int TranslateMessage(const struct msg *m)
{
	(void)m;
	return 0;
}

STD long SendMessageA(void *hwnd, unsigned msg, unsigned wp, long lp)
{
	struct wnd *w = W(hwnd);
	return w ? w->proc(w, msg, wp, lp) : 0;
}

STD long DispatchMessageA(const struct msg *m)
{
	if (trace_on && m->message >= 0x100 && m->message <= 0x102) {
		trace_flush();
		dos_puts("DISP hwnd ");
		put_hex((unsigned)m->hwnd);
		dos_puts(" msg ");
		put_hex(m->message);
		dos_puts(" wp ");
		put_hex(m->wparam);
		dos_puts(" proc ");
		put_hex((unsigned)(W(m->hwnd) ? W(m->hwnd)->proc : 0));
		dos_puts("\r\n");
	}
	return SendMessageA(m->hwnd, m->message, m->wparam, m->lparam);
}

/* ---- classes ---- */
STD unsigned RegisterClassA(const unsigned *wc)
{
	unsigned i;
	const char *name = (const char *)wc[9];
	if (!name || (unsigned long)name < 0x10000) {
		SetLastError(87);
		return 0;
	}
	for (i = 0; i < NCLASS; i++)
		if (classes[i].used && ci_eq(classes[i].name, name)) {
			SetLastError(1410);	/* ERROR_CLASS_ALREADY_EXISTS */
			return 0;
		}
	for (i = 0; i < NCLASS; i++)
		if (!classes[i].used) {
			classes[i].used = 1;
			classes[i].style = wc[0];
			classes[i].proc = (wndproc_t)wc[1];
			copy_name(classes[i].name, name);
			return 0xC000 + i;
		}
	SetLastError(8);	/* ERROR_NOT_ENOUGH_MEMORY */
	return 0;
}

static struct wclass *find_class(const char *name)
{
	unsigned i;
	if ((unsigned long)name < 0x10000) {
		i = (unsigned long)name - 0xC000;
		return (i < NCLASS && classes[i].used) ? &classes[i] : 0;
	}
	for (i = 0; i < NCLASS; i++)
		if (classes[i].used && ci_eq(classes[i].name, name))
			return &classes[i];
	return 0;
}

/* ---- windows ---- */
STD int DestroyWindow(void *hwnd);

STD void *CreateWindowExA(unsigned exstyle, const char *cname, const char *title, unsigned style,
			  long x, long y, long cx, long cy, void *parent, void *menu,
			  void *hinst, void *param)
{
	struct wclass *c;
	struct wnd *w = 0;
	unsigned i, cs[12];
	input_start();
	if (!cname || !(c = find_class(cname))) {
		SetLastError(1407);	/* ERROR_CANNOT_FIND_WND_CLASS */
		return 0;
	}
	for (i = 0; i < NWIN; i++)
		if (!wins[i].used) { w = &wins[i]; break; }
	if (!w) {
		SetLastError(8);
		return 0;
	}
	if ((unsigned long)x == CW_USEDEFAULT) x = 0;
	if ((unsigned long)y == CW_USEDEFAULT) y = 0;
	if ((unsigned long)cx == CW_USEDEFAULT) cx = 640;
	if ((unsigned long)cy == CW_USEDEFAULT) cy = 480;
	memset(w, 0, sizeof *w);
	w->used = 1;
	w->cls = c;
	w->proc = c->proc;
	w->style = style;
	w->exstyle = exstyle;
	w->rect.left = x; w->rect.top = y; w->rect.right = x + cx; w->rect.bottom = y + cy;
	w->parent = W(parent);
	w->visible = (style & 0x10000000) != 0;	/* WS_VISIBLE */
	w->invalid = w->visible;
	copy_name(w->title, title);
	cs[0] = (unsigned)param; cs[1] = (unsigned)hinst; cs[2] = (unsigned)menu;
	cs[3] = (unsigned)parent; cs[4] = cy; cs[5] = cx; cs[6] = y; cs[7] = x;
	cs[8] = style; cs[9] = (unsigned)title; cs[10] = (unsigned)cname; cs[11] = exstyle;
	if (w->proc(w, WM_NCCREATE, 0, (long)cs) == 0 || w->proc(w, WM_CREATE, 0, (long)cs) == -1) {
		DestroyWindow(w);
		return 0;
	}
	if (!active_w && !w->parent)
		active_w = w;
	if (!focus_w)
		focus_w = w;
	return w;
}

STD int DestroyWindow(void *hwnd)
{
	struct wnd *w = W(hwnd);
	if (!w) {
		SetLastError(1400);	/* ERROR_INVALID_WINDOW_HANDLE */
		return 0;
	}
	w->proc(w, WM_DESTROY, 0, 0);
	w->proc(w, WM_NCDESTROY, 0, 0);
	if (focus_w == w) focus_w = 0;
	if (active_w == w) active_w = 0;
	if (capture_w == w) capture_w = 0;
	w->used = 0;
	return 1;
}

STD long DefWindowProcA(void *hwnd, unsigned msg, unsigned wp, long lp)
{
	struct wnd *w = W(hwnd);
	(void)wp; (void)lp;
	switch (msg) {
	case WM_NCCREATE:
	case WM_ERASEBKGND:
		return 1;
	case WM_CLOSE:
		DestroyWindow(hwnd);
		return 0;
	case WM_PAINT:
		if (w) w->invalid = 0;
		return 0;
	}
	return 0;
}

STD int ShowWindow(void *hwnd, int cmd)
{
	struct wnd *w = W(hwnd);
	int was, now = cmd != 0;
	if (!w)
		return 0;
	was = w->visible;
	w->visible = now;
	if (now && !was)
		w->invalid = 1;
	if (now != was)
		w->proc(w, WM_SHOWWINDOW, now, 0);
	return was;
}

STD int UpdateWindow(void *hwnd)
{
	struct wnd *w = W(hwnd);
	if (!w)
		return 0;
	if (w->invalid && w->visible)
		w->proc(w, WM_PAINT, 0, 0);
	if (W(hwnd))
		w->invalid = 0;
	return 1;
}

STD int InvalidateRect(void *hwnd, const struct rect *r, int erase)
{
	unsigned i;
	(void)r; (void)erase;
	if (!hwnd) {
		for (i = 0; i < NWIN; i++)
			if (wins[i].used)
				wins[i].invalid = 1;
		return 1;
	}
	if (!W(hwnd))
		return 0;
	((struct wnd *)hwnd)->invalid = 1;
	return 1;
}

STD int MoveWindow(void *hwnd, long x, long y, long cx, long cy, int repaint)
{
	struct wnd *w = W(hwnd);
	if (!w)
		return 0;
	w->rect.left = x; w->rect.top = y; w->rect.right = x + cx; w->rect.bottom = y + cy;
	if (repaint)
		w->invalid = 1;
	return 1;
}

STD int SetWindowPos(void *hwnd, void *after, long x, long y, long cx, long cy, unsigned flags)
{
	struct wnd *w = W(hwnd);
	long ow, oh;
	(void)after;
	if (!w)
		return 0;
	ow = w->rect.right - w->rect.left;
	oh = w->rect.bottom - w->rect.top;
	if (!(flags & 1)) { ow = cx; oh = cy; }		/* SWP_NOSIZE */
	if (!(flags & 2)) {				/* SWP_NOMOVE */
		w->rect.left = x; w->rect.top = y;
	}
	w->rect.right = w->rect.left + ow;
	w->rect.bottom = w->rect.top + oh;
	if (flags & 0x40)
		ShowWindow(w, 5);
	if (flags & 0x80)
		ShowWindow(w, 0);
	return 1;
}

STD int GetWindowRect(void *hwnd, struct rect *r)
{
	struct wnd *w = W(hwnd);
	if (!w || !r)
		return 0;
	*r = w->rect;
	return 1;
}

STD int GetClientRect(void *hwnd, struct rect *r)
{
	struct wnd *w = W(hwnd);
	struct point o;
	long cw, ch;
	if (!w || !r)
		return 0;
	client_origin(w, &o, &cw, &ch);
	r->left = 0; r->top = 0; r->right = cw; r->bottom = ch;
	return 1;
}

STD int ClientToScreen(void *hwnd, struct point *p)
{
	struct wnd *w = W(hwnd);
	struct point o;
	long cw, ch;
	if (!w || !p)
		return 0;
	client_origin(w, &o, &cw, &ch);
	p->x += o.x; p->y += o.y;
	return 1;
}

STD int ScreenToClient(void *hwnd, struct point *p)
{
	struct wnd *w = W(hwnd);
	struct point o;
	long cw, ch;
	if (!w || !p)
		return 0;
	client_origin(w, &o, &cw, &ch);
	p->x -= o.x; p->y -= o.y;
	return 1;
}

STD int AdjustWindowRect(struct rect *r, unsigned style, int menu)
{
	long side, top;
	nc_metrics(style, &side, &top);
	if (menu)
		top += CAPTION_H;
	r->left -= side; r->right += side;
	r->top -= top; r->bottom += side;
	return 1;
}

STD int GetWindowPlacement(void *hwnd, unsigned *wp)
{
	struct wnd *w = W(hwnd);
	if (!w || !wp)
		return 0;
	wp[0] = 44; wp[1] = 0; wp[2] = 1;
	wp[3] = wp[4] = wp[5] = wp[6] = 0;
	wp[7] = w->rect.left; wp[8] = w->rect.top; wp[9] = w->rect.right; wp[10] = w->rect.bottom;
	return 1;
}

STD int SetWindowPlacement(void *hwnd, const unsigned *wp)
{
	struct wnd *w = W(hwnd);
	if (!w || !wp)
		return 0;
	w->rect.left = wp[7]; w->rect.top = wp[8]; w->rect.right = wp[9]; w->rect.bottom = wp[10];
	ShowWindow(w, wp[2]);
	return 1;
}

STD int IsIconic(void *hwnd)
{
	(void)hwnd;
	return 0;
}

STD void *FindWindowA(const char *cname, const char *title)
{
	unsigned i;
	if (!cname && !title)
		return 0;
	for (i = 0; i < NWIN; i++) {
		struct wnd *w = &wins[i];
		if (!w->used)
			continue;
		if (cname && !ci_eq(w->cls->name, cname))
			continue;
		if (title && !ci_eq(w->title, title))
			continue;
		return w;
	}
	return 0;
}

STD void *GetDlgItem(void *hdlg, int id)
{
	(void)hdlg; (void)id;
	return 0;
}

STD long DialogBoxParamA(void *hinst, const char *tmpl, void *parent, void *proc, long param)
{
	(void)hinst; (void)tmpl; (void)parent; (void)proc; (void)param;
	SetLastError(1813);	/* ERROR_RESOURCE_TYPE_NOT_FOUND */
	return -1;
}

STD int EndDialog(void *hdlg, long result)
{
	(void)hdlg; (void)result;
	return 1;
}

/* ---- focus, activation, capture ---- */
STD void *GetActiveWindow(void) { return active_w; }
STD void *GetFocus(void) { return focus_w; }

STD void *SetFocus(void *hwnd)
{
	struct wnd *old = focus_w;
	if (hwnd && !W(hwnd))
		return 0;
	focus_w = hwnd;
	return old;
}

STD int SetForegroundWindow(void *hwnd)
{
	struct wnd *w = W(hwnd);
	if (!w)
		return 0;
	active_w = w;
	return 1;
}

STD int BringWindowToTop(void *hwnd)
{
	return W(hwnd) != 0;
}

STD void *SetCapture(void *hwnd)
{
	struct wnd *old = capture_w;
	capture_w = W(hwnd);
	return old;
}

STD int ReleaseCapture(void)
{
	capture_w = 0;
	return 1;
}

/* ---- painting stubs ---- */
STD void *BeginPaint(void *hwnd, unsigned *ps)
{
	struct wnd *w = W(hwnd);
	struct point o;
	long cw, ch;
	if (!w || !ps)
		return 0;
	client_origin(w, &o, &cw, &ch);
	memset(ps, 0, 64);
	ps[0] = (unsigned)gdi_get_screen_dc();	/* one screen surface */
	ps[1] = 1;
	ps[4] = cw; ps[5] = ch;		/* rcPaint = client rect */
	w->invalid = 0;
	return (void *)ps[0];
}

STD int EndPaint(void *hwnd, const unsigned *ps)
{
	struct wnd *w = W(hwnd);
	(void)ps;
	if (w)
		w->invalid = 0;
	return 1;
}

STD void *GetDC(void *hwnd)
{
	(void)hwnd;
	return gdi_get_screen_dc();	/* every window draws on the screen surface */
}

STD int ReleaseDC(void *hwnd, void *hdc)
{
	(void)hwnd; (void)hdc;
	return 1;
}

STD int FillRect(void *hdc, const struct rect *r, void *brush)
{
	(void)hdc; (void)r; (void)brush;
	return 1;
}

/* ---- metrics ---- */
STD int GetSystemMetrics(int idx)
{
	switch (idx) {
	case 0: case 16: return 640;
	case 1: return 480;
	case 17: return 434;
	case 2: return 16;
	case 4: case 15: return 19;
	case 5: case 6: return 1;
	case 7: case 8: return 3;
	case 11: case 12: case 13: case 14: return 32;
	case 19: return 1;
	case 32: case 33: return 4;
	case 43: return 2;
	}
	return 0;
}

/* ---- cursors and icons ---- */
STD void *LoadCursorA(void *hinst, const char *name)
{
	(void)hinst; (void)name;
	return (void *)(next_cursor += 4);
}

STD void *LoadIconA(void *hinst, const char *name)
{
	(void)hinst; (void)name;
	return (void *)(next_icon += 4);
}

static struct { void *h; struct vbe_cursor c; } curs[8];

STD void *CreateCursor(void *hinst, int xh, int yh, int w, int h, const void *a, const void *x)
{
	int i, n, stride;
	(void)hinst;
	if (w < 1 || h < 1 || w > 64 || h > 64)
		return 0;
	for (i = 0; i < 8 && curs[i].h; i++)
		;
	if (i == 8)
		return 0;
	stride = ((w + 15) / 16) * 2;
	n = stride * h;
	curs[i].c.w = w; curs[i].c.h = h; curs[i].c.hx = xh; curs[i].c.hy = yh;
	memcpy(curs[i].c.andm, a, n);
	memcpy(curs[i].c.xorm, x, n);
	return curs[i].h = (void *)(next_cursor += 4);
}

STD int DestroyCursor(void *c)
{
	int i;
	for (i = 0; i < 8; i++)
		if (curs[i].h && curs[i].h == c) {
			if (cursor_cur == (unsigned long)c) {
				cursor_cur = 0;
				vbe_cursor_set(0);
			}
			curs[i].h = 0;
		}
	return 1;
}

STD void *SetCursor(void *c)
{
	unsigned long old = cursor_cur;
	int i;
	cursor_cur = (unsigned long)c;
	vbe_cursor_set(0);
	for (i = 0; i < 8; i++)
		if (curs[i].h && curs[i].h == c)
			vbe_cursor_set(&curs[i].c);
	return (void *)old;
}

STD int ShowCursor(int show)
{
	cursor_count += show ? 1 : -1;
	vbe_cursor_show(cursor_count >= 0);
	return cursor_count;
}

STD int GetCursorPos(struct point *p)
{
	if (!p)
		return 0;
	*p = cursor_pos;
	return 1;
}

STD int SetCursorPos(long x, long y)
{
	cursor_pos.x = x; cursor_pos.y = y;
	return 1;
}

/* ---- keyboard (no translation yet) ---- */
STD short GetKeyState(int vk)
{
	unsigned char k;
	in_poll();
	if (vk < 0 || vk > 255)
		return 0;
	if (trace_on) {	/* log each distinct key polled, once */
		static unsigned char seen[256];
		if (!seen[vk]) {
			seen[vk] = 1;
			trace_flush();
			dos_puts("GKS vk ");
			put_hex(vk);
			dos_puts("\r\n");
		}
	}
	k = input_keys[vk];
	return (short)(((k & 0x80) << 8) | (k & 1));
}

STD int GetKeyboardState(unsigned char *st)
{
	if (!st)
		return 0;
	in_poll();
	memcpy(st, input_keys, 256);
	return 1;
}

/* US layout; no dead keys. Key-up (scan bit 7) and non-character keys give 0. */
STD int ToAscii(unsigned vk, unsigned scan, const unsigned char *st, unsigned short *out, unsigned flags)
{
	static const char sh_digit[] = ")!@#$%^&*(";
	int shift = st && (st[0x10] & 0x80), ch = 0;
	(void)flags;
	if (!out || (scan & 0x80))
		return 0;
	if (vk >= 'A' && vk <= 'Z') {
		int caps = st && (st[0x14] & 1);
		ch = (shift ^ caps) ? (int)vk : (int)vk + 32;
		if (st && (st[0x11] & 0x80))
			ch = vk - 'A' + 1;
	} else if (vk >= '0' && vk <= '9')
		ch = shift ? sh_digit[vk - '0'] : (int)vk;
	else if (vk >= 0x60 && vk <= 0x69)	/* numpad digits */
		ch = '0' + vk - 0x60;
	else switch (vk) {
	case 0x08: ch = 8; break;
	case 0x09: ch = 9; break;
	case 0x0d: ch = 13; break;
	case 0x1b: ch = 27; break;
	case 0x20: ch = ' '; break;
	case 0xba: ch = shift ? ':' : ';'; break;
	case 0xbb: ch = shift ? '+' : '='; break;
	case 0xbc: ch = shift ? '<' : ','; break;
	case 0xbd: ch = shift ? '_' : '-'; break;
	case 0xbe: ch = shift ? '>' : '.'; break;
	case 0xbf: ch = shift ? '?' : '/'; break;
	case 0xc0: ch = shift ? '~' : '`'; break;
	case 0xdb: ch = shift ? '{' : '['; break;
	case 0xdc: ch = shift ? '|' : '\\'; break;
	case 0xdd: ch = shift ? '}' : ']'; break;
	case 0xde: ch = shift ? '"' : '\''; break;
	}
	if (!ch)
		return 0;
	*out = (unsigned short)ch;
	return 1;
}

/* ---- clipboard ---- */
STD int OpenClipboard(void *h) { (void)h; return 1; }
STD int CloseClipboard(void) { return 1; }
STD int EmptyClipboard(void) { return 1; }

STD void *SetClipboardData(unsigned fmt, void *h)
{
	(void)fmt;
	return h;
}

/* ---- misc ---- */
STD int CharToOemBuffA(const char *src, char *dst, unsigned long n)
{
	if (n && src && dst)
		memcpy(dst, src, n);
	return 1;
}

STD int OemToCharBuffA(const char *src, char *dst, unsigned long n)
{
	return CharToOemBuffA(src, dst, n);
}

STD int WinHelpA(void *hwnd, const char *file, unsigned cmd, unsigned long data)
{
	(void)hwnd; (void)file; (void)cmd; (void)data;
	return 1;
}

STD int MessageBoxA(void *hwnd, const char *text, const char *caption, unsigned type)
{
	void *h = GetStdHandle((unsigned long)-11);
	unsigned long w;
	static unsigned count;
	(void)hwnd; (void)type;
	count++;
	if (count > 3) {
		/* headless artefact: the box is dismissed at once and games retry */
		if (trace_on)
			dos_exit(7);
		return 1;
	}
	trace_flush();
	if (!text) text = "";
	if (!caption) caption = "";
	WriteFile(h, "[MessageBox] ", 13, &w, 0);
	WriteFile(h, caption, strlen(caption), &w, 0);
	WriteFile(h, ": ", 2, &w, 0);
	WriteFile(h, text, strlen(text), &w, 0);
	WriteFile(h, "\r\n", 2, &w, 0);
	return 1;
}

#define E(n) { #n, (void *)n }
const struct k32_entry u32_table[] = {
	E(AdjustWindowRect), E(BeginPaint), E(BringWindowToTop), E(CharToOemBuffA),
	E(ClientToScreen), E(CloseClipboard), E(CreateCursor), E(CreateWindowExA),
	E(DefWindowProcA), E(DestroyCursor), E(DestroyWindow), E(DialogBoxParamA),
	E(DispatchMessageA), E(DospeInjectScancode), E(EmptyClipboard), E(EndDialog), E(EndPaint), E(FillRect),
	E(FindWindowA), E(GetActiveWindow), E(GetClientRect), E(GetCursorPos), E(GetDC),
	E(GetDlgItem), E(GetFocus), E(GetKeyboardState), E(GetKeyState), E(GetMessageA),
	E(GetSystemMetrics), E(GetWindowPlacement), E(GetWindowRect), E(InvalidateRect),
	E(IsIconic), E(LoadCursorA), E(LoadIconA), E(MessageBoxA), E(MoveWindow),
	E(OemToCharBuffA), E(OpenClipboard), E(PeekMessageA), E(RegisterClassA),
	E(ReleaseCapture), E(ReleaseDC), E(ScreenToClient), E(SendMessageA), E(SetCapture),
	E(SetClipboardData), E(SetCursor), E(SetCursorPos), E(SetFocus),
	E(SetForegroundWindow), E(SetWindowPlacement), E(SetWindowPos), E(ShowCursor),
	E(ShowWindow), E(ToAscii), E(TranslateMessage), E(UpdateWindow), E(WinHelpA),
	{ 0, 0 }
};
