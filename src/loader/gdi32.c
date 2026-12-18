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
	OT_DC = 0x47440001, OT_BMP, OT_PAL, OT_STOCK, OT_RGN, OT_FONT, OT_BRUSH, OT_PEN,
	SCR_W = 640, SCR_H = 480,
	SRCCOPY = 0x00CC0020, BLACKNESS = 0x42, WHITENESS = 0x00FF0062
};

struct obj { unsigned type; int stock; };

struct brush {
	struct obj o;
	unsigned rgb;		/* COLORREF */
};

struct pen {
	struct obj o;
	int style, width;
	unsigned rgb;
};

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

struct point { long x, y; };
struct rect { long l, t, r, b; };

struct dcstate {
	void *brush, *pen, *font;
	int mapmode, rop2, bkmode, textalign, hasclip;
	unsigned textcolor, bkcolor;
	struct rect clip;
};

struct dc {
	struct obj o;
	int mem, is_screen;
	struct bmp *bmp, *defbmp;
	struct pal *pal;
	void *brush, *pen, *font;
	int mapmode;
	unsigned textcolor, bkcolor;	/* COLORREF */
	int bkmode, textalign, curx, cury;
	int rop2, hasclip, nsaved;	/* rop2 0 = default R2_COPYPEN */
	int win, ox, oy;		/* window DC: client origin on the screen surface */
	struct rect clip;
	struct dcstate saved[8];
};

struct rgn {
	struct obj o;
	int n, cap;
	struct rect *r;		/* disjoint rectangles */
};

struct font {
	struct obj o;
	unsigned char lf[60];	/* LOGFONTA */
	int h, w;		/* cell size in pixels */
};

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

static void dc_defaults(struct dc *d)
{
	d->textcolor = 0;
	d->bkcolor = 0xFFFFFF;
	d->bkmode = 2;		/* OPAQUE */
	d->textalign = 0;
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
	dc_defaults(&screen_dc);
}

