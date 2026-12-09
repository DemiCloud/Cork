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

void names_xlate(char *p)
{
	char *r = p;

	if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') {
		int d = names_drive(up(p[0]) - 'A' + 1);
		p[0] = (char)('A' + d - 1);
		r = p + 2;
	}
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
