/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Headless in-memory GDI32: DCs, bitmaps, palettes, stock objects, BitBlt
 * and SetDIBitsToDevice on a 640x480 8bpp screen surface. Windows 98
 * signatures; all functions are stdcall. Handles are pointers to tagged
 * heap structs (stock objects and the screen DC are static). */
#include "k32.h"
#include "util.h"
#include "gdi32.h"
#include "vbe.h"

#define STD __attribute__((stdcall))

enum {
	OT_DC = 0x47440001, OT_BMP, OT_PAL, OT_STOCK,
	SCR_W = 640, SCR_H = 480,
	SRCCOPY = 0x00CC0020, BLACKNESS = 0x42, WHITENESS = 0x00FF0062
};

struct obj { unsigned type; int stock; };

struct bmp {
	struct obj o;
	unsigned w, h, bpp, pitch;
	unsigned char *bits;
	int sel;		/* selected into a DC */
	int owns;
};

struct pal {
	struct obj o;
	unsigned n;
	struct gdi_rgbquad e[256];	/* b,g,r,flags; r/g/b order of PALETTEENTRY converted */
};

struct dc {
	struct obj o;
	int mem, is_screen;
	struct bmp *bmp, *defbmp;
	struct pal *pal;
	void *brush, *pen, *font;
	int mapmode;
};

struct point { long x, y; };

/* ---- globals ---- */
static unsigned char *scr_bits;
static struct bmp screen_bmp = { { OT_BMP, 1 }, SCR_W, SCR_H, 8, SCR_W, 0, 0, 0 };
static struct gdi_rgbquad scr_pal[256];
static int scr_pal_init;
static struct pal def_pal = { { OT_PAL, 1 }, 20, { { 0 } } };
static struct obj stock[17];
static struct dc screen_dc;

static const unsigned static_lo[10] = {
	0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0xC0C0C0,
	0xC0DCC0, 0xA6CAF0
};
static const unsigned static_hi[10] = {
	0xFFFBF0, 0xA0A0A4, 0x808080, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF,
	0x00FFFF, 0xFFFFFF
};

static void set_rgb(struct gdi_rgbquad *q, unsigned rgb)
{
	q->r = (unsigned char)(rgb >> 16);
	q->g = (unsigned char)(rgb >> 8);
	q->b = (unsigned char)rgb;
	q->flags = 0;
}

static void init_once(void)
{
	unsigned i;
	if (scr_pal_init)
		return;
	scr_pal_init = 1;
	for (i = 0; i < 10; i++) {
		set_rgb(&scr_pal[i], static_lo[i]);
		set_rgb(&scr_pal[246 + i], static_hi[i]);
		set_rgb(&def_pal.e[i], static_lo[i]);
		set_rgb(&def_pal.e[10 + i], static_hi[i]);
	}
	for (i = 0; i < 17; i++) {
		stock[i].type = OT_STOCK;
		stock[i].stock = 1;
	}
	screen_dc.o.type = OT_DC;
	screen_dc.o.stock = 1;
	screen_dc.is_screen = 1;
	screen_dc.bmp = &screen_bmp;
	screen_dc.pal = &def_pal;
	screen_dc.brush = &stock[0];
	screen_dc.pen = &stock[7];
	screen_dc.font = &stock[13];
	screen_dc.mapmode = 1;
}

unsigned char *gdi_screen_buffer(unsigned *w, unsigned *h)
{
	init_once();
	if (!scr_bits) {
		scr_bits = HeapAlloc(0, 8, SCR_W * SCR_H);
		screen_bmp.bits = scr_bits;
	}
	if (w) *w = SCR_W;
	if (h) *h = SCR_H;
	return scr_bits;
}

struct gdi_rgbquad *gdi_screen_palette(void)
{
	init_once();
	return scr_pal;
}

void *gdi_get_screen_dc(void)
{
	init_once();
	gdi_screen_buffer(0, 0);
	return &screen_dc;
}

