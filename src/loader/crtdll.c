/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* CRTDLL.dll built-ins. These are CDECL (caller cleans the stack), unlike the
 * stdcall KERNEL32 exports. Names are crt_* here and exported by string. */
#include "k32.h"
#include "util.h"
#include "dos.h"

#define NULL ((void *)0)

/* ---- strings ---- */

static int up(int c)
{
	return (c >= 'a' && c <= 'z') ? c - 32 : c;
}

static int crt_toupper(int c)
{
	return up(c);
}

static int crt_stricmp(const char *a, const char *b)
{
	while (*a && up((unsigned char)*a) == up((unsigned char)*b)) {
		a++;
		b++;
	}
	return up((unsigned char)*a) - up((unsigned char)*b);
}

static int crt_strnicmp(const char *a, const char *b, unsigned n)
{
	while (n && *a && up((unsigned char)*a) == up((unsigned char)*b)) {
		a++;
		b++;
		n--;
	}
	return n ? up((unsigned char)*a) - up((unsigned char)*b) : 0;
}

static int crt_strncmp(const char *a, const char *b, unsigned n)
{
	while (n && *a && *a == *b) {
		a++;
		b++;
		n--;
	}
	return n ? (unsigned char)*a - (unsigned char)*b : 0;
}

static char *crt_strstr(const char *h, const char *n)
{
	unsigned nl = strlen(n);

	if (nl == 0)
		return (char *)h;
	for (; *h; h++)
		if (*h == *n && memcmp(h, n, nl) == 0)
			return (char *)h;
	return NULL;
}

static char *crt_strrchr(const char *s, int c)
{
	const char *r = NULL;

	for (;; s++) {
		if (*s == (char)c)
			r = s;
		if (!*s)
			return (char *)r;
	}
}

static char *crt_strchr(const char *s, int c)
{
	for (;; s++) {
		if (*s == (char)c)
			return (char *)s;
		if (!*s)
			return NULL;
	}
}

static char *crt_strncpy(char *d, const char *s, unsigned n)
{
	unsigned i;

	for (i = 0; i < n && s[i]; i++)
		d[i] = s[i];
	for (; i < n; i++)
		d[i] = 0;
	return d;
}

static char *crt_strncat(char *d, const char *s, unsigned n)
{
	char *p = d + strlen(d);

	for (; n && *s; n--)
		*p++ = *s++;
	*p = 0;
	return d;
}

static int crt_atoi(const char *s)
{
	int neg = 0, v = 0;

	while (*s == ' ' || (*s >= 9 && *s <= 13))
		s++;
	if (*s == '-' || *s == '+')
		neg = *s++ == '-';
	for (; *s >= '0' && *s <= '9'; s++)
		v = v * 10 + (*s - '0');
	return neg ? -v : v;
}

/* operator delete(void *) */
static void crt_delete(void *p)
{
	if (p)
		HeapFree(0, 0, p);
}

static char *crt_strpbrk(const char *s, const char *set)
{
	const char *p;

	for (; *s; s++)
		for (p = set; *p; p++)
			if (*p == *s)
				return (char *)s;
	return NULL;
}

static char *crt_strupr(char *s)
{
	char *p;

	for (p = s; *p; p++)
		*p = (char)up((unsigned char)*p);
	return s;
}

static void *crt_memmove(void *d, const void *s, unsigned n)
{
	unsigned char *dp = d;
	const unsigned char *sp = s;

	if (dp < sp || dp >= sp + n) {
		while (n--)
			*dp++ = *sp++;
	} else {
		dp += n;
		sp += n;
		while (n--)
			*--dp = *--sp;
	}
	return d;
}

static unsigned crt_wcslen(const unsigned short *s)
{
	const unsigned short *e = s;

	while (*e)
		e++;
	return (unsigned)(e - s);
}

