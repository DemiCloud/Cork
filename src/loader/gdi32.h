/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Headless GDI32 surfaces shared with USER32 (gdi32.c). */
#ifndef CORK_LOADER_GDI32_H
#define CORK_LOADER_GDI32_H

struct gdi_rgbquad { unsigned char b, g, r, flags; };

/* The 640x480 8bpp screen surface (allocated on first use); NULL on failure. */
unsigned char *gdi_screen_buffer(unsigned *w, unsigned *h);
/* The 256-entry screen palette (updated by RealizePalette). */
struct gdi_rgbquad *gdi_screen_palette(void);
/* The DC representing the whole screen (never freed). */
void *gdi_get_screen_dc(void);
void *gdi_window_dc(int ox, int oy);
void gdi_release_dc(void *hdc);

/* Solid colour of a brush handle (0 if NULL_BRUSH/unknown). */
int gdi_brush_rgb(void *h, unsigned *rgb);
/* Fill a screen-surface rectangle with the nearest palette colour. */
void gdi_fill_screen(long l, long t, long r, long b, unsigned rgb);

/* Fill a rectangle of a DC's bitmap with a COLORREF. */
void gdi_fill_dc(void *hdc, long l, long t, long r, long b, unsigned rgb);

#endif