/* ---- handle checks ---- */
static void *chk(void *h, unsigned type)
{
	init_once();
	if ((unsigned)h < 0x1000 || ((struct obj *)h)->type != type)
		return 0;
	return h;
}
#define DCOF(h) ((struct dc *)chk((h), OT_DC))

/* ---- pixels ---- */
static unsigned pitch_of(unsigned w, unsigned bpp)
{
	return ((w * bpp + 31) / 32) * 4;
}

static struct bmp *new_bmp(unsigned w, unsigned h, unsigned bpp)
{
	struct bmp *b = HeapAlloc(0, 8, sizeof *b);
	if (!b)
		return 0;
	b->o.type = OT_BMP;
	b->w = w; b->h = h; b->bpp = bpp;
	b->pitch = pitch_of(w, bpp);
	b->bits = HeapAlloc(0, 8, b->pitch * h + 1);
	if (!b->bits) {
		HeapFree(0, 0, b);
		return 0;
	}
	b->owns = 1;
	return b;
}

static unsigned get_raw(const struct bmp *b, unsigned x, unsigned y)
{
	const unsigned char *p = b->bits + y * b->pitch;
	switch (b->bpp) {
	case 1: return (p[x >> 3] >> (7 - (x & 7))) & 1;
	case 4: return (x & 1) ? p[x >> 1] & 15 : p[x >> 1] >> 4;
	case 8: return p[x];
	case 16: return p[2 * x] | (p[2 * x + 1] << 8);
	case 24: return p[3 * x] | (p[3 * x + 1] << 8) | ((unsigned)p[3 * x + 2] << 16);
	default: return p[4 * x] | (p[4 * x + 1] << 8) | ((unsigned)p[4 * x + 2] << 16);
	}
}

static void put_raw(struct bmp *b, unsigned x, unsigned y, unsigned v)
{
	unsigned char *p = b->bits + y * b->pitch;
	unsigned m;
	switch (b->bpp) {
	case 1:
		m = 0x80 >> (x & 7);
		p[x >> 3] = (p[x >> 3] & ~m) | (v & 1 ? m : 0);
		break;
	case 4:
		if (x & 1) p[x >> 1] = (p[x >> 1] & 0xf0) | (v & 15);
		else p[x >> 1] = (p[x >> 1] & 0x0f) | ((v & 15) << 4);
		break;
	case 8: p[x] = (unsigned char)v; break;
	case 16: p[2 * x] = (unsigned char)v; p[2 * x + 1] = (unsigned char)(v >> 8); break;
	case 24:
		p[3 * x] = (unsigned char)v; p[3 * x + 1] = (unsigned char)(v >> 8);
		p[3 * x + 2] = (unsigned char)(v >> 16);
		break;
	default:
		p[4 * x] = (unsigned char)v; p[4 * x + 1] = (unsigned char)(v >> 8);
		p[4 * x + 2] = (unsigned char)(v >> 16);
		break;
	}
}

/* Raw pixel -> 0x00RRGGBB. 8bpp uses the screen palette; 16bpp is 5-5-5. */
static unsigned raw_rgb(const struct bmp *b, unsigned v)
{
	unsigned r, g, bl;
	switch (b->bpp) {
	case 1: return v ? 0xFFFFFF : 0;
	case 4: return v < 8 ? static_lo[v] : (v == 8 ? 0x808080 : static_hi[v - 6]);
	case 8:
		init_once();
		return ((unsigned)scr_pal[v & 255].r << 16) | (scr_pal[v & 255].g << 8) | scr_pal[v & 255].b;
	case 16:
		r = (v >> 10) & 31; g = (v >> 5) & 31; bl = v & 31;
		return (((r << 3) | (r >> 2)) << 16) | (((g << 3) | (g >> 2)) << 8) | ((bl << 3) | (bl >> 2));
	default: return v & 0xFFFFFF;
	}
}

