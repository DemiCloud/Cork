/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* VERSION.DLL: reads the VS_VERSION_INFO (RT_VERSION) resource of a file on
 * disk by parsing the PE resource directory (PE/COFF spec). GetFileVersionInfoA
 * returns the raw resource with its string values narrowed to ANSI in place;
 * keys stay UTF-16. All functions are stdcall. */
#include "k32.h"
#include "util.h"

#define STD __attribute__((stdcall))

void *CreateFileA(const char *, unsigned long, unsigned long, void *, unsigned long,
		  unsigned long, void *) __attribute__((stdcall));
unsigned long SetFilePointer(void *h, long lo, long *hi, unsigned long method) __attribute__((stdcall));

static unsigned r16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static unsigned r32(const unsigned char *p) { return r16(p) | (r16(p + 2) << 16); }

static int rd_at(void *h, unsigned off, void *buf, unsigned n)
{
	unsigned long got;
	if (SetFilePointer(h, (long)off, 0, 0) == 0xFFFFFFFFul)
		return 0;
	memset(buf, 0, n);
	return ReadFile(h, buf, n, &got, 0) && got > 0;
}

/* Directory entry lookup: id < 0 means "first entry". Returns the offset
 * field or ~0u. */
static unsigned dir_ent(const unsigned char *dir, int id)
{
	unsigned n = r16(dir + 12) + r16(dir + 14), i;
	const unsigned char *e = dir + 16;
	if (!n)
		return ~0u;
	if (id < 0)
		return r32(e + 4);
	for (i = 0; i < n; i++, e += 8)
		if (r32(e) == (unsigned)id)
			return r32(e + 4);
	return ~0u;
}

/* Returns a HeapAlloc'd copy of the version resource, size in *size. */
static unsigned char *load_ver(const char *file, unsigned long *size)
{
	void *h;
	unsigned char hdr[0x400], *rs = 0, *out = 0;
	unsigned pe, nsec, optsz, i, rva, sz, sec_va = 0, sec_raw = 0, sec_sz = 0, rsrc_rva, found = 0;
	const unsigned char *sec;

	SetLastError(1813);
	if (!file)
		return 0;
	h = CreateFileA(file, 0x80000000u, 3, 0, 3, 0x80, 0);
	if ((unsigned)h == 0xFFFFFFFFu)
		return 0;
	if (!rd_at(h, 0, hdr, 64) || hdr[0] != 'M' || hdr[1] != 'Z')
		goto done;
	pe = r32(hdr + 0x3c);
	if (pe > 0x1000 || !rd_at(h, pe, hdr, 0x300) || hdr[0] != 'P' || hdr[1] != 'E')
		goto done;
	nsec = r16(hdr + 6);
	optsz = r16(hdr + 20);
	if (24 + optsz + nsec * 40 > 0x300 || optsz < 96 + 24)
		goto done;
	rsrc_rva = r32(hdr + 24 + 96 + 16);
	if (!rsrc_rva)
		goto done;
	sec = hdr + 24 + optsz;
	for (i = 0; i < nsec; i++, sec += 40) {
		unsigned va = r32(sec + 12), vs = r32(sec + 8), rsz = r32(sec + 16);
		if (rsrc_rva >= va && rsrc_rva < va + (vs > rsz ? vs : rsz)) {
			sec_va = va; sec_raw = r32(sec + 20); sec_sz = rsz;
			found = 1;
			break;
		}
	}
	if (!found || sec_sz > 0x800000)
		goto done;
	rs = HeapAlloc(0, 0, sec_sz + 8);
	if (!rs || !rd_at(h, sec_raw, rs, sec_sz))
		goto done;
	/* root -> RT_VERSION (16) -> first name -> first language -> data entry */
	{
		unsigned o = rsrc_rva - sec_va, base = o, level, e;
		const unsigned char *de;
		for (level = 0; level < 3; level++) {
			if (o + 16 > sec_sz)
				goto done;
			e = dir_ent(rs + o, level == 0 ? 16 : -1);
			if (e == ~0u || !(e & 0x80000000u) != (level == 2))
				goto done;
			o = base + (e & 0x7fffffff);
		}
		if (o + 16 > sec_sz)
			goto done;
		de = rs + o;
		rva = r32(de);
		sz = r32(de + 4);
		if (rva < sec_va || rva - sec_va + sz > sec_sz || sz < 6)
			goto done;
		out = HeapAlloc(0, 0, sz + 8);
		if (out) {
			memcpy(out, rs + (rva - sec_va), sz);
			memset(out + sz, 0, 8);
			*size = sz;
			SetLastError(0);
		}
	}
done:
	if (rs)
		HeapFree(0, 0, rs);
	CloseHandle(h);
	return out;
}

