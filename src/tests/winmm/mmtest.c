/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* MMTEST.EXE: exercises WINMM timers and the no-sound-card behaviour of
 * wave, MIDI and MCI. Prints "MM <group> OK|FAIL" and "MM ALL OK" at the end. */
typedef void *HANDLE;
#define API(t) __declspec(dllimport) t __stdcall
API(HANDLE) GetStdHandle(unsigned long);
API(int) WriteFile(HANDLE, const void *, unsigned long, unsigned long *, void *);
API(void) ExitProcess(unsigned);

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
API(unsigned) waveOutGetErrorTextA(unsigned, char *, unsigned);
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
	unsigned a = timeGetTime(), b, c;
	/* spin ~100 ms of timeGetTime time; bounded by iterations */
	unsigned long n = 0;
	do {
		b = timeGetTime();
		if (b < a)
			return 0;
	} while (b - a < 100 && ++n < 400000000ul);
	c = timeGetTime();
	return b - a >= 100 && b - a < 400 && c >= b;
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

static int t_nodev(void)
{
	HANDLE h = (HANDLE)1;
	unsigned long hdr[8] = { 0 };
	unsigned long mh[12] = { 0 };
	char buf[64];
	if (waveOutGetNumDevs() != 0)
		return 0;
	if (waveOutOpen(&h, 0xffffffffu, 0, 0, 0, 0) != 6 || h != 0)
		return 0;
	if (waveOutOpen(0, 0xffffffffu, 0, 0, 0, 0x20) != 6)
		return 0;
	if (waveOutClose(h) != 5 || waveOutPause(h) != 5 || waveOutReset(h) != 5 ||
	    waveOutWrite(h, hdr, 32) != 5 || waveOutGetPosition(h, buf, 12) != 5)
		return 0;
	if (waveOutPrepareHeader(h, hdr, 32) != 0 || !(hdr[4] & 2))
		return 0;
	if (waveOutUnprepareHeader(h, hdr, 32) != 0 || (hdr[4] & 2))
		return 0;
	if (waveOutPrepareHeader(h, 0, 32) != 11 || waveOutPrepareHeader(h, hdr, 4) != 11)
		return 0;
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
	if (waveOutGetErrorTextA(33, buf, sizeof buf) != 0)
		return 0;
	if (waveOutGetErrorTextA(500, buf, sizeof buf) != 9 || midiOutGetErrorTextA(500, buf, sizeof buf) != 9)
		return 0;
	if (waveOutGetErrorTextA(6, buf, 4) != 0 || buf[3] != 0)
		return 0;
	for (i = 0; buf[i]; i++)
		;
	return i == 3;
}

void __stdcall start(void)
{
	report("time", t_time());
	report("period", t_period());
	report("periodic", t_periodic());
	report("oneshot", t_oneshot());
	report("nodev", t_nodev());
	report("mci", t_mci());
	report("text", t_text());
	if (!failed)
		out("MM ALL OK\r\n");
	ExitProcess(failed);
}
