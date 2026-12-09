/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Connects the name map (names.c) to DOS: reads C:\CORK\NAMES.MAP, supplies
 * the current directory, appends the lines for files the game creates. */
#include "dos.h"
#include "names.h"
#include "util.h"

#define MAPFILE "C:\\CORK\\NAMES.MAP"
#define MAPMAX 131072

static char mapbuf[MAPMAX];

static int glue_cwd(char *out)
{
	char tmp[64];
	int e = dos_getcwd(0, tmp);

	if (e)
		return e;
	tmp[63] = 0;
	out[0] = (char)('A' + dos_getdrive());
	out[1] = ':';
	out[2] = '\\';
	memcpy(out + 3, tmp, strlen(tmp) + 1);
	return 0;
}

static void glue_persist(const char *s, const char *l)
{
	static char line[2 * NAMES_MAXP + 4];
	struct dosregs r;
	unsigned n = 0, i;
	int h;

	for (i = 0; s[i]; i++)
		line[n++] = s[i];
	line[n++] = '\t';
	for (i = 0; l[i]; i++)
		line[n++] = l[i];
	line[n++] = '\r';
	line[n++] = '\n';
	r.ax = 0x3d02;	/* read/write: dos_open is read-only */
	r.bx = r.cx = 0;
	r.dx = (unsigned)MAPFILE;
	if (dos_call(&r))
		return;
	h = (int)r.ax;
	dos_seek(h, 0, 2);
	r.ax = 0x4000;
	r.bx = (unsigned)h;
	r.cx = n;
	r.dx = (unsigned)line;
	dos_call(&r);
	dos_close(h);
}

void names_glue_load(void)
{
	unsigned n = 0;
	int h = dos_open(MAPFILE), got;

	names_cwd = glue_cwd;
	names_persist = glue_persist;
	if (h < 0)
		return;	/* not packed: the plain 8.3 rule applies */
	while (n < MAPMAX && (got = dos_read(h, mapbuf + n, MAPMAX - n < 8192 ? MAPMAX - n : 8192)) > 0)
		n += (unsigned)got;
	dos_close(h);
	if (n == MAPMAX)
		while (n && mapbuf[n - 1] != '\n')
			n--;
	if (names_map_load(mapbuf, n))
		dos_puts("cork: NAMES.MAP has no CORK-NAMES 1 header, ignored\r\n");
}
