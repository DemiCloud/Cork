/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "../cmd.h"
#include "../dos.h"
#include "../names.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

void *cork_memcpy(void *d, const void *s, unsigned n)
{
	char *dp = d;
	const char *sp = s;
	while (n--)
		*dp++ = *sp++;
	return d;
}

/* Fake DOS in memory */
#define MAX_FILES 8
#define MAX_HANDLES 16
#define FILE_SIZE 2048
#define REGS "C:\\CORK\\REGS.LST"

struct file {
	char name[128];
	char data[FILE_SIZE + 1];
	unsigned len;
};

static struct file files[MAX_FILES];
static int file_count = 0;

static struct {
	int open;
	int file;
	unsigned pos;
} handles[MAX_HANDLES];

static char out[4096];
static unsigned out_pos = 0;
static char cwd[256];
static char exe[64];

static void reset(void)
{
	file_count = 0;
	memset(files, 0, sizeof(files));
	memset(handles, 0, sizeof(handles));
	out_pos = 0;
	out[0] = 0;
	cwd[0] = 0;
	exe[0] = 0;
	names_win98 = 0;
}

static int find_file(const char *name)
{
	int i;
	for (i = 0; i < file_count; i++)
		if (strcmp(files[i].name, name) == 0)
			return i;
	return -1;
}

static void put_file(const char *name, const char *text)
{
	int i = find_file(name);
	if (i < 0)
		i = file_count++;
	strcpy(files[i].name, name);
	files[i].len = strlen(text);
	memcpy(files[i].data, text, files[i].len);
}

static const char *file_text(const char *name)
{
	int i = find_file(name);
	if (i < 0)
		return "(none)";
	files[i].data[files[i].len] = 0;
	return files[i].data;
}

static int new_handle(int file)
{
	int h;
	for (h = 0; h < MAX_HANDLES; h++)
		if (!handles[h].open) {
			handles[h].open = 1;
			handles[h].file = file;
			handles[h].pos = 0;
			return h;
		}
	return -1;
}

static int valid(int h)
{
	return h >= 0 && h < MAX_HANDLES && handles[h].open;
}

int dos_open(const char *path)
{
	int i = find_file(path);
	return i < 0 ? -1 : new_handle(i);
}

int dos_read(int h, void *buf, unsigned n)
{
	struct file *f;
	unsigned left;
	if (!valid(h))
		return -1;
	f = &files[handles[h].file];
	left = handles[h].pos < f->len ? f->len - handles[h].pos : 0;
	if (n > left)
		n = left;
	memcpy(buf, f->data + handles[h].pos, n);
	handles[h].pos += n;
	return n;
}

long dos_seek(int h, long off, int whence)
{
	long base;
	if (!valid(h))
		return -1;
	switch (whence) {
	case 0: base = 0; break;
	case 1: base = handles[h].pos; break;
	case 2: base = files[handles[h].file].len; break;
	default: return -1;
	}
	handles[h].pos = base + off;
	return handles[h].pos;
}

void dos_close(int h)
{
	if (h >= 0 && h < MAX_HANDLES)
		handles[h].open = 0;
}

void dos_write(const char *s, unsigned n)
{
}

void dos_puts(const char *s)
{
	unsigned len = strlen(s);
	if (out_pos + len < sizeof(out)) {
		memcpy(out + out_pos, s, len);
		out_pos += len;
		out[out_pos] = 0;
	}
}

int __attribute__((stdcall)) SetCurrentDirectoryA(const char *name)
{
	strncpy(cwd, name, sizeof(cwd) - 1);
	cwd[sizeof(cwd) - 1] = 0;
	return 1;
}

