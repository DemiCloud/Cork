/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "k32.h"

#define STD __attribute__((stdcall))

/* There is no shell on DOS: report SE_ERR_NOASSOC (values <= 32 are errors). */
STD void *ShellExecuteA(void *hwnd, const char *op, const char *file, const char *params,
			const char *dir, int show)
{
	(void)hwnd; (void)op; (void)file; (void)params; (void)dir; (void)show;
	return (void *)31;
}

STD void *FindExecutableA(const char *file, const char *dir, char *result)
{
	(void)file; (void)dir;
	if (result)
		result[0] = 0;
	return (void *)31;
}

const struct k32_entry shl_table[] = {
	{ "ShellExecuteA", (void *)ShellExecuteA },
	{ "FindExecutableA", (void *)FindExecutableA },
	{ 0, 0 }
};
