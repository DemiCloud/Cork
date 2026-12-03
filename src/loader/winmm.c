/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* WINMM built-ins (Windows 98 signatures).
 *
 * Limits:
 *  - No audio hardware path: wave, MIDI and MCI behave like a machine
 *    without a sound card (waveOutGetNumDevs == 0, open calls fail with
 *    MMSYSERR_NODRIVER, handle calls with MMSYSERR_INVALHANDLE).
 *  - timeGetTime derives from the BIOS tick counter (0040:006C, 18.2065 Hz),
 *    so its resolution is about 55 ms. KERNEL32 has no GetTickCount yet; when
 *    it gets one it should use the same clock.
 *  - timeSetEvent supports TIME_CALLBACK_FUNCTION only, 16 timers. Callbacks
 *    run on a helper thread created at the first timeSetEvent that busy-polls
 *    (yielding) and exits when no timers remain. Timer accuracy is bounded by
 *    the clock resolution above; the resolution argument is ignored.
 */
#include "k32.h"
#include "util.h"

#define STD __attribute__((stdcall))

enum {
	MMSYSERR_NOERROR = 0, MMSYSERR_BADERRNUM = 9, MMSYSERR_NODRIVER = 6,
	MMSYSERR_INVALHANDLE = 5, MMSYSERR_INVALPARAM = 11, MMSYSERR_LASTERROR = 20,
	TIMERR_NOCANDO = 97,
	WHDR_PREPARED = 2, WAVE_FORMAT_QUERY = 0x20,
	TIME_PERIODIC = 1, TIME_CBTYPE = 0x30,
	MCIERR_INVALID_DEVICE_ID = 257, MCIERR_UNRECOGNIZED_COMMAND = 261,
	MCIERR_INVALID_DEVICE_NAME = 263, MCIERR_CANNOT_LOAD_DRIVER = 266,
	MCIERR_MISSING_COMMAND_STRING = 267
};

void *CreateThread(void *attr, unsigned long stack, unsigned long (STD *start)(void *),
		   void *param, unsigned long flags, unsigned long *tid) STD;

/* ---- time ---- */

STD unsigned timeGetTime(void)
{
	unsigned t = *(volatile unsigned *)0x46c;
	/* ms = t * 54.925; split so the multiply cannot overflow */
	return (t / 1000) * 54925 + (t % 1000) * 54925 / 1000;
}

STD unsigned timeBeginPeriod(unsigned period)
{
	return period ? 0 : TIMERR_NOCANDO;
}

STD unsigned timeEndPeriod(unsigned period)
{
	return period ? 0 : TIMERR_NOCANDO;
}

#define MAX_TIMERS 16

typedef void (STD *timecb)(unsigned id, unsigned msg, unsigned user, unsigned dw1, unsigned dw2);

static struct {
	unsigned id, delay, next, user, periodic;
	timecb cb;
} timers[MAX_TIMERS];
static unsigned next_id = 1;
static int thread_running;

static int timers_left(void)
{
	int i;
	for (i = 0; i < MAX_TIMERS; i++)
		if (timers[i].id)
			return 1;
	return 0;
}

static void winmm_poll(void)
{
	int i;
	unsigned now = timeGetTime();
	for (i = 0; i < MAX_TIMERS; i++) {
		unsigned id = timers[i].id, user, delay;
		timecb cb;
		if (!id || (int)(now - timers[i].next) < 0)
			continue;
		cb = timers[i].cb;
		user = timers[i].user;
		delay = timers[i].delay;
		if (timers[i].periodic) {
			timers[i].next += delay;
			if ((int)(now - timers[i].next) >= 0)
				timers[i].next = now + delay;
		} else {
			timers[i].id = 0;
		}
		cb(id, 0, user, 0, 0);
	}
}

static unsigned long STD timer_thread(void *p)
{
	(void)p;
	for (;;) {
		winmm_poll();
		if (!timers_left()) {
			thread_running = 0;
			return 0;
		}
		thr_yield();
	}
}