static unsigned nearest(unsigned rgb)
{
	unsigned i, best = 0, bd = ~0u;
	int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
	init_once();
	for (i = 0; i < 256; i++) {
		int dr = r - scr_pal[i].r, dg = g - scr_pal[i].g, db = b - scr_pal[i].b;
		unsigned d = (unsigned)(dr * dr + dg * dg + db * db);
		if (d < bd) {
			bd = d;
			best = i;
			if (!d)
				break;
		}
	}
	return best;
}

static unsigned rgb_raw(const struct bmp *b, unsigned rgb)
{
	unsigned r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, bl = rgb & 255;
	switch (b->bpp) {
	case 1: return rgb != 0;
	case 4: return (r + g + bl) / 3 >= 128 ? 15 : 0;
	case 8: return nearest(rgb);
	case 16: return ((r >> 3) << 10) | ((g >> 3) << 5) | (bl >> 3);
	default: return rgb;
	}
}

static unsigned conv(const struct bmp *s, const struct bmp *d, unsigned v)
{
	return s->bpp == d->bpp ? v : rgb_raw(d, raw_rgb(s, v));
}

/* ---- DCs and objects ---- */
static struct dc *new_dc(int mem)
{
	struct dc *d = HeapAlloc(0, 8, sizeof *d);
	if (!d)
		return 0;
	init_once();
	d->o.type = OT_DC;
	d->mem = mem;
	d->pal = &def_pal;
	d->brush = &stock[0];
	d->pen = &stock[7];
	d->font = &stock[13];
	d->mapmode = 1;
	return d;
}

STD void *CreateCompatibleDC(void *hdc)
{
	struct dc *d;
	(void)hdc;
	d = new_dc(1);
	if (!d)
		return 0;
	d->defbmp = new_bmp(1, 1, 1);
	if (!d->defbmp) {
		HeapFree(0, 0, d);
		return 0;
	}
	d->bmp = d->defbmp;
	d->bmp->sel = 1;
	return d;
}

STD void *CreateICA(const char *driver, const char *device, const char *port, const void *dm)
{
	struct dc *d;
	const char *s = "DISPLAY";
	unsigned i;
	(void)device; (void)port; (void)dm;
	if (!driver)
		return 0;
	for (i = 0; s[i]; i++)
		if ((driver[i] & ~32) != s[i])
			return 0;
	if (driver[i])
		return 0;
	gdi_screen_buffer(0, 0);
	d = new_dc(0);
	if (!d)
		return 0;
	d->is_screen = 1;
	d->bmp = &screen_bmp;
	return d;
}

STD int DeleteDC(void *hdc)
{
	struct dc *d = DCOF(hdc);
	if (!d)
		return 0;
	if (d == &screen_dc)
		return 1;
	if (d->mem && d->bmp)
		d->bmp->sel = 0;
	if (d->defbmp) {
		HeapFree(0, 0, d->defbmp->bits);
		HeapFree(0, 0, d->defbmp);
	}
	d->o.type = 0;
	HeapFree(0, 0, d);
	return 1;
}

STD int DeleteObject(void *h)
{
	struct obj *o;
	init_once();
	if ((unsigned)h < 0x1000)
		return 0;
	o = h;
	if (o->type == OT_STOCK)
		return 1;
	if (o->type == OT_BMP) {
		struct bmp *b = h;
		if (b->sel || !b->owns)
			return b->owns ? 0 : 1;
		HeapFree(0, 0, b->bits);
	} else if (o->type == OT_PAL) {
		if (o->stock)
			return 1;
	} else {
		return 0;
	}
	o->type = 0;
	HeapFree(0, 0, h);
	return 1;
}

STD void *GetStockObject(int i)
{
	init_once();
	if (i < 0 || i > 16 || i == 9)
		return 0;
	return i == 15 ? (void *)&def_pal : (void *)&stock[i];
}

