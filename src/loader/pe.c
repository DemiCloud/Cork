/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* PE32 image loader: open a PE image, map it into memory, apply base
 * relocations if it could not be placed at its preferred ImageBase, and
 * bind its imports against the loader's KERNEL32 surface. */
#include "pe.h"
#include "dos.h"
#include "dpmi.h"
#include "util.h"
#include "k32.h"
#include "trace.h"

static int quiet;
static unsigned main_base;

static void pe_err(const char *reason)
{
	if (quiet)
		return;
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
	char path[80];
	unsigned base;
	unsigned exp_rva, exp_size;
	unsigned entry;		/* RVA of the entry point */
	unsigned refs;
	int is_dll;
	int attached;		/* DllMain(ATTACH) succeeded, DETACH pending */
	unsigned seq;		/* attach order */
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
		if (modules[i].name[0] && ci_eq(modules[i].name, name))
			return &modules[i];
	return 0;
}

static unsigned load_module(const char *path, int is_dll);
static unsigned load_image(const char *path, int is_dll);
static struct module *lookup_dll(const char *name);
static void *export_lookup_d(const struct module *m, const char *name, unsigned ordinal, int depth);

/* Resolve a forwarder string "DLL.func" or "DLL.#ordinal". */
static void *forward(const char *f, int depth)
{
	char dll[40];
	unsigned n = 0, ord = 0;
	struct module *m;
	if (depth > 8)
		return 0;
	while (f[n] && f[n] != '.' && n < sizeof dll - 5) {
		dll[n] = f[n];
		n++;
	}
	if (f[n] != '.')
		return 0;
	memcpy(dll + n, ".DLL", 5);
	f += n + 1;
	if (f[0] == '#') {
		const char *p;
		for (p = f + 1; *p >= '0' && *p <= '9'; p++)
			ord = ord * 10 + (unsigned)(*p - '0');
	}
	if (k32_is_builtin(dll))
		return f[0] == '#' ? 0 : k32_lookup(dll, f);
	m = lookup_dll(dll);
	if (!m)
		return 0;
	return f[0] == '#' ? export_lookup_d(m, 0, ord, depth + 1)
			   : export_lookup_d(m, f, 0, depth + 1);
}

/* Resolve a name or ordinal import against the export table of `m`. */
static void *export_lookup_d(const struct module *m, const char *name, unsigned ordinal, int depth)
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
		return forward((const char *)(m->base + rva), depth);
	return (void *)(m->base + rva);
}

static void *export_lookup(const struct module *m, const char *name, unsigned ordinal)
{
	return export_lookup_d(m, name, ordinal, 0);
}

static unsigned nmissing;
static int miss_h;

static void missing(const char *dll, const char *name, unsigned ordinal)
{
	static char last[32];
	unsigned i;

	if (trace_on) {		/* diagnostics: one compact list of every missing import */
		for (i = 0; i < sizeof last - 1 && dll[i]; i++)
			if (last[i] != dll[i])
				break;
		if (last[i] || dll[i]) {
			for (i = 0; i < sizeof last - 1 && dll[i]; i++)
				last[i] = dll[i];
			last[i] = 0;
			dos_puts("\r\n[");
			dos_puts(dll);
			dos_puts("] ");
		}
		if (name) {
			dos_puts(name);
		} else {
			dos_puts("#");
			put_hex(ordinal);
		}
		dos_puts(" ");
		if (!miss_h)		/* the full list, one per line, in C:\\MISSING.TXT */
			miss_h = dos_create("C:\\MISSING.TXT");
		if (miss_h > 0) {
			char num[12];
			unsigned n = 0;
			dos_write_h(miss_h, dll, (unsigned)strlen(dll));
			dos_write_h(miss_h, "!", 1);
			if (name) {
				dos_write_h(miss_h, name, (unsigned)strlen(name));
			} else {
				int s;
				num[n++] = '#';
				for (s = 12; s >= 0; s -= 4)
					num[n++] = "0123456789abcdef"[(ordinal >> s) & 15];
				dos_write_h(miss_h, num, n);
			}
			dos_write_h(miss_h, "\r\n", 2);
		}
		nmissing++;
		return;
	}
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
	unsigned r = load_module(path, 0);
	if (nmissing)
		dos_exit(3);
	if (r != 0 && nmodules > 0)
		main_base = modules[0].base;
	return r;
}

/* ---- module table queries (used by KERNEL32 module functions) ---- */

static const char *base_name(const char *p)
{
	const char *b = p;
	for (; *p; p++)
		if (*p == '\\' || *p == '/' || *p == ':')
			b = p + 1;
	return b;
}