static unsigned crt_wcstombs(char *d, const unsigned short *s, unsigned n)
{
	unsigned i = 0;

	if (!d)
		return crt_wcslen(s);
	while (i < n && s[i]) {
		d[i] = s[i] < 256 ? (char)s[i] : '?';
		i++;
	}
	if (i < n)
		d[i] = 0;
	return i;
}

static char *crt_setlocale(int cat, const char *loc)
{
	(void)cat; (void)loc;
	return "C";
}

/* ---- numbers ---- */

static unsigned long crt_strtoul_core(const char *s, char **end, int base, int *neg, int *ovf)
{
	unsigned long v = 0;
	const char *start = s;
	int any = 0;

	*neg = *ovf = 0;
	while (*s == ' ' || (*s >= 9 && *s <= 13))
		s++;
	if (*s == '-' || *s == '+')
		*neg = *s++ == '-';
	if ((base == 0 || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		s += 2;
		base = 16;
	} else if (base == 0) {
		base = s[0] == '0' ? 8 : 10;
	}
	if (base < 2 || base > 36) {
		if (end)
			*end = (char *)start;
		return 0;
	}
	for (;; s++) {
		int d;
		unsigned long nv;
		if (*s >= '0' && *s <= '9')
			d = *s - '0';
		else if (*s >= 'a' && *s <= 'z')
			d = *s - 'a' + 10;
		else if (*s >= 'A' && *s <= 'Z')
			d = *s - 'A' + 10;
		else
			break;
		if (d >= base)
			break;
		nv = v * (unsigned long)base + (unsigned long)d;
		if (v > (0xFFFFFFFFul - (unsigned long)d) / (unsigned long)base)
			*ovf = 1;
		v = nv;
		any = 1;
	}
	if (end)
		*end = (char *)(any ? s : start);
	return v;
}

static unsigned long crt_strtoul(const char *s, char **end, int base)
{
	int neg, ovf;
	unsigned long v = crt_strtoul_core(s, end, base, &neg, &ovf);

	if (ovf)
		return 0xFFFFFFFFul;
	return neg ? 0ul - v : v;
}

static long crt_strtol(const char *s, char **end, int base)
{
	int neg, ovf;
	unsigned long v = crt_strtoul_core(s, end, base, &neg, &ovf);

	if (neg)
		return (ovf || v > 0x80000000ul) ? (long)0x80000000ul : (long)(0ul - v);
	return (ovf || v > 0x7FFFFFFFul) ? 0x7FFFFFFF : (long)v;
}

/* ---- printf ---- */

struct out {
	char *buf;
	unsigned cap, n;
};

static void emit(struct out *o, char c)
{
	if (o->n < o->cap)
		o->buf[o->n] = c;
	o->n++;
}

static void pad(struct out *o, char c, int n)
{
	while (n-- > 0)
		emit(o, c);
}

/* Subset of C99 printf: flags -+ #0, width, .prec, * , h l, d i u x X o c s p f %. */
static unsigned format(struct out *o, const char *f, char *ap)
{
	for (; *f; f++) {
		int left = 0, plus = 0, space = 0, alt = 0, zero = 0, width = 0, prec = -1;
		int lng = 0, shrt = 0;
		char conv, tmp[40], pre[3];
		const char *s;
		int len, npre = 0, i;
		unsigned long v;
		int neg = 0, base = 10, upper = 0, isnum = 0;

		if (*f != '%') {
			emit(o, *f);
			continue;
		}
		f++;
		for (;; f++) {
			if (*f == '-') left = 1;
			else if (*f == '+') plus = 1;
			else if (*f == ' ') space = 1;
			else if (*f == '#') alt = 1;
			else if (*f == '0') zero = 1;
			else break;
		}
		if (*f == '*') {
			width = *(int *)ap;
			ap += 4;
			f++;
			if (width < 0) {
				left = 1;
				width = -width;
			}
		} else {
			while (*f >= '0' && *f <= '9')
				width = width * 10 + (*f++ - '0');
		}
		if (*f == '.') {
			f++;
			prec = 0;
			if (*f == '*') {
				prec = *(int *)ap;
				ap += 4;
				f++;
			} else {
				while (*f >= '0' && *f <= '9')
					prec = prec * 10 + (*f++ - '0');
			}
		}
		for (;; f++) {
			if (*f == 'l') lng = 1;
			else if (*f == 'h') shrt = 1;
			else break;
		}
		conv = *f;
		if (!conv)
			break;
		s = tmp;
		switch (conv) {
		case '%':
			emit(o, '%');
			continue;
		case 'c':
			tmp[0] = *ap;
			ap += 4;
			len = 1;
			break;
		case 's': {
			const char *a = *(const char **)ap;
			ap += 4;
			s = a ? a : "(null)";
			for (len = 0; s[len] && (prec < 0 || len < prec); len++)
				;
			break;
		}
		case 'f':
		case 'e':
		case 'g':
		case 'E':
		case 'G': {
			double d = *(double *)ap;
			unsigned long ip, fi, scale = 1;
			char *p = tmp + sizeof tmp;
			int nf = prec < 0 ? 6 : prec;
			ap += 8;
			if (nf > 9)
				nf = 9;
			for (i = 0; i < nf; i++)
				scale *= 10;
			if (d < 0) {
				neg = 1;
				d = -d;
			}
			if (d > 4000000000.0)
				d = 4000000000.0;
			ip = (unsigned long)d;
			fi = (unsigned long)((d - (double)ip) * (double)scale + 0.5);
			if (fi >= scale) {
				fi -= scale;
				ip++;
			}
			for (i = nf - 1; i >= 0; i--) {
				*--p = (char)('0' + fi % 10);
				fi /= 10;
			}
			if (nf || alt)
				*--p = '.';
			do {
				*--p = (char)('0' + ip % 10);
				ip /= 10;
			} while (ip);
			s = p;
			len = (int)(tmp + sizeof tmp - p);
			isnum = 2;
			break;
		}
		case 'p':
			v = *(unsigned long *)ap;
			ap += 4;
			base = 16;
			upper = 1;
			prec = 8;
			isnum = 1;
			goto number;
		case 'd':
		case 'i': {
			long sv;
			sv = *(long *)ap;
			ap += 4;
			if (shrt)
				sv = (short)sv;
			if (sv < 0) {
				neg = 1;
				v = 0ul - (unsigned long)sv;
			} else {
				v = (unsigned long)sv;
			}
			isnum = 1;
			goto number;
		}
		case 'u':
		case 'x':
		case 'X':
		case 'o':
			v = *(unsigned long *)ap;
			ap += 4;
			if (shrt)
				v &= 0xFFFF;
			base = conv == 'o' ? 8 : (conv == 'u' ? 10 : 16);
			upper = conv == 'X';
			isnum = 1;
		number:
			{
				char *p = tmp + sizeof tmp;
				(void)lng;
				while (v) {
					unsigned d = (unsigned)(v % (unsigned)base);
					*--p = (char)(d + (d < 10 ? '0' : (upper ? 'A' : 'a') - 10));
					v /= (unsigned)base;
				}
				s = p;
				len = (int)(tmp + sizeof tmp - p);
				if (prec == 0 && len == 0)
					len = 0;
				else if (len == 0 && prec != 0) {
					*--p = '0';
					s = p;
					len = 1;
				}
				if (alt && base == 8 && s[0] != '0') {
					*--p = '0';
					s = p;
					len++;
				}
			}
			break;
		default:
			emit(o, '%');
			emit(o, conv);
			continue;
		}
		if (isnum == 1) {
			if (prec >= 0)
				zero = 0;
			if (alt && base == 16 && conv != 'p' && !(len == 1 && s[0] == '0')) {
				pre[npre++] = '0';
				pre[npre++] = upper ? 'X' : 'x';
			}
		}
		if (isnum) {
			if (neg)
				pre[npre++] = '-';
			else if (plus)
				pre[npre++] = '+';
			else if (space)
				pre[npre++] = ' ';
		}
		{
			int zeros = 0;
			if (isnum == 1 && prec > len)
				zeros = prec - len;
			if (isnum && zero && !left && width > len + zeros + npre)
				zeros = width - len - npre;
			if (!left)
				pad(o, ' ', width - len - zeros - npre);
			for (i = 0; i < npre; i++)
				emit(o, pre[i]);
			pad(o, '0', zeros);
			for (i = 0; i < len; i++)
				emit(o, s[i]);
			if (left)
				pad(o, ' ', width - len - zeros - npre);
		}
	}
	return o->n;
}

static int crt_vsnprintf(char *buf, unsigned n, const char *f, char *ap)
{
	struct out o;

	o.buf = buf;
	o.cap = n;
	o.n = 0;
	format(&o, f, ap);
	if (o.n > n)
		return -1;
	if (o.n < n)
		buf[o.n] = 0;
	return (int)o.n;
}

static int crt_vsprintf(char *buf, const char *f, char *ap)
{
	struct out o;

	o.buf = buf;
	o.cap = 0x7FFFFFFF;
	o.n = 0;
	format(&o, f, ap);
	buf[o.n] = 0;
	return (int)o.n;
}

/* ---- misc ---- */

static char *crt_fullpath(char *abs, const char *rel, unsigned max)
{
	char tmp[260];
	unsigned long n;

	if (!rel || !*rel)
		rel = ".";
	n = GetFullPathNameA(rel, sizeof tmp, tmp, NULL);
	if (n == 0 || n >= sizeof tmp)
		return NULL;
	if (!abs) {
		abs = HeapAlloc(0, 0, max > n ? max : n + 1);
		if (!abs)
			return NULL;
	} else if (n >= max) {
		return NULL;
	}
	memcpy(abs, tmp, n + 1);
	return abs;
}

static void crt_qsort(void *base, unsigned n, unsigned size, int (*cmp)(const void *, const void *))
{
	char *a = base;
	char t[256];
	unsigned gap, i, j;

	if (size == 0 || size > sizeof t)
		return;
	/* shell sort (Knuth gaps): in place, no recursion, no allocation */
	for (gap = 1; gap < n / 3; gap = gap * 3 + 1)
		;
	for (; gap > 0; gap /= 3) {
		for (i = gap; i < n; i++) {
			memcpy(t, a + i * size, size);
			for (j = i; j >= gap && cmp(a + (j - gap) * size, t) > 0; j -= gap)
				memcpy(a + j * size, a + (j - gap) * size, size);
			memcpy(a + j * size, t, size);
		}
	}
}

static void crt_purecall(void)
{
	static const char m[] = "R6025\r\n- pure virtual function call\r\n";

	dos_write(m, sizeof m - 1);
	dos_exit(3);
}

/* ---- x87: _ftol and _CIpow (arguments in st(0), st(1)) ---- */

/* _ftol: truncate st(0) to a 64-bit integer in edx:eax (low half in eax). */
__asm__(
	".text\n"
	".globl crt_ftol\n"
	"crt_ftol:\n"
	"	subl $12, %esp\n"
	"	fnstcw (%esp)\n"
	"	movzwl (%esp), %eax\n"
	"	orl $0xC00, %eax\n"
	"	movw %ax, 2(%esp)\n"
	"	fldcw 2(%esp)\n"
	"	fistpll 4(%esp)\n"
	"	fldcw (%esp)\n"
	"	movl 4(%esp), %eax\n"
	"	movl 8(%esp), %edx\n"
	"	addl $12, %esp\n"
	"	ret\n"
	/* _CIpow: pow(x = st(1), y = st(0)); result in st(0), both inputs popped */
	".globl crt_cipow\n"
	"crt_cipow:\n"
	"	subl $16, %esp\n"
	"	fstpl 8(%esp)\n"
	"	fstpl (%esp)\n"
	"	call crt_pow\n"
	"	addl $16, %esp\n"
	"	ret\n"
);
extern char crt_ftol[] __asm__("crt_ftol");
extern char crt_cipow[] __asm__("crt_cipow");
double crt_pow(double x, double y) __asm__("crt_pow");

static double fpu_trunc(double v)
{
	double r;
	unsigned short cw[2];

	__asm__ volatile (
		"fnstcw %1\n\t"
		"movzwl %1, %%eax\n\t"
		"orl $0xC00, %%eax\n\t"
		"movw %%ax, 2+%1\n\t"
		"fldcw 2+%1\n\t"
		"fldl %2\n\t"
		"frndint\n\t"
		"fstpl %0\n\t"
		"fldcw %1"
		: "=m"(r), "=m"(cw)
		: "m"(v)
		: "eax", "memory", "cc");
	return r;
}

/* 2^(y * log2(ax)) for ax > 0: split z into integer and fraction for f2xm1. */
static double pow_pos(double ax, double y)
{
	double r;

	__asm__ volatile (
		"fldl %2\n\t"
		"fldl %1\n\t"
		"fyl2x\n\t"		/* st0 = z */
		"fld %%st(0)\n\t"
		"frndint\n\t"		/* st0 = zi, st1 = z */
		"fxch\n\t"
		"fsub %%st(1), %%st\n\t"	/* st0 = z - zi, st1 = zi */
		"f2xm1\n\t"
		"fld1\n\t"
		"faddp\n\t"
		"fscale\n\t"
		"fstp %%st(1)\n\t"
		"fstpl %0"
		: "=m"(r)
		: "m"(ax), "m"(y)
		: "memory", "cc");
	return r;
}

double crt_pow(double x, double y)
{
	double inf = __builtin_inf();
	int odd = 0;

	if (y == 0)
		return 1.0;
	if (x != x || y != y)
		return x + y;
	if (x == 0)
		return y > 0 ? 0.0 : inf;
	if (y == inf || y == -inf) {
		double ax = x < 0 ? -x : x;
		if (ax == 1.0)
			return 1.0;
		return (ax > 1.0) == (y > 0) ? inf : 0.0;
	}
	if (x < 0) {
		double yi = fpu_trunc(y);
		if (yi != y)
			return __builtin_nan("");
		odd = fpu_trunc(y / 2) != y / 2;
		x = -x;
	}
	if (x == inf)
		return y > 0 ? (odd ? -inf : inf) : (odd ? -0.0 : 0.0);
	x = pow_pos(x, y);
	return odd ? -x : x;
}

const struct k32_entry crtdll_table[] = {
	{ "_fullpath", (void *)crt_fullpath },
	{ "strtoul", (void *)crt_strtoul },
	{ "strtol", (void *)crt_strtol },
	{ "toupper", (void *)crt_toupper },
	{ "_vsnprintf", (void *)crt_vsnprintf },
	{ "vsprintf", (void *)crt_vsprintf },
	{ "_CIpow", (void *)crt_cipow },
	{ "qsort", (void *)crt_qsort },
	{ "_ftol", (void *)crt_ftol },
	{ "memmove", (void *)crt_memmove },
	{ "_stricmp", (void *)crt_stricmp },
	{ "_strnicmp", (void *)crt_strnicmp },
	{ "strncmp", (void *)crt_strncmp },
	{ "strstr", (void *)crt_strstr },
	{ "strpbrk", (void *)crt_strpbrk },
	{ "strrchr", (void *)crt_strrchr },
	{ "strchr", (void *)crt_strchr },
	{ "strncpy", (void *)crt_strncpy },
	{ "strncat", (void *)crt_strncat },
	{ "atoi", (void *)crt_atoi },
	{ "??3@YAXPAX@Z", (void *)crt_delete },
	{ "_purecall", (void *)crt_purecall },
	{ "_strupr", (void *)crt_strupr },
	{ "wcslen", (void *)crt_wcslen },
	{ "wcstombs", (void *)crt_wcstombs },
	{ "setlocale", (void *)crt_setlocale },
	{ 0, 0 }
};
