/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Built-in DSOUND.dll: IDirectSound and IDirectSoundBuffer (DirectX 5/6
 * layout). Secondary buffers are mixed by winmm.c into the SB16 ring at
 * 22050 Hz (ds_mix); the primary buffer only records its format. Windows 98
 * signatures; all methods are stdcall. */
#include "k32.h"
#include "util.h"
#include "dos.h"
#include "trace.h"
#include "dsound.h"
#include "dsmix.h"

#define STD __attribute__((stdcall))
typedef long HR;

enum {
	DS_OK = 0, E_NOINTERFACE = (int)0x80004002, E_NOTIMPL = (int)0x80004001,
	E_INVALIDARG = (int)0x80070057, E_OUTOFMEM = (int)0x8007000E,
	DSBCAPS_PRIMARY = 1, DSBCAPS_CTRLFREQ = 0x20, DSBCAPS_CTRLPAN = 0x40,
	DSBCAPS_CTRLVOL = 0x80,
	DSBPLAY_LOOPING = 1,
	DSBSTATUS_PLAYING = 1, DSBSTATUS_LOOPING = 4,
	DSBLOCK_FROMWRITECURSOR = 1, DSBLOCK_ENTIREBUFFER = 2,
	MAX_BUF = 512, WRITE_AHEAD = 2048
};

struct buf {
	const void *const *vt;
	int refs, primary, vol, pan, caps;
	unsigned rate0, align;
	struct buf *orig;		/* duplicates share the original's data */
	unsigned short fmt[9];		/* WAVEFORMATEX as given (18 bytes) */
	struct dsmix_src src;
};
struct ds { const void *const *vt; int refs; };

static const void *const ds_vt[], *const buf_vt[];
static struct ds the_ds;
static struct buf prim;
static struct buf *volatile bufs[MAX_BUF];
static volatile int mixing;

#define TR(n) do { if (trace_on) { dos_puts("ds " n "\r\n"); } } while (0)

static void *dalloc(unsigned n) { return HeapAlloc(0, 8, n); }
static void dfree(void *p) { HeapFree(0, 0, p); }

static int guid_is(const unsigned char *g, unsigned d1, unsigned short d2, unsigned short d3, unsigned char b0)
{
	return g && *(const unsigned *)g == d1 && *(const unsigned short *)(g + 4) == d2 &&
	       *(const unsigned short *)(g + 6) == d3 && g[8] == b0;
}

/* ---- mixer interface (called from winmm.c's mixer thread) ---- */
int ds_mix(int *acc, int frames, unsigned out_rate)
{
	int i, any = 0;
	mixing = 1;
	for (i = 0; i < MAX_BUF; i++) {
		struct buf *b = bufs[i];
		if (b && b->src.playing) {
			dsmix_add(&b->src, acc, frames, out_rate);
			any = 1;
		}
	}
	mixing = 0;
	return any;
}

int ds_active(void)
{
	int i;
	for (i = 0; i < MAX_BUF; i++)
		if (bufs[i] && bufs[i]->src.playing)
			return 1;
	return 0;
}

static void set_gains(struct buf *b)
{
	int l = b->vol, r = b->vol;
	if (b->pan > 0)
		l -= b->pan;
	else if (b->pan < 0)
		r += b->pan;
	b->src.gain_l = dsmix_gain(l);
	b->src.gain_r = dsmix_gain(r);
}

/* ---- IDirectSoundBuffer ---- */
static HR STD buf_qi(struct buf *b, const unsigned char *iid, void **out)
{
	if (guid_is(iid, 0x279AFA85, 0x4981, 0x11CE, 0xA5) || guid_is(iid, 0, 0, 0, 0xC0)) {
		b->refs++;
		*out = b;
		return DS_OK;
	}
	*out = 0;
	return E_NOINTERFACE;
}

static unsigned STD buf_addref(struct buf *b) { return ++b->refs; }

static unsigned STD buf_release(struct buf *b)
{
	int i;
	if (--b->refs > 0)
		return b->refs;
	if (b == &prim) {
		b->refs = 0;
		return 0;
	}
	b->src.playing = 0;
	for (i = 0; i < MAX_BUF; i++)
		if (bufs[i] == b)
			bufs[i] = 0;
	while (mixing)		/* the mixer thread may still hold the pointer */
		;
	if (b->orig)
		buf_release(b->orig);
	else
		dfree(b->src.data);
	dfree(b);
	return 0;
}

static HR STD buf_getcaps(struct buf *b, unsigned *caps)
{
	if (!caps || caps[0] < 20)
		return E_INVALIDARG;
	caps[1] = b->caps;
	caps[2] = b->src.size;
	caps[3] = 0;
	caps[4] = 0;
	return DS_OK;
}

static HR STD buf_getpos(struct buf *b, unsigned *play, unsigned *write)
{
	if (play)
		*play = b->src.pos;
	if (write && !b->src.playing) {
		/* A stopped buffer has no lead: write cursor = play cursor (as on Win98). */
		*write = b->src.pos;
	} else if (write) {
		unsigned w = b->src.size ? (b->src.pos + WRITE_AHEAD) % b->src.size : 0;
		*write = w - w % b->align;
	}
	return DS_OK;
}

