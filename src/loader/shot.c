/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* CORK.SHT: comma/space separated decimal present numbers (1-based count of
 * vbe_present calls), and 'e' for a dump at exit. Frames are written as
 * binary PPM (P6) SHOTnnnn.PPM, the exit dump as SHOTEND.PPM: 640x480, or the
 * top-left 320x240 in the pixel-doubled mode. No heap use: safe from the
 * watchdog. */
#include "shot.h"
#include "dos.h"
#include "gdi32.h"
#include "util.h"
#include "vbe.h"

#define MAXSHOTS 8
#define SCR_W 640
#define SCR_H 480

static unsigned want[MAXSHOTS];
static unsigned nwant;
static int want_end, ended;
static unsigned count;
static unsigned char line[SCR_W * 3];

void shot_init(void)
{
	char b[96];
	int h = dos_open("CORK.SHT"), n, i;
	unsigned v = 0;
	int in = 0;
	if (h < 0)
		h = dos_open("C:\\CORK.SHT");
	if (h < 0)
		return;
	n = dos_read(h, b, sizeof b - 1);
	dos_close(h);
	for (i = 0; i <= n; i++) {
		char c = i < n ? b[i] : ' ';
		if (c >= '0' && c <= '9') {
			v = v * 10 + (unsigned)(c - '0');
			in = 1;
			continue;
		}
		if (in && nwant < MAXSHOTS && v)
			want[nwant++] = v;
		in = 0;
		v = 0;
		if (c == 'e' || c == 'E')
			want_end = 1;
	}
}

static void dump(const char *name)
{
	const unsigned char *src = gdi_screen_buffer(0, 0);
	const struct gdi_rgbquad *pal = gdi_screen_palette();
	unsigned w = SCR_W, ht = SCR_H, x, y;
	char hdr[16];
	int h, o = 0;
	if (!src || !pal)
		return;
	if (vbe_get_scale() == 2) {
		w = SCR_W / 2;
		ht = SCR_H / 2;
	}
	h = dos_create(name);
	if (h < 0) {	/* cwd may be a read-only disc: fall back to C:\ */
		char alt[32];
		unsigned n = strlen(name);

		if (n > sizeof alt - 4)
			return;
		alt[0] = 'C'; alt[1] = ':'; alt[2] = '\\';
		memcpy(alt + 3, name, n + 1);
		h = dos_create(alt);
	}
	if (h < 0)
		return;
	hdr[o++] = 'P'; hdr[o++] = '6'; hdr[o++] = '\n';
	hdr[o++] = (char)('0' + w / 100); hdr[o++] = (char)('0' + w / 10 % 10); hdr[o++] = (char)('0' + w % 10);
	hdr[o++] = ' ';
	hdr[o++] = (char)('0' + ht / 100); hdr[o++] = (char)('0' + ht / 10 % 10); hdr[o++] = (char)('0' + ht % 10);
	hdr[o++] = '\n';
	hdr[o++] = '2'; hdr[o++] = '5'; hdr[o++] = '5'; hdr[o++] = '\n';
	dos_write_h(h, hdr, (unsigned)o);
	for (y = 0; y < ht; y++) {
		const unsigned char *s = src + y * SCR_W;
		for (x = 0; x < w; x++) {
			line[3 * x] = pal[s[x]].r;
			line[3 * x + 1] = pal[s[x]].g;
			line[3 * x + 2] = pal[s[x]].b;
		}
		dos_write_h(h, (const char *)line, w * 3);
	}
	dos_close(h);
}

void shot_frame(void)
{
	unsigned i;
	count++;
	for (i = 0; i < nwant; i++)
		if (want[i] == count) {
			char name[13] = "SHOT0000.PPM";
			name[4] = (char)('0' + count / 1000 % 10);
			name[5] = (char)('0' + count / 100 % 10);
			name[6] = (char)('0' + count / 10 % 10);
			name[7] = (char)('0' + count % 10);
			dump(name);
			return;
		}
}

void shot_exit(void)
{
	if (!want_end || ended || !count)	/* count == 0: no screen buffer yet */
		return;
	ended = 1;
	dump("SHOTEND.PPM");
}
