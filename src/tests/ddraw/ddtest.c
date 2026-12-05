/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DDTEST.EXE: exercises IDirectDrawClipper and clipped IDirectDrawSurface::Blt.
 * Prints "DD <group> OK|FAIL" and "DD ALL OK" at the end. */
typedef void *HANDLE;
typedef long HRESULT;
#define API(t) __declspec(dllimport) t __stdcall
API(HANDLE) GetStdHandle(unsigned long);
API(int) WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
API(void) ExitProcess(unsigned);

/* Vtables by slot, from the DirectX 3 headers. */
typedef struct DD DD;
typedef struct Surf Surf;
typedef struct Clip Clip;
struct DDVt {
	void *qi, *addref;
	unsigned long (__stdcall *release)(DD *);
	void *compact;
	HRESULT (__stdcall *createclipper)(DD *, unsigned, Clip **, void *);
	void *createpalette;
	HRESULT (__stdcall *createsurface)(DD *, const unsigned *, Surf **, void *);
};
struct DD { const struct DDVt *vt; };
struct SurfVt {
	void *qi, *addref;
	unsigned long (__stdcall *release)(Surf *);
	void *addattached, *addoverlaydirty;
	HRESULT (__stdcall *blt)(Surf *, const int *, Surf *, const int *, unsigned, const unsigned *);
	void *bltbatch;
	HRESULT (__stdcall *bltfast)(Surf *, int, int, Surf *, const int *, unsigned);
	void *delattached, *enumattached, *enumoverlay, *flip, *getattached, *getbltstatus, *getcaps;
	HRESULT (__stdcall *getclipper)(Surf *, Clip **);
	void *getckey, *getdc, *getflipstatus, *getoverlaypos, *getpalette, *getpixfmt, *getdesc, *init, *islost;
	HRESULT (__stdcall *lock)(Surf *, const int *, unsigned *, unsigned, void *);
	void *releasedc, *restore;
	HRESULT (__stdcall *setclipper)(Surf *, Clip *);
	void *setckey, *setoverlaypos, *setpalette;
	HRESULT (__stdcall *unlock)(Surf *, void *);
};
struct Surf { const struct SurfVt *vt; };
struct ClipVt {
	void *qi, *addref;
	unsigned long (__stdcall *release)(Clip *);
	HRESULT (__stdcall *getcliplist)(Clip *, const int *, unsigned char *, unsigned *);
	HRESULT (__stdcall *gethwnd)(Clip *, void **);
	void *init;
	void *ischanged;
	HRESULT (__stdcall *setcliplist)(Clip *, const unsigned char *, unsigned);
	HRESULT (__stdcall *sethwnd)(Clip *, unsigned, void *);
};
struct Clip { const struct ClipVt *vt; };

API(HRESULT) DirectDrawCreate(const void *, DD **, void *);
API(HRESULT) DirectDrawCreateClipper(unsigned, Clip **, void *);

#define DD_OK 0
#define E_INVALIDARG ((HRESULT)0x80070057)
#define DDERR_NOCLIPLIST ((HRESULT)0x887600CD)
#define DDERR_NOCLIPPERATTACHED ((HRESULT)0x88760238)
#define DDERR_REGIONTOOSMALL ((HRESULT)0x887607D0)
#define W 64
#define H 64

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
	out("DD ");
	out(name);
	out(ok ? " OK\r\n" : " FAIL\r\n");
	if (!ok)
		failed = 1;
}

static DD *dd;

static Surf *mksurf(void)
{
	unsigned d[27] = { 108, 2 | 4 };	/* DDSD_HEIGHT | DDSD_WIDTH */
	Surf *s = 0;
	d[2] = H;
	d[3] = W;
	d[26] = 0x40;	/* DDSCAPS_OFFSCREENPLAIN */
	if (dd->vt->createsurface(dd, d, &s, 0) != DD_OK)
		return 0;
	return s;
}

