/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* MMTEST.EXE: exercises WINMM timers, the virtual (null) waveOut device and
 * the no-device behaviour of MIDI and MCI. Nothing here can hear audio: wave
 * data is discarded and only buffer timing, flags, positions and callbacks are
 * checked. Prints "MM <group> OK|FAIL" and "MM ALL OK" at the end. */
typedef void *HANDLE;
#define API(t) __declspec(dllimport) t __stdcall
API(HANDLE) GetStdHandle(unsigned long);
API(int) WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
API(void) ExitProcess(unsigned);
API(HANDLE) CreateEventA(void *, int, int, const char *);
API(int) ResetEvent(HANDLE);
API(unsigned long) WaitForSingleObject(HANDLE, unsigned long);

typedef void (__stdcall *TIMECB)(unsigned, unsigned, unsigned, unsigned, unsigned);
API(unsigned) timeGetTime(void);
API(unsigned) timeBeginPeriod(unsigned);
API(unsigned) timeEndPeriod(unsigned);
API(unsigned) timeSetEvent(unsigned, unsigned, TIMECB, unsigned, unsigned);
API(unsigned) timeKillEvent(unsigned);
API(unsigned) waveOutGetNumDevs(void);
API(unsigned) waveOutOpen(HANDLE *, unsigned, const void *, unsigned, unsigned, unsigned);
API(unsigned) waveOutClose(HANDLE);
API(unsigned) waveOutPause(HANDLE);
API(unsigned) waveOutReset(HANDLE);
API(unsigned) waveOutWrite(HANDLE, void *, unsigned);
API(unsigned) waveOutGetPosition(HANDLE, void *, unsigned);
API(unsigned) waveOutPrepareHeader(HANDLE, void *, unsigned);
API(unsigned) waveOutUnprepareHeader(HANDLE, void *, unsigned);
API(unsigned) waveOutRestart(HANDLE);
API(unsigned) waveOutBreakLoop(HANDLE);
API(unsigned) waveOutGetDevCapsA(unsigned, void *, unsigned);
API(unsigned) waveOutGetVolume(HANDLE, unsigned *);
API(unsigned) waveOutSetVolume(HANDLE, unsigned);
API(unsigned) waveOutGetID(HANDLE, unsigned *);
API(unsigned) waveOutGetPitch(HANDLE, unsigned *);
API(unsigned) waveOutSetPitch(HANDLE, unsigned);
API(unsigned) waveOutGetPlaybackRate(HANDLE, unsigned *);
API(unsigned) waveOutSetPlaybackRate(HANDLE, unsigned);
API(int) PeekMessageA(void *, HANDLE, unsigned, unsigned, unsigned);
API(unsigned) waveOutGetErrorTextA(unsigned, char *, unsigned);
API(unsigned long) GetModuleFileNameA(HANDLE, char *, unsigned long);
API(HANDLE) CreateFileA(const char *, unsigned long, unsigned long, void *, unsigned long, unsigned long, HANDLE);
API(int) ReadFile(HANDLE, void *, unsigned long, unsigned long *, void *);
API(int) CloseHandle(HANDLE);
API(unsigned) midiOutGetErrorTextA(unsigned, char *, unsigned);
API(unsigned) midiOutShortMsg(HANDLE, unsigned);
API(unsigned) midiOutSetVolume(HANDLE, unsigned);
API(unsigned) midiOutPrepareHeader(HANDLE, void *, unsigned);
API(unsigned) midiOutUnprepareHeader(HANDLE, void *, unsigned);
API(unsigned) midiStreamOpen(HANDLE *, unsigned *, unsigned, unsigned, unsigned, unsigned);
API(unsigned) midiStreamClose(HANDLE);
API(unsigned) midiStreamPause(HANDLE);
API(unsigned) midiStreamRestart(HANDLE);
API(unsigned) midiStreamStop(HANDLE);
API(unsigned) midiStreamOut(HANDLE, void *, unsigned);
API(unsigned) midiStreamProperty(HANDLE, void *, unsigned);
API(unsigned) mciSendStringA(const char *, char *, unsigned, HANDLE);
API(int) mciGetErrorStringA(unsigned, char *, unsigned);