int dos_call(struct dosregs *r)
{
	switch (r->ax >> 8) {
	case 0x3d: { /* open existing */
		int i = find_file((const char *)(uintptr_t)r->dx), h;
		if (i < 0 || (h = new_handle(i)) < 0) {
			r->ax = 2;
			return 2;
		}
		r->ax = h;
		return 0;
	}
	case 0x3c: { /* create/truncate */
		const char *path = (const char *)(uintptr_t)r->dx;
		int i = find_file(path), h;
		if (i < 0) {
			if (file_count >= MAX_FILES)
				return 4;
			i = file_count++;
			strcpy(files[i].name, path);
		}
		files[i].len = 0;
		if ((h = new_handle(i)) < 0)
			return 4;
		r->ax = h;
		return 0;
	}
	case 0x40: { /* write */
		int h = r->bx;
		struct file *f;
		unsigned count = r->cx;
		if (!valid(h))
			return 6;
		f = &files[handles[h].file];
		if (handles[h].pos + count > FILE_SIZE)
			count = FILE_SIZE - handles[h].pos;
		memcpy(f->data + handles[h].pos, (const void *)(uintptr_t)r->dx, count);
		handles[h].pos += count;
		if (handles[h].pos > f->len)
			f->len = handles[h].pos;
		r->ax = count;
		return 0;
	}
	default:
		return 1;
	}
}

static int run(const char *prog, const char *tail)
{
	static unsigned char psp[256];
	memset(psp, 'X', sizeof(psp));
	psp[0x80] = strlen(tail);
	psp[0x81] = ' ';
	memcpy(psp + 0x81, tail, strlen(tail));
	
	return cmd_dispatch((uintptr_t)psp, prog, exe, sizeof exe);
}

static int check_count = 0;
static int fail_count = 0;

static void check(int ok, const char *what, const char *got)
{
	check_count++;
	if (!ok) {
		printf("FAIL %s (got \"%s\")\n", what, got ? got : "NULL");
		fail_count++;
	}
}

void names_glue_load(void) {}

