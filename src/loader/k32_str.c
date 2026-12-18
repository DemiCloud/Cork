/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 string and locale functions.
 * Code pages 437 (OEM) and 1252 (ANSI) are both treated as Latin-1: bytes
 * 0x00-0xFF map to the same code points. Wide strings are UTF-16LE. */
#include "k32.h"

#define STD __attribute__((stdcall))

#define ERR_INVALID_PARAMETER	87UL
#define ERR_INSUFFICIENT_BUFFER	122UL

#define CP_ACP		0u
#define CP_OEMCP	1u
#define CP_1252		1252u
#define CP_437		437u

#define NORM_IGNORECASE	0x00000001UL
#define LCMAP_LOWERCASE	0x00000100UL
#define LCMAP_UPPERCASE	0x00000200UL
#define CT_CTYPE1	0x00000001UL

#define C1_UPPER	0x0001
#define C1_LOWER	0x0002
#define C1_DIGIT	0x0004
#define C1_SPACE	0x0008
#define C1_PUNCT	0x0010
#define C1_CNTRL	0x0020
#define C1_BLANK	0x0040
#define C1_XDIGIT	0x0080
#define C1_ALPHA	0x0100

void SetLastError(unsigned long e) __attribute__((stdcall));

struct cpinfo {
	unsigned max_char_size;
	unsigned char default_char[2];
	unsigned char lead_byte[12];
};

/* Unit `i` of an ANSI (wide == 0) or wide (wide != 0) string, zero-extended. */
static unsigned unit(const void *p, int wide, int i)
{
	if (wide)
		return ((const unsigned short *)p)[i];
	return (unsigned char)((const char *)p)[i];
}

/* Length in units, excluding the terminator. */
static int nul_len(const void *p, int wide)
{
	int n = 0;
	if (wide)
		while (((const unsigned short *)p)[n] != 0)
			n++;
	else
		while (((const char *)p)[n] != 0)
			n++;
	return n;
}

/* Latin-1 case mapping (ASCII plus 0xC0-0xDE / 0xE0-0xFE, minus 0xD7 / 0xF7). */
static unsigned fold_upper(unsigned c)
{
	if (c >= 'a' && c <= 'z')
		return c - 32;
	if (c >= 0xE0 && c <= 0xFE && c != 0xF7)
		return c - 32;
	return c;
}

static unsigned fold_lower(unsigned c)
{
	if (c >= 'A' && c <= 'Z')
		return c + 32;
	if (c >= 0xC0 && c <= 0xDE && c != 0xD7)
		return c + 32;
	return c;
}

static int is_known_cp(unsigned cp)
{
	return cp == CP_ACP || cp == CP_OEMCP || cp == CP_437 || cp == CP_1252;
}

/* Resolve a srclen argument for a conversion: -1 counts the terminator. */
static int conv_len(const void *p, int wide, int n)
{
	return n == -1 ? nul_len(p, wide) + 1 : n;
}

STD int lstrlenA(const char *s)
{
	if (!s)
		return 0;
	return nul_len(s, 0);
}

STD int lstrcmpiA(const char *a, const char *b)
{
	for (;;) {
		unsigned x = fold_upper((unsigned char)*a);
		unsigned y = fold_upper((unsigned char)*b);
		if (x != y)
			return x < y ? -1 : 1;
		if (x == 0)
			return 0;
		a++;
		b++;
	}
}

STD unsigned GetACP(void)
{
	return CP_1252;
}

STD unsigned GetOEMCP(void)
{
	return CP_437;
}

STD int GetCPInfo(unsigned cp, void *info)
{
	struct cpinfo *ci = info;
	unsigned i;
	if (!ci || !is_known_cp(cp)) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	ci->max_char_size = 1;
	ci->default_char[0] = '?';
	ci->default_char[1] = 0;
	for (i = 0; i < sizeof ci->lead_byte; i++)
		ci->lead_byte[i] = 0;
	return 1;
}

