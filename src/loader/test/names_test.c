/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Host-side test of names.c (no emulator needed): `make unit`. */
#include <stdio.h>
#include <string.h>
#include "../names.h"

/* names.c is built with -Dmemcpy=cork_memcpy (util.h declares it with an
 * `unsigned` length, which clashes with libc's). */
void *cork_memcpy(void *d, const void *s, unsigned n)
{
	char *dp = d;
	const char *sp = s;
	while (n--)
		*dp++ = *sp++;
	return d;
}

static int fails;

static void xlate(const char *in, const char *want)
{
	char buf[128];

	strcpy(buf, in);
	names_xlate(buf);
	if (strcmp(buf, want)) {
		printf("FAIL xlate(\"%s\"): got \"%s\", want \"%s\"\n", in, buf, want);
		fails++;
	}
}

static void back(const char *in, const char *want)
{
	char buf[128];

	strcpy(buf, in);
	names_back(buf);
	if (strcmp(buf, want)) {
		printf("FAIL back(\"%s\"): got \"%s\", want \"%s\"\n", in, buf, want);
		fails++;
	}
}

int main(void)
{
	/* Valid 8.3 names are left alone, case included. */
	xlate("HELLO.TXT", "HELLO.TXT");
	xlate("readme.txt", "readme.txt");
	xlate("C:\\GAME\\DATA.BIN", "C:\\GAME\\DATA.BIN");
	xlate(".", ".");
	xlate("..\\X.DAT", "..\\X.DAT");

	/* Long base: first four + last four, upper-cased; extension cut to 3. */
	xlate("Long Filename.text", "LONGNAME.TEX");
	xlate("SAVEGAME1.DAT", "SAVEAME1.DAT");
	xlate("noext_longname", "NOEXNAME");

	/* Invalid characters become '_'. */
	xlate("a b.txt", "A_B.TXT");
	xlate(".hidden", "_.HID");
	xlate(".ab", ".ab");	/* empty base is valid 8.3 */
	xlate(".abcd", "_.ABC");	/* same length, not longer */
	xlate("C:\\.hidden\\x.dat", "C:\\_.HID\\x.dat");	/* shrinks, tail moves */
	xlate("C:\\LongDirectory\\.hidden\\f", "C:\\LONGTORY\\_.HID\\f");

	/* Only the long components change; drive and separators stay. */
	xlate("C:\\Games\\My Game\\data.bin", "C:\\Games\\MY_GAME\\data.bin");
	xlate("c:\\x", "C:\\x");

	/* Windows 98 drive view: D: = archive (DOSBox C:), E: = CD (DOSBox D:). */
	names_win98 = 1;
	xlate("D:\\FOO", "C:\\FOO");
	xlate("e:\\BAR", "D:\\BAR");
	xlate("C:\\BAZ", "C:\\BAZ");
	back("C:\\X", "D:\\X");
	back("D:\\X", "E:\\X");
	back("A:\\X", "A:\\X");
	names_win98 = 0;
	xlate("D:\\FOO", "D:\\FOO");
	back("C:\\X", "C:\\X");

	puts(fails ? "names_test: FAILED" : "names_test: OK");
	return fails != 0;
}