API(void *) mmioOpenA(const char *, void *, unsigned);
API(long) mmioRead(void *, char *, long);
API(long) mmioWrite(void *, const char *, long);
API(long) mmioSeek(void *, long, int);
API(unsigned) mmioClose(void *, unsigned);
API(int) DeleteFileA(const char *);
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
	out("MM ");
	out(name);
	out(ok ? " OK\r\n" : " FAIL\r\n");
	if (!ok)
		failed = 1;
}

static int t_time(void)
{
	unsigned a = timeGetTime(), b, c, prev = a, distinct = 0;
	/* spin ~100 ms of timeGetTime time; bounded by iterations */
	unsigned long n = 0;
	do {
		b = timeGetTime();
		if (b < prev)
			return 0;
		distinct += b != prev;
		prev = b;
	} while (b - a < 100 && ++n < 400000000ul);
	c = timeGetTime();
	/* a 55 ms tick would give 2-3 distinct values; need finer than that */
	return b - a >= 100 && b - a < 400 && c >= b && distinct >= 20;
}

/* A ReadFile between two timeGetTime calls must show at least 1 ms. */
static int t_readclock(void)
{
	char name[260], buf[16];
	unsigned long got = 0;
	unsigned i, a, b;
	HANDLE f;
	if (!GetModuleFileNameA(0, name, sizeof name))
		return 0;
	f = CreateFileA(name, 0x80000000, 1, 0, 3, 0, 0);
	if (f == (HANDLE)-1)
		return 0;
	for (i = 0; i < 20; i++) {
		a = timeGetTime();
		if (!ReadFile(f, buf, sizeof buf, &got, 0) || got != sizeof buf)
			return 0;
		b = timeGetTime();
		if (b - a < 1)
			return 0;
	}
	CloseHandle(f);
	return 1;
}

static int t_period(void)
{
	return timeBeginPeriod(1) == 0 && timeEndPeriod(1) == 0 &&
	       timeBeginPeriod(0) == 97 && timeEndPeriod(0) == 97;
}

static volatile unsigned n_per, n_one, last_user, last_msg;
static volatile unsigned id_per;

static void __stdcall cb_per(unsigned id, unsigned msg, unsigned user, unsigned d1, unsigned d2)
{
	(void)d1; (void)d2;
	if (id == id_per)
		n_per++;
	last_user = user;
	last_msg = msg;
}

static void __stdcall cb_one(unsigned id, unsigned msg, unsigned user, unsigned d1, unsigned d2)
{
	(void)id; (void)msg; (void)user; (void)d1; (void)d2;
	n_one++;
}

static void wait_ms(unsigned ms)
{
	unsigned a = timeGetTime();
	while (timeGetTime() - a < ms)
		;
}

static int t_periodic(void)
{
	unsigned id, k;
	id_per = id = timeSetEvent(20, 5, cb_per, 1234, 1);
	if (!id)
		return 0;
	wait_ms(600);
	if (n_per < 4 || last_user != 1234 || last_msg != 0)
		return 0;
	if (timeKillEvent(id) != 0)
		return 0;
	wait_ms(60);		/* a callback preempted before the kill may still finish */
	k = n_per;
	wait_ms(300);
	if (n_per != k)
		return 0;
	return timeKillEvent(id) == 11 && timeKillEvent(0) == 11;
}

static int t_oneshot(void)
{
	unsigned id = timeSetEvent(30, 5, cb_one, 0, 0);
	if (!id)
		return 0;
	wait_ms(500);
	if (n_one != 1)
		return 0;
	/* thread must come back for a new timer after exiting */
	n_one = 0;
	if (!timeSetEvent(30, 5, cb_one, 0, 0))
		return 0;
	wait_ms(400);
	if (n_one != 1)
		return 0;
	return timeSetEvent(30, 5, cb_one, 0, 0x10) == 0;
}

