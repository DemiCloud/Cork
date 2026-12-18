/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* WINMM built-ins (Windows 98 signatures).
 *
 * Limits:
 *  - waveOut is a virtual null device (one device, 8 handles): audio data is
 *    discarded but buffers complete at the real playback rate (computed from
 *    rate * channels * bits / 8, not from the caller's nAvgBytesPerSec). PCM
 *    only. Completion callbacks (WOM_DONE) run on the timer helper thread;
 *    OPEN/CLOSE run on the caller. CALLBACK_EVENT signals the event on
 *    OPEN, DONE and CLOSE; CALLBACK_THREAD posts a message
 *    with hwnd 0 to the one shared USER32 queue. Pitch/playback rate are only
 *    stored. MIDI and MCI behave like a machine without such devices
 *    (open calls fail with MMSYSERR_NODRIVER, handle calls with
 *    MMSYSERR_INVALHANDLE).
 *  - timeGetTime derives from the BIOS tick counter (0040:006C, 18.2065 Hz)
 *    refined with the PIT channel 0 count, giving about 1 ms resolution under
 *    DOSBox. KERNEL32 GetTickCount (k32_thread.c) calls it, so both use
 *    the same clock.
 *  - timeSetEvent supports TIME_CALLBACK_FUNCTION only, 16 timers. Callbacks
 *    run on a helper thread created at the first timeSetEvent (or playing
 *    wave buffer) that busy-polls (yielding) and exits when no timers remain
 *    and no wave device is playing. Timer accuracy is bounded by
 *    the clock resolution above; the resolution argument is ignored.
 */
#include "k32.h"
#include "irq.h"
#include "util.h"
#include "sb.h"
#include "dos.h"
#include "trace.h"

#define STD __attribute__((stdcall))
STD int SetEvent(void *);

enum {
	MMSYSERR_NOERROR = 0, MMSYSERR_BADERRNUM = 9, MMSYSERR_NODRIVER = 6,
	MMSYSERR_INVALHANDLE = 5, MMSYSERR_INVALPARAM = 11, MMSYSERR_LASTERROR = 20,
	TIMERR_NOCANDO = 97,
	WHDR_DONE = 1, WHDR_PREPARED = 2, WHDR_BEGINLOOP = 4, WHDR_ENDLOOP = 8,
	WHDR_INQUEUE = 0x10, WAVE_FORMAT_QUERY = 1,
	MMSYSERR_BADDEVICEID = 2, MMSYSERR_NOMEM = 7, MMSYSERR_NOTSUPPORTED = 8,
	WAVERR_BADFORMAT = 32, WAVERR_STILLPLAYING = 33, WAVERR_UNPREPARED = 34,
	WAVERR_SYNC = 35,
	TIME_PERIODIC = 1, TIME_CBTYPE = 0x30,
	MCIERR_INVALID_DEVICE_ID = 257, MCIERR_UNRECOGNIZED_COMMAND = 261,
	MCIERR_INVALID_DEVICE_NAME = 263, MCIERR_CANNOT_LOAD_DRIVER = 266,
	MCIERR_MISSING_COMMAND_STRING = 267
};

void *CreateThread(void *attr, unsigned long stack, unsigned long (STD *start)(void *),
		   void *param, unsigned long flags, unsigned long *tid) STD;

/* ---- time ---- */

static unsigned char inb40(unsigned short port)
{
	unsigned char v;
	__asm__ volatile ("inb %1, %0" : "=a"(v) : "Nd"(port));
	return v;
}

STD unsigned timeGetTime(void);

/* MMTIME: wType = TIME_MS (1), then the millisecond count */
STD unsigned timeGetSystemTime(unsigned *mmt, unsigned size)
{
	if (!mmt || size < 8)
		return 11;		/* MMSYSERR_INVALPARAM */
	mmt[0] = 1;
	mmt[1] = timeGetTime();
	return 0;
}

STD unsigned timeGetTime(void)
{
	static unsigned last, base_ms, base_ticks;
	static int based;
	unsigned t, t2, count, el, ms;
	/* Once the RTC tick (1024 Hz) runs, advance from it: reading the PIT
	 * costs port I/O and games spin on this call. Re-based on first use so
	 * the clock stays continuous. */
	if (based && irq_running()) {
		ms = base_ms + (irq_ticks - base_ticks) * 125 / 128;
		if ((int)(ms - last) < 0 && last - ms < 1000)
			ms = last;
		goto done;
	}
	/* BIOS tick count refined with the PIT channel 0 down-counter (reload
	 * 65536, the BIOS default). Re-read until no tick fires between the
	 * reads. DOSBox models mode 3 as one full down-ramp per tick
	 * (timer.cpp, read_latch case 3); real hardware ramps twice, so this is
	 * DOSBox-specific. */
	do {
		t = *(volatile unsigned *)0x46c;
		__asm__ volatile ("outb %0, %1" : : "a"((unsigned char)0), "Nd"((unsigned short)0x43));
		count = inb40(0x40);
		count |= (unsigned)inb40(0x40) << 8;
		t2 = *(volatile unsigned *)0x46c;
	} while (t != t2);
	el = (65536 - count) & 0xFFFF;
	/* ms = t * 54.925 + el * 54.925 / 65536; split so nothing overflows */
	ms = (t / 1000) * 54925 + (t % 1000) * 54925 / 1000 + el * 54925 / 65536 / 1000;
	/* a tick whose IRQ is still pending would step back; stay monotonic */
	if ((int)(ms - last) < 0 && last - ms < 1000)
		ms = last;
	/* A file read always takes at least a millisecond on real hardware, but
	 * is instantaneous in emulated time; games divide by the elapsed time
	 * of a read (Antara: bytes * 1000 / ms), so never report zero across one. */
	if (irq_running()) {
		based = 1;
		base_ms = ms;
		base_ticks = irq_ticks;
	}
done:
	if (k32_io_pending) {
		k32_io_pending = 0;
		if (ms == last)
			ms = last + 1;
	}
	last = ms;
	return ms;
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
static int wave_busy(void);
static void wave_poll(void);
#include "dsound.h"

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
		wave_poll();
		if (!timers_left() && !wave_busy()) {
			thread_running = 0;
			return 0;
		}
		thr_yield();
	}
}

