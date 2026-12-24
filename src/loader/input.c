/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DOS keyboard (IRQ1 scancodes) and mouse (INT 33h polling) feeding USER32.
 * The IRQ handler only pushes raw scancodes into a ring; decoding into VK
 * state and window messages happens in input_poll, called from built-ins. */
#include "input.h"
#include "util.h"
#include "dos.h"
#include "irq.h"
#include "trace.h"

int u32_post(void *hwnd, unsigned msg, unsigned wp, long lp);
void *u32_key_target(void);
void *u32_mouse_target(long x, long y, long *cx, long *cy);
void u32_set_cursor(long x, long y);
void u32_post_move(void *hwnd, unsigned wp, long lp);
int u32_wants_dblclk(void *hwnd);

enum {
	RING = 64,
	WM_KEYDOWN = 0x100, WM_KEYUP = 0x101, WM_CHAR = 0x102,
	WM_SYSKEYDOWN = 0x104, WM_SYSKEYUP = 0x105,
	WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN = 0x201, WM_LBUTTONUP = 0x202,
	WM_RBUTTONDOWN = 0x204, WM_RBUTTONUP = 0x205,
	WM_MBUTTONDOWN = 0x207, WM_MBUTTONUP = 0x208,
	VK_BACK = 8, VK_TAB = 9, VK_RETURN = 13, VK_SHIFT = 0x10, VK_CONTROL = 0x11,
	VK_MENU = 0x12, VK_CAPITAL = 0x14, VK_ESCAPE = 0x1b, VK_SPACE = 0x20,
	VK_NUMLOCK = 0x90, VK_SCROLL = 0x91, VK_LSHIFT = 0xa0
};

unsigned char input_keys[256];

/* Shared with the IRQ handler; head is written only there, tail only here. */
volatile unsigned char input_ring[RING];
volatile unsigned input_head, input_tail;
/* Read through %cs by the handler. */
unsigned short input_dsel;
struct { unsigned eip; unsigned short cs; } __attribute__((packed)) input_old;

static int started, mouse_ok;
static long mouse_x, mouse_y;
static unsigned mouse_btn;
static unsigned short saved_cs;
static unsigned saved_eip;

void input_irq1(void);
__asm__(
	".text\n"
	".globl _input_irq1\n"
	"_input_irq1:\n\t"
	"pushal\n\t"
	"push %ds\n\t"
	"push %es\n\t"
	"movw %cs:_input_dsel, %ax\n\t"
	"movw %ax, %ds\n\t"
	"movw %ax, %es\n\t"
	"xorl %eax, %eax\n\t"
	"inb $0x60, %al\n\t"
	"movl _input_head, %ecx\n\t"
	"leal 1(%ecx), %edx\n\t"
	"andl $63, %edx\n\t"
	"cmpl _input_tail, %edx\n\t"
	"je 1f\n\t"
	"movb %al, _input_ring(%ecx)\n\t"
	"movl %edx, _input_head\n"
	"1:\tpop %es\n\t"
	"pop %ds\n\t"
	"popal\n\t"
	"ljmpl *%cs:_input_old\n"
);

static int int33(unsigned *ax, unsigned *bx, unsigned *cx, unsigned *dx)
{
	__asm__ volatile ("int $0x33"
			  : "+a"(*ax), "+b"(*bx), "+c"(*cx), "+d"(*dx)
			  : : "memory", "cc");
	return 0;
}

static int dpmi_vec(unsigned ax, unsigned char n, unsigned *cx, unsigned *dx)
{
	unsigned char cf;
	unsigned a = ax;
	__asm__ volatile ("int $0x31\n\tsetc %3"
			  : "+a"(a), "+c"(*cx), "+d"(*dx), "=m"(cf)
			  : "b"((unsigned)n) : "memory", "cc");
	return cf;
}