static int t_midi(void)
{
	HANDLE h = (HANDLE)0;
	unsigned long mh[12] = { 0 };
	if (midiOutShortMsg(h, 0x90) != 5 || midiOutSetVolume(h, 0) != 5)
		return 0;
	if (midiOutPrepareHeader(h, mh, 48) != 0 || !(mh[4] & 2) ||
	    midiOutUnprepareHeader(h, mh, 48) != 0 || (mh[4] & 2))
		return 0;
	h = (HANDLE)1;
	if (midiStreamOpen(&h, 0, 1, 0, 0, 0) != 6 || h != 0)
		return 0;
	if (midiStreamClose(h) != 5 || midiStreamPause(h) != 5 || midiStreamRestart(h) != 5 ||
	    midiStreamStop(h) != 5 || midiStreamOut(h, mh, 48) != 5 ||
	    midiStreamProperty(h, 0, 0) != 5)
		return 0;
	return 1;
}

/* ---- virtual waveOut ---- */

struct wfmt { unsigned short tag, ch; unsigned rate, avg; unsigned short align, bits, cb; };
struct whdr { char *data; unsigned len, rec, user, flags, loops; struct whdr *next; unsigned res; };
struct msg { HANDLE hwnd; unsigned message, wparam, lparam, time, x, y; };

#define NCB 16
static volatile unsigned cb_n, cb_msgs[NCB], cb_inst[NCB], cb_p1[NCB], cb_time[NCB];

static void __stdcall wcb(unsigned hwo, unsigned msg, unsigned inst, unsigned p1, unsigned p2)
{
	(void)hwo; (void)p2;
	if (cb_n < NCB) {
		cb_msgs[cb_n] = msg;
		cb_inst[cb_n] = inst;
		cb_p1[cb_n] = p1;
		cb_time[cb_n] = timeGetTime();
		cb_n++;
	}
}

static unsigned count_msg(unsigned m)
{
	unsigned i, n = 0;
	for (i = 0; i < cb_n && i < NCB; i++)
		n += cb_msgs[i] == m;
	return n;
}

static void mkfmt(struct wfmt *f, unsigned ch, unsigned rate, unsigned bits)
{
	f->tag = 1; f->ch = ch; f->rate = rate; f->bits = bits;
	f->align = ch * bits / 8; f->avg = rate * f->align; f->cb = 0;
}

static int wait_flag(volatile unsigned *flags, unsigned bit, unsigned ms)
{
	unsigned a = timeGetTime();
	while (!(*flags & bit) && timeGetTime() - a < ms)
		;
	return (*flags & bit) != 0;
}

static int t_wcaps(void)
{
	unsigned char c[52];
	unsigned i, vol = 0, id = 7, v = 0;
	HANDLE h = 0;
	struct wfmt f;
	if (waveOutGetNumDevs() != 1)
		return 0;
	for (i = 0; i < sizeof c; i++)
		c[i] = 0xAA;
	if (waveOutGetDevCapsA(0, c, sizeof c) != 0 || !c[8] || c[40 + 0] != 0xFF ||
	    *(unsigned short *)(c + 44) != 2 || !(*(unsigned *)(c + 48) & 4))
		return 0;
	if (waveOutGetDevCapsA(5, c, sizeof c) != 2 || waveOutGetDevCapsA(0, 0, sizeof c) != 11)
		return 0;
	if (waveOutGetVolume(0, &vol) != 0 || vol != 0xFFFFFFFFu ||
	    waveOutSetVolume(0, 0x40008000u) != 0 || waveOutGetVolume(0, &vol) != 0 ||
	    vol != 0x40008000u || waveOutSetVolume(0, 0xFFFFFFFFu) != 0)
		return 0;
	mkfmt(&f, 2, 22050, 16);
	if (waveOutOpen(&h, 0xffffffffu, &f, 0, 0, 0) != 0 || !h)
		return 0;
	if (waveOutGetID(h, &id) != 0 || id != 0)
		return 0;
	if (waveOutGetPitch(h, &v) != 0 || v != 0x10000 || waveOutSetPitch(h, 0x20000) != 0 ||
	    waveOutGetPitch(h, &v) != 0 || v != 0x20000)
		return 0;
	if (waveOutGetPlaybackRate(h, &v) != 0 || v != 0x10000 ||
	    waveOutSetPlaybackRate(h, 0x8000) != 0 || waveOutGetPlaybackRate(h, &v) != 0 ||
	    v != 0x8000)
		return 0;
	if (waveOutGetDevCapsA((unsigned)h, c, sizeof c) != 0)
		return 0;
	return waveOutClose(h) == 0 && waveOutClose(h) == 5 && waveOutGetID(h, &id) == 5;
}