/* Pointer to the 8bpp pixels and pitch via Lock. */
static unsigned char *bits(Surf *s, unsigned *pitch)
{
	unsigned d[27] = { 108 };
	if (s->vt->lock(s, 0, d, 0, 0) != DD_OK)
		return 0;
	s->vt->unlock(s, 0);
	*pitch = d[4];
	return (unsigned char *)d[9];
}

static int fill(Surf *s, unsigned color)
{
	unsigned fx[25] = { 100 };
	fx[20] = color;
	return s->vt->blt(s, 0, 0, 0, 0x400, fx) == DD_OK;
}

/* Count pixels equal to v inside rect (l,t,r,b); -1 on error. */
static int count(Surf *s, int l, int t, int r, int b, int v)
{
	unsigned pitch;
	unsigned char *p = bits(s, &pitch);
	int x, y, n = 0;
	if (!p)
		return -1;
	for (y = t; y < b; y++)
		for (x = l; x < r; x++)
			n += p[y * pitch + x] == v;
	return n;
}

/* RGNDATA: header (size 32, type 1, count, buffer size, bounds), then rects. */
static unsigned rgn[8 + 4 * 3];
static void mkrgn(int n, const int (*rc)[4])
{
	int i, j;
	rgn[0] = 32; rgn[1] = 1; rgn[2] = n; rgn[3] = n * 16;
	rgn[4] = 0; rgn[5] = 0; rgn[6] = W; rgn[7] = H;
	for (i = 0; i < n; i++)
		for (j = 0; j < 4; j++)
			rgn[8 + i * 4 + j] = (unsigned)rc[i][j];
}

static const int rects[2][4] = { { 10, 10, 20, 20 }, { 30, 30, 40, 50 } };	/* 100 + 200 px */
static Surf *dst, *src;
static Clip *clip;

static int t_setup(void)
{
	if (DirectDrawCreate(0, &dd, 0) != DD_OK || !dd)
		return 0;
	dst = mksurf();
	src = mksurf();
	if (!dst || !src || !fill(dst, 1) || !fill(src, 7))
		return 0;
	return count(dst, 0, 0, W, H, 1) == W * H && count(src, 0, 0, W, H, 7) == W * H;
}

static int t_clipper(void)
{
	Clip *c2 = 0, *got = 0;
	void *hw = (void *)1;
	unsigned sz = 0, big[64];
	unsigned char buf[32 + 16];
	int i;
	if (dst->vt->getclipper(dst, &got) != DDERR_NOCLIPPERATTACHED)
		return 0;
	if (dd->vt->createclipper(dd, 0, &clip, 0) != DD_OK || !clip)
		return 0;
	if (DirectDrawCreateClipper(0, &c2, 0) != DD_OK || !c2 || c2 == clip)
		return 0;
	c2->vt->release(c2);
	/* no list yet */
	if (clip->vt->getcliplist(clip, 0, 0, &sz) != DDERR_NOCLIPLIST)
		return 0;
	if (clip->vt->getcliplist(clip, 0, 0, 0) == DD_OK)
		return 0;
	mkrgn(2, rects);
	if (clip->vt->setcliplist(clip, (unsigned char *)rgn, 0) != DD_OK)
		return 0;
	/* size query, too-small buffer, full round trip */
	if (clip->vt->getcliplist(clip, 0, 0, &sz) != DD_OK || sz != 32 + 2 * 16)
		return 0;
	sz = 32 + 16;
	if (clip->vt->getcliplist(clip, 0, buf, &sz) != DDERR_REGIONTOOSMALL || sz != 32 + 2 * 16)
		return 0;
	for (i = 0; i < 64; i++)
		big[i] = 0xDEAD;
	sz = sizeof big;
	if (clip->vt->getcliplist(clip, 0, (unsigned char *)big, &sz) != DD_OK || sz != 64)
		return 0;
	if (big[0] != 32 || big[1] != 1 || big[2] != 2 || big[3] != 32)
		return 0;
	if ((int)big[4] != 10 || (int)big[5] != 10 || (int)big[6] != 40 || (int)big[7] != 50)
		return 0;
	for (i = 0; i < 8; i++)
		if ((int)big[8 + i] != rects[i / 4][i % 4])
			return 0;
	/* too many rectangles */
	rgn[2] = 65;
	if (clip->vt->setcliplist(clip, (unsigned char *)rgn, 0) != E_INVALIDARG)
		return 0;
	rgn[2] = 2;
	sz = sizeof big;
	if (clip->vt->getcliplist(clip, 0, (unsigned char *)big, &sz) != DD_OK || big[2] != 2)
		return 0;
	/* SetHWnd stores only */
	if (clip->vt->sethwnd(clip, 0, (void *)0x1234) != DD_OK ||
	    clip->vt->gethwnd(clip, &hw) != DD_OK || hw != (void *)0x1234)
		return 0;
	/* a NULL list clears it */
	if (clip->vt->setcliplist(clip, 0, 0) != DD_OK ||
	    clip->vt->getcliplist(clip, 0, 0, &sz) != DDERR_NOCLIPLIST)
		return 0;
	mkrgn(2, rects);
	return clip->vt->setcliplist(clip, (unsigned char *)rgn, 0) == DD_OK;
}

