/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Command mode: REGEDIT.COM, START.COM and RUNDLL.COM are copies of the DPMI
 * stub; the program name tells the loader which command it was run as. */
#ifndef CORK_LOADER_CMD_H
#define CORK_LOADER_CMD_H

#define CMD_NONE 0	/* run as the plain loader: first argument is the program */
#define CMD_DONE 1	/* the command is finished */
#define CMD_RUN 2	/* START: run the PE named in exe */

/* prog: path of the running program (DOS environment tail). */
int cmd_dispatch(unsigned psp, const char *prog, char *exe, unsigned size);

#endif