STD int MultiByteToWideChar(unsigned cp, unsigned long flags, const char *src,
			    int srclen, unsigned short *dst, int dstlen)
{
	int n, i;
	(void)cp;
	(void)flags;
	if (!src || srclen == 0 || srclen < -1) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	n = conv_len(src, 0, srclen);
	if (dstlen == 0)
		return n;
	if (!dst || dstlen < 0) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	if (dstlen < n) {
		SetLastError(ERR_INSUFFICIENT_BUFFER);
		return 0;
	}
	for (i = 0; i < n; i++)
		dst[i] = (unsigned short)(unsigned char)src[i];
	return n;
}

STD int WideCharToMultiByte(unsigned cp, unsigned long flags,
			    const unsigned short *src, int srclen, char *dst,
			    int dstlen, const char *defchar, int *useddef)
{
	int n, i, used = 0;
	char def = defchar ? *defchar : '?';
	(void)cp;
	(void)flags;
	if (!src || srclen == 0 || srclen < -1) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	n = conv_len(src, 1, srclen);
	for (i = 0; i < n; i++) {
		if (src[i] > 0xFF)
			used = 1;
	}
	if (useddef)
		*useddef = used;
	if (dstlen == 0)
		return n;
	if (!dst || dstlen < 0) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	if (dstlen < n) {
		SetLastError(ERR_INSUFFICIENT_BUFFER);
		return 0;
	}
	for (i = 0; i < n; i++)
		dst[i] = src[i] > 0xFF ? def : (char)src[i];
	return n;
}

/* Shared by CompareStringA/W. Returns 1 (less), 2 (equal) or 3 (greater). */
static int compare_str(const void *s1, int n1, const void *s2, int n2,
		       int wide, unsigned long flags)
{
	int ign = (flags & NORM_IGNORECASE) != 0;
	int i = 0;
	if (n1 == -1)
		n1 = nul_len(s1, wide);
	if (n2 == -1)
		n2 = nul_len(s2, wide);
	while (i < n1 && i < n2) {
		unsigned a = unit(s1, wide, i);
		unsigned b = unit(s2, wide, i);
		if (ign) {
			a = fold_upper(a);
			b = fold_upper(b);
		}
		if (a != b)
			return a < b ? 1 : 3;
		i++;
	}
	if (n1 == n2)
		return 2;
	return n1 < n2 ? 1 : 3;
}

STD int CompareStringA(unsigned long locale, unsigned long flags,
		       const char *s1, int n1, const char *s2, int n2)
{
	(void)locale;
	if ((!s1 && n1 != 0) || (!s2 && n2 != 0)) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	return compare_str(s1, n1, s2, n2, 0, flags);
}

STD int CompareStringW(unsigned long locale, unsigned long flags,
		       const unsigned short *s1, int n1,
		       const unsigned short *s2, int n2)
{
	(void)locale;
	if ((!s1 && n1 != 0) || (!s2 && n2 != 0)) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	return compare_str(s1, n1, s2, n2, 1, flags);
}

/* Shared by LCMapStringA/W. Returns the units written (or required). */
static int lcmap(const void *src, int srclen, void *dst, int dstlen,
		 int wide, unsigned long flags)
{
	int n, i;
	if ((flags & LCMAP_UPPERCASE) && (flags & LCMAP_LOWERCASE)) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	if (!src || srclen == 0 || srclen < -1) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	n = conv_len(src, wide, srclen);
	if (dstlen == 0)
		return n;
	if (!dst || dstlen < 0) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	if (dstlen < n) {
		SetLastError(ERR_INSUFFICIENT_BUFFER);
		return 0;
	}
	for (i = 0; i < n; i++) {
		unsigned u = unit(src, wide, i);
		if (flags & LCMAP_UPPERCASE)
			u = fold_upper(u);
		else if (flags & LCMAP_LOWERCASE)
			u = fold_lower(u);
		if (wide)
			((unsigned short *)dst)[i] = (unsigned short)u;
		else
			((char *)dst)[i] = (char)u;
	}
	return n;
}