static HR STD buf_getformat(struct buf *b, void *wfx, unsigned size, unsigned *written)
{
	unsigned n = size < 18 ? size : 18;
	if (wfx)
		memcpy(wfx, b->fmt, n);
	if (written)
		*written = n;
	return DS_OK;
}

static HR STD buf_getvol(struct buf *b, int *v) { *v = b->vol; return DS_OK; }
static HR STD buf_getpan(struct buf *b, int *v) { *v = b->pan; return DS_OK; }
static HR STD buf_getfreq(struct buf *b, unsigned *v) { *v = b->src.rate; return DS_OK; }

static HR STD buf_getstatus(struct buf *b, unsigned *st)
{
	*st = b->src.playing ? DSBSTATUS_PLAYING | (b->src.looping ? DSBSTATUS_LOOPING : 0) : 0;
	return DS_OK;
}

static HR STD buf_init(struct buf *b, void *ds, void *desc) { (void)b; (void)ds; (void)desc; return DS_OK; }

static HR STD buf_lock(struct buf *b, unsigned off, unsigned n, void **p1, unsigned *n1,
		       void **p2, unsigned *n2, unsigned flags)
{
	unsigned size = b->src.size;
	if (b->primary || !p1 || !n1)
		return E_INVALIDARG;
	if (flags & DSBLOCK_ENTIREBUFFER) {
		off = 0;
		n = size;
	} else if (flags & DSBLOCK_FROMWRITECURSOR) {
		unsigned w;
		buf_getpos(b, 0, &w);
		off = w;
	}
	if (off >= size || n > size)
		return E_INVALIDARG;
	if (off + n > size) {
		*p1 = b->src.data + off;
		*n1 = size - off;
		if (p2) *p2 = b->src.data;
		if (n2) *n2 = n - *n1;
	} else {
		*p1 = b->src.data + off;
		*n1 = n;
		if (p2) *p2 = 0;
		if (n2) *n2 = 0;
	}
	return DS_OK;
}

static HR STD buf_play(struct buf *b, unsigned res, unsigned prio, unsigned flags)
{
	(void)res; (void)prio;
	if (b->primary)
		return DS_OK;
	b->src.looping = flags & DSBPLAY_LOOPING;
	b->src.playing = 1;
	wave_kick();
	return DS_OK;
}

static HR STD buf_setpos(struct buf *b, unsigned pos)
{
	if (pos >= b->src.size)
		return E_INVALIDARG;
	b->src.pos = pos - pos % b->align;
	b->src.fp = 0;
	return DS_OK;
}

static HR STD buf_setformat(struct buf *b, const unsigned short *wfx)
{
	if (!wfx)
		return E_INVALIDARG;
	memcpy(b->fmt, wfx, 16);
	return DS_OK;
}

static HR STD buf_setvol(struct buf *b, int v)
{
	if (v > 0 || v < -10000)
		return E_INVALIDARG;
	b->vol = v;
	set_gains(b);
	return DS_OK;
}

static HR STD buf_setpan(struct buf *b, int v)
{
	if (v > 10000 || v < -10000)
		return E_INVALIDARG;
	b->pan = v;
	set_gains(b);
	return DS_OK;
}

static HR STD buf_setfreq(struct buf *b, unsigned f)
{
	if (f == 0)
		f = b->rate0;
	if (f < 100 || f > 100000)
		return E_INVALIDARG;
	b->src.rate = f;
	return DS_OK;
}

static HR STD buf_stop(struct buf *b) { b->src.playing = 0; return DS_OK; }
static HR STD buf_unlock(struct buf *b, void *p1, unsigned n1, void *p2, unsigned n2)
{
	(void)b; (void)p1; (void)n1; (void)p2; (void)n2;
	return DS_OK;
}
static HR STD buf_restore(struct buf *b) { (void)b; return DS_OK; }

static const void *const buf_vt[21] = {
	buf_qi, buf_addref, buf_release, buf_getcaps, buf_getpos, buf_getformat,
	buf_getvol, buf_getpan, buf_getfreq, buf_getstatus, buf_init, buf_lock,
	buf_play, buf_setpos, buf_setformat, buf_setvol, buf_setpan, buf_setfreq,
	buf_stop, buf_unlock, buf_restore
};

/* ---- IDirectSound ---- */
static HR STD ds_qi(struct ds *d, const unsigned char *iid, void **out)
{
	if (guid_is(iid, 0x279AFA83, 0x4981, 0x11CE, 0xA5) || guid_is(iid, 0, 0, 0, 0xC0)) {
		d->refs++;
		*out = d;
		return DS_OK;
	}
	*out = 0;
	return E_NOINTERFACE;
}

static unsigned STD ds_addref(struct ds *d) { return ++d->refs; }
static unsigned STD ds_release(struct ds *d) { return d->refs > 0 ? --d->refs : 0; }

static int add_buf(struct buf *b)
{
	int i;
	for (i = 0; i < MAX_BUF; i++)
		if (!bufs[i]) {
			bufs[i] = b;
			return 1;
		}
	return 0;
}