void input_start(void)
{
	unsigned cx = 0, dx = 0, ax, bx;
	unsigned short cs, ds;
	if (started)
		return;
	started = 1;
	__asm__ volatile ("movw %%cs, %0\n\tmovw %%ds, %1" : "=r"(cs), "=r"(ds));
	input_dsel = ds;
	input_keys[VK_NUMLOCK] |= 1;
	if (!dpmi_vec(0x0204, 9, &cx, &dx)) {
		saved_cs = (unsigned short)cx;
		saved_eip = dx;
		input_old.eip = dx;
		input_old.cs = (unsigned short)cx;
		input_head = input_tail = 0;
		if (dpmi_vec(0x0205, 9, &(unsigned){ cs }, &(unsigned){ (unsigned)input_irq1 })) {
			saved_cs = 0;
			saved_eip = 0;
		}
	}
	/* Mouse: only touch INT 33h when a real-mode handler is installed. */
	cx = dx = 0;
	if (dpmi_vec(0x0200, 0x33, &cx, &dx) || (cx == 0 && dx == 0))
		return;
	ax = 0; bx = cx = dx = 0;
	int33(&ax, &bx, &cx, &dx);
	if ((ax & 0xffff) != 0xffff)
		return;
	mouse_ok = 1;
	ax = 7; cx = 0; dx = 639; int33(&ax, &bx, &cx, &dx);
	ax = 8; cx = 0; dx = 479; int33(&ax, &bx, &cx, &dx);
	/* Prime the last position so the first poll posts nothing. */
	ax = 3; bx = cx = dx = 0;
	int33(&ax, &bx, &cx, &dx);
	mouse_btn = bx & 7;
	mouse_x = (long)(cx & 0xffff);
	mouse_y = (long)(dx & 0xffff);
}

void input_stop(void)
{
	if (!started)
		return;
	started = 0;
	if (saved_cs)
		dpmi_vec(0x0205, 9, &(unsigned){ saved_cs }, &(unsigned){ saved_eip });
	saved_cs = 0;
}

/* ---- scancode decoding ---- */

/* Set 1 make code -> VK, no prefix. */
static const unsigned char vk_main[0x59] = {
	[0x01] = 0x1b,
	[0x02] = '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0xbd, 0xbb, 8, 9,
	[0x10] = 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', 0xdb, 0xdd, 13, 0x11,
	[0x1e] = 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', 0xba, 0xde, 0xc0, 0xa0, 0xdc,
	[0x2c] = 'Z', 'X', 'C', 'V', 'B', 'N', 'M', 0xbc, 0xbe, 0xbf, 0xa1, 0x6a, 0x12, 0x20, 0x14,
	[0x3b] = 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x90, 0x91,
	[0x47] = 0x67, 0x68, 0x69, 0x6d, 0x64, 0x65, 0x66, 0x6b, 0x61, 0x62, 0x63, 0x60, 0x6e,
	[0x57] = 0x7a, 0x7b
};
/* Keypad VKs (0x60..0x6e) with NumLock off. */
static unsigned char pad_nav(unsigned char vk)
{
	switch (vk) {
	case 0x60: return 0x2d;	/* Ins */
	case 0x61: return 0x23;	/* End */
	case 0x62: return 0x28;
	case 0x63: return 0x22;
	case 0x64: return 0x25;
	case 0x65: return 0x0c;
	case 0x66: return 0x27;
	case 0x67: return 0x24;
	case 0x68: return 0x26;
	case 0x69: return 0x21;
	case 0x6e: return 0x2e;
	}
	return vk;
}

static unsigned char vk_ext(unsigned sc)
{
	switch (sc) {
	case 0x1c: return VK_RETURN;
	case 0x1d: return 0xa3;
	case 0x35: return 0x6f;
	case 0x37: return 0x2c;
	case 0x38: return 0xa5;
	case 0x47: return 0x24;
	case 0x48: return 0x26;
	case 0x49: return 0x21;
	case 0x4b: return 0x25;
	case 0x4d: return 0x27;
	case 0x4f: return 0x23;
	case 0x50: return 0x28;
	case 0x51: return 0x22;
	case 0x52: return 0x2d;
	case 0x53: return 0x2e;
	case 0x5b: return 0x5b;
	case 0x5c: return 0x5c;
	case 0x5d: return 0x5d;
	}
	return 0;
}