STD void *SelectObject(void *hdc, void *h)
{
	struct dc *d = DCOF(hdc);
	struct obj *o = (struct obj *)h;
	void *prev;
	if (!d || (unsigned)h < 0x1000)
		return 0;
	if (o->type == OT_BMP) {
		struct bmp *b = h;
		if (!d->mem || b->sel)
			return 0;
		prev = d->bmp;
		if (d->bmp)
			d->bmp->sel = 0;
		d->bmp = b;
		b->sel = 1;
		return prev;
	}
	if (o->type == OT_STOCK) {
		unsigned i = (unsigned)((struct obj *)h - stock);
		void **slot = (i <= 5) ? &d->brush : (i <= 8) ? &d->pen : &d->font;
		prev = *slot;
		*slot = h;
		return prev;
	}
	return 0;
}

/* ---- palettes ---- */
STD void *CreatePalette(const unsigned char *lp)
{
	struct pal *p;
	unsigned i, n;
	if (!lp)
		return 0;
	n = lp[2] | (lp[3] << 8);
	if (n > 256)
		n = 256;
	p = HeapAlloc(0, 8, sizeof *p);
	if (!p)
		return 0;
	p->o.type = OT_PAL;
	p->n = n;
	for (i = 0; i < n; i++) {	/* PALETTEENTRY is r,g,b,flags */
		p->e[i].r = lp[4 + 4 * i];
		p->e[i].g = lp[5 + 4 * i];
		p->e[i].b = lp[6 + 4 * i];
		p->e[i].flags = lp[7 + 4 * i];
	}
	return p;
}

STD void *SelectPalette(void *hdc, void *hpal, int bkg)
{
	struct dc *d = DCOF(hdc);
	void *prev;
	(void)bkg;
	if (!d || !chk(hpal, OT_PAL))
		return 0;
	prev = d->pal;
	d->pal = hpal;
	return prev;
}

STD unsigned RealizePalette(void *hdc)
{
	struct dc *d = DCOF(hdc);
	unsigned i;
	if (!d)
		return 0xFFFFFFFF;
	if (!d->is_screen)
		return 0;
	/* As with SetSystemPaletteUse(SYSPAL_NOSTATIC): entry i -> system slot i. */
	for (i = 0; i < d->pal->n; i++) {
		scr_pal[i] = d->pal->e[i];
		scr_pal[i].flags = 0;
	}
	vbe_palette();
	return d->pal->n;
}

STD unsigned AnimatePalette(void *hpal, unsigned start, unsigned n, const unsigned char *pe)
{
	struct pal *p = chk(hpal, OT_PAL);
	unsigned i;
	if (!p || !pe || start >= p->n)
		return 0;
	if (start + n > p->n)
		n = p->n - start;
	for (i = 0; i < n; i++) {	/* PALETTEENTRY is r,g,b,flags */
		struct gdi_rgbquad *q = &p->e[start + i];
		if (!(q->flags & 1))	/* PC_RESERVED only */
			continue;
		q->r = pe[4 * i];
		q->g = pe[4 * i + 1];
		q->b = pe[4 * i + 2];
		if (screen_dc.pal == p)
			scr_pal[start + i] = *q;
	}
	if (screen_dc.pal == p)
		vbe_palette();
	return n;
}

STD int UnrealizeObject(void *h)
{
	init_once();
	if ((unsigned)h < 0x1000)
		return 0;
	return ((struct obj *)h)->type == OT_PAL || ((struct obj *)h)->type == OT_STOCK;
}

/* ---- mapping ---- */
STD int GetMapMode(void *hdc)
{
	struct dc *d = DCOF(hdc);
	return d ? d->mapmode : 0;
}

STD int SetMapMode(void *hdc, int mode)
{
	struct dc *d = DCOF(hdc);
	int prev;
	if (!d || mode < 1 || mode > 8)
		return 0;
	prev = d->mapmode;
	d->mapmode = mode;
	return prev;
}

STD int DPtoLP(void *hdc, struct point *pts, int n)
{
	(void)pts; (void)n;
	return DCOF(hdc) != 0;	/* identity (MM_TEXT only) */
}

