/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 module, resource, process, environment, profile (.ini) and
 * exception functions. A module HANDLE is the image base address. */
#include "k32.h"
#include "dos.h"
#include "pe.h"
#include "util.h"
#include "trace.h"

#define STD __attribute__((stdcall))

#define K32_HANDLE ((void *)0xBFF70000)	/* fake handle of the built-in KERNEL32 */

STD unsigned long SetFilePointer(void *h, long lo, long *hi, unsigned long method);
STD int WriteFile(void *h, const void *buf, unsigned long n, unsigned long *w, void *ovl);

static unsigned char up(unsigned char c)
{
	return (c >= 'a' && c <= 'z') ? (unsigned char)(c - 32) : c;
}

static int ci_cmp(const char *a, const char *b)
{
	while (*a && up((unsigned char)*a) == up((unsigned char)*b))
		a++, b++;
	return (int)up((unsigned char)*a) - (int)up((unsigned char)*b);
}

static int ci_ncmp(const char *a, const char *b, unsigned n)
{
	unsigned i;
	for (i = 0; i < n; i++)
		if (up((unsigned char)a[i]) != up((unsigned char)b[i]))
			return 1;
	return 0;
}

static void *halloc(unsigned n)
{
	return HeapAlloc(0, 0, n ? n : 1);
}

/* ---- modules ---- */

static int is_k32_name(const char *name)
{
	const char *b = name, *p;
	unsigned n;
	for (p = name; *p; p++)
		if (*p == '\\' || *p == '/' || *p == ':')
			b = p + 1;
	n = strlen(b);
	if (n == 8)
		return ci_cmp(b, "KERNEL32") == 0;
	return n == 12 && ci_cmp(b, "KERNEL32.DLL") == 0;
}

/* Fake handles for the other built-in DLLs: BFF80000 + 10000 * index. */
static const char *const bnames[] = { "USER32", "GDI32", "VERSION", "ADVAPI32", "SHELL32",
	"WINMM", "CRTDLL", "COMDLG32", "DDRAW", "DSOUND" };
#define BI_BASE 0xBFF80000u

static void *builtin_handle(const char *name)
{
	const char *b = name, *p;
	unsigned n, i;
	for (p = name; *p; p++)
		if (*p == '\\' || *p == '/' || *p == ':')
			b = p + 1;
	n = strlen(b);
	if (n > 4 && ci_cmp(b + n - 4, ".DLL") == 0)
		n -= 4;
	for (i = 0; i < sizeof bnames / sizeof bnames[0]; i++)
		if (strlen(bnames[i]) == n && ci_ncmp(b, bnames[i], n) == 0)
			return (void *)(BI_BASE + i * 0x10000);
	return 0;
}

static const char *builtin_name(void *h)
{
	unsigned v = (unsigned)h;
	if (v < BI_BASE || (v & 0xFFFF) || (v - BI_BASE) / 0x10000 >= sizeof bnames / sizeof bnames[0])
		return 0;
	return bnames[(v - BI_BASE) / 0x10000];
}

STD void *GetModuleHandleA(const char *name)
{
	unsigned b;
	void *bh;
	if (!name)
		return (void *)pe_main_base();
	if (is_k32_name(name))
		return K32_HANDLE;
	if ((bh = builtin_handle(name)))
		return bh;
	b = pe_module_find(name);
	if (!b)
		SetLastError(126);
	return (void *)b;
}

STD unsigned long GetModuleFileNameA(void *mod, char *buf, unsigned long size)
{
	const char *p = pe_module_path(mod ? (unsigned)mod : pe_main_base());
	unsigned n;
	if (!p) {
		if (mod == K32_HANDLE)
			p = "C:\\WINDOWS\\SYSTEM\\KERNEL32.DLL";
		else {
			SetLastError(6);
			return 0;
		}
	}
	n = strlen(p);
	if (size == 0)
		return 0;
	if (n >= size)
		n = size - 1;
	memcpy(buf, p, n);
	buf[n] = 0;
	return n;
}

