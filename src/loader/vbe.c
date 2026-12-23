/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* VBE presenter. INT 10h/4Fxx runs through DPMI real-mode calls (0300h)
 * with a DOS-memory transfer buffer; the LFB is mapped with 0800h. */
#include "vbe.h"
#include "dpmi.h"
#include "gdi32.h"
#include "trace.h"
#include "dos.h"
#include "irq.h"
#include "util.h"
#include "shot.h"

#define SCR_W 640
#define SCR_H 480

static int state;	/* 0 untried, 1 up, -1 failed */
static int mode_set;
static unsigned char *lfb;
static unsigned lfb_pitch;

static void outb(unsigned short port, unsigned char v)
{
	__asm__ volatile ("outb %0, %1" : : "a"(v), "Nd"(port));
}

static unsigned char inb(unsigned short port)
{
	unsigned char v;
	__asm__ volatile ("inb %1, %0" : "=a"(v) : "Nd"(port));
	return v;
}

static unsigned short rd16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static unsigned rd32(const unsigned char *p) { return rd16(p) | ((unsigned)rd16(p + 2) << 16); }

/* INT 10h with AX, BX, CX; buffer (segment buf) at ES:0. Returns AX or ~0. */
static unsigned bios(unsigned ax, unsigned bx, unsigned cx, unsigned seg)
{
	struct dpmi_rmregs r;
	unsigned i;
	unsigned char *p = (unsigned char *)&r;
	for (i = 0; i < sizeof r; i++)
		p[i] = 0;
	r.eax = ax;
	r.ebx = bx;
	r.ecx = cx;
	r.es = (unsigned short)seg;
	if (dpmi_rm_int(0x10, &r))
		return ~0u;
	return r.eax & 0xffffu;
}

/* Mode 640x480x8 packed, with LFB? Fills pitch/phys. */
static int try_mode(unsigned mode, unsigned seg, unsigned char *buf, unsigned *pitch, unsigned *phys)
{
	unsigned i;
	for (i = 0; i < 256; i++)
		buf[i] = 0;
	if (bios(0x4F01, 0, mode, seg) != 0x004F)
		return 0;
	if (!(buf[0] & 0x80) || rd16(buf + 0x12) != SCR_W || rd16(buf + 0x14) != SCR_H ||
	    buf[0x19] != 8 || !rd32(buf + 0x28))
		return 0;
	*pitch = rd16(buf + 0x10);
	*phys = rd32(buf + 0x28);
	return 1;
}

static void blit(int x, int y, int w, int h);

int vbe_present_init(void)
{
	unsigned seg, pitch = 0, phys = 0, mode = 0, i;
	unsigned char *buf;
	if (state)
		return state > 0;
	state = -1;
	seg = dpmi_dos_alloc(48);	/* 768 bytes: ModeInfo at +0, VbeInfo at +256 (512) */
	if (!seg)
		return 0;
	buf = (unsigned char *)(seg << 4);
	if (try_mode(0x101, seg, buf, &pitch, &phys)) {
		mode = 0x101;
	} else {
		unsigned char *info = buf + 256;
		unsigned list, n;
		for (i = 0; i < 512; i++)
			info[i] = 0;
		info[0] = 'V'; info[1] = 'B'; info[2] = 'E'; info[3] = '2';
		/* bios() sets DI = 0, so address the info block by segment: seg + 16. */
		if (bios(0x4F00, 0, 0, seg + 16) != 0x004F || info[0] != 'V' || info[1] != 'E')
			return 0;
		list = rd16(info + 0x0E) + ((unsigned)rd16(info + 0x10) << 4);
		for (n = 0; n < 256; n++) {
			unsigned m = rd16((const unsigned char *)list + 2 * n);
			if (m == 0xFFFF)
				break;
			if (try_mode(m, seg, buf, &pitch, &phys)) {
				mode = m;
				break;
			}
		}
		if (!mode)
			return 0;
	}
	lfb = dpmi_map_phys(phys, pitch * SCR_H);
	if (!lfb)
		return 0;
	if (bios(0x4F02, mode | 0x4000, 0, seg) != 0x004F)
		return 0;
	mode_set = 1;
	lfb_pitch = pitch;
	state = 1;
	vbe_palette();
	blit(0, 0, SCR_W, SCR_H);
	return 1;
}

/* Tracing only: present calls per second of RTC ticks, as "FPS n". */
static void fps_tick(void)
{
	static unsigned count, last, secs;
	count++;
	if (irq_ticks - last >= 1024) {
		dos_puts("FPS ");
		put_dec(count);
		dos_puts(" @");
		put_dec(irq_ticks);
		dos_puts("\r\n");
		count = 0;
		last = irq_ticks;
		if (++secs % 20 == 0)
			prof_dump();	/* interval profile; buckets reset */
	}
}

/* ---- software mouse cursor (1bpp AND/XOR masks, as CreateCursor gives) ---- */
static const struct vbe_cursor *cur_img;
static int cur_vis = 1, cur_x = 320, cur_y = 240, pal_dirty = 1, idx_black, idx_white;

static void find_idx(void)
{
	const struct gdi_rgbquad *p = gdi_screen_palette();
	int i, bs = 1 << 30, ws = 1 << 30;
	for (i = 0; i < 256; i++) {
		int s = p[i].r + p[i].g + p[i].b;
		if (s < bs) { bs = s; idx_black = i; }
		if (765 - s < ws) { ws = 765 - s; idx_white = i; }
	}
	pal_dirty = 0;
}

static int cur_rect(int *x, int *y, int *w, int *h)
{
	if (!cur_img || !cur_vis)
		return 0;
	*x = cur_x - cur_img->hx; *y = cur_y - cur_img->hy;
	*w = cur_img->w; *h = cur_img->h;
	return 1;
}

