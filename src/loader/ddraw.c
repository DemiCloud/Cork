/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Built-in DDRAW.dll: IDirectDraw / IDirectDraw2, IDirectDrawSurface (1-3),
 * IDirectDrawPalette for 640x480x8 full-screen use. The primary surface is
 * the GDI32 screen buffer, so GDI and DirectDraw share one picture and the
 * VBE presenter shows both. Windows 98 signatures; all methods are stdcall. */
#include "k32.h"
#include "util.h"
#include "gdi32.h"
#include "vbe.h"
#include "dos.h"
#include "trace.h"

#define STD __attribute__((stdcall))
typedef long HR;

enum {
	DD_OK = 0, E_NOINTERFACE = (int)0x80004002, E_NOTIMPL = (int)0x80004001,
	E_FAIL = (int)0x80004005, E_INVALIDARG = (int)0x80070057,
	E_OUTOFMEM = (int)0x8007000E, DDERR_NOTFOUND = (int)0x887600FF,
	DDERR_SURFACELOST = (int)0x887601C2,
	SCR_W = 640, SCR_H = 480,
	CAPS_BACKBUFFER = 0x4, CAPS_PRIMARY = 0x200,
	F_CAPS = 1, F_HEIGHT = 2, F_WIDTH = 4, F_PITCH = 8, F_BACKCNT = 0x20,
	F_PIXFMT = 0x1000, F_LPSURF = 0x800,
	BLT_KEYSRC = 0x8000, BLT_COLORFILL = 0x400,
	FAST_SRCKEY = 1, CKEY_SRCBLT = 8
};

struct dd;
struct surf {
	const void *const *vt;
	int refs, w, h, pitch, caps, own, locked;
	unsigned char *bits;
	struct surf *back;
	struct pal *pal;
	struct clip *clip;
	struct dd *dd;
	int haskey;
	unsigned key;
};
struct clip {
	const void *const *vt;
	int refs, ninit;
	void *hwnd;
	unsigned nrects;
	int rects[64][4];
};
struct pal { const void *const *vt; int refs; unsigned char e[256][4]; };
struct dd { const void *const *vt; int refs, coop, set; };

static const void *const dd_vt[], *const dd2_vt[], *const d3d_vt[], *const surf_vt[], *const pal_vt[], *const clip_vt[];
static struct dd the_dd;
static struct dd the_dd2;
static struct dd the_d3d;
static struct surf *primary;

/* tr_on: the last TR line was printed in full, so detail lines may follow. */
static int tr_on;
/* The display mode set: 640x480, or 320x240 shown doubled. */
static unsigned mode_w = SCR_W, mode_h = SCR_H;
#define TR(n) do { tr_on = trace_event("dd " n); } while (0)

static void *dalloc(unsigned n) { return HeapAlloc(0, 8, n); }
static void dfree(void *p) { HeapFree(0, 0, p); }

static int guid_is(const unsigned char *g, unsigned d1, unsigned short d2, unsigned short d3, unsigned char b0)
{
	return g && *(const unsigned *)g == d1 && *(const unsigned short *)(g + 4) == d2 &&
	       *(const unsigned short *)(g + 6) == d3 && g[8] == b0;
}

/* ---- palette ---- */
static void pal_apply(struct pal *p)
{
	struct gdi_rgbquad *s = gdi_screen_palette();
	unsigned i;
	for (i = 0; i < 256; i++) {
		s[i].r = p->e[i][0];
		s[i].g = p->e[i][1];
		s[i].b = p->e[i][2];
		s[i].flags = 0;
	}
	vbe_palette();
}

static HR STD pal_qi(struct pal *p, const void *iid, void **out)
{
	TR("pal_qi");
	if (guid_is(iid, 0x6C14DB84, 0xA733, 0x11CE, 0xA5)) {
		p->refs++;
		*out = p;
		return DD_OK;
	}
	*out = 0;
	return E_NOINTERFACE;
}
static unsigned STD pal_addref(struct pal *p) { TR("pal_addref"); return ++p->refs; }
static unsigned STD pal_release(struct pal *p)
{
	TR("pal_release");
	if (--p->refs > 0)
		return p->refs;
	dfree(p);
	return 0;
}
static HR STD pal_getcaps(struct pal *p, unsigned *caps) { TR("pal_getcaps"); (void)p; *caps = 0x4; /* 8BIT */ return DD_OK; }
static HR STD pal_getentries(struct pal *p, unsigned flags, unsigned start, unsigned n, unsigned char *out)
{
	TR("pal_getentries");
	(void)flags;
	if (start + n > 256)
		return E_INVALIDARG;
	memcpy(out, p->e[start], n * 4);
	return DD_OK;
}
static HR STD pal_init(struct pal *p, void *dd, unsigned flags, unsigned char *e)
{
	TR("pal_init");
	(void)p; (void)dd; (void)flags; (void)e;
	return E_NOTIMPL;
}
static HR STD pal_setentries(struct pal *p, unsigned flags, unsigned start, unsigned n, unsigned char *in)
{
	TR("pal_setentries");
	unsigned i;
	(void)flags;
	if (start + n > 256)
		return E_INVALIDARG;
	for (i = 0; i < n; i++) {
		p->e[start + i][0] = in[i * 4];
		p->e[start + i][1] = in[i * 4 + 1];
		p->e[start + i][2] = in[i * 4 + 2];
		p->e[start + i][3] = 0;
	}
	if (primary && primary->pal == p)
		pal_apply(p);
	return DD_OK;
}
static const void *const pal_vt[] = { pal_qi, pal_addref, pal_release, pal_getcaps,
	pal_getentries, pal_init, pal_setentries };

