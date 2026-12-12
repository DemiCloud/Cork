/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* DINPUT: DirectInput is not implemented. Creating it fails, which is
 * what a machine without it answers, so a game that treats DirectInput as
 * optional falls back to window messages and the WINMM joystick calls.
 * Implement the object when a measured game needs it. */
#include "k32.h"

#define STD __attribute__((stdcall))

STD int DirectInputCreateA(void *inst, unsigned long version, void **out, void *outer)
{
	(void)inst;
	(void)version;
	(void)outer;
	if (out)
		*out = 0;
	return (int)0x80004005;	/* E_FAIL */
}

#define E(n) { #n, (void *)n }
const struct k32_entry dinput_table[] = { E(DirectInputCreateA), { 0, 0 } };