static int t_attach(void)
{
	Clip *got = 0;
	if (dst->vt->setclipper(dst, clip) != DD_OK)
		return 0;
	if (dst->vt->getclipper(dst, &got) != DD_OK || got != clip)
		return 0;
	got->vt->release(got);
	return 1;
}

static int t_fill(void)
{
	/* whole-surface fill: only the clip rects change */
	if (!fill(dst, 5))
		return 0;
	if (count(dst, 10, 10, 20, 20, 5) != 100 || count(dst, 30, 30, 40, 50, 5) != 200)
		return 0;
	return count(dst, 0, 0, W, H, 1) == W * H - 300;
}

static int t_blt(void)
{
	int part[4] = { 15, 15, 35, 35 };	/* touches both rects: 5x5 + 5x5 */
	if (!fill(dst, 1))
		return 0;
	/* clipped to a destination rectangle that overlaps both clip rects */
	if (dst->vt->blt(dst, part, src, 0, 0, 0) != DD_OK)
		return 0;
	if (count(dst, 15, 15, 20, 20, 7) != 25 || count(dst, 30, 30, 35, 35, 7) != 25)
		return 0;
	if (count(dst, 0, 0, W, H, 7) != 50)
		return 0;
	/* full surface blit */
	if (!fill(dst, 1) || dst->vt->blt(dst, 0, src, 0, 0, 0) != DD_OK)
		return 0;
	if (count(dst, 0, 0, W, H, 7) != 300 || count(dst, 10, 10, 20, 20, 7) != 100)
		return 0;
	/* BltFast ignores the clip list */
	if (!fill(dst, 1) || dst->vt->bltfast(dst, 0, 0, src, 0, 0) != DD_OK)
		return 0;
	return count(dst, 0, 0, W, H, 7) == W * H;
}

static int t_detach(void)
{
	Clip *got = 0;
	if (dst->vt->setclipper(dst, 0) != DD_OK ||
	    dst->vt->getclipper(dst, &got) != DDERR_NOCLIPPERATTACHED)
		return 0;
	if (!fill(dst, 3))
		return 0;
	if (count(dst, 0, 0, W, H, 3) != W * H)
		return 0;
	clip->vt->release(clip);
	src->vt->release(src);
	dst->vt->release(dst);
	return 1;
}

void __stdcall start(void)
{
	report("setup", t_setup());
	if (dd) {
		report("clipper", t_clipper());
		report("attach", t_attach());
		report("fill", t_fill());
		report("blt", t_blt());
		report("detach", t_detach());
	}
	if (!failed)
		out("DD ALL OK\r\n");
	ExitProcess(failed);
}