/* ---- clipper (list applied in Blt; hwnd stored only) ---- */
enum { DDERR_NOCLIPLIST_ = (int)0x887600CD, DDERR_NOCLIPPERATTACHED_ = (int)0x88760238,
       DDERR_REGIONTOOSMALL_ = (int)0x887607D0, DDERR_ALREADYINIT_ = (int)0x88760005 };
static HR STD clip_qi(struct clip *c, const void *iid, void **out)
{
	TR("clip_qi");
	if (guid_is(iid, 0x6C14DB85, 0xA733, 0x11CE, 0xA5)) {
		c->refs++;
		*out = c;
		return DD_OK;
	}
	*out = 0;
	return E_NOINTERFACE;
}
static unsigned STD clip_addref(struct clip *c) { TR("clip_addref"); return ++c->refs; }
static unsigned STD clip_release(struct clip *c)
{
	TR("clip_release");
	if (--c->refs > 0)
		return c->refs;
	dfree(c);
	return 0;
}
static HR STD clip_getcliplist(struct clip *c, const int *rect, unsigned char *data, unsigned *size)
{
	unsigned need = 32 + c->nrects * 16, i;
	unsigned *h;
	TR("clip_getcliplist");
	(void)rect;
	if (!size)
		return E_INVALIDARG;
	if (!c->nrects)
		return DDERR_NOCLIPLIST_;
	if (!data) {
		*size = need;
		return DD_OK;
	}
	if (*size < need) {
		*size = need;
		return DDERR_REGIONTOOSMALL_;
	}
	h = (unsigned *)data;
	h[0] = 32; h[1] = 1; h[2] = c->nrects; h[3] = c->nrects * 16;
	{
		int l = c->rects[0][0], t = c->rects[0][1], r = c->rects[0][2], b = c->rects[0][3];
		for (i = 1; i < c->nrects; i++) {
			if (c->rects[i][0] < l) l = c->rects[i][0];
			if (c->rects[i][1] < t) t = c->rects[i][1];
			if (c->rects[i][2] > r) r = c->rects[i][2];
			if (c->rects[i][3] > b) b = c->rects[i][3];
		}
		h[4] = l; h[5] = t; h[6] = r; h[7] = b;
	}
	for (i = 0; i < c->nrects * 4; i++)
		h[8 + i] = ((int *)c->rects)[i];
	*size = need;
	return DD_OK;
}
static HR STD clip_gethwnd(struct clip *c, void **hwnd)
{
	TR("clip_gethwnd");
	if (!hwnd)
		return E_INVALIDARG;
	*hwnd = c->hwnd;
	return DD_OK;
}
static HR STD clip_init(struct clip *c, void *dd, unsigned flags)
{
	TR("clip_init");
	(void)dd; (void)flags;
	if (c->ninit)
		return DDERR_ALREADYINIT_;
	c->ninit = 1;
	return DD_OK;
}
static HR STD clip_ischanged(struct clip *c, int *changed)
{
	TR("clip_ischanged");
	(void)c;
	if (!changed)
		return E_INVALIDARG;
	*changed = 0;
	return DD_OK;
}
static HR STD clip_setcliplist(struct clip *c, const unsigned char *data, unsigned flags)
{
	const unsigned *h = (const unsigned *)data;
	unsigned i;
	TR("clip_setcliplist");
	(void)flags;
	if (!data) {
		c->nrects = 0;
		return DD_OK;
	}
	if (h[2] > 64)
		return E_INVALIDARG;
	c->nrects = h[2];
	c->hwnd = 0;
	for (i = 0; i < c->nrects * 4; i++)
		((int *)c->rects)[i] = (int)h[8 + i];
	return DD_OK;
}
static HR STD clip_sethwnd(struct clip *c, unsigned flags, void *hwnd)
{
	TR("clip_sethwnd");
	(void)flags;
	c->hwnd = hwnd;
	return DD_OK;
}
static const void *const clip_vt[] = { clip_qi, clip_addref, clip_release, clip_getcliplist,
	clip_gethwnd, clip_init, clip_ischanged, clip_setcliplist, clip_sethwnd };

/* ---- surfaces ---- */
static void present(void)
{
	vbe_present(0, 0, SCR_W, SCR_H);
}

