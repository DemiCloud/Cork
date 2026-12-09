/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Host-side test of the name map in names.c: `make unit`. Expected hashed
 * names come from cork-pack's reference implementation (namemap.ShortName). */
#include <stdio.h>
#include <string.h>
#include "../names.h"

/* names.c is built with -Dmemcpy=cork_memcpy (see names_test.c). */
void *cork_memcpy(void *d, const void *s, unsigned n)
{
	char *dp = d;
	const char *sp = s;

	while (n--)
		*dp++ = *sp++;
	return d;
}

static int fails;
static char cwd[260] = "C:\\";
static char persisted[512];

static int fake_cwd(char *out)
{
	strcpy(out, cwd);
	return 0;
}

static void fake_persist(const char *s, const char *l)
{
	strcat(persisted, s);
	strcat(persisted, "=");
	strcat(persisted, l);
	strcat(persisted, ";");
}

static void xlate(const char *in, const char *want)
{
	char buf[NAMES_MAXP];

	strcpy(buf, in);
	names_xlate(buf);
	if (strcmp(buf, want)) {
		printf("FAIL xlate(\"%s\"): got \"%s\", want \"%s\"\n", in, buf, want);
		fails++;
	}
}

static void longpath(const char *in, const char *want)
{
	char buf[NAMES_MAXP];

	strcpy(buf, in);
	names_longpath(buf, sizeof buf);
	if (strcmp(buf, want)) {
		printf("FAIL longpath(\"%s\"): got \"%s\", want \"%s\"\n", in, buf, want);
		fails++;
	}
}

static void longname(const char *dir, const char *name, int want, const char *wantname)
{
	char out[NAMES_MAXP] = "";
	int got = names_longname(dir, name, out);

	if (got != want || (want && strcmp(out, wantname))) {
		printf("FAIL longname(\"%s\",\"%s\"): got %d \"%s\"\n", dir, name, got, out);
		fails++;
	}
}

#define MAP "CORK-NAMES 1\r\n" \
	"SXX3YOOY\tSaved Games\r\n" \
	"SXX3YOOY\\SYMYTWMS.SAV\tSaved Games\\Slot 1.sav\r\n" \
	"DATA\\BJZ2Y6XJ.DAT\tdata\\Level One.dat\r\n"

int main(void)
{
	char buf[NAMES_MAXP];

	/* No map: the plain 8.3 rule, as before. */
	xlate("C:\\Long Filename.text", "C:\\LONGNAME.TEX");

	names_cwd = fake_cwd;
	names_persist = fake_persist;
	if (names_map_load("garbage", 7) == 0 || names_map_on) {
		printf("FAIL bad header accepted\n");
		fails++;
	}
	if (names_map_load(MAP, sizeof MAP - 1) || names_map_count() != 3) {
		printf("FAIL map load: count %u\n", names_map_count());
		return 1;
	}

	/* Long names to their hashed short names, any case, either separator. */
	xlate("C:\\Saved Games\\Slot 1.sav", "C:\\SXX3YOOY\\SYMYTWMS.SAV");
	xlate("c:\\saved games\\SLOT 1.SAV", "C:\\SXX3YOOY\\SYMYTWMS.SAV");
	xlate("C:\\Data\\level one.dat", "C:\\Data\\BJZ2Y6XJ.DAT");
	xlate("C:\\Saved Games", "C:\\SXX3YOOY");
	xlate("C:\\Saved Games\\", "C:\\SXX3YOOY\\");
	xlate("C:\\README.TXT", "C:\\README.TXT");
	/* A short name from the map stands for itself, never hashed twice. */
	xlate("C:\\SXX3YOOY\\SYMYTWMS.SAV", "C:\\SXX3YOOY\\SYMYTWMS.SAV");
	/* Wildcards and dots pass through. */
	xlate("C:\\Saved Games\\*.*", "C:\\SXX3YOOY\\*.*");
	xlate("C:\\Saved Games\\..\\README.TXT", "C:\\SXX3YOOY\\..\\README.TXT");
	/* The archive is D: in the game's view (names_win98 off here: C: is C:). */

	/* Relative to the current directory. */
	strcpy(cwd, "C:\\SXX3YOOY");
	xlate("Slot 1.sav", "SYMYTWMS.SAV");
	xlate("..\\data\\Level One.dat", "..\\data\\BJZ2Y6XJ.DAT");
	strcpy(cwd, "C:\\");
	xlate("Saved Games\\Slot 1.sav", "SXX3YOOY\\SYMYTWMS.SAV");
	/* Another drive is left to the plain rule. */
	xlate("D:\\Long Filename.text", "D:\\LONGNAME.TEX");

	/* A new long name gets the hashed name; recorded only when committed. */
	xlate("C:\\Saved Games\\New Slot.sav", "C:\\SXX3YOOY\\64Q2KPZU.SAV");
	names_commit();
	if (strcmp(persisted, "SXX3YOOY\\64Q2KPZU.SAV=Saved Games\\New Slot.sav;") || names_map_count() != 4) {
		printf("FAIL commit: \"%s\" count %u\n", persisted, names_map_count());
		fails++;
	}
	xlate("C:\\saved games\\new slot.SAV", "C:\\SXX3YOOY\\64Q2KPZU.SAV");
	names_commit();	/* nothing pending */
	if (names_map_count() != 4) {
		printf("FAIL double commit\n");
		fails++;
	}
	xlate("C:\\My Notes", "C:\\6UH6WMYU");
	xlate("C:\\README.TXT", "C:\\README.TXT");
	names_commit();	/* the 8.3 xlate cleared the pending name */
	if (names_map_count() != 4) {
		printf("FAIL stale pending committed\n");
		fails++;
	}
	/* A collision with a name in the directory moves on to the next counter. */
	xlate("C:\\My Notes", "C:\\6UH6WMYU");
	names_commit();
	{
		static const char map2[] = "CORK-NAMES 1\r\n6UH6WMYU\tOther\r\n";

		names_map_load(map2, sizeof map2 - 1);
		xlate("C:\\My Notes", "C:\\ANRVGTZF");
	}
	names_map_load(MAP, sizeof MAP - 1);

	/* Back to long names. */
	longpath("C:\\SXX3YOOY\\SYMYTWMS.SAV", "C:\\Saved Games\\Slot 1.sav");
	longpath("C:\\DATA\\BJZ2Y6XJ.DAT", "C:\\DATA\\Level One.dat");
	longpath("C:\\README.TXT", "C:\\README.TXT");
	longpath("D:\\SXX3YOOY", "D:\\SXX3YOOY");
	longname("C:\\SXX3YOOY", "SYMYTWMS.SAV", 1, "Slot 1.sav");
	longname("C:\\", "SXX3YOOY", 1, "Saved Games");
	longname("C:\\", "README.TXT", 0, "");
	strcpy(cwd, "C:\\SXX3YOOY");
	longname("", "SYMYTWMS.SAV", 1, "Slot 1.sav");

	/* Oversized input must not overflow. */
	memset(buf, 'a', sizeof buf - 1);
	buf[sizeof buf - 1] = 0;
	memcpy(buf, "C:\\", 3);
	names_xlate(buf);

	if (!fails)
		printf("NAMEMAP OK\n");
	return fails != 0;
}
