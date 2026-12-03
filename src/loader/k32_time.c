/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 time functions on top of INT 21h AH=2Ah/2Ch. The system time is
 * the local time and the time zone is UTC. */
#include "k32.h"
#include "util.h"

#define STD __attribute__((stdcall))

struct systemtime {
	unsigned short year, month, dow, day, hour, minute, second, ms;
};

static void get_time(struct systemtime *st)
{
	unsigned ax, cx, dx, bx;
	__asm__ volatile (
		"int $0x21"
		: "=a"(ax), "=c"(cx), "=d"(dx), "=b"(bx)
		: "0"(0x2a00)
		: "si", "di", "memory", "cc"
	);
	st->year = (unsigned short)cx;
	st->month = (unsigned short)((dx >> 8) & 0xff);
	st->day = (unsigned short)(dx & 0xff);
	st->dow = (unsigned short)(ax & 0xff);
	__asm__ volatile (
		"int $0x21"
		: "=a"(ax), "=c"(cx), "=d"(dx), "=b"(bx)
		: "0"(0x2c00)
		: "si", "di", "memory", "cc"
	);
	st->hour = (unsigned short)((cx >> 8) & 0xff);
	st->minute = (unsigned short)(cx & 0xff);
	st->second = (unsigned short)((dx >> 8) & 0xff);
	st->ms = (unsigned short)((dx & 0xff) * 10);
}

STD void GetLocalTime(struct systemtime *st)
{
	get_time(st);
}

STD void GetSystemTime(struct systemtime *st)
{
	get_time(st);
}

struct tzi {
	long bias;
	unsigned short std_name[32];
	struct systemtime std_date;
	long std_bias;
	unsigned short dst_name[32];
	struct systemtime dst_date;
	long dst_bias;
};

STD unsigned long GetTimeZoneInformation(struct tzi *tz)
{
	memset(tz, 0, sizeof *tz);
	tz->std_name[0] = tz->dst_name[0] = 'U';
	tz->std_name[1] = tz->dst_name[1] = 'T';
	tz->std_name[2] = tz->dst_name[2] = 'C';
	return 0;	/* TIME_ZONE_ID_UNKNOWN */
}

const struct k32_entry k32_time_table[] = {
	{ "GetLocalTime", (void *)GetLocalTime },
	{ "GetSystemTime", (void *)GetSystemTime },
	{ "GetTimeZoneInformation", (void *)GetTimeZoneInformation },
	{ 0, 0 }
};