static const char ch_lo[0x36] =
	"\0\0" "1234567890-=" "\0\0" "qwertyuiop[]" "\0\0" "asdfghjkl;'`" "\0\\" "zxcvbnm,./";
static const char ch_hi[0x36] =
	"\0\0" "!@#$%^&*()_+" "\0\0" "QWERTYUIOP{}" "\0\0" "ASDFGHJKL:\"~" "\0|" "ZXCVBNM<>?";

static unsigned make_char(unsigned vk, unsigned sc, int ext)
{
	int shift = input_keys[VK_SHIFT] & 0x80, caps = input_keys[VK_CAPITAL] & 1;
	unsigned c = 0;
	if (vk == VK_RETURN) return 13;
	if (vk == VK_TAB) return 9;
	if (vk == VK_BACK) return 8;
	if (vk == VK_ESCAPE) return 27;
	if (vk == VK_SPACE) return ' ';
	if (vk >= 0x60 && vk <= 0x69) return '0' + (vk - 0x60);
	if (vk >= 0x6a && vk <= 0x6f) return "*+\0-./"[vk - 0x6a];
	if (ext || sc >= 0x36)
		return 0;
	c = (unsigned char)(shift ? ch_hi[sc] : ch_lo[sc]);
	if (vk >= 'A' && vk <= 'Z') {
		if (caps)
			c ^= 0x20;
		if (input_keys[VK_CONTROL] & 0x80)
			return vk - 0x40;
	}
	return c;
}

static void set_key(unsigned vk, int down)
{
	input_keys[vk] = (unsigned char)((input_keys[vk] & 1) | (down ? 0x80 : 0));
	if (vk >= 0xa0 && vk <= 0xa5) {
		unsigned g = VK_SHIFT + ((vk - 0xa0) >> 1);
		unsigned l = 0xa0 + 2 * (g - VK_SHIFT);
		input_keys[g] = (unsigned char)((input_keys[l] | input_keys[l + 1]) & 0x80);
	}
}

unsigned char input_dik[256];
long input_mdx, input_mdy;
unsigned input_mbtn;

#define KQ_N 64
static struct { unsigned char ofs, data; } kq[KQ_N];
static unsigned kq_head, kq_n;
int input_kq_on;

int input_kq_pop(unsigned *ofs, unsigned *data, int peek)
{
	if (!kq_n)
		return 0;
	*ofs = kq[kq_head].ofs;
	*data = kq[kq_head].data;
	if (!peek) {
		kq_head = (kq_head + 1) % KQ_N;
		kq_n--;
	}
	return 1;
}

static void key_event(unsigned sc, int ext, int release)
{
	input_dik[(sc | (ext ? 0x80 : 0)) & 0xff] = release ? 0 : 0x80;
	if (input_kq_on) {
		if (kq_n == KQ_N) {	/* full: drop the oldest */
			kq_head = (kq_head + 1) % KQ_N;
			kq_n--;
		}
		kq[(kq_head + kq_n) % KQ_N].ofs = (unsigned char)((sc | (ext ? 0x80 : 0)) & 0xff);
		kq[(kq_head + kq_n) % KQ_N].data = release ? 0 : 0x80;
		kq_n++;
	}
	unsigned vk, gvk, prev;
	unsigned long lp;
	int alt;
	void *w;

	vk = ext ? vk_ext(sc) : (sc < sizeof vk_main ? vk_main[sc] : 0);
	if (!ext && vk >= 0x60 && vk <= 0x6e && !(input_keys[VK_NUMLOCK] & 1))
		vk = pad_nav((unsigned char)vk);
	if (!vk)
		return;
	if (vk == 0x11)
		vk = 0xa2;	/* left Ctrl */
	else if (vk == 0x12)
		vk = 0xa4;	/* left Alt */
	gvk = (vk >= 0xa0 && vk <= 0xa5) ? VK_SHIFT + ((vk - 0xa0) >> 1) : vk;

	if (trace_on) {
		trace_flush();
		dos_puts(release ? "K up " : "K down ");
		put_hex(vk);
		dos_puts("\r\n");
	}
	prev = (input_keys[vk] & 0x80) != 0;
	set_key(vk, !release);
	if (!release && !prev && (gvk == VK_CAPITAL || gvk == VK_NUMLOCK || gvk == VK_SCROLL))
		input_keys[gvk] ^= 1;
	alt = (input_keys[VK_MENU] & 0x80) != 0;
	lp = 1ul | ((unsigned long)sc << 16) | ((unsigned long)(ext != 0) << 24) |
	     ((unsigned long)alt << 29) | ((unsigned long)(release ? 1 : prev) << 30) |
	     ((unsigned long)(release != 0) << 31);
	w = u32_key_target();
	if (alt || gvk == VK_MENU)
		u32_post(w, release ? WM_SYSKEYUP : WM_SYSKEYDOWN, gvk, (long)lp);
	else
		u32_post(w, release ? WM_KEYUP : WM_KEYDOWN, gvk, (long)lp);
	if (!release && !alt && gvk != VK_MENU) {
		unsigned c = make_char(gvk, sc, ext);
		if (c)
			u32_post(w, WM_CHAR, c, (long)(lp & 0x3fffffffu));
	}
}

