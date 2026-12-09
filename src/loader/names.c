/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Long names to the 8.3 names DOSBox Pure shows, and the Windows 98 drive
 * view. The short name rule is DBP_Make8dot3FileName (dosbox-pure
 * src/dos/drives.cpp): a name that is not valid 8.3 becomes its first four
 * and last four base characters (invalid characters become '_'), plus up to
 * three extension characters. A collision in one directory (rare) is not
 * handled here; a packed archive carries a name map instead. */
#include "names.h"
#include "util.h"

int names_win98;

int names_drive(int d)
{
	if (names_win98 && d == 4)
		return 3;	/* D: is the archive, which DOSBox Pure mounts as C: */
	if (names_win98 && d == 5)
		return 4;	/* E: is the CD, which DOSBox Pure mounts as D: */
	return d;
}

/* A path DOSBox gave us (cwd, full path), as the game sees it. */
void names_back(char *p)
{
	if (names_win98 && p[0] >= 'C' && p[0] <= 'D' && p[1] == ':')
		p[0]++;	/* DOSBox C: is the game's D:, DOSBox D: its E: */
}

static char up(char c)
{
	return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

static int valid(char c)
{
	const char *s;

	if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
		return 1;
	if ((unsigned char)c >= 128 || c == '*' || c == '?')
		return 1;
	for (s = "!#$%&'()-@^_`{}~"; *s; s++)
		if (*s == c)
			return 1;
	return 0;
}

/* Shortens component [s, s+n) into out; returns the new length (<= n). */
static unsigned shorten(const char *s, unsigned n, char *out)
{
	unsigned base = n, ext = 0, i, o = 0, left, right;
	int dot = -1, ok = 1;

	if (n == 0 || (n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.')) {
		memcpy(out, s, n);
		return n;
	}
	for (i = n; i-- > 0;)
		if (s[i] == '.') {
			dot = (int)i;
			break;
		}
	if (dot >= 0) {
		base = (unsigned)dot;
		ext = n - 1 - base;
	}
	for (i = 0; i < n; i++)
		if (!valid(s[i]) && (int)i != dot)
			ok = 0;
	if (base <= 8 && ext <= 3 && ok) {
		memcpy(out, s, n);
		return n;
	}
	left = base > 8 ? 4 : base;
	right = base > 8 ? 4 : 0;
	for (i = 0; i < left; i++)
		out[o++] = valid(s[i]) ? up(s[i]) : '_';
	for (i = 0; i < right; i++)
		out[o++] = valid(s[base - right + i]) ? up(s[base - right + i]) : '_';
	if (!base)
		out[o++] = '_';
	if (ext) {
		out[o++] = '.';
		for (i = 0; i < (ext > 3 ? 3 : ext); i++)
			out[o++] = valid(s[dot + 1 + i]) ? up(s[dot + 1 + i]) : '_';
	}
	return o;
}

/* ---- the name map (docs/longnames.md, specification version 1) ---- */

#define MAP_ENTS 4096
#define MAP_POOL 131072

int names_map_on;
int (*names_cwd)(char *out);
void (*names_persist)(const char *short_path, const char *long_path);

static char pool[MAP_POOL];
static unsigned pool_n;
static struct { unsigned s, l; } ents[MAP_ENTS];
static unsigned nents;
static char pend_s[NAMES_MAXP], pend_l[NAMES_MAXP];
static int pend_on;

/* Equal, ignoring ASCII case? */
static int ieq(const char *a, unsigned an, const char *b, unsigned bn)
{
	unsigned i;

	if (an != bn)
		return 0;
	for (i = 0; i < an; i++)
		if (up(a[i]) != up(b[i]))
			return 0;
	return 1;
}

static int add_ent(const char *s, unsigned sn, const char *l, unsigned ln)
{
	unsigned i;

	if (nents >= MAP_ENTS || pool_n + sn + ln + 2 > MAP_POOL)
		return -1;
	ents[nents].s = pool_n;
	for (i = 0; i < sn; i++)
		pool[pool_n++] = up(s[i]);
	pool[pool_n++] = 0;
	ents[nents].l = pool_n;
	for (i = 0; i < ln; i++)
		pool[pool_n++] = l[i];
	pool[pool_n++] = 0;
	nents++;
	return 0;
}

static int find_short(const char *s, unsigned n)
{
	unsigned i;

	for (i = 0; i < nents; i++)
		if (ieq(pool + ents[i].s, strlen(pool + ents[i].s), s, n))
			return (int)i;
	return -1;
}

static int find_long(const char *l, unsigned n)
{
	unsigned i;

	for (i = 0; i < nents; i++)
		if (ieq(pool + ents[i].l, strlen(pool + ents[i].l), l, n))
			return (int)i;
	return -1;
}

int names_map_load(const char *data, unsigned len)
{
	static const char hdr[] = "CORK-NAMES 1";
	unsigned i, n = sizeof hdr - 1;

	nents = 0;
	pool_n = 0;
	names_map_on = 0;
	if (len < n || memcmp(data, hdr, n))
		return -1;
	i = n;
	if (i < len && data[i] == '\r')
		i++;
	if (i < len && data[i] != '\n')
		return -1;
	while (i < len) {
		unsigned b = ++i, e, t;

		for (e = b; e < len && data[e] != '\n'; e++)
			;
		i = e;
		if (e > b && data[e - 1] == '\r')
			e--;
		for (t = b; t < e && data[t] != '\t'; t++)
			;
		if (t > b && t + 1 < e)
			add_ent(data + b, t - b, data + t + 1, e - t - 1);
	}
	names_map_on = 1;
	return 0;
}

unsigned names_map_count(void)
{
	return nents;
}

/* A strict 8.3 component (as cork-pack's Valid83). */
static int v83char(char c)
{
	const char *s;

	c = up(c);
	if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
		return 1;
	for (s = "!#$%&'()-@^_`{}~"; *s; s++)
		if (*s == c)
			return 1;
	return 0;
}

static int valid83(const char *s, unsigned n)
{
	unsigned i, base = n, ext = 0;
	int dot = -1;

	for (i = n; i-- > 0;)
		if (s[i] == '.') {
			dot = (int)i;
			break;
		}
	if (dot >= 0) {
		base = (unsigned)dot;
		ext = n - 1 - base;
		if (!ext || ext > 3)
			return 0;
	}
	if (!base || base > 8)
		return 0;
	for (i = 0; i < n; i++)
		if ((int)i != dot && !v83char(s[i]))
			return 0;
	return 1;
}

/* A directory on the way: its long and short paths relative to C:\. */
struct walk {
	char lp[NAMES_MAXP], sp[NAMES_MAXP];
	unsigned ln, sn;
};

static int walk_add(struct walk *w, const char *l, unsigned ln, const char *s, unsigned sn)
{
	if (w->ln + 1 + ln >= NAMES_MAXP || w->sn + 1 + sn >= NAMES_MAXP)
		return -1;
	if (w->ln)
		w->lp[w->ln++] = '\\';
	memcpy(w->lp + w->ln, l, ln);
	w->ln += ln;
	w->lp[w->ln] = 0;
	if (w->sn)
		w->sp[w->sn++] = '\\';
	memcpy(w->sp + w->sn, s, sn);
	w->sn += sn;
	w->sp[w->sn] = 0;
	return 0;
}

static void walk_up(struct walk *w)
{
	while (w->ln && w->lp[w->ln - 1] != '\\')
		w->ln--;
	if (w->ln)
		w->ln--;
	w->lp[w->ln] = 0;
	while (w->sn && w->sp[w->sn - 1] != '\\')
		w->sn--;
	if (w->sn)
		w->sn--;
	w->sp[w->sn] = 0;
}

/* The last component of the path [p, p+n). */
static const char *last_comp(const char *p, unsigned n, unsigned *len)
{
	unsigned i = n;

	while (i && p[i - 1] != '\\')
		i--;
	*len = n - i;
	return p + i;
}

/* Candidate "<sp>\<name>" into out; returns its length. */
static unsigned join(const struct walk *w, const char *name, unsigned n, char *out)
{
	unsigned o = 0;

	if (w->sn) {
		memcpy(out, w->sp, w->sn);
		o = w->sn;
		out[o++] = '\\';
	}
	memcpy(out + o, name, n);
	return o + n;
}

/* A component DOS gave us (a short name): descends into it. */
static void walk_short(struct walk *w, const char *c, unsigned n)
{
	char cand[NAMES_MAXP];
	int i;

	if (n == 1 && c[0] == '.')
		return;
	if (n == 2 && c[0] == '.' && c[1] == '.') {
		walk_up(w);
		return;
	}
	if (w->sn + 1 + n >= NAMES_MAXP)
		return;
	i = find_short(cand, join(w, c, n, cand));
	if (i >= 0) {
		unsigned ll;
		const char *l = last_comp(pool + ents[i].l, strlen(pool + ents[i].l), &ll);

		walk_add(w, l, ll, c, n);
	} else {
		walk_add(w, c, n, c, n);
	}
}

/* Short name for the long component name[0..n) in directory w: the first 8
 * base-32 characters of the FNV-1a hash of the upper-cased long path, plus the
 * long name's extension if it is valid; a counter is hashed in on a
 * collision. Returns the length written to out. */
static unsigned hashed_short(const struct walk *w, const char *name, unsigned n, char *out)
{
	static const char b32[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
	const unsigned long long prime = 1099511628211ull;
	unsigned counter, i, o, ext = 0, dot = n;

	for (i = n; i-- > 0;)
		if (name[i] == '.') {
			dot = i;
			break;
		}
	if (dot < n) {
		ext = n - 1 - dot;
		if (ext > 3)
			ext = 0;
		for (i = dot + 1; i < n; i++)
			if (!v83char(name[i]))
				ext = 0;
	}
	for (counter = 0;; counter++) {
		unsigned long long h = 14695981039346656037ull;
		char cand[NAMES_MAXP];

		for (i = 0; i < w->ln; i++)
			h = (h ^ (unsigned char)up(w->lp[i])) * prime;
		if (w->ln)
			h = (h ^ '\\') * prime;
		for (i = 0; i < n; i++)
			h = (h ^ (unsigned char)up(name[i])) * prime;
		if (counter) {
			char dec[12];
			unsigned dn = 0, v = counter;

			h = h * prime;	/* the NUL byte */
			while (v) {
				dec[dn++] = (char)('0' + v % 10);
				v /= 10;
			}
			while (dn)
				h = (h ^ (unsigned char)dec[--dn]) * prime;
		}
		for (o = 0; o < 8; o++)
			out[o] = b32[(unsigned)(h >> (59 - 5 * o)) & 31];
		if (ext) {
			out[o++] = '.';
			for (i = 0; i < ext; i++)
				out[o++] = up(name[dot + 1 + i]);
		}
		if (find_short(cand, join(w, out, o, cand)) < 0)
			return o;
	}
}

/* One component of a game's path: writes the component DOS should see to out
 * and returns its length. */
static unsigned step(struct walk *w, const char *d, unsigned n, int last, char *out)
{
	char cand[NAMES_MAXP], lcand[NAMES_MAXP], sh[NAMES_MAXP];
	unsigned i, sn, ln = 0;
	int idx, wild = 0;

	for (i = 0; i < n; i++)
		if (d[i] == '*' || d[i] == '?')
			wild = 1;
	if (wild || (n == 1 && d[0] == '.') || (n == 2 && d[0] == '.' && d[1] == '.')) {
		walk_short(w, d, n);
		memcpy(out, d, n);
		return n;
	}
	if (w->ln + 1 + n >= NAMES_MAXP || w->sn + 1 + n >= NAMES_MAXP) {
		memcpy(out, d, n);
		return n;
	}
	/* already a short name in the map: it stands for itself */
	if (find_short(cand, join(w, d, n, cand)) >= 0) {
		walk_short(w, d, n);
		memcpy(out, d, n);
		return n;
	}
	if (w->ln) {
		memcpy(lcand, w->lp, w->ln);
		lcand[w->ln] = '\\';
		ln = w->ln + 1;
	}
	memcpy(lcand + ln, d, n);
	ln += n;
	idx = find_long(lcand, ln);
	if (idx >= 0) {
		const char *s = last_comp(pool + ents[idx].s, strlen(pool + ents[idx].s), &sn);

		walk_add(w, d, n, s, sn);
		memcpy(out, s, sn);
		return sn;
	}
	if (valid83(d, n)) {
		walk_add(w, d, n, d, n);
		memcpy(out, d, n);
		return n;
	}
	sn = hashed_short(w, d, n, sh);
	if (last) {
		memcpy(pend_l, lcand, ln);
		pend_l[ln] = 0;
		i = join(w, sh, sn, pend_s);
		pend_s[i] = 0;
		pend_on = 1;
	}
	walk_add(w, d, n, sh, sn);
	memcpy(out, sh, sn);
	return sn;
}

/* Directory walk state for the DOS current directory (`C:\a\b`), or fail. */
static int walk_cwd(struct walk *w, char *drive)
{
	char cwd[NAMES_MAXP], *d, *e;

	w->ln = w->sn = 0;
	w->lp[0] = w->sp[0] = 0;
	if (!names_cwd || names_cwd(cwd) || !cwd[0])
		return -1;
	*drive = up(cwd[0]);
	for (d = cwd + 3; *d; d = *e ? e + 1 : e) {
		for (e = d; *e && *e != '\\'; e++)
			;
		if (e > d)
			walk_short(w, d, (unsigned)(e - d));
	}
	return 0;
}

/* Translates the part of p after the drive through the map. Returns 0 to
 * leave the path to the plain 8.3 rule (another drive, or no cwd). */
static int map_xlate(char *p)
{
	char tmp[NAMES_MAXP], drive = 0, cd;
	struct walk w;
	char *r = p, *d, *e;
	unsigned o = 0;

	if (p[0] && p[1] == ':') {
		drive = up(p[0]);
		r = p + 2;
	}
	if (walk_cwd(&w, &cd))
		return 0;
	if (!drive)
		drive = cd;
	if (drive != 'C')
		return 0;
	if (*r == '\\' || (r != p && drive != cd)) {
		w.ln = w.sn = 0;	/* from the root */
		w.lp[0] = w.sp[0] = 0;
	}
	memcpy(tmp, p, (unsigned)(r - p));
	o = (unsigned)(r - p);
	for (d = r; *d;) {
		unsigned sn, last;
		char *s;

		if (*d == '\\') {
			if (o + 1 >= NAMES_MAXP)
				break;
			tmp[o++] = *d++;
			continue;
		}
		for (e = d; *e && *e != '\\'; e++)
			;
		for (s = e; *s == '\\'; s++)
			;
		last = !*s;
		{
			char out[NAMES_MAXP];

			sn = step(&w, d, (unsigned)(e - d), (int)last, out);
			if (o + sn >= NAMES_MAXP)
				break;
			memcpy(tmp + o, out, sn);
			o += sn;
		}
		d = e;
	}
	tmp[o] = 0;
	memcpy(p, tmp, o + 1);
	return 1;
}

void names_commit(void)
{
	if (!pend_on)
		return;
	pend_on = 0;
	if (find_short(pend_s, strlen(pend_s)) >= 0)
		return;
	if (add_ent(pend_s, strlen(pend_s), pend_l, strlen(pend_l)))
		return;
	if (names_persist)
		names_persist(pend_s, pend_l);
}

/* The long name of the file `name` in DOS directory `dir` ("" = current):
 * copied to out and returns 1 if the map has one. */
int names_longname(const char *dir, const char *name, char *out)
{
	struct walk w;
	char cand[NAMES_MAXP], cd, *d, *e, path[NAMES_MAXP];
	unsigned n = strlen(name), ll;
	const char *l;
	int i;

	if (!names_map_on || strlen(dir) >= NAMES_MAXP)
		return 0;
	memcpy(path, dir, strlen(dir) + 1);
	if (walk_cwd(&w, &cd))
		return 0;
	d = path;
	if (d[0] && d[1] == ':') {
		if (up(d[0]) != 'C')
			return 0;
		d += 2;
		cd = 'C';
	}
	if (cd != 'C')
		return 0;
	if (*d == '\\') {
		w.ln = w.sn = 0;
		w.lp[0] = w.sp[0] = 0;
	}
	for (; *d; d = *e ? e + 1 : e) {
		for (e = d; *e && *e != '\\'; e++)
			;
		if (e > d)
			walk_short(&w, d, (unsigned)(e - d));
	}
	if (w.sn + 1 + n >= NAMES_MAXP)
		return 0;
	i = find_short(cand, join(&w, name, n, cand));
	if (i < 0)
		return 0;
	l = last_comp(pool + ents[i].l, strlen(pool + ents[i].l), &ll);
	memcpy(out, l, ll);
	out[ll] = 0;
	return 1;
}

/* A DOS path (`C:\K7Q2M9XA\DATA`) as the game sees it: short names the map
 * knows become their long names. size is the buffer size. */
void names_longpath(char *p, unsigned size)
{
	struct walk w;
	char tmp[NAMES_MAXP], cand[NAMES_MAXP], *d, *e;
	unsigned o = 0, ll;
	int i;

	if (!names_map_on || p[1] != ':' || up(p[0]) != 'C' || size > NAMES_MAXP)
		return;
	w.ln = w.sn = 0;
	w.lp[0] = w.sp[0] = 0;
	memcpy(tmp, p, 2);
	o = 2;
	for (d = p + 2; *d;) {
		const char *l = d;
		unsigned n;

		if (*d == '\\') {
			if (o + 1 >= size)
				return;
			tmp[o++] = *d++;
			continue;
		}
		for (e = d; *e && *e != '\\'; e++)
			;
		n = (unsigned)(e - d);
		if (w.sn + 1 + n >= NAMES_MAXP)
			return;
		i = find_short(cand, join(&w, d, n, cand));
		if (i >= 0) {
			l = last_comp(pool + ents[i].l, strlen(pool + ents[i].l), &ll);
			if (o + ll >= size)
				return;
			memcpy(tmp + o, l, ll);
			o += ll;
			walk_add(&w, l, ll, d, n);
		} else {
			if (o + n >= size)
				return;
			memcpy(tmp + o, d, n);
			o += n;
			walk_add(&w, d, n, d, n);
		}
		d = e;
	}
	tmp[o] = 0;
	memcpy(p, tmp, o + 1);
}

void names_xlate(char *p)
{
	char *r = p;

	pend_on = 0;
	if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') {
		int d = names_drive(up(p[0]) - 'A' + 1);
		p[0] = (char)('A' + d - 1);
		r = p + 2;
	}
	if (names_map_on && map_xlate(p))
		return;
	/* A component is shortened into tmp first (writing in place would
	 * clobber input not yet read, e.g. ".hidden" -> "_.HID"), then the rest
	 * of the path is moved up if the result is shorter. It is never longer. */
	while (*r) {
		char *e = r, tmp[16];
		unsigned len, n, i, tail;

		if (*r == '\\') {
			r++;
			continue;
		}
		while (*e && *e != '\\')
			e++;
		len = (unsigned)(e - r);
		n = shorten(r, len, tmp);
		tail = strlen(e) + 1;	/* with the NUL */
		if (n < len) {
			char *d = e - (len - n);

			for (i = 0; i < tail; i++)
				d[i] = e[i];
		}
		for (i = 0; i < n; i++)
			r[i] = tmp[i];
		r += n;
	}
}
