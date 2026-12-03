/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Headless GDI32 surfaces shared with USER32 (gdi32.c). */
#ifndef DOSPE_LOADER_GDI32_H
#define DOSPE_LOADER_GDI32_H

struct gdi_rgbquad { unsigned char b, g, r, flags; };

/* The 640x480 8bpp screen surface (allocated on first use); NULL on failure. */
unsigned char *gdi_screen_buffer(unsigned *w, unsigned *h);
/* The 256-entry screen palette (updated by RealizePalette). */
struct gdi_rgbquad *gdi_screen_palette(void);
/* The DC representing the whole screen (never freed). */
void *gdi_get_screen_dc(void);

#endif