static int pfx_ext, pfx_skip;

static void decode(unsigned b)
{
	b &= 0xff;
	if (pfx_skip) {
		pfx_skip--;
		return;
	}
	if (b == 0xe0) { pfx_ext = 1; return; }
	if (b == 0xe1) { pfx_skip = 2; return; }
	{
		int ext = pfx_ext, rel = (b & 0x80) != 0;
		unsigned sc = b & 0x7f;
		pfx_ext = 0;
		if (ext && (sc == 0x2a || sc == 0x36))	/* fake shifts */
			return;
		if (sc == 0 || sc > 0x5d)
			return;
		key_event(sc, ext, rel);
	}
}

void input_inject(unsigned sc)
{
	input_poll();
	decode(sc);
}

/* ---- scripted mouse (dev harness) ----
 * If CORK.INP exists in the current directory (or in C:\, where doszer
 * injects it: the game disc is read-only), its lines "K MS SC" (key) and "MS X Y B" (decimal;
 * MS = milliseconds since start, B = button mask) replace the INT 33h state
 * once irq_ticks reaches MS. Headless probes cannot move a mouse. */
#define INPMAX 4096
static struct { unsigned ms, x, y, b; } inp[INPMAX];
static unsigned inp_n, inp_i;
static int inp_ok;
/* Scripted keys: lines "K MS SC" (SC = raw set-1 scancode, break = make+128). */
static struct { unsigned ms, sc; } ink[INPMAX];
static unsigned ink_n, ink_i;

static void inp_load(void)
{
	static char buf[65536];
	unsigned n = 0, i = 0, v[4], k = 0, have = 0, isk = 0;
	int h = dos_open("CORK.INP");
	if (h < 0)
		h = dos_open("C:\\CORK.INP");	/* shell batches change drive */
	inp_ok = 1;
	if (h < 0)
		return;
	n = (unsigned)dos_read(h, buf, sizeof buf - 1);
	dos_close(h);
	if ((int)n < 0)
		return;
	for (i = 0; i <= n; i++) {
		char c = i < n ? buf[i] : '\n';
		if (c == 'K' || c == 'k')
			isk = 1;
		if (c >= '0' && c <= '9') {
			if (k < 4) { v[k] = (have ? v[k] : 0) * 10 + (unsigned)(c - '0'); have = 1; }
		} else {
			if (have) k++;
			have = 0;
			if (c == '\n') {
				if (isk && k == 2 && ink_n < INPMAX) {
					ink[ink_n].ms = v[0]; ink[ink_n].sc = v[1];
					ink_n++;
				} else if (!isk && k == 4 && inp_n < INPMAX) {
					inp[inp_n].ms = v[0]; inp[inp_n].x = v[1];
					inp[inp_n].y = v[2]; inp[inp_n].b = v[3];
					inp_n++;
				}
				k = 0;
				isk = 0;
			}
		}
	}
	if (inp_n)
		mouse_ok = 1;
}

