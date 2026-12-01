/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DPMI 1.0 memory services for the loader (INT 31h, flat 32-bit model). */
#ifndef DOSPE_LOADER_DPMI_H
#define DOSPE_LOADER_DPMI_H

void *dpmi_alloc(unsigned size);
void *dpmi_alloc_at(unsigned addr, unsigned size);

#endif
