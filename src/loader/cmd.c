/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* The commands a Windows 98 startup batch file (doszer's WINDOWS.BAT) uses:
 *   REGEDIT /S file    remember the .REG file; the program's registry loads it
 *   RUNDLL dll,entry   accepted and ignored (video mode setting)
 *   START /W program   run the PE in the directory the batch file changed to
 * DOSBox Pure's shell has none of them, and no way to change into a long
 * directory name, so the commands live here and START reads the batch file's
 * CD line itself. */
#include "cmd.h"
#include "dos.h"
#include "names.h"
#include "util.h"
#include "trace.h"

int __attribute__((stdcall)) SetCurrentDirectoryA(const char *name);

#define REGS_LST "C:\\CORK\\REGS.LST"
#define BATCH "C:\\WINDOWS.BAT"

static char up(char c)
{
	return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

/* Does s start with word (case-insensitive) followed by end or a blank? */
static int word_is(const char *s, const char *word)
{
	while (*word)
		if (up(*s++) != *word++)
			return 0;
	return *s == 0 || *s == ' ' || *s == '\t' || *s == '/';
}

/* Base name of the program path, upper-cased, no extension. */
static void prog_name(const char *prog, char *out, unsigned size)
{
	const char *p, *b = prog;
	unsigned n = 0;

	for (p = prog; *p; p++)
		if (*p == '\\' || *p == ':')
			b = p + 1;
	for (; *b && *b != '.' && n + 1 < size; b++)
		out[n++] = up(*b);
	out[n] = 0;
}

static char *skip_blanks(char *s)
{
	while (*s == ' ' || *s == '\t')
		s++;
	return s;
}

/* Next argument of *pp: switches (/x) are skipped, quotes removed. */
static char *next_arg(char **pp)
{
	char *s = skip_blanks(*pp), *a;

	while (*s == '/') {
		while (*s && *s != ' ' && *s != '\t')
			s++;
		s = skip_blanks(s);
	}
	if (*s == '"') {
		a = ++s;
		while (*s && *s != '"')
			s++;
	} else {
		a = s;
		while (*s && *s != ' ' && *s != '\t')
			s++;
	}
	if (*s)
		*s++ = 0;
	*pp = s;
	return *a ? a : 0;
}

static void say(const char *a, const char *b)
{
	dos_puts(a);
	dos_puts(b);
	dos_puts("\r\n");
}

/* Appends path to REGS_LST unless it is already listed. */
static void remember_reg(const char *path)
{
	static char buf[1024];
	struct dosregs r;
	unsigned n = strlen(path), i;
	int h = dos_open(REGS_LST), got = 0;

	if (h >= 0) {
		got = dos_read(h, buf, sizeof buf - 1);
		dos_close(h);
		if (got < 0)
			got = 0;
		buf[got] = 0;
		for (i = 0; i + n <= (unsigned)got; i++)
			if (!memcmp(buf + i, path, n) && (i == 0 || buf[i - 1] == '\n') &&
			    (buf[i + n] == '\r' || buf[i + n] == '\n' || buf[i + n] == 0))
				return;
	}
	r.ax = h >= 0 ? 0x3d02 : 0x3c00;
	r.bx = 0;
	r.cx = 0;
	r.dx = (unsigned)REGS_LST;
	if (dos_call(&r)) {
		say("cork: cannot write ", REGS_LST);
		return;
	}
	h = (int)r.ax;
	dos_seek(h, 0, 2);
	r.ax = 0x4000;
	r.bx = (unsigned)h;
	r.cx = n;
	r.dx = (unsigned)path;
	dos_call(&r);
	r.ax = 0x4000;
	r.bx = (unsigned)h;
	r.cx = 2;
	r.dx = (unsigned)"\r\n";
	dos_call(&r);
	dos_close(h);
}

/* Changes to the directory the batch file's last "D:" and "CD" lines named
 * (DOS can't: long names). Returns 0 if there was nothing to do. */
static void enter_batch_dir(void)
{
	static char buf[2048];
	char drv[3] = { 0, 0, 0 }, dir[260], path[260];
	char *p, *e, *a;
	int h = dos_open(BATCH), n;
	unsigned i;

	dir[0] = 0;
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
		for (i = (unsigned)(e - p); i > 0 && (p[i - 1] == 0 || p[i - 1] == '\r' || p[i - 1] == ' '); i--)
			p[i - 1] = 0;
		p = skip_blanks(p);
		if (p[0] && p[1] == ':' && p[2] == 0 && p[0] != ' ') {
			drv[0] = up(p[0]);
			drv[1] = ':';
		} else if (word_is(p, "CD") || word_is(p, "CHDIR") ||
			   (up(p[0]) == 'C' && up(p[1]) == 'D' && p[2] == '\\')) {
			/* DOS also takes the name with no blank: CD\GAMES */
			p += up(p[1]) == 'D' ? 2 : 5;
			a = next_arg(&p);
			if (a && strlen(a) < sizeof dir)
				memcpy(dir, a, strlen(a) + 1);
		}
	}
	if (!dir[0] && !drv[0])
		return;
	i = 0;
	if (drv[0] && !(dir[0] && dir[1] == ':')) {
		path[i++] = drv[0];
		path[i++] = ':';
	}
	for (a = dir; *a && i + 1 < sizeof path; a++)
		path[i++] = *a;
	path[i] = 0;
	if (!SetCurrentDirectoryA(path))
		say("cork: cannot enter ", path);
}

/* The arguments after the program on a START line, or 0 when the program
 * was started directly (its PSP tail then has the program name first). */
const char *cmd_start_args;

static int run_command(const char *name, char *rest, char *exe, unsigned size)
{
	char *a;

	if (!strcmp(name, "REGEDIT")) {
		a = next_arg(&rest);
		if (a)
			remember_reg(a);
		return CMD_DONE;
	}
	if (!strcmp(name, "RUNDLL") || !strcmp(name, "RUNDLL32"))
		return CMD_DONE;
	if (!strcmp(name, "START")) {
		char sub[16];
		unsigned n = 0;

		a = next_arg(&rest);
		if (!a) {
			say("cork: START needs a program", "");
			return CMD_DONE;
		}
		for (; a[n] && n + 1 < sizeof sub; n++)
			sub[n] = up(a[n]);
		sub[n] = 0;
		if (!strcmp(sub, "REGEDIT") || !strcmp(sub, "RUNDLL") || !strcmp(sub, "RUNDLL32"))
			return run_command(sub, rest, exe, size);
		names_win98 = 1;
		names_glue_load();
		enter_batch_dir();
		if (strlen(a) >= size) {
			say("cork: program name too long", "");
			return CMD_DONE;
		}
		memcpy(exe, a, strlen(a) + 1);
		names_xlate(exe);	/* Windows 98 drive letters -> DOSBox's */
		cmd_start_args = rest ? rest : "";
		return CMD_RUN;
	}
	return CMD_NONE;
}

int cmd_dispatch(unsigned psp, const char *prog, char *exe, unsigned size)
{
	static char tail[130];
	const unsigned char *t = (const unsigned char *)psp;
	char name[16];
	unsigned len = t[0x80], i;

	prog_name(prog, name, sizeof name);
	if (strcmp(name, "REGEDIT") && strcmp(name, "START") && strcmp(name, "RUNDLL") &&
	    strcmp(name, "RUNDLL32"))
		return CMD_NONE;
	if (len > 126)
		len = 126;
	for (i = 0; i < len; i++)
		tail[i] = (char)t[0x81 + i];
	tail[len] = 0;
	return run_command(name, tail, exe, size);
}