/* ---- mouse ---- */
static void mouse_poll(void)
{
	unsigned ax = 3, bx = 0, cx = 0, dx = 0, b, i, mk;
	long x, y, cxl, cyl;
	void *w;
	static const unsigned dn[3] = { WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN };
	static const unsigned upm[3] = { WM_LBUTTONUP, WM_RBUTTONUP, WM_MBUTTONUP };
	static const unsigned mkf[3] = { 1, 2, 0x10 };
	static void *dc_win[3];
	static unsigned dc_time[3];
	static long dc_x[3], dc_y[3];
	if (!inp_ok)
		inp_load();
	while (ink_i < ink_n && ink[ink_i].ms <= irq_ticks)
		decode(ink[ink_i++].sc);
	if (!mouse_ok)
		return;
	if (inp_n) {
		static unsigned sx, sy, sb;
		while (inp_i < inp_n && inp[inp_i].ms <= irq_ticks) {
			sx = inp[inp_i].x; sy = inp[inp_i].y; sb = inp[inp_i].b;
			inp_i++;
		}
		bx = sb; cx = sx; dx = sy;
	} else
		int33(&ax, &bx, &cx, &dx);
	b = bx & 7;
	x = (long)(cx & 0xffff);
	y = (long)(dx & 0xffff);
	if (x > 639) x = 639;
	if (y > 479) y = 479;
	if (trace_on && (x != mouse_x || y != mouse_y || b != mouse_btn)) {
		dos_puts("  MOUSE "); put_hex(x); dos_puts(" "); put_hex(y);
		dos_puts(" "); put_hex(b); dos_puts("\n");
	}
	if (x == mouse_x && y == mouse_y && b == mouse_btn)
		return;
	u32_set_cursor(x, y);
	w = u32_mouse_target(x, y, &cxl, &cyl);
	mk = 0;
	for (i = 0; i < 3; i++)
		if (b & (1u << i))
			mk |= mkf[i];
	if (input_keys[VK_SHIFT] & 0x80) mk |= 4;
	if (input_keys[VK_CONTROL] & 0x80) mk |= 8;
	{
		long lp = (cxl & 0xffff) | (cyl << 16);
		if (x != mouse_x || y != mouse_y)
			u32_post_move(w, mk, lp);
		for (i = 0; i < 3; i++) {
			unsigned bit = 1u << i;
			if ((b & bit) && !(mouse_btn & bit)) {
				unsigned msg = dn[i];
				/* second press on the same window within 500 ms and
				 * 4 px: WM_xBUTTONDBLCLK, if the class asks for it */
				if (u32_wants_dblclk(w) && dc_win[i] == w &&
				    irq_ticks - dc_time[i] < 512 &&
				    x - dc_x[i] <= 4 && dc_x[i] - x <= 4 &&
				    y - dc_y[i] <= 4 && dc_y[i] - y <= 4) {
					msg = dn[i] + 2;
					dc_win[i] = 0;
				} else {
					dc_win[i] = w; dc_time[i] = irq_ticks;
					dc_x[i] = x; dc_y[i] = y;
				}
				u32_post(w, msg, mk, lp);
			} else if (!(b & bit) && (mouse_btn & bit))
				u32_post(w, upm[i], mk, lp);
		}
	}
	input_mdx += x - mouse_x; input_mdy += y - mouse_y; input_mbtn = b;
	mouse_x = x; mouse_y = y; mouse_btn = b;
	/* GetKeyState(VK_LBUTTON/RBUTTON/MBUTTON) */
	input_keys[1] = (unsigned char)((input_keys[1] & 1) | ((b & 1) ? 0x80 : 0));
	input_keys[2] = (unsigned char)((input_keys[2] & 1) | ((b & 2) ? 0x80 : 0));
	input_keys[4] = (unsigned char)((input_keys[4] & 1) | ((b & 4) ? 0x80 : 0));
}

void input_poll(void)
{
	while (input_tail != input_head) {
		unsigned t = input_tail;
		unsigned b = input_ring[t];
		input_tail = (t + 1) & (RING - 1);
		decode(b);
	}
	mouse_poll();
}
