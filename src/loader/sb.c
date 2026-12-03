/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Sound Blaster 16 output: one auto-init 16-bit stereo DMA ring. The IRQ stays
 * masked; the owner polls sb_played() (DMA count register) and refills. */
#include "dpmi.h"
#include "sb.h"
#include "dos.h"
#include "trace.h"

#define BASE 0x220	/* DOSBox Pure default; its BLASTER line says A220 I7 D1 H5 */
#define HDMA 5		/* 16-bit channel */

static int state;	/* 0 untried, 1 ready, -1 no card */
static int running;
static int warmed;
static short *ring;
static unsigned wraps, last_pos;

static void outb(unsigned short p, unsigned char v)
{
	__asm__ volatile ("outb %0, %1" : : "a"(v), "Nd"(p));
}

static unsigned char inb(unsigned short p)
{
	unsigned char v;
	__asm__ volatile ("inb %1, %0" : "=a"(v) : "Nd"(p));
	return v;
}

static int dsp_write(unsigned char v)
{
	unsigned n;
	for (n = 0; n < 100000; n++)
		if (!(inb(BASE + 0xC) & 0x80)) {
			outb(BASE + 0xC, v);
			return 1;
		}
	return 0;
}

static int dsp_reset(void)
{
	unsigned n;
	int i;
	outb(BASE + 6, 1);
	for (i = 0; i < 100; i++)
		inb(BASE + 6);	/* >= 3 us of ISA reads */
	outb(BASE + 6, 0);
	for (n = 0; n < 100000; n++)
		if (inb(BASE + 0xE) & 0x80)
			return inb(BASE + 0xA) == 0xAA;
	return 0;
}

static int setup(void)
{
	unsigned seg, phys, i;
	if (!dsp_reset())
		return 0;
	seg = dpmi_dos_alloc(0x1000);	/* 64 KB; the ring is 32 KB aligned to 32 KB */
	if (!seg)
		return 0;
	phys = (seg << 4);
	phys = (phys + 0x7FFF) & ~0x7FFFu;
	ring = (short *)phys;
	for (i = 0; i < SB_RING * 2; i++)
		ring[i] = 0;
	return 1;
}

int sb_start(void)
{
	unsigned phys = (unsigned)ring;
	if (running)
		return 1;
	if (state < 0)
		return 0;
	if (!state) {
		state = setup() ? 1 : -1;
		if (state < 0) {
			if (trace_on)
				dos_puts("SB16 not found\r\n");
			return 0;
		}
	}
	if (!dsp_reset())
		return 0;
	/* DMA channel 5 (second controller): mask, flip-flop, auto-init read, addr, count */
	outb(0xD4, 4 | (HDMA & 3));
	outb(0xD8, 0);
	outb(0xD6, 0x58 | (HDMA & 3));	/* single, increment, auto-init, memory->device */
	outb(0xC4, (phys >> 1) & 0xFF);
	outb(0xC4, (phys >> 9) & 0xFF);
	outb(0xC6, (SB_RING * 2 - 1) & 0xFF);
	outb(0xC6, ((SB_RING * 2 - 1) >> 8) & 0xFF);
	outb(0x8B, (phys >> 16) & 0xFF);
	outb(0xD4, HDMA & 3);		/* unmask */
	dsp_write(0xD1);		/* speaker on */
	dsp_write(0x41);
	dsp_write(SB_RATE >> 8);
	dsp_write(SB_RATE & 0xFF);
	dsp_write(0xB6);		/* 16-bit, auto-init, FIFO */
	dsp_write(0x30);		/* signed stereo */
	dsp_write((SB_RING - 1) & 0xFF);	/* block = ring, in samples (-1) */
	dsp_write(((SB_RING * 2 - 1) >> 8) & 0xFF);
	wraps = last_pos = 0;
	running = 1;
	if (!warmed) {
		/* The first start in a process played garbage while every
		 * restart was clean (cause unknown): run a silent throwaway
		 * start/stop so the card is in its post-stop state. */
		warmed = 1;
		sb_stop();
		return sb_start();
	}
	if (trace_on)
		dos_puts("SB16 playing\r\n");
	return 1;
}

void sb_stop(void)
{
	if (!running)
		return;
	dsp_write(0xD9);	/* leave auto-init */
	dsp_write(0xD5);	/* halt 16-bit DMA */
	outb(0xD4, 4 | (HDMA & 3));
	running = 0;
}

int sb_running(void) { return running; }

short *sb_ring(void) { return ring; }

unsigned sb_played(void)
{
	unsigned lo, hi, cnt, pos;
	outb(0xD8, 0);
	lo = inb(0xC6);
	hi = inb(0xC6);
	cnt = (hi << 8) | lo;			/* words left; 0xFFFF after terminal count */
	if (cnt > SB_RING * 2 - 1)
		cnt = SB_RING * 2 - 1;
	pos = (SB_RING * 2 - 1 - cnt) / 2;	/* frames into the ring */
	if (pos < last_pos)
		wraps++;
	last_pos = pos;
	return wraps * SB_RING + pos;
}