static struct surf *surf_new(struct dd *dd, int w, int h, int caps)
{
	struct surf *s = dalloc(sizeof *s);
	if (!s)
		return 0;
	s->vt = surf_vt;
	s->refs = 1;
	s->w = w;
	s->h = h;
	s->caps = caps;
	s->dd = dd;
	if (caps & CAPS_PRIMARY) {
		s->bits = gdi_screen_buffer(0, 0);
		s->w = (int)mode_w;
		s->h = (int)mode_h;
	} else {
		s->bits = dalloc((unsigned)((w + 3) & ~3) * h + 4);
		s->own = 1;
	}
	if (!s->bits) {
		dfree(s);
		return 0;
	}
	s->pitch = (caps & CAPS_PRIMARY) ? SCR_W : (w + 3) & ~3;
	return s;
}

static HR STD surf_qi(struct surf *s, const void *iid, void **out)
{
	TR("surf_qi");
	if (tr_on) {
		dos_puts(" iid ");
		put_hex(*(const unsigned *)iid);
		dos_puts("\r\n");
	}
	/* IDirectDrawSurface, ...2, ...3 share one vtable. */
	if (guid_is(iid, 0x6C14DB81, 0xA733, 0x11CE, 0xA5) || guid_is(iid, 0x57805885, 0x6EEC, 0x11CF, 0x94) ||
	    guid_is(iid, 0xDA044E00, 0x69B2, 0x11D0, 0xA1)) {
		s->refs++;
		*out = s;
		return DD_OK;
	}
	*out = 0;
	return E_NOINTERFACE;
}
static unsigned STD surf_addref(struct surf *s) { TR("surf_addref"); return ++s->refs; }
static unsigned STD surf_release(struct surf *s)
{
	TR("surf_release");
	if (--s->refs > 0)
		return s->refs;
	if (s->back)
		surf_release(s->back);
	if (s->pal)
		pal_release(s->pal);
	if (s->clip)
		clip_release(s->clip);
	if (s == primary)
		primary = 0;
	if (s->own)
		dfree(s->bits);
	dfree(s);
	return 0;
}

/* Stubs take the exact argument count: stdcall callees pop their own arguments. */
static HR STD s_addatt(unsigned a0,unsigned a1) { TR("s_addatt"); return E_NOTIMPL; }
static HR STD s_ovdirty(unsigned a0,unsigned a1) { TR("s_ovdirty"); return E_NOTIMPL; }
static HR STD s_bltbatch(unsigned a0,unsigned a1,unsigned a2,unsigned a3) { TR("s_bltbatch"); return E_NOTIMPL; }
static HR STD s_delatt(unsigned a0,unsigned a1,unsigned a2) { TR("s_delatt"); return E_NOTIMPL; }
static HR STD s_enumatt(unsigned a0,unsigned a1,unsigned a2) { TR("s_enumatt"); return E_NOTIMPL; }
static HR STD s_enumov(unsigned a0,unsigned a1,unsigned a2,unsigned a3) { TR("s_enumov"); return E_NOTIMPL; }
static HR STD s_bltstatus(unsigned a0,unsigned a1) { TR("s_bltstatus"); return DD_OK; }
static HR STD s_flipstatus(unsigned a0,unsigned a1) { TR("s_flipstatus"); return DD_OK; }
static HR STD s_getovpos(unsigned a0,unsigned a1,unsigned a2) { TR("s_getovpos"); return E_NOTIMPL; }
static HR STD s_init(unsigned a0,unsigned a1,unsigned a2) { TR("s_init"); return DD_OK; }
static HR STD s_islost(unsigned a0) { TR("s_islost"); return DD_OK; }
static HR STD s_relDC(unsigned a0,unsigned a1) { TR("s_relDC"); return DD_OK; }
static HR STD s_restore(unsigned a0) { TR("s_restore"); return DD_OK; }
static HR STD s_setovpos(unsigned a0,unsigned a1,unsigned a2) { TR("s_setovpos"); return E_NOTIMPL; }
static HR STD s_updov(unsigned a0,unsigned a1,unsigned a2,unsigned a3,unsigned a4,unsigned a5) { TR("s_updov"); return E_NOTIMPL; }
static HR STD s_updovd(unsigned a0,unsigned a1) { TR("s_updovd"); return E_NOTIMPL; }
static HR STD s_updovz(unsigned a0,unsigned a1,unsigned a2) { TR("s_updovz"); return E_NOTIMPL; }
static HR STD s_pagelock(unsigned a0,unsigned a1) { TR("s_pagelock"); return DD_OK; }
static HR STD s_setdesc(unsigned a0,unsigned a1,unsigned a2) { TR("s_setdesc"); return E_NOTIMPL; }
static HR STD d_compact(unsigned a0) { TR("d_compact"); return DD_OK; }
static HR STD d_dup(unsigned a0,unsigned a1,unsigned a2) { TR("d_dup"); return E_NOTIMPL; }
static void fill_desc(struct surf *s, unsigned *d);
/* Only the primary and its back buffer are tracked; ENUMSURFACES flags are applied loosely. */
static HR STD d_enumsurf(unsigned a0,unsigned flags,unsigned a2,unsigned ctx,unsigned cb)
{
	typedef unsigned (STD *enumcb)(void *, unsigned *, void *);
	struct surf *s;
	unsigned d[27];
	TR("d_enumsurf");
	(void)a0; (void)a2;
	if (!cb || !(flags & 0x11))	/* ALL | DOESEXIST */
		return DD_OK;
	for (s = primary; s; s = s->back) {
		fill_desc(s, d);
		s->refs++;
		if (!((enumcb)cb)(s, d, (void *)ctx))
			break;
	}
	return DD_OK;
}
static HR STD d_monfreq(unsigned a0,unsigned *out) { TR("d_monfreq"); (void)a0; if (out) *out = 60; return DD_OK; }
static HR STD d_init(unsigned a0,unsigned a1) { TR("d_init"); return DD_OK; }
static HR STD d_restoremode(unsigned a0) { TR("d_restoremode"); return DD_OK; }
static HR STD d_waitvbl(unsigned a0,unsigned a1,unsigned a2) { TR("d_waitvbl"); return DD_OK; }