/* Windows 98 exports the W form but does not implement it. */
STD unsigned long GetModuleFileNameW(void *mod, unsigned short *buf, unsigned long size)
{
	(void)mod; (void)buf; (void)size;
	SetLastError(120);
	return 0;
}

STD void *LoadLibraryA(const char *name)
{
	unsigned b;
	void *bh;
	if (!name || !*name) {
		if (trace_on)
			dos_puts("LoadLibraryA (empty)\r\n");
		SetLastError(126);
		return 0;
	}
	if (is_k32_name(name))
		return K32_HANDLE;
	if ((bh = builtin_handle(name)))
		return bh;
	b = pe_load_library(name);
	if (!b)
		SetLastError(126);
	if (trace_on) {
		dos_puts("LoadLibraryA ");
		dos_puts(name);
		dos_puts(b ? " ok\r\n" : " FAILED\r\n");
	}
	return (void *)b;
}

STD int FreeLibrary(void *mod)
{
	if (mod == K32_HANDLE || builtin_name(mod))
		return 1;
	if (!pe_free_library((unsigned)mod)) {
		SetLastError(6);
		return 0;
	}
	return 1;
}

STD void *GetProcAddress(void *mod, const char *name)
{
	void *f = 0;
	unsigned ord = (unsigned)name;
	if (!name) {
		SetLastError(127);
		return 0;
	}
	if (mod == K32_HANDLE) {
		if (ord >= 0x10000)
			f = k32_lookup("KERNEL32.dll", name);
	} else if (builtin_name(mod)) {
		if (ord >= 0x10000) {
			char dll[16];
			unsigned n = strlen(builtin_name(mod));
			memcpy(dll, builtin_name(mod), n);
			memcpy(dll + n, ".dll", 5);
			f = k32_lookup(dll, name);
		}
	} else if (ord < 0x10000) {
		f = pe_proc_address((unsigned)mod, 0, ord);
	} else {
		f = pe_proc_address((unsigned)mod, name, 0);
	}
	if (!f)
		SetLastError(127);
	return f;
}

STD int DisableThreadLibraryCalls(void *mod)
{
	(void)mod;
	return 1;
}

/* ---- resources ---- */

