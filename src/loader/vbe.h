/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* VBE presenter: shows the GDI32 640x480 8bpp screen surface through a VBE
 * linear framebuffer. Every call is a no-op when VBE is unavailable. */
#ifndef CORK_LOADER_VBE_H
#define CORK_LOADER_VBE_H

int vbe_present_init(void);			/* lazy, idempotent; 1 if up */
void vbe_present(int x, int y, int w, int h);	/* copy a rect to the LFB */
int vbe_get_scale(void);			/* 1 or 2 */
void vbe_scale(int n);				/* 2: show the 320x240 corner doubled */
void vbe_palette(void);				/* program the DAC (all 256) */
/* Software cursor: AND/XOR masks, 1bpp, rows padded to 16 bits, w,h <= 64. */
struct vbe_cursor { int w, h, hx, hy; unsigned char andm[512], xorm[512]; };
void vbe_cursor_set(const struct vbe_cursor *c);	/* NULL: none */
void vbe_cursor_show(int on);
void vbe_cursor_move(int x, int y);
int vbe_shutdown(void);			/* back to text mode 3 (1 if it was set); safe anytime */

/* Test hooks: -1 / 0 when VBE is not up. */
int vbe_status(unsigned *w, unsigned *h, unsigned *pitch);
int vbe_read_pixel(unsigned x, unsigned y);
int vbe_dac_read(unsigned i);			/* r | g << 8 | b << 16, 6-bit */

#endif
