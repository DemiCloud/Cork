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

STD long DirectPlayCreate(void *guid, void **dp, void *outer)
{
	(void)guid; (void)outer;
	if (dp)
		*dp = 0;
	return (long)E_NOTIMPL;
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
