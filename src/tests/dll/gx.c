/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Generic test DLL, built several times with -DTAG="NAME" -DVAL=n.
 * Prints "<TAG> ATTACH"/"<TAG> DETACH" and exports Val/Ord1 (see the .def). */
typedef void *HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);

#define STR_(x) #x
#define STR(x) STR_(x)
#define ATT STR(TAG) " ATTACH\r\n"
#define DET STR(TAG) " DETACH\r\n"

static int data = VAL;
static int *volatile pdata = &data;	/* needs a base relocation */

static void say(const char *s, unsigned long n)
{
	unsigned long w;
	WriteFile(GetStdHandle((unsigned long)-11), s, n, &w, 0);
}

int __stdcall DllMain(void *inst, unsigned long reason, void *res)
{
	(void)inst; (void)res;
	if (reason == 1)
		say(ATT, sizeof ATT - 1);
	else if (reason == 0)
		say(DET, sizeof DET - 1);
	return 1;
}

int __stdcall Val(void)
{
	return *pdata;
}

int __stdcall Ord1(void)
{
	return *pdata + 1000;
}