/* RASTERCAPS: RC_BITBLT|RC_BITMAP64|RC_GDI20_OUTPUT|RC_DI_BITMAP (0x99), RC_PALETTE
 * 0x100, RC_DIBTODEV 0x200, RC_BIGFONT 0x400, RC_STRETCHBLT 0x800, RC_FLOODFILL
 * 0x1000, RC_STRETCHDIB 0x2000, RC_OP_DX_OUTPUT 0x4000 = 0x7F99 (0x7E99 plus
 * RC_PALETTE, which a palettized display must report). */
STD int GetDeviceCaps(void *hdc, int idx)
{
	struct dc *d = DCOF(hdc);
	unsigned bpp, w, h;
	if (!d)
		return 0;
	bpp = d->bmp ? d->bmp->bpp : 8;
	w = d->mem && d->bmp ? d->bmp->w : SCR_W;
	h = d->mem && d->bmp ? d->bmp->h : SCR_H;
	switch (idx) {
	case 0: return 0x300;
	case 2: return 1;
	case 4: return 320;
	case 6: return 240;
	case 8: return (int)w;
	case 10: return (int)h;
	case 12: return (int)bpp;
	case 14: return 1;
	case 16: case 18: return -1;
	case 24: return bpp <= 8 ? (bpp == 8 ? 20 : (1 << bpp)) : -1;
	case 38: return bpp <= 8 ? 0x7F99 : 0x7E99;
	case 40: case 42: return 36;
	case 44: return 51;
	case 88: case 90: return 96;
	case 104: return bpp == 8 ? 256 : 0;
	case 106: return bpp == 8 ? 20 : 0;
	case 108: return bpp == 8 ? 18 : 0;
	}
	return 0;
}

/* ---- blits ---- */
static int bitblt(void *hdd, int dx, int dy, int w, int h, void *hds, int sx, int sy, unsigned rop);

STD int BitBlt(void *hdd, int dx, int dy, int w, int h, void *hds, int sx, int sy, unsigned rop)
{
	int ok = bitblt(hdd, dx, dy, w, h, hds, sx, sy, rop);
	struct dc *dd = DCOF(hdd);
	if (ok && dd && dd->bmp == &screen_bmp)
		vbe_present(dx, dy, w, h);
	return ok;
}

static int bitblt(void *hdd, int dx, int dy, int w, int h, void *hds, int sx, int sy, unsigned rop)
{
	struct dc *dd = DCOF(hdd), *sd = hds ? DCOF(hds) : 0;
	struct bmp *db, *sb;
	int x, y, fill = 0;
	unsigned fv = 0;
	if (!dd || !dd->bmp || w <= 0 || h <= 0)
		return 0;
	db = dd->bmp;
	if (db == &screen_bmp)
		gdi_screen_buffer(0, 0);
	if (rop == BLACKNESS || rop == WHITENESS) {
		fill = 1;
		fv = rgb_raw(db, rop == WHITENESS ? 0xFFFFFF : 0);
		sb = 0;
	} else {
		if (!sd || !sd->bmp)
			return 0;
		sb = sd->bmp;
	}
	/* clip to the destination, then the source */
	if (dx < 0) { w += dx; sx -= dx; dx = 0; }
	if (dy < 0) { h += dy; sy -= dy; dy = 0; }
	if (dx + w > (int)db->w) w = (int)db->w - dx;
	if (dy + h > (int)db->h) h = (int)db->h - dy;
	if (!fill) {
		if (sx < 0) { w += sx; dx -= sx; sx = 0; }
		if (sy < 0) { h += sy; dy -= sy; sy = 0; }
		if (sx + w > (int)sb->w) w = (int)sb->w - sx;
		if (sy + h > (int)sb->h) h = (int)sb->h - sy;
	}
	if (w <= 0 || h <= 0)
		return 1;
	if (fill) {
		for (y = 0; y < h; y++)
			for (x = 0; x < w; x++)
				put_raw(db, dx + x, dy + y, fv);
		return 1;
	}
	if (sb == db && dy > sy) {	/* overlap: bottom-up */
		for (y = h - 1; y >= 0; y--)
			for (x = (dx > sx ? w - 1 : 0); x >= 0 && x < w; x += (dx > sx ? -1 : 1))
				put_raw(db, dx + x, dy + y, get_raw(sb, sx + x, sy + y));
		return 1;
	}
	for (y = 0; y < h; y++)
		for (x = (sb == db && dx > sx ? w - 1 : 0); x >= 0 && x < w; x += (sb == db && dx > sx ? -1 : 1))
			put_raw(db, dx + x, dy + y, conv(sb, db, get_raw(sb, sx + x, sy + y)));
	return 1;
}

