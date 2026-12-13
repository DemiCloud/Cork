/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Import call tracer: CORK.TRC in the current directory turns it on. */
#ifndef CORK_LOADER_TRACE_H
#define CORK_LOADER_TRACE_H

extern int trace_on;

/* Enable tracing if CORK.TRC exists (or built with -DCORK_TRACE). */
void trace_init(void);
/* Thunk (and detail wrapper) for an import; returns fn when tracing is off. */
void *trace_hook(const char *name, void *fn);
/* Trace one event line (a string literal), thinning repeats; nonzero if
 * it was printed in full. */
int trace_event(const char *line);
/* Print a pending collapsed line. */
void trace_flush(void);

#endif
