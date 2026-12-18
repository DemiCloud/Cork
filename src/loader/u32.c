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
#include "pe.h"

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
	unsigned wc[10];	/* the WNDCLASS as registered */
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
	unsigned id, hinst;
	long userdata;
	void *icon[2];		/* WM_SETICON small/big */
	unsigned check;		/* stock Button BM_GETCHECK state */
	long extra[8];		/* cbWndExtra bytes (first 32) */
	struct { unsigned atom; char name[24]; void *data; } props[8];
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

/* ---- timers (WM_TIMER is synthesized on fetch, lowest priority) ---- */
#define NTIMER 16
extern STD unsigned GetTickCount(void);
static struct timer {
	void *hwnd;
	unsigned id, ms, next;
	void *proc;
	int used;
} timers[NTIMER];

static int timer_fetch(struct msg *out, void *hwnd, unsigned lo, unsigned hi)
{
	unsigned i, now = GetTickCount();
	for (i = 0; i < NTIMER; i++) {
		struct timer *t = &timers[i];
		struct msg m;
		if (!t->used || (int)(now - t->next) < 0)
			continue;
		m.hwnd = t->hwnd; m.message = 0x113; m.wparam = t->id;
		m.lparam = (long)t->proc; m.time = now; m.pt = cursor_pos;
		if (!accepts(&m, hwnd, lo, hi))
			continue;
		t->next = now + (t->ms ? t->ms : 1);
		*out = m;
		return 1;
	}
	return 0;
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
	{	/* parents paint before their children, whatever their table slots */
		int bd = 99;
		struct wnd *best = 0;
		for (i = 0; i < NWIN; i++) {
			struct wnd *w = &wins[i], *a;
			int d = 0;
			if (!w->used || !w->visible || !w->invalid)
				continue;
			for (a = w->parent; a && d < 50; a = a->parent)
				d++;
			m.hwnd = w; m.message = WM_PAINT; m.wparam = 0; m.lparam = 0;
			m.time = 0; m.pt = cursor_pos;
			if (d < bd && accepts(&m, hwnd, lo, hi)) {
				bd = d;
				best = w;
			}
		}
		if (best) {
			m.hwnd = best; m.message = WM_PAINT; m.wparam = 0; m.lparam = 0;
			m.time = 0; m.pt = cursor_pos;
			*out = m;
			return 1;
		}
	}
	return timer_fetch(out, hwnd, lo, hi);
}

/* Lazily hook DOS input, then turn pending scancodes/mouse into messages. */
static void in_poll(void)
{
	input_start();
	input_poll();
}

void *u32_key_target(void)
{
	unsigned i;
	struct wnd *any = 0;
	if (focus_w)
		return focus_w;
	if (active_w)
		return active_w;
	for (i = 0; i < NWIN; i++)	/* nothing active: the first top-level window, visible preferred */
		if (wins[i].used && !wins[i].parent && !(wins[i].style & 0x40000000)) {
			if (wins[i].visible)
				return &wins[i];
			if (!any)
				any = &wins[i];
		}
	return any;
}

/* Does the window's class have CS_DBLCLKS (double-click messages wanted)? */
int u32_wants_dblclk(void *hwnd)
{
	struct wnd *w = hwnd;
	return w && w->cls && ((w->cls->style & 0x8) || ci_eq(w->cls->name, "Button"));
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
STD void CorkInjectScancode(unsigned scancode)
{
	input_inject(scancode);
}

static unsigned last_msg_time;
static struct point last_msg_pt;

STD int PeekMessageA(struct msg *m, void *hwnd, unsigned lo, unsigned hi, unsigned flags)
{
	int r;

	in_poll();
	r = fetch(m, hwnd, lo, hi, flags & 1);
	if (r && (flags & 1)) {
		last_msg_time = GetTickCount();
		last_msg_pt = cursor_pos;
	}
	if (!r) {
		/* idle poll: let cooperative threads (music, mixer) run */
		static unsigned idle;

		if (trace_on && (++idle & 0x3FF) == 0) {
			dos_puts("PEEK idle yields ");
			put_hex(idle);
			dos_puts("\r\n");
		}
		thr_yield();
	}
	return r;
}

STD int GetMessageA(struct msg *m, void *hwnd, unsigned lo, unsigned hi)
{
	for (;;) {
		in_poll();
		if (fetch(m, hwnd, lo, hi, 1)) {
			last_msg_time = GetTickCount();
			last_msg_pt = cursor_pos;
			break;
		}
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
	if (m->message == 0x113 && m->lparam) {
		((STD void (*)(void *, unsigned, unsigned, unsigned))m->lparam)(m->hwnd, 0x113, m->wparam, m->time);
		return 0;
	}
	return SendMessageA(m->hwnd, m->message, m->wparam, m->lparam);
}

/* ---- registered window messages ---- */
static char regmsg[32][64];

STD unsigned RegisterWindowMessageA(const char *name)
{
	unsigned i, j;
	if (!name || !*name)
		return 0;
	for (i = 0; i < 32 && regmsg[i][0]; i++) {
		for (j = 0; j < 63 && regmsg[i][j] == name[j] && name[j]; j++)
			;
		if (regmsg[i][j] == name[j] || (j == 63 && !regmsg[i][63]))
			return 0xC000 + i;
	}
	if (i == 32)
		return 0;
	for (j = 0; j < 63 && name[j]; j++)
		regmsg[i][j] = name[j];
	regmsg[i][j] = 0;
	return 0xC000 + i;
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
				memcpy(classes[i].wc, wc, sizeof classes[i].wc);
			copy_name(classes[i].name, name);
			return 0xC000 + i;
		}
	SetLastError(8);	/* ERROR_NOT_ENOUGH_MEMORY */
	return 0;
}

STD long DefWindowProcA(void *hwnd, unsigned msg, unsigned wp, long lp);
STD void *SetFocus(void *hwnd);
static void activate_top(struct wnd *w);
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
	/* stock controls: registered on first use with the default proc */
	if (ci_eq(name, "Button") || ci_eq(name, "Static") || ci_eq(name, "Edit") ||
	    ci_eq(name, "ListBox") || ci_eq(name, "ComboBox") || ci_eq(name, "ScrollBar")) {
		for (i = 0; i < NCLASS; i++)
			if (!classes[i].used) {
				memset(&classes[i], 0, sizeof classes[i]);
				classes[i].used = 1;
				classes[i].proc = (wndproc_t)DefWindowProcA;
				classes[i].wc[1] = (unsigned)DefWindowProcA;
				copy_name(classes[i].name, name);
				classes[i].wc[9] = (unsigned)classes[i].name;
				return &classes[i];
			}
	}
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
	w->parent = W(parent);
	if ((style & 0x40000000) && w->parent) {	/* WS_CHILD: x,y are parent-client relative */
		struct point po; long pw, ph;
		client_origin(w->parent, &po, &pw, &ph);
		x += po.x; y += po.y;
	}
	w->rect.left = x; w->rect.top = y; w->rect.right = x + cx; w->rect.bottom = y + cy;
	w->hinst = (unsigned)hinst;
	w->id = (style & 0x40000000) ? (unsigned)menu : 0;	/* WS_CHILD: hMenu is the id */
	w->visible = (style & 0x10000000) != 0;	/* WS_VISIBLE */
	w->invalid = w->visible;
	copy_name(w->title, title);
	cs[0] = (unsigned)param; cs[1] = (unsigned)hinst; cs[2] = (unsigned)menu;
	cs[3] = (unsigned)parent; cs[4] = cy; cs[5] = cx; cs[6] = y; cs[7] = x;
	cs[8] = style; cs[9] = (unsigned)title; cs[10] = (unsigned)cname; cs[11] = exstyle;
	{	/* WH_CBT HCBT_CREATEWND: MFC binds its CWnd to the HWND here */
		unsigned cbt[2] = { (unsigned)cs, 0 };
		if (hook_call(5, 3, (unsigned)w, (long)cbt)) {
			DestroyWindow(w);
			return 0;
		}
	}
	if (w->proc(w, WM_NCCREATE, 0, (long)cs) == 0 || w->proc(w, WM_CREATE, 0, (long)cs) == -1) {
		DestroyWindow(w);
		return 0;
	}
	if (!active_w && !w->parent)
		active_w = w;
	if (!focus_w && !w->parent)
		focus_w = w;
	if (w->visible) {	/* WS_VISIBLE at creation: Windows shows and activates it now */
		w->proc(w, WM_SHOWWINDOW, 1, 0);
		if (W(w))
			activate_top(w);
	}
	return w;
}

/* Every window draws on one screen surface, so repainting a window overwrites
 * its children: invalidate the whole subtree. */
static void inval_tree(struct wnd *w)
{
	unsigned i;
	struct wnd *c, *a;
	if (!w->visible)
		return;
	w->invalid = 1;
	for (i = 0; i < NWIN; i++) {
		c = &wins[i];
		if (!c->used || !c->visible || c == w)
			continue;
		for (a = c->parent; a && a != w; a = a->parent)
			;
		if (a == w)
			c->invalid = 1;
	}
}


