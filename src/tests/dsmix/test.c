/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "../../loader/dsmix.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>

int main(void) {
    /* Test dsmix_gain limits and table */
    assert(dsmix_gain(0) == 256);
    assert(dsmix_gain(-10000) == 0);
    assert(dsmix_gain(-600) == 128); /* tab[6] is 128 (-600 mb = -6 dB approx) */
    
    unsigned g50 = dsmix_gain(-50);
    /* -50 mb lies between tab[0] (256) and tab[1] (228): 256 + ((228 - 256) * 50) / 100 = 256 - 14 = 242 */
    assert(g50 == 242);

    /* Test 16-bit stereo at rate == out_rate copies samples with gain 256 */
    {
        unsigned char data[4] = { 0x00, 0x10, 0xFF, 0xEF }; /* Frame 0: L=0x1000 (4096), R=0xEFF0 (-4112) */
        struct dsmix_src s;
        memset(&s, 0, sizeof(s));
        s.data = data;
        s.size = 4;
        s.rate = 44100;
        s.ch = 2;
        s.bits = 16;
        s.pos = 0;
        s.looping = 0;
        s.playing = 1;
        s.gain_l = 256;
        s.gain_r = 256;

        int acc[4] = { 10, 20, 30, 40 };
        dsmix_add(&s, acc, 1, 44100);

        assert(acc[0] == 10 + 4096);
        assert(acc[1] == 20 - 4097);
        assert(acc[2] == 30); /* untouched second frame */
        assert(acc[3] == 40);
        assert(s.playing == 0); /* reached end and non-looping */
    }

    /* Test gain 128 halves output */
    {
        unsigned char data[4] = { 0x00, 0x10, 0x00, 0x20 };
        struct dsmix_src s;
        memset(&s, 0, sizeof(s));
        s.data = data;
        s.size = 4;
        s.rate = 44100;
        s.ch = 2;
        s.bits = 16;
        s.playing = 1;
        s.gain_l = 128;
        s.gain_r = 128;

        int acc[2] = { 0, 0 };
        dsmix_add(&s, acc, 1, 44100);

        assert(acc[0] == (4096 * 128) >> 8);
        assert(acc[1] == (8192 * 128) >> 8);
    }

    /* Test 8-bit mono expands */
    {
        unsigned char data[1] = { 200 }; /* (200 - 128) << 8 = 72 * 256 = 18432 */
        struct dsmix_src s;
        memset(&s, 0, sizeof(s));
        s.data = data;
        s.size = 1;
        s.rate = 22050;
        s.ch = 1;
        s.bits = 8;
        s.playing = 1;
        s.gain_l = 256;
        s.gain_r = 256;

        int acc[2] = { 0, 0 };
        dsmix_add(&s, acc, 1, 22050);

        assert(acc[0] == 18432);
        assert(acc[1] == 18432);
    }

    /* Test rate = out_rate/2 repeats each frame twice */
    {
        unsigned char data[2] = { 0x34, 0x12 }; /* 16-bit mono: 0x1234 = 4660 */
        struct dsmix_src s;
        memset(&s, 0, sizeof(s));
        s.data = data;
        s.size = 2;
        s.rate = 22050;
        s.ch = 1;
        s.bits = 16;
        s.playing = 1;
        s.gain_l = 256;
        s.gain_r = 256;

        int acc[4] = { 0 };
        dsmix_add(&s, acc, 2, 44100);

        /* frame 0 output twice because step = 22050 / 44100 = 0 initially, accumulates fp */
        assert(acc[0] == 4660);
        assert(acc[1] == 4660);
        assert(acc[2] == 4660);
        assert(acc[3] == 4660);
    }

    /* Test looping wraps to start */
    {
        unsigned char data[2] = { 0x01, 0x00 }; /* 16-bit mono value 1 */
        struct dsmix_src s;
        memset(&s, 0, sizeof(s));
        s.data = data;
        s.size = 2;
        s.rate = 44100;
        s.ch = 1;
        s.bits = 16;
        s.looping = 1;
        s.playing = 1;
        s.gain_l = 256;
        s.gain_r = 256;

        int acc[4] = { 0 };
        dsmix_add(&s, acc, 2, 44100);

        assert(acc[0] == 1);
        assert(acc[2] == 1);
        assert(s.playing == 1);
        assert(s.pos == 0); /* wrapped around */
    }

    /* Test non-looping clears playing at end and leaves the rest of acc untouched */
    {
        unsigned char data[2] = { 0x02, 0x00 };
        struct dsmix_src s;
        memset(&s, 0, sizeof(s));
        s.data = data;
        s.size = 2;
        s.rate = 44100;
        s.ch = 1;
        s.bits = 16;
        s.looping = 0;
        s.playing = 1;
        s.gain_l = 256;
        s.gain_r = 256;

        int acc[4] = { 99, 99, 99, 99 };
        dsmix_add(&s, acc, 2, 44100);

        assert(acc[0] == 99 + 2);
        assert(acc[1] == 99 + 2);
        assert(acc[2] == 99); /* untouched because playback stopped */
        assert(acc[3] == 99);
        assert(s.playing == 0);
    }

    printf("DSMIX OK\n");
    return 0;
}