/* ---- block walking: WORD wLength, wValueLength, wType; WCHAR key[]; pad; value; pad; children ---- */
static unsigned al4(unsigned v) { return (v + 3) & ~3u; }

static unsigned key_end(const unsigned char *b, unsigned len)
{
	unsigned i = 6;
	while (i + 2 <= len && r16(b + i))
		i += 2;
	return i + 2;	/* past the terminator */
}

/* Offset of the first child of block b (length len), and where its value starts. */
static unsigned val_off(const unsigned char *b, unsigned len) { return al4(key_end(b, len)); }

static unsigned children_off(const unsigned char *b, unsigned len)
{
	unsigned v = val_off(b, len), vl = r16(b + 2);
	return al4(v + (r16(b + 4) == 1 ? vl * 2 : vl));
}

/* Narrow String values (depth 3) in place. */
static void narrow(unsigned char *b, unsigned len, unsigned depth)
{
	unsigned c, end;
	if (len < 6 || len > 0x10000)
		return;
	if (depth == 3) {
		unsigned v = val_off(b, len), vl = r16(b + 2), i;
		if (r16(b + 4) == 1 && vl && v + vl * 2 <= len)
			for (i = 0; i < vl; i++)
				b[v + i] = r16(b + v + 2 * i) <= 0x7f ? b[v + 2 * i] : '?';
		return;
	}
	c = children_off(b, len);
	while (c + 6 <= len) {
		unsigned cl = r16(b + c);
		if (cl < 6 || c + cl > len)
			break;
		narrow(b + c, cl, depth + 1);
		end = al4(c + cl);
		c = end;
	}
}

STD unsigned long GetFileVersionInfoSizeA(const char *file, unsigned long *handle)
{
	unsigned long sz = 0;
	unsigned char *p;
	if (handle)
		*handle = 0;
	p = load_ver(file, &sz);
	if (!p)
		return 0;
	HeapFree(0, 0, p);
	return sz;
}

STD int GetFileVersionInfoA(const char *file, unsigned long handle, unsigned long len, void *data)
{
	unsigned long sz = 0;
	unsigned char *p;
	(void)handle;
	if (!data)
		return 0;
	p = load_ver(file, &sz);
	if (!p)
		return 0;
	if (len < sz)
		sz = len;
	memcpy(data, p, sz);
	HeapFree(0, 0, p);
	narrow(data, r16(data) < sz ? r16(data) : sz, 0);
	return 1;
}

/* Compare a UTF-16 key at k with ANSI s[0..n), case-insensitively. */
static int key_eq(const unsigned char *k, const char *s, unsigned n)
{
	unsigned i;
	for (i = 0; i < n; i++) {
		unsigned a = r16(k + 2 * i), b = (unsigned char)s[i];
		if (a >= 'A' && a <= 'Z') a += 32;
		if (b >= 'A' && b <= 'Z') b += 32;
		if (a != b)
			return 0;
	}
	return r16(k + 2 * n) == 0;
}

STD int VerQueryValueA(const void *block, const char *sub, void **buf, unsigned *plen)
{
	const unsigned char *b = block;
	unsigned len;
	if (!b || !sub || !buf)
		return 0;
	len = r16(b);
	if (len < 6 || !key_eq(b + 6, "VS_VERSION_INFO", 15))
		goto fail;
	while (*sub == '\\')
		sub++;
	while (*sub) {
		unsigned n = 0, c, found = 0;
		const char *e = sub;
		while (e[n] && e[n] != '\\')
			n++;
		c = children_off(b, len);
		while (c + 6 <= len) {
			unsigned cl = r16(b + c);
			if (cl < 6 || c + cl > len)
				break;
			if (key_eq(b + c + 6, sub, n)) {
				b += c;
				len = cl;
				found = 1;
				break;
			}
			c = al4(c + cl);
		}
		if (!found)
			goto fail;
		sub += n;
		while (*sub == '\\')
			sub++;
	}
	*buf = (void *)(b + val_off(b, len));
	if (plen)
		*plen = r16(b + 2);
	return 1;
fail:
	if (plen)
		*plen = 0;
	SetLastError(1813);
	return 0;
}

const struct k32_entry ver_table[] = {
	{ "GetFileVersionInfoSizeA", (void *)GetFileVersionInfoSizeA },
	{ "GetFileVersionInfoA", (void *)GetFileVersionInfoA },
	{ "VerQueryValueA", (void *)VerQueryValueA },
	{ 0, 0 }
};