static int t_wopen(void)
{
	struct wfmt f;
	HANDLE h = (HANDLE)0x77;
	mkfmt(&f, 2, 44100, 16);
	if (waveOutOpen(&h, 0xffffffffu, &f, 0, 0, 1) != 0 || h != (HANDLE)0x77)
		return 0;
	if (waveOutOpen(0, 0, &f, 0, 0, 1) != 0 || waveOutOpen(0, 0, &f, 0, 0, 0) != 11 ||
	    waveOutOpen(&h, 0, 0, 0, 0, 0) != 11 || waveOutOpen(&h, 3, &f, 0, 0, 1) != 2)
		return 0;
	f.tag = 2;
	if (waveOutOpen(&h, 0, &f, 0, 0, 1) != 32)
		return 0;
	mkfmt(&f, 3, 44100, 16);
	if (waveOutOpen(&h, 0, &f, 0, 0, 1) != 32)
		return 0;
	mkfmt(&f, 2, 44100, 12);
	if (waveOutOpen(&h, 0, &f, 0, 0, 1) != 32)
		return 0;
	mkfmt(&f, 1, 100, 8);
	if (waveOutOpen(&h, 0, &f, 0, 0, 1) != 32)
		return 0;
	mkfmt(&f, 1, 8000, 8);
	if (waveOutOpen(&h, 0, &f, 0, 0, 1) != 0)
		return 0;
	mkfmt(&f, 2, 11025, 8);
	if (waveOutOpen(&h, 0, &f, 0, 0, 0) != 0 || h == (HANDLE)0x77)
		return 0;
	return waveOutClose(h) == 0;
}