static int clip(struct surf *s, const int *r, int *x0, int *y0, int *x1, int *y1)
{
	*x0 = r ? r[0] : 0;
	*y0 = r ? r[1] : 0;
	*x1 = r ? r[2] : s->w;
	*y1 = r ? r[3] : s->h;
	return *x0 >= 0 && *y0 >= 0 && *x1 <= s->w && *y1 <= s->h && *x1 > *x0 && *y1 > *y0;
}

static HR do_blt(struct surf *d, const int *dr, struct surf *src, const int *sr, int usekey, int fill, unsigned fillc)
{
	int dx0, dy0, dx1, dy1, sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0, x, y, dw, dh, sw = 0, sh = 0;
	if (!clip(d, dr, &dx0, &dy0, &dx1, &dy1))
		return dr ? E_INVALIDARG : DD_OK;
	dw = dx1 - dx0;
	dh = dy1 - dy0;
	if (!fill) {
		if (!src || !clip(src, sr, &sx0, &sy0, &sx1, &sy1))
			return E_INVALIDARG;
		sw = sx1 - sx0;
		sh = sy1 - sy0;
	}
	for (int yy = 0; yy < dh; yy++) {
		/* same surface, destination below source: copy bottom-up */
		y = (src == d && dy0 > sy0) ? dh - 1 - yy : yy;
		unsigned char *dp = d->bits + (dy0 + y) * d->pitch + dx0;
		if (fill) {
			memset(dp, (int)fillc, (unsigned)dw);
			continue;
		}
		{
			int sy = sy0 + (sh == dh ? y : y * sh / dh);
			const unsigned char *sp = src->bits + sy * src->pitch + sx0;
			if (sw == dw && !(usekey && src->haskey)) {
				if (src == d && dp > sp && dp < sp + dw) {
					for (x = dw - 1; x >= 0; x--)
						dp[x] = sp[x];
				} else if (src == d && dp < sp && dp + dw > sp) {
					for (x = 0; x < dw; x++)
						dp[x] = sp[x];
				} else {
					memcpy(dp, sp, (unsigned)dw);
				}
				continue;
			}
			for (x = 0; x < dw; x++) {
				unsigned char c = sp[sw == dw ? x : x * sw / dw];
				if (usekey && src->haskey && c == (src->key & 0xFF))
					continue;
				dp[x] = c;
			}
		}
	}
	if (d == primary)
		present();
	return DD_OK;
}

/* split a blit per clip-list rect; source mapped proportionally */
static HR blt_clipped(struct surf *d, const int *dr, struct surf *src, const int *sr, int usekey, int fill, unsigned fillc)
{
	int dx0, dy0, dx1, dy1, sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0, dw, dh, sw = 0, sh = 0;
	struct clip *c = d->clip;
	unsigned i;
	if (!c || !c->nrects || !clip(d, dr, &dx0, &dy0, &dx1, &dy1) ||
	    (!fill && (!src || !clip(src, sr, &sx0, &sy0, &sx1, &sy1))))
		return do_blt(d, dr, src, sr, usekey, fill, fillc);
	dw = dx1 - dx0;
	dh = dy1 - dy0;
	sw = sx1 - sx0;
	sh = sy1 - sy0;
	for (i = 0; i < c->nrects; i++) {
		int *k = c->rects[i];
		int r[4], q[4];
		r[0] = k[0] > dx0 ? k[0] : dx0;
		r[1] = k[1] > dy0 ? k[1] : dy0;
		r[2] = k[2] < dx1 ? k[2] : dx1;
		r[3] = k[3] < dy1 ? k[3] : dy1;
		if (r[2] <= r[0] || r[3] <= r[1])
			continue;
		q[0] = sx0 + (r[0] - dx0) * sw / dw;
		q[1] = sy0 + (r[1] - dy0) * sh / dh;
		q[2] = sx0 + (r[2] - dx0) * sw / dw;
		q[3] = sy0 + (r[3] - dy0) * sh / dh;
		if (!fill && (q[2] <= q[0] || q[3] <= q[1]))
			continue;
		do_blt(d, r, src, q, usekey, fill, fillc);
	}
	return DD_OK;
}

