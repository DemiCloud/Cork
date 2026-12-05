/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "dsmix.h"

void dsmix_add(struct dsmix_src *s, int *acc, int frames, unsigned out_rate) {
    if (!s || !s->playing || out_rate == 0) return;

    int frame_size = s->ch * (s->bits / 8);
    if (frame_size <= 0) return;

    for (int j = 0; j < frames; ++j) {
        int sample_l = 0;
        int sample_r = 0;

        if (s->bits == 8) {
            unsigned char b_l = s->data[s->pos];
            int v_l = ((int)b_l - 128) << 8;
            if (s->ch == 1) {
                sample_l = v_l;
                sample_r = v_l;
            } else {
                unsigned char b_r = s->data[s->pos + 1];
                int v_r = ((int)b_r - 128) << 8;
                sample_l = v_l;
                sample_r = v_r;
            }
        } else if (s->bits == 16) {
            int lo_l = s->data[s->pos];
            int hi_l = (signed char)s->data[s->pos + 1];
            int v_l = (hi_l << 8) | lo_l;
            if (s->ch == 1) {
                sample_l = v_l;
                sample_r = v_l;
            } else {
                int lo_r = s->data[s->pos + 2];
                int hi_r = (signed char)s->data[s->pos + 3];
                int v_r = (hi_r << 8) | lo_r;
                sample_l = v_l;
                sample_r = v_r;
            }
        }

        acc[2 * j] += (sample_l * s->gain_l) >> 8;
        acc[2 * j + 1] += (sample_r * s->gain_r) >> 8;

        s->fp += s->rate;
        unsigned step = s->fp / out_rate;
        s->fp %= out_rate;
        s->pos += step * frame_size;
        if (s->pos >= s->size) {
            if (s->looping && s->size > 0) {
                s->pos %= s->size;
            } else {
                s->playing = 0;
                s->pos = 0;
                s->fp = 0;
                break;
            }
        }
    }
}

unsigned dsmix_gain(int millibel) {
    if (millibel >= 0) return 256;
    if (millibel <= -10000) return 0;

    int k = (-millibel) / 100;
    int r = (-millibel) % 100;

    static const int tab[101] = {
        256, 228, 203, 181, 162, 144, 128, 114, 102, 91, 81, 72, 64, 57, 51, 46, 41, 36, 32, 29, 26, 23, 20, 18, 16, 14, 13, 11, 10, 9, 8, 7, 6, 6, 5, 5, 4, 4, 3, 3, 3, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };

    int diff = tab[k + 1] - tab[k];
    int res = tab[k] + (diff * r) / 100;
    if (res < 0) res = 0;
    if (res > 256) res = 256;
    return (unsigned)res;
}