STD unsigned timeSetEvent(unsigned delay, unsigned res, timecb cb, unsigned user, unsigned flags)
{
	int i;
	(void)res;
	if (!cb || (flags & TIME_CBTYPE))
		return 0;
	for (i = 0; i < MAX_TIMERS && timers[i].id; i++)
		;
	if (i == MAX_TIMERS)
		return 0;
	if (delay == 0)
		delay = 1;
	timers[i].delay = delay;
	timers[i].next = timeGetTime() + delay;
	timers[i].user = user;
	timers[i].periodic = flags & TIME_PERIODIC;
	timers[i].cb = cb;
	timers[i].id = next_id;
	next_id = next_id + 1 ? next_id + 1 : 1;
	if (!thread_running) {
		thread_running = 1;
		if (!CreateThread(0, 0, timer_thread, 0, 0, 0)) {
			thread_running = 0;
			timers[i].id = 0;
			return 0;
		}
	}
	return timers[i].id;
}

STD unsigned timeKillEvent(unsigned id)
{
	int i;
	for (i = 0; id && i < MAX_TIMERS; i++)
		if (timers[i].id == id) {
			timers[i].id = 0;
			return 0;
		}
	return MMSYSERR_INVALPARAM;
}

/* ---- error text ---- */

static unsigned put_text(char *buf, unsigned len, const char *s)
{
	unsigned n = strlen(s);
	if (!buf || !len)
		return MMSYSERR_NOERROR;
	if (n > len - 1)
		n = len - 1;
	memcpy(buf, s, n);
	buf[n] = 0;
	return MMSYSERR_NOERROR;
}

static const char *mm_text(unsigned err)
{
	switch (err) {
	case 0: return "No error";
	case 1: return "Unspecified error";
	case 2: return "Bad device ID";
	case 4: return "No driver";
	case 5: return "Invalid handle";
	case 6: return "No audio device available";
	case 7: return "Out of memory";
	case 11: return "Invalid parameter";
	default: return "Multimedia error";
	}
}

static unsigned err_text(unsigned err, char *buf, unsigned len, unsigned lo, unsigned hi)
{
	if (err > MMSYSERR_LASTERROR && (err < lo || err > hi))
		return MMSYSERR_BADERRNUM;
	if (buf && len)
		buf[0] = 0;
	return put_text(buf, len, mm_text(err));
}

STD unsigned waveOutGetErrorTextA(unsigned err, char *buf, unsigned len)
{
	return err_text(err, buf, len, 32, 35);
}

STD unsigned midiOutGetErrorTextA(unsigned err, char *buf, unsigned len)
{
	return err_text(err, buf, len, 64, 71);
}

/* ---- wave out: no device ---- */

STD unsigned waveOutGetNumDevs(void)
{
	return 0;
}

STD unsigned waveOutOpen(void **phwo, unsigned dev, const void *fmt, unsigned cb, unsigned inst,
			 unsigned flags)
{
	(void)dev; (void)fmt; (void)cb; (void)inst;
	if (phwo && !(flags & WAVE_FORMAT_QUERY))
		*phwo = 0;
	return MMSYSERR_NODRIVER;
}