/* Copy the file part of `name` into out, adding ".DLL" if it has no
 * extension. Returns 0 if it does not fit. */
static int mod_name(const char *name, char *out, unsigned size)
{
	const char *b = base_name(name);
	unsigned n = strlen(b), i;
	int dot = 0;
	for (i = 0; i < n; i++)
		if (b[i] == '.')
			dot = 1;
	if (n + (dot ? 0 : 4) + 1 > size)
		return 0;
	memcpy(out, b, n + 1);
	if (!dot)
		memcpy(out + n, ".DLL", 5);
	return 1;
}

static struct module *find_by_base(unsigned base)
{
	unsigned i;
	for (i = 0; i < nmodules; i++)
		if (modules[i].base == base)
			return &modules[i];
	return 0;
}

unsigned pe_main_base(void)
{
	return main_base;
}

unsigned pe_module_find(const char *name)
{
	char n[32];
	struct module *m;
	if (!mod_name(name, n, sizeof n))
		return 0;
	m = find_module(n);
	return m && m->refs ? m->base : 0;
}

const char *pe_module_path(unsigned base)
{
	struct module *m = find_by_base(base);
	return m ? m->path : 0;
}

void *pe_proc_address(unsigned base, const char *name, unsigned ordinal)
{
	struct module *m = find_by_base(base);
	return m ? export_lookup(m, name, ordinal) : 0;
}

typedef int (__attribute__((stdcall)) *dllmain_t)(unsigned, unsigned, void *);

static unsigned attach_seq;
/* set while binding a module's import table: those DLLs are "statically
 * loaded", so DllMain gets a non-NULL lpvReserved (Storm builds a different
 * crypt table when it is NULL) */
static int loading_static;

static int attach(struct module *m)
{
	int st = loading_static, ok;
	if (!m->is_dll || !m->entry)
		return 1;
	loading_static = 0;
	ok = ((dllmain_t)(m->base + m->entry))(m->base, 1, st ? (void *)1 : 0);
	loading_static = st;
	if (!ok)
		return 0;
	m->attached = 1;
	m->seq = ++attach_seq;
	return 1;
}

static void detach(struct module *m, void *reserved)
{
	if (!m->attached)
		return;
	m->attached = 0;
	((dllmain_t)(m->base + m->entry))(m->base, 0, reserved);
}

/* DLL_PROCESS_DETACH for every attached DLL, newest attach first. */
void pe_process_detach(void)
{
	for (;;) {
		struct module *best = 0;
		unsigned i;
		for (i = 0; i < nmodules; i++)
			if (modules[i].attached && (!best || modules[i].seq > best->seq))
				best = &modules[i];
		if (!best)
			return;
		detach(best, (void *)1);
	}
}

unsigned long GetEnvironmentVariableA(const char *, char *, unsigned long) __attribute__((stdcall));

static int probe(const char *p)
{
	int h = dos_open(p);
	if (h < 0)
		return 0;
	dos_close(h);
	return 1;
}

static int join(char *out, unsigned size, const char *dir, unsigned dlen, const char *n)
{
	unsigned nl = strlen(n), sep = 0;
	if (dlen && dir[dlen - 1] != '\\' && dir[dlen - 1] != '/' && dir[dlen - 1] != ':')
		sep = 1;
	if (dlen + sep + nl + 1 > size)
		return 0;
	memcpy(out, dir, dlen);
	if (sep)
		out[dlen] = '\\';
	memcpy(out + dlen + sep, n, nl + 1);
	return 1;
}

/* Find a DLL file: a name with a directory is used as is; otherwise try the
 * current directory, the EXE's directory, then each PATH directory. */
static int find_dll(const char *name, char *out, unsigned size)
{
	char n[32];
	static char env[512];
	const char *p;
	unsigned len = strlen(name);
	if (!mod_name(name, n, sizeof n))
		return 0;
	if (base_name(name) != name) {
		if (len + 5 > size)
			return 0;
		memcpy(out, name, len + 1);
		if (strcmp(base_name(name), n) != 0)
			memcpy(out + len, ".DLL", 5);
		return probe(out);
	}
	if (probe(n)) {
		memcpy(out, n, strlen(n) + 1);
		return 1;
	}
	if (nmodules > 0) {
		const char *ep = modules[0].path, *b = base_name(ep);
		if (b != ep && join(out, size, ep, (unsigned)(b - ep), n) && probe(out))
			return 1;
	}
	if (GetEnvironmentVariableA("PATH", env, sizeof env) > 0 && env[0]) {
		p = env;
		while (*p) {
			const char *e = p;
			while (*e && *e != ';')
				e++;
			if (e > p && join(out, size, p, (unsigned)(e - p), n) && probe(out))
				return 1;
			p = *e ? e + 1 : e;
		}
	}
	return 0;
}

