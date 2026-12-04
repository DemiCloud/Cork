/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef CORK_DSOUND_H
#define CORK_DSOUND_H
/* DirectSound buffers are extra sources in the waveOut software mixer. */
int ds_mix(int *acc, int frames, unsigned out_rate);	/* adds playing buffers; 1 if any played */
int ds_active(void);					/* any buffer playing */
void wave_kick(void);					/* winmm.c: make sure the mixer thread runs */
#endif