static HR STD surf_blt(struct surf *d, const int *dr, struct surf *src, const int *sr, unsigned flags, const unsigned *fx)
{
	HR hr;
	TR("surf_blt");
	if (flags & BLT_COLORFILL)
		hr = blt_clipped(d, dr, 0, 0, 0, 1, fx ? fx[20] : 0);
	else
		hr = blt_clipped(d, dr, src, sr, (flags & BLT_KEYSRC) != 0, 0, 0);
	if (tr_on) {
		dos_puts(" flags ");
		put_hex(flags);
		dos_puts(" hr ");
		put_hex((unsigned)hr);
		dos_puts("\r\n");
	}
	return hr;
}
static HR STD surf_bltfast(struct surf *d, int x, int y, struct surf *src, const int *sr, unsigned flags)
{
	TR("surf_bltfast");
	int r[4], x0, y0, x1, y1;
	if (!src || !clip(src, sr, &x0, &y0, &x1, &y1))
		return E_INVALIDARG;
	r[0] = x; r[1] = y; r[2] = x + (x1 - x0); r[3] = y + (y1 - y0);
	return do_blt(d, r, src, sr, (flags & FAST_SRCKEY) != 0, 0, 0);
}
static HR STD surf_flip(struct surf *s, struct surf *tgt, unsigned flags)
{
	TR("surf_flip");
	struct surf *b = tgt ? tgt : s->back;
	(void)flags;
	if (!b)
		return E_INVALIDARG;
	if (s == primary) {
		unsigned y;
		for (y = 0; y < mode_h; y++)
			memcpy(s->bits + y * s->pitch, b->bits + y * b->pitch, mode_w);
		present();
	}
	return DD_OK;
}
static HR STD surf_getattached(struct surf *s, const unsigned *caps, struct surf **out)
{
	TR("surf_getattached");
	if (s->back && caps && (*caps & CAPS_BACKBUFFER)) {
		s->back->refs++;
		*out = s->back;
		return DD_OK;
	}
	*out = 0;
	return DDERR_NOTFOUND;
}
static HR STD surf_getcaps(struct surf *s, unsigned *caps) { TR("surf_getcaps"); *caps = (unsigned)s->caps; return DD_OK; }
static HR STD surf_getckey(struct surf *s, unsigned flags, unsigned *k)
{
	TR("surf_getckey");
	(void)flags;
	if (!s->haskey)
		return E_FAIL;
	k[0] = k[1] = s->key;
	return DD_OK;
}
static HR STD surf_getdc(struct surf *s, void **dc)
{
	TR("surf_getdc");
	if (s != primary)
		return E_NOTIMPL;
	*dc = gdi_get_screen_dc();
	return DD_OK;
}
static HR STD surf_getpal(struct surf *s, struct pal **p)
{
	TR("surf_getpal");
	if (!s->pal) {
		*p = 0;
		return (int)0x88760000 + 0x1EF; /* DDERR_NOPALETTEATTACHED */
	}
	s->pal->refs++;
	*p = s->pal;
	return DD_OK;
}
static HR STD surf_getpixfmt(struct surf *s, unsigned *pf)
{
	TR("surf_getpixfmt");
	(void)s;
	memset(pf, 0, 32);
	pf[0] = 32;
	pf[1] = 0x20;	/* DDPF_PALETTEINDEXED8 */
	pf[3] = 8;
	return DD_OK;
}
static void fill_desc(struct surf *s, unsigned *d)
{
	memset(d, 0, 108);
	d[0] = 108;
	d[1] = F_CAPS | F_HEIGHT | F_WIDTH | F_PITCH | F_PIXFMT;
	d[2] = (unsigned)s->h;
	d[3] = (unsigned)s->w;
	d[4] = (unsigned)s->pitch;
	d[18] = 32;
	d[19] = 0x20;
	d[21] = 8;
	d[26] = (unsigned)s->caps;
	if (s->locked) {
		d[1] |= F_LPSURF;
		d[9] = (unsigned)s->bits;
	}
}
static HR STD surf_getdesc(struct surf *s, unsigned *d) { TR("surf_getdesc"); fill_desc(s, d); return DD_OK; }
static HR STD surf_lock(struct surf *s, const int *r, unsigned *d, unsigned flags, void *ev)
{
	TR("surf_lock");
	if (tr_on) {
		dos_puts(" flags ");
		put_hex(flags);
		dos_puts(" r ");
		put_hex((unsigned)r);
		dos_puts("\r\n");
	}
	(void)ev;
	s->locked = 1;
	fill_desc(s, d);
	if (r)
		d[9] = (unsigned)(s->bits + r[1] * s->pitch + r[0]);
	return DD_OK;
}
static HR STD surf_unlock(struct surf *s, void *p)
{
	TR("surf_unlock");
	(void)p;
	s->locked = 0;
	if (s == primary)
		present();
	return DD_OK;
}
static HR STD surf_setckey(struct surf *s, unsigned flags, const unsigned *k)
{
	TR("surf_setckey");
	if (flags & CKEY_SRCBLT) {
		s->haskey = k != 0;
		s->key = k ? k[0] : 0;
	}
	return DD_OK;
}
static HR STD surf_getclipper(struct surf *s, struct clip **out)
{
	TR("surf_getclipper");
	if (!out)
		return E_INVALIDARG;
	if (!s->clip) {
		*out = 0;
		return DDERR_NOCLIPPERATTACHED_;
	}
	s->clip->refs++;
	*out = s->clip;
	return DD_OK;
}
static HR STD surf_setclipper(struct surf *s, struct clip *c)
{
	TR("surf_setclipper");
	if (c)
		c->refs++;
	if (s->clip)
		clip_release(s->clip);
	s->clip = c;
	return DD_OK;
}
static HR STD surf_setpal(struct surf *s, struct pal *p)
{
	TR("surf_setpal");
	if (p)
		p->refs++;
	if (s->pal)
		pal_release(s->pal);
	s->pal = p;
	if (p && s == primary)
		pal_apply(p);
	return DD_OK;
}
static HR STD surf_getdd(struct surf *s, void **out)
{
	TR("surf_getdd");
	s->dd->refs++;
	*out = s->dd;
	return DD_OK;
}
static const void *const surf_vt[40] = {
	surf_qi, surf_addref, surf_release,
	s_addatt, s_ovdirty,
	surf_blt, s_bltbatch, surf_bltfast,
	s_delatt, s_enumatt, s_enumov,
	surf_flip, surf_getattached,
	s_bltstatus, surf_getcaps, surf_getclipper,
	surf_getckey, surf_getdc, s_flipstatus, s_getovpos,
	surf_getpal, surf_getpixfmt, surf_getdesc,
	s_init, s_islost, surf_lock, s_relDC, s_restore, surf_setclipper,
	surf_setckey, s_setovpos, surf_setpal, surf_unlock,
	s_updov, s_updovd, s_updovz,
	surf_getdd, s_pagelock, s_pagelock, s_setdesc
};

