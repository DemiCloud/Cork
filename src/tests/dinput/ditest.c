/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Regression: a DirectInput keyboard device serves key events through
 * buffered GetDeviceData (games like MDK read keys only this way). Drives
 * input with CorkInjectScancode; the Makefile builds against stub libs. */
typedef void *HANDLE;
typedef long HR;
#define API(t) __declspec(dllimport) t __stdcall
API(HANDLE) GetStdHandle(unsigned long);
API(int) WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
API(void) ExitProcess(unsigned);
API(void) CorkInjectScancode(unsigned);
API(HR) DirectInputCreateA(void *, unsigned long, void **, void *);

typedef HR(__stdcall *fn)();
#define VT(o, i) (((fn *)(*(void ***)(o)))[i])
enum { CREATE_DEVICE = 3, GET_DATA = 10 };

struct ev { unsigned ofs, data, time, seq; };

static const unsigned char guid_kbd[16] = {
	0x61, 0x2b, 0x1d, 0x6f, 0xa0, 0xd5, 0xcf, 0x11,
	0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00
};

static void say(const char *s, unsigned n)
{
	unsigned long w;
	WriteFile(GetStdHandle((unsigned long)-11), s, n, &w, 0);
}
#define SAY(lit) say(lit "\r\n", sizeof lit + 1)

static void key(unsigned sc, int ext)
{
	if (ext)
		CorkInjectScancode(0xE0);
	CorkInjectScancode(sc);
}

static unsigned get(void *dev, struct ev *e, unsigned max, unsigned fl)
{
	unsigned n = max;
	if (VT(dev, GET_DATA)(dev, (unsigned)sizeof *e, e, &n, fl))
		return 0xffff;
	return n;
}

void __stdcall start(void)
{
	void *di = 0, *dev = 0;
	struct ev e[8];
	unsigned n, bad = 0;

	if (DirectInputCreateA(0, 0x0500, &di, 0) || VT(di, CREATE_DEVICE)(di, guid_kbd, &dev, 0)) {
		SAY("DI BAD create");
		ExitProcess(1);
	}
	/* A down/up, then extended Left down/up: four events, in order */
	key(0x1e, 0); key(0x9e, 0); key(0x4b, 1); key(0xcb, 1);
	n = get(dev, e, 8, 0);
	if (n != 4) bad = 1;
	else if (e[0].ofs != 0x1e || e[0].data != 0x80 || e[1].ofs != 0x1e || e[1].data != 0 ||
	         e[2].ofs != 0xcb || e[2].data != 0x80 || e[3].ofs != 0xcb || e[3].data != 0 ||
	         e[1].seq != e[0].seq + 1 || e[3].seq != e[2].seq + 1)
		bad = 2;
	if (!bad && get(dev, e, 8, 0) != 0) bad = 3;	/* drained */
	/* a short buffer takes only what fits and leaves the rest queued */
	if (!bad) {
		key(0x1e, 0); key(0x9e, 0);
		if (get(dev, e, 1, 0) != 1 || e[0].data != 0x80) bad = 4;
		else if (get(dev, e, 8, 0) != 1 || e[0].data != 0) bad = 5;
	}
	/* DIGDD_PEEK: reports without consuming */
	if (!bad) {
		key(0x1e, 0);
		if (get(dev, e, 8, 1) != 1 || get(dev, e, 8, 1) != 1) bad = 6;
		else if (get(dev, e, 8, 0) != 1 || get(dev, e, 8, 0) != 0) bad = 7;
	}
	if (bad) {
		static char m[] = "DI BAD 0\r\n";
		m[7] = (char)('0' + bad);
		say(m, sizeof m - 1);
		ExitProcess(1);
	}
	SAY("DI OK");
	ExitProcess(0);
}