unsigned char *gdi_screen_buffer(unsigned *w, unsigned *h)
{
	init_once();
	if (!scr_bits) {
		/* Slack rows: a locked DirectDraw surface is video memory on Windows, so
		 * Storm's dialog blits (482 rows) run past row 480 harmlessly there. */
		scr_bits = HeapAlloc(0, 8, SCR_W * (SCR_H + 32));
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

/* A DC for a window whose client area starts at (ox, oy) on the screen. */
void *gdi_window_dc(int ox, int oy)
{
	struct dc *d;
	if (!ox && !oy)
		return gdi_get_screen_dc();
	d = HeapAlloc(0, 8, sizeof *d);
	if (!d)
		return gdi_get_screen_dc();
	gdi_get_screen_dc();
	*d = screen_dc;
	d->o.stock = 0;
	d->win = 1; d->ox = ox; d->oy = oy;
	return d;
}

void gdi_release_dc(void *hdc)
{
	struct dc *d = hdc;
	if ((unsigned)hdc >= 0x1000 && d->o.type == OT_DC && d != &screen_dc && d->win) {
		d->o.type = 0;
		HeapFree(0, 0, d);
	}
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
	dc_defaults(d);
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

/* only the display has a device context: same as CreateICA */
STD void *CreateDCA(const char *driver, const char *device, const char *port, const void *dm)
{
	return CreateICA(driver, device, port, dm);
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
	} else if (o->type == OT_RGN) {
		HeapFree(0, 0, ((struct rgn *)h)->r);
	} else if (o->type == OT_FONT || o->type == OT_BRUSH || o->type == OT_PEN) {
		;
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
	if (o->type == OT_FONT) {
		prev = d->font;
		d->font = h;
		return prev;
	}
	if (o->type == OT_RGN)
		return (void *)2;	/* SIMPLEREGION; clipping is not modelled */
	if (o->type == OT_PEN) {
		prev = d->pen;
		d->pen = h;
		return prev;
	}
	if (o->type == OT_BRUSH) {
		prev = d->brush;
		d->brush = h;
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

static int first_realize = 1;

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
	if (first_realize) {
		/* The untouched desktop is index 0. Windows keeps a black static colour
		 * there, so if this palette's entry 0 is not black, move the desktop to
		 * its blackest entry. */
		unsigned best = 0, bl = 0x7FFFFFFF, v;
		first_realize = 0;
		for (i = 0; i < 256; i++) {
			v = scr_pal[i].r + scr_pal[i].g + scr_pal[i].b;
			if (v < bl) { bl = v; best = i; }
		}
		if (best && scr_bits && bl < (unsigned)(scr_pal[0].r + scr_pal[0].g + scr_pal[0].b))
			for (i = 0; i < (unsigned)SCR_W * SCR_H; i++)
				if (!scr_bits[i])
					scr_bits[i] = (unsigned char)best;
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
	return ((struct obj *)h)->type == OT_PAL || ((struct obj *)h)->type == OT_STOCK ||
	       ((struct obj *)h)->type == OT_BRUSH;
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
	struct dc *dd = DCOF(hdd), *sd0 = hds ? DCOF(hds) : 0;
	int ok;
	if (dd) { dx += dd->ox; dy += dd->oy; }
	if (sd0) { sx += sd0->ox; sy += sd0->oy; }
	ok = bitblt(hdd, dx, dy, w, h, hds, sx, sy, rop);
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
	struct dc *d = DCOF(hdc);
	int n;
	if (d) { dx += d->ox; dy += d->oy; }
	n = setdibits(hdc, dx, dy, w, h, sx, sy, start, nscan, bits, bi, usage);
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
STD int CorkVbeStatus(unsigned *w, unsigned *h, unsigned *pitch)
{
	return vbe_status(w, h, pitch);
}

STD int CorkVbeReadPixel(unsigned x, unsigned y)
{
	return vbe_read_pixel(x, y);
}

STD int CorkVbePaletteEntry(unsigned i)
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

STD int SetDIBits(void *hdc, void *hbmp, unsigned start, unsigned lines, const void *bits,
		  const struct bmih *bi, unsigned usage)
{
	struct bmp *b = chk(hbmp, OT_BMP);
	struct dc tmp;
	unsigned H;
	int topdown, n;
	(void)hdc;
	if (!b || !bits || !bi || bi->size < 40)
		return 0;
	topdown = bi->height < 0;
	H = (unsigned)(topdown ? -bi->height : bi->height);
	if (start >= H)
		return 0;
	if (start + lines > H)
		lines = H - start;
	tmp.o.type = OT_DC;
	tmp.mem = 1;
	tmp.is_screen = 0;
	tmp.bmp = b;
	n = setdibits(&tmp, 0, topdown ? (int)start : (int)(H - start - lines), (unsigned)bi->width,
		      lines, 0, topdown ? (int)start : (int)start, start, lines, bits, bi, usage);
	return n;
}

STD int LPtoDP(void *hdc, struct point *pts, int n)
{
	(void)pts; (void)n;
	return DCOF(hdc) != 0;	/* identity (MM_TEXT only) */
}

STD void *CreateDIBSection(void *hdc, const struct bmih *bi, unsigned usage, void **ppv,
			   void *section, unsigned off)
{
	struct dc *d = hdc ? DCOF(hdc) : (struct dc *)gdi_get_screen_dc();
	struct bmp *b;
	unsigned w, h, bpp;
	(void)usage; (void)section; (void)off;
	if (!bi || bi->size < 40 || !d || (bi->comp != 0 && bi->comp != 3))
		return 0;
	w = (unsigned)(bi->width < 0 ? -bi->width : bi->width);
	h = (unsigned)(bi->height < 0 ? -bi->height : bi->height);
	bpp = bi->bpp;
	if (!w || !h || w > 4096 || h > 4096 || (bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32))
		return 0;
	b = new_bmp(w, h, bpp);
	if (!b)
		return 0;
	if (ppv)
		*ppv = b->bits;
	return b;
}

/* ================= regions (disjoint rectangle lists) ================= */
enum { RGN_AND = 1, RGN_OR, RGN_XOR, RGN_DIFF, RGN_COPY };

static int rgn_add(struct rgn *g, long l, long t, long r, long b)
{
	if (l >= r || t >= b)
		return 1;
	if (g->n == g->cap) {
		int nc = g->cap ? g->cap * 2 : 4, i;
		struct rect *nr = HeapAlloc(0, 8, nc * sizeof *nr);
		if (!nr)
			return 0;
		for (i = 0; i < g->n; i++)
			nr[i] = g->r[i];
		HeapFree(0, 0, g->r);
		g->r = nr;
		g->cap = nc;
	}
	g->r[g->n].l = l; g->r[g->n].t = t; g->r[g->n].r = r; g->r[g->n].b = b;
	g->n++;
	return 1;
}

/* a minus b, appended to out */
static void rect_sub(struct rgn *out, struct rect a, struct rect b)
{
	long t, bt;
	if (b.l >= a.r || b.r <= a.l || b.t >= a.b || b.b <= a.t) {
		rgn_add(out, a.l, a.t, a.r, a.b);
		return;
	}
	if (b.t > a.t) rgn_add(out, a.l, a.t, a.r, b.t);
	if (b.b < a.b) rgn_add(out, a.l, b.b, a.r, a.b);
	t = b.t > a.t ? b.t : a.t;
	bt = b.b < a.b ? b.b : a.b;
	if (b.l > a.l) rgn_add(out, a.l, t, b.l, bt);
	if (b.r < a.r) rgn_add(out, b.r, t, a.r, bt);
}

/* append (src minus every rect of cut) to out; cut may be NULL */
static void rgn_minus(struct rgn *out, const struct rgn *src, const struct rgn *cut)
{
	struct rgn cur = { { 0 }, 0, 0, 0 }, nxt;
	int i, j;
	for (i = 0; i < src->n; i++)
		rgn_add(&cur, src->r[i].l, src->r[i].t, src->r[i].r, src->r[i].b);
	for (j = 0; cut && j < cut->n; j++) {
		nxt.o.type = 0; nxt.n = nxt.cap = 0;
		nxt.r = 0;
		for (i = 0; i < cur.n; i++)
			rect_sub(&nxt, cur.r[i], cut->r[j]);
		HeapFree(0, 0, cur.r);
		cur = nxt;
	}
	for (i = 0; i < cur.n; i++)
		rgn_add(out, cur.r[i].l, cur.r[i].t, cur.r[i].r, cur.r[i].b);
	HeapFree(0, 0, cur.r);
}

static int rgn_type(const struct rgn *g)
{
	return g->n == 0 ? 1 : g->n == 1 ? 2 : 3;
}

STD void *CreateRectRgn(int l, int t, int r, int b)
{
	struct rgn *g = HeapAlloc(0, 8, sizeof *g);
	int tmp;
	if (!g)
		return 0;
	init_once();
	g->o.type = OT_RGN;
	if (l > r) { tmp = l; l = r; r = tmp; }
	if (t > b) { tmp = t; t = b; b = tmp; }
	rgn_add(g, l, t, r, b);
	return g;
}

STD int CombineRgn(void *hd, void *h1, void *h2, int mode)
{
	struct rgn *d = chk(hd, OT_RGN), *a = chk(h1, OT_RGN), *b = chk(h2, OT_RGN);
	struct rgn res = { { 0 }, 0, 0, 0 };
	int i, j;
	if (!d || !a || mode < 1 || mode > 5 || (mode != RGN_COPY && !b))
		return 0;
	switch (mode) {
	case RGN_COPY:
		rgn_minus(&res, a, 0);
		break;
	case RGN_DIFF:
		rgn_minus(&res, a, b);
		break;
	case RGN_OR:
		rgn_minus(&res, a, 0);
		rgn_minus(&res, b, a);
		break;
	case RGN_XOR:
		rgn_minus(&res, a, b);
		rgn_minus(&res, b, a);
		break;
	case RGN_AND:
		for (i = 0; i < a->n; i++)
			for (j = 0; j < b->n; j++)
				rgn_add(&res, a->r[i].l > b->r[j].l ? a->r[i].l : b->r[j].l,
					a->r[i].t > b->r[j].t ? a->r[i].t : b->r[j].t,
					a->r[i].r < b->r[j].r ? a->r[i].r : b->r[j].r,
					a->r[i].b < b->r[j].b ? a->r[i].b : b->r[j].b);
		break;
	}
	HeapFree(0, 0, d->r);
	d->r = res.r;
	d->n = res.n;
	d->cap = res.cap;
	return rgn_type(d);
}

STD int PtInRegion(void *h, int x, int y)
{
	struct rgn *g = chk(h, OT_RGN);
	int i;
	if (!g)
		return 0;
	for (i = 0; i < g->n; i++)
		if (x >= g->r[i].l && x < g->r[i].r && y >= g->r[i].t && y < g->r[i].b)
			return 1;
	return 0;
}

STD int RectInRegion(void *h, const struct rect *q)
{
	struct rgn *g = chk(h, OT_RGN);
	long l, t, r, b;
	int i;
	if (!g || !q)
		return 0;
	l = q->l < q->r ? q->l : q->r; r = q->l < q->r ? q->r : q->l;
	t = q->t < q->b ? q->t : q->b; b = q->t < q->b ? q->b : q->t;
	for (i = 0; i < g->n; i++)
		if (l < g->r[i].r && r > g->r[i].l && t < g->r[i].b && b > g->r[i].t)
			return 1;
	return 0;
}

/* RGNDATA: RGNDATAHEADER {size=32, type=1, count, rgnsize, bound} + RECTs */
STD unsigned GetRegionData(void *h, unsigned count, unsigned char *data)
{
	struct rgn *g = chk(h, OT_RGN);
	unsigned need, *hd;
	long bl = 0, bt = 0, br = 0, bb = 0, *rc;
	int i;
	if (!g)
		return 0;
	need = 32 + 16 * (unsigned)g->n;
	if (!data)
		return need;
	if (count < need)
		return 0;
	for (i = 0; i < g->n; i++) {
		if (!i || g->r[i].l < bl) bl = g->r[i].l;
		if (!i || g->r[i].t < bt) bt = g->r[i].t;
		if (!i || g->r[i].r > br) br = g->r[i].r;
		if (!i || g->r[i].b > bb) bb = g->r[i].b;
	}
	hd = (unsigned *)data;
	hd[0] = 32; hd[1] = 1; hd[2] = (unsigned)g->n; hd[3] = 16 * (unsigned)g->n;
	rc = (long *)(data + 16);
	rc[0] = bl; rc[1] = bt; rc[2] = br; rc[3] = bb;
	for (i = 0; i < g->n; i++) {
		rc = (long *)(data + 32 + 16 * i);
		rc[0] = g->r[i].l; rc[1] = g->r[i].t; rc[2] = g->r[i].r; rc[3] = g->r[i].b;
	}
	return need;
}

/* ================= fonts and text ================= */
/* Public-domain 8x8 glyphs for ASCII 32..126, bit 0 = leftmost pixel. Text is
 * drawn by nearest-neighbour scaling to the font cell: 8x16 for the stock font. */
static const unsigned char glyphs[95][8] = {
	{0,0,0,0,0,0,0,0}, {0x18,0x3C,0x3C,0x18,0x18,0,0x18,0},
	{0x36,0x36,0,0,0,0,0,0}, {0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0},
	{0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0}, {0,0x63,0x33,0x18,0x0C,0x66,0x63,0},
	{0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0}, {0x06,0x06,0x03,0,0,0,0,0},
	{0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0}, {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0},
	{0,0x66,0x3C,0xFF,0x3C,0x66,0,0}, {0,0x0C,0x0C,0x3F,0x0C,0x0C,0,0},
	{0,0,0,0,0,0x0C,0x0C,0x06}, {0,0,0,0x3F,0,0,0,0},
	{0,0,0,0,0,0x0C,0x0C,0}, {0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0},
	{0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0}, {0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0},
	{0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0}, {0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0},
	{0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0}, {0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0},
	{0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0}, {0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0},
	{0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0}, {0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0},
	{0,0x0C,0x0C,0,0,0x0C,0x0C,0}, {0,0x0C,0x0C,0,0,0x0C,0x0C,0x06},
	{0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0}, {0,0,0x3F,0,0,0x3F,0,0},
	{0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0}, {0x1E,0x33,0x30,0x18,0x0C,0,0x0C,0},
	{0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0}, {0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0},
	{0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0}, {0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0},
	{0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0}, {0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0},
	{0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0}, {0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0},
	{0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0}, {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0},
	{0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0}, {0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0},
	{0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0}, {0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0},
	{0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0}, {0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0},
	{0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0}, {0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0},
	{0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0}, {0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0},
	{0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0}, {0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0},
	{0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0}, {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0},
	{0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0}, {0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0},
	{0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0}, {0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0},
	{0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0}, {0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0},
	{0x08,0x1C,0x36,0x63,0,0,0,0}, {0,0,0,0,0,0,0,0xFF},
	{0x0C,0x0C,0x18,0,0,0,0,0}, {0,0,0x1E,0x30,0x3E,0x33,0x6E,0},
	{0x07,0x06,0x06,0x3E,0x66,0x66,0x3B,0}, {0,0,0x1E,0x33,0x03,0x33,0x1E,0},
	{0x38,0x30,0x30,0x3E,0x33,0x33,0x6E,0}, {0,0,0x1E,0x33,0x3F,0x03,0x1E,0},
	{0x1C,0x36,0x06,0x0F,0x06,0x06,0x0F,0}, {0,0,0x6E,0x33,0x33,0x3E,0x30,0x1F},
	{0x07,0x06,0x36,0x6E,0x66,0x66,0x67,0}, {0x0C,0,0x0E,0x0C,0x0C,0x0C,0x1E,0},
	{0x30,0,0x30,0x30,0x30,0x33,0x33,0x1E}, {0x07,0x06,0x66,0x36,0x1E,0x36,0x67,0},
	{0x0E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0}, {0,0,0x33,0x7F,0x7F,0x6B,0x63,0},
	{0,0,0x1F,0x33,0x33,0x33,0x33,0}, {0,0,0x1E,0x33,0x33,0x33,0x1E,0},
	{0,0,0x3B,0x66,0x66,0x3E,0x06,0x0F}, {0,0,0x6E,0x33,0x33,0x3E,0x30,0x78},
	{0,0,0x3B,0x6E,0x66,0x06,0x0F,0}, {0,0,0x3E,0x03,0x1E,0x30,0x1F,0},
	{0x08,0x0C,0x3E,0x0C,0x0C,0x2C,0x18,0}, {0,0,0x33,0x33,0x33,0x33,0x6E,0},
	{0,0,0x33,0x33,0x33,0x1E,0x0C,0}, {0,0,0x63,0x6B,0x7F,0x7F,0x36,0},
	{0,0,0x63,0x36,0x1C,0x36,0x63,0}, {0,0,0x33,0x33,0x33,0x3E,0x30,0x1F},
	{0,0,0x3F,0x19,0x0C,0x26,0x3F,0}, {0x38,0x0C,0x0C,0x07,0x0C,0x0C,0x38,0},
	{0x18,0x18,0x18,0,0x18,0x18,0x18,0}, {0x07,0x0C,0x0C,0x38,0x0C,0x0C,0x07,0},
	{0x6E,0x3B,0,0,0,0,0,0}
};

static unsigned cr_rgb(unsigned c)
{
	return ((c & 255) << 16) | (c & 0xFF00) | ((c >> 16) & 255);
}

static void font_cell(const struct dc *d, int *h, int *w)
{
	const struct font *f = (const struct font *)d->font;
	if (f && f->o.type == OT_FONT) {
		*h = f->h;
		*w = f->w;
	} else {
		*h = 16;
		*w = 8;
	}
}

static void *makefont(const unsigned char *lf)
{
	struct font *f = HeapAlloc(0, 8, sizeof *f);
	unsigned i;
	long lh;
	int h;
	if (!f)
		return 0;
	init_once();
	f->o.type = OT_FONT;
	for (i = 0; i < 60; i++)
		f->lf[i] = lf[i];
	f->lf[59] = 0;
	lh = *(long *)f->lf;
	h = (int)(lh < 0 ? -lh : lh);
	if (!h)
		h = 16;
	if (h > 200)
		h = 200;
	f->h = h;
	f->w = h >= 2 ? (h * 3 + 2) / 5 : 1;
	return f;
}

STD void *CreateFontIndirectA(const unsigned char *lf)
{
	return lf ? makefont(lf) : 0;
}

STD void *CreateFontA(int h, int w, int esc, int orient, int weight, unsigned it, unsigned ul,
		      unsigned so, unsigned cs, unsigned op, unsigned cp, unsigned q, unsigned pf,
		      const char *face)
{
	unsigned char lf[60] = { 0 };
	unsigned i;
	*(long *)(lf + 0) = h; *(long *)(lf + 4) = w; *(long *)(lf + 8) = esc;
	*(long *)(lf + 12) = orient; *(long *)(lf + 16) = weight;
	lf[20] = (unsigned char)it; lf[21] = (unsigned char)ul; lf[22] = (unsigned char)so;
	lf[23] = (unsigned char)cs; lf[24] = (unsigned char)op; lf[25] = (unsigned char)cp;
	lf[26] = (unsigned char)q; lf[27] = (unsigned char)pf;
	if (face)
		for (i = 0; i < 31 && face[i]; i++)
			lf[28 + i] = (unsigned char)face[i];
	return makefont(lf);
}

STD void *GetCurrentObject(void *hdc, unsigned type)
{
	struct dc *d = DCOF(hdc);
	if (!d)
		return 0;
	switch (type) {
	case 1: return d->pen;
	case 2: return d->brush;
	case 5: return d->pal;
	case 6: return d->font;
	case 7: return d->bmp;
	}
	return 0;
}

STD int GetObjectA(void *h, int cb, void *buf)
{
	struct obj *o;
	unsigned char tmp[60] = { 0 };
	unsigned n, i;
	init_once();
	if ((unsigned)h < 0x1000)
		return 0;
	o = h;
	if (o->type == OT_BMP) {
		struct bmp *b = h;
		*(int *)(tmp + 4) = (int)b->w;
		*(int *)(tmp + 8) = (int)b->h;
		*(int *)(tmp + 12) = (int)b->pitch;
		*(short *)(tmp + 16) = 1;
		*(short *)(tmp + 18) = (short)b->bpp;
		*(void **)(tmp + 20) = b->bits;
		n = 24;
	} else if (o->type == OT_FONT) {
		for (i = 0; i < 60; i++)
			tmp[i] = ((struct font *)h)->lf[i];
		n = 60;
	} else if (o->type == OT_STOCK && (struct obj *)h - stock >= 9) {
		*(long *)tmp = 16;
		*(long *)(tmp + 16) = 400;
		tmp[23] = 255;	/* OEM_CHARSET */
		tmp[27] = 1;	/* FIXED_PITCH */
		for (i = 0; i < 6; i++)
			tmp[28 + i] = "System"[i];
		n = 60;
	} else if (o->type == OT_PAL) {
		*(short *)tmp = (short)((struct pal *)h)->n;
		n = 2;
	} else {
		return 0;
	}
	if (!buf)
		return (int)n;
	if (cb < 0)
		return 0;
	if ((unsigned)cb < n)
		n = (unsigned)cb;
	for (i = 0; i < n; i++)
		((unsigned char *)buf)[i] = tmp[i];
	return (int)n;
}

STD int GdiFlush(void)
{
	return 1;
}

STD int MoveToEx(void *hdc, int x, int y, struct point *prev)
{
	struct dc *d = DCOF(hdc);
	if (!d)
		return 0;
	if (prev) {
		prev->x = d->curx;
		prev->y = d->cury;
	}
	d->curx = x;
	d->cury = y;
	return 1;
}

STD int GetCurrentPositionEx(void *hdc, struct point *p)
{
	struct dc *d = DCOF(hdc);
	if (!d || !p)
		return 0;
	p->x = d->curx;
	p->y = d->cury;
	return 1;
}

/* ---- drawing primitives ---- */
static void present(struct dc *d, int x, int y, int w, int h)
{
	if (d->bmp == &screen_bmp && w > 0 && h > 0)
		vbe_present(x, y, w, h);
}

static void fill_rect(struct bmp *b, int l, int t, int r, int bt, unsigned raw)
{
	int x, y;
	if (l < 0) l = 0;
	if (t < 0) t = 0;
	if (r > (int)b->w) r = (int)b->w;
	if (bt > (int)b->h) bt = (int)b->h;
	for (y = t; y < bt; y++)
		for (x = l; x < r; x++)
			put_raw(b, x, y, raw);
}

static const unsigned brush_rgb[5] = { 0xFFFFFF, 0xC0C0C0, 0x808080, 0x404040, 0 };

/* A GDI brush handle's solid colour; 0 for NULL_BRUSH or anything else. */
int gdi_brush_rgb(void *h, unsigned *rgb)
{
	struct obj *o = h;
	init_once();
	if ((unsigned)h < 0x1000)
		return 0;
	if (o->type == OT_BRUSH) {
		*rgb = cr_rgb(((struct brush *)h)->rgb);
		return 1;
	}
	if (o->type == OT_STOCK && o - stock <= 4) {
		*rgb = brush_rgb[o - stock];
		return 1;
	}
	return 0;
}

/* Fill a rectangle of a DC's bitmap (device coordinates). */
void gdi_fill_dc(void *hdc, long l, long t, long r, long b, unsigned rgb)
{
	struct dc *d = DCOF(hdc);
	if (!d || !d->bmp)
		return;
	l += d->ox; r += d->ox; t += d->oy; b += d->oy;
	if (d->bmp == &screen_bmp)
		gdi_screen_buffer(0, 0);
	fill_rect(d->bmp, (int)l, (int)t, (int)r, (int)b, rgb_raw(d->bmp, rgb));
	present(d, (int)l, (int)t, (int)(r - l), (int)(b - t));
}

/* Fill a rectangle of the screen surface with the nearest palette colour. */
void gdi_fill_screen(long l, long t, long r, long b, unsigned rgb)
{
	if (gdi_screen_buffer(0, 0))
		fill_rect(&screen_bmp, (int)l, (int)t, (int)r, (int)b, rgb_raw(&screen_bmp, rgb));
}

/* Current pen colour; 0 for a NULL pen. */
static int pen_rgb(const struct dc *d, unsigned *rgb)
{
	const struct obj *o = d->pen;
	if (!o)
		return 0;
	if (o->type == OT_PEN) {
		const struct pen *p = d->pen;
		if (p->style == 5)
			return 0;
		*rgb = cr_rgb(p->rgb);
		return 1;
	}
	if (o - stock == 8)
		return 0;
	*rgb = (o - stock == 6) ? 0xFFFFFF : 0;
	return 1;
}

STD int Rectangle(void *hdc, int l, int t, int r, int b)
{
	struct dc *d = DCOF(hdc);
	unsigned prgb, brgb;
	int tmp;
	if (!d || !d->bmp)
		return 0;
	l += d->ox; r += d->ox; t += d->oy; b += d->oy;
	if (d->bmp == &screen_bmp)
		gdi_screen_buffer(0, 0);
	if (l > r) { tmp = l; l = r; r = tmp; }
	if (t > b) { tmp = t; t = b; b = tmp; }
	if (gdi_brush_rgb(d->brush, &brgb))
		fill_rect(d->bmp, l + 1, t + 1, r - 1, b - 1, rgb_raw(d->bmp, brgb));
	if (pen_rgb(d, &prgb)) {	/* anything but a NULL pen: 1-pixel border */
		unsigned raw = rgb_raw(d->bmp, prgb);
		fill_rect(d->bmp, l, t, r, t + 1, raw);
		fill_rect(d->bmp, l, b - 1, r, b, raw);
		fill_rect(d->bmp, l, t, l + 1, b, raw);
		fill_rect(d->bmp, r - 1, t, r, b, raw);
	}
	present(d, l, t, r - l, b - t);
	return 1;
}

STD unsigned SetTextColor(void *hdc, unsigned c)
{
	struct dc *d = DCOF(hdc);
	unsigned p;
	if (!d)
		return 0xFFFFFFFF;
	p = d->textcolor;
	d->textcolor = c & 0xFFFFFF;
	return p;
}

STD unsigned SetBkColor(void *hdc, unsigned c)
{
	struct dc *d = DCOF(hdc);
	unsigned p;
	if (!d)
		return 0xFFFFFFFF;
	p = d->bkcolor;
	d->bkcolor = c & 0xFFFFFF;
	return p;
}

STD unsigned GetTextColor(void *hdc)
{
	struct dc *d = DCOF(hdc);
	return d ? d->textcolor : 0xFFFFFFFF;
}

STD unsigned GetBkColor(void *hdc)
{
	struct dc *d = DCOF(hdc);
	return d ? d->bkcolor : 0xFFFFFFFF;
}

STD int SetROP2(void *hdc, int m)
{
	struct dc *d = DCOF(hdc);
	int p;
	if (!d || m < 1 || m > 16)
		return 0;
	p = d->rop2 ? d->rop2 : 13;	/* R2_COPYPEN */
	d->rop2 = m;
	return p;
}

STD int SaveDC(void *hdc)
{
	struct dc *d = DCOF(hdc);
	struct dcstate *s;
	if (!d || d->nsaved >= 8)
		return 0;
	s = &d->saved[d->nsaved++];
	s->brush = d->brush;
	s->pen = d->pen;
	s->font = d->font;
	s->mapmode = d->mapmode;
	s->rop2 = d->rop2;
	s->bkmode = d->bkmode;
	s->textalign = d->textalign;
	s->hasclip = d->hasclip;
	s->textcolor = d->textcolor;
	s->bkcolor = d->bkcolor;
	s->clip = d->clip;
	return d->nsaved;
}

STD int RestoreDC(void *hdc, int n)
{
	struct dc *d = DCOF(hdc);
	struct dcstate *s;
	int level;
	if (!d)
		return 0;
	level = n < 0 ? d->nsaved + n + 1 : n;
	if (level < 1 || level > d->nsaved)
		return 0;
	s = &d->saved[level - 1];
	d->brush = s->brush;
	d->pen = s->pen;
	d->font = s->font;
	d->mapmode = s->mapmode;
	d->rop2 = s->rop2;
	d->bkmode = s->bkmode;
	d->textalign = s->textalign;
	d->hasclip = s->hasclip;
	d->textcolor = s->textcolor;
	d->bkcolor = s->bkcolor;
	d->clip = s->clip;
	d->nsaved = level - 1;
	return 1;
}

static void dc_bounds(struct dc *d, struct rect *r)
{
	r->l = r->t = 0;
	r->r = d->bmp ? (long)d->bmp->w : SCR_W;
	r->b = d->bmp ? (long)d->bmp->h : SCR_H;
}

static int clip_type(struct dc *d)
{
	return d->clip.l >= d->clip.r || d->clip.t >= d->clip.b ? 1 : 2;
}

STD int IntersectClipRect(void *hdc, int l, int t, int r, int b)
{
	struct dc *d = DCOF(hdc);
	if (!d)
		return 0;
	if (!d->hasclip) {
		dc_bounds(d, &d->clip);
		d->hasclip = 1;
	}
	if (l > d->clip.l)
		d->clip.l = l;
	if (t > d->clip.t)
		d->clip.t = t;
	if (r < d->clip.r)
		d->clip.r = r;
	if (b < d->clip.b)
		d->clip.b = b;
	if (d->clip.r < d->clip.l)
		d->clip.r = d->clip.l;
	if (d->clip.b < d->clip.t)
		d->clip.b = d->clip.t;
	return clip_type(d);
}

STD int SelectClipRgn(void *hdc, void *hrgn)
{
	struct dc *d = DCOF(hdc);
	struct rgn *g = hrgn ? chk(hrgn, OT_RGN) : 0;
	int i;
	if (!d || (hrgn && !g))
		return 0;
	if (!g) {
		d->hasclip = 0;
		return 2;
	}
	d->hasclip = 1;
	d->clip.l = d->clip.t = d->clip.r = d->clip.b = 0;
	for (i = 0; i < g->n; i++) {
		if (i == 0)
			d->clip = g->r[0];
		else {
			if (g->r[i].l < d->clip.l)
				d->clip.l = g->r[i].l;
			if (g->r[i].t < d->clip.t)
				d->clip.t = g->r[i].t;
			if (g->r[i].r > d->clip.r)
				d->clip.r = g->r[i].r;
			if (g->r[i].b > d->clip.b)
				d->clip.b = g->r[i].b;
		}
	}
	return clip_type(d);
}

STD int GetClipBox(void *hdc, struct rect *r)
{
	struct dc *d = DCOF(hdc);
	if (!d || !r)
		return 0;
	if (d->hasclip) {
		*r = d->clip;
		return clip_type(d);
	}
	dc_bounds(d, r);
	return 2;
}

STD int SetBkMode(void *hdc, int m)
{
	struct dc *d = DCOF(hdc);
	int p;
	if (!d || m < 1 || m > 2)
		return 0;
	p = d->bkmode;
	d->bkmode = m;
	return p;
}

STD unsigned SetTextAlign(void *hdc, unsigned a)
{
	struct dc *d = DCOF(hdc);
	int p;
	if (!d || a > 0xFF)
		return 0xFFFFFFFF;
	p = d->textalign;
	d->textalign = (int)a;
	return (unsigned)p;
}

STD int ExtTextOutA(void *hdc, int x, int y, unsigned opt, const struct rect *rc, const char *s,
		    unsigned n, const int *dx)
{
	struct dc *d = DCOF(hdc);
	struct bmp *db;
	int fh, fw, tw = 0, i, ax, gx, gy, minx;
	unsigned fg, bg;
	if (!d || !d->bmp)
		return 0;
	db = d->bmp;
	x += d->ox; y += d->oy;
	if (rc) {
		/* rc is const: shift a local copy */
		static struct rect lrc;
		lrc.l = rc->l + d->ox; lrc.r = rc->r + d->ox;
		lrc.t = rc->t + d->oy; lrc.b = rc->b + d->oy;
		rc = &lrc;
	}
	if (db == &screen_bmp)
		gdi_screen_buffer(0, 0);
	font_cell(d, &fh, &fw);
	fg = rgb_raw(db, cr_rgb(d->textcolor));
	bg = rgb_raw(db, cr_rgb(d->bkcolor));
	if ((opt & 2) && rc) {
		fill_rect(db, (int)rc->l, (int)rc->t, (int)rc->r, (int)rc->b, bg);
		present(d, (int)rc->l, (int)rc->t, (int)(rc->r - rc->l), (int)(rc->b - rc->t));
	}
	if (!s || !n)
		return 1;
	if (d->textalign & 1) {		/* TA_UPDATECP */
		x = d->curx;
		y = d->cury;
	}
	for (i = 0; i < (int)n; i++)
		tw += dx ? dx[i] : fw;
	if ((d->textalign & 6) == 6)
		x -= tw / 2;
	else if (d->textalign & 2)
		x -= tw;
	if ((d->textalign & 24) == 24)
		y -= fh - fh / 4;
	else if (d->textalign & 8)
		y -= fh;
	ax = x;
	minx = x;
	for (i = 0; i < (int)n; i++) {
		unsigned c = (unsigned char)s[i];
		const unsigned char *g = glyphs[(c >= 32 && c <= 126 ? c : 63) - 32];
		int adv = dx ? dx[i] : fw;
		if (c < 32)
			g = glyphs[0];
		for (gy = 0; gy < fh; gy++) {
			int py = y + gy;
			unsigned bits = g[gy * 8 / fh];
			if (py < 0 || py >= (int)db->h)
				continue;
			for (gx = 0; gx < fw; gx++) {
				int px = ax + gx;
				if (px < 0 || px >= (int)db->w)
					continue;
				if (bits & (1u << (gx * 8 / fw)))
					put_raw(db, px, py, fg);
				else if (d->bkmode == 2 && !(opt & 2))
					put_raw(db, px, py, bg);
			}
		}
		ax += adv;
	}
	if (d->textalign & 1)
		d->curx = x + tw;
	present(d, minx, y, tw, fh);
	return 1;
}

STD int TextOutA(void *hdc, int x, int y, const char *s, int n)
{
	if (n < 0)
		return 0;
	return ExtTextOutA(hdc, x, y, 0, 0, s, (unsigned)n, 0);
}

STD int GetTextExtentPoint32A(void *hdc, const char *s, int n, long *sz)
{
	struct dc *d = DCOF(hdc);
	int h, w;
	(void)s;
	if (!d || !sz || n < 0)
		return 0;
	font_cell(d, &h, &w);
	sz[0] = (long)w * n;
	sz[1] = (h * 9 + 4) / 8;
	return 1;
}

STD int GetTextExtentExPointA(void *hdc, const char *s, int n, int maxw, int *fit, int *dx,
			      long *sz)
{
	struct dc *d = DCOF(hdc);
	int h, w, i, f = 0;
	(void)s;
	if (!d || !sz || n < 0)
		return 0;
	font_cell(d, &h, &w);
	for (i = 0; i < n; i++) {
		if (dx)
			dx[i] = w * (i + 1);
		if (maxw < 0 || w * (i + 1) <= maxw)
			f = i + 1;
	}
	if (fit)
		*fit = f;
	sz[0] = (long)w * n;
	sz[1] = (h * 9 + 4) / 8;
	return 1;
}

/* TEXTMETRICA: 11 LONGs then 9 BYTEs (56 bytes) */
STD int GetTextMetricsA(void *hdc, unsigned char *tm)
{
	struct dc *d = DCOF(hdc);
	int h, w, i;
	long *l = (long *)tm;
	if (!d || !tm)
		return 0;
	font_cell(d, &h, &w);
	h = (h * 9 + 4) / 8;
	for (i = 0; i < 56; i++)
		tm[i] = 0;
	l[0] = h; l[1] = h - h / 4; l[2] = h / 4;
	l[5] = w; l[6] = w; l[7] = 400;
	l[9] = 96; l[10] = 96;
	tm[44] = 32; tm[45] = 255; tm[46] = '?'; tm[47] = ' ';
	return 1;
}

STD int GetCharABCWidthsA(void *hdc, unsigned first, unsigned last, int *abc)
{
	struct dc *d = DCOF(hdc);
	int h, w;
	unsigned i;
	if (!d || !abc || last < first)
		return 0;
	font_cell(d, &h, &w);
	for (i = 0; i <= last - first; i++) {
		abc[3 * i] = 0;
		abc[3 * i + 1] = w;
		abc[3 * i + 2] = 0;
	}
	return 1;
}

/* ================= palette entries and GetDIBits ================= */
STD unsigned GetPaletteEntries(void *hpal, unsigned start, unsigned n, unsigned char *pe)
{
	struct pal *p = chk(hpal, OT_PAL);
	unsigned i;
	if (!p)
		return 0;
	if (!pe)
		return p->n;
	if (start >= p->n)
		return 0;
	if (start + n > p->n)
		n = p->n - start;
	for (i = 0; i < n; i++) {	/* PALETTEENTRY is r,g,b,flags */
		pe[4 * i] = p->e[start + i].r;
		pe[4 * i + 1] = p->e[start + i].g;
		pe[4 * i + 2] = p->e[start + i].b;
		pe[4 * i + 3] = p->e[start + i].flags;
	}
	return n;
}

STD unsigned GetNearestPaletteIndex(void *hpal, unsigned color)
{
	struct pal *p = chk(hpal, OT_PAL);
	unsigned i, best = 0, bd = 0xFFFFFFFFu;
	int r = color & 255, gg = (color >> 8) & 255, b = (color >> 16) & 255;
	if (!p || !p->n)
		return 0xFFFFFFFFu;
	for (i = 0; i < p->n; i++) {
		int dr = p->e[i].r - r, dg = p->e[i].g - gg, db = p->e[i].b - b;
		unsigned d = (unsigned)(dr * dr + dg * dg + db * db);
		if (d < bd) {
			bd = d;
			best = i;
		}
	}
	return best;
}

STD unsigned SetPaletteEntries(void *hpal, unsigned start, unsigned n, const unsigned char *pe)
{
	struct pal *p = chk(hpal, OT_PAL);
	unsigned i;
	if (!p || !pe || start >= p->n)
		return 0;
	if (start + n > p->n)
		n = p->n - start;
	for (i = 0; i < n; i++) {
		p->e[start + i].r = pe[4 * i];
		p->e[start + i].g = pe[4 * i + 1];
		p->e[start + i].b = pe[4 * i + 2];
		p->e[start + i].flags = pe[4 * i + 3];
	}
	return n;
}

/* The system palette: the 20 static colours plus whatever was realized. */
STD unsigned GetSystemPaletteEntries(void *hdc, unsigned start, unsigned n, unsigned char *pe)
{
	unsigned i;
	if (!DCOF(hdc))
		return 0;
	if (!pe)
		return 256;
	if (start >= 256)
		return 0;
	if (start + n > 256)
		n = 256 - start;
	for (i = 0; i < n; i++) {
		pe[4 * i] = scr_pal[start + i].r;
		pe[4 * i + 1] = scr_pal[start + i].g;
		pe[4 * i + 2] = scr_pal[start + i].b;
		pe[4 * i + 3] = 0;
	}
	return n;
}

STD int GetDIBits(void *hdc, void *hbm, unsigned start, unsigned nlines, void *bits,
		  struct bmih *bi, unsigned usage)
{
	struct bmp *b = chk(hbm, OT_BMP);
	unsigned bpp, stride, r, x, i;
	unsigned char *tab;
	int topdown;
	if (!DCOF(hdc) || !b || !bi || bi->size < 40)
		return 0;
	bpp = bi->bpp ? bi->bpp : b->bpp;
	if (bpp != 8 && bpp != 24 && bpp != 32 && bpp != b->bpp)
		return 0;
	tab = (unsigned char *)bi + bi->size;
	if (!bits || !bi->bpp) {	/* query: fill in the header */
		bi->width = (long)b->w;
		bi->height = (long)b->h;
		bi->planes = 1;
		bi->bpp = (unsigned short)bpp;
		bi->comp = 0;
		bi->sizeimage = pitch_of(b->w, bpp) * b->h;
		if (!bits)
			return 1;
	}
	if (bpp == 8) {
		for (i = 0; i < 256; i++) {
			if (usage == 1) {
				tab[2 * i] = (unsigned char)i;
				tab[2 * i + 1] = 0;
			} else {
				tab[4 * i] = scr_pal[i].b; tab[4 * i + 1] = scr_pal[i].g;
				tab[4 * i + 2] = scr_pal[i].r; tab[4 * i + 3] = 0;
			}
		}
	}
	topdown = bi->height < 0;
	stride = pitch_of(b->w, bpp);
	if (start >= b->h)
		return 0;
	if (start + nlines > b->h)
		nlines = b->h - start;
	for (r = 0; r < nlines; r++) {
		unsigned sy = topdown ? start + r : b->h - 1 - (start + r);
		unsigned char *row = (unsigned char *)bits + r * stride;
		for (x = 0; x < b->w; x++) {
			unsigned v = get_raw(b, x, sy), rgb;
			if (bpp == 8) {
				row[x] = (unsigned char)(b->bpp == 8 ? v : nearest(raw_rgb(b, v)));
			} else if (bpp == 24 || bpp == 32) {
				rgb = raw_rgb(b, v);
				row[bpp / 8 * x] = (unsigned char)rgb;
				row[bpp / 8 * x + 1] = (unsigned char)(rgb >> 8);
				row[bpp / 8 * x + 2] = (unsigned char)(rgb >> 16);
				if (bpp == 32)
					row[4 * x + 3] = 0;
			} else {
				struct bmp t = *b;
				t.bits = row;
				put_raw(&t, x, 0, v);
			}
		}
	}
	return (int)nlines;
}

/* Minimal stand-ins: no scaling (the copy is clipped to the smaller size). */
STD int StretchBlt(void *hdd, int dx, int dy, int dw, int dh, void *hds, int sx, int sy,
		   int sw, int sh, unsigned rop)
{
	return BitBlt(hdd, dx, dy, dw < sw ? dw : sw, dh < sh ? dh : sh, hds, sx, sy, rop);
}

STD int StretchDIBits(void *hdc, int dx, int dy, int dw, int dh, int sx, int sy, int sw, int sh,
		      const void *bits, const void *bi, unsigned usage, unsigned rop)
{
	(void)hdc; (void)dx; (void)dy; (void)dw; (void)dh; (void)sx; (void)sy; (void)sw; (void)sh;
	(void)bits; (void)bi; (void)usage; (void)rop;
	return 0;
}

STD int PatBlt(void *hdc, int x, int y, int w, int h, unsigned rop)
{
	return BitBlt(hdc, x, y, w, h, 0, 0, 0, rop);
}

STD int SetStretchBltMode(void *hdc, int mode)
{
	(void)hdc; (void)mode;
	return 1;	/* previous mode: BLACKONWHITE */
}

STD unsigned GetPixel(void *hdc, int x, int y)
{
	(void)hdc; (void)x; (void)y;
	return 0xFFFFFFFFu;	/* CLR_INVALID */
}

STD unsigned SetPixel(void *hdc, int x, int y, unsigned rgb)
{
	(void)hdc; (void)x; (void)y;
	return rgb;
}

STD unsigned GetSystemPaletteUse(void *hdc)
{
	(void)hdc;
	return 1;	/* SYSPAL_STATIC */
}

STD void *CreateCompatibleBitmap(void *hdc, int w, int h)
{
	struct dc *d = DCOF(hdc);
	struct bmp *b;
	if (!d || w <= 0 || h <= 0)
		return 0;
	b = new_bmp(w, h, d->bmp->bpp);
	return b;
}

#define E(n) { #n, (void *)n }
STD unsigned GdiSetBatchLimit(unsigned n) { (void)n; return 1; }

STD void *CreateSolidBrush(unsigned rgb)
{
	struct brush *b = HeapAlloc(0, 8, sizeof *b);
	if (!b)
		return 0;
	b->o.type = OT_BRUSH;
	b->rgb = rgb & 0xffffff;
	return b;
}
STD void *CreatePen(int style, int width, unsigned rgb)
{
	struct pen *p = HeapAlloc(0, 8, sizeof *p);
	if (!p)
		return 0;
	p->o.type = OT_PEN;
	p->style = style;
	p->width = width;
	p->rgb = rgb & 0xffffff;
	return p;
}

STD void *CreateBrushIndirect(const unsigned *lb)
{
	if (!lb)
		return 0;
	if (lb[0] == 1)
		return GetStockObject(5);
	return CreateSolidBrush(lb[1]);
}

STD int LineTo(void *hdc, int x, int y)
{
	struct dc *d = DCOF(hdc);
	unsigned prgb;
	int x0, y0, dx, dy, sx, sy, err, e2, minx, miny, maxx, maxy;
	if (!d || !d->bmp)
		return 0;
	x0 = d->curx + d->ox; y0 = d->cury + d->oy;
	d->curx = x; d->cury = y;
	x += d->ox; y += d->oy;
	if (!pen_rgb(d, &prgb))
		return 1;
	if (d->bmp == &screen_bmp)
		gdi_screen_buffer(0, 0);
	dx = x > x0 ? x - x0 : x0 - x;
	dy = y > y0 ? y - y0 : y0 - y;
	sx = x0 < x ? 1 : -1;
	sy = y0 < y ? 1 : -1;
	err = dx - dy;
	minx = x < x0 ? x : x0; maxx = x < x0 ? x0 : x;
	miny = y < y0 ? y : y0; maxy = y < y0 ? y0 : y;
	for (;;) {
		/* the end point is not drawn, as in Windows */
		if (x0 == x && y0 == y)
			break;
		if (x0 >= 0 && y0 >= 0 && x0 < (int)d->bmp->w && y0 < (int)d->bmp->h)
			put_raw(d->bmp, (unsigned)x0, (unsigned)y0, rgb_raw(d->bmp, prgb));
		e2 = 2 * err;
		if (e2 > -dy) { err -= dy; x0 += sx; }
		if (e2 < dx) { err += dx; y0 += sy; }
	}
	present(d, minx, miny, maxx - minx + 1, maxy - miny + 1);
	return 1;
}

STD int Ellipse(void *hdc, int l, int t, int r, int b)
{
	struct dc *d = DCOF(hdc);
	unsigned prgb, brgb;
	int tmp, x, y, w, h, hasb, hasp;
	long a2, b2;
	if (!d || !d->bmp)
		return 0;
	l += d->ox; r += d->ox; t += d->oy; b += d->oy;
	if (d->bmp == &screen_bmp)
		gdi_screen_buffer(0, 0);
	if (l > r) { tmp = l; l = r; r = tmp; }
	if (t > b) { tmp = t; t = b; b = tmp; }
	w = r - l; h = b - t;
	if (w <= 0 || h <= 0)
		return 1;
	hasb = gdi_brush_rgb(d->brush, &brgb);
	hasp = pen_rgb(d, &prgb);
	/* pixel (x,y) with centre offsets doubled: inside when (2x+1-w)^2*h^2 + (2y+1-h)^2*w^2 <= w^2*h^2 */
	a2 = (long)w * w; b2 = (long)h * h;
	for (y = 0; y < h; y++) {
		for (x = 0; x < w; x++) {
			long u = 2L * x + 1 - w, v = 2L * y + 1 - h;
			long in = u * u * b2 + v * v * a2, lim = a2 * b2;
			int edge;
			if (in > lim)
				continue;
			/* edge: a 4-neighbour lies outside */
			edge = 0;
			{
				long ux = u - 2, uy = u + 2, vy = v - 2, vz = v + 2;
				if (ux * ux * b2 + v * v * a2 > lim || uy * uy * b2 + v * v * a2 > lim ||
				    u * u * b2 + vy * vy * a2 > lim || u * u * b2 + vz * vz * a2 > lim)
					edge = 1;
			}
			if (edge ? hasp : hasb) {
				int px = l + x, py = t + y;
				if (px >= 0 && py >= 0 && px < (int)d->bmp->w && py < (int)d->bmp->h)
					put_raw(d->bmp, (unsigned)px, (unsigned)py,
						rgb_raw(d->bmp, edge ? prgb : brgb));
			}
		}
	}
	present(d, l, t, w, h);
	return 1;
}

STD void *CreatePatternBrush(void *bmp) { (void)bmp; return GetStockObject(4); }
STD void *CreateBitmap(int w, int h, unsigned planes, unsigned bpp, const void *bits)
{
	(void)w; (void)h; (void)planes; (void)bpp; (void)bits;
	return 0;	/* unsupported: callers treat NULL as failure */
}

const struct k32_entry gdi_table[] = {
	E(StretchBlt), E(StretchDIBits), E(PatBlt), E(SetStretchBltMode), E(GetPixel), E(SetPixel),
	E(GetSystemPaletteUse), E(CreateCompatibleBitmap), E(GdiSetBatchLimit),	E(AnimatePalette), E(BitBlt), E(CreateCompatibleDC), E(CreateDIBitmap), E(CreateICA), E(CreateDCA),
	E(CreatePalette), E(DeleteDC), E(DeleteObject), E(CorkVbePaletteEntry),
	E(CorkVbeReadPixel), E(CorkVbeStatus), E(DPtoLP), E(SetDIBits), E(LPtoDP), E(CreateDIBSection), E(PtInRegion), E(GetDeviceCaps),
	E(GetMapMode), E(GetStockObject), E(CreateSolidBrush), E(CreatePen), E(CreateBrushIndirect), E(LineTo), E(Ellipse), E(CreatePatternBrush), E(CreateBitmap), E(RealizePalette), E(SelectObject),
	E(SelectPalette), E(SetDIBitsToDevice), E(SetMapMode), E(UnrealizeObject),
	E(CombineRgn), E(CreateFontA), E(CreateFontIndirectA), E(CreateRectRgn), E(ExtTextOutA), E(GdiFlush), E(GetCharABCWidthsA), E(GetCurrentObject), E(GetCurrentPositionEx), E(GetDIBits), E(GetObjectA), E(GetPaletteEntries), E(GetNearestPaletteIndex), E(GetRegionData), E(GetSystemPaletteEntries), E(GetTextExtentExPointA), E(GetTextExtentPoint32A), E(GetTextMetricsA), E(MoveToEx), E(Rectangle), E(RectInRegion), E(SetBkColor), E(SetBkMode), E(GetBkColor), E(GetTextColor), E(SetROP2), E(SaveDC), E(RestoreDC), E(IntersectClipRect), E(SelectClipRgn), E(GetClipBox), E(SetPaletteEntries), E(SetTextAlign), E(SetTextColor), E(TextOutA),
	{ 0, 0 }
};
