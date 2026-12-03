/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 threads and synchronisation.  Threads are preempted from the RTC
 * interrupt (see irq.c) but only while running guest code, so every built-in
 * is atomic.  Blocking calls yield explicitly. */
#include "k32.h"
#include "irq.h"

#define STD __attribute__((stdcall))

#define MAX_THREADS 16
#define MAX_MUTEXES 16
#define CREATE_SUSPENDED 4
#define MIN_STACK (64 * 1024)
#define DEF_STACK (256 * 1024)
#define ERR_ALREADY_EXISTS 183
#define ERR_NOT_ENOUGH_MEMORY 8

enum { T_FREE, T_READY, T_DEAD };

/* esp and fpu are used by sw_entry (irq.c): keep them first. */
struct thread {
	unsigned esp;
	unsigned char fpu[108];
	int state;
	int susp;
	int prio;
	unsigned id;
	void *stack;
};

struct mutex {
	int used;
	unsigned owner, count;
	char name[32];
};

static struct thread threads[MAX_THREADS];
static struct mutex mutexes[MAX_MUTEXES];
struct thread *sched_cur = &threads[0];

void ExitThread(unsigned code) STD;
void thr_finish(unsigned code);
void thread_ret(void);

__asm__(
	".text\n"
	".globl _thread_ret\n"
	"_thread_ret:\n\t"
	"pushl %eax\n\t"
	"call _thr_finish\n"
);

void thr_yield(void);
static void yield(void)
{
	__asm__ volatile ("pushfl\n\tpushl %%cs\n\tcall _sw_entry" ::: "memory", "cc");
}

void thr_yield(void)
{
	yield();
}

static void thr_init(void)
{
	if (threads[0].state == T_FREE) {
		threads[0].state = T_READY;
		threads[0].id = 0x100;
		threads[0].prio = 0;
		/* initial FPU image: control word 037Fh, empty tag word */
		((unsigned *)threads[0].fpu)[0] = 0x37F;
		((unsigned *)threads[0].fpu)[2] = 0xFFFF;
	}
}

struct thread *sched_pick(void)
{
	unsigned idx = (unsigned)(sched_cur - threads);
	unsigned i;

	for (i = 1; i <= MAX_THREADS; i++) {
		struct thread *t = &threads[(idx + i) % MAX_THREADS];
		if (t->state == T_READY && t->susp == 0) {
			sched_cur = t;
			return t;
		}
	}
	/* nothing can run: every thread is suspended or dead */
	ExitProcess(1);
	return sched_cur;
}

void thr_finish(unsigned code)
{
	(void)code;
	sched_cur->state = T_DEAD;
	for (;;)
		yield();
}

STD void ExitThread(unsigned code)
{
	thr_finish(code);
}

static int is_thread(void *h)
{
	return (struct thread *)h >= threads && (struct thread *)h < threads + MAX_THREADS;
}

STD void *CreateThread(void *attr, unsigned long stack, unsigned long (STD *start)(void *),
		       void *param, unsigned long flags, unsigned long *tid)
{
	struct thread *t = 0;
	unsigned *sp;
	unsigned i, cs;
	char *mem;

	(void)attr;
	thr_init();
	for (i = 1; i < MAX_THREADS; i++) {
		struct thread *c = &threads[i];
		if (c->state == T_DEAD && c != sched_cur) {
			HeapFree(0, 0, c->stack);
			c->state = T_FREE;
		}
		if (!t && c->state == T_FREE)
			t = c;
	}
	if (!t) {
		SetLastError(ERR_NOT_ENOUGH_MEMORY);
		return 0;
	}
	if (stack == 0)
		stack = DEF_STACK;
	else if (stack < MIN_STACK)
		stack = MIN_STACK;
	mem = HeapAlloc(0, 0, stack);
	if (!mem) {
		SetLastError(ERR_NOT_ENOUGH_MEMORY);
		return 0;
	}
	if (!irq_active && irq_start() != 0) {
		HeapFree(0, 0, mem);
		SetLastError(ERR_NOT_ENOUGH_MEMORY);
		return 0;
	}
	__asm__ volatile ("movw %%cs, %w0" : "=r"(cs));
	cs &= 0xffff;
	/* top of stack, from low: pushal image, iret frame, return, argument */
	sp = (unsigned *)(((unsigned)mem + stack) & ~15u) - 16;
	for (i = 0; i < 8; i++)
		sp[i] = 0;
	sp[8] = (unsigned)start;
	sp[9] = cs;
	sp[10] = 0x202;
	sp[11] = (unsigned)thread_ret;
	sp[12] = (unsigned)param;
	for (i = 0; i < sizeof t->fpu; i++)
		t->fpu[i] = 0;
	((unsigned *)t->fpu)[0] = 0x37F;
	((unsigned *)t->fpu)[2] = 0xFFFF;
	t->esp = (unsigned)sp;
	t->stack = mem;
	t->susp = (flags & CREATE_SUSPENDED) ? 1 : 0;
	t->prio = 0;
	t->id = 0x100 + 4 * (unsigned)(t - threads);
	t->state = T_READY;
	if (tid)
		*tid = t->id;
	irq_active = 1;
	return t;
}

