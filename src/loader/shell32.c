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

/* No shell folders on DOS: fail so callers fall back to their own paths. */
STD long SHGetSpecialFolderLocation(void *hwnd, int csidl, void **pidl)
{
	(void)hwnd; (void)csidl;
	*pidl = 0;
	return (long)0x80004005;	/* E_FAIL */
}

STD int SHGetPathFromIDListA(void *pidl, char *path)
{
	(void)pidl;
	path[0] = 0;
	return 0;
}

const struct k32_entry shl_table[] = { { "SHGetSpecialFolderLocation", (void *)SHGetSpecialFolderLocation },
	{ "SHGetPathFromIDListA", (void *)SHGetPathFromIDListA },
	{ "ShellExecuteA", (void *)ShellExecuteA },
	{ "FindExecutableA", (void *)FindExecutableA },
	{ 0, 0 }
};
