/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* OLE32 and DPLAYX: built in so programs that link them load. COM is not
 * available: class creation fails and there are no DirectPlay providers. */
#include "k32.h"

#define STD __attribute__((stdcall))
#define REGDB_E_CLASSNOTREG 0x80040154UL
#define E_NOTIMPL 0x80004001UL

STD long CoInitialize(void *r) { (void)r; return 0; }
STD long CoInitializeEx(void *r, unsigned f) { (void)r; (void)f; return 0; }
STD void CoUninitialize(void) { }
STD void CoFreeUnusedLibraries(void) { }

STD long CoCreateInstance(void *clsid, void *outer, unsigned ctx, void *iid, void **ppv)
{
	(void)clsid; (void)outer; (void)ctx; (void)iid;
	if (ppv)
		*ppv = 0;
	return (long)REGDB_E_CLASSNOTREG;
}

/* A DirectPlay object with no providers: every call but the IUnknown ones
 * fails as unsupported, so a game that only probes for networking carries on. */
struct dplay { const void *const *vt; unsigned refs; };
static long STD dp_qi(struct dplay *d, void *iid, void **out) { (void)iid; d->refs++; *out = d; return 0; }
static unsigned STD dp_addref(struct dplay *d) { return ++d->refs; }
static unsigned STD dp_release(struct dplay *d) { return d->refs ? --d->refs : 0; }
static long STD dp_f3(void) { return (long)E_NOTIMPL; }
static long STD dp_f4(void) { return (long)E_NOTIMPL; }
static long STD dp_f5(void) { return (long)E_NOTIMPL; }
static long STD dp_f6(void) { return (long)E_NOTIMPL; }
static long STD dp_f7(void) { return (long)E_NOTIMPL; }
static long STD dp_f8(void) { return (long)E_NOTIMPL; }
static long STD dp_f9(void) { return (long)E_NOTIMPL; }
static long STD dp_f10(void) { return (long)E_NOTIMPL; }
static long STD dp_f11(void) { return (long)E_NOTIMPL; }
static long STD dp_f12(void) { return (long)E_NOTIMPL; }
static long STD dp_f13(void) { return (long)E_NOTIMPL; }
static long STD dp_f14(void) { return (long)E_NOTIMPL; }
static long STD dp_f15(struct dplay *d, unsigned *caps)
{
	unsigned i;

	(void)d;
	if (caps && caps[0] >= 8 && caps[0] <= 256)
		for (i = 1; i < caps[0] / 4; i++)
			caps[i] = 0;
	return 0;
}
static long STD dp_f16(void) { return (long)E_NOTIMPL; }
static long STD dp_f17(void) { return (long)E_NOTIMPL; }
static long STD dp_f18(void) { return (long)E_NOTIMPL; }
static long STD dp_f19(void) { return (long)E_NOTIMPL; }
static long STD dp_f20(void) { return (long)E_NOTIMPL; }
static long STD dp_f21(void) { return (long)E_NOTIMPL; }
static long STD dp_f22(void) { return (long)E_NOTIMPL; }
static long STD dp_f23(void) { return (long)E_NOTIMPL; }
static long STD dp_f24(void) { return (long)E_NOTIMPL; }
static long STD dp_f25(void) { return (long)E_NOTIMPL; }
static long STD dp_f26(void) { return (long)E_NOTIMPL; }
static long STD dp_f27(void) { return (long)E_NOTIMPL; }
static long STD dp_f28(void) { return (long)E_NOTIMPL; }
static long STD dp_f29(void) { return (long)E_NOTIMPL; }
static long STD dp_f30(void) { return (long)E_NOTIMPL; }
static long STD dp_f31(void) { return (long)E_NOTIMPL; }
static long STD dp_f32(void) { return (long)E_NOTIMPL; }
static long STD dp_f33(void) { return (long)E_NOTIMPL; }
static long STD dp_f34(void) { return (long)E_NOTIMPL; }
static long STD dp_f35(void) { return (long)E_NOTIMPL; }
static long STD dp_f36(void) { return (long)E_NOTIMPL; }
static long STD dp_f37(void) { return (long)E_NOTIMPL; }
static long STD dp_f38(void) { return (long)E_NOTIMPL; }
static long STD dp_f39(void) { return (long)E_NOTIMPL; }
static long STD dp_f40(void) { return (long)E_NOTIMPL; }
static long STD dp_f41(void) { return (long)E_NOTIMPL; }
static long STD dp_f42(void) { return (long)E_NOTIMPL; }
static long STD dp_f43(void) { return (long)E_NOTIMPL; }
static long STD dp_f44(void) { return (long)E_NOTIMPL; }
static long STD dp_f45(void) { return (long)E_NOTIMPL; }
static long STD dp_f46(void) { return (long)E_NOTIMPL; }
static long STD dp_f47(void) { return (long)E_NOTIMPL; }
static const void *const dp_vt[48] = {
	dp_qi, dp_addref, dp_release,
	dp_f3,
	dp_f4,
	dp_f5,
	dp_f6,
	dp_f7,
	dp_f8,
	dp_f9,
	dp_f10,
	dp_f11,
	dp_f12,
	dp_f13,
	dp_f14,
	dp_f15,
	dp_f16,
	dp_f17,
	dp_f18,
	dp_f19,
	dp_f20,
	dp_f21,
	dp_f22,
	dp_f23,
	dp_f24,
	dp_f25,
	dp_f26,
	dp_f27,
	dp_f28,
	dp_f29,
	dp_f30,
	dp_f31,
	dp_f32,
	dp_f33,
	dp_f34,
	dp_f35,
	dp_f36,
	dp_f37,
	dp_f38,
	dp_f39,
	dp_f40,
	dp_f41,
	dp_f42,
	dp_f43,
	dp_f44,
	dp_f45,
	dp_f46,
	dp_f47,
};
static struct dplay the_dp = { dp_vt, 0 };

