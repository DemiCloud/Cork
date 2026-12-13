/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 file and directory functions on top of INT 21h. Names are 8.3 in
 * the OEM charset (no LFN). A HANDLE is the DOS handle itself. DOS error
 * codes 1..0x5x coincide with the Win32 ones, so they are passed through. */
#include "guard.h"
#include "k32.h"
#include "crash.h"
#include "dos.h"
#include "util.h"
#include "names.h"

#define STD __attribute__((stdcall))
#define INVALID_HANDLE ((void *)-1)
#define MAXP 260
#define CHUNK 0x4000u

#define GENERIC_READ 0x80000000ul
#define GENERIC_WRITE 0x40000000ul

#define ERR_FILE_NOT_FOUND 2
#define ERR_PATH_NOT_FOUND 3
#define ERR_ACCESS_DENIED 5
#define ERR_INVALID_HANDLE 6
#define ERR_INVALID_PARAMETER 87
#define ERR_INSUFFICIENT_BUFFER 122
#define ERR_NEGATIVE_SEEK 131
#define ERR_ALREADY_EXISTS 183
#define ERR_NO_MORE_FILES 18

#define FA_DIRECTORY 0x10
#define FA_NORMAL 0x80

static int failed(int e)
{
	SetLastError((unsigned long)e);
	return 0;
}

