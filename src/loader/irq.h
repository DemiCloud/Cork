/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* RTC periodic interrupt (IRQ 8, INT 70h) for the thread scheduler. */
#ifndef DOSPE_LOADER_IRQ_H
#define DOSPE_LOADER_IRQ_H

/* Hook INT 70h and enable the RTC periodic interrupt (1024 Hz). 0 on success. */
int irq_start(void);
int irq_running(void);
extern unsigned prof_on;
extern unsigned wd_limit;
void prof_dump(void);	/* top EIP buckets to stdout */

/* Disable the periodic interrupt and restore the old vector. Idempotent. */
void irq_stop(void);

/* Ticks counted since irq_start. */
extern volatile unsigned irq_ticks;

/* Nonzero once the scheduler has more than one thread to preempt among. */
extern volatile unsigned irq_active, irq_want;

/* Thread switch entry; yields with: pushfl; pushl %cs; call sw_entry. */
void sw_entry(void);

#endif
