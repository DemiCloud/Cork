/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* COMDLG32: no common dialogs on DOS; both report "cancelled". */
#include "k32.h"

#define STD __attribute__((stdcall))

STD int GetOpenFileNameA(void *ofn)
{
	(void)ofn;
	return 0;
}

STD int GetSaveFileNameA(void *ofn)
{
	(void)ofn;
	return 0;
}

const struct k32_entry comdlg_table[] = {
	{ "GetOpenFileNameA", (void *)GetOpenFileNameA },
	{ "GetSaveFileNameA", (void *)GetSaveFileNameA },
	{ 0, 0 }
};