static int t_wplay(void)
{
	struct wfmt f;
	struct whdr a, b;
	char buf[2205];
	HANDLE h = 0;
	unsigned t0, mm[3], i;
	for (i = 0; i < sizeof a / 4; i++)
		((unsigned *)&a)[i] = ((unsigned *)&b)[i] = 0;
	a.data = b.data = buf;
	a.len = b.len = 2205;			/* 200 ms each at 11025 B/s */
	mkfmt(&f, 1, 11025, 8);
	cb_n = 0;
	if (waveOutOpen(&h, 0, &f, (unsigned)wcb, 0xBEEF, 0x30000) != 0 || cb_n != 1 ||
	    cb_msgs[0] != 0x3BB || cb_inst[0] != 0xBEEF)
		return 0;
	if (waveOutWrite(h, &a, 32) != 34 || waveOutUnprepareHeader(h, &a, 32) != 0)
		return 0;
	if (waveOutPrepareHeader(h, &a, 32) != 0 || waveOutPrepareHeader(h, &b, 32) != 0 ||
	    !(a.flags & 2))
		return 0;
	t0 = timeGetTime();
	if (waveOutWrite(h, &a, 32) != 0 || waveOutWrite(h, &b, 32) != 0)
		return 0;
	if ((a.flags & 0x13) != 0x12 || (b.flags & 0x13) != 0x12)
		return 0;
	if (waveOutWrite(h, &a, 32) != 33 || waveOutUnprepareHeader(h, &a, 32) != 33 ||
	    waveOutClose(h) != 33)
		return 0;
	wait_ms(80);
	if ((a.flags & 1) || count_msg(0x3BD))
		return 0;
	if (!wait_flag(&a.flags, 1, 2000) || !wait_flag(&b.flags, 1, 2000))
		return 0;
	if (a.flags & 0x10)
		return 0;
	/* WOM_DONE arrives in order, paced at the byte rate (tick is ~55 ms) */
	if (count_msg(0x3BD) != 2 || cb_p1[1] != (unsigned)&a || cb_p1[2] != (unsigned)&b)
		return 0;
	if (cb_time[1] - t0 < 140 || cb_time[1] - t0 > 450 ||
	    cb_time[2] - t0 < 340 || cb_time[2] - t0 > 750)
		return 0;
	mm[0] = 4;
	if (waveOutGetPosition(h, mm, 12) != 0 || mm[0] != 4 || mm[1] != 4410)
		return 0;
	mm[0] = 2;
	if (waveOutGetPosition(h, mm, 12) != 0 || mm[0] != 2 || mm[1] != 4410)
		return 0;
	mm[0] = 1;
	if (waveOutGetPosition(h, mm, 12) != 0 || mm[0] != 1 || mm[1] != 400)
		return 0;
	mm[0] = 8;
	if (waveOutGetPosition(h, mm, 12) != 0 || mm[0] != 4)
		return 0;
	if (waveOutUnprepareHeader(h, &a, 32) != 0 || (a.flags & 2))
		return 0;
	if (waveOutClose(h) != 0 || count_msg(0x3BC) != 1)
		return 0;
	return waveOutGetPosition(h, mm, 12) == 5;
}

static int t_wreset(void)
{
	struct wfmt f;
	struct whdr a;
	static char buf[11025];
	HANDLE h = 0;
	unsigned mm[3], i;
	for (i = 0; i < sizeof a / 4; i++)
		((unsigned *)&a)[i] = 0;
	a.data = buf;
	a.len = 11025;				/* 1 s */
	mkfmt(&f, 1, 11025, 8);
	cb_n = 0;
	if (waveOutOpen(&h, 0, &f, (unsigned)wcb, 1, 0x30000) != 0)
		return 0;
	waveOutPrepareHeader(h, &a, 32);
	if (waveOutWrite(h, &a, 32) != 0)
		return 0;
	wait_ms(120);
	mm[0] = 4;
	waveOutGetPosition(h, mm, 12);
	if (mm[1] < 400 || mm[1] > 3000)
		return 0;
	if (waveOutReset(h) != 0 || !(a.flags & 1) || (a.flags & 0x10) || count_msg(0x3BD) != 1)
		return 0;
	mm[0] = 4;
	if (waveOutGetPosition(h, mm, 12) != 0 || mm[1] != 0)
		return 0;
	/* pause: nothing completes while paused, restart finishes the rest */
	a.len = 2205;
	cb_n = 0;
	if (waveOutWrite(h, &a, 32) != 0 || waveOutPause(h) != 0)
		return 0;
	wait_ms(400);
	if ((a.flags & 1) && count_msg(0x3BD))
		return 0;
	if (waveOutRestart(h) != 0 || !wait_flag(&a.flags, 1, 2000))
		return 0;
	if (waveOutUnprepareHeader(h, &a, 32) != 0 || waveOutClose(h) != 0)
		return 0;
	return waveOutRestart(h) == 5;
}