/* ---- IDirectDraw ---- */
static HR STD dd_qi(struct dd *d, const void *iid, void **out)
{
	TR("dd_qi");
	if (guid_is(iid, 0x6C14DB80, 0xA733, 0x11CE, 0xA5)) {
		the_dd.refs++;
		*out = &the_dd;
		return DD_OK;
	}
	if (guid_is(iid, 0x3BBA0080, 0x2421, 0x11CF, 0xA3)) {
		the_d3d.vt = d3d_vt;
		the_d3d.refs++;
		*out = &the_d3d;
		return DD_OK;
	}
	if (guid_is(iid, 0xB3A6F3E0, 0x2B43, 0x11CF, 0xA2)) {
		the_dd2.refs++;
		*out = &the_dd2;
		return DD_OK;
	}
	(void)d;
	{
		extern unsigned crash_iid[4];
		const unsigned *g = iid;
		crash_iid[0] = g[0]; crash_iid[1] = g[1]; crash_iid[2] = g[2]; crash_iid[3] = g[3];
	}
	*out = 0;
	return E_NOINTERFACE;
}
static unsigned STD dd_addref(struct dd *d) { TR("dd_addref"); return (unsigned)++d->refs; }
static unsigned STD dd_release(struct dd *d)
{
	TR("dd_release");
	if (d->refs > 0)
		d->refs--;
	return (unsigned)d->refs;
}
static HR STD dd_createclipper(struct dd *d, unsigned f, void **c, void *u)
{
	TR("dd_createclipper");
	struct clip *k;
	(void)d; (void)f; (void)u;
	*c = 0;
	k = dalloc(sizeof *k);
	if (!k)
		return E_OUTOFMEM;
	k->vt = clip_vt;
	k->refs = 1;
	k->ninit = 1;
	*c = k;
	return DD_OK;
}
static HR STD dd_createpalette(struct dd *d, unsigned flags, const unsigned char *e, struct pal **out, void *u)
{
	TR("dd_createpalette");
	struct pal *p = dalloc(sizeof *p);
	unsigned i;
	(void)d; (void)u;
	if (!p)
		return E_OUTOFMEM;
	p->vt = pal_vt;
	p->refs = 1;
	if (e) {
		unsigned n = (flags & 0x08) ? 256 : (flags & 0x04) ? 16 : (flags & 0x02) ? 4 : 2; /* 8BIT/4BIT/2BIT/1BIT */
		if (flags & 0x20)
			n = 256;
		for (i = 0; i < n && i < 256; i++) {
			p->e[i][0] = e[i * 4];
			p->e[i][1] = e[i * 4 + 1];
			p->e[i][2] = e[i * 4 + 2];
		}
	}
	*out = p;
	return DD_OK;
}
static HR STD dd_createsurface(struct dd *d, const unsigned *desc, struct surf **out, void *u)
{
	TR("dd_createsurface");
	unsigned fl = desc[1], caps = desc[26];
	struct surf *s;
	(void)u;
	if (caps & CAPS_PRIMARY) {
		if (primary) {
			*out = 0;
			return E_FAIL;
		}
		s = surf_new(d, (int)mode_w, (int)mode_h, (int)caps);
		if (!s)
			return E_OUTOFMEM;
		if ((fl & F_BACKCNT) && desc[5] > 0) {
			s->back = surf_new(d, (int)mode_w, (int)mode_h, CAPS_BACKBUFFER | 0x40 /* OFFSCREENPLAIN-ish */);
			if (!s->back) {
				surf_release(s);
				return E_OUTOFMEM;
			}
			s->back->caps = CAPS_BACKBUFFER;
		}
		primary = s;
		*out = s;
		return DD_OK;
	}
	if (!(fl & F_WIDTH) || !(fl & F_HEIGHT) || (int)desc[3] <= 0 || (int)desc[2] <= 0 ||
	    (int)desc[3] > 4096 || (int)desc[2] > 4096)
		return E_INVALIDARG;
	s = surf_new(d, (int)desc[3], (int)desc[2], (int)caps);
	if (!s)
		return E_OUTOFMEM;
	*out = s;
	return DD_OK;
}
static HR STD dd_enummodes(struct dd *d, unsigned flags, const unsigned *want, void *ctx,
			   int (STD *cb)(unsigned *, void *))
{
	TR("dd_enummodes");
	unsigned desc[27];
	(void)d; (void)flags; (void)want;
	memset(desc, 0, sizeof desc);
	desc[0] = 108;
	desc[1] = F_HEIGHT | F_WIDTH | F_PITCH | F_PIXFMT;
	desc[2] = SCR_H;
	desc[3] = SCR_W;
	desc[4] = SCR_W;
	desc[18] = 32;
	desc[19] = 0x20;
	desc[21] = 8;
	cb(desc, ctx);
	return DD_OK;
}
static HR STD dd_flipgdi(struct dd *d) { TR("dd_flipgdi"); (void)d; return DD_OK; }
static HR STD dd_getcaps(struct dd *d, unsigned *drv, unsigned *hel)
{
	TR("dd_getcaps");
	unsigned *t[2], i;
	(void)d;
	t[0] = drv;
	t[1] = hel;
	for (i = 0; i < 2; i++) {
		unsigned n;
		if (!t[i])
			continue;
		n = t[i][0];
		if (n < 8 || n > 512)
			continue;
		memset(t[i], 0, n);
		t[i][0] = n;
		t[i][1] = 0x40 | 0x400 | 0x8000000 | 0x04000000;	/* BLT, COLORKEY, PALETTE, BLTCOLORFILL */
		if (n >= 68) {
			t[i][15] = 4 * 1024 * 1024;	/* dwVidMemTotal */
			t[i][16] = 4 * 1024 * 1024;	/* dwVidMemFree */
		}
	}
	return DD_OK;
}
static HR STD dd_getdispmode(struct dd *d, unsigned *desc)
{
	TR("dd_getdispmode");
	(void)d;
	memset(desc, 0, 108);
	desc[0] = 108;
	desc[1] = F_HEIGHT | F_WIDTH | F_PITCH | F_PIXFMT;
	desc[2] = SCR_H;
	desc[3] = SCR_W;
	desc[4] = SCR_W;
	desc[18] = 32;
	desc[19] = 0x20;
	desc[21] = 8;
	return DD_OK;
}
static HR STD dd_getfourcc(struct dd *d, unsigned *n, unsigned *codes)
{
	TR("dd_getfourcc");
	(void)d; (void)codes;
	*n = 0;
	return DD_OK;
}
static HR STD dd_getgdisurface(struct dd *d, struct surf **out)
{
	TR("dd_getgdisurface");
	(void)d;
	if (!primary) {
		*out = 0;
		return DDERR_NOTFOUND;
	}
	primary->refs++;
	*out = primary;
	return DD_OK;
}
static HR STD dd_getscanline(struct dd *d, unsigned *l) { TR("dd_getscanline"); (void)d; *l = 0; return DD_OK; }
static HR STD dd_getvbl(struct dd *d, int *b) { TR("dd_getvbl"); (void)d; *b = 1; return DD_OK; }
static HR STD dd_setcoop(struct dd *d, void *hwnd, unsigned flags)
{
	TR("dd_setcoop");
	(void)hwnd;
	d->coop = (int)flags;
	return DD_OK;
}
static HR STD dd_setdispmode(struct dd *d, unsigned w, unsigned h, unsigned bpp)
{
	TR("dd_setdispmode");
	if (tr_on) {
		dos_puts(" mode ");
		put_hex(w);
		dos_puts("x");
		put_hex(h);
		dos_puts("x");
		put_hex(bpp);
		dos_puts("\r\n");
	}
	if (!((w == SCR_W && h == SCR_H) || (w == SCR_W / 2 && h == SCR_H / 2)) || bpp != 8)
		return (int)0x88760000 + 0x1B8;	/* DDERR_INVALIDMODE */
	mode_w = w;
	mode_h = h;
	vbe_scale(w == SCR_W ? 1 : 2);
	d->set = 1;
	vbe_present_init();
	return DD_OK;
}
static HR STD dd2_setdispmode(struct dd *d, unsigned w, unsigned h, unsigned bpp, unsigned rate, unsigned flags)
{
	TR("dd2_setdispmode");
	(void)rate; (void)flags;
	return dd_setdispmode(d, w, h, bpp);
}
static HR STD dd_getmem(struct dd *d, const unsigned *caps, unsigned *total, unsigned *freem)
{
	TR("dd_getmem");
	(void)d; (void)caps;
	*total = *freem = 4 * 1024 * 1024;
	return DD_OK;
}


