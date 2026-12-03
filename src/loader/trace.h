/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Import call tracer: DOSPE.TRC in the current directory turns it on. */
#ifndef DOSPE_LOADER_TRACE_H
#define DOSPE_LOADER_TRACE_H

extern int trace_on;

/* Enable tracing if DOSPE.TRC exists (or built with -DDOSPE_TRACE). */
void trace_init(void);
/* Thunk (and detail wrapper) for an import; returns fn when tracing is off. */
void *trace_hook(const char *name, void *fn);
/* Print a pending collapsed line. */
void trace_flush(void);

#endif