static int t_wloop(void)
{
	struct wfmt f;
	struct whdr a;
	char buf[1103];
	HANDLE h = 0;
	unsigned t0, mm[3], i;
	for (i = 0; i < sizeof a / 4; i++)
		((unsigned *)&a)[i] = 0;
	a.data = buf;
	a.len = 1103;				/* 100 ms, played 3 times */
	a.flags = 4 | 8;
	a.loops = 3;
	mkfmt(&f, 1, 11025, 8);
	cb_n = 0;
	if (waveOutOpen(&h, 0, &f, (unsigned)wcb, 1, 0x30000) != 0)
		return 0;
	waveOutPrepareHeader(h, &a, 32);
	t0 = timeGetTime();
	if (waveOutWrite(h, &a, 32) != 0 || !wait_flag(&a.flags, 1, 3000))
		return 0;
	if (count_msg(0x3BD) != 1 || cb_time[1] - t0 < 220 || cb_time[1] - t0 > 700)
		return 0;
	mm[0] = 4;
	if (waveOutGetPosition(h, mm, 12) != 0 || mm[1] != 3309)
		return 0;
	/* BreakLoop ends the loop after the current pass */
	a.loops = 50;
	a.flags &= ~1u;
	cb_n = 0;
	if (waveOutWrite(h, &a, 32) != 0)
		return 0;
	wait_ms(150);
	if (waveOutBreakLoop(h) != 0 || !wait_flag(&a.flags, 1, 1500))
		return 0;
	waveOutUnprepareHeader(h, &a, 32);
	return waveOutClose(h) == 0;
}

static int t_wmsg(void)
{
	struct wfmt f;
	struct whdr a;
	char buf[110];
	HANDLE h = 0;
	struct msg m;
	unsigned i;
	for (i = 0; i < sizeof a / 4; i++)
		((unsigned *)&a)[i] = 0;
	a.data = buf;
	a.len = 110;
	mkfmt(&f, 1, 11025, 8);
	if (waveOutOpen(&h, 0, &f, 0x1234, 0, 0x20000) != 0)	/* thread id */
		return 0;
	if (!PeekMessageA(&m, 0, 0, 0, 1) || m.message != 0x3BB || m.wparam != (unsigned)h)
		return 0;
	waveOutPrepareHeader(h, &a, 32);
	waveOutWrite(h, &a, 32);
	if (!wait_flag(&a.flags, 1, 2000))
		return 0;
	if (!PeekMessageA(&m, 0, 0, 0, 1) || m.message != 0x3BD || m.lparam != (unsigned)&a)
		return 0;
	waveOutUnprepareHeader(h, &a, 32);
	if (waveOutClose(h) != 0 || !PeekMessageA(&m, 0, 0, 0, 1) || m.message != 0x3BC)
		return 0;
	/* window callback: messages carry the window handle; event type is accepted */
	if (waveOutOpen(&h, 0, &f, 0x4321, 0, 0x10000) != 0 ||
	    !PeekMessageA(&m, 0, 0, 0, 1) || m.hwnd != (HANDLE)0x4321 || m.message != 0x3BB)
		return 0;
	if (waveOutClose(h) != 0 || !PeekMessageA(&m, 0, 0, 0, 1))
		return 0;
	if (waveOutOpen(&h, 0, &f, 0x99, 0, 0x50000) != 0 || waveOutClose(h) != 0)
		return 0;
	/* event callback: signalled on open, buffer done and close */
	{
		HANDLE ev = CreateEventA(0, 1, 0, 0);
		if (!ev || waveOutOpen(&h, 0, &f, (unsigned)ev, 0, 0x50000) != 0)
			return 0;
		if (WaitForSingleObject(ev, 0) != 0)	/* WOM_OPEN */
			return 0;
		ResetEvent(ev);
		waveOutPrepareHeader(h, &a, 32);
		waveOutWrite(h, &a, 32);
		if (WaitForSingleObject(ev, 0) == 0 && !(a.flags & 1))	/* not before it plays */
			return 0;
		if (WaitForSingleObject(ev, 2000) != 0 || !(a.flags & 1))
			return 0;
		ResetEvent(ev);
		waveOutUnprepareHeader(h, &a, 32);
		if (waveOutClose(h) != 0 || WaitForSingleObject(ev, 0) != 0)
			return 0;
	}
	return waveOutOpen(&h, 0, &f, 0, 0, 0x30000) == 11;
}