/* ---- IDirect3D (v1): no 3D devices, so a program enumerating them finds none ---- */
static HR STD d3d_qi(struct dd *d, const void *iid, void **out)
{
	TR("d3d_qi");
	return dd_qi(d, iid, out);
}
static unsigned STD d3d_addref(struct dd *d) { TR("d3d_addref"); return ++d->refs; }
static unsigned STD d3d_release(struct dd *d) { TR("d3d_release"); return d->refs > 0 ? --d->refs : 0; }
static HR STD d3d_init(struct dd *d, const void *iid) { TR("d3d_init"); (void)d; (void)iid; return DD_OK; }
static HR STD d3d_enumdev(struct dd *d, void *cbp, void *ctx)
{
	/* One software "RGB emulation" device: all-zero hardware description,
	 * a minimal HEL description. */
	static const unsigned char rgb_guid[16] = { 0x60, 0x5C, 0x66, 0xA4, 0x73, 0x26, 0xCF, 0x11,
		0xA3, 0x1A, 0x00, 0xAA, 0x00, 0xB9, 0x33, 0x56 };
	static unsigned hw[63], hel[63];
	int (STD *cb)(const void *, char *, char *, void *, void *, void *) = cbp;
	TR("d3d_enumdev");
	(void)d;
	hw[0] = hel[0] = 252;
	hel[1] = 0x1 | 0x2 | 0x4;	/* COLORMODEL | DEVICECAPS | TRANSFORMCAPS */
	hel[2] = 2;			/* D3DCOLOR_RGB */
	hel[3] = 0x2 | 0x4 | 0x80;	/* DRAWPRIMTLVERTEX-ish caps */
	if (cb)
		cb(rgb_guid, "Cork RGB Emulation", "RGB Emulation", hw, hel, ctx);
	return DD_OK;
}
static HR STD d3d_create(struct dd *d, void **out, void *outer)
{
	TR("d3d_create");
	(void)d; (void)outer;
	if (out)
		*out = 0;
	return E_NOTIMPL;
}
static HR STD d3d_finddev(struct dd *d, void *sel, void *res)
{
	TR("d3d_finddev");
	(void)d; (void)sel; (void)res;
	return DDERR_NOTFOUND;
}
static const void *const d3d_vt[9] = {
	d3d_qi, d3d_addref, d3d_release, d3d_init, d3d_enumdev,
	d3d_create, d3d_create, d3d_create, d3d_finddev
};