STD int LCMapStringA(unsigned long locale, unsigned long flags,
		     const char *src, int srclen, char *dst, int dstlen)
{
	(void)locale;
	return lcmap(src, srclen, dst, dstlen, 0, flags);
}

STD int LCMapStringW(unsigned long locale, unsigned long flags,
		     const unsigned short *src, int srclen,
		     unsigned short *dst, int dstlen)
{
	(void)locale;
	return lcmap(src, srclen, dst, dstlen, 1, flags);
}

/* CT_CTYPE1 classification of one ASCII unit; 0 for anything >= 0x80. */
static unsigned short ctype1(unsigned c)
{
	unsigned short f = 0;
	if (c >= 0x80)
		return 0;
	if (c < 32 || c == 127)
		f |= C1_CNTRL;
	if (c == 9 || c == 32)
		f |= C1_BLANK;
	if (c == 32 || (c >= 9 && c <= 13))
		f |= C1_SPACE;
	if (c >= '0' && c <= '9')
		f |= C1_DIGIT | C1_XDIGIT;
	if (c >= 'A' && c <= 'Z') {
		f |= C1_UPPER | C1_ALPHA;
		if (c <= 'F')
			f |= C1_XDIGIT;
	}
	if (c >= 'a' && c <= 'z') {
		f |= C1_LOWER | C1_ALPHA;
		if (c <= 'f')
			f |= C1_XDIGIT;
	}
	if (c >= 33 && c <= 126 && !(f & (C1_ALPHA | C1_DIGIT)))
		f |= C1_PUNCT;
	return f;
}

/* Shared by GetStringTypeA/W. Only CT_CTYPE1 is implemented. */
static int string_type(unsigned long type, const void *src, int len,
		       int wide, unsigned short *out)
{
	int n, i;
	if (type != CT_CTYPE1) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	if (!src || !out || len == 0 || len < -1) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	n = conv_len(src, wide, len);
	for (i = 0; i < n; i++)
		out[i] = ctype1(unit(src, wide, i));
	return 1;
}

STD int GetStringTypeA(unsigned long locale, unsigned long type,
		       const char *src, int len, unsigned short *out)
{
	(void)locale;
	return string_type(type, src, len, 0, out);
}

STD int GetStringTypeExA(unsigned long locale, unsigned long type,
			 const char *src, int len, unsigned short *out)
{
	return GetStringTypeA(locale, type, src, len, out);
}

/* Unlike GetStringTypeA, the Win32 W variant takes no locale argument. */
STD int GetStringTypeW(unsigned long type,
		       const unsigned short *src, int len, unsigned short *out)
{
	return string_type(type, src, len, 1, out);
}

const struct k32_entry k32_str_table[] = {
	{ "lstrlenA", (void *)lstrlenA },
	{ "lstrcmpiA", (void *)lstrcmpiA },
	{ "GetACP", (void *)GetACP },
	{ "GetOEMCP", (void *)GetOEMCP },
	{ "GetCPInfo", (void *)GetCPInfo },
	{ "MultiByteToWideChar", (void *)MultiByteToWideChar },
	{ "WideCharToMultiByte", (void *)WideCharToMultiByte },
	{ "CompareStringA", (void *)CompareStringA },
	{ "CompareStringW", (void *)CompareStringW },
	{ "LCMapStringA", (void *)LCMapStringA },
	{ "LCMapStringW", (void *)LCMapStringW },
	{ "GetStringTypeA", (void *)GetStringTypeA },
	{ "GetStringTypeExA", (void *)GetStringTypeExA },
	{ "GetStringTypeW", (void *)GetStringTypeW },
	{ 0, 0 }
};