STD unsigned long ResumeThread(void *h)
{
	struct thread *t = h;
	int old;

	if (!is_thread(h) || t->state != T_READY)
		return (unsigned long)-1;
	old = t->susp;
	if (old > 0)
		t->susp--;
	return (unsigned long)old;
}

STD unsigned long SuspendThread(void *h)
{
	struct thread *t = h;
	int old;

	if (!is_thread(h) || t->state != T_READY)
		return (unsigned long)-1;
	old = t->susp++;
	if (t == sched_cur)
		yield();
	return (unsigned long)old;
}

STD int SetThreadPriority(void *h, int prio)
{
	if (!is_thread(h))
		return 0;
	((struct thread *)h)->prio = prio;
	return 1;
}

STD void *CreateMutexA(void *attr, int owned, const char *name)
{
	struct mutex *m = 0;
	unsigned i, j;

	(void)attr;
	thr_init();
	for (i = 0; i < MAX_MUTEXES; i++) {
		struct mutex *c = &mutexes[i];
		if (!c->used) {
			if (!m)
				m = c;
			continue;
		}
		if (name && c->name[0]) {
			for (j = 0; j < sizeof c->name - 1 && name[j] && name[j] == c->name[j]; j++)
				;
			if (name[j] == c->name[j]) {
				SetLastError(ERR_ALREADY_EXISTS);
				return c;
			}
		}
	}
	if (!m) {
		SetLastError(ERR_NOT_ENOUGH_MEMORY);
		return 0;
	}
	m->used = 1;
	m->owner = owned ? sched_cur->id : 0;
	m->count = owned ? 1 : 0;
	m->name[0] = 0;
	if (name) {
		for (j = 0; j < sizeof m->name - 1 && name[j]; j++)
			m->name[j] = name[j];
		m->name[j] = 0;
	}
	SetLastError(0);
	return m;
}

/* Called by CloseHandle: nonzero if h was a thread or mutex handle. */
int k32_close_sync(void *h)
{
	struct mutex *m = h;

	if (m >= mutexes && m < mutexes + MAX_MUTEXES) {
		m->used = 0;
		return 1;
	}
	return is_thread(h);
}

/* CRITICAL_SECTION: only the first two dwords are used (owner id, count). */
struct crit {
	unsigned owner, count;
};

STD void InitializeCriticalSection(struct crit *c)
{
	c->owner = 0;
	c->count = 0;
}

STD void DeleteCriticalSection(struct crit *c)
{
	c->owner = 0;
	c->count = 0;
}

STD void EnterCriticalSection(struct crit *c)
{
	unsigned me;

	thr_init();
	me = sched_cur->id;
	for (;;) {
		if (c->owner == 0) {
			c->owner = me;
			c->count = 1;
			return;
		}
		if (c->owner == me) {
			c->count++;
			return;
		}
		yield();
	}
}

STD void LeaveCriticalSection(struct crit *c)
{
	if (c->owner == sched_cur->id && --c->count == 0)
		c->owner = 0;
}

const struct k32_entry k32_thread_table[] = {
	{ "CreateThread", (void *)CreateThread },
	{ "ExitThread", (void *)ExitThread },
	{ "ResumeThread", (void *)ResumeThread },
	{ "SuspendThread", (void *)SuspendThread },
	{ "SetThreadPriority", (void *)SetThreadPriority },
	{ "CreateMutexA", (void *)CreateMutexA },
	{ "InitializeCriticalSection", (void *)InitializeCriticalSection },
	{ "EnterCriticalSection", (void *)EnterCriticalSection },
	{ "LeaveCriticalSection", (void *)LeaveCriticalSection },
	{ "DeleteCriticalSection", (void *)DeleteCriticalSection },
	{ 0, 0 }
};
