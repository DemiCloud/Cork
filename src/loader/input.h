/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef CORK_INPUT_H
#define CORK_INPUT_H

/* Hook IRQ1 and reset the mouse driver. Idempotent. */
void input_start(void);
/* Restore the keyboard vector. */
void input_stop(void);
/* Drain the scancode ring and poll the mouse; posts messages through u32. */
void input_poll(void);
/* Decode one scancode as if it came from the ring (test hook). */
void input_inject(unsigned scancode);
/* VK state table: bit 7 = down, bit 0 = toggled. */
extern unsigned char input_keys[256];

/* DirectInput state: DIK-indexed keys, accumulated mouse delta, buttons. */
extern unsigned char input_dik[256];
extern long input_mdx, input_mdy;
extern unsigned input_mbtn;
/* Buffered keyboard events (DIK offset, 0x80 down / 0 up), queued once
 * input_kq_on is set; pop returns 0 when empty. */
extern int input_kq_on;
int input_kq_pop(unsigned *ofs, unsigned *data, int peek);

#endif