STD void *GetStockObject(int i);

STD unsigned GetSysColor(int i);

/* Solid colour of a brush handle as WNDCLASS.hbrBackground or FillRect take
 * it: a GDI brush, or a COLOR_xxx + 1 system colour. 0 if there is none. */
static int brush_color(void *h, unsigned *rgb)
{
	if ((unsigned)h >= 1 && (unsigned)h <= 31) {
		unsigned c = GetSysColor((int)(unsigned)h - 1);
		*rgb = (c & 255) << 16 | (c & 0xFF00) | (c >> 16 & 255);	/* COLORREF -> 0xRRGGBB */
		return 1;
	}
	return gdi_brush_rgb(h, rgb);
}

/* A top-level window went away: its area reverts to what the window under
 * it shows, erased with that window's class brush (the last overlapping
 * window that has one; it repaints over the fill if it is invalid). */
static void erase_exposed(struct wnd *w)
{
	unsigned i, rgb = 0;
	int found = 0;
	for (i = 0; i < NWIN; i++) {
		struct wnd *o = &wins[i];
		unsigned c;
		if (o->used && o != w && !o->parent && o->visible && o->cls &&
		    o->rect.left < w->rect.right && o->rect.right > w->rect.left &&
		    o->rect.top < w->rect.bottom && o->rect.bottom > w->rect.top &&
		    brush_color((void *)o->cls->wc[7], &c)) {
			rgb = c;
			found = 1;
		}
	}
	if (found)
		gdi_fill_screen(w->rect.left, w->rect.top, w->rect.right, w->rect.bottom, rgb);
}

/* A child window was hidden or destroyed: Windows repaints the parent over
 * it with the class brush (erase background). The brush of the child's
 * nearest ancestor that has one is used. */
static void erase_child(struct wnd *w)
{
	struct wnd *a;
	unsigned rgb = 0;
	for (a = w->parent; a; a = a->parent)
		if (a->cls && brush_color((void *)a->cls->wc[7], &rgb))
			break;
	if (a)
		gdi_fill_screen(w->rect.left, w->rect.top, w->rect.right, w->rect.bottom, rgb);
}

/* A window went away: what was under it must repaint. */
static void inval_under(struct wnd *w)
{
	unsigned i;
	if (w->parent) {
		inval_tree(w->parent);
		return;
	}
	for (i = 0; i < NWIN; i++) {
		struct wnd *o = &wins[i];
		if (o->used && o != w && !o->parent && o->visible &&
		    o->rect.left < w->rect.right && o->rect.right > w->rect.left &&
		    o->rect.top < w->rect.bottom && o->rect.bottom > w->rect.top)
			inval_tree(o);
	}
}

STD int DestroyWindow(void *hwnd)
{
	struct wnd *w = W(hwnd);
	if (!w) {
		SetLastError(1400);	/* ERROR_INVALID_WINDOW_HANDLE */
		return 0;
	}
	w->proc(w, WM_DESTROY, 0, 0);
	{	/* children go with their parent */
		unsigned i;
		for (i = 0; i < NWIN; i++)
			if (wins[i].used && wins[i].parent == w)
				DestroyWindow(&wins[i]);
	}
	w->proc(w, WM_NCDESTROY, 0, 0);
	if (!w->parent)
		erase_exposed(w);
	else if (w->visible)
		erase_child(w);
	inval_under(w);
	{	/* posted messages die with their window */
		unsigned i, j = 0;
		for (i = 0; i < qcount; i++)
			if (queue[i].hwnd != (void *)w)
				queue[j++] = queue[i];
		qcount = j;
	}
	if (focus_w == w) focus_w = 0;
	if (active_w == w) active_w = 0;
	if (capture_w == w) capture_w = 0;
	w->used = 0;
	if (!active_w && !w->parent) {	/* activation passes to another visible top-level window */
		unsigned i;
		for (i = 0; i < NWIN; i++)
			if (wins[i].used && wins[i].visible && !wins[i].parent &&
			    !(wins[i].style & 0x40000000)) {
				active_w = &wins[i];
				break;
			}
	}
	return 1;
}