STD long DirectPlayCreate(void *guid, void **dp, void *outer)
{
	(void)guid; (void)outer;
	if (!dp)
		return (long)E_NOTIMPL;
	the_dp.refs++;
	*dp = &the_dp;
	return 0;
}

STD long DirectPlayLobbyCreateA(void *guid, void **l, void *outer, void *data, unsigned size)
{
	(void)guid; (void)outer; (void)data; (void)size;
	if (l)
		*l = 0;
	return (long)E_NOTIMPL;
}

void *dplayx_ordinal(unsigned ord)
{
	return ord == 4 ? (void *)DirectPlayLobbyCreateA : 0;
}

STD long DirectPlayEnumerateA(void *cb, void *ctx);
/* Legacy DPLAY.dll (DirectPlay 1-3); ordinals are best-effort guesses:
 * 1 = DirectPlayCreate, 2 = DirectPlayEnumerate. Both fail or are empty. */
void *dplay_ordinal(unsigned ord)
{
	if (ord == 1) return (void *)DirectPlayCreate;
	if (ord == 2) return (void *)DirectPlayEnumerateA;
	return dplayx_ordinal(ord);
}

STD long DirectPlayEnumerateA(void *cb, void *ctx) { (void)cb; (void)ctx; return 0; }

const struct k32_entry ole32_table[] = {
	{ "CoInitialize", (void *)CoInitialize },
	{ "CoInitializeEx", (void *)CoInitializeEx },
	{ "CoUninitialize", (void *)CoUninitialize },
	{ "CoCreateInstance", (void *)CoCreateInstance },
	{ "CoFreeUnusedLibraries", (void *)CoFreeUnusedLibraries },
	{ 0, 0 }
};

const struct k32_entry dplayx_table[] = {
	{ "DirectPlayCreate", (void *)DirectPlayCreate },
	{ "DirectPlayLobbyCreateA", (void *)DirectPlayLobbyCreateA },
	{ "DirectPlayEnumerateA", (void *)DirectPlayEnumerateA },
	{ "DirectPlayEnumerate", (void *)DirectPlayEnumerateA },
	{ 0, 0 }
};
