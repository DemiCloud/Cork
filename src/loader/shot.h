/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Deterministic framebuffer dump: CORK.SHT lists present numbers to save. */
#ifndef CORK_LOADER_SHOT_H
#define CORK_LOADER_SHOT_H

/* Read CORK.SHT (current directory, else C:\). */
void shot_init(void);
/* One vbe_present() call: counts it and dumps SHOTnnnn.PPM when requested. */
void shot_frame(void);
/* At process exit: dumps SHOTEND.PPM if 'e' was requested (at most once). */
void shot_exit(void);

#endif
