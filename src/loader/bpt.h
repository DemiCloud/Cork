/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Developer breakpoint logger (CORK.BPT), see bpt.c. */
#ifndef CORK_LOADER_BPT_H
#define CORK_LOADER_BPT_H

/* Call often (every import); plants breakpoints once their module is loaded. */
void bpt_poll(void);
void bpt_log(const char *tag, unsigned a, unsigned b, unsigned c, unsigned d);

#endif
