/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef SB_H
#define SB_H

#define SB_RATE 22050		/* output: 16-bit stereo */
#define SB_RING 8192		/* frames in the DMA ring (32 KB) */

int sb_start(void);		/* 1 if the DSP is playing the ring */
void sb_stop(void);
int sb_running(void);
unsigned sb_played(void);	/* frames the DAC has consumed since sb_start */
short *sb_ring(void);		/* SB_RING stereo frames */

#endif
