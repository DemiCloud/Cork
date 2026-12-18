/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* COMCTL32 and WINSPOOL.DRV: built in so programs that link them load. The
 * tables list only what a measured program imports. There are no printers
 * and no image lists. */
#include "k32.h"

#define STD __attribute__((stdcall))

STD void SetLastError(unsigned long e);

STD int OpenPrinterA(char *name, void **h, void *defaults)
{
	(void)name; (void)defaults;
	if (h)
		*h = 0;
	SetLastError(1801);	/* ERROR_INVALID_PRINTER_NAME */
	return 0;
}

STD int ClosePrinter(void *h) { (void)h; return 1; }

STD long DocumentPropertiesA(void *hwnd, void *h, char *name, void *out, void *in, unsigned mode)
{
	(void)hwnd; (void)h; (void)name; (void)out; (void)in; (void)mode;
	return -1;	/* failure */
}

STD int ImageList_Destroy(void *il) { (void)il; return 1; }

STD void InitCommonControls(void) { }

void *comctl_ordinal(unsigned ord)
{
	return ord == 17 ? (void *)InitCommonControls : 0;
}

const struct k32_entry comctl_table[] = {
	{ "InitCommonControls", (void *)InitCommonControls },
	{ "ImageList_Destroy", (void *)ImageList_Destroy },
	{ 0, 0 }
};

const struct k32_entry winspool_table[] = {
	{ "OpenPrinterA", (void *)OpenPrinterA },
	{ "ClosePrinter", (void *)ClosePrinter },
	{ "DocumentPropertiesA", (void *)DocumentPropertiesA },
	{ 0, 0 }
};
