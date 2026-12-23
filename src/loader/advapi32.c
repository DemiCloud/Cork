/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* ADVAPI32 built-ins: an in-memory registry (ANSI functions, Windows 98
 * semantics; error codes from Wine's kernelbase/registry.c).
 *
 * Limits: nothing persists. The registry starts empty unless CORK.REG
 * (REGEDIT4 text: [HKEY_...\\path] headers, "name"="str", "name"=dword:XXXXXXXX,
 * @="str"; other lines ignored) exists in the current directory. Values are stored as given (no Unicode); HKCR, HKU, HKCC and HKDD are
 * independent trees (no alias of HKLM\SOFTWARE\Classes); security
 * attributes, classes and the access mask are ignored; RegDeleteKeyA removes
 * subkeys too, as on Windows 9x; deleted key memory is not freed, so handles
 * to it stay safe and fail with ERROR_INVALID_HANDLE. */
#include "k32.h"
#include "util.h"
#include "names.h"
#include "trace.h"
#include "dos.h"

#define STD __attribute__((stdcall))
#define HEAP_ZERO 8

enum {
	ERR_OK = 0, ERR_FILE_NOT_FOUND = 2, ERR_INVALID_HANDLE = 6,
	ERR_NOT_ENOUGH_MEMORY = 8, ERR_INVALID_PARAMETER = 87, ERR_MORE_DATA = 234,
	ERR_NO_MORE_ITEMS = 259, ERR_BADKEY = 1010,
	REG_SZ = 1, REG_EXPAND_SZ = 2, REG_MULTI_SZ = 7,
	REG_CREATED_NEW_KEY = 1, REG_OPENED_EXISTING_KEY = 2,
	KEY_MAGIC = 0x4b455931
};

struct val {
	struct val *next;
	char *name;
	unsigned type, len;
	unsigned char *data;
};

struct key {
	unsigned magic;
	struct key *next, *child, *parent;
	struct val *vals;
	char *name;
};

#define NROOTS 7
static struct key roots[NROOTS];	/* index = hkey - 0x80000000 */

static void reg_load(void);

static struct key *root_of(void *h)
{
	unsigned v = (unsigned)h - 0x80000000u;
	static int loaded;

	if (!loaded) {
		loaded = 1;
		reg_load();
	}
	if (v >= NROOTS || v == 4)
		return 0;
	roots[v].magic = KEY_MAGIC;
	return &roots[v];
}

static struct key *key_of(void *h)
{
	struct key *k = root_of(h);

	if (k)
		return k;
	if ((unsigned)h < 0x1000 || ((unsigned)h & 3))
		return 0;
	k = h;
	return k->magic == KEY_MAGIC ? k : 0;
}

static char lc(char c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int ieq(const char *a, const char *b, unsigned n)
{
	unsigned i;

	for (i = 0; i < n; i++)
		if (lc(a[i]) != lc(b[i]))
			return 0;
	return b[n] == 0;
}

static char *dup(const char *s, unsigned n)
{
	char *p = HeapAlloc(0, 0, n + 1);

	if (p) {
		memcpy(p, s, n);
		p[n] = 0;
	}
	return p;
}

/* Child `name` (n chars) of k, or 0. */
static struct key *child_of(struct key *k, const char *name, unsigned n)
{
	struct key *c;

	for (c = k->child; c; c = c->next)
		if (ieq(name, c->name, n))
			return c;
	return 0;
}

static struct key *child_add(struct key *k, const char *name, unsigned n)
{
	struct key *c = HeapAlloc(0, HEAP_ZERO, sizeof *c), **pp;

	if (!c)
		return 0;
	c->name = dup(name, n);
	if (!c->name)
		return 0;
	c->magic = KEY_MAGIC;
	c->parent = k;
	for (pp = &k->child; *pp; pp = &(*pp)->next)
		;
	*pp = c;
	return c;
}

/* Walk a backslash path from k. create: add missing keys (*made set).
 * Returns 0 and *err on failure. Empty components are skipped. */
static struct key *walk(struct key *k, const char *path, int create, int *made, long *err)
{
	*made = 0;
	while (path && *path) {
		unsigned n = 0;
		struct key *c;

		while (*path == '\\')
			path++;
		while (path[n] && path[n] != '\\')
			n++;
		if (!n)
			break;
		c = child_of(k, path, n);
		if (!c) {
			if (!create) {
				*err = ERR_FILE_NOT_FOUND;
				return 0;
			}
			c = child_add(k, path, n);
			if (!c) {
				*err = ERR_NOT_ENOUGH_MEMORY;
				return 0;
			}
			*made = 1;
		}
		k = c;
		path += n;
	}
	return k;
}

static struct val *val_find(struct key *k, const char *name)
{
	struct val *v;

	if (!name)
		name = "";
	for (v = k->vals; v; v = v->next)
		if (ieq(name, v->name, strlen(name)))
			return v;
	return 0;
}

STD long RegOpenKeyExA(void *h, const char *sub, unsigned opt, unsigned sam, void **out)
{
	struct key *k = key_of(h);
	long err = 0;
	int made;

	(void)opt;
	(void)sam;
	if (trace_on && sub) {
		dos_puts("  RegOpenKeyExA ");
		dos_puts(sub);
		dos_puts("\r\n");
	}
	if (!out)
		return ERR_INVALID_PARAMETER;
	*out = 0;
	if (!k)
		return ERR_INVALID_HANDLE;
	k = walk(k, sub, 0, &made, &err);
	if (!k)
		return err;
	if (!sub || !*sub) {
		*out = h;	/* the key itself (roots stay roots) */
		return ERR_OK;
	}
	*out = k;
	return ERR_OK;
}

STD long RegOpenKeyA(void *h, const char *sub, void **out)
{
	return RegOpenKeyExA(h, sub, 0, 0, out);
}

STD long RegCreateKeyExA(void *h, const char *sub, unsigned reserved, char *cls, unsigned opt,
			 unsigned sam, void *sa, void **out, unsigned *disp)
{
	struct key *k = key_of(h);
	long err = 0;
	int made;

	(void)cls;
	(void)opt;
	(void)sam;
	(void)sa;
	if (!out)
		return ERR_BADKEY;
	if (reserved)
		return ERR_INVALID_PARAMETER;
	if (!k)
		return ERR_INVALID_HANDLE;
	k = walk(k, sub, 1, &made, &err);
	if (!k)
		return err;
	if (disp)
		*disp = made ? REG_CREATED_NEW_KEY : REG_OPENED_EXISTING_KEY;
	*out = (sub && *sub) ? (void *)k : h;
	return ERR_OK;
}

STD long RegCreateKeyA(void *h, const char *sub, void **out)
{
	return RegCreateKeyExA(h, sub, 0, 0, 0, 0, 0, out, 0);
}

STD long RegCloseKey(void *h)
{
	if (!h)
		return ERR_INVALID_HANDLE;
	return key_of(h) ? ERR_OK : ERR_INVALID_HANDLE;
}

STD long RegSetValueExA(void *h, const char *name, unsigned reserved, unsigned type,
			const unsigned char *data, unsigned n)
{
	struct key *k = key_of(h);
	struct val *v;
	unsigned char *copy;

	(void)reserved;
	if (!k)
		return ERR_INVALID_HANDLE;
	if (!data && n)
		return ERR_INVALID_PARAMETER;
	if (!name)
		name = "";
	if (data && n && (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ) &&
	    data[n - 1] && !data[n])
		n++;	/* the caller forgot to count the terminator */
	copy = HeapAlloc(0, 0, n ? n : 1);
	if (!copy)
		return ERR_NOT_ENOUGH_MEMORY;
	if (n)
		memcpy(copy, data, n);
	v = val_find(k, name);
	if (!v) {
		struct val **pp;

		v = HeapAlloc(0, HEAP_ZERO, sizeof *v);
		if (!v)
			return ERR_NOT_ENOUGH_MEMORY;
		v->name = dup(name, strlen(name));
		if (!v->name)
			return ERR_NOT_ENOUGH_MEMORY;
		for (pp = &k->vals; *pp; pp = &(*pp)->next)
			;
		*pp = v;
	} else {
		HeapFree(0, 0, v->data);
	}
	v->type = type;
	v->len = n;
	v->data = copy;
	return ERR_OK;
}

/* ---- CORK.REG preseed ---- */
static const struct { const char *n; unsigned i; } hk_names[] = {
	{ "HKEY_CLASSES_ROOT", 0 }, { "HKEY_CURRENT_USER", 1 }, { "HKEY_LOCAL_MACHINE", 2 },
	{ "HKEY_USERS", 3 }, { "HKEY_CURRENT_CONFIG", 5 }, { "HKEY_DYN_DATA", 6 }
};

/* Unescape the quoted string at *pp into out; *pp ends after the closing quote. */
static unsigned reg_str(char **pp, char *out, unsigned n)
{
	char *p = *pp + 1;
	unsigned o = 0;

	while (*p && *p != '"') {
		if (*p == '\\' && p[1])
			p++;
		if (o + 1 < n)
			out[o++] = *p;
		p++;
	}
	out[o] = 0;
	*pp = *p ? p + 1 : p;
	return o;
}

static int hexval(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	c = lc(c);
	return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static void reg_line(char *p, struct key **cur)
{
	char name[256], val[512];
	char *e;
	unsigned n, i, d = 0;
	int made;
	long err;

	if (*p == '[') {
		for (e = p + 1; *e && *e != ']'; e++)
			;
		*e = 0;
		*cur = 0;
		for (i = 0; i < 6; i++) {
			n = strlen(hk_names[i].n);
			if (strlen(p + 1) >= n && (p[1 + n] == '\\' || !p[1 + n])) {
				char sv = p[1 + n];

				p[1 + n] = 0;
				d = ieq(p + 1, hk_names[i].n, n);
				p[1 + n] = sv;
				if (!d)
					continue;
				*cur = walk(&roots[hk_names[i].i], p + 1 + n, 1, &made, &err);
				break;
			}
		}
		return;
	}
	if (!*cur)
		return;
	if (*p == '@') {
		name[0] = 0;
		p++;
	} else if (*p == '"') {
		reg_str(&p, name, sizeof name);
	} else {
		return;
	}
	if (*p++ != '=')
		return;
	if (*p == '"') {
		n = reg_str(&p, val, sizeof val);
		RegSetValueExA(*cur, name, 0, REG_SZ, (unsigned char *)val, n + 1);
	} else if (!memcmp(p, "dword:", 6)) {
		for (p += 6; (*p >= '0' && *p <= '9') || (lc(*p) >= 'a' && lc(*p) <= 'f'); p++)
			d = d * 16 + (*p <= '9' ? *p - '0' : lc(*p) - 'a' + 10);
		RegSetValueExA(*cur, name, 0, 4, (unsigned char *)&d, 4);
	} else if (!memcmp(p, "hex", 3) && (p[3] == ':' || p[3] == '(')) {
		unsigned type = 3, cnt = 0, v;
		unsigned char *b;

		if (!name[0] && p[-2] == '@')
			return;	/* Win98 REGEDIT drops @=hex: */
		p += 3;
		if (*p == '(') {
			for (type = 0, p++; hexval(*p) >= 0; p++)
				type = type * 16 + hexval(*p);
			if (*p++ != ')')
				return;
		}
		if (*p++ != ':')
			return;
		b = HeapAlloc(0, 0, strlen(p) / 2 + 2);
		if (!b)
			return;
		for (;;) {
			while (*p == ' ' || *p == '\t')
				p++;
			if (hexval(*p) < 0)
				break;
			for (v = 0, i = 0; i < 2 && hexval(*p) >= 0; i++, p++)
				v = v * 16 + hexval(*p);
			b[cnt++] = v;
			while (*p == ' ' || *p == '\t')
				p++;
			if (*p != ',')
				break;
			p++;
		}
		b[cnt] = 1;	/* stored byte for byte: stop RegSetValueExA adding a NUL */
		RegSetValueExA(*cur, name, 0, type, b, cnt);
		HeapFree(0, 0, b);
	}
}

/* Merge a REGEDIT4 file into the registry; a missing file is ignored. */
static void reg_import(const char *path)
{
	static char buf[32768];
	struct key *cur = 0;
	char *p, *e;
	int h = dos_open(path), n;

	if (h < 0)
		return;
	n = dos_read(h, buf, sizeof buf - 1);
	dos_close(h);
	if (n <= 0)
		return;
	buf[n] = 0;
	for (p = buf; *p; p = e) {
		for (e = p; *e && *e != '\n'; e++)
			;
		if (*e)
			*e++ = 0;
		if (e - 2 >= p && e[-2] == '\r')
			e[-2] = 0;
		/* a trailing '\' continues the value on the next line (hex wrap);
		 * join in place, dropping the indent */
		for (;;) {
			unsigned l = strlen(p);
			char *q = e, *ne;

			if (!l || p[l - 1] != '\\' || !*e)
				break;
			for (ne = q; *ne && *ne != '\n'; ne++)
				;
			if (*ne)
				*ne++ = 0;
			if (ne - 2 >= q && ne[-2] == '\r')
				ne[-2] = 0;
			while (*q == ' ' || *q == '\t')
				q++;
			for (l--; (p[l] = *q) != 0; l++, q++)	/* dest < src: forward copy is safe */
				;
			e = ne;
		}
		reg_line(p, &cur);
	}
}

/* CORK.REG in the current directory, then (Windows 98 view) every file the
 * shell's REGEDIT command recorded in C:\CORK\REGS.LST, one path per line. */
static void reg_load(void)
{
	static char list[1024];
	char path[260];
	char *p, *e;
	int h, n;

	reg_import("CORK.REG");
	if (!names_win98 || (h = dos_open("C:\\CORK\\REGS.LST")) < 0)
		return;
	n = dos_read(h, list, sizeof list - 1);
	dos_close(h);
	if (n <= 0)
		return;
	list[n] = 0;
	for (p = list; *p; p = e) {
		unsigned i;

		for (e = p; *e && *e != '\n'; e++)
			;
		if (*e)
			*e++ = 0;
		for (i = 0; p[i] && p[i] != '\r' && i < sizeof path - 1; i++)
			path[i] = p[i];
		path[i] = 0;
		if (i) {
			names_xlate(path);
			reg_import(path);
		}
	}
}

/* Copy a value out. In/out *count is the buffer size; ERROR_MORE_DATA leaves
 * the buffer untouched and reports the needed size. */
static long val_out(struct val *v, unsigned *type, unsigned char *data, unsigned *count)
{
	if (type)
		*type = v->type;
	if (data && count) {
		if (*count < v->len) {
			*count = v->len;
			return ERR_MORE_DATA;
		}
		memcpy(data, v->data, v->len);
	}
	if (count)
		*count = v->len;
	return ERR_OK;
}

STD long RegQueryValueExA(void *h, const char *name, unsigned *reserved, unsigned *type,
			  unsigned char *data, unsigned *count)
{
	struct key *k = key_of(h);
	struct val *v;

	if ((data && !count) || reserved)
		return ERR_INVALID_PARAMETER;
	if (!k)
		return ERR_INVALID_HANDLE;
	if (!data && count)
		*count = 0;
	v = val_find(k, name);
	if (trace_on) {
		dos_puts("  RegQueryValueExA ");
		dos_puts(name ? name : "(default)");
		dos_puts(v ? "\r\n" : " MISSING\r\n");
	}
	if (!v)
		return ERR_FILE_NOT_FOUND;
	if (!data && count) {
		if (type)
			*type = v->type;
		*count = v->len;
		return ERR_OK;
	}
	return val_out(v, type, data, count);
}

STD long RegEnumValueA(void *h, unsigned idx, char *name, unsigned *ncount, unsigned *reserved,
		       unsigned *type, unsigned char *data, unsigned *count)
{
	struct key *k = key_of(h);
	struct val *v;
	unsigned len;

	if ((data && !count) || reserved || !name || !ncount)
		return ERR_INVALID_PARAMETER;
	if (!k)
		return ERR_INVALID_HANDLE;
	for (v = k->vals; v && idx; v = v->next)
		idx--;
	if (!v)
		return ERR_NO_MORE_ITEMS;
	len = strlen(v->name);
	if (len >= *ncount)
		return ERR_MORE_DATA;
	memcpy(name, v->name, len + 1);
	*ncount = len;
	return val_out(v, type, data, count);
}

STD long RegEnumKeyExA(void *h, unsigned idx, char *name, unsigned *ncount, unsigned *reserved,
		       char *cls, unsigned *ccount, void *ft)
{
	struct key *k = key_of(h), *c;
	unsigned len;

	(void)cls;
	(void)ft;
	if (reserved)
		return ERR_INVALID_PARAMETER;
	if (!k)
		return ERR_INVALID_HANDLE;
	if (!name || !ncount)
		return ERR_INVALID_PARAMETER;
	for (c = k->child; c && idx; c = c->next)
		idx--;
	if (!c)
		return ERR_NO_MORE_ITEMS;
	len = strlen(c->name);
	if (len >= *ncount)
		return ERR_MORE_DATA;
	memcpy(name, c->name, len + 1);
	*ncount = len;
	if (ccount)
		*ccount = 0;
	return ERR_OK;
}

STD long RegQueryInfoKeyA(void *h, char *cls, unsigned *ccls, unsigned *reserved, unsigned *nsub,
	unsigned *maxsub, unsigned *maxcls, unsigned *nval, unsigned *maxname, unsigned *maxdata,
	unsigned *sec, void *ft)
{
	struct key *k = key_of(h), *c;
	struct val *v;
	unsigned n = 0, longest = 0, nv = 0, maxn = 0, maxd = 0;

	(void)cls;
	(void)reserved;
	(void)sec;
	(void)ft;
	if (!k)
		return ERR_INVALID_HANDLE;
	if (ccls)
		*ccls = 0;
	for (c = k->child; c; c = c->next) {
		unsigned l = strlen(c->name);

		n++;
		if (l > longest)
			longest = l;
	}
	for (v = k->vals; v; v = v->next) {
		unsigned l = strlen(v->name);

		nv++;
		if (l > maxn)
			maxn = l;
		if (v->len > maxd)
			maxd = v->len;
	}
	if (nsub)
		*nsub = n;
	if (maxsub)
		*maxsub = longest;
	if (maxcls)
		*maxcls = 0;
	if (nval)
		*nval = nv;
	if (maxname)
		*maxname = maxn;
	if (maxdata)
		*maxdata = maxd;
	return ERR_OK;
}

STD long RegEnumKeyA(void *h, unsigned idx, char *name, unsigned size)
{
	unsigned n = size;

	return RegEnumKeyExA(h, idx, name, &n, 0, 0, 0, 0);
}

STD long RegDeleteValueA(void *h, const char *name)
{
	struct key *k = key_of(h);
	struct val **pp;

	if (!k)
		return ERR_INVALID_HANDLE;
	if (!name)
		name = "";
	for (pp = &k->vals; *pp; pp = &(*pp)->next)
		if (ieq(name, (*pp)->name, strlen(name))) {
			*pp = (*pp)->next;
			return ERR_OK;
		}
	return ERR_FILE_NOT_FOUND;
}

static void kill_tree(struct key *k)
{
	struct key *c;

	k->magic = 0;
	for (c = k->child; c; c = c->next)
		kill_tree(c);
}

STD long RegDeleteKeyA(void *h, const char *sub)
{
	struct key *k = key_of(h), **pp;
	long err = 0;
	int made;

	if (!k)
		return ERR_INVALID_HANDLE;
	if (!sub || !*sub)
		return ERR_INVALID_PARAMETER;
	k = walk(k, sub, 0, &made, &err);
	if (!k)
		return err;
	if (!k->parent)
		return ERR_INVALID_PARAMETER;
	for (pp = &k->parent->child; *pp; pp = &(*pp)->next)
		if (*pp == k) {
			*pp = k->next;
			break;
		}
	kill_tree(k);
	return ERR_OK;
}

STD long RegFlushKey(void *key)
{
	(void)key;
	return ERR_OK;
}

STD int GetUserNameA(char *buf, unsigned long *size)
{
	if (*size < 7) {
		*size = 7;
		SetLastError(122);	/* ERROR_INSUFFICIENT_BUFFER */
		return 0;
	}
	memcpy(buf, "Player", 7);
	*size = 7;
	return 1;
}

const struct k32_entry adv_table[] = {
	{ "GetUserNameA", (void *)GetUserNameA },
	{ "RegOpenKeyExA", (void *)RegOpenKeyExA },
	{ "RegOpenKeyA", (void *)RegOpenKeyA },
	{ "RegCreateKeyExA", (void *)RegCreateKeyExA },
	{ "RegCreateKeyA", (void *)RegCreateKeyA },
	{ "RegCloseKey", (void *)RegCloseKey },
	{ "RegSetValueExA", (void *)RegSetValueExA },
	{ "RegQueryValueExA", (void *)RegQueryValueExA },
	{ "RegEnumValueA", (void *)RegEnumValueA },
	{ "RegEnumKeyExA", (void *)RegEnumKeyExA },
	{ "RegEnumKeyA", (void *)RegEnumKeyA },
	{ "RegQueryInfoKeyA", (void *)RegQueryInfoKeyA },
	{ "RegDeleteValueA", (void *)RegDeleteValueA },
	{ "RegDeleteKeyA", (void *)RegDeleteKeyA },
	{ "RegFlushKey", (void *)RegFlushKey },
	{ 0, 0 }
};