static int t_wnull(void)
{
	HANDLE h = 0;
	unsigned long hdr[8] = { 0 };
	char buf[32];
	if (waveOutClose(h) != 5 || waveOutPause(h) != 5 || waveOutReset(h) != 5 ||
	    waveOutWrite(h, hdr, 32) != 5 || waveOutGetPosition(h, buf, 12) != 5 ||
	    waveOutPrepareHeader(h, hdr, 32) != 5 || waveOutUnprepareHeader(h, hdr, 32) != 5)
		return 0;
	return 1;
}

static int t_mci(void)
{
	char buf[32];
	buf[0] = 'x';
	if (mciSendStringA("open cdaudio alias cd", buf, sizeof buf, 0) != 266 || buf[0] != 0)
		return 0;
	if (mciSendStringA("play cd", 0, 0, 0) != 257)
		return 0;
	if (mciSendStringA("frobnicate", buf, sizeof buf, 0) != 261)
		return 0;
	if (mciSendStringA("", buf, sizeof buf, 0) != 267)
		return 0;
	if (!mciGetErrorStringA(266, buf, sizeof buf) || !buf[0])
		return 0;
	return !mciGetErrorStringA(9999, buf, sizeof buf);
}

static int t_text(void)
{
	char buf[64];
	unsigned i;
	buf[0] = 0;
	if (waveOutGetErrorTextA(6, buf, sizeof buf) != 0 || buf[0] != 'N')
		return 0;
	if (midiOutGetErrorTextA(6, buf, sizeof buf) != 0 || !buf[0])
		return 0;
	if (waveOutGetErrorTextA(33, buf, sizeof buf) != 0 || !buf[0])
		return 0;
	if (waveOutGetErrorTextA(32, buf, sizeof buf) != 0 || !buf[0])
		return 0;
	if (waveOutGetErrorTextA(500, buf, sizeof buf) != 9 || midiOutGetErrorTextA(500, buf, sizeof buf) != 9)
		return 0;
	if (waveOutGetErrorTextA(6, buf, 4) != 0 || buf[3] != 0)
		return 0;
	for (i = 0; buf[i]; i++)
		;
	return i == 3;
}

static int t_mmio(void)
{
	char b[8];
	void *m = mmioOpenA("MMIOT.TMP", 0, 0x1002);	/* CREATE | READWRITE */
	if (!m || mmioWrite(m, "abcdefgh", 8) != 8 || mmioSeek(m, 2, 0) != 2 || mmioRead(m, b, 3) != 3
	    || b[0] != 'c' || b[2] != 'e' || mmioSeek(m, 0, 2) != 8 || mmioSeek(m, -1, 1) != 7
	    || mmioClose(m, 0) != 0)
		return 0;
	if (!mmioOpenA("MMIOT.TMP", 0, 0x4000))
		return 0;
	m = mmioOpenA("MMIOT.TMP", 0, 0);
	if (!m || mmioRead(m, b, 8) != 8 || b[7] != 'h' || mmioRead(m, b, 8) != 0)
		return 0;
	mmioClose(m, 0);
	DeleteFileA("MMIOT.TMP");
	return mmioOpenA("MMIOT.TMP", 0, 0) == 0;
}

void __stdcall start(void)
{
	report("time", t_time());
	report("readclock", t_readclock());
	report("period", t_period());
	report("periodic", t_periodic());
	report("oneshot", t_oneshot());
	report("time2", t_time());	/* RTC-driven clock after the timers started it */
	report("wcaps", t_wcaps());
	report("wopen", t_wopen());
	report("wplay", t_wplay());
	report("wreset", t_wreset());
	report("wloop", t_wloop());
	report("wmsg", t_wmsg());
	report("wnull", t_wnull());
	report("midi", t_midi());
	report("mci", t_mci());
	report("text", t_text());
	report("mmio", t_mmio());
	if (!failed)
		out("MM ALL OK\r\n");
	ExitProcess(failed);
}
