/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef DSMIX_H
#define DSMIX_H

struct dsmix_src {
    unsigned char *data; unsigned size;  /* circular byte buffer */
    unsigned rate;                       /* source Hz */
    int ch, bits;                        /* ch 1 or 2; bits 8 (unsigned) or 16 (signed LE) */
    unsigned pos;                        /* play cursor, bytes, multiple of frame size; updated */
    unsigned fp;                         /* fractional accumulator; updated */
    int looping, playing;                /* playing is cleared when a non-looping source passes the end */
    int gain_l, gain_r;                  /* 0..256 linear per output channel */
};

void dsmix_add(struct dsmix_src *s, int *acc, int frames, unsigned out_rate);
unsigned dsmix_gain(int millibel);     /* DirectSound volume (-10000..0, hundredths of dB) -> 0..256 */

#endif /* DSMIX_H */
