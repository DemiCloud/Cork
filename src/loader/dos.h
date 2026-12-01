/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DOS INT 21h services for the loader (flat 32-bit model, DS:EDX buffers). */
#ifndef DOSPE_LOADER_DOS_H
#define DOSPE_LOADER_DOS_H

int dos_open(const char *path);
int dos_read(int h, void *buf, unsigned n);
long dos_seek(int h, long off, int whence);
void dos_close(int h);
void dos_write(const char *s, unsigned n);
void dos_puts(const char *s);
void dos_exit(int code);

#endif
