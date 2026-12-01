/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* PE32 image loader: open a PE image, map it into memory, apply base
 * relocations if it could not be placed at its preferred ImageBase, and
 * bind its imports against the loader's KERNEL32 surface. */
#include "pe.h"
#include "dos.h"
#include "dpmi.h"
#include "util.h"
#include "k32.h"

static void pe_err(const char *reason)
{
	dos_puts("PE ERR ");
	dos_puts(reason);
	dos_puts("\r\n");
}

static unsigned u16(const unsigned char *p)
{
	return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned u32(const unsigned char *p)
{
	return (unsigned)p[0] | ((unsigned)p[1] << 8) |
	       ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

unsigned pe_load(const char *path)
{
	int h;
	unsigned char dos[0x40];
	unsigned char pe[4 + 20 + 224];
	unsigned char sec[40];
	unsigned e_lfanew;
	unsigned nsec, optsz;
	unsigned entry, imagebase, sizeofimage, sizeofheaders;
	unsigned imp_va, reloc_va, reloc_size;
	unsigned base, delta;
	unsigned i, j;
	unsigned sect;

	h = dos_open(path);
	if (h < 0) {
		pe_err("open");
		return 0;
	}
	if (dos_read(h, dos, 0x40) != 0x40) {
		pe_err("dos header");
		dos_close(h);
		return 0;
	}
	if (dos[0] != 'M' || dos[1] != 'Z') {
		pe_err("MZ");
		dos_close(h);
		return 0;
	}
	e_lfanew = u32(dos + 0x3C);
	if (dos_seek(h, e_lfanew, 0) < 0) {
		pe_err("seek");
		dos_close(h);
		return 0;
	}
	if (dos_read(h, pe, 4 + 20 + 224) != (int)(4 + 20 + 224)) {
		pe_err("PE header");
		dos_close(h);
		return 0;
	}
	if (pe[0] != 'P' || pe[1] != 'E' || pe[2] != 0 || pe[3] != 0) {
		pe_err("PE");
		dos_close(h);
		return 0;
	}
	/* file header at +4 */
	if (u16(pe + 4) != 0x14C) {
		pe_err("machine");
		dos_close(h);
		return 0;
	}
	nsec = u16(pe + 4 + 2);
	optsz = u16(pe + 4 + 16);
	/* optional header at +24 */
	if (u16(pe + 24) != 0x10B) {
		pe_err("magic");
		dos_close(h);
		return 0;
	}
	entry = u32(pe + 24 + 16);
	imagebase = u32(pe + 24 + 28);
	sizeofimage = u32(pe + 24 + 56);
	sizeofheaders = u32(pe + 24 + 60);
	/* data directories at +24 + 96, 8 bytes each: [1] import, [5] reloc */
	imp_va = u32(pe + 24 + 96 + 8);
	reloc_va = u32(pe + 24 + 96 + 5 * 8);
	reloc_size = u32(pe + 24 + 96 + 5 * 8 + 4);

	/* memory: try the preferred base, else allocate and remember delta */
	base = (unsigned)dpmi_alloc_at(imagebase, sizeofimage);
	delta = 0;
	if (base == 0) {
		unsigned raw = (unsigned)dpmi_alloc(sizeofimage + 0xFFFF);
		if (raw == 0) {
			pe_err("alloc");
			dos_close(h);
			return 0;
		}
		base = (raw + 0xFFFF) & ~0xFFFFu;
		delta = base - imagebase;
	}
	memset((void *)base, 0, sizeofimage);

	/* headers */
	if (dos_seek(h, 0, 0) < 0) {
		pe_err("seek");
		dos_close(h);
		return 0;
	}
	if (dos_read(h, (void *)base, sizeofheaders) != (int)sizeofheaders) {
		pe_err("headers");
		dos_close(h);
		return 0;
	}

	/* sections */
	sect = e_lfanew + 24 + optsz;
	for (i = 0; i < nsec; i++) {
		unsigned vsize, va, rsize, roff, n;
		if (dos_seek(h, sect + 40 * i, 0) < 0) {
			pe_err("seek");
			dos_close(h);
			return 0;
		}
		if (dos_read(h, sec, 40) != 40) {
			pe_err("section");
			dos_close(h);
			return 0;
		}
		vsize = u32(sec + 8);
		va = u32(sec + 12);
		rsize = u32(sec + 16);
		roff = u32(sec + 20);
		n = rsize;
		if (vsize != 0 && vsize < rsize)
			n = vsize;
		if (dos_seek(h, roff, 0) < 0) {
			pe_err("seek");
			dos_close(h);
			return 0;
		}
		if (dos_read(h, (void *)(base + va), n) != (int)n) {
			pe_err("section data");
			dos_close(h);
			return 0;
		}
	}
	dos_close(h);

	/* base relocations (only if the image moved) */
	if (delta != 0) {
		unsigned p, end;
		if (reloc_size == 0) {
			pe_err("no reloc");
			return 0;
		}
		p = base + reloc_va;
		end = base + reloc_va + reloc_size;
		while (p < end) {
			unsigned pagerva = u32((const unsigned char *)p);
			unsigned blocksize = u32((const unsigned char *)p + 4);
			unsigned nent;
			if (blocksize < 8 || blocksize > end - p) {
				pe_err("reloc block");
				return 0;
			}
			nent = (blocksize - 8) / 2;
			for (j = 0; j < nent; j++) {
				unsigned e = u16((const unsigned char *)p + 8 + 2 * j);
				unsigned type = e >> 12;
				unsigned off = e & 0xFFF;
				if (type == 3) {
					unsigned *q = (unsigned *)(base + pagerva + off);
					*q += delta;
				} else if (type == 0) {
					/* IMAGE_REL_BASED_ABSOLUTE: skip */
				} else {
					pe_err("reloc type");
					return 0;
				}
			}
			p += blocksize;
		}
	}

	/* report the image */
	dos_puts("PE OK ");
	put_hex(base);
	dos_puts(" ENTRY ");
	put_hex(base + entry);
	dos_puts("\r\n");

	/* bind imports: read each thunk from the ILT, write the resolved
	 * address into the matching slot of the IAT (FirstThunk). */
	if (imp_va != 0) {
		const unsigned char *desc = (const unsigned char *)(base + imp_va);
		for (;;) {
			unsigned name_rva = u32(desc + 12);
			if (name_rva == 0)
				break;
			const char *dll = (const char *)(base + name_rva);
			unsigned ilt_rva = u32(desc + 0);
			unsigned iat_rva = u32(desc + 16);
			if (ilt_rva == 0)
				ilt_rva = iat_rva;
			const unsigned char *ilt = (const unsigned char *)(base + ilt_rva);
			unsigned char *iat = (unsigned char *)(base + iat_rva);
			for (;;) {
				unsigned t = u32(ilt);
				if (t == 0)
					break;
				void *fn;
				if (t & 0x80000000u) {
					/* import by ordinal: unsupported */
					dos_puts("MISSING ");
					dos_puts(dll);
					dos_puts("!#");
					put_hex(t & 0xFFFF);
					dos_puts("\r\n");
					dos_exit(3);
				} else {
					const char *name = (const char *)(base + t + 2);
					fn = k32_lookup(dll, name);
					if (fn == 0) {
						dos_puts("MISSING ");
						dos_puts(dll);
						dos_puts("!");
						dos_puts(name);
						dos_puts("\r\n");
						dos_exit(3);
					}
				}
				*(unsigned *)iat = (unsigned)fn;
				ilt += 4;
				iat += 4;
			}
			desc += 20;
		}
	}

	return base + entry;
}