/* Take a reference on a DLL, loading it if needed. */
static struct module *acquire(const char *name)
{
	char n[32], path[80];
	struct module *m;
	if (!mod_name(name, n, sizeof n))
		return 0;
	m = find_module(n);
	if (m) {
		if (m->refs++ == 0 && !attach(m)) {
			m->refs = 0;
			return 0;
		}
		return m;
	}
	if (!find_dll(name, path, sizeof path))
		return 0;
	if (load_module(path, 1) == 0)
		return 0;
	return find_module(n);
}

static struct module *lookup_dll(const char *name)
{
	char n[32];
	struct module *m;
	int q = quiet;
	if (mod_name(name, n, sizeof n)) {
		m = find_module(n);
		if (m && m->refs)
			return m;
	}
	quiet = 1;
	m = acquire(name);
	quiet = q;
	return m;
}

unsigned pe_load_library(const char *name)
{
	struct module *m;
	int q = quiet;
	quiet = 1;
	m = acquire(name);
	quiet = q;
	return m ? m->base : 0;
}

int pe_free_library(unsigned base)
{
	struct module *m = find_by_base(base);
	if (!m || m->refs == 0)
		return 0;
	if (--m->refs == 0 && m->is_dll)
		detach(m, 0);
	return 1;
}

/* Failed loads leave no table entry behind. */
static unsigned load_module(const char *path, int is_dll)
{
	unsigned n0 = nmodules;
	unsigned r = load_image(path, is_dll);
	if (r == 0 && nmodules > n0) {
		struct module *m = &modules[n0];
		m->name[0] = 0;
		m->refs = 0;
		m->base = 0;
		m->attached = 0;
		m->exp_rva = 0;
	}
	return r;
}

static unsigned load_image(const char *path, int is_dll)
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
		const char *b = base_name(path);
		unsigned k = 0;
		while (b[k] && k < sizeof mod->name - 1) {
			mod->name[k] = b[k];
			k++;
		}
		mod->name[k] = 0;
		mod->path[0] = 0;
		GetFullPathNameA(path, sizeof mod->path, mod->path, 0);
		mod->entry = entry;
		mod->refs = 1;
		mod->is_dll = is_dll;
		mod->attached = 0;
		mod->seq = 0;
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
		/* No file data (.bss: PointerToRawData 0): the image is
		 * already zeroed. Watcom-linked games give such a section a
		 * nonzero SizeOfRawData, and reading it would run past the
		 * file. */
		if (roff == 0 || n == 0)
			continue;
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
			if (u32(ilt) == 0) {	/* linked but nothing imported: nothing to bind */
				desc += 20;
				continue;
			}
			if (!builtin) {
				int was = loading_static;
				loading_static = 1;
				dm = acquire(dll);
				loading_static = was;
				if (dm == 0) {
					if (quiet)
						return 0;
					dos_puts("MISSING DLL ");
					dos_puts(dll);
					dos_puts("\r\n");
					if (!trace_on)
						dos_exit(3);
					nmissing++;	/* diagnostics: skip this DLL's imports */
					desc += 20;
					continue;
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
					fn = name ? k32_lookup(dll, name) : k32_lookup_ord(dll, t & 0xFFFF);
				else
					fn = export_lookup(dm, name, t & 0xFFFF);
				if (fn == 0 && quiet) {
					if (trace_on)
						missing(dll, name, t & 0xFFFF);
					return 0;
				}
				if (fn == 0)
					missing(dll, name, t & 0xFFFF);
				*(unsigned *)iat = (unsigned)fn;
				ilt += 4;
				iat += 4;
			}
			desc += 20;
		}
	}

	if (nmissing)		/* diagnostics: never run code with holes in its IAT */
		return base + entry;
	if (!attach(mod)) {
		pe_err("DllMain failed");
		return 0;
	}
	return base + entry;
}

/* Module containing addr (image base .. base+SizeOfImage), for crash dumps. */
const char *pe_module_at(unsigned addr, unsigned *base)
{
	unsigned i;
	for (i = 0; i < nmodules; i++) {
		const unsigned char *b = (const unsigned char *)modules[i].base;
		unsigned nt, size;
		if (!modules[i].refs || addr < modules[i].base)
			continue;
		nt = *(const unsigned *)(b + 0x3c);
		size = *(const unsigned *)(b + nt + 0x50);
		if (addr - modules[i].base < size) {
			*base = modules[i].base;
			return modules[i].name[0] ? modules[i].name : modules[i].path;
		}
	}
	return 0;
}
