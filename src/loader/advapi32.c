/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "k32.h"

#define STD __attribute__((stdcall))

STD long RegFlushKey(void *key)
{
	(void)key;
	return 0;	/* ERROR_SUCCESS */
}

const struct k32_entry adv_table[] = { { "RegFlushKey", (void *)RegFlushKey }, { 0, 0 } };