int main(void)
{
	int result;
	
	/* Test 1 */
	reset();
	result = run("C:\\CORK\\GAME.EXE", "");
	check(result == CMD_NONE, "test 1a", NULL);
	
	reset();
	result = run("C:\\CORK\\REGEDIT.COM", "");
	check(result == CMD_DONE, "test 1b", NULL);
	
	reset();
	result = run("c:\\cork\\rundll.com", "user,setmode");
	check(result == CMD_DONE && strcmp(file_text(REGS), "(none)") == 0, "test 1c", NULL);
	
	reset();
	result = run("RUNDLL32.COM", "");
	check(result == CMD_DONE && strcmp(file_text(REGS), "(none)") == 0, "test 1d", NULL);
	
	/* Test 2 (no reset between 2a and 2b) */
	reset();
	run("C:\\CORK\\REGEDIT.COM", "/S C:\\GAME\\INSTALL.REG");
	check(strcmp(file_text(REGS), "C:\\GAME\\INSTALL.REG\r\n") == 0, "test 2a", file_text(REGS));

	run("C:\\CORK\\REGEDIT.COM", "/S C:\\GAME\\INSTALL.REG");
	check(strcmp(file_text(REGS), "C:\\GAME\\INSTALL.REG\r\n") == 0, "test 2b", file_text(REGS));

	run("C:\\CORK\\REGEDIT.COM", "/S \"C:\\My Game\\B.REG\"");
	check(strcmp(file_text(REGS), "C:\\GAME\\INSTALL.REG\r\nC:\\My Game\\B.REG\r\n") == 0, "test 2c", file_text(REGS));

	run("C:\\CORK\\REGEDIT.COM", "/S C:\\GAME\\INST");
	check(strcmp(file_text(REGS), "C:\\GAME\\INSTALL.REG\r\nC:\\My Game\\B.REG\r\nC:\\GAME\\INST\r\n") == 0, "test 2d", file_text(REGS));

	reset();
	run("C:\\CORK\\REGEDIT.COM", "/S");
	check(strcmp(file_text(REGS), "(none)") == 0, "test 2e", file_text(REGS));

	/* Test 3 */
	reset();
	result = run("START.COM", "");
	check(result == CMD_DONE, "test 3a", NULL);
	check(!!(strstr(out, "needs a program")), "test 3b", out);
	
	reset();
	result = run("START.COM", "/W GAME.EXE");
	check(result == CMD_RUN, "test 3c", NULL);
	check(strcmp(exe, "GAME.EXE") == 0, "test 3d", exe);
	check(names_win98 != 0, "test 3e", NULL);
	
	reset();
	result = run("START.COM", "\"My Game.exe\"");
	check(result == CMD_RUN, "test 3f", NULL);
	check(strcmp(exe, "MY_GAME.EXE") == 0, "test 3g", exe);	/* DOS opens the 8.3 name */
	
	reset();
	result = run("START.COM", "/W regedit /S X.REG");
	check(result == CMD_DONE, "test 3h", NULL);
	check(strcmp(file_text(REGS), "X.REG\r\n") == 0, "test 3i", file_text(REGS));
	check(names_win98 == 0, "test 3j", NULL);
	
	reset();
	result = run("START.COM", "/W rundll32 a,b");
	check(result == CMD_DONE, "test 3k", NULL);
	check(names_win98 == 0, "test 3l", NULL);
	
	reset();
	result = run("START.COM", "/W this_is_a_very_long_program_name_that_exceeds_the_limit_of_seventy_nine_characters");
	check(result == CMD_DONE, "test 3m", NULL);
	check(!!(strstr(out, "too long")), "test 3n", out);
	
	/* Test 4 */
	reset();
	put_file("C:\\WINDOWS.BAT", "@ECHO OFF\r\nD:\r\nCD \\GAMES\\My Game\r\nSTART /W GAME.EXE\r\n");
	
	result = run("START.COM", "GAME.EXE");
	check(strcmp(cwd, "D:\\GAMES\\My") == 0, "test 4a", cwd); // This may fail due to word_is bug
	
	/* Test 4b - with quotes */
	reset();
	put_file("C:\\WINDOWS.BAT", "@ECHO OFF\r\nD:\r\nCD \"\\GAMES\\My Game\"\r\nSTART /W GAME.EXE\r\n");
	
	result = run("START.COM", "GAME.EXE");
	check(strcmp(cwd, "D:\\GAMES\\My Game") == 0, "test 4b", cwd);
	
	/* Test 4c - with chdir */
	reset();
	put_file("C:\\WINDOWS.BAT", "e:\r\nchdir X\r\n");
	
	result = run("START.COM", "GAME.EXE");
	check(strcmp(cwd, "E:X") == 0, "test 4c", cwd);
	
	/* Test 4d - with CD */
	reset();
	put_file("C:\\WINDOWS.BAT", "CD C:\\TOOLS\r\n");
	
	result = run("START.COM", "GAME.EXE");
	check(strcmp(cwd, "C:\\TOOLS") == 0, "test 4d", cwd);
	
	/* Test 4e - multiple CD */
	reset();
	put_file("C:\\WINDOWS.BAT", "D:\r\nCD \\A\r\nCD \\B\r\n");
	
	result = run("START.COM", "GAME.EXE");
	check(strcmp(cwd, "D:\\B") == 0, "test 4e", cwd);
	
	/* Test 4f - no D:/CD line */
	reset();
	put_file("C:\\WINDOWS.BAT", "@ECHO OFF\r\n");
	
	result = run("START.COM", "GAME.EXE");
	check(cwd[0] == 0, "test 4f", cwd);
	
	/* Test 4g - no batch file */
	reset();
	result = run("START.COM", "GAME.EXE");
	check(cwd[0] == 0, "test 4g", cwd);
	
	/* Test 4h - CD with no space after */
	reset();
	put_file("C:\\WINDOWS.BAT", "D:\r\nCD\\GAMES\\X\r\n");
	
	result = run("START.COM", "GAME.EXE");
	check(strcmp(cwd, "D:\\GAMES\\X") == 0, "test 4h", cwd); // This may fail due to word_is bug
	
	/* Test 5 */
	reset();
	result = run("REGEDIT.COM", "");
	check(result == CMD_DONE, "test 5", NULL);
	
	puts(fail_count ? "cmd_test: FAILED" : "cmd_test: OK");
	return fail_count != 0;
}
