/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* TONE.EXE: plays a C major scale (sine, 22050 Hz 16-bit mono)
 * through waveOut and prints the call results. For listening by ear. */
typedef void *HANDLE;
#define API(t) __declspec(dllimport) t __stdcall
API(HANDLE) GetStdHandle(unsigned long);
API(int) WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
API(void) ExitProcess(unsigned);
API(void) Sleep(unsigned);
API(unsigned) waveOutOpen(HANDLE *, unsigned, const void *, unsigned, unsigned, unsigned);
API(unsigned) waveOutClose(HANDLE);
API(unsigned) waveOutWrite(HANDLE, void *, unsigned);
API(unsigned) waveOutPrepareHeader(HANDLE, void *, unsigned);
API(unsigned) waveOutUnprepareHeader(HANDLE, void *, unsigned);

struct whdr { char *data; unsigned len, rec, user, flags, loops, next, res; };
static short buf[3][22050];

/* sine from a parabola, phase 0..65535 */
static int sine(unsigned ph)
{
	int x = (int)(ph & 0x7FFF), y;
	y = (x * (32768 - x)) >> 12;		/* 0..16384 */
	return (ph & 0x8000) ? -y : y;
}

static void out(const char *s)
{
	unsigned long n = 0, w;
	while (s[n]) n++;
	WriteFile(GetStdHandle((unsigned long)-11), s, n, &w, 0);
}

static void num(const char *s, unsigned v)
{
	char b[12]; int i = 11;
	b[i] = 0;
	do { b[--i] = '0' + v % 10; v /= 10; } while (v);
	out(s); out(b + i); out("\r\n");
}

void __stdcall start(void)
{
	unsigned short f[9] = { 1, 1, 22050 & 0xFFFF, 0, 44100 & 0xFFFF, 0, 2, 16, 0 };
	struct whdr h[3];
	HANDLE w = 0;
	unsigned i, r, round;
	{	/* C major scale, 0.375 s per note, sine */
		static const unsigned hz[8] = { 262, 294, 330, 349, 392, 440, 494, 523 };
		unsigned ph = 0, n;
		for (n = 0; n < 66150; n++) {
			ph += hz[n / 8269 > 7 ? 7 : n / 8269] * 65536 / 22050;
			buf[n / 22050][n % 22050] = sine(ph);
		}
	}
	r = waveOutOpen(&w, 0, f, 0, 0, 0);
	num("open ", r);
	for (round = 0; round < 3; round++) {
		out("round ");
		num("", round + 1);
		Sleep(round ? 1500 : 4000);
		for (i = 0; i < 3; i++) {
			unsigned *p = (unsigned *)&h[i], k;
			for (k = 0; k < 8; k++) p[k] = 0;
			h[i].data = (char *)buf[i];
			h[i].len = sizeof buf[i];
			num("prepare ", waveOutPrepareHeader(w, &h[i], 32));
			num("write ", waveOutWrite(w, &h[i], 32));
		}
		while (!(h[2].flags & 1))
			Sleep(50);
		out("done\r\n");
		for (i = 0; i < 3; i++) waveOutUnprepareHeader(w, &h[i], 32);
	}
	waveOutClose(w);
	ExitProcess(0);
}