STD unsigned waveOutClose(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned waveOutPause(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned waveOutReset(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned waveOutGetPosition(void *h, void *mmt, unsigned size)
{
	(void)h; (void)mmt; (void)size;
	return MMSYSERR_INVALHANDLE;
}
STD unsigned waveOutWrite(void *h, void *hdr, unsigned size)
{
	(void)h; (void)hdr; (void)size;
	return MMSYSERR_INVALHANDLE;
}

/* WAVEHDR and MIDIHDR both keep dwFlags at offset 16. */
static unsigned hdr_flags(void *hdr, unsigned size, unsigned set, unsigned clear, int midi)
{
	unsigned *flags;
	int ok = midi ? (size == 48 || size == 64) : size == 32;
	if (!hdr || !ok)
		return MMSYSERR_INVALPARAM;
	flags = (unsigned *)((char *)hdr + 16);
	*flags = (*flags | set) & ~clear;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutPrepareHeader(void *h, void *hdr, unsigned size)
{
	(void)h;
	return hdr_flags(hdr, size, WHDR_PREPARED, 0, 0);
}

STD unsigned waveOutUnprepareHeader(void *h, void *hdr, unsigned size)
{
	(void)h;
	return hdr_flags(hdr, size, 0, WHDR_PREPARED, 0);
}

/* ---- MIDI: no device ---- */

STD unsigned midiOutPrepareHeader(void *h, void *hdr, unsigned size)
{
	(void)h;
	return hdr_flags(hdr, size, WHDR_PREPARED, 0, 1);
}

STD unsigned midiOutUnprepareHeader(void *h, void *hdr, unsigned size)
{
	(void)h;
	return hdr_flags(hdr, size, 0, WHDR_PREPARED, 1);
}

STD unsigned midiOutSetVolume(void *h, unsigned vol) { (void)h; (void)vol; return MMSYSERR_INVALHANDLE; }
STD unsigned midiOutShortMsg(void *h, unsigned msg) { (void)h; (void)msg; return MMSYSERR_INVALHANDLE; }

STD unsigned midiStreamOpen(void **phms, unsigned *dev, unsigned n, unsigned cb, unsigned inst,
			    unsigned flags)
{
	(void)dev; (void)n; (void)cb; (void)inst; (void)flags;
	if (phms)
		*phms = 0;
	return MMSYSERR_NODRIVER;
}

STD unsigned midiStreamClose(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned midiStreamPause(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned midiStreamRestart(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned midiStreamStop(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned midiStreamOut(void *h, void *hdr, unsigned size)
{
	(void)h; (void)hdr; (void)size;
	return MMSYSERR_INVALHANDLE;
}
STD unsigned midiStreamProperty(void *h, void *prop, unsigned flags)
{
	(void)h; (void)prop; (void)flags;
	return MMSYSERR_INVALHANDLE;
}

/* ---- MCI: no device ---- */

static int word_is(const char *s, const char *w)
{
	while (*w) {
		char c = *s++;
		if (c >= 'A' && c <= 'Z')
			c += 32;
		if (c != *w++)
			return 0;
	}
	return *s == 0 || *s == ' ' || *s == '\t';
}

STD unsigned mciSendStringA(const char *cmd, char *ret, unsigned len, void *hwnd)
{
	static const char *const verbs[] = {
		"close", "play", "stop", "pause", "resume", "seek", "status", "set",
		"record", "save", "info", "capability", "sysinfo", "break", 0
	};
	int i;
	(void)hwnd;
	if (ret && len)
		ret[0] = 0;
	while (cmd && (*cmd == ' ' || *cmd == '\t'))
		cmd++;
	if (!cmd || !*cmd)
		return MCIERR_MISSING_COMMAND_STRING;
	if (word_is(cmd, "open"))
		return MCIERR_CANNOT_LOAD_DRIVER;
	for (i = 0; verbs[i]; i++)
		if (word_is(cmd, verbs[i]))
			return MCIERR_INVALID_DEVICE_ID;
	return MCIERR_UNRECOGNIZED_COMMAND;
}

STD int mciGetErrorStringA(unsigned err, char *buf, unsigned len)
{
	const char *s;
	switch (err) {
	case MCIERR_INVALID_DEVICE_ID: s = "Invalid MCI device ID"; break;
	case MCIERR_UNRECOGNIZED_COMMAND: s = "Unknown command"; break;
	case MCIERR_INVALID_DEVICE_NAME: s = "Invalid device name"; break;
	case MCIERR_CANNOT_LOAD_DRIVER: s = "Cannot load driver"; break;
	case MCIERR_MISSING_COMMAND_STRING: s = "No command was specified"; break;
	default:
		if (err <= MMSYSERR_LASTERROR) {
			s = mm_text(err);
			break;
		}
		if (buf && len)
			buf[0] = 0;
		return 0;
	}
	put_text(buf, len, s);
	return 1;
}

#define E(n) { #n, (void *)n }
const struct k32_entry winmm_table[] = {
	E(mciGetErrorStringA), E(mciSendStringA), E(midiOutGetErrorTextA),
	E(midiOutPrepareHeader), E(midiOutSetVolume), E(midiOutShortMsg),
	E(midiOutUnprepareHeader), E(midiStreamClose), E(midiStreamOpen),
	E(midiStreamOut), E(midiStreamPause), E(midiStreamProperty),
	E(midiStreamRestart), E(midiStreamStop), E(timeBeginPeriod),
	E(timeEndPeriod), E(timeGetTime), E(timeKillEvent), E(timeSetEvent),
	E(waveOutClose), E(waveOutGetErrorTextA), E(waveOutGetNumDevs),
	E(waveOutGetPosition), E(waveOutOpen), E(waveOutPause),
	E(waveOutPrepareHeader), E(waveOutReset), E(waveOutUnprepareHeader),
	E(waveOutWrite),
	{ 0, 0 }
};