struct bmih {
	unsigned size; long width, height;
	unsigned short planes, bpp;
	unsigned comp, sizeimage; long xppm, yppm; unsigned clrused, clrimp;
};

static int setdibits(void *hdc, int dx, int dy, unsigned w, unsigned h, int sx, int sy,
		     unsigned start, unsigned nscan, const void *bits,
		     const struct bmih *bi, unsigned usage);

STD int SetDIBitsToDevice(void *hdc, int dx, int dy, unsigned w, unsigned h, int sx, int sy,
			  unsigned start, unsigned nscan, const void *bits,
			  const struct bmih *bi, unsigned usage)
{
	int n = setdibits(hdc, dx, dy, w, h, sx, sy, start, nscan, bits, bi, usage);
	struct dc *d = DCOF(hdc);
	if (n > 0 && d && d->bmp == &screen_bmp)
		vbe_present(dx, dy, (int)w, (int)h);
	return n;
}

static int setdibits(void *hdc, int dx, int dy, unsigned w, unsigned h, int sx, int sy,
		     unsigned start, unsigned nscan, const void *bits,
		     const struct bmih *bi, unsigned usage)
{
	struct dc *d = DCOF(hdc);
	struct bmp *db;
	const unsigned char *tab, *data = bits;
	unsigned bpp, stride, W, H, r, ncol, x, bpp8 = 0;
	int topdown;
	if (!d || !d->bmp || !bits || !bi || bi->size < 40 || (bi->comp != 0 && bi->comp != 3))
		return 0;
	db = d->bmp;
	if (db == &screen_bmp)
		gdi_screen_buffer(0, 0);
	bpp = bi->bpp;
	W = (unsigned)bi->width;
	topdown = bi->height < 0;
	H = (unsigned)(topdown ? -bi->height : bi->height);
	if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)
		return 0;
	if (start >= H)
		return 0;
	if (start + nscan > H)
		nscan = H - start;
	stride = pitch_of(W, bpp);
	tab = (const unsigned char *)bi + bi->size;
	ncol = bi->clrused ? bi->clrused : (bpp <= 8 ? 1u << bpp : 0);
	if (bi->comp == 3 && bpp >= 16)
		bpp8 = tab[1] == 0xF8;	/* red mask 0xF800: 5-6-5 */
	for (r = 0; r < h; r++) {
		unsigned scan;
		int ty = dy + (int)r;
		const unsigned char *row;
		if (ty < 0 || ty >= (int)db->h)
			continue;
		scan = topdown ? (unsigned)sy + r : (unsigned)sy + h - 1 - r;
		if (scan < start || scan >= start + nscan)
			continue;
		row = data + (scan - start) * stride;
		for (x = 0; x < w; x++) {
			unsigned v, rgb, out;
			int tx = dx + (int)x, srcx = sx + (int)x;
			if (tx < 0 || tx >= (int)db->w || srcx < 0 || srcx >= (int)W)
				continue;
			switch (bpp) {
			case 1: v = (row[srcx >> 3] >> (7 - (srcx & 7))) & 1; break;
			case 4: v = (srcx & 1) ? row[srcx >> 1] & 15 : row[srcx >> 1] >> 4; break;
			case 8: v = row[srcx]; break;
			case 16: v = row[2 * srcx] | (row[2 * srcx + 1] << 8); break;
			case 24: v = row[3 * srcx] | (row[3 * srcx + 1] << 8) | ((unsigned)row[3 * srcx + 2] << 16); break;
			default: v = row[4 * srcx] | (row[4 * srcx + 1] << 8) | ((unsigned)row[4 * srcx + 2] << 16); break;
			}
			if (bpp <= 8) {
				if (usage == 1) {	/* DIB_PAL_COLORS: table of WORD indices */
					unsigned ix = v < ncol ? tab[2 * v] | (tab[2 * v + 1] << 8) : 0;
					out = db->bpp == 8 ? ix : rgb_raw(db, raw_rgb(&screen_bmp, ix));
				} else if (db->bpp == 8) {
					out = v;	/* colour table assumed to match the realized palette */
				} else {
					const unsigned char *q = tab + 4 * (v < ncol ? v : 0);
					rgb = ((unsigned)q[2] << 16) | (q[1] << 8) | q[0];
					out = rgb_raw(db, rgb);
				}
			} else {
				if (bpp == 16 && bpp8)
					rgb = ((((v >> 11) & 31) * 255 / 31) << 16) | ((((v >> 5) & 63) * 255 / 63) << 8) | ((v & 31) * 255 / 31);
				else if (bpp == 16)
					rgb = raw_rgb(&(struct bmp){ .bpp = 16 }, v);
				else
					rgb = v & 0xFFFFFF;
				out = rgb_raw(db, rgb);
			}
			put_raw(db, tx, ty, out);
		}
	}
	return (int)nscan;
}

