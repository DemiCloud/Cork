/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* cork loader entry. The DPMI stub loads this PE image at any address,
 * applies its base relocations and calls start() with flat 32-bit
 * selectors in CS/DS/ES/SS (base 0, limit 4 GB). DOS calls go through the
 * DPMI host's INT 21h translation (DS:EDX buffers). */
#include "dos.h"
#include "dpmi.h"
#include "util.h"
#include "pe.h"
#include "trace.h"
#include "shot.h"
#include "irq.h"
#include "crash.h"
#include "guard.h"
#include "cmd.h"

#define STACK_SIZE (1024 * 1024)

unsigned loader_psp;

/* First blank-delimited word of the PSP command tail (PSP:80h), upper-cased
 * into buf. Returns 0 if the tail is empty. */
static const char *exe_arg(unsigned psp, char *buf, unsigned size)
{
	const unsigned char *t = (const unsigned char *)psp;
	unsigned len = t[0x80], i = 0, n = 0;

	while (i < len && (t[0x81 + i] == ' ' || t[0x81 + i] == '\t'))
		i++;
	while (i < len && t[0x81 + i] > ' ' && n + 1 < size) {
		char c = (char)t[0x81 + i++];
		buf[n++] = (c >= 'a' && c <= 'z') ? c - 32 : c;
	}
	buf[n] = 0;
	return n ? buf : 0;
}

static unsigned main_entry, main_sp;

void run_main(void) __attribute__((noinline, used));
void run_main(void)
{
	((void (*)(void))main_entry)();
	pe_process_detach();
	dos_exit(0);
}

/* Starts the program again from its entry point on a fresh stack (the
 * image is not reloaded). Used when it launches a copy of itself. */
void loader_restart(void)
{
	if (trace_on)
		dos_puts("restart main\r\n");
	__asm__ volatile ("movl %0, %%esp\n\tcall _run_main" : : "m"(main_sp));
	for (;;)
		;
}

void __stdcall start(unsigned psp, const char *prog)
{
	char name[64];
	const char *exe;
	unsigned char magic[4];
	unsigned char *p;
	int h;
	int n;
	unsigned entry;

	loader_psp = psp;
	trace_init();
	shot_init();
	crash_init();
	guard_init();
	thr_teb_init();
	{	/* the PSP handle table holds 20; Win32 games keep far more open */
		struct dosregs hr;
		hr.ax = 0x6700;
		hr.bx = 128;
		hr.cx = hr.dx = 0;
		dos_call(&hr);
	}
	if (trace_on) {
		dos_report_mem("start");
		irq_start();	/* RTC for the profiler and watchdog */
	}
	char cmdexe[64];
	int cmd = cmd_dispatch(psp, prog, cmdexe, sizeof cmdexe);

	if (cmd == CMD_DONE)
		dos_exit(0);
	if (cmd == CMD_NONE)
		dos_puts("C OK\r\n");

	p = cmd == CMD_NONE ? (unsigned char *)dpmi_alloc(65536) : 0;
	if (p != 0) {
		memset(p, 0x55, 65536);
		if (p[0] == 0x55 && p[65535] == 0x55) {
			dos_puts("ALLOC OK ");
			put_hex((unsigned)p);
			dos_puts("\r\n");
		}
	}

	exe = cmd == CMD_RUN ? cmdexe : exe_arg(psp, name, sizeof name);
	entry = pe_load(exe ? exe : "HELLO.EXE");
	if (entry != 0) {
		/* The stub stack is the top of the 64K .COM segment; a Windows
		 * main thread gets 1 MB. Run the entry on a bigger one. */
		unsigned char *stk = (unsigned char *)dpmi_alloc(STACK_SIZE);
		main_entry = entry;
		if (stk != 0) {
			static unsigned newsp;
			newsp = (unsigned)stk + STACK_SIZE - 16;
			main_sp = newsp;
			__asm__ volatile (
				"movl %%esp, %%ebx\n\t"
				"movl %1, %%esp\n\t"
				"call *%0\n\t"
				"movl %%ebx, %%esp"
				: "+a"(entry)
				: "m"(newsp)
				: "ebx", "ecx", "edx", "memory", "cc"
			);
		} else {
			((void (*)(void))entry)();
		}
	}
	pe_process_detach();
	dos_exit(0);
}
