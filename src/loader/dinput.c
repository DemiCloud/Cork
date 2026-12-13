/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Built-in DINPUT.dll: IDirectInputA plus keyboard and mouse devices
 * (DirectX 5 layout). Device state comes from input.c's DIK table and
 * accumulated mouse delta. Other devices (joysticks) fail to create.
 * Buffered data is always empty. All methods are stdcall. */
#include "k32.h"
#include "input.h"
#include "trace.h"
#include "dos.h"
#include "util.h"

#define STD __attribute__((stdcall))
typedef long HR;

enum { DI_OK = 0, E_FAIL_ = (int)0x80004005, E_NOIF = (int)0x80004002,
       E_INVALIDARG_ = (int)0x80070057, DIERR_DEVNOTREG = (int)0x80040154 };

struct di { const void *const *vt; int refs; };
struct dev { const void *const *vt; int refs, kind; };	/* kind 1 kbd, 2 mouse */

static const void *const di_vt[], *const dev_vt[];
static struct di the_di;
static struct dev devs[2];

static int g_is(const unsigned char *g, unsigned d1)
{
	return g && *(const unsigned *)g == d1 && *(const unsigned short *)(g + 4) == 0xd5a0 &&
	       *(const unsigned short *)(g + 6) == 0x11cf;
}

static HR di_qi(struct di *t, const void *iid, void **o)
{
	(void)iid; t->refs++; *o = t; return DI_OK;
}
static unsigned di_addref(struct di *t) { return (unsigned)++t->refs; }
static unsigned di_release(struct di *t) { return (unsigned)(t->refs > 0 ? --t->refs : 0); }
static HR di_create(struct di *t, const unsigned char *g, struct dev **o, void *outer)
{
	int k;
	(void)t; (void)outer;
	if (!o) return E_INVALIDARG_;
	*o = 0;
	if (g_is(g, 0x6f1d2b60)) k = 2;		/* GUID_SysMouse */
	else if (g_is(g, 0x6f1d2b61)) k = 1;	/* GUID_SysKeyboard */
	else return DIERR_DEVNOTREG;
	devs[k - 1].vt = dev_vt;
	devs[k - 1].kind = k;
	devs[k - 1].refs++;
	if (k == 1) input_kq_on = 1;
	*o = &devs[k - 1];
	return DI_OK;
}
static HR di_enum(struct di *t, unsigned type, void *cb, void *ref, unsigned fl)
{ (void)t; (void)type; (void)cb; (void)ref; (void)fl; return DI_OK; }
static HR di_status(struct di *t, const void *g) { (void)t; (void)g; return 1; /* DI_NOTATTACHED */ }
static HR di_cpl(struct di *t, void *w, unsigned fl) { (void)t; (void)w; (void)fl; return DI_OK; }
static HR di_init(struct di *t, void *inst, unsigned ver) { (void)t; (void)inst; (void)ver; return DI_OK; }

static const void *const di_vt[8] = {
	di_qi, di_addref, di_release, di_create, di_enum, di_status, di_cpl, di_init
};

