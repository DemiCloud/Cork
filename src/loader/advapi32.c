/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* ADVAPI32 built-ins: an in-memory registry (ANSI functions, Windows 98
 * semantics; error codes from Wine's kernelbase/registry.c).
 *
 * Limits: nothing persists and nothing is preseeded (no measured game reads
 * it); values are stored as given (no Unicode); HKCR, HKU, HKCC and HKDD are
 * independent trees (no alias of HKLM\SOFTWARE\Classes); security
 * attributes, classes and the access mask are ignored; RegDeleteKeyA removes
 * subkeys too, as on Windows 9x; deleted key memory is not freed, so handles
 * to it stay safe and fail with ERROR_INVALID_HANDLE. */
#include "k32.h"
#include "util.h"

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

static struct key *root_of(void *h)
{
	unsigned v = (unsigned)h - 0x80000000u;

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
	{ "RegDeleteValueA", (void *)RegDeleteValueA },
	{ "RegDeleteKeyA", (void *)RegDeleteKeyA },
	{ "RegFlushKey", (void *)RegFlushKey },
	{ 0, 0 }
};