static HR STD ds_createbuf(struct ds *d, const unsigned *desc, struct buf **out, void *outer)
{
	struct buf *b;
	const unsigned short *wfx;
	(void)d; (void)outer;
	if (!desc || !out || desc[0] < 20)
		return E_INVALIDARG;
	*out = 0;
	if (desc[1] & DSBCAPS_PRIMARY) {
		prim.vt = buf_vt;
		prim.primary = 1;
		prim.caps = desc[1];
		prim.align = 4;
		prim.refs++;
		*out = &prim;
		return DS_OK;
	}
	wfx = (const unsigned short *)(unsigned long)desc[4];
	if (!wfx || wfx[0] != 1 || (wfx[1] != 1 && wfx[1] != 2) ||
	    (wfx[7] != 8 && wfx[7] != 16) || !desc[2])
		return E_INVALIDARG;
	b = dalloc(sizeof *b);
	if (!b)
		return E_OUTOFMEM;
	b->src.data = dalloc(desc[2]);
	if (!b->src.data || !add_buf(b)) {
		if (b->src.data)
			dfree(b->src.data);
		dfree(b);
		return E_OUTOFMEM;
	}
	b->vt = buf_vt;
	b->refs = 1;
	b->caps = desc[1];
	memcpy(b->fmt, wfx, 16);
	b->src.ch = wfx[1];
	b->src.bits = wfx[7];
	b->src.rate = b->rate0 = *(const unsigned *)(wfx + 2);
	b->align = b->src.ch * (b->src.bits / 8);
	b->src.size = desc[2] - desc[2] % b->align;
	if (b->src.bits == 8)
		memset(b->src.data, 0x80, desc[2]);
	set_gains(b);
	*out = b;
	if (trace_on) {
		dos_puts("ds CreateSoundBuffer bytes ");
		put_hex(desc[2]);
		dos_puts(" rate ");
		put_hex(b->src.rate);
		dos_puts("\r\n");
	}
	return DS_OK;
}

static HR STD ds_getcaps(struct ds *d, unsigned *caps)
{
	unsigned n, i;
	(void)d;
	if (!caps || caps[0] < 8)
		return E_INVALIDARG;
	n = caps[0] / 4;
	for (i = 1; i < n; i++)
		caps[i] = 0;
	caps[1] = 0xF1F;	/* primary mono/stereo/8/16, continuous rate, same for secondary */
	if (n > 3) {
		caps[2] = 100;
		caps[3] = 100000;
	}
	if (n > 4)
		caps[4] = 1;
	return DS_OK;
}

static HR STD ds_dupbuf(struct ds *d, struct buf *src, struct buf **out)
{
	struct buf *b;
	(void)d;
	if (!src || !out || src->primary)
		return E_INVALIDARG;
	b = dalloc(sizeof *b);
	if (!b)
		return E_OUTOFMEM;
	memcpy(b, src, sizeof *b);
	b->refs = 1;
	b->orig = src->orig ? src->orig : src;
	b->orig->refs++;
	b->src.pos = 0;
	b->src.fp = 0;
	b->src.playing = 0;
	if (!add_buf(b)) {
		buf_release(b->orig);
		dfree(b);
		return E_OUTOFMEM;
	}
	*out = b;
	return DS_OK;
}

static HR STD ds_setcoop(struct ds *d, void *hwnd, unsigned level) { (void)d; (void)hwnd; (void)level; return DS_OK; }
static HR STD ds_compact(struct ds *d) { (void)d; return DS_OK; }
static HR STD ds_getspk(struct ds *d, unsigned *cfg) { (void)d; if (cfg) *cfg = 2; return DS_OK; }
static HR STD ds_setspk(struct ds *d, unsigned cfg) { (void)d; (void)cfg; return DS_OK; }
static HR STD ds_init(struct ds *d, const void *guid) { (void)d; (void)guid; return DS_OK; }

static const void *const ds_vt[11] = {
	ds_qi, ds_addref, ds_release, ds_createbuf, ds_getcaps, ds_dupbuf,
	ds_setcoop, ds_compact, ds_getspk, ds_setspk, ds_init
};

/* ---- exports ---- */
STD HR DirectSoundCreate(const void *guid, struct ds **out, void *outer)
{
	(void)guid; (void)outer;
	if (!out)
		return E_INVALIDARG;
	the_ds.vt = ds_vt;
	the_ds.refs++;
	*out = &the_ds;
	TR("DirectSoundCreate");
	return DS_OK;
}

typedef int (STD *enum_cb)(void *guid, const char *desc, const char *mod, void *ctx);

STD HR DirectSoundEnumerateA(enum_cb cb, void *ctx)
{
	if (!cb)
		return E_INVALIDARG;
	cb(0, "Primary Sound Driver", "", ctx);
	return DS_OK;
}

#define E(n) { #n, (void *)n }
const struct k32_entry dsound_table[] = {
	E(DirectSoundCreate), E(DirectSoundEnumerateA), { 0, 0 }
};