static const void *const dd_vt[23] = {
	dd_qi, dd_addref, dd_release, d_compact, dd_createclipper, dd_createpalette,
	dd_createsurface, d_dup, dd_enummodes, d_enumsurf,
	dd_flipgdi, dd_getcaps, dd_getdispmode, dd_getfourcc, dd_getgdisurface,
	d_monfreq, dd_getscanline, dd_getvbl, d_init,
	d_restoremode, dd_setcoop, dd_setdispmode, d_waitvbl
};
static const void *const dd2_vt[24] = {
	dd_qi, dd_addref, dd_release, d_compact, dd_createclipper, dd_createpalette,
	dd_createsurface, d_dup, dd_enummodes, d_enumsurf,
	dd_flipgdi, dd_getcaps, dd_getdispmode, dd_getfourcc, dd_getgdisurface,
	d_monfreq, dd_getscanline, dd_getvbl, d_init,
	d_restoremode, dd_setcoop, dd2_setdispmode, d_waitvbl,
	dd_getmem
};

/* ---- exports ---- */
STD HR DirectDrawCreate(const void *guid, struct dd **out, void *outer)
{
	(void)guid; (void)outer;
	if (!out)
		return E_INVALIDARG;
	the_dd.vt = dd_vt;
	the_dd2.vt = dd2_vt;
	the_dd.refs++;
	*out = &the_dd;
	return DD_OK;
}

STD HR DirectDrawCreateClipper(unsigned flags, void **out, void *outer)
{
	return dd_createclipper(&the_dd, flags, out, outer);
}

STD HR DirectDrawEnumerateA(int (STD *cb)(void *, const char *, const char *, void *), void *ctx)
{
	if (cb)
		cb(0, "display", "display", ctx);
	return DD_OK;
}

#define E(n) { #n, (void *)n }
const struct k32_entry ddraw_table[] = {
	E(DirectDrawCreate), E(DirectDrawCreateClipper), E(DirectDrawEnumerateA), { 0, 0 }
};