STD long DefWindowProcA(void *hwnd, unsigned msg, unsigned wp, long lp)
{
	struct wnd *w = W(hwnd);
	if (w && w->cls && (msg == 0xF0 || msg == 0xF1) && ci_eq(w->cls->name, "Button")) {
		if (msg == 0xF0)	/* BM_GETCHECK */
			return w->check;
		w->check = wp <= 2 ? wp : 0;	/* BM_SETCHECK */
		w->invalid = 1;
		return 0;
	}
	if (w && w->parent && (msg == 0x7 || msg == 0x8 || msg == 0x201 || msg == 0x202 || msg == 0x203) &&
	    ci_eq(w->cls->name, "Button")) {
		/* stock Button: focus on press, BN_CLICKED on release inside,
		 * BN_SETFOCUS/BN_KILLFOCUS when BS_NOTIFY */
		if (msg == 0x7 || msg == 0x8) {
			if (w->style & 0x4000)
				SendMessageA(w->parent, 0x111, (w->id & 0xffff) | ((msg == 0x7 ? 6u : 7u) << 16), (long)w);
			w->invalid = 1;
		} else if (msg == 0x201 || msg == 0x203) {
			if (focus_w != w)
				SetFocus(w);
			capture_w = w;
			if (msg == 0x203 && (w->style & 0x4000))	/* BS_NOTIFY: BN_DOUBLECLICKED */
				SendMessageA(w->parent, 0x111, (w->id & 0xffff) | (5u << 16), (long)w);
		} else if (capture_w == w) {
			struct point o;
			long cw, ch, x = (short)(lp & 0xffff), y = (short)((lp >> 16) & 0xffff);
			capture_w = 0;
			client_origin(w, &o, &cw, &ch);
			if (x >= 0 && y >= 0 && x < cw && y < ch) {
				unsigned bt = w->style & 0xf;
				if (bt == 3)	/* BS_AUTOCHECKBOX */
					SendMessageA(w, 0xF1, !w->check, 0);
				else if (bt == 9) {	/* BS_AUTORADIOBUTTON */
					unsigned i;
					for (i = 0; i < NWIN; i++)
						if (wins[i].used && &wins[i] != w && wins[i].parent == w->parent &&
						    wins[i].cls && ci_eq(wins[i].cls->name, "Button") &&
						    (wins[i].style & 0xf) == 9)
							SendMessageA(&wins[i], 0xF1, 0, 0);
					SendMessageA(w, 0xF1, 1, 0);
				}
				SendMessageA(w->parent, 0x111, w->id & 0xffff, (long)w);
			}
		}
		return 0;
	}
	switch (msg) {
	case 0x80:	/* WM_SETICON */
	case 0x7F:	/* WM_GETICON */
		if (w) {
			void *old = w->icon[wp ? 1 : 0];
			if (msg == 0x80)
				w->icon[wp ? 1 : 0] = (void *)lp;
			return (long)old;
		}
		return 0;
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

/* A top-level window became visible: activate the app/window and focus it. */
static void activate_top(struct wnd *w)
{
	if ((w->style & 0x40000000) || (w->style & 0x08000000))
		return;
	static int app_active;
	active_w = w;
	if (!app_active) {	/* first top-level shown: the app becomes active */
		app_active = 1;
		w->proc(w, 0x1c, 1, 0);	/* WM_ACTIVATEAPP */
	}
	w->proc(w, 0x6, 1, 0);	/* WM_ACTIVATE */
	if (W(w)) {	/* focus the first tab stop, as DefDlgProc does */
		struct wnd *t = w;
		unsigned i;
		for (i = 0; i < NWIN; i++)
			if (wins[i].used && wins[i].parent == w && wins[i].visible &&
			    (wins[i].style & 0x10000) && !(wins[i].style & 0x08000000)) {
				t = &wins[i];
				break;
			}
		SetFocus(t);
	}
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
	if (!now && was) {
		if (w->parent)
			erase_child(w);
		inval_under(w);
	}
	if (now != was)
		w->proc(w, WM_SHOWWINDOW, now, 0);
	if (now && !was)
		activate_top(w);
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
	inval_tree(hwnd);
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

/* Deferred positions apply at once; the handle is a fixed token. */
static char defer_tok;

STD void *BeginDeferWindowPos(int n)
{
	(void)n;
	return &defer_tok;
}

STD void *DeferWindowPos(void *h, void *hwnd, void *after, long x, long y,
			 long cx, long cy, unsigned flags)
{
	if (!h || !SetWindowPos(hwnd, after, x, y, cx, cy, flags))
		return 0;
	return h;
}

STD int EndDeferWindowPos(void *h)
{
	return h != 0;
}

#define DESKTOP ((void *)0x1000)

STD int GetWindowRect(void *hwnd, struct rect *r)
{
	struct wnd *w = W(hwnd);
	if (hwnd == DESKTOP && r) {
		r->left = r->top = 0; r->right = 640; r->bottom = 480;
		return 1;
	}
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
	if (hwnd == DESKTOP && r)
		return GetWindowRect(hwnd, r);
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
	int i;
	if (!W(hdlg))
		return 0;
	for (i = NWIN - 1; i >= 0; i--)	/* topmost first, like GW_CHILD order */
		if (wins[i].used && wins[i].parent == W(hdlg) && wins[i].id == (unsigned)id)
			return &wins[i];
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
	if (old != (struct wnd *)hwnd) {
		if (old && W(old))
			SendMessageA(old, 0x8, (unsigned)hwnd, 0);	/* WM_KILLFOCUS */
		if (hwnd)
			SendMessageA(hwnd, 0x7, (unsigned)old, 0);	/* WM_SETFOCUS */
	}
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
	ps[0] = (unsigned)gdi_window_dc(o.x, o.y);	/* screen surface, client origin */
	ps[1] = 1;
	ps[4] = cw; ps[5] = ch;		/* rcPaint = client rect */
	w->invalid = 0;
	return (void *)ps[0];
}

STD int EndPaint(void *hwnd, const unsigned *ps)
{
	struct wnd *w = W(hwnd);
	if (ps)
		gdi_release_dc((void *)ps[0]);
	if (w)
		w->invalid = 0;
	return 1;
}

STD void *GetDC(void *hwnd)
{
	struct wnd *w = W(hwnd);
	struct point o;
	long cw, ch;
	if (!w)
		return gdi_get_screen_dc();	/* desktop / whole screen */
	client_origin(w, &o, &cw, &ch);
	return gdi_window_dc(o.x, o.y);	/* screen surface, client origin */
}

STD int ReleaseDC(void *hwnd, void *hdc)
{
	(void)hwnd;
	gdi_release_dc(hdc);
	return 1;
}

STD int FillRect(void *hdc, const struct rect *r, void *brush)
{
	unsigned rgb;
	if (!r || !brush_color(brush, &rgb))
		return 0;
	gdi_fill_dc(hdc, r->left, r->top, r->right, r->bottom, rgb);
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
static struct { void *h; struct vbe_cursor c; } curs[8];

extern STD void *FindResourceA(void *, const char *, const char *);
extern STD void *LoadResource(void *, void *);

static unsigned cur_le(const unsigned char *p, int n)
{
	unsigned v = 0;
	while (n--)
		v = v << 8 | p[n];
	return v;
}

/* Parse the first image of RT_GROUP_CURSOR `name` into curs[i]; 0 on failure. */
static int cursor_from_res(void *hinst, const char *name, int i)
{
	void *r = FindResourceA(hinst, name, (const char *)12);
	const unsigned char *g, *d, *pal, *xi, *am;
	unsigned id, hsz, bpp, ncol, xs, as;
	int w, h, x, y, stride;
	if (!r || !(g = LoadResource(hinst, r)))
		return 0;
	if (cur_le(g + 4, 2) < 1)
		return 0;
	id = cur_le(g + 6 + 12, 2);
	r = FindResourceA(hinst, (const char *)id, (const char *)1);
	if (!r || !(d = LoadResource(hinst, r)))
		return 0;
	hsz = cur_le(d + 4, 4);
	if (hsz < 40 || cur_le(d + 4 + 16, 4) != 0)	/* BI_RGB only */
		return 0;
	w = (int)cur_le(d + 4 + 4, 4);
	h = (int)cur_le(d + 4 + 8, 4) / 2;
	bpp = cur_le(d + 4 + 14, 2);
	if (w < 1 || h < 1 || w > 32 || h > 32)
		return 0;
	if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)
		return 0;
	ncol = 0;
	if (bpp <= 8) {
		ncol = cur_le(d + 4 + 32, 4);
		if (!ncol || ncol > (1u << bpp))
			ncol = 1u << bpp;
	}
	pal = d + 4 + hsz;
	xi = pal + ncol * 4;
	xs = ((w * bpp + 31) / 32) * 4;
	as = ((w + 31) / 32) * 4;
	am = xi + xs * h;
	stride = ((w + 15) / 16) * 2;
	memset(&curs[i].c, 0, sizeof curs[i].c);
	curs[i].c.w = w; curs[i].c.h = h;
	curs[i].c.hx = (int)cur_le(d, 2); curs[i].c.hy = (int)cur_le(d + 2, 2);
	for (y = 0; y < h; y++) {
		const unsigned char *xr = xi + xs * (h - 1 - y);
		const unsigned char *ar = am + as * (h - 1 - y);
		for (x = 0; x < w; x++) {
			int on;
			if (bpp <= 8) {
				unsigned ix = bpp == 8 ? xr[x] : bpp == 4 ?
					(xr[x / 2] >> (x & 1 ? 0 : 4)) & 15 :
					(xr[x / 8] >> (7 - (x & 7))) & 1;
				on = ix < ncol && (pal[ix * 4] | pal[ix * 4 + 1] | pal[ix * 4 + 2]);
			} else {
				const unsigned char *p = xr + x * (bpp / 8);
				on = (p[0] | p[1] | p[2]) != 0;
			}
			if (on)
				curs[i].c.xorm[y * stride + x / 8] |= 0x80 >> (x & 7);
			if (ar[x / 8] & (0x80 >> (x & 7)))
				curs[i].c.andm[y * stride + x / 8] |= 0x80 >> (x & 7);
		}
	}
	return 1;
}

STD void *LoadCursorA(void *hinst, const char *name)
{
	if (hinst && name) {
		int i;
		for (i = 0; i < 8 && curs[i].h; i++)
			;
		if (i < 8 && cursor_from_res(hinst, name, i))
			return curs[i].h = (void *)(next_cursor += 4);
	}
	return (void *)(next_cursor += 4);
}

/* Real icons: 0xRRGGBB pixels, 0xff000000 = transparent (AND mask set). */
struct icon { int w, h; unsigned px[]; };
static struct icon *icons[16];

extern STD void *HeapAlloc(void *, unsigned long, unsigned long);
extern STD int HeapFree(void *, unsigned long, void *);

static struct icon *real_icon(void *h)
{
	int i;
	for (i = 0; i < 16; i++)
		if (icons[i] && (void *)icons[i] == h)
			return icons[i];
	return 0;
}

/* Best RT_ICON of RT_GROUP_ICON `name` (prefers 32x32) as a new icon; 0 on failure. */
static struct icon *icon_from_res(void *hinst, const char *name)
{
	void *r = FindResourceA(hinst, name, (const char *)14);
	const unsigned char *g, *d, *pal, *xi, *am;
	unsigned n, k, best = 0, hsz, bpp, ncol, xs, as, id;
	int bs = 1 << 30, w, h, x, y;
	struct icon *ic;
	if (!r || !(g = LoadResource(hinst, r)))
		return 0;
	n = cur_le(g + 4, 2);
	for (k = 0; k < n && k < 32; k++) {
		const unsigned char *e = g + 6 + k * 14;
		int ew = e[0] ? e[0] : 256, sc = ew > 32 ? ew - 32 + 1000 : 32 - ew;
		if (sc < bs) { bs = sc; best = k; }
	}
	if (!n)
		return 0;
	id = cur_le(g + 6 + best * 14 + 12, 2);
	r = FindResourceA(hinst, (const char *)id, (const char *)3);
	if (!r || !(d = LoadResource(hinst, r)))
		return 0;
	hsz = cur_le(d, 4);
	if (hsz < 40 || cur_le(d + 16, 4) != 0)
		return 0;
	w = (int)cur_le(d + 4, 4);
	h = (int)cur_le(d + 8, 4) / 2;
	bpp = cur_le(d + 14, 2);
	if (w < 1 || h < 1 || w > 64 || h > 64 || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32))
		return 0;
	ncol = 0;
	if (bpp <= 8) {
		ncol = cur_le(d + 32, 4);
		if (!ncol || ncol > (1u << bpp))
			ncol = 1u << bpp;
	}
	pal = d + hsz;
	xi = pal + ncol * 4;
	xs = ((w * bpp + 31) / 32) * 4;
	as = ((w + 31) / 32) * 4;
	am = xi + xs * h;
	ic = HeapAlloc(0, 0, sizeof *ic + w * h * 4);
	if (!ic)
		return 0;
	ic->w = w; ic->h = h;
	for (y = 0; y < h; y++) {
		const unsigned char *xr = xi + xs * (h - 1 - y);
		const unsigned char *ar = am + as * (h - 1 - y);
		for (x = 0; x < w; x++) {
			const unsigned char *p;
			unsigned c;
			if (ar[x / 8] & (0x80 >> (x & 7))) {
				ic->px[y * w + x] = 0xff000000u;
				continue;
			}
			if (bpp <= 8) {
				unsigned ix = bpp == 8 ? xr[x] : bpp == 4 ?
					(xr[x / 2] >> (x & 1 ? 0 : 4)) & 15 :
					(xr[x / 8] >> (7 - (x & 7))) & 1;
				p = pal + (ix < ncol ? ix : 0) * 4;
			} else
				p = xr + x * (bpp / 8);
			c = (unsigned)p[2] << 16 | p[1] << 8 | p[0];	/* 0xRRGGBB for gdi_fill_dc */
			ic->px[y * w + x] = c;
		}
	}
	return ic;
}

STD void *LoadIconA(void *hinst, const char *name)
{
	if (hinst && name) {
		int i;
		for (i = 0; i < 16 && icons[i]; i++)
			;
		if (i < 16) {
			struct icon *ic = icon_from_res(hinst, name);
			if (ic)
				return icons[i] = ic;
		}
	}
	return (void *)(next_icon += 4);
}

STD int DrawIconEx(void *hdc, int x, int y, void *hicon, int cx, int cy, unsigned step, void *br, unsigned fl)
{
	struct icon *ic = real_icon(hicon);
	int px, py;
	(void)cx; (void)cy; (void)step; (void)br; (void)fl;
	if (!ic)
		return 1;
	for (py = 0; py < ic->h; py++)
		for (px = 0; px < ic->w; ) {
			unsigned c = ic->px[py * ic->w + px];
			int e = px + 1;
			if (c & 0xff000000u) {
				px++;
				continue;
			}
			while (e < ic->w && ic->px[py * ic->w + e] == c)
				e++;
			gdi_fill_dc(hdc, x + px, y + py, x + e, y + py + 1, c);
			px = e;
		}
	return 1;
}

STD int DrawIcon(void *hdc, int x, int y, void *hicon)
{
	return DrawIconEx(hdc, x, y, hicon, 0, 0, 0, 0, 3);
}

STD int DestroyIcon(void *hicon)
{
	int i;
	for (i = 0; i < 16; i++)
		if (icons[i] && (void *)icons[i] == hicon) {
			HeapFree(0, 0, icons[i]);
			icons[i] = 0;
		}
	return 1;
}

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

STD void *GetCursor(void)
{
	return (void *)cursor_cur;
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

STD int IsChild(void *parent, void *child)
{
	(void)parent; (void)child;
	return 0;
}

STD int SystemParametersInfoA(unsigned action, unsigned param, void *pv, unsigned winini)
{
	(void)action; (void)param; (void)pv; (void)winini;
	return 0;
}

STD int UnregisterClassA(const char *name, void *inst)
{
	(void)name; (void)inst;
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
	{	/* console text would corrupt the graphics screen; trace runs redirect stdout */
		unsigned vw, vh, vp;
		if (!trace_on && vbe_status(&vw, &vh, &vp) == 0)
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

/* ---- rectangles ---- */
STD int SetRect(struct rect *r, long l, long t, long rt, long b)
{
	if (!r)
		return 0;
	r->left = l; r->top = t; r->right = rt; r->bottom = b;
	return 1;
}

STD int OffsetRect(struct rect *r, long dx, long dy)
{
	if (!r)
		return 0;
	r->left += dx; r->right += dx; r->top += dy; r->bottom += dy;
	return 1;
}

STD int PtInRect(const struct rect *r, long x, long y)
{
	return r && x >= r->left && x < r->right && y >= r->top && y < r->bottom;
}

STD int IntersectRect(struct rect *d, const struct rect *a, const struct rect *b)
{
	struct rect t;
	t.left = a->left > b->left ? a->left : b->left;
	t.top = a->top > b->top ? a->top : b->top;
	t.right = a->right < b->right ? a->right : b->right;
	t.bottom = a->bottom < b->bottom ? a->bottom : b->bottom;
	if (t.left >= t.right || t.top >= t.bottom) {
		d->left = d->top = d->right = d->bottom = 0;
		return 0;
	}
	*d = t;
	return 1;
}

STD int AdjustWindowRectEx(struct rect *r, unsigned style, int menu, unsigned exstyle)
{
	AdjustWindowRect(r, style, menu);
	if (exstyle & 0x200) {	/* WS_EX_CLIENTEDGE */
		r->left -= 2; r->right += 2; r->top -= 2; r->bottom += 2;
	}
	return 1;
}

/* ---- wsprintfA (cdecl) ---- */
static char *fmt_pad(char *o, const char *s, int n, int width, int left, int zero)
{
	int pad = width > n ? width - n : 0;
	if (!left)
		while (pad > 0) { *o++ = zero ? '0' : ' '; pad--; }
	while (n-- > 0)
		*o++ = *s++;
	while (pad > 0) { *o++ = ' '; pad--; }
	return o;
}

static int fmt_v(char *out, const char *f, __builtin_va_list ap)
{
	char *o = out;
	while (*f) {
		int left = 0, zero = 0, plus = 0, width = 0, prec = -1, n, neg = 0, hex, sgn;
		char tmp[40], rev[40];
		unsigned long v;
		if (*f != '%') { *o++ = *f++; continue; }
		f++;
		for (;; f++) {
			if (*f == '-') left = 1;
			else if (*f == '0') zero = 1;
			else if (*f == '+') plus = 1;
			else if (*f == ' ' || *f == '#') ;
			else break;
		}
		if (*f == '*') { width = __builtin_va_arg(ap, int); f++; if (width < 0) { left = 1; width = -width; } }
		else while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
		if (*f == '.') {
			f++; prec = 0;
			if (*f == '*') { prec = __builtin_va_arg(ap, int); f++; }
			else while (*f >= '0' && *f <= '9') prec = prec * 10 + *f++ - '0';
		}
		while (*f == 'l' || *f == 'h' || *f == 'L')
			f++;
		switch (*f) {
		case 'd': case 'i': case 'u': case 'x': case 'X': {
			int k;
			hex = (*f == 'x' || *f == 'X');
			sgn = (*f == 'd' || *f == 'i');
			v = __builtin_va_arg(ap, unsigned long);
			if (sgn && (long)v < 0) { neg = 1; v = -v; }
			n = 0;
			do {
				unsigned d = hex ? v & 15 : v % 10;
				tmp[n++] = d < 10 ? '0' + d : (*f == 'X' ? 'A' : 'a') + d - 10;
				v = hex ? v >> 4 : v / 10;
			} while (v);
			while (n < prec && n < 38)
				tmp[n++] = '0';
			if (neg) tmp[n++] = '-';
			else if (plus && sgn) tmp[n++] = '+';
			for (k = 0; k < n; k++)
				rev[k] = tmp[n - 1 - k];
			if (zero && !left && prec < 0 && (neg || (plus && sgn)) && width > n) {
				*o++ = rev[0];	/* sign before the zero fill */
				o = fmt_pad(o, rev + 1, n - 1, width - 1, 0, 1);
			} else
				o = fmt_pad(o, rev, n, width, left, zero && !left && prec < 0);
			f++;
			break;
		}
		case 'c': {
			char c = (char)__builtin_va_arg(ap, int);
			o = fmt_pad(o, &c, 1, width, left, 0);
			f++;
			break;
		}
		case 's': {
			const char *s = __builtin_va_arg(ap, const char *);
			n = 0;
			if (!s) s = "(null)";
			while (s[n] && (prec < 0 || n < prec))
				n++;
			o = fmt_pad(o, s, n, width, left, 0);
			f++;
			break;
		}
		case '%':
			*o++ = '%'; f++;
			break;
		case 0:
			break;
		default:
			*o++ = *f++;
		}
	}
	*o = 0;
	return o - out;
}

__attribute__((cdecl)) int wsprintfA(char *out, const char *fmt, ...)
{
	__builtin_va_list ap;
	int n;
	__builtin_va_start(ap, fmt);
	n = fmt_v(out, fmt, ap);
	__builtin_va_end(ap);
	return n;
}

STD int wvsprintfA(char *out, const char *fmt, void *args)
{
	return fmt_v(out, fmt, (__builtin_va_list)args);
}

STD void *GetLastActivePopup(void *hwnd) { return hwnd; }
STD unsigned RegisterClassExA(const unsigned *wcex) { return RegisterClassA(wcex + 1); }
STD unsigned WaitForInputIdle(void *proc, unsigned ms) { (void)proc; (void)ms; return 0; }

/* Icons and cursors only; bitmaps (and LR_LOADFROMFILE) are not supported. */
STD void *LoadImageA(void *hinst, const char *name, unsigned type, int cx, int cy, unsigned flags)
{
	(void)cx; (void)cy;
	if (flags & 0x10)
		return 0;
	if (type == 1)
		return LoadIconA(hinst, name);
	if (type == 2)
		return LoadCursorA(hinst, name);
	return 0;
}

/* ---- window queries ---- */
STD int IsWindow(void *hwnd) { return hwnd == DESKTOP || W(hwnd) != 0; }
STD void *GetDesktopWindow(void) { return DESKTOP; }
STD void *GetForegroundWindow(void) { return active_w; }

STD void *SetActiveWindow(void *hwnd)
{
	struct wnd *old = active_w;
	if (!W(hwnd))
		return 0;
	active_w = W(hwnd);
	return old;
}

STD int IsWindowVisible(void *hwnd)
{
	struct wnd *w = W(hwnd);
	if (!w)
		return 0;
	for (; w; w = w->parent)
		if (!w->visible)
			return 0;
	return 1;
}

STD int IsWindowEnabled(void *hwnd)
{
	struct wnd *w = W(hwnd);
	return w && !(w->style & 0x08000000);	/* WS_DISABLED */
}

STD int EnableWindow(void *hwnd, int enable)
{
	struct wnd *w = W(hwnd);
	int was;
	if (!w)
		return 0;
	was = (w->style & 0x08000000) != 0;
	if (enable) w->style &= ~0x08000000u;
	else w->style |= 0x08000000u;
	if (was == (enable != 0))
		w->proc(w, 0x0A, enable != 0, 0);	/* WM_ENABLE */
	return was;
}

STD void *GetParent(void *hwnd)
{
	struct wnd *w = W(hwnd);
	return w ? (void *)w->parent : 0;
}

/* Z order: higher table slot = nearer the top (see u32_mouse_target). */
static struct wnd *z_next(struct wnd *w, struct wnd *parent, int dir)
{
	int i = w ? (int)(w - wins) + dir : (dir < 0 ? NWIN - 1 : 0);
	for (; i >= 0 && i < NWIN; i += dir)
		if (wins[i].used && wins[i].parent == parent)
			return &wins[i];
	return 0;
}

STD void *GetTopWindow(void *hwnd)
{
	if (hwnd && hwnd != DESKTOP && !W(hwnd))
		return 0;
	return z_next(0, W(hwnd), -1);
}

STD void *GetWindow(void *hwnd, unsigned cmd)
{
	struct wnd *w = W(hwnd);
	if (!w)
		return 0;
	switch (cmd) {
	case 0: return z_next(0, w->parent, -1);	/* GW_HWNDFIRST */
	case 1: return z_next(0, w->parent, 1);		/* GW_HWNDLAST */
	case 2: return z_next(w, w->parent, -1);	/* GW_HWNDNEXT */
	case 3: return z_next(w, w->parent, 1);		/* GW_HWNDPREV */
	case 4: return w->parent;			/* GW_OWNER (approx.) */
	case 5: return z_next(0, w, -1);		/* GW_CHILD */
	}
	return 0;
}

STD void *FindWindowExA(void *parent, void *after, const char *cname, const char *title)
{
	struct wnd *p = W(parent), *w = W(after);
	unsigned i = w ? (unsigned)(w - wins) + 1 : 0;
	if (!cname && !title)
		return 0;
	for (; i < NWIN; i++) {
		struct wnd *c = &wins[i];
		if (!c->used || c->parent != p)
			continue;
		if (cname && !ci_eq(c->cls->name, cname))
			continue;
		if (title && !ci_eq(c->title, title))
			continue;
		return c;
	}
	return 0;
}

STD unsigned GetWindowThreadProcessId(void *hwnd, unsigned *pid)
{
	extern STD unsigned long GetCurrentProcessId(void);
	if (pid)
		*pid = GetCurrentProcessId();	/* must match, apps skip foreign windows */
	return IsWindow(hwnd) ? 1 : 0;
}

STD int GetUpdateRgn(void *hwnd, void *rgn, int erase)
{
	struct wnd *w = W(hwnd);
	extern STD void *CreateRectRgn(int, int, int, int);
	extern STD int CombineRgn(void *, void *, void *, int);
	extern STD int DeleteObject(void *);
	(void)erase;
	/* the whole client area is invalid; region is in client coordinates */
	if (rgn) {
		int ok = w && w->invalid;
		void *t = CreateRectRgn(0, 0, ok ? w->rect.right - w->rect.left : 0, ok ? w->rect.bottom - w->rect.top : 0);
		if (t) {
			CombineRgn(rgn, t, t, 5 /* RGN_COPY */);
			DeleteObject(t);
		}
	}
	return (w && w->invalid) ? 2 : 1;	/* SIMPLEREGION : NULLREGION */
}

/* ---- window longs, text, properties ---- */
STD long GetWindowLongA(void *hwnd, int idx)
{
	struct wnd *w = W(hwnd);
	if (!w)
		return 0;
	switch (idx) {
	case -4: return (long)w->proc;		/* GWL_WNDPROC */
	case -6: return (long)w->hinst;		/* GWL_HINSTANCE */
	case -8: return (long)w->parent;	/* GWL_HWNDPARENT */
	case -12: return (long)w->id;		/* GWL_ID */
	case -16: return (long)w->style;
	case -20: return (long)w->exstyle;
	case -21: return w->userdata;
	}
	if (idx >= 0 && idx < 32 && !(idx & 3))
		return w->extra[idx / 4];
	SetLastError(87);
	return 0;
}

STD long SetWindowLongA(void *hwnd, int idx, long v)
{
	struct wnd *w = W(hwnd);
	long old = GetWindowLongA(hwnd, idx);
	if (!w)
		return 0;
	switch (idx) {
	case -4: w->proc = (wndproc_t)v; break;
	case -6: w->hinst = v; break;
	case -8: w->parent = W((void *)v); break;
	case -12: w->id = v; break;
	case -16: w->style = v; break;
	case -20: w->exstyle = v; break;
	case -21: w->userdata = v; break;
	default:
		if (idx >= 0 && idx < 32 && !(idx & 3))
			w->extra[idx / 4] = v;
	}
	return old;
}

STD long CallWindowProcA(wndproc_t proc, void *hwnd, unsigned msg, unsigned wp, long lp)
{
	return proc ? proc(hwnd, msg, wp, lp) : 0;
}

STD int GetWindowTextA(void *hwnd, char *buf, int n)
{
	struct wnd *w = W(hwnd);
	int len;
	if (!w || !buf || n <= 0)
		return 0;
	len = strlen(w->title);
	if (len > n - 1)
		len = n - 1;
	memcpy(buf, w->title, len);
	buf[len] = 0;
	return len;
}

STD int GetWindowTextLengthA(void *hwnd)
{
	struct wnd *w = W(hwnd);
	return w ? (int)strlen(w->title) : 0;
}

STD int SetWindowTextA(void *hwnd, const char *s)
{
	struct wnd *w = W(hwnd);
	if (!w)
		return 0;
	copy_name(w->title, s);
	return 1;
}

STD int GetClassNameA(void *hwnd, char *buf, int n)
{
	struct wnd *w = W(hwnd);
	int len;
	if (!w || !buf || n <= 0)
		return 0;
	len = strlen(w->cls->name);
	if (len > n - 1)
		len = n - 1;
	memcpy(buf, w->cls->name, len);
	buf[len] = 0;
	return len;
}

STD unsigned long GetClassLongA(void *hwnd, int idx)
{
	struct wnd *w = W(hwnd);
	struct wclass *c = w ? w->cls : 0;
	if (!c)
		return 0;
	switch (idx) {
	case -26: return c->wc[0];			/* GCL_STYLE */
	case -24: return (unsigned long)c->proc;	/* GCL_WNDPROC */
	case -20: return c->wc[2];			/* GCL_CBCLSEXTRA */
	case -18: return c->wc[3];			/* GCL_CBWNDEXTRA */
	case -16: return c->wc[4];			/* GCL_HMODULE */
	case -14: return c->wc[5];			/* GCL_HICON */
	case -12: return c->wc[6];			/* GCL_HCURSOR */
	case -10: return c->wc[7];			/* GCL_HBRBACKGROUND */
	case -8: return c->wc[8];			/* GCL_MENUNAME */
	}
	return 0;
}

STD unsigned long SetClassLongA(void *hwnd, int idx, unsigned long v)
{
	struct wnd *w = W(hwnd);
	struct wclass *c = w ? w->cls : 0;
	unsigned long old = GetClassLongA(hwnd, idx);
	if (!c)
		return 0;
	switch (idx) {
	case -26: c->wc[0] = v; break;
	case -24: c->proc = (wndproc_t)v; c->wc[1] = v; break;
	case -16: c->wc[4] = v; break;
	case -14: c->wc[5] = v; break;
	case -12: c->wc[6] = v; break;
	case -10: c->wc[7] = v; break;
	case -8: c->wc[8] = v; break;
	}
	return old;
}

STD int GetClassInfoA(void *hinst, const char *name, unsigned *wc)
{
	struct wclass *c = find_class(name);
	(void)hinst;
	if (!c || !wc) {
		SetLastError(1411);	/* ERROR_CLASS_DOES_NOT_EXIST */
		return 0;
	}
	memcpy(wc, c->wc, sizeof c->wc);
	wc[1] = (unsigned)c->proc;
	wc[9] = (unsigned)c->name;	/* lpszClassName */
	return 1;
}

/* WNDCLASSEX is WNDCLASS with cbSize in front and hIconSm at the end */
STD int GetClassInfoExA(void *hinst, const char *name, unsigned *wcex)
{
	unsigned wc[10];
	unsigned i;

	if (!wcex || !GetClassInfoA(hinst, name, wc))
		return 0;
	wcex[0] = 48;
	for (i = 0; i < 10; i++)
		wcex[i + 1] = wc[i];
	wcex[11] = 0;
	return 1;
}

STD void *GetSystemMenu(void *hwnd, int revert)
{
	(void)hwnd; (void)revert;
	return 0;		/* no window menus */
}

STD int MessageBoxW(void *hwnd, const unsigned short *text, const unsigned short *caption, unsigned type)
{
	char t[128], c[64];
	unsigned i;

	for (i = 0; text && text[i] && i < sizeof t - 1; i++)
		t[i] = text[i] < 128 ? (char)text[i] : '?';
	t[i] = 0;
	for (i = 0; caption && caption[i] && i < sizeof c - 1; i++)
		c[i] = caption[i] < 128 ? (char)caption[i] : '?';
	c[i] = 0;
	return MessageBoxA(hwnd, t, c, type);
}

static int prop_match(struct wnd *w, int i, const char *key)
{
	if (!w->props[i].atom && !w->props[i].name[0])
		return 0;
	if ((unsigned long)key < 0x10000)
		return w->props[i].atom == (unsigned long)key;
	return !w->props[i].atom && ci_eq(w->props[i].name, key);
}

STD void *GetPropA(void *hwnd, const char *key)
{
	struct wnd *w = W(hwnd);
	int i;
	for (i = 0; w && i < 8; i++)
		if (prop_match(w, i, key))
			return w->props[i].data;
	return 0;
}

STD int SetPropA(void *hwnd, const char *key, void *data)
{
	struct wnd *w = W(hwnd);
	int i, slot = -1;
	if (!w || !key)
		return 0;
	for (i = 0; i < 8; i++) {
		if (prop_match(w, i, key)) { slot = i; break; }
		if (slot < 0 && !w->props[i].atom && !w->props[i].name[0])
			slot = i;
	}
	if (slot < 0)
		return 0;
	if ((unsigned long)key < 0x10000) {
		w->props[slot].atom = (unsigned long)key;
		w->props[slot].name[0] = 0;
	} else {
		unsigned k;
		w->props[slot].atom = 0;
		for (k = 0; key[k] && k < 23; k++)
			w->props[slot].name[k] = key[k];
		w->props[slot].name[k] = 0;
	}
	w->props[slot].data = data;
	return 1;
}

STD void *RemovePropA(void *hwnd, const char *key)
{
	struct wnd *w = W(hwnd);
	int i;
	for (i = 0; w && i < 8; i++)
		if (prop_match(w, i, key)) {
			void *d = w->props[i].data;
			memset(&w->props[i], 0, sizeof w->props[i]);
			return d;
		}
	return 0;
}

/* ---- messages ---- */
STD int PostMessageA(void *hwnd, unsigned msg, unsigned wp, long lp)
{
	if (hwnd && hwnd != (void *)-1 && !W(hwnd)) {
		SetLastError(1400);
		return 0;
	}
	return u32_post(hwnd == (void *)-1 ? 0 : hwnd, msg, wp, lp);
}

STD void PostQuitMessage(int code)
{
	u32_post(0, WM_QUIT, code, 0);
}

/* Dialog keyboard interface for WM_KEYDOWN on a control of hdlg: Tab and
 * arrows move the focus between buttons/tab stops in creation order, Enter
 * and Space click the focused push button (WM_COMMAND to the dialog), Esc
 * sends IDCANCEL. Everything else is left to the normal dispatch. */
static int dlg_stop(struct wnd *c, struct wnd *d)
{
	return c->used && c->parent == d && c->visible && !(c->style & 0x08000000) &&
	       ((c->style & 0x10000) || ci_eq(c->cls->name, "Button"));
}

STD int IsDialogMessageA(void *hdlg, const struct msg *m)
{
	struct wnd *d = W(hdlg), *f, *n = 0;
	int i, step;
	unsigned id;
	if (!d || m->message != 0x100)
		return 0;
	f = W(m->hwnd);
	if (!f || (f != d && f->parent != d))
		return 0;
	if (f != d) {	/* control wants the key itself (DLGC_WANTALLKEYS/ARROWS/TAB) */
		long code = SendMessageA(f, 0x87, m->wparam, (long)m);
		int arrow = m->wparam >= 0x25 && m->wparam <= 0x28;
		if ((code & 4) || (arrow && (code & 1)) || (m->wparam == 9 && (code & 2)))
			return 0;
	}
	if (m->wparam == 13 && f != d && !ci_eq(f->cls->name, "Button")) {
		/* Enter in a non-button control presses the default button (IDOK) */
		struct wnd *ok = 0;
		for (i = 0; i < NWIN; i++)
			if (wins[i].used && wins[i].parent == d && wins[i].id == 1)
				ok = &wins[i];
		if (ok && (ok->style & 0x08000000))
			return 1;	/* disabled default button: key is eaten */
		SendMessageA(d, 0x111, 1, (long)ok);
		return 1;
	}
	if (m->wparam != 9 && m->wparam != 27 && !(f != d && ci_eq(f->cls->name, "Button")))
		return 0;	/* arrows/Enter/Space belong to non-button controls */
	switch (m->wparam) {
	case 9: case 0x25: case 0x26: case 0x27: case 0x28:
		step = (m->wparam == 0x25 || m->wparam == 0x26) ? -1 : 1;
		if (m->wparam == 9 && (input_keys[0x10] & 0x80))
			step = -1;
		i = f == d ? (step > 0 ? -1 : NWIN) : (int)(f - wins);
		for (i += step; i >= 0 && i < NWIN; i += step)
			if (dlg_stop(&wins[i], d)) { n = &wins[i]; break; }
		if (!n)
			for (i = step > 0 ? 0 : NWIN - 1; i >= 0 && i < NWIN; i += step)
				if (dlg_stop(&wins[i], d)) { n = &wins[i]; break; }
		if (n && n != f)
			SetFocus(n);
		return 1;
	case 13: case 32:
		if (f == d)
			return 0;
		id = f->id;
		w_post_cmd:
		SendMessageA(d, 0x111, id | (0u << 16), (long)f);	/* WM_COMMAND, BN_CLICKED */
		return 1;
	case 27:
		id = 2;
		f = d;
		goto w_post_cmd;
	}
	return 0;
}

STD long DefDlgProcA(void *hdlg, unsigned msg, unsigned wp, long lp)
{
	struct wnd *w = W(hdlg);
	if (w && w->extra[1]) {	/* DWL_DLGPROC (offset 4) */
		long (STD *dp)(void *, unsigned, unsigned, long) = (void *)w->extra[1];
		long r = dp(hdlg, msg, wp, lp);
		if (msg == 0x110 || (msg >= 0x132 && msg <= 0x138) || msg == 0x07 || msg == 0x0f)
			return r;	/* result is the message result itself */
		if (r)
			return w->extra[0];	/* DWL_MSGRESULT */
	}
	if (msg == 0x110)
		return 0;
	return DefWindowProcA(hdlg, msg, wp, lp);
}

/* ---- dialog items ---- */
STD int GetDlgCtrlID(void *hwnd)
{
	struct wnd *w = W(hwnd);
	return w ? (int)w->id : 0;
}

STD int GetDlgItemTextA(void *hdlg, int id, char *buf, int n)
{
	return GetWindowTextA(GetDlgItem(hdlg, id), buf, n);
}

STD int SetDlgItemTextA(void *hdlg, int id, const char *s)
{
	return SetWindowTextA(GetDlgItem(hdlg, id), s);
}

STD long SendDlgItemMessageA(void *hdlg, int id, unsigned msg, unsigned wp, long lp)
{
	return SendMessageA(GetDlgItem(hdlg, id), msg, wp, lp);
}

STD int CheckDlgButton(void *hdlg, int id, unsigned state)
{
	void *h = GetDlgItem(hdlg, id);
	if (!h)
		return 0;
	SendMessageA(h, 0xF1, state, 0);	/* BM_SETCHECK */
	return 1;
}

STD unsigned IsDlgButtonChecked(void *hdlg, int id)
{
	void *h = GetDlgItem(hdlg, id);
	return h ? (unsigned)SendMessageA(h, 0xF0, 0, 0) : 0;	/* BM_GETCHECK */
}

STD int CheckRadioButton(void *hdlg, int first, int last, int check)
{
	int i;
	for (i = first; i <= last; i++)
		CheckDlgButton(hdlg, i, i == check);
	return 1;
}

STD unsigned GetDlgItemInt(void *hdlg, int id, int *ok, int is_signed)
{
	char buf[16];
	const char *p = buf;
	unsigned v = 0;
	int neg = 0, digits = 0;
	if (ok)
		*ok = 0;
	if (GetDlgItemTextA(hdlg, id, buf, sizeof buf) <= 0)
		return 0;
	while (*p == ' ')
		p++;
	if (is_signed && *p == '-') {
		neg = 1;
		p++;
	}
	for (; *p >= '0' && *p <= '9'; p++, digits++)
		v = v * 10 + (unsigned)(*p - '0');
	if (!digits || *p)
		return 0;
	if (ok)
		*ok = 1;
	return neg ? (unsigned)-(int)v : v;
}

STD int SetDlgItemInt(void *hdlg, int id, unsigned value, int is_signed)
{
	char buf[16];
	int i = 15;
	int neg = is_signed && (int)value < 0;
	unsigned v = neg ? (unsigned)-(int)value : value;
	buf[i] = 0;
	do {
		buf[--i] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	if (neg)
		buf[--i] = '-';
	return SetDlgItemTextA(hdlg, id, buf + i);
}

/* Next/previous child of the dialog in z order, wrapping; groups ignored. */
STD void *GetNextDlgGroupItem(void *hdlg, void *hctl, int prev)
{
	struct wnd *d = W(hdlg), *c = W(hctl), *n;
	if (!d)
		return 0;
	n = c ? z_next(c, d, prev ? -1 : 1) : 0;	/* tab order = creation order */
	if (!n)
		n = z_next(0, d, prev ? -1 : 1);
	return n ? n : c;
}

/* ---- resources ---- */
STD void *FindResourceA(void *mod, const char *name, const char *type);

STD int LoadStringA(void *hinst, unsigned id, char *buf, int n)
{
	const unsigned short *p;
	unsigned blk, len, i;
	void *res;
	if (!buf || n <= 0)
		return 0;
	buf[0] = 0;
	res = FindResourceA(hinst, (const char *)((id >> 4) + 1), (const char *)6);	/* RT_STRING */
	if (!res)
		return 0;
	p = (const unsigned short *)((hinst ? (unsigned)hinst : pe_main_base()) + *(const unsigned *)res);
	for (blk = 0; blk < (id & 15); blk++)
		p += 1 + *p;
	len = *p++;
	if (len > (unsigned)n - 1)
		len = n - 1;
	for (i = 0; i < len; i++)
		buf[i] = (char)p[i];
	buf[len] = 0;
	return len;
}

/* ---- drawing helpers ---- */
STD int DrawFocusRect(void *hdc, const struct rect *r)
{
	(void)hdc; (void)r;
	return 1;
}

STD int DrawEdge(void *hdc, struct rect *r, unsigned edge, unsigned flags)
{
	(void)hdc; (void)edge;
	if ((flags & 0x2000) && r) {	/* BF_ADJUST */
		r->left += 2; r->top += 2; r->right -= 2; r->bottom -= 2;
	}
	return 1;
}

static int text_width(void *hdc, const char *s, int n)
{
	typedef int (STD *ext_t)(void *, const char *, int, long *);
	ext_t f = (ext_t)k32_lookup("GDI32.dll", "GetTextExtentPoint32A");
	long sz[2];
	if (f && f(hdc, s, n, sz))
		return sz[0];
	return 8 * n;
}

/* Next line of s[0..n): [*k, *e). Single-line mode treats it all as one. */
static int next_line(const char *s, int n, int *k, int *e, int single, int first)
{
	int i;
	if (!first) {
		if (*e >= n || single)
			return 0;
		i = *e + 1;
		if (s[*e] == '\r' && i < n && s[i] == '\n')
			i++;
		*k = i;
	} else
		*k = 0;
	i = *k;
	while (i < n && (single || (s[i] != '\n' && s[i] != '\r')))
		i++;
	*e = i;
	return 1;
}

STD int DrawTextA(void *hdc, const char *s, int n, struct rect *r, unsigned fmt)
{
	typedef int (STD *out_t)(void *, int, int, const char *, int);
	out_t tout = (out_t)k32_lookup("GDI32.dll", "TextOutA");
	const int lh = 16;
	int lines = 0, maxw = 0, k, e, y, ok, single = (fmt & 0x20) != 0;
	if (!s || !r)
		return 0;
	if (n < 0)
		n = strlen(s);
	for (ok = next_line(s, n, &k, &e, single, 1); ok; ok = next_line(s, n, &k, &e, single, 0)) {
		int w = text_width(hdc, s + k, e - k);
		lines++;
		if (w > maxw) maxw = w;
	}
	if (fmt & 0x400) {	/* DT_CALCRECT */
		r->right = r->left + maxw;
		r->bottom = r->top + lines * lh;
		return lines * lh;
	}
	if (!tout)
		return lines * lh;
	y = (fmt & 8) ? r->bottom - lines * lh :
	    (fmt & 4) ? r->top + (r->bottom - r->top - lines * lh) / 2 : r->top;
	for (ok = next_line(s, n, &k, &e, single, 1); ok; ok = next_line(s, n, &k, &e, single, 0)) {
		int w = text_width(hdc, s + k, e - k);
		long x = (fmt & 1) ? r->left + (r->right - r->left - w) / 2 :
			 (fmt & 2) ? r->right - w : r->left;
		tout(hdc, x, y, s + k, e - k);
		y += lh;
	}
	return lines * lh;
}

#define E(n) { #n, (void *)n }
/* ---- small USER32 additions needed by the network/provider DLLs ---- */
STD unsigned WaitForMultipleObjects(unsigned n, void *const *hs, int all, unsigned ms);
STD unsigned MsgWaitForMultipleObjects(unsigned n, void *const *hs, int all, unsigned ms,
				       unsigned mask)
{
	(void)mask;
	if (qcount)
		return n;
	return WaitForMultipleObjects(n, hs, all, ms);
}

STD unsigned CharLowerBuffA(char *s, unsigned n)
{
	unsigned i;
	for (i = 0; i < n; i++)
		if (s[i] >= 'A' && s[i] <= 'Z')
			s[i] = (char)(s[i] + 32);
	return n;
}

STD void *GetCapture(void) { return capture_w; }
STD void *GetDCEx(void *hwnd, void *rgn, unsigned flags) { (void)rgn; (void)flags; return GetDC(hwnd); }
STD unsigned GetSysColor(int i)
{
	switch (i) {
	case 5: case 9: case 15: return 0xffffff;	/* window, window text? (approx.) */
	default: return i == 8 || i == 18 ? 0 : 0xc0c0c0;
	}
}
STD int SetSysColors(int n, const int *idx, const unsigned *rgb) { (void)n; (void)idx; (void)rgb; return 1; }
STD unsigned SetTimer(void *hwnd, unsigned id, unsigned ms, void *proc)
{
	unsigned i;
	struct timer *t = 0;
	if (!hwnd)
		id = 0x1000;	/* hwnd-less timers get a fresh id below */
	for (i = 0; i < NTIMER; i++) {
		if (timers[i].used && timers[i].hwnd == hwnd && hwnd && timers[i].id == id) {
			t = &timers[i];
			break;
		}
	}
	for (i = 0; !t && i < NTIMER; i++)
		if (!timers[i].used)
			t = &timers[i];
	if (!t)
		return 0;
	if (!hwnd) {
		unsigned n = 0x1000, j;
		for (j = 0; j < NTIMER; j++)
			if (timers[j].used && !timers[j].hwnd && timers[j].id >= n)
				n = timers[j].id + 1;
		id = n;
	}
	t->used = 1; t->hwnd = hwnd; t->id = id; t->ms = ms; t->proc = proc;
	t->next = GetTickCount() + ms;
	return id;
}
STD int KillTimer(void *hwnd, unsigned id)
{
	unsigned i;
	for (i = 0; i < NTIMER; i++) {
		if (timers[i].used && timers[i].hwnd == hwnd && timers[i].id == id) {
			timers[i].used = 0;
			return 1;
		}
	}
	return 0;
}
STD int MessageBeep(unsigned t) { (void)t; return 1; }
STD int FrameRect(void *hdc, const struct rect *r, void *brush) { (void)hdc; (void)r; (void)brush; return 1; }
STD void *GetNextDlgTabItem(void *hdlg, void *hctl, int prev)
{
	struct wnd *d = W(hdlg), *f = W(hctl), *n = 0;
	int i, step = prev ? -1 : 1;
	if (!d)
		return 0;
	i = f ? (int)(f - wins) : (step > 0 ? -1 : NWIN);
	for (i += step; i >= 0 && i < NWIN; i += step)
		if (dlg_stop(&wins[i], d)) { n = &wins[i]; break; }
	if (!n)
		for (i = step > 0 ? 0 : NWIN - 1; i >= 0 && i < NWIN; i += step)
			if (dlg_stop(&wins[i], d)) { n = &wins[i]; break; }
	return n;
}

/* ---- misc USER32 additions ---- */
STD int CopyRect(struct rect *d, const struct rect *s)
{
	if (!d || !s)
		return 0;
	*d = *s;
	return 1;
}

STD int IsRectEmpty(const struct rect *r)
{
	return !r || r->left >= r->right || r->top >= r->bottom;
}

STD int EqualRect(const struct rect *a, const struct rect *b)
{
	return a && b && a->left == b->left && a->top == b->top &&
	       a->right == b->right && a->bottom == b->bottom;
}

STD int InflateRect(struct rect *r, long dx, long dy)
{
	if (!r)
		return 0;
	r->left -= dx; r->right += dx; r->top -= dy; r->bottom += dy;
	return 1;
}

STD int UnionRect(struct rect *d, const struct rect *a, const struct rect *b)
{
	struct rect t;
	int ea = IsRectEmpty(a), eb = IsRectEmpty(b);
	if (ea && eb) {
		d->left = d->top = d->right = d->bottom = 0;
		return 0;
	}
	if (ea) { *d = *b; return 1; }
	if (eb) { *d = *a; return 1; }
	t.left = a->left < b->left ? a->left : b->left;
	t.top = a->top < b->top ? a->top : b->top;
	t.right = a->right > b->right ? a->right : b->right;
	t.bottom = a->bottom > b->bottom ? a->bottom : b->bottom;
	*d = t;
	return 1;
}

STD unsigned GetDoubleClickTime(void) { return 500; }

STD long GetMessageTime(void) { return (long)last_msg_time; }

STD unsigned long GetMessagePos(void)
{
	return ((unsigned long)last_msg_pt.x & 0xFFFF) | ((unsigned long)last_msg_pt.y << 16);
}

STD void *WindowFromPoint(long x, long y)
{
	int i;
	for (i = NWIN - 1; i >= 0; i--) {
		struct wnd *c = &wins[i];
		if (c->used && IsWindowVisible(c) && x >= c->rect.left && x < c->rect.right &&
		    y >= c->rect.top && y < c->rect.bottom)
			return c;
	}
	return 0;
}

static struct rect clip_rect;
static int clip_on;

STD int ClipCursor(const struct rect *r)
{
	clip_on = r != 0;
	if (r)
		clip_rect = *r;
	return 1;
}

STD short GetAsyncKeyState(int vk)
{
	return GetKeyState(vk) & (short)0x8000;
}

STD unsigned MapVirtualKeyA(unsigned code, unsigned type)
{
	if (type == 2) {	/* VK -> char (unshifted) */
		if (code >= '0' && code <= '9')
			return code;
		if (code >= 'A' && code <= 'Z')
			return code;
		if (code == 0x20)
			return ' ';
		return 0;
	}
	if (type == 0) {	/* VK -> set-1 scancode */
		static const unsigned char row[3][10] = {
			{ 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19 },	/* QWERTYUIOP */
			{ 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0 },	/* ASDFGHJKL */
			{ 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32, 0, 0, 0 }		/* ZXCVBNM */
		};
		static const char *const rows[3] = { "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" };
		int r, c;
		if (code >= '1' && code <= '9')
			return code - '1' + 2;
		if (code == '0')
			return 0x0B;
		for (r = 0; r < 3; r++)
			for (c = 0; rows[r][c]; c++)
				if (rows[r][c] == (char)code)
					return row[r][c];
		switch (code) {
		case 0x1B: return 0x01;
		case 0x08: return 0x0E;
		case 0x09: return 0x0F;
		case 0x0D: return 0x1C;
		case 0x20: return 0x39;
		case 0x10: return 0x2A;
		case 0x11: return 0x1D;
		case 0x12: return 0x38;
		case 0x70: case 0x71: case 0x72: case 0x73: case 0x74:
		case 0x75: case 0x76: case 0x77: case 0x78: case 0x79:
			return code - 0x70 + 0x3B;
		}
	}
	return 0;
}

STD int ValidateRect(void *hwnd, const struct rect *r)
{
	struct wnd *w = W(hwnd);
	struct rect c;
	if (!w)
		return 0;
	if (!r || (GetClientRect(hwnd, &c), r->left <= c.left && r->top <= c.top &&
	           r->right >= c.right && r->bottom >= c.bottom))
		w->invalid = 0;
	return 1;
}

STD int GetUpdateRect(void *hwnd, struct rect *r, int erase)
{
	struct wnd *w = W(hwnd);
	(void)erase;
	if (!w)
		return 0;
	if (w->invalid) {
		if (r)
			GetClientRect(hwnd, r);
		return 1;
	}
	if (r)
		r->left = r->top = r->right = r->bottom = 0;
	return 0;
}

STD int ScrollWindow(void *hwnd, long dx, long dy, const struct rect *r, const struct rect *clip)
{
	(void)dx; (void)dy; (void)r; (void)clip;
	if (!W(hwnd))
		return 0;
	((struct wnd *)hwnd)->invalid = 1;
	return 1;
}

STD int EnumWindows(int (STD *cb)(void *, long), long lp)
{
	int i;
	for (i = NWIN - 1; i >= 0; i--)
		if (wins[i].used && !wins[i].parent && wins[i].visible &&
		    !cb(&wins[i], lp))
			break;
	return 1;
}

STD void *SetParent(void *hwnd, void *parent)
{
	struct wnd *w = W(hwnd), *old;
	if (!w)
		return 0;
	old = w->parent;
	w->parent = (parent && parent != DESKTOP) ? W(parent) : 0;
	return old;
}

const struct k32_entry u32_table[] = {
	E(CopyRect), E(IsRectEmpty), E(EqualRect), E(InflateRect), E(UnionRect),
	E(GetDoubleClickTime), E(GetMessageTime), E(GetMessagePos), E(WindowFromPoint),
	E(ClipCursor), E(GetAsyncKeyState), E(MapVirtualKeyA), E(ValidateRect),
	E(GetUpdateRect), E(ScrollWindow), E(EnumWindows), E(SetParent),
	E(AdjustWindowRectEx), E(CallWindowProcA), E(DefDlgProcA), E(DrawEdge), E(DrawFocusRect),
	E(DrawTextA), E(EnableWindow), E(FindWindowExA), E(GetClassInfoA), E(GetClassInfoExA), E(GetSystemMenu), E(MessageBoxW),E(GetClassLongA),
	E(SetClassLongA), E(GetClassNameA), E(GetDesktopWindow), E(GetDlgCtrlID),
	E(CheckDlgButton), E(IsDlgButtonChecked), E(CheckRadioButton), E(GetDlgItemInt), E(SetDlgItemInt), E(GetDlgItemTextA), E(SetDlgItemTextA), E(SendDlgItemMessageA), E(GetNextDlgGroupItem),
	E(GetForegroundWindow), E(GetParent), E(GetPropA), E(SetPropA), E(RemovePropA),
	E(GetTopWindow), E(GetUpdateRgn), E(GetWindow), E(GetWindowLongA), E(SetWindowLongA),
	E(GetWindowTextA), E(SetWindowTextA), E(GetWindowTextLengthA), E(GetWindowThreadProcessId),
	E(IntersectRect), E(IsDialogMessageA), E(IsWindow), E(IsWindowEnabled), E(IsWindowVisible),
	E(LoadStringA), E(OffsetRect), E(PostMessageA), E(PostQuitMessage), E(PtInRect),
	E(SetActiveWindow), E(wvsprintfA), E(GetLastActivePopup), E(RegisterClassExA),
	E(WaitForInputIdle), E(LoadImageA), E(SetRect), E(wsprintfA),
	E(AdjustWindowRect), E(BeginPaint), E(BringWindowToTop), E(CharToOemBuffA),
	E(ClientToScreen), E(CloseClipboard), E(CreateCursor), E(CreateWindowExA),
	E(DefWindowProcA), E(DestroyCursor), E(DestroyWindow), E(DialogBoxParamA),
	E(DispatchMessageA), E(CorkInjectScancode), E(EmptyClipboard), E(EndDialog), E(EndPaint), E(FillRect),
	E(FindWindowA), E(GetActiveWindow), E(GetClientRect), E(GetCursor), E(GetCursorPos), E(GetDC),
	E(GetDlgItem), E(GetFocus), E(GetKeyboardState), E(GetKeyState), E(GetMessageA),
	E(GetSystemMetrics), E(GetWindowPlacement), E(GetWindowRect), E(InvalidateRect),
	E(IsIconic), E(LoadCursorA), E(LoadIconA), E(DrawIcon), E(DrawIconEx), E(DestroyIcon), E(MessageBoxA), E(MoveWindow), E(BeginDeferWindowPos), E(DeferWindowPos), E(EndDeferWindowPos),
	E(OemToCharBuffA), E(OpenClipboard), E(PeekMessageA), E(RegisterClassA), E(RegisterWindowMessageA),
	E(ReleaseCapture), E(ReleaseDC), E(ScreenToClient), E(SendMessageA), E(SetCapture),
	E(SetClipboardData), E(SetCursor), E(SetCursorPos), E(SetFocus),
	E(SetForegroundWindow), E(SetWindowPlacement), E(SetWindowPos), E(ShowCursor),
	E(IsChild), E(SystemParametersInfoA), E(UnregisterClassA),
	E(MsgWaitForMultipleObjects), E(CharLowerBuffA), E(GetCapture), E(GetDCEx), E(GetSysColor),
	E(SetSysColors), E(SetTimer), E(KillTimer), E(MessageBeep), E(FrameRect), E(GetNextDlgTabItem),
	E(ShowWindow), E(ToAscii), E(TranslateMessage), E(UpdateWindow), E(WinHelpA),
	{ 0, 0 }
};