static int ensure_thread(void)
{
	if (!thread_running) {
		thread_running = 1;
		if (!CreateThread(0, 0, timer_thread, 0, 0, 0)) {
			thread_running = 0;
			return 0;
		}
	}
	return 1;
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
	if (!ensure_thread()) {
		timers[i].id = 0;
		return 0;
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
	case 32: return "The specified format is not supported or cannot be translated";
	case 33: return "The wave header is still queued; reset the device and try again";
	case 34: return "The wave header has not been prepared";
	case 35: return "The device is synchronous and cannot be used here";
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

/* ---- wave out: virtual null device ---- */

#define MAX_WDEV 8
#define MAX_WQ 64
#define CB_TYPEMASK 0x70000
#define CB_WINDOW 0x10000
#define CB_THREAD 0x20000
#define CB_FUNCTION 0x30000
#define CB_EVENT 0x50000
#define WOM_OPEN 0x3BB
#define WOM_CLOSE 0x3BC
#define WOM_DONE 0x3BD
#define TIME_MS 1
#define TIME_SAMPLES 2
#define TIME_BYTES 4

struct whdr {		/* WAVEHDR */
	char *data;
	unsigned len, recorded, user, flags, loops, next, reserved;
};

typedef void (STD *wavecb)(unsigned hwo, unsigned msg, unsigned inst, unsigned p1, unsigned p2);

struct wdev {
	int used;
	unsigned rate, align, avg, cbtype, cb, inst;
	unsigned ch, bits, srcfp;	/* format; fixed-point source remainder while mixing */
	struct whdr *pend[MAX_WQ];	/* consumed by the mixer, not yet played (SB path) */
	unsigned due[MAX_WQ];		/* ring frame at which each finishes */
	int npend;
	struct whdr *q[MAX_WQ];
	unsigned rem[MAX_WQ];
	int n;			/* queued headers, finished ones included */
	int cur;		/* index being played */
	int nfin;		/* finished entries at the front awaiting completion */
	int entered;		/* cur has been entered (loop start noted) */
	int loop_idx;		/* index of the BEGINLOOP header while looping, else -1 */
	unsigned loop_left;
	int paused;
	unsigned last, frac, credit;	/* pacing: last step time, ms*avg remainder, bytes owed */
	unsigned pos;		/* bytes played since open/reset */
	unsigned pitch, prate;
};

static struct wdev wdevs[MAX_WDEV];
static int defer_done;		/* SB path: leave completion to wave_deliver */
static unsigned char *stage;	/* when set, wave_step copies consumed bytes here */
static unsigned stage_got;
static unsigned wave_volume = 0xFFFFFFFFu;

static struct wdev *wdev_of(void *h)
{
	struct wdev *d = h;
	if (d >= wdevs && d < wdevs + MAX_WDEV && ((unsigned)d - (unsigned)wdevs) % sizeof *d == 0 &&
	    d->used)
		return d;
	return 0;
}

static void wave_notify(struct wdev *d, unsigned msg, struct whdr *h)
{
	switch (d->cbtype) {
	case CB_FUNCTION:
		((wavecb)d->cb)((unsigned)d, msg, d->inst, (unsigned)h, 0);
		break;
	case CB_WINDOW:
		u32_post((void *)d->cb, msg, (unsigned)d, (long)h);
		break;
	case CB_THREAD:
		u32_post(0, msg, (unsigned)d, (long)h);
		break;
	case CB_EVENT:
		SetEvent((void *)d->cb);	/* every notification, as Windows does */
		break;
	default:	/* CALLBACK_NULL */
		break;
	}
}

/* Advance one device. Returns 0 when idle, 1 on progress, 2 when a header
 * completed (*done). All state is consistent before the caller notifies. */
static int wave_step(struct wdev *d, unsigned now, struct whdr **done)
{
	unsigned dt, tot, take;
	struct whdr *h;
	int i;

	if (d->nfin > 0) {
		h = d->q[0];
		for (i = 1; i < d->n; i++) {
			d->q[i - 1] = d->q[i];
			d->rem[i - 1] = d->rem[i];
		}
		d->n--;
		d->nfin--;
		d->cur--;
		if (!defer_done)
			h->flags = (h->flags & ~WHDR_INQUEUE) | WHDR_DONE;
		*done = h;
		return 2;
	}
	if (d->paused || d->cur >= d->n) {
		d->credit = 0;
		return 0;
	}
	dt = now - d->last;
	if ((int)dt < 0)
		dt = 0;
	if (dt > 1000) {
		dt = 1000;
		d->last += 1000;
	} else {
		d->last = now;
	}
	tot = dt * d->avg + d->frac;
	d->credit += tot / 1000;
	d->frac = tot % 1000;
	if (!d->entered) {
		h = d->q[d->cur];
		if ((h->flags & WHDR_BEGINLOOP) && d->loop_idx < 0) {
			d->loop_idx = d->cur;
			d->loop_left = h->loops;
		}
		d->entered = 1;
	}
	take = d->credit < d->rem[d->cur] ? d->credit : d->rem[d->cur];
	if (stage) {
		memcpy(stage + stage_got, d->q[d->cur]->data + (d->q[d->cur]->len - d->rem[d->cur]), take);
		stage_got += take;
	}
	d->rem[d->cur] -= take;
	d->credit -= take;
	d->pos += take;
	if (d->rem[d->cur])
		return 0;
	h = d->q[d->cur];
	if ((h->flags & WHDR_ENDLOOP) && d->loop_idx >= 0 && d->loop_left > 1) {
		d->loop_left--;
		for (i = d->loop_idx; i <= d->cur; i++)
			d->rem[i] = d->q[i]->len;
		d->cur = d->loop_idx;
		return 1;
	}
	if ((h->flags & WHDR_ENDLOOP) && d->loop_idx >= 0)
		d->loop_idx = -1;
	d->nfin = d->cur + 1;
	d->cur = d->nfin;
	d->entered = 0;
	return 1;
}

static void wave_run(struct wdev *d, unsigned now)
{
	struct whdr *done;
	int r;
	while (d->used && (r = wave_step(d, now, &done)) != 0)
		if (r == 2)
			wave_notify(d, WOM_DONE, done);
}

/* ---- mixing into the SB16 ring ---- */
#define MIX_CHUNK 256		/* output frames per step */
#define MIX_AHEAD 2048		/* keep this many frames queued ahead of the DAC */
static unsigned mixed, idle_frames;

static void mix_chunk(void)
{
	static unsigned char buf[2400];	/* <= 559 source frames of <= 4 bytes */
	static int acc[MIX_CHUNK * 2];
	short *out = sb_ring() + (mixed % SB_RING) * 2;
	struct whdr *done;
	int i, j, r, busy = 0;

	memset(acc, 0, sizeof acc);
	for (i = 0; i < MAX_WDEV; i++) {
		struct wdev *d = &wdevs[i];
		unsigned nsrc, got;
		if (!d->used || d->paused)
			continue;
		if (d->cur >= d->n && !d->nfin)
			continue;
		busy = 1;
		d->srcfp += MIX_CHUNK * d->rate;
		nsrc = d->srcfp / SB_RATE;
		d->srcfp %= SB_RATE;
		if (!nsrc)
			continue;
		stage = buf;
		stage_got = 0;
		defer_done = 1;
		d->credit = nsrc * d->align;
		d->frac = 0;
		d->last = timeGetTime();
		while (d->used && (r = wave_step(d, d->last, &done)) != 0)
			if (r == 2 && d->npend < MAX_WQ) {
				d->pend[d->npend] = done;
				d->due[d->npend++] = mixed + MIX_CHUNK;
			}
		stage = 0;
		defer_done = 0;
		if (!d->used)
			continue;
		got = stage_got / d->align;
		for (j = 0; j < MIX_CHUNK; j++) {
			unsigned s = (j * nsrc) / MIX_CHUNK;
			const unsigned char *p;
			int l, rr;
			if (s >= got)
				break;
			p = buf + s * d->align;
			if (d->bits == 16) {
				l = ((const short *)p)[0];
				rr = d->ch == 2 ? ((const short *)p)[1] : l;
			} else {
				l = (p[0] - 128) << 8;
				rr = d->ch == 2 ? (p[1] - 128) << 8 : l;
			}
			acc[2 * j] += l;
			acc[2 * j + 1] += rr;
		}
	}
	if (ds_mix(acc, MIX_CHUNK, SB_RATE))
		busy = 1;
	if (trace_on) {
		static int loud, top;
		int pk = 0;
		for (j = 0; j < MIX_CHUNK * 2; j++) {
			int v = acc[j] < 0 ? -acc[j] : acc[j];
			if (v > pk) pk = v;
		}
		if ((pk > 0) != loud || pk > top * 2) {
			if (pk > top) top = pk;
			loud = pk > 0;
			trace_flush();
			dos_puts(loud ? "MIX sound on peak " : "MIX silent ");
			put_hex(pk);
			dos_puts("\r\n");
		}
	}
	for (j = 0; j < MIX_CHUNK * 2; j++) {
		int v = acc[j];
		out[j] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
	}
	mixed += MIX_CHUNK;
	idle_frames = busy ? 0 : idle_frames + MIX_CHUNK;
}

/* Complete headers whose audio the DAC has played (all of them if flush). */
static void wave_deliver(unsigned played, int flush)
{
	int i, k;
	for (i = 0; i < MAX_WDEV; i++) {
		struct wdev *d = &wdevs[i];
		while (d->used && d->npend && (flush || (int)(d->due[0] - played) <= 0)) {
			struct whdr *h = d->pend[0];
			for (k = 1; k < d->npend; k++) {
				d->pend[k - 1] = d->pend[k];
				d->due[k - 1] = d->due[k];
			}
			d->npend--;
			h->flags = (h->flags & ~WHDR_INQUEUE) | WHDR_DONE;
			wave_notify(d, WOM_DONE, h);
		}
	}
}

static int ring_dumped;
static int polls;

static void sb_poll(void)
{
	unsigned played = sb_played();
	int guard = 0;
	if ((int)(mixed - played) < 0) {	/* underrun: skip what was lost */
		if (trace_on) {
			trace_flush();
			dos_puts("MIX underrun\r\n");
		}
		mixed = (played + MIX_CHUNK - 1) / MIX_CHUNK * MIX_CHUNK;
	}
	if (trace_on && polls < 40) {
		polls++;
		trace_flush();
		dos_puts("POLL played ");
		put_hex(played);
		dos_puts(" mixed ");
		put_hex(mixed);
		dos_puts("\r\n");
	}
	while (mixed - played < MIX_AHEAD && guard++ < 16)
		mix_chunk();
	if (trace_on && !ring_dumped && mixed > 30000) {
		short *r = sb_ring() + ((mixed - 1024) % SB_RING) * 2;
		int k;
		ring_dumped = 1;
		trace_flush();
		dos_puts("RING");
		for (k = 0; k < 200; k++) {
			dos_puts(" ");
			put_hex((unsigned short)r[k * 2]);
		}
		dos_puts("\r\n");
	}
	wave_deliver(played, 0);
	if (idle_frames >= SB_RING) {		/* ring is all silence: stop the DSP */
		wave_deliver(played, 1);
		sb_stop();
		idle_frames = 0;
	}
}

static int wave_any(void)
{
	int i;
	if (ds_active())
		return 1;
	for (i = 0; i < MAX_WDEV; i++)
		if (wdevs[i].used && wdevs[i].n && !wdevs[i].paused)
			return 1;
	return 0;
}

/* Plays through the SB16 when there is one; else completion is timed. */
static void wave_poll(void)
{
	int i;
	unsigned now = timeGetTime();
	if (!sb_running() && wave_any() && sb_start()) {
		mixed = 0;
		polls = 0;
		idle_frames = 0;
		for (i = 0; i < MAX_WDEV; i++)
			wdevs[i].srcfp = 0;
	}
	if (sb_running()) {
		sb_poll();
		return;
	}
	for (i = 0; i < MAX_WDEV; i++)
		if (wdevs[i].used)
			wave_run(&wdevs[i], now);
}

static int wave_busy(void)
{
	int i;
	if (sb_running() || ds_active())
		return 1;
	for (i = 0; i < MAX_WDEV; i++)
		if (wdevs[i].used && wdevs[i].n && !wdevs[i].paused)
			return 1;
	return 0;
}

/* DSOUND.dll calls this when a buffer starts playing. */
void wave_kick(void)
{
	ensure_thread();
}

STD unsigned waveOutGetNumDevs(void)
{
	return 1;
}

static unsigned wave_ids(unsigned id)
{
	return id == 0 || id == 0xFFFFFFFFu || wdev_of((void *)id) ? MMSYSERR_NOERROR : MMSYSERR_BADDEVICEID;
}

STD unsigned waveOutGetDevCapsA(unsigned id, void *caps, unsigned size)
{
	unsigned char c[52];
	static const char name[] = "Virtual Audio Device";
	unsigned i, e;
	if (!caps || !size)
		return MMSYSERR_INVALPARAM;
	if ((e = wave_ids(id)) != 0)
		return e;
	memset(c, 0, sizeof c);
	*(unsigned short *)(c + 0) = 0xFFFF;		/* wMid */
	*(unsigned short *)(c + 2) = 0xFFFF;		/* wPid */
	*(unsigned *)(c + 4) = 0x0100;			/* vDriverVersion */
	for (i = 0; name[i]; i++)
		c[8 + i] = name[i];
	*(unsigned *)(c + 40) = 0xFFF;			/* 11.025/22.05/44.1 kHz, M/S, 8/16 bit */
	*(unsigned short *)(c + 44) = 2;		/* wChannels */
	*(unsigned *)(c + 48) = 1 | 2 | 4 | 8 | 0x20;	/* pitch, rate, volume, LR volume, sample accurate */
	memcpy(caps, c, size < sizeof c ? size : sizeof c);
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutOpen(void **phwo, unsigned dev, const void *fmt, unsigned cb, unsigned inst,
			 unsigned flags)
{
	const unsigned char *f = fmt;
	unsigned rate, ch, bits, type = flags & CB_TYPEMASK;
	struct wdev *d = 0;
	int i;

	if (dev != 0 && dev != 0xFFFFFFFFu)
		return MMSYSERR_BADDEVICEID;
	if (!fmt || (!phwo && !(flags & WAVE_FORMAT_QUERY)))
		return MMSYSERR_INVALPARAM;
	if (type != 0 && type != CB_WINDOW && type != CB_THREAD && type != CB_FUNCTION &&
	    type != CB_EVENT)
		return MMSYSERR_INVALPARAM;
	if (type != 0 && !cb)
		return MMSYSERR_INVALPARAM;
	ch = *(const unsigned short *)(f + 2);
	rate = *(const unsigned *)(f + 4);
	bits = *(const unsigned short *)(f + 14);
	if (*(const unsigned short *)f != 1 || (ch != 1 && ch != 2) || (bits != 8 && bits != 16) ||
	    rate < 5000 || rate > 48000)
		return WAVERR_BADFORMAT;
	if (flags & WAVE_FORMAT_QUERY)
		return MMSYSERR_NOERROR;
	for (i = 0; i < MAX_WDEV; i++)
		if (!wdevs[i].used) {
			d = &wdevs[i];
			break;
		}
	if (!d)
		return MMSYSERR_NOMEM;
	memset(d, 0, sizeof *d);
	d->used = 1;
	d->rate = rate;
	d->ch = ch;
	d->bits = bits;
	d->align = ch * bits / 8;
	d->avg = rate * d->align;
	d->cbtype = type;
	d->cb = cb;
	d->inst = inst;
	d->loop_idx = -1;
	d->pitch = d->prate = 0x10000;
	*phwo = d;
	wave_notify(d, WOM_OPEN, 0);
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutClose(void *h)
{
	struct wdev *d = wdev_of(h);
	if (!d)
		return MMSYSERR_INVALHANDLE;
	if (d->n || d->npend)
		return WAVERR_STILLPLAYING;
	d->used = 0;
	wave_notify(d, WOM_CLOSE, 0);
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutPause(void *h)
{
	struct wdev *d = wdev_of(h);
	if (!d)
		return MMSYSERR_INVALHANDLE;
	wave_run(d, timeGetTime());
	if (d->used)
		d->paused = 1;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutRestart(void *h)
{
	struct wdev *d = wdev_of(h);
	if (!d)
		return MMSYSERR_INVALHANDLE;
	if (d->paused) {
		d->paused = 0;
		d->last = timeGetTime();
		d->frac = 0;
		if (d->n && !ensure_thread())
			return MMSYSERR_NOMEM;
	}
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutReset(void *h)
{
	struct wdev *d = wdev_of(h);
	if (!d)
		return MMSYSERR_INVALHANDLE;
	d->paused = 0;
	d->pos = 0;
	d->cur = d->nfin = d->entered = 0;
	d->loop_idx = -1;
	d->credit = d->frac = 0;
	while (d->used && d->npend) {
		struct whdr *q = d->pend[0];
		int k;
		for (k = 1; k < d->npend; k++)
			d->pend[k - 1] = d->pend[k];
		d->npend--;
		q->flags = (q->flags & ~WHDR_INQUEUE) | WHDR_DONE;
		wave_notify(d, WOM_DONE, q);
	}
	while (d->used && d->n) {
		struct whdr *q = d->q[0];
		int i;
		for (i = 1; i < d->n; i++) {
			d->q[i - 1] = d->q[i];
			d->rem[i - 1] = d->rem[i];
		}
		d->n--;
		q->flags = (q->flags & ~WHDR_INQUEUE) | WHDR_DONE;
		wave_notify(d, WOM_DONE, q);
	}
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutBreakLoop(void *h)
{
	struct wdev *d = wdev_of(h);
	if (!d)
		return MMSYSERR_INVALHANDLE;
	if (d->loop_idx >= 0)
		d->loop_left = 1;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutGetPosition(void *h, void *mmt, unsigned size)
{
	struct wdev *d = wdev_of(h);
	unsigned *t = mmt, bytes, type;
	if (!d)
		return MMSYSERR_INVALHANDLE;
	if (!mmt || size < 8)
		return MMSYSERR_INVALPARAM;
	bytes = d->pos;
	if (!sb_running() && !d->paused && d->cur < d->n && !d->nfin) {
		/* data owed since the helper last ran, bounded by the current buffer */
		unsigned dt = timeGetTime() - d->last, est;
		if ((int)dt < 0 || dt > 1000)
			dt = 0;
		est = d->credit + (dt * d->avg + d->frac) / 1000;
		bytes += est < d->rem[d->cur] ? est : d->rem[d->cur];
	}
	type = t[0];
	if (type == TIME_MS)
		t[1] = (bytes / d->avg) * 1000 + (bytes % d->avg) * 1000 / d->avg;
	else if (type == TIME_SAMPLES)
		t[1] = bytes / d->align;
	else {
		t[0] = TIME_BYTES;
		t[1] = bytes;
	}
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutWrite(void *h, void *hdr, unsigned size)
{
	struct wdev *d = wdev_of(h);
	struct whdr *w = hdr;
	if (!d)
		return MMSYSERR_INVALHANDLE;
	if (!hdr || size != 32)
		return MMSYSERR_INVALPARAM;
	if (!(w->flags & WHDR_PREPARED))
		return WAVERR_UNPREPARED;
	if (w->flags & WHDR_INQUEUE)
		return WAVERR_STILLPLAYING;
	if (d->n >= MAX_WQ)
		return MMSYSERR_NOMEM;
	if (!d->paused && !ensure_thread())
		return MMSYSERR_NOMEM;
	if (d->n == 0) {
		d->last = timeGetTime();
		d->frac = d->credit = 0;
	}
	w->flags = (w->flags | WHDR_INQUEUE) & ~WHDR_DONE;
	w->recorded = 0;
	d->q[d->n] = w;
	d->rem[d->n] = w->len;
	d->n++;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutPrepareHeader(void *h, void *hdr, unsigned size)
{
	if (!wdev_of(h))
		return MMSYSERR_INVALHANDLE;
	return hdr_flags(hdr, size, WHDR_PREPARED, WHDR_DONE, 0);
}

STD unsigned waveOutUnprepareHeader(void *h, void *hdr, unsigned size)
{
	if (!wdev_of(h))
		return MMSYSERR_INVALHANDLE;
	if (hdr && size == 32 && (((struct whdr *)hdr)->flags & WHDR_INQUEUE))
		return WAVERR_STILLPLAYING;
	return hdr_flags(hdr, size, 0, WHDR_PREPARED | WHDR_DONE, 0);
}

/* A device id (0, WAVE_MAPPER) addresses the device-wide setting. */
STD unsigned waveOutGetVolume(void *h, unsigned *vol)
{
	unsigned e = wave_ids((unsigned)h);
	if (e)
		return e;
	if (!vol)
		return MMSYSERR_INVALPARAM;
	*vol = wave_volume;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutSetVolume(void *h, unsigned vol)
{
	unsigned e = wave_ids((unsigned)h);
	if (e)
		return e;
	wave_volume = vol;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutGetID(void *h, unsigned *id)
{
	if (!wdev_of(h))
		return MMSYSERR_INVALHANDLE;
	if (!id)
		return MMSYSERR_INVALPARAM;
	*id = 0;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutGetPitch(void *h, unsigned *v)
{
	struct wdev *d = wdev_of(h);
	if (!d)
		return MMSYSERR_INVALHANDLE;
	if (!v)
		return MMSYSERR_INVALPARAM;
	*v = d->pitch;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutSetPitch(void *h, unsigned v)
{
	struct wdev *d = wdev_of(h);
	if (!d)
		return MMSYSERR_INVALHANDLE;
	d->pitch = v;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutGetPlaybackRate(void *h, unsigned *v)
{
	struct wdev *d = wdev_of(h);
	if (!d)
		return MMSYSERR_INVALHANDLE;
	if (!v)
		return MMSYSERR_INVALPARAM;
	*v = d->prate;
	return MMSYSERR_NOERROR;
}

STD unsigned waveOutSetPlaybackRate(void *h, unsigned v)
{
	struct wdev *d = wdev_of(h);
	if (!d)
		return MMSYSERR_INVALHANDLE;
	d->prate = v;
	return MMSYSERR_NOERROR;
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

STD unsigned mciSendCommandA(unsigned id, unsigned msg, unsigned flags, unsigned param)
{
	(void)id; (void)msg; (void)flags; (void)param;
	return MCIERR_INVALID_DEVICE_ID;
}

STD int PlaySoundA(const char *name, void *hmod, unsigned flags)
{
	(void)name; (void)hmod; (void)flags;
	return 1;
}

STD int sndPlaySoundA(const char *name, unsigned flags)
{
	(void)name; (void)flags;
	return 1;
}

STD unsigned timeGetDevCaps(unsigned *caps, unsigned size)
{
	if (!caps || size < 8)
		return MMSYSERR_INVALPARAM;
	caps[0] = 1;		/* wPeriodMin */
	caps[1] = 1000000;	/* wPeriodMax */
	return MMSYSERR_NOERROR;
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

/* no joystick, aux, MIDI-out, mixer or wave-in devices */
STD unsigned joyGetNumDevs(void) { return 0; }
STD unsigned auxGetNumDevs(void) { return 0; }
STD unsigned joyGetDevCapsA(unsigned id, void *caps, unsigned size) { (void)id; (void)caps; (void)size; return MMSYSERR_NODRIVER; }
STD unsigned joyGetPos(unsigned id, void *info) { (void)id; (void)info; return 167; /* JOYERR_UNPLUGGED */ }
STD unsigned joyGetPosEx(unsigned id, void *info) { (void)id; (void)info; return 167; }
STD unsigned auxGetDevCapsA(unsigned id, void *caps, unsigned size) { (void)id; (void)caps; (void)size; return MMSYSERR_BADDEVICEID; }
STD unsigned midiOutOpen(void **ph, unsigned dev, unsigned cb, unsigned inst, unsigned flags) { (void)ph; (void)dev; (void)cb; (void)inst; (void)flags; return MMSYSERR_NODRIVER; }
STD unsigned mixerOpen(void **ph, unsigned id, unsigned cb, unsigned inst, unsigned flags) { (void)ph; (void)id; (void)cb; (void)inst; (void)flags; return MMSYSERR_NODRIVER; }
STD unsigned waveInOpen(void **ph, unsigned dev, const void *fmt, unsigned cb, unsigned inst, unsigned flags) { (void)ph; (void)dev; (void)fmt; (void)cb; (void)inst; (void)flags; return MMSYSERR_NODRIVER; }
STD unsigned midiOutGetNumDevs(void) { return 0; }
STD unsigned midiOutGetDevCapsA(unsigned id, void *caps, unsigned size) { (void)id; (void)caps; (void)size; return MMSYSERR_BADDEVICEID; }
STD unsigned midiOutClose(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned midiOutLongMsg(void *h, void *hdr, unsigned size) { (void)h; (void)hdr; (void)size; return MMSYSERR_INVALHANDLE; }
STD unsigned mixerClose(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned mixerGetDevCapsA(unsigned id, void *caps, unsigned size) { (void)id; (void)caps; (void)size; return MMSYSERR_INVALHANDLE; }
STD unsigned mixerGetLineInfoA(void *h, void *li, unsigned flags) { (void)h; (void)li; (void)flags; return MMSYSERR_INVALHANDLE; }
STD unsigned mixerGetLineControlsA(void *h, void *lc, unsigned flags) { (void)h; (void)lc; (void)flags; return MMSYSERR_INVALHANDLE; }
STD unsigned mixerGetControlDetailsA(void *h, void *cd, unsigned flags) { (void)h; (void)cd; (void)flags; return MMSYSERR_INVALHANDLE; }
STD unsigned mixerSetControlDetailsA(void *h, void *cd, unsigned flags) { (void)h; (void)cd; (void)flags; return MMSYSERR_INVALHANDLE; }
STD unsigned waveInClose(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned waveInStart(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }
STD unsigned waveInStop(void *h) { (void)h; return MMSYSERR_INVALHANDLE; }

#define E(n) { #n, (void *)n }
/* ---- mmio: plain files only (no RIFF, no buffering, no custom IOProcs) ---- */
STD void *CreateFileA(const char *name, unsigned long access, unsigned long share,
		      void *sa, unsigned long disp, unsigned long flags, void *tmpl);
STD int ReadFile(void *h, void *buf, unsigned long n, unsigned long *got, void *ovl);
STD int WriteFile(void *h, const void *buf, unsigned long n, unsigned long *got, void *ovl);
STD int CloseHandle(void *h);
STD unsigned long SetFilePointer(void *h, long lo, long *hi, unsigned long method);
STD int DeleteFileA(const char *name);

#define MMIO_MAX 16
static void *mmio_h[MMIO_MAX];

STD void *mmioOpenA(const char *name, unsigned *info, unsigned flags)
{
	unsigned long acc, disp = 3;	/* OPEN_EXISTING */
	void *h;
	unsigned i;

	if (info)
		info[3] = 0;		/* MMIOINFO.wErrorRet */
	if (!name || !*name) {
		if (info)
			info[3] = 265;	/* MMIOERR_FILENOTFOUND: no memory/IOProc files */
		return 0;
	}
	if (flags & 0x2000)		/* MMIO_DELETE */
		return (void *)(unsigned long)(DeleteFileA(name) ? 1 : 0);
	if (flags & 0x4000) {		/* MMIO_EXIST */
		h = CreateFileA(name, 0x80000000u, 3, 0, 3, 0, 0);
		if (h == (void *)-1)
			return 0;
		CloseHandle(h);
		return (void *)1;
	}
	acc = (flags & 3) == 0 ? 0x80000000u : (flags & 3) == 1 ? 0x40000000u : 0xC0000000u;
	if (flags & 0x1000)		/* MMIO_CREATE */
		disp = 2;		/* CREATE_ALWAYS */
	for (i = 0; i < MMIO_MAX && mmio_h[i]; i++)
		;
	if (i == MMIO_MAX) {
		if (info)
			info[3] = 267;	/* MMIOERR_OUTOFMEMORY */
		return 0;
	}
	h = CreateFileA(name, acc, 3, 0, disp, 0x80, 0);
	if (h == (void *)-1) {
		if (info)
			info[3] = 265;	/* MMIOERR_FILENOTFOUND */
		return 0;
	}
	mmio_h[i] = h;
	return (void *)(unsigned long)(i + 1);
}

static void *mmio_get(void *m)
{
	unsigned long i = (unsigned long)m;
	return (i >= 1 && i <= MMIO_MAX) ? mmio_h[i - 1] : 0;
}

STD long mmioRead(void *m, char *buf, long n)
{
	void *h = mmio_get(m);
	unsigned long got = 0;
	if (!h || n < 0 || !ReadFile(h, buf, n, &got, 0))
		return -1;
	return (long)got;
}

STD long mmioWrite(void *m, const char *buf, long n)
{
	void *h = mmio_get(m);
	unsigned long got = 0;
	if (!h || n < 0 || !WriteFile(h, buf, n, &got, 0))
		return -1;
	return (long)got;
}

STD long mmioSeek(void *m, long off, int whence)
{
	void *h = mmio_get(m);
	unsigned long r;
	if (!h || whence < 0 || whence > 2)
		return -1;
	r = SetFilePointer(h, off, 0, whence);
	return r == 0xFFFFFFFFu ? -1 : (long)r;
}

STD unsigned mmioClose(void *m, unsigned flags)
{
	void *h = mmio_get(m);
	(void)flags;
	if (!h)
		return 5;		/* MMSYSERR_INVALHANDLE */
	CloseHandle(h);
	mmio_h[(unsigned long)m - 1] = 0;
	return 0;
}

/* RIFF chunks over the plain-file mmio above. MMCKINFO: ckid, cksize,
 * fccType, dwDataOffset, dwFlags (bit 0: chunk was created, size pending). */
#define CK_FINDCHUNK 0x10
#define CK_FINDRIFF 0x20
#define CK_FINDLIST 0x40
#define CK_RIFF 0x46464952u
#define CK_LIST 0x5453494Cu

STD unsigned mmioDescend(void *m, unsigned *ck, unsigned *parent, unsigned flags)
{
	unsigned want = ck[0], wtype = ck[2];
	unsigned long end = 0xFFFFFFFFu;
	long pos;

	if (!mmio_get(m) || !ck)
		return 5;
	if (parent)
		end = parent[3] + parent[1];
	if (flags & CK_FINDRIFF)
		want = CK_RIFF;
	else if (flags & CK_FINDLIST)
		want = CK_LIST;
	for (;;) {
		unsigned hdr[2];
		pos = mmioSeek(m, 0, 1);
		if (pos < 0 || (unsigned long)pos + 8 > end ||
		    mmioRead(m, (char *)hdr, 8) != 8)
			return 0x108;	/* MMIOERR_CHUNKNOTFOUND */
		ck[0] = hdr[0];
		ck[1] = hdr[1];
		ck[2] = 0;
		ck[3] = (unsigned)pos + 8;
		ck[4] = 0;
		if (hdr[0] == CK_RIFF || hdr[0] == CK_LIST) {
			if (mmioRead(m, (char *)&ck[2], 4) != 4)
				return 0x108;
			mmioSeek(m, pos + 8, 0);
		}
		if (!(flags & (CK_FINDCHUNK | CK_FINDRIFF | CK_FINDLIST)))
			return 0;
		if (hdr[0] == want &&
		    (!(flags & (CK_FINDRIFF | CK_FINDLIST)) || ck[2] == wtype))
			return 0;
		mmioSeek(m, (long)(ck[3] + ck[1] + (ck[1] & 1)), 0);
	}
}

/* Files are unbuffered here: no buffer to set, none to inspect. */
STD unsigned mmioSetBuffer(void *m, char *buf, long n, unsigned flags)
{
	(void)buf; (void)n; (void)flags;
	return mmio_get(m) ? 0 : 6;	/* MMIOERR_... not an open file: MMSYSERR_INVALHANDLE */
}

STD unsigned mmioGetInfo(void *m, unsigned *info, unsigned flags)
{
	unsigned i;

	(void)flags;
	if (!mmio_get(m) || !info)
		return 5;		/* MMSYSERR_INVALHANDLE */
	for (i = 0; i < 18; i++)	/* MMIOINFO is 72 bytes */
		info[i] = 0;
	return 0;
}

STD unsigned mmioAscend(void *m, unsigned *ck, unsigned flags)
{
	long pos;
	(void)flags;
	if (!mmio_get(m))
		return 5;
	if (ck[4] & 1) {
		unsigned size;
		pos = mmioSeek(m, 0, 1);
		size = (unsigned)pos - ck[3];
		if (size & 1) {
			char z = 0;
			mmioWrite(m, &z, 1);
			pos++;
		}
		mmioSeek(m, (long)ck[3] - 4, 0);
		mmioWrite(m, (char *)&size, 4);
		ck[1] = size;
		ck[4] &= ~1u;
	}
	mmioSeek(m, (long)(ck[3] + ck[1] + (ck[1] & 1)), 0);
	return 0;
}

STD unsigned mmioCreateChunk(void *m, unsigned *ck, unsigned flags)
{
	unsigned hdr[2];
	long pos;
	if (!mmio_get(m))
		return 5;
	pos = mmioSeek(m, 0, 1);
	hdr[0] = ck[0];
	hdr[1] = ck[1];
	if (mmioWrite(m, (char *)hdr, 8) != 8)
		return 0x104;		/* MMIOERR_CANNOTWRITE */
	ck[3] = (unsigned)pos + 8;
	if (flags & (CK_FINDRIFF | CK_FINDLIST)) {
		ck[0] = (flags & CK_FINDRIFF) ? CK_RIFF : CK_LIST;
		mmioSeek(m, pos, 0);
		hdr[0] = ck[0];
		mmioWrite(m, (char *)hdr, 8);
		mmioWrite(m, (char *)&ck[2], 4);
	}
	ck[4] = 1;
	return 0;
}

STD unsigned mmioStringToFOURCCA(const char *s, unsigned flags)
{
	unsigned char b[4];
	unsigned i, v;
	for (i = 0; i < 4; i++) {
		unsigned char c = (s && *s) ? (unsigned char)*s++ : ' ';
		if ((flags & 0x10) && c >= 'a' && c <= 'z')
			c -= 32;
		b[i] = c;
	}
	v = b[0] | b[1] << 8 | b[2] << 16 | (unsigned)b[3] << 24;
	return v;
}

const struct k32_entry winmm_table[] = {
	E(auxGetDevCapsA),
	E(auxGetNumDevs),
	E(joyGetDevCapsA),
	E(joyGetNumDevs),
	E(joyGetPos),
	E(joyGetPosEx),
	E(midiOutClose),
	E(midiOutLongMsg),
	E(midiOutOpen),
	E(mixerClose),
	E(mixerGetControlDetailsA),
	E(mixerGetDevCapsA),
	E(mixerGetLineControlsA),
	E(mixerGetLineInfoA),
	E(mixerOpen),
	E(mixerSetControlDetailsA),
	E(waveInClose),
	E(waveInOpen),
	E(waveInStart),
	E(waveInStop),
	E(mciGetErrorStringA), E(mciSendCommandA), E(PlaySoundA), E(sndPlaySoundA), E(timeGetDevCaps), E(mciSendStringA), E(midiOutGetErrorTextA),
	E(midiOutPrepareHeader), E(midiOutSetVolume), E(midiOutShortMsg),
	E(midiOutUnprepareHeader), E(midiStreamClose), E(midiStreamOpen),
	E(midiStreamOut), E(midiStreamPause), E(midiStreamProperty),
	E(midiStreamRestart), E(midiStreamStop), E(timeBeginPeriod),
	E(timeEndPeriod), E(timeGetTime), E(timeKillEvent), E(timeSetEvent),
	E(waveOutBreakLoop), E(waveOutClose), E(waveOutGetDevCapsA),
	E(waveOutGetErrorTextA), E(waveOutGetID), E(waveOutGetNumDevs),
	E(waveOutGetPitch), E(waveOutGetPlaybackRate), E(waveOutGetPosition),
	E(waveOutGetVolume), E(waveOutOpen), E(waveOutPause),
	E(waveOutPrepareHeader), E(waveOutReset), E(waveOutRestart),
	E(waveOutSetPitch), E(waveOutSetPlaybackRate), E(waveOutSetVolume),
	E(waveOutUnprepareHeader), E(waveOutWrite),
	E(mmioOpenA), E(mmioRead), E(mmioWrite), E(mmioSeek), E(mmioClose),
	E(mmioSetBuffer), E(mmioGetInfo), E(midiOutGetNumDevs), E(midiOutGetDevCapsA), E(timeGetSystemTime), E(mmioDescend),E(mmioAscend), E(mmioCreateChunk), E(mmioStringToFOURCCA),
	{ 0, 0 }
};
