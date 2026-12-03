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

struct module {
	char name[32];
	unsigned base;
	unsigned exp_rva, exp_size;
};

#define MAX_MODULES 192
static struct module modules[MAX_MODULES];
static unsigned nmodules;

static int ci_eq(const char *a, const char *b)
{
	for (; *a && *b; a++, b++) {
		char x = *a, y = *b;
		if (x >= 'a' && x <= 'z')
			x -= 32;
		if (y >= 'a' && y <= 'z')
			y -= 32;
		if (x != y)
			return 0;
	}
	return *a == *b;
}

static struct module *find_module(const char *name)
{
	unsigned i;
	for (i = 0; i < nmodules; i++)
		if (ci_eq(modules[i].name, name))
			return &modules[i];
	return 0;
}

static unsigned load_module(const char *path, int is_dll);

/* Resolve a name or ordinal import against the export table of `m`. */
static void *export_lookup(const struct module *m, const char *name, unsigned ordinal)
{
	const unsigned char *d;
	unsigned obase, nfuncs, nnames, i, idx, rva;

	if (m->exp_rva == 0)
		return 0;
	d = (const unsigned char *)(m->base + m->exp_rva);
	obase = u32(d + 16);
	nfuncs = u32(d + 20);
	nnames = u32(d + 24);
	if (name) {
		const unsigned char *names = (const unsigned char *)(m->base + u32(d + 32));
		const unsigned char *ords = (const unsigned char *)(m->base + u32(d + 36));
		for (i = 0; i < nnames; i++) {
			if (strcmp((const char *)(m->base + u32(names + 4 * i)), name) == 0) {
				idx = u16(ords + 2 * i);
				goto found;
			}
		}
		return 0;
	}
	if (ordinal < obase)
		return 0;
	idx = ordinal - obase;
found:
	if (idx >= nfuncs)
		return 0;
	rva = u32((const unsigned char *)(m->base + u32(d + 28)) + 4 * idx);
	if (rva == 0)
		return 0;
	if (rva >= m->exp_rva && rva < m->exp_rva + m->exp_size)
		return 0; /* forwarder: unsupported */
	return (void *)(m->base + rva);
}

static void missing(const char *dll, const char *name, unsigned ordinal)
{
	dos_puts("MISSING ");
	dos_puts(dll);
	dos_puts("!");
	if (name) {
		dos_puts(name);
	} else {
		dos_puts("#");
		put_hex(ordinal);
	}
	dos_puts("\r\n");
	dos_exit(3);
}

unsigned pe_load(const char *path)
{
	return load_module(path, 0);
}

static unsigned load_module(const char *path, int is_dll)
{
	struct module *mod;
	unsigned exp_rva, exp_size;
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
	exp_rva = u32(pe + 24 + 96);
	exp_size = u32(pe + 24 + 96 + 4);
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
	if (nmodules >= MAX_MODULES) {
		pe_err("too many modules");
		dos_close(h);
		return 0;
	}
	mod = &modules[nmodules++];
	{
		unsigned k = 0;
		while (path[k] && k < sizeof mod->name - 1) {
			mod->name[k] = path[k];
			k++;
		}
		mod->name[k] = 0;
	}
	mod->base = base;
	mod->exp_rva = exp_rva;
	mod->exp_size = exp_size;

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
			struct module *dm = 0;
			int builtin = k32_is_builtin(dll);
			if (!builtin) {
				dm = find_module(dll);
				if (dm == 0) {
					if (load_module(dll, 1) == 0) {
						dos_puts("MISSING DLL ");
						dos_puts(dll);
						dos_puts("\r\n");
						dos_exit(3);
					}
					dm = find_module(dll);
				}
			}
			for (;;) {
				unsigned t = u32(ilt);
				void *fn;
				const char *name = 0;
				if (t == 0)
					break;
				if (!(t & 0x80000000u))
					name = (const char *)(base + t + 2);
				if (builtin)
					fn = name ? k32_lookup(dll, name) : 0;
				else
					fn = export_lookup(dm, name, t & 0xFFFF);
				if (fn == 0)
					missing(dll, name, t & 0xFFFF);
				*(unsigned *)iat = (unsigned)fn;
				ilt += 4;
				iat += 4;
			}
			desc += 20;
		}
	}

	if (is_dll && entry != 0) {
		typedef int (__attribute__((stdcall)) *dllmain_t)(unsigned, unsigned, void *);
		if (!((dllmain_t)(base + entry))(base, 1, 0)) {
			pe_err("DllMain failed");
			return 0;
		}
	}
	return base + entry;
}