static HR d_qi(struct dev *t, const void *iid, void **o) { (void)iid; t->refs++; *o = t; return DI_OK; }
static unsigned d_addref(struct dev *t) { return (unsigned)++t->refs; }
static unsigned d_release(struct dev *t) { return (unsigned)(t->refs > 0 ? --t->refs : 0); }
static HR d_ok0(struct dev *t) { (void)t; return DI_OK; }
static HR d_caps(struct dev *t, unsigned *c)
{
	unsigned i;
	if (!c || c[0] < 24) return E_INVALIDARG_;
	for (i = 1; i < c[0] / 4; i++) c[i] = 0;
	c[1] = 1;				/* DIDC_ATTACHED */
	c[2] = t->kind == 1 ? 3 : 2;		/* DIDEVTYPE_KEYBOARD / MOUSE */
	c[3] = t->kind == 1 ? 0 : 3 | (4u << 16);
	return DI_OK;
}
static HR d_state(struct dev *t, unsigned n, void *buf)
{
	unsigned char *p = buf;
	unsigned i;
	if (!buf) return E_INVALIDARG_;
	if (t->kind == 1) {
		for (i = 0; i < n; i++) p[i] = i < 256 ? input_dik[i] : 0;
		if (trace_on) {
			static unsigned char last[256];
			for (i = 0; i < 256 && i < n; i++)
				if (last[i] != p[i]) {
					last[i] = p[i];
					dos_puts("  DIK "); put_hex(i);
					dos_puts(p[i] ? " down\n" : " up\n");
				}
		}
		return DI_OK;
	}
	for (i = 0; i < n; i++) p[i] = 0;
	if (n >= 12) {
		((long *)buf)[0] = input_mdx;
		((long *)buf)[1] = input_mdy;
		input_mdx = input_mdy = 0;
	}
	for (i = 0; i < 3 && 12 + i < n; i++)
		p[12 + i] = (input_mbtn >> i) & 1 ? 0x80 : 0;
	if (trace_on && n >= 15) {
		static unsigned char lb[3];
		long *d = buf;
		if (d[0] || d[1] || lb[0] != p[12] || lb[1] != p[13] || lb[2] != p[14]) {
			dos_puts("  DIMOUSE dx="); put_hex((unsigned)d[0]);
			dos_puts(" dy="); put_hex((unsigned)d[1]);
			dos_puts(" b="); put_hex(p[12] | p[13] << 8 | p[14] << 16);
			dos_puts("\n");
		}
		lb[0] = p[12]; lb[1] = p[13]; lb[2] = p[14];
	}
	return DI_OK;
}
extern STD unsigned timeGetTime(void);
/* Keyboard: pop queued key events as DIDEVICEOBJECTDATA (ofs, data,
 * timestamp, sequence; sz 16 or 20). Mouse: always empty. */
static HR d_data(struct dev *t, unsigned sz, void *buf, unsigned *n, unsigned fl)
{
	static unsigned seq;
	unsigned max, got = 0, ofs, data;
	if (!n) return E_INVALIDARG_;
	max = buf ? *n : 0;
	if (t->kind == 1 && sz >= 16) {
		unsigned char *p = buf;
		unsigned now = timeGetTime();
		while (got < max && input_kq_pop(&ofs, &data, (fl & 1) ? 1 : 0)) {
			unsigned *d = (unsigned *)(p + (unsigned long)got * sz);
			d[0] = ofs; d[1] = data; d[2] = now; d[3] = ++seq;
			if (sz >= 20) d[4] = 0;
			got++;
			if (fl & 1) break;	/* peek: one event only (cannot advance) */
		}
	}
	*n = got;
	return DI_OK;
}
static HR d_setfmt(struct dev *t, const void *f) { (void)t; (void)f; return DI_OK; }
static HR d_setev(struct dev *t, void *h) { (void)t; (void)h; return DI_OK; }
static HR d_setcoop(struct dev *t, void *w, unsigned fl) { (void)t; (void)w; (void)fl; return DI_OK; }
static HR d_enumobj(struct dev *t, void *cb, void *ref, unsigned fl)
{ (void)t; (void)cb; (void)ref; (void)fl; return DI_OK; }
static HR d_prop(struct dev *t, const void *g, void *h) { (void)t; (void)g; (void)h; return DI_OK; }
static HR d_objinfo(struct dev *t, void *p, unsigned o, unsigned h)
{ (void)t; (void)p; (void)o; (void)h; return E_FAIL_; }
static HR d_devinfo(struct dev *t, void *p) { (void)t; (void)p; return E_FAIL_; }
static HR d_cpl(struct dev *t, void *w) { (void)t; (void)w; return DI_OK; }
static HR d_init(struct dev *t, void *i, unsigned v, const void *g)
{ (void)t; (void)i; (void)v; (void)g; return DI_OK; }

static const void *const dev_vt[18] = {
	d_qi, d_addref, d_release, d_caps, d_enumobj, d_prop, d_prop,
	d_ok0, d_ok0, d_state, d_data,
	d_setfmt, d_setev, d_setcoop, d_objinfo, d_devinfo, d_cpl, d_init
};

STD int DirectInputCreateA(void *inst, unsigned long version, void **out, void *outer)
{
	(void)inst; (void)version; (void)outer;
	if (!out) return E_INVALIDARG_;
	the_di.vt = di_vt;
	the_di.refs++;
	*out = &the_di;
	return DI_OK;
}

#define E(n) { #n, (void *)n }
const struct k32_entry dinput_table[] = { E(DirectInputCreateA), { 0, 0 } };
