/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* PE32 image loader for the loader. */
#ifndef CORK_LOADER_PE_H
#define CORK_LOADER_PE_H

/* Load the PE32 image at `path` into memory, apply base relocations if it
 * could not be placed at its preferred ImageBase, and bind its imports
 * against the loader's KERNEL32 surface.
 * Returns the image's entry address, or 0 on error (printing "PE ERR ..."). */
unsigned pe_load(const char *path);

/* Module table queries. Handles are image base addresses. */
unsigned pe_main_base(void);
unsigned pe_module_find(const char *name);	/* 0 if not loaded; ".dll" default */
const char *pe_module_path(unsigned base);	/* full path, or 0 */
const char *pe_module_at(unsigned addr, unsigned *base);	/* module name containing addr, or 0 */
void *pe_proc_address(unsigned base, const char *name, unsigned ordinal);
unsigned pe_load_library(const char *name);	/* refcount++, loads if needed; 0 on failure */
int pe_free_library(unsigned base);		/* refcount--, DLL_PROCESS_DETACH at 0 */

/* DLL_PROCESS_DETACH for all loaded DLLs, newest first (call before exit). */
void pe_process_detach(void);

/* PSP linear address and its command tail (set by the loader entry). */
extern unsigned loader_psp;

#endif
