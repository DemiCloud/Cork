/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 misc functions. */
#include "k32.h"
#include "trace.h"
#include "dos.h"

#define STD __attribute__((stdcall))

static unsigned long last_error;
static unsigned error_mode;
static void *unhandled_filter;

STD unsigned long GetLastError(void)
{
	return last_error;
}

STD void SetLastError(unsigned long e)
{
	last_error = e;
}

/* Windows 98 SE reports 4.10 build 2222: platform 1 (Win9x) in bits 31:30. */
STD unsigned long GetVersion(void)
{
	return 0xC0000A04UL;
}

struct osvi {
	unsigned long size, major, minor, build, platform;
	char csd[128];
};

/* Windows 98 SE: 4.10.2222; build number carries the version in the high word. */
STD int GetVersionExA(struct osvi *v)
{
	unsigned i;

	if (!v || v->size < sizeof *v) {
		SetLastError(87);
		return 0;
	}
	v->major = 4;
	v->minor = 10;
	v->build = 0x040A08AEUL;
	v->platform = 1;
	for (i = 0; i < sizeof v->csd; i++)
		v->csd[i] = 0;
	v->csd[0] = ' ';
	return 1;
}

STD unsigned SetErrorMode(unsigned mode)
{
	unsigned old = error_mode;
	error_mode = mode;
	return old;
}

STD unsigned SetHandleCount(unsigned n)
{
	return n;
}

STD void OutputDebugStringA(const char *s)
{
	if (trace_on && s) {
		dos_puts("  ODS ");
		dos_puts(s);
		dos_puts("\r\n");
	}
}

STD void *SetUnhandledExceptionFilter(void *f)
{
	void *old = unhandled_filter;
	unhandled_filter = f;
	return old;
}

STD int SetStdHandle(unsigned long which, void *h)
{
	(void)which;
	(void)h;
	return 1;
}

const struct k32_entry k32_misc_table[] = {
	{ "GetLastError", (void *)GetLastError },
	{ "SetLastError", (void *)SetLastError },
	{ "GetVersion", (void *)GetVersion },
	{ "GetVersionExA", (void *)GetVersionExA },
	{ "SetErrorMode", (void *)SetErrorMode },
	{ "SetHandleCount", (void *)SetHandleCount },
	{ "OutputDebugStringA", (void *)OutputDebugStringA },
	{ "SetUnhandledExceptionFilter", (void *)SetUnhandledExceptionFilter },
	{ "SetStdHandle", (void *)SetStdHandle },
	{ 0, 0 }
};