static unsigned rd16(const unsigned char *p)
{
	return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned rd32(const unsigned char *p)
{
	return rd16(p) | (rd16(p + 2) << 16);
}

/* Find the entry for `id` (integer, or string if >= 0x10000) in the
 * directory at `dir`. A string of the form "#123" is the integer 123.
 * Returns the entry's offset field, or ~0u. */
static unsigned dir_find(const unsigned char *root, const unsigned char *dir,
			 const char *id, int first)
{
	unsigned nnamed = rd16(dir + 12), nid = rd16(dir + 14), i;
	const unsigned char *e = dir + 16;
	unsigned num = 0;
	int is_num = (unsigned)id < 0x10000;

	if (first)
		return nnamed + nid ? rd32(e + 4) : ~0u;
	if (is_num) {
		num = (unsigned)id;
	} else if (id[0] == '#') {
		const char *p = id + 1;
		is_num = 1;
		if (!*p)
			is_num = 0;
		for (; *p; p++) {
			if (*p < '0' || *p > '9') {
				is_num = 0;
				break;
			}
			num = num * 10 + (unsigned)(*p - '0');
		}
	}
	for (i = 0; i < nnamed + nid; i++, e += 8) {
		unsigned name = rd32(e);
		if (i < nnamed) {
			const unsigned char *s;
			unsigned len, k;
			if (is_num)
				continue;
			s = root + (name & 0x7fffffff);
			len = rd16(s);
			s += 2;
			for (k = 0; k < len; k++) {
				unsigned c = rd16(s + 2 * k);
				if (c > 0x7f || up((unsigned char)c) != up((unsigned char)id[k]))
					break;
			}
			if (k == len && id[k] == 0)
				return rd32(e + 4);
		} else if (is_num && name == num) {
			return rd32(e + 4);
		}
	}
	return ~0u;
}

static const unsigned char *rsrc_root(unsigned base, unsigned *size)
{
	const unsigned char *b = (const unsigned char *)base;
	unsigned pe;
	if (!base || b[0] != 'M' || b[1] != 'Z')
		return 0;
	pe = rd32(b + 0x3c);
	if (b[pe] != 'P' || b[pe + 1] != 'E')
		return 0;
	/* data directory 2 (resources) */
	if (rd32(b + pe + 24 + 96 + 16) == 0)
		return 0;
	*size = rd32(b + pe + 24 + 96 + 20);
	return b + rd32(b + pe + 24 + 96 + 16);
}

STD void *FindResourceExA(void *mod, const char *type, const char *name, unsigned short lang)
{
	extern STD void *FindResourceA(void *, const char *, const char *);
	(void)lang;	/* first language in the directory */
	return FindResourceA(mod, name, type);
}

STD void *FindResourceA(void *mod, const char *name, const char *type)
{
	unsigned sz, off;
	const unsigned char *root = rsrc_root(mod ? (unsigned)mod : pe_main_base(), &sz);
	if (!root) {
		SetLastError(1813);
		return 0;
	}
	off = dir_find(root, root, type, 0);
	if (off == ~0u || !(off & 0x80000000u)) {
		SetLastError(1813);	/* ERROR_RESOURCE_TYPE_NOT_FOUND */
		return 0;
	}
	off = dir_find(root, root + (off & 0x7fffffff), name, 0);
	if (off == ~0u || !(off & 0x80000000u)) {
		SetLastError(1814);	/* ERROR_RESOURCE_NAME_NOT_FOUND */
		return 0;
	}
	off = dir_find(root, root + (off & 0x7fffffff), 0, 1);	/* first language */
	if (off == ~0u || (off & 0x80000000u)) {
		SetLastError(1815);
		return 0;
	}
	return (void *)(root + off);	/* IMAGE_RESOURCE_DATA_ENTRY */
}

STD void *LoadResource(void *mod, void *res)
{
	if (!res) {
		SetLastError(87);
		return 0;
	}
	return (void *)((mod ? (unsigned)mod : pe_main_base()) + rd32((const unsigned char *)res));
}

STD void *LockResource(void *h)
{
	return h;
}

STD unsigned long SizeofResource(void *mod, void *res)
{
	(void)mod;
	return res ? rd32((const unsigned char *)res + 4) : 0;
}

STD int FreeResource(void *h)
{
	(void)h;
	return 0;
}

/* ---- process and environment ---- */

STD void *GetCurrentProcess(void)
{
	return (void *)-1;
}

STD int TerminateProcess(void *h, unsigned code)
{
	(void)h;
	dos_exit((int)(code & 0xff));
	return 0;
}

STD void GetStartupInfoA(unsigned long *si)
{
	memset(si, 0, 68);
	si[0] = 68;
	((unsigned short *)si)[24] = 1;	/* wShowWindow = SW_SHOWNORMAL */
}

STD unsigned WinExec(const char *cmd, unsigned show)
{
	(void)cmd;
	(void)show;
	return 2;	/* ERROR_FILE_NOT_FOUND: no process creation */
}

static char *cmdline;
extern const char *cmd_start_args;

STD char *GetCommandLineA(void)
{
	if (!cmdline) {
		const unsigned char *t = (const unsigned char *)loader_psp;
		unsigned len = t[0x80], i = 0, n, pl;
		const char *path = pe_module_path(pe_main_base());
		if (!path)
			path = "";
		pl = strlen(path);
		const char *ta = (const char *)t + 0x81;
		if (cmd_start_args) {	/* START /W prog args: the tail has START's switches too */
			ta = cmd_start_args;
			len = strlen(ta);
			while (i < len && (ta[i] == ' ' || ta[i] == '\t'))
				i++;
		} else {
			while (i < len && (t[0x81 + i] == ' ' || t[0x81 + i] == '\t'))
				i++;
			while (i < len && t[0x81 + i] > ' ')	/* skip the exe name */
				i++;
		}
		while (len > i && ta[len - 1] <= ' ')
			len--;
		cmdline = halloc(pl + (len - i) + 2);
		memcpy(cmdline, path, pl);
		n = pl;
		if (len > i) {
			if (cmd_start_args && ta[i] > ' ')
				cmdline[n++] = ' ';
			memcpy(cmdline + n, ta + i, len - i);
			n += len - i;
		}
		cmdline[n] = 0;
	}
	return cmdline;
}

/* Private environment: "A=B\0C=D\0\0" in a heap block. */
static char *env;
static unsigned env_len;	/* bytes up to and including the final NUL pair */

static void env_init(void)
{
	const char *p;
	unsigned seg, n = 0;
	if (env)
		return;
	seg = rd16((const unsigned char *)loader_psp + 0x2c);
	if (seg) {
		p = (const char *)(seg << 4);
		while (n < 32768 && (p[n] || p[n + 1]))
			n++;
		if (n >= 32768)
			n = 0;
		else if (n)
			n++;	/* last string's NUL */
	}
	env = halloc(n + 2);
	if (n)
		memcpy(env, (const char *)(seg << 4), n);
	env[n] = 0;
	env[n + 1] = 0;
	env_len = n + 1;
	if (n == 0)
		env_len = 2;
}

STD char *GetEnvironmentStrings(void)
{
	char *c;
	env_init();
	c = halloc(env_len + 1);
	memcpy(c, env, env_len);
	c[env_len] = 0;
	return c;
}

STD int FreeEnvironmentStringsA(char *p)
{
	return HeapFree(0, 0, p);
}

STD unsigned short *GetEnvironmentStringsW(void)
{
	unsigned short *w;
	unsigned i;
	env_init();
	w = halloc((env_len + 1) * 2);
	for (i = 0; i < env_len; i++)
		w[i] = (unsigned char)env[i];
	w[env_len] = 0;
	return w;
}

STD int FreeEnvironmentStringsW(unsigned short *p)
{
	return HeapFree(0, 0, p);
}

/* Entry for `name` in env, or 0. */
static char *env_find(const char *name)
{
	char *p = env;
	unsigned n = strlen(name);
	while (*p) {
		if (ci_ncmp(p, name, n) == 0 && p[n] == '=')
			return p;
		p += strlen(p) + 1;
	}
	return 0;
}

STD unsigned long GetEnvironmentVariableA(const char *name, char *buf, unsigned long size)
{
	char *e;
	unsigned n;
	env_init();
	e = name && *name ? env_find(name) : 0;
	if (!e) {
		SetLastError(203);	/* ERROR_ENVVAR_NOT_FOUND */
		return 0;
	}
	e += strlen(name) + 1;
	n = strlen(e);
	if (n + 1 > size)
		return n + 1;
	memcpy(buf, e, n + 1);
	return n;
}

STD int SetEnvironmentVariableA(const char *name, const char *value)
{
	char *e, *ne, *p;
	unsigned nl, vl, old = 0, used;
	env_init();
	if (!name || !*name) {
		SetLastError(87);
		return 0;
	}
	for (nl = 0; name[nl]; nl++)
		if (name[nl] == '=') {
			SetLastError(87);
			return 0;
		}
	vl = value ? strlen(value) : 0;
	e = env_find(name);
	if (e)
		old = strlen(e) + 1;
	ne = halloc(env_len + nl + vl + 3);
	/* copy everything but the old entry, then append the new one */
	p = ne;
	{
		const char *s = env;
		while (*s) {
			unsigned l = strlen(s) + 1;
			if (s != e) {
				memcpy(p, s, l);
				p += l;
			}
			s += l;
		}
	}
	if (value) {
		memcpy(p, name, nl);
		p[nl] = '=';
		memcpy(p + nl + 1, value, vl + 1);
		p += nl + vl + 2;
	}
	*p++ = 0;
	if (p == ne + 1)	/* empty environment: keep two NULs */
		*p++ = 0;
	used = (unsigned)(p - ne);
	(void)old;
	HeapFree(0, 0, env);
	env = ne;
	env_len = used;
	return 1;
}

/* ---- profile (.ini) files ---- */

static char *ini_read(const char *file, unsigned *len)
{
	void *h = CreateFileA(file, 0x80000000ul, 3, 0, 3, 0, 0);
	unsigned long n, got = 0;
	char *b;
	*len = 0;
	if (h == (void *)-1)
		return 0;
	n = SetFilePointer(h, 0, 0, 2);
	SetFilePointer(h, 0, 0, 0);
	if (n == (unsigned long)-1) {
		CloseHandle(h);
		return 0;
	}
	b = halloc(n + 1);
	if (n && (!ReadFile(h, b, n, &got, 0) || got != n)) {
		HeapFree(0, 0, b);
		CloseHandle(h);
		return 0;
	}
	CloseHandle(h);
	b[n] = 0;
	*len = n;
	return b;
}

struct line {
	const char *s;		/* start */
	unsigned len;		/* without line end */
	unsigned next;		/* offset of next line */
	int kind;		/* 0 blank/comment, 1 section, 2 key=value */
	const char *a;		/* section name / key */
	unsigned alen;
	const char *v;		/* value */
	unsigned vlen;
};

static int is_ws(char c)
{
	return c == ' ' || c == '\t';
}

static int next_line(const char *b, unsigned len, unsigned pos, struct line *l)
{
	unsigned e = pos, t;
	const char *s, *eq;
	if (pos >= len)
		return 0;
	while (e < len && b[e] != '\n')
		e++;
	l->next = e < len ? e + 1 : e;
	if (e > pos && b[e - 1] == '\r')
		e--;
	l->s = b + pos;
	l->len = e - pos;
	l->kind = 0;
	s = l->s;
	t = l->len;
	while (t && is_ws(*s))
		s++, t--;
	while (t && is_ws(s[t - 1]))
		t--;
	if (!t || *s == ';')
		return 1;
	if (*s == '[') {
		unsigned k;
		for (k = 1; k < t && s[k] != ']'; k++)
			;
		l->kind = 1;
		l->a = s + 1;
		l->alen = k - 1;
		return 1;
	}
	for (eq = s; eq < s + t && *eq != '='; eq++)
		;
	if (eq == s + t)
		return 1;
	l->kind = 2;
	l->a = s;
	l->alen = (unsigned)(eq - s);
	while (l->alen && is_ws(l->a[l->alen - 1]))
		l->alen--;
	l->v = eq + 1;
	l->vlen = (unsigned)(s + t - (eq + 1));
	while (l->vlen && is_ws(*l->v))
		l->v++, l->vlen--;
	return 1;
}

static int name_is(const char *a, unsigned alen, const char *n)
{
	return strlen(n) == alen && ci_ncmp(a, n, alen) == 0;
}

/* Append s[0..n) to out, never beyond cap. */
static unsigned put(char *out, unsigned pos, unsigned cap, const char *s, unsigned n)
{
	if (n > cap - pos)
		n = cap - pos;
	memcpy(out + pos, s, n);
	return pos + n;
}

/* Fill buf with the double-NUL list of section names (sec == NULL) or key
 * names of `sec`. Returns the length without the final NUL; a truncated
 * list ends in two NULs and returns size - 2. */
static unsigned long ini_enum(const char *b, unsigned len, const char *sec,
			      char *buf, unsigned long size)
{
	struct line l;
	unsigned pos = 0, n = 0, limit;
	int in = 0;

	if (size < 2) {
		buf[0] = 0;
		return 0;
	}
	limit = size - 2;
	for (; b && next_line(b, len, pos, &l); pos = l.next) {
		const char *name = 0;
		unsigned nl = 0;
		if (l.kind == 1) {
			in = sec && name_is(l.a, l.alen, sec);
			if (!sec) {
				name = l.a;
				nl = l.alen;
			}
		} else if (l.kind == 2 && in) {
			name = l.a;
			nl = l.alen;
		}
		if (!name || !nl)
			continue;
		if (n + nl + 1 > size - 1) {
			n = put(buf, n, limit, name, nl);
			buf[n] = 0;
			buf[n + 1] = 0;
			return n;
		}
		memcpy(buf + n, name, nl);
		n += nl;
		buf[n++] = 0;
	}
	buf[n] = 0;
	if (n == 0)
		buf[1] = 0;
	return n;
}

STD unsigned long GetPrivateProfileStringA(const char *sec, const char *key, const char *def,
					   char *buf, unsigned long size, const char *file)
{
	unsigned len, pos = 0, vlen;
	char *b = ini_read(file, &len);
	struct line l;
	int in = 0, found = 0;
	const char *val;
	unsigned long r;

	if (size == 0) {
		if (b)
			HeapFree(0, 0, b);
		return 0;
	}
	if (!sec || !key) {
		r = ini_enum(b, len, sec, buf, size);
		if (b)
			HeapFree(0, 0, b);
		return r;
	}
	for (; b && next_line(b, len, pos, &l); pos = l.next) {
		if (l.kind == 1) {
			in = name_is(l.a, l.alen, sec);
		} else if (l.kind == 2 && in && name_is(l.a, l.alen, key)) {
			found = 1;
			break;
		}
	}
	if (found) {
		val = l.v;
		vlen = l.vlen;
		if (vlen >= 2 && (val[0] == '"' || val[0] == '\'') && val[vlen - 1] == val[0]) {
			val++;
			vlen -= 2;
		}
	} else {
		val = def ? def : "";
		vlen = strlen(val);
	}
	if (vlen > size - 1)
		vlen = size - 1;
	memcpy(buf, val, vlen);
	buf[vlen] = 0;
	if (b)
		HeapFree(0, 0, b);
	return vlen;
}

STD unsigned GetPrivateProfileIntA(const char *sec, const char *key, int def, const char *file)
{
	char t[40];
	const char *p = t;
	unsigned v = 0;
	int neg = 0;
	if (!sec || !key)
		return (unsigned)def;
	GetPrivateProfileStringA(sec, key, "\x01", t, sizeof t, file);
	if (t[0] == 1)
		return (unsigned)def;
	while (is_ws(*p))
		p++;
	if (*p == '-')
		neg = 1, p++;
	while (*p >= '0' && *p <= '9')
		v = v * 10 + (unsigned)(*p++ - '0');
	return neg ? (unsigned)(-(int)v) : v;
}

/* Insert "key=value\r\n" at offset `at` of out (current length *o). */
static void insert_kv(char *out, unsigned *o, unsigned at, const char *key, const char *val)
{
	unsigned kl = strlen(key), vl = strlen(val), m = kl + vl + 3, i;
	for (i = *o; i > at; i--)
		out[i - 1 + m] = out[i - 1];
	memcpy(out + at, key, kl);
	out[at + kl] = '=';
	memcpy(out + at + kl + 1, val, vl);
	out[at + m - 2] = '\r';
	out[at + m - 1] = '\n';
	*o += m;
}

STD int WritePrivateProfileStringA(const char *sec, const char *key, const char *val,
				   const char *file)
{
	unsigned len, pos = 0, o = 0, cap, ins = 0;
	char *b, *out;
	struct line l;
	int in = 0, secfound = 0, done = 0, changed = 0;
	int del_sec = key == 0;
	void *h;
	unsigned long w = 0;

	if (!sec || !file)
		return 1;	/* flush request: nothing is cached */
	b = ini_read(file, &len);
	if (!b) {
		b = halloc(1);
		b[0] = 0;
		len = 0;
	}
	cap = len + strlen(sec) + (key ? strlen(key) : 0) + (val ? strlen(val) : 0) + 32;
	out = halloc(cap + 1);
	for (; next_line(b, len, pos, &l); pos = l.next) {
		int skip = 0;
		if (l.kind == 1) {
			if (in && !done && !del_sec && val) {
				insert_kv(out, &o, ins, key, val);
				done = changed = 1;
			}
			in = name_is(l.a, l.alen, sec);
			if (in) {
				secfound = 1;
				if (del_sec)
					skip = changed = 1;
			}
		} else if (in && del_sec) {
			skip = 1;
		} else if (in && l.kind == 2 && !done && name_is(l.a, l.alen, key)) {
			done = changed = skip = 1;
			if (val) {
				o = put(out, o, cap, key, strlen(key));
				out[o++] = '=';
				o = put(out, o, cap, val, strlen(val));
				out[o++] = '\r';
				out[o++] = '\n';
				ins = o;
			}
		}
		if (!skip) {
			o = put(out, o, cap, l.s, l.len);
			out[o++] = '\r';
			out[o++] = '\n';
			if (in && l.kind != 0)
				ins = o;
		}
	}
	if (in && !done && !del_sec && val) {
		insert_kv(out, &o, ins, key, val);
		changed = 1;
	} else if (!secfound && !del_sec && val) {
		o = put(out, o, cap, "[", 1);
		o = put(out, o, cap, sec, strlen(sec));
		o = put(out, o, cap, "]\r\n", 3);
		insert_kv(out, &o, o, key, val);
		changed = 1;
	}
	HeapFree(0, 0, b);
	if (!changed) {
		HeapFree(0, 0, out);
		return 1;
	}
	h = CreateFileA(file, 0x40000000ul, 0, 0, 2, 0x80, 0);
	if (h == (void *)-1) {
		HeapFree(0, 0, out);
		return 0;
	}
	if (o)
		WriteFile(h, out, o, &w, 0);
	CloseHandle(h);
	HeapFree(0, 0, out);
	return w == o;
}

/* ---- exceptions ---- */

STD void RaiseException(unsigned long code, unsigned long flags, unsigned long n, const void *args)
{
	(void)flags;
	(void)n;
	(void)args;
	dos_puts("RaiseException ");
	put_hex(code);
	dos_puts("\r\n");
	dos_exit(1);
}

STD void RtlUnwind(void *target, void *ip, void *rec, void *ret)
{
	(void)target;
	(void)ip;
	(void)rec;
	(void)ret;
}

STD long UnhandledExceptionFilter(void *info)
{
	(void)info;
	return 1;	/* EXCEPTION_EXECUTE_HANDLER */
}

const struct k32_entry k32_mod_table[] = {
	{ "GetModuleHandleA", (void *)GetModuleHandleA },
	{ "GetModuleFileNameA", (void *)GetModuleFileNameA },
	{ "GetModuleFileNameW", (void *)GetModuleFileNameW },
	{ "LoadLibraryA", (void *)LoadLibraryA },
	{ "FreeLibrary", (void *)FreeLibrary },
	{ "GetProcAddress", (void *)GetProcAddress },
	{ "DisableThreadLibraryCalls", (void *)DisableThreadLibraryCalls },
	{ "FindResourceA", (void *)FindResourceA },
	{ "FindResourceExA", (void *)FindResourceExA },
	{ "LoadResource", (void *)LoadResource },
	{ "LockResource", (void *)LockResource },
	{ "SizeofResource", (void *)SizeofResource },
	{ "FreeResource", (void *)FreeResource },
	{ "GetCommandLineA", (void *)GetCommandLineA },
	{ "GetCurrentProcess", (void *)GetCurrentProcess },
	{ "TerminateProcess", (void *)TerminateProcess },
	{ "GetStartupInfoA", (void *)GetStartupInfoA },
	{ "GetEnvironmentStrings", (void *)GetEnvironmentStrings },
	{ "GetEnvironmentStringsA", (void *)GetEnvironmentStrings },
	{ "GetEnvironmentStringsW", (void *)GetEnvironmentStringsW },
	{ "FreeEnvironmentStringsA", (void *)FreeEnvironmentStringsA },
	{ "FreeEnvironmentStringsW", (void *)FreeEnvironmentStringsW },
	{ "GetEnvironmentVariableA", (void *)GetEnvironmentVariableA },
	{ "SetEnvironmentVariableA", (void *)SetEnvironmentVariableA },
	{ "WinExec", (void *)WinExec },
	{ "GetPrivateProfileStringA", (void *)GetPrivateProfileStringA },
	{ "GetPrivateProfileIntA", (void *)GetPrivateProfileIntA },
	{ "WritePrivateProfileStringA", (void *)WritePrivateProfileStringA },
	{ "RaiseException", (void *)RaiseException },
	{ "RtlUnwind", (void *)RtlUnwind },
	{ "UnhandledExceptionFilter", (void *)UnhandledExceptionFilter },
	{ 0, 0 }
};
