/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* PE32 image loader for the loader. */
#ifndef DOSPE_LOADER_PE_H
#define DOSPE_LOADER_PE_H

/* Load the PE32 image at `path` into memory, apply base relocations if it
 * could not be placed at its preferred ImageBase, and bind its imports
 * against the loader's KERNEL32 surface.
 * Returns the image's entry address, or 0 on error (printing "PE ERR ..."). */
unsigned pe_load(const char *path);

#endif