static void overlay(int rx, int ry, int rw, int rh)
{
	const struct vbe_cursor *c = cur_img;
	int x0, y0, w, h, r, k, stride;
	if (!cur_rect(&x0, &y0, &w, &h))
		return;
	if (pal_dirty)
		find_idx();
	stride = ((c->w + 15) / 16) * 2;
	for (r = 0; r < h; r++) {
		int y = y0 + r;
		if (y < ry || y >= ry + rh || y < 0 || y >= SCR_H)
			continue;
		for (k = 0; k < w; k++) {
			int x = x0 + k, a, b;
			unsigned char *d;
			if (x < rx || x >= rx + rw || x < 0 || x >= SCR_W)
				continue;
			a = (c->andm[r * stride + (k >> 3)] >> (7 - (k & 7))) & 1;
			b = (c->xorm[r * stride + (k >> 3)] >> (7 - (k & 7))) & 1;
			d = lfb + y * lfb_pitch + x;
			if (!a)
				*d = b ? idx_white : idx_black;
			else if (b)
				*d ^= 0xFF;
		}
	}
}

/* 2: the screen buffer's top-left 320x240 is shown pixel-doubled. */
static int scale = 1;

void vbe_scale(int n)
{
	scale = n == 2 ? 2 : 1;
}

int vbe_get_scale(void)
{
	return scale;
}

static void blit(int x, int y, int w, int h)
{
	const unsigned char *src;
	int r;
	if (!vbe_present_init())
		return;
	src = gdi_screen_buffer(0, 0);
	if (!src)
		return;
	if (scale == 2) {
		for (r = 0; r < SCR_H / 2; r++) {
			const unsigned char *s = src + r * SCR_W;
			unsigned char *d0 = lfb + 2 * r * lfb_pitch, *d1 = d0 + lfb_pitch;
			int k;
			for (k = 0; k < SCR_W / 2; k++)
				d0[2 * k] = d0[2 * k + 1] = d1[2 * k] = d1[2 * k + 1] = s[k];
		}
		overlay(0, 0, SCR_W, SCR_H);
		return;
	}
	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > SCR_W) w = SCR_W - x;
	if (y + h > SCR_H) h = SCR_H - y;
	if (w > 0) {
		for (r = y; r < y + h; r++) {
			const unsigned char *s = src + r * SCR_W + x;
			unsigned char *d = lfb + r * lfb_pitch + x;
			unsigned n4 = (unsigned)w >> 2, n1 = (unsigned)w & 3;
			__asm__ volatile ("rep movsl" : "+S"(s), "+D"(d), "+c"(n4) : : "memory");
			__asm__ volatile ("rep movsb" : "+S"(s), "+D"(d), "+c"(n1) : : "memory");
		}
		overlay(x, y, w, h);
	}
}

void vbe_present(int x, int y, int w, int h)
{
	shot_frame();
	if (!vbe_present_init())
		return;
	blit(x, y, w, h);
	if (trace_on)
		fps_tick();
}

static void cur_redraw(int had, int ox, int oy, int ow, int oh)
{
	int x, y, w, h;
	if (state != 1)
		return;
	if (had)
		blit(ox, oy, ow, oh);
	if (cur_rect(&x, &y, &w, &h))
		blit(x, y, w, h);
}

void vbe_cursor_set(const struct vbe_cursor *c)
{
	int x, y, w, h, had = cur_rect(&x, &y, &w, &h);
	cur_img = c;
	cur_redraw(had, x, y, w, h);
}

void vbe_cursor_show(int on)
{
	int x, y, w, h, had = cur_rect(&x, &y, &w, &h);
	cur_vis = on;
	cur_redraw(had, x, y, w, h);
}

void vbe_cursor_move(int nx, int ny)
{
	int x, y, w, h, had = cur_rect(&x, &y, &w, &h);
	cur_x = nx; cur_y = ny;
	cur_redraw(had, x, y, w, h);
}

void vbe_palette(void)
{
	pal_dirty = 1;
	const struct gdi_rgbquad *p;
	unsigned i;
	if (!vbe_present_init())
		return;
	p = gdi_screen_palette();
	outb(0x3C8, 0);
	for (i = 0; i < 256; i++) {
		outb(0x3C9, p[i].r >> 2);
		outb(0x3C9, p[i].g >> 2);
		outb(0x3C9, p[i].b >> 2);
	}
}

int vbe_shutdown(void)
{
	struct dpmi_rmregs r;
	unsigned i;
	unsigned char *p = (unsigned char *)&r;
	if (!mode_set)
		return 0;
	mode_set = 0;
	for (i = 0; i < sizeof r; i++)
		p[i] = 0;
	r.eax = 0x0003;
	dpmi_rm_int(0x10, &r);
	return 1;
}

int vbe_status(unsigned *w, unsigned *h, unsigned *pitch)
{
	if (state <= 0)
		return -1;
	*w = SCR_W;
	*h = SCR_H;
	*pitch = lfb_pitch;
	return 0;
}

int vbe_read_pixel(unsigned x, unsigned y)
{
	if (state <= 0 || x >= SCR_W || y >= SCR_H)
		return -1;
	return lfb[y * lfb_pitch + x];
}

int vbe_dac_read(unsigned i)
{
	unsigned r, g, b;
	if (state <= 0 || i > 255)
		return -1;
	outb(0x3C7, (unsigned char)i);
	r = inb(0x3C9);
	g = inb(0x3C9);
	b = inb(0x3C9);
	return (int)(r | g << 8 | b << 16);
}