static char upc(char c)
{
	return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static int is_alpha(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* Copy a path with '/' turned into '\\'. Returns 0, or -1 if unusable. */
static int norm_raw(const char *in, char *out)
{
	unsigned i;
	if (!in)
		return -1;
	for (i = 0; in[i]; i++) {
		if (i >= MAXP - 1)
			return -1;
		out[i] = in[i] == '/' ? '\\' : in[i];
	}
	out[i] = 0;
	if (!i)
		return -1;
	return 0;
}

/* The same, in the names DOSBox shows (drive view, 8.3). */
static int norm(const char *in, char *out)
{
	if (norm_raw(in, out))
		return -1;
	names_xlate(out);
	return 0;
}

/* Length of the "X:\" / "X:" / "\" root prefix. */
static unsigned root_len(const char *p)
{
	unsigned n = 0;
	if (is_alpha(p[0]) && p[1] == ':')
		n = 2;
	if (p[n] == '\\')
		n++;
	return n;
}

static void strip_trailing(char *p)
{
	unsigned rl = root_len(p), n = strlen(p);
	while (n > rl && n > 1 && p[n - 1] == '\\')
		p[--n] = 0;
}

/* Drive number (1 = A) of a root-path argument; NULL means the current drive. */
static int root_drive(const char *root)
{
	if (!root)
		return (int)dos_getdrive() + 1;
	if (is_alpha(root[0]) && root[1] == ':' && (root[2] == 0 || root[2] == '\\' || root[2] == '/'))
		return names_drive(upc(root[0]) - 'A' + 1);
	return -1;
}

/* d: 1 = A. INT 21h/4408h fails on CD-ROM drives, so fall back to a CWD query. */
int k32_drive_exists(int d)
{
	struct dosregs r;
	char cwd[64];
	r.ax = 0x4408;
	r.bx = (unsigned)d;
	r.cx = r.dx = 0;
	if (dos_call(&r) == 0)
		return 1;
	return dos_getcwd((unsigned)d, cwd) == 0;
}

/* DOS attributes of a path, or -1 (last error set). */
static int dos_attr(char *p, int *err)
{
	struct dosregs r;
	int e;
	r.ax = 0x4300;
	r.bx = r.cx = 0;
	r.dx = (unsigned)p;
	e = dos_call(&r);
	if (e) {
		*err = e;
		return -1;
	}
	return (int)(r.cx & 0xff);
}

/* DOSBox reports 2 for a file in a missing directory; Windows says 3. */
static int path_err(const char *p, int e)
{
	char d[MAXP];
	unsigned n = strlen(p), rl = root_len(p);
	int dummy;
	if (e != ERR_FILE_NOT_FOUND)
		return e;
	while (n > rl && p[n - 1] != '\\')
		n--;
	if (n <= rl)
		return e;
	memcpy(d, p, n);
	d[n] = 0;
	strip_trailing(d);
	if (dos_attr(d, &dummy) < 0)
		return ERR_PATH_NOT_FOUND;
	return e;
}

/* ---- CreateFile and handle I/O ---- */

STD void *CreateFileA(const char *name, unsigned long access, unsigned long share,
		      void *sa, unsigned long disp, unsigned long flags, void *tmpl)
{
	char p[MAXP];
	struct dosregs r;
	unsigned mode = 0, attr = flags & 0x27;
	int e, existed = 0, a;
	(void)share;
	(void)sa;
	(void)tmpl;
	if (norm(name, p)) {
		failed(ERR_PATH_NOT_FOUND);	/* Wine: NULL/empty name */
		return INVALID_HANDLE;
	}
	if ((access & GENERIC_READ) && (access & GENERIC_WRITE))
		mode = 2;
	else if (access & GENERIC_WRITE)
		mode = 1;
	r.bx = 0;
	r.dx = (unsigned)p;
	switch (disp) {
	case 1:		/* CREATE_NEW */
		r.ax = 0x5b00;
		r.cx = attr;
		e = dos_call(&r);
		break;
	case 2:		/* CREATE_ALWAYS */
		a = dos_attr(p, &e);
		if (a >= 0) {
			if (a & FA_DIRECTORY) {
				failed(ERR_ACCESS_DENIED);
				return INVALID_HANDLE;
			}
			existed = 1;
		}
		r.ax = 0x3c00;
		r.cx = attr;
		e = dos_call(&r);
		break;
	case 3:		/* OPEN_EXISTING */
		r.ax = 0x3d00 | mode;
		r.cx = 0;
		e = dos_call(&r);
		break;
	case 4:		/* OPEN_ALWAYS */
		r.ax = 0x3d00 | mode;
		r.cx = 0;
		e = dos_call(&r);
		if (!e) {
			existed = 1;
		} else if (e == ERR_FILE_NOT_FOUND) {
			r.ax = 0x3c00;
			r.cx = attr;
			r.dx = (unsigned)p;
			e = dos_call(&r);
		}
		break;
	case 5:		/* TRUNCATE_EXISTING */
		if (!(access & GENERIC_WRITE)) {
			failed(ERR_ACCESS_DENIED);
			return INVALID_HANDLE;
		}
		r.ax = 0x3d00 | mode;
		r.cx = 0;
		e = dos_call(&r);
		if (!e) {
			struct dosregs t;
			t.ax = 0x4000;
			t.bx = r.ax;
			t.cx = 0;
			t.dx = (unsigned)p;
			e = dos_call(&t);
			if (e) {
				struct dosregs c;
				c.ax = 0x3e00;
				c.bx = r.ax;
				c.cx = c.dx = 0;
				dos_call(&c);
			}
		}
		break;
	default:
		failed(ERR_INVALID_PARAMETER);
		return INVALID_HANDLE;
	}
	if (e) {
		e = path_err(p, e);
		crash_note_open(p, e);
		failed(e);
		return INVALID_HANDLE;
	}
	SetLastError(existed ? ERR_ALREADY_EXISTS : 0);
	return (void *)r.ax;
}

/* A read costs time on a real machine; see timeGetTime (winmm.c). */
volatile unsigned k32_io_pending;

/* Read-ahead for tiny sequential reads (a DOS call per byte is very slow).
 * One handle at a time; the DOS file pointer runs ahead of the logical one
 * by the unread bytes, so every other operation first calls k32_rc_sync. */
#define RC_SIZE 4096u
#define RC_SMALL 512u
static struct { int h; unsigned pos, len; unsigned char buf[RC_SIZE]; } rc = { -1 };

void k32_rc_sync(void)
{
	struct dosregs r;
	unsigned left;
	if (rc.h < 0)
		return;
	left = rc.len - rc.pos;
	if (left) {
		r.ax = 0x4201;
		r.bx = (unsigned)rc.h;
		r.cx = 0xffffu;
		r.dx = (unsigned)(0u - left) & 0xffffu;
		dos_call(&r);
	}
	rc.h = -1;
}

STD int ReadFile(void *h, void *buf, unsigned long n, unsigned long *got, void *ovl)
{
	struct dosregs r;
	unsigned long total = 0;
	int e;
	(void)ovl;
	k32_io_pending = 1;
	if (got)
		*got = 0;
	if ((int)h >= 5 && n < RC_SMALL) {
		while (total < n) {
			unsigned long c;
			if (rc.h == (int)h && rc.pos < rc.len) {
				c = rc.len - rc.pos;
				if (c > n - total)
					c = n - total;
				memcpy((char *)buf + total, rc.buf + rc.pos, c);
				rc.pos += (unsigned)c;
				total += c;
				continue;
			}
			k32_rc_sync();
			r.ax = 0x3f00;
			r.bx = (unsigned)(int)h;
			r.cx = RC_SIZE;
			r.dx = (unsigned)rc.buf;
			e = dos_call(&r);
			if (e) {
				if (got)
					*got = total;
				return failed(e);
			}
			if (!r.ax)
				break;
			rc.h = (int)h; rc.pos = 0; rc.len = r.ax;
		}
		if (got)
			*got = total;
		return 1;
	}
	k32_rc_sync();
	while (total < n) {
		unsigned long c = n - total;
		if (c > CHUNK)
			c = CHUNK;
		r.ax = 0x3f00;
		r.bx = (unsigned)(int)h;
		r.cx = (unsigned)c;
		r.dx = (unsigned)buf + (unsigned)total;
		guard_e9_line("rd", r.dx, *(volatile unsigned *)0x84);
		e = dos_call(&r);
		guard_e9_line("rd=", e, r.ax);
		if (e) {
			if (got)
				*got = total;
			return failed(e);
		}
		total += r.ax;
		if (r.ax < c)
			break;
	}
	if (got)
		*got = total;
	return 1;
}

STD int CloseHandle(void *h)
{
	struct dosregs r;
	int e;
	if ((unsigned)h >= 0x1000 && (k32_close_sync(h) || k32_map_close(h)))
		return 1;
	if ((int)h < 0)
		return failed(ERR_INVALID_HANDLE);
	k32_rc_sync();
	r.ax = 0x3e00;
	r.bx = (unsigned)(int)h;
	r.cx = r.dx = 0;
	e = dos_call(&r);
	return e ? failed(ERR_INVALID_HANDLE) : 1;
}

STD unsigned long SetFilePointer(void *h, long lo, long *hi, unsigned long method)
{
	struct dosregs r;
	int e;
	if (method > 2 || (int)h < 0) {
		failed((int)h < 0 ? ERR_INVALID_HANDLE : ERR_INVALID_PARAMETER);
		return 0xFFFFFFFFul;
	}
	k32_rc_sync();
	if (hi && *hi != ((method != 0 && lo < 0) ? -1L : 0L)) {
		failed(ERR_INVALID_PARAMETER);
		return 0xFFFFFFFFul;
	}
	r.ax = 0x4200 | (unsigned)method;
	r.bx = (unsigned)(int)h;
	r.cx = ((unsigned)lo >> 16) & 0xffffu;
	r.dx = (unsigned)lo & 0xffffu;
	e = dos_call(&r);
	if (e) {
		failed(method != 0 && lo < 0 ? ERR_NEGATIVE_SEEK : e);
		return 0xFFFFFFFFul;
	}
	if (hi)
		*hi = 0;
	SetLastError(0);
	return (r.dx << 16) | r.ax;
}

STD int SetEndOfFile(void *h)
{
	struct dosregs r;
	char dummy;
	int e;
	k32_rc_sync();
	r.ax = 0x4000;
	r.bx = (unsigned)(int)h;
	r.cx = 0;
	r.dx = (unsigned)&dummy;
	e = dos_call(&r);
	return e ? failed(e) : 1;
}

STD int FlushFileBuffers(void *h)
{
	struct dosregs r;
	int e;
	r.ax = 0x6800;
	r.bx = (unsigned)(int)h;
	r.cx = r.dx = 0;
	e = dos_call(&r);
	return e ? failed(e) : 1;
}

STD unsigned long GetFileType(void *h)
{
	struct dosregs r;
	r.ax = 0x4400;
	r.bx = (unsigned)(int)h;
	r.cx = r.dx = 0;
	if ((int)h < 0 || dos_call(&r)) {
		failed(ERR_INVALID_HANDLE);
		return 0;
	}
	return (r.dx & 0x80) ? 2 : 1;	/* FILE_TYPE_CHAR : FILE_TYPE_DISK */
}

/* ---- names and attributes ---- */

STD unsigned long GetFileAttributesA(const char *name)
{
	char p[MAXP];
	int a, e = ERR_FILE_NOT_FOUND;
	unsigned rl;
	if (norm(name, p)) {
		failed(ERR_INVALID_PARAMETER);
		return 0xFFFFFFFFul;
	}
	rl = root_len(p);
	/* a bare root has no directory entry; report it as a directory */
	if (rl && p[rl] == 0 && (rl == 1 || p[rl - 1] == '\\' || rl == 2)) {
		if (rl == 1 || k32_drive_exists(upc(p[0]) - 'A' + 1))
			return FA_DIRECTORY;
		failed(ERR_PATH_NOT_FOUND);
		return 0xFFFFFFFFul;
	}
	strip_trailing(p);
	a = dos_attr(p, &e);
	if (a < 0) {
		failed(path_err(p, e));
		return 0xFFFFFFFFul;
	}
	SetLastError(0);
	return a ? (unsigned long)a : FA_NORMAL;
}

STD int DeleteFileA(const char *name)
{
	char p[MAXP];
	struct dosregs r;
	int e;
	if (norm(name, p))
		return failed(ERR_INVALID_PARAMETER);
	r.ax = 0x4100;
	r.bx = r.cx = 0;
	r.dx = (unsigned)p;
	e = dos_call(&r);
	return e ? failed(e) : 1;
}

STD int CreateDirectoryA(const char *name, void *sa)
{
	char p[MAXP];
	struct dosregs r;
	int e, ea;
	(void)sa;
	if (norm(name, p))
		return failed(ERR_INVALID_PARAMETER);
	strip_trailing(p);
	r.ax = 0x3900;
	r.bx = r.cx = 0;
	r.dx = (unsigned)p;
	e = dos_call(&r);
	if (e == ERR_ACCESS_DENIED && dos_attr(p, &ea) >= 0)
		e = ERR_ALREADY_EXISTS;
	if (!e)
		names_commit();
	return e ? failed(e) : 1;
}

STD int RemoveDirectoryA(const char *name)
{
	char p[MAXP];
	struct dosregs r;
	int e;
	if (norm(name, p))
		return failed(ERR_INVALID_PARAMETER);
	strip_trailing(p);
	r.ax = 0x3a00;
	r.bx = r.cx = 0;
	r.dx = (unsigned)p;
	e = dos_call(&r);
	return e ? failed(e) : 1;
}

STD int MoveFileA(const char *from, const char *to)
{
	char a[MAXP], b[MAXP];
	int e, ea;
	if (norm(from, a) || norm(to, b))
		return failed(ERR_INVALID_PARAMETER);
	e = dos_rename(a, b);
	if (e == ERR_ACCESS_DENIED && dos_attr(b, &ea) >= 0)
		e = ERR_ALREADY_EXISTS;
	if (!e)
		names_commit();
	return e ? failed(e) : 1;
}

/* ---- directories ---- */

/* Current directory of `drive` (0 = default, 1 = A) as "X:\path". */
static int cur_dir(unsigned drive, char *out)
{
	char tmp[64];
	unsigned d = drive ? drive : dos_getdrive() + 1;
	int e = dos_getcwd(drive, tmp);
	out[0] = (char)('A' + d - 1);
	out[1] = ':';
	out[2] = '\\';
	out[3] = 0;
	if (e)
		return e;
	tmp[63] = 0;
	memcpy(out + 3, tmp, strlen(tmp) + 1);
	return 0;
}

static unsigned copy_out(const char *s, unsigned long n, char *buf)
{
	unsigned len = strlen(s);
	if (len + 1 > n)
		return len + 1;
	memcpy(buf, s, len + 1);
	return len;
}

STD unsigned long GetCurrentDirectoryA(unsigned long n, char *buf)
{
	char t[MAXP];
	int e = cur_dir(0, t);
	if (e) {
		failed(e);
		return 0;
	}
	names_longpath(t, sizeof t);
	names_back(t);
	return copy_out(t, n, buf);
}

STD int SetCurrentDirectoryA(const char *name)
{
	char p[MAXP];
	struct dosregs r;
	unsigned rl;
	int e = 0;
	if (norm(name, p))
		return failed(ERR_INVALID_PARAMETER);
	strip_trailing(p);
	rl = root_len(p);
	if (!(rl == 2 && p[2] == 0)) {
		r.ax = 0x3b00;
		r.bx = r.cx = 0;
		r.dx = (unsigned)p;
		e = dos_call(&r);
		if (e)
			return failed(e);
	}
	if (is_alpha(p[0]) && p[1] == ':') {
		unsigned d = (unsigned)(upc(p[0]) - 'A');
		r.ax = 0x0e00;
		r.bx = r.cx = 0;
		r.dx = d;
		dos_call(&r);
		if (dos_getdrive() != d)
			return failed(ERR_PATH_NOT_FOUND);
	}
	return 1;
}

/* Append the components of `s` (with "." and ".." resolved) to out[*len]. */
static void add_components(char *out, unsigned *len, const char *s)
{
	while (*s) {
		const char *c;
		unsigned n;
		while (*s == '\\')
			s++;
		if (!*s)
			break;
		c = s;
		while (*s && *s != '\\')
			s++;
		n = (unsigned)(s - c);
		if (n == 1 && c[0] == '.')
			continue;
		if (n == 2 && c[0] == '.' && c[1] == '.') {
			while (*len > 2 && out[*len - 1] != '\\')
				(*len)--;
			if (*len > 2)
				(*len)--;
			continue;
		}
		if (*len + 1 + n >= MAXP)
			break;
		out[(*len)++] = '\\';
		memcpy(out + *len, c, n);
		*len += n;
	}
	out[*len] = 0;
}

/* Full path into out[MAXP]; returns its length or 0. *fp = file part offset or -1. */
static unsigned full_path(const char *name, char *out, int *fp)
{
	char p[MAXP], base[MAXP];
	const char *rest = p;
	unsigned drive = 0, len, plen;
	if (norm_raw(name, p))
		return 0;
	plen = strlen(p);
	if (is_alpha(p[0]) && p[1] == ':') {
		drive = (unsigned)(upc(p[0]) - 'A' + 1);
		rest = p + 2;
	}
	out[1] = ':';
	if (drive) {
		out[0] = (char)('A' + drive - 1);
	} else {
		out[0] = (char)('A' + dos_getdrive());
		names_back(out);
	}
	len = 2;
	if (rest[0] != '\\') {
		if (cur_dir(drive ? (unsigned)names_drive((int)drive) : 0, base))
			base[3] = 0;
		names_longpath(base, sizeof base);
		add_components(out, &len, base + 2);
	}
	add_components(out, &len, rest);
	if (len == 2) {
		out[2] = '\\';
		out[3] = 0;
		len = 3;
	}
	if (p[plen - 1] == '\\' && out[len - 1] != '\\' && len + 1 < MAXP) {
		out[len++] = '\\';
		out[len] = 0;
	}
	*fp = -1;
	if (p[plen - 1] != '\\' && out[len - 1] != '\\') {
		unsigned i = len;
		while (out[i - 1] != '\\')
			i--;
		*fp = (int)i;
	}
	return len;
}

STD unsigned long GetFullPathNameA(const char *name, unsigned long n, char *buf, char **filepart)
{
	char t[MAXP];
	int fp;
	unsigned len = full_path(name, t, &fp);
	if (!len) {
		failed(ERR_INVALID_PARAMETER);
		return 0;
	}
	if (len + 1 > n)
		return len + 1;
	memcpy(buf, t, len + 1);
	if (filepart)
		*filepart = fp < 0 ? 0 : buf + fp;
	return len;
}

static int file_exists(const char *path)
{
	char t[MAXP];
	int e, a;
	if (norm(path, t))
		return 0;
	a = dos_attr(t, &e);
	return a >= 0 && !(a & FA_DIRECTORY);
}

STD unsigned long SearchPathA(const char *path, const char *file, const char *ext,
			      unsigned long n, char *buf, char **filepart)
{
	char cand[MAXP], dir[MAXP];
	unsigned flen, elen = ext ? strlen(ext) : 0, i;
	int has_ext = 0, has_dir = 0;
	if (!file) {
		failed(ERR_INVALID_PARAMETER);
		return 0;
	}
	flen = strlen(file);
	for (i = 0; i < flen; i++) {
		if (file[i] == '.')
			has_ext = 1;
		if (file[i] == '\\' || file[i] == '/' || file[i] == ':') {
			has_ext = 0;
			has_dir = 1;
		}
	}
	if (flen + elen + 2 >= MAXP) {
		failed(ERR_INVALID_PARAMETER);
		return 0;
	}
	/* directories: the path argument ('.' means the current directory) */
	{
		const char *s = path ? path : ".";
		for (;;) {
			unsigned dl = 0, cl;
			while (s[dl] && s[dl] != ';')
				dl++;
			if (has_dir)
				dl = 0;
			if (dl + flen + elen + 2 < MAXP) {
				memcpy(dir, s, dl);
				if (dl && dir[dl - 1] != '\\' && dir[dl - 1] != '/' && dir[dl - 1] != ':')
					dir[dl++] = '\\';
				memcpy(dir + dl, file, flen);
				cl = dl + flen;
				if (!has_ext && elen) {
					memcpy(dir + cl, ext, elen);
					cl += elen;
				}
				dir[cl] = 0;
				if (file_exists(dir)) {
					int fp;
					unsigned len = full_path(dir, cand, &fp);
					if (len + 1 > n)
						return len + 1;
					memcpy(buf, cand, len + 1);
					if (filepart)
						*filepart = fp < 0 ? 0 : buf + fp;
					return len;
				}
			}
			if (has_dir)
				break;
			while (*s && *s != ';')
				s++;
			if (!*s)
				break;
			s++;
		}
	}
	failed(ERR_FILE_NOT_FOUND);
	return 0;
}

/* ---- FindFirstFile / FindNextFile ---- */

struct find_data {
	unsigned long attr;
	unsigned long ctime[2], atime[2], mtime[2];
	unsigned long size_hi, size_lo, res0, res1;
	char name[MAXP];
	char alt[14];
};

_Static_assert(sizeof(struct find_data) == 320, "WIN32_FIND_DATAA layout");

struct find {
	int used;
	unsigned char dta[43];
	char dir[MAXP];		/* DOS directory searched, for long names */
};

static struct find finds[32];
static unsigned char dta_buf[128];

static unsigned days_from_civil(unsigned y, unsigned m, unsigned d)
{
	unsigned era, yoe, doy, doe;
	if (m <= 2)
		y--;
	era = y / 400;
	yoe = y - era * 400;
	doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

/* DOS date/time to a FILETIME (100 ns since 1601). */
static void dos_to_filetime(unsigned d, unsigned t, unsigned long *ft)
{
	unsigned y = (d >> 9) + 1980, m = (d >> 5) & 15, day = d & 31;
	unsigned long long secs, v;
	if (!d) {
		ft[0] = ft[1] = 0;
		return;
	}
	if (m < 1 || m > 12)
		m = 1;
	if (day < 1)
		day = 1;
	secs = (unsigned long long)(days_from_civil(y, m, day) + 134774u) * 86400u
	     + (t >> 11) * 3600u + ((t >> 5) & 63) * 60u + (t & 31) * 2u;
	v = secs * 10000000ull;
	ft[0] = (unsigned long)v;
	ft[1] = (unsigned long)(v >> 32);
}

/* The game sees the long name; the short one goes in cAlternateFileName. */
static void long_find(const struct find *f, struct find_data *fd)
{
	char out[MAXP];

	if (!names_map_on || !names_longname(f->dir, fd->name, out))
		return;
	memcpy(fd->alt, fd->name, strlen(fd->name) + 1);
	memcpy(fd->name, out, strlen(out) + 1);
}

static void fill_find(struct find_data *fd, const unsigned char *dta)
{
	unsigned attr = dta[0x15] & 0x37;
	unsigned t = dta[0x16] | (dta[0x17] << 8), d = dta[0x18] | (dta[0x19] << 8);
	unsigned i;
	memset(fd, 0, sizeof *fd);
	fd->attr = attr ? attr : FA_NORMAL;
	dos_to_filetime(d, t, fd->mtime);
	fd->ctime[0] = fd->atime[0] = fd->mtime[0];
	fd->ctime[1] = fd->atime[1] = fd->mtime[1];
	fd->size_lo = dta[0x1a] | (dta[0x1b] << 8) | ((unsigned long)dta[0x1c] << 16)
		    | ((unsigned long)dta[0x1d] << 24);
	for (i = 0; i < 12 && dta[0x1e + i]; i++)
		fd->name[i] = (char)dta[0x1e + i];
}

STD void *FindFirstFileA(const char *name, struct find_data *fd)
{
	char p[MAXP];
	struct dosregs r;
	unsigned i;
	int e;
	if (norm(name, p) || !fd) {
		failed(ERR_INVALID_PARAMETER);
		return INVALID_HANDLE;
	}
	for (i = 0; i < 32 && finds[i].used; i++)
		;
	if (i == 32) {
		failed(4);	/* ERROR_TOO_MANY_OPEN_FILES */
		return INVALID_HANDLE;
	}
	dos_setdta(dta_buf);
	r.ax = 0x4e00;
	r.bx = 0;
	r.cx = 0x16;	/* hidden, system, directory */
	r.dx = (unsigned)p;
	e = dos_call(&r);
	if (e) {
		failed(e == ERR_NO_MORE_FILES ? path_err(p, ERR_FILE_NOT_FOUND) : e);
		return INVALID_HANDLE;
	}
	memcpy(finds[i].dta, dta_buf, 43);
	finds[i].used = 1;
	{
		unsigned n = strlen(p);

		while (n && p[n - 1] != '\\' && p[n - 1] != ':')
			n--;
		memcpy(finds[i].dir, p, n);
		finds[i].dir[n] = 0;
	}
	fill_find(fd, dta_buf);
	long_find(&finds[i], fd);
	SetLastError(0);
	return &finds[i];
}

STD int FindNextFileA(void *h, struct find_data *fd)
{
	struct find *f = h;
	struct dosregs r;
	int e;
	if (f < finds || f >= finds + 32 || !f->used)
		return failed(ERR_INVALID_HANDLE);
	dos_setdta(dta_buf);
	memcpy(dta_buf, f->dta, 43);
	r.ax = 0x4f00;
	r.bx = r.cx = r.dx = 0;
	e = dos_call(&r);
	if (e)
		return failed(e);
	memcpy(f->dta, dta_buf, 43);
	fill_find(fd, dta_buf);
	long_find(f, fd);
	return 1;
}

STD int FindClose(void *h)
{
	struct find *f = h;
	if (f < finds || f >= finds + 32 || !f->used)
		return failed(ERR_INVALID_HANDLE);
	f->used = 0;
	return 1;
}

/* ---- drives ---- */

STD int GetDiskFreeSpaceA(const char *root, unsigned long *spc, unsigned long *bps,
			  unsigned long *freec, unsigned long *totalc)
{
	struct dosregs r;
	int d = root_drive(root);
	if (d < 0)
		return failed(ERR_PATH_NOT_FOUND);
	r.ax = 0x3600;
	r.bx = r.cx = 0;
	r.dx = (unsigned)d;
	dos_call(&r);	/* CF is undefined for AH=36h; AX=FFFFh means failure */
	if (r.ax == 0xffff)
		return failed(ERR_PATH_NOT_FOUND);
	if (spc)
		*spc = r.ax;
	if (bps)
		*bps = r.cx;
	if (freec)
		*freec = r.bx;
	if (totalc)
		*totalc = r.dx;
	return 1;
}

STD unsigned GetDriveTypeA(const char *root)
{
	struct dosregs r;
	int d = root_drive(root);
	if (d < 0)
		return 1;	/* DRIVE_NO_ROOT_DIR */
	r.ax = 0x4408;
	r.bx = (unsigned)d;
	r.cx = r.dx = 0;
	if (dos_call(&r))	/* IOCTL fails on CD-ROM drives */
		return (d > 2 && k32_drive_exists(d)) ? 5 : 1;
	if (r.ax == 0)	/* removable: floppies, otherwise assume optical */
		return d <= 2 ? 2 : 5;
	return 3;	/* DRIVE_FIXED */
}

STD int GetVolumeInformationA(const char *root, char *label, unsigned long lsize,
			      unsigned long *serial, unsigned long *maxcomp,
			      unsigned long *flags, char *fsname, unsigned long fssize)
{
	struct dosregs r;
	char pat[8];
	int d = root_drive(root);
	if (d < 0 || !k32_drive_exists(d))
		return failed(ERR_PATH_NOT_FOUND);
	if (label && lsize) {
		unsigned i = 0;
		label[0] = 0;
		pat[0] = (char)('A' + d - 1);
		memcpy(pat + 1, ":\\*.*", 6);
		dos_setdta(dta_buf);
		r.ax = 0x4e00;
		r.bx = 0;
		r.cx = 0x08;	/* volume label */
		r.dx = (unsigned)pat;
		if (!dos_call(&r)) {
			while (i < 11 && i + 1 < lsize && dta_buf[0x1e + i]) {
				label[i] = (char)dta_buf[0x1e + i];
				i++;
			}
			label[i] = 0;
		}
	}
	if (serial)
		*serial = 0x1A2B3C4Dul;	/* INT 21h AH=69h is not DPMI-translated */
	if (maxcomp)
		*maxcomp = 12;
	if (flags)
		*flags = 2;	/* FS_CASE_IS_PRESERVED */
	if (fsname && fssize) {
		if (fssize < 5) {
			SetLastError(ERR_INSUFFICIENT_BUFFER);
			return 0;
		}
		if (GetDriveTypeA(root) == 5)	/* Storm fingerprints the disc by "CDFS" */
			memcpy(fsname, "CDFS", 5);
		else
			memcpy(fsname, "FAT", 4);
	}
	return 1;
}

const struct k32_entry k32_file_table[] = {
	{ "CreateFileA", (void *)CreateFileA },
	{ "ReadFile", (void *)ReadFile },
	{ "CloseHandle", (void *)CloseHandle },
	{ "SetFilePointer", (void *)SetFilePointer },
	{ "SetEndOfFile", (void *)SetEndOfFile },
	{ "FlushFileBuffers", (void *)FlushFileBuffers },
	{ "GetFileType", (void *)GetFileType },
	{ "GetFileAttributesA", (void *)GetFileAttributesA },
	{ "DeleteFileA", (void *)DeleteFileA },
	{ "CreateDirectoryA", (void *)CreateDirectoryA },
	{ "RemoveDirectoryA", (void *)RemoveDirectoryA },
	{ "MoveFileA", (void *)MoveFileA },
	{ "GetCurrentDirectoryA", (void *)GetCurrentDirectoryA },
	{ "SetCurrentDirectoryA", (void *)SetCurrentDirectoryA },
	{ "GetFullPathNameA", (void *)GetFullPathNameA },
	{ "SearchPathA", (void *)SearchPathA },
	{ "FindFirstFileA", (void *)FindFirstFileA },
	{ "FindNextFileA", (void *)FindNextFileA },
	{ "FindClose", (void *)FindClose },
	{ "GetDiskFreeSpaceA", (void *)GetDiskFreeSpaceA },
	{ "GetDriveTypeA", (void *)GetDriveTypeA },
	{ "GetVolumeInformationA", (void *)GetVolumeInformationA },
	{ 0, 0 }
};