/* Non-Win32 test hooks: read back the VBE framebuffer and DAC. */
STD int DospeVbeStatus(unsigned *w, unsigned *h, unsigned *pitch)
{
	return vbe_status(w, h, pitch);
}

STD int DospeVbeReadPixel(unsigned x, unsigned y)
{
	return vbe_read_pixel(x, y);
}

STD int DospeVbePaletteEntry(unsigned i)
{
	return vbe_dac_read(i);
}

STD void *CreateDIBitmap(void *hdc, const struct bmih *bi, unsigned flags, const void *bits,
			 const struct bmih *bmi, unsigned usage)
{
	struct dc *d = hdc ? DCOF(hdc) : (struct dc *)gdi_get_screen_dc();
	struct bmp *b;
	unsigned w, h;
	if (!bi || bi->size < 12 || !d || !d->bmp)
		return 0;
	w = (unsigned)(bi->width < 0 ? -bi->width : bi->width);
	h = (unsigned)(bi->height < 0 ? -bi->height : bi->height);
	if (!w || !h || w > 4096 || h > 4096)
		return 0;
	b = new_bmp(w, h, d->bmp->bpp);
	if (!b)
		return 0;
	if ((flags & 4) && bits && bmi) {
		struct dc tmp = *d;
		tmp.bmp = b;
		tmp.o.type = OT_DC;
		tmp.is_screen = 0;
		SetDIBitsToDevice(&tmp, 0, 0, w, h, 0, 0, 0, h, bits, bmi, usage);
	}
	return b;
}

#define E(n) { #n, (void *)n }
const struct k32_entry gdi_table[] = {
	E(AnimatePalette), E(BitBlt), E(CreateCompatibleDC), E(CreateDIBitmap), E(CreateICA),
	E(CreatePalette), E(DeleteDC), E(DeleteObject), E(DospeVbePaletteEntry),
	E(DospeVbeReadPixel), E(DospeVbeStatus), E(DPtoLP), E(GetDeviceCaps),
	E(GetMapMode), E(GetStockObject), E(RealizePalette), E(SelectObject),
	E(SelectPalette), E(SetDIBitsToDevice), E(SetMapMode), E(UnrealizeObject),
	{ 0, 0 }
};
