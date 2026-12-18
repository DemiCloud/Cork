/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DOS INT 21h services for the loader (flat 32-bit model, DS:EDX buffers). */
#ifndef CORK_LOADER_DOS_H
#define CORK_LOADER_DOS_H

int dos_open(const char *path);
int dos_read(int h, void *buf, unsigned n);
long dos_seek(int h, long off, int whence);
void dos_close(int h);
void dos_write(const char *s, unsigned n);
void dos_puts(const char *s);
int dos_create(const char *path);		/* handle, or -1 */
void dos_write_h(int h, const char *s, unsigned n);
void dos_exit(int code);
void dos_report_mem(const char *when);

/* Generic INT 21h: all four registers in and out (results masked to 16
 * bits). Returns 0 on success, else the DOS error code (nonzero). */
struct dosregs {
	unsigned ax, bx, cx, dx;
};
int dos_call(struct dosregs *r);
int dos_rename(const char *from, const char *to);
int dos_getcwd(unsigned drive, char *buf64);	/* drive 0 = default, 1 = A */
void dos_setdta(void *dta);
unsigned dos_getdrive(void);			/* 0 = A */

#endif
