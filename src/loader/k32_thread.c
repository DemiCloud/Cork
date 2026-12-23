/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* KERNEL32 threads and synchronisation.  Threads are preempted from the RTC
 * interrupt (see irq.c) but only while running guest code, so every built-in
 * is atomic.  Blocking calls yield explicitly. */
#include "k32.h"
#include "irq.h"
#include "guard.h"
#include "util.h"
#include "dos.h"
#include "trace.h"
#include "dpmi.h"

#define STD __attribute__((stdcall))

#define MAX_THREADS 16
#define MAX_OBJS 64
#define CREATE_SUSPENDED 4
#define MIN_STACK (64 * 1024)
#define DEF_STACK (256 * 1024)
#define ERR_ALREADY_EXISTS 183
#define ERR_NOT_ENOUGH_MEMORY 8
#define ERR_INVALID_HANDLE 6
#define ERR_INVALID_PARAMETER 87
#define ERR_NOT_OWNER 288
#define ERR_TOO_MANY_POSTS 298
#define WAIT_FAILED 0xFFFFFFFFu
#define WAIT_TIMEOUT 258u
#define WAIT_ABANDONED 0x80u
#define INFINITE 0xFFFFFFFFu
#define MAX_WAIT 64

enum { T_FREE, T_READY, T_DEAD };

/* esp and fpu are used by sw_entry (irq.c): keep them first. */
struct thread {
	unsigned esp;
	unsigned char fpu[108];
	unsigned fs;		/* selector of the thread's TEB (sw_entry loads FS, offset 112) */
	unsigned *teb;
	int state;
	int susp;
	int prio;
	unsigned id;
	void *stack;
	unsigned stack_size;
	void *tls[64];
};

enum { O_MUTEX = 1, O_EVENT, O_SEM };

/* One table for mutexes, events and semaphores (they share a name space). */
struct sobj {
	int type;		/* 0 = free */
	int refs;
	unsigned owner;		/* mutex: owning thread id, 0 = free */
	unsigned count;		/* mutex: recursion; semaphore: count */
	unsigned max;		/* semaphore */
	int manual, sig;	/* event */
	int abandoned;		/* mutex: owner died */
	char name[32];
};

#define CANARY 32
#define CANARY_BYTE 0xA5

static struct thread threads[MAX_THREADS];
static struct sobj objs[MAX_OBJS];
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

static void thr_init(void);

/* CORK.NOP (cwd or C:\) disables the RTC preemption: threads switch only when
 * the running one waits, sleeps or yields. A debugging aid. */
static int no_preempt(void)
{
	static int v = -1;
	if (v < 0) {
		int h = dos_open("CORK.NOP");
		if (h < 0)
			h = dos_open("C:\\CORK.NOP");
		v = h >= 0;
		if (h >= 0)
			dos_close(h);
	}
	return v;
}

void thr_yield(void)
{
	thr_init();	/* thread 0 must be READY or sched_pick exits */
	yield();
}

/* Minimal Win32 TEB, one page per thread, behind FS: games' SEH prologues
 * read and write fs:[0] (exception chain); with FS at base 0 those writes
 * land in the real-mode vector table. */
static void teb_fill(struct thread *t, unsigned top, unsigned low)
{
	unsigned i;
	if (!t->teb) {
		t->teb = HeapAlloc(0, 0, 0x1000);
		if (!t->teb)
			return;
		t->fs = dpmi_selector((unsigned)t->teb, 0xfff);
	}
	for (i = 0; i < 0x400; i++)
		t->teb[i] = 0;
	t->teb[0] = 0xFFFFFFFFu;	/* end of the SEH chain */
	t->teb[1] = top;
	t->teb[2] = low;
	t->teb[6] = (unsigned)t->teb;	/* 0x18 self */
	t->teb[8] = 0x200;		/* 0x20 process id */
	t->teb[9] = t->id;		/* 0x24 thread id */
	t->teb[11] = (unsigned)t->tls;	/* 0x2C TLS array */
}

void thr_teb_init(void)
{
	unsigned esp;
	thr_init();
	__asm__ volatile ("movl %%esp, %0" : "=r"(esp));
	teb_fill(&threads[0], (esp + 0xfff) & ~0xfffu, esp - 0x100000);
	if (threads[0].fs)
		__asm__ volatile ("movw %w0, %%fs" : : "r"(threads[0].fs));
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
	unsigned i;

	(void)code;
	for (i = 0; i < MAX_OBJS; i++)
		if (objs[i].type == O_MUTEX && objs[i].owner == sched_cur->id) {
			objs[i].owner = 0;
			objs[i].count = 0;
			objs[i].abandoned = 1;
		}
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

STD int TerminateThread(void *h, unsigned code)
{
	(void)code;
	if (!is_thread(h) || (struct thread *)h == sched_cur)
		return 0;
	((struct thread *)h)->state = T_DEAD;
	return 1;
}

/* Tracing aid (watchdog report): where each live thread is parked, as the
 * guest code addresses found on its saved stack. */
static void thr_dump_stack(struct thread *t)
{
	unsigned *sp = (unsigned *)t->esp;
	unsigned w;

	for (w = 0; w < 96 && (unsigned)(sp + w) < (unsigned)t->stack + t->stack_size; w++)
		if (sp[w] >= 0x401000 && sp[w] < 0x10000000) {
			dos_puts(" ");
			put_hex(sp[w]);
		}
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
	if (!irq_active && !no_preempt() && irq_start() != 0) {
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
	t->stack_size = stack;
	for (i = 0; i < CANARY; i++)
		((unsigned char *)mem)[i] = CANARY_BYTE;
	t->susp = (flags & CREATE_SUSPENDED) ? 1 : 0;
	t->prio = 0;
	t->id = 0x100 + 4 * (unsigned)(t - threads);
	for (i = 0; i < 64; i++)
		t->tls[i] = 0;
	teb_fill(t, (unsigned)mem + stack, (unsigned)mem);
	t->state = T_READY;
	if (tid)
		*tid = t->id;
	if (!irq_active)
		guard_note(no_preempt() ? "preemption OFF (CORK.NOP): cooperative threads"
					: "preemption on (first CreateThread)");
	irq_active = 1;
	return t;
}

void thr_dump(void)
{
	unsigned i;

	for (i = 0; i < MAX_THREADS; i++) {
		struct thread *t = &threads[i];

		if (t->state != T_READY)
			continue;
		dos_puts("THREAD ");
		put_dec(i);
		dos_puts(t == sched_cur ? " (running)" : " stack:");
		if (t != sched_cur)
			thr_dump_stack(t);
		dos_puts("\r\n");
	}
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

STD int GetThreadPriority(void *h)
{
	if (!is_thread(h))
		return 0x7fffffff;	/* THREAD_PRIORITY_ERROR_RETURN */
	return ((struct thread *)h)->prio;
}

STD int GetExitCodeThread(void *h, unsigned long *code)
{
	if (!is_thread(h) || !code)
		return 0;
	*code = ((struct thread *)h)->state == T_READY ? 259 : 0;
	return 1;
}

STD void Sleep(unsigned ms);

STD unsigned SleepEx(unsigned ms, int alertable)
{
	(void)alertable;
	Sleep(ms);
	return 0;
}

static int is_obj(void *h)
{
	struct sobj *o = h;

	return o >= objs && o < objs + MAX_OBJS && o->type;
}

static int name_eq(const char *a, const char *b)
{
	unsigned j;

	for (j = 0; j < sizeof((struct sobj *)0)->name - 1 && a[j] && a[j] == b[j]; j++)
		;
	return a[j] == b[j];
}

/* Create or open a named object. *existed is set when the name was taken. */
static struct sobj *obj_new(int type, const char *name, int *existed)
{
	struct sobj *m = 0;
	unsigned i, j;

	thr_init();
	*existed = 0;
	for (i = 0; i < MAX_OBJS; i++) {
		struct sobj *c = &objs[i];
		if (!c->type) {
			if (!m)
				m = c;
		} else if (name && c->name[0] && name_eq(name, c->name)) {
			if (c->type != type) {
				SetLastError(ERR_INVALID_HANDLE);
				return 0;
			}
			c->refs++;
			*existed = 1;
			return c;
		}
	}
	if (!m) {
		SetLastError(ERR_NOT_ENOUGH_MEMORY);
		return 0;
	}
	memset(m, 0, sizeof *m);
	m->type = type;
	m->refs = 1;
	if (name)
		for (j = 0; j < sizeof m->name - 1 && name[j]; j++)
			m->name[j] = name[j];
	return m;
}

STD void *CreateMutexA(void *attr, int owned, const char *name)
{
	struct sobj *m;
	int ex;

	(void)attr;
	m = obj_new(O_MUTEX, name, &ex);
	if (!m)
		return 0;
	if (!ex && owned) {
		m->owner = sched_cur->id;
		m->count = 1;
	}
	SetLastError(ex ? ERR_ALREADY_EXISTS : 0);
	return m;
}

STD void *CreateEventA(void *attr, int manual, int initial, const char *name)
{
	struct sobj *m;
	int ex;

	(void)attr;
	m = obj_new(O_EVENT, name, &ex);
	if (!m)
		return 0;
	if (!ex) {
		m->manual = manual != 0;
		m->sig = initial != 0;
	}
	SetLastError(ex ? ERR_ALREADY_EXISTS : 0);
	return m;
}

STD void *CreateSemaphoreA(void *attr, long initial, long max, const char *name)
{
	struct sobj *m;
	int ex;

	(void)attr;
	if (max <= 0 || initial < 0 || initial > max) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	m = obj_new(O_SEM, name, &ex);
	if (!m)
		return 0;
	if (!ex) {
		m->count = (unsigned)initial;
		m->max = (unsigned)max;
	}
	SetLastError(ex ? ERR_ALREADY_EXISTS : 0);
	return m;
}

STD int SetEvent(void *h)
{
	struct sobj *o = h;

	if (!is_obj(h) || o->type != O_EVENT) {
		SetLastError(ERR_INVALID_HANDLE);
		return 0;
	}
	o->sig = 1;
	return 1;
}

STD int ResetEvent(void *h)
{
	struct sobj *o = h;

	if (!is_obj(h) || o->type != O_EVENT) {
		SetLastError(ERR_INVALID_HANDLE);
		return 0;
	}
	o->sig = 0;
	return 1;
}

/* Wakes waiters, then resets: they poll, so one yield round suffices. */
STD int PulseEvent(void *h)
{
	if (!SetEvent(h))
		return 0;
	if (irq_active)
		thr_yield();
	return ResetEvent(h);
}

STD int ReleaseMutex(void *h)
{
	struct sobj *o = h;

	if (!is_obj(h) || o->type != O_MUTEX) {
		SetLastError(ERR_INVALID_HANDLE);
		return 0;
	}
	thr_init();
	if (o->owner != sched_cur->id || o->count == 0) {
		SetLastError(ERR_NOT_OWNER);
		return 0;
	}
	if (--o->count == 0)
		o->owner = 0;
	return 1;
}

STD int ReleaseSemaphore(void *h, long n, long *prev)
{
	struct sobj *o = h;

	if (!is_obj(h) || o->type != O_SEM) {
		SetLastError(ERR_INVALID_HANDLE);
		return 0;
	}
	if (n <= 0) {
		SetLastError(ERR_INVALID_PARAMETER);
		return 0;
	}
	if (n > (long)(o->max - o->count)) {
		SetLastError(ERR_TOO_MANY_POSTS);
		return 0;
	}
	if (prev)
		*prev = (long)o->count;
	o->count += (unsigned)n;
	return 1;
}

/* Called by CloseHandle: nonzero if h was a thread or sync object handle. */
int k32_close_sync(void *h)
{
	struct sobj *m = h;

	if (is_obj(h)) {
		if (--m->refs <= 0)
			m->type = 0;
		return 1;
	}
	return is_thread(h);
}

/* Wait satisfied now?  take: consume it (mutex ownership, auto-reset,
 * semaphore count).  Returns 1 satisfied, 0 not, -1 bad handle; *ab is set
 * for an abandoned mutex. */
static int sig_state(void *h, int take, int *ab)
{
	struct sobj *o = h;
	struct thread *t = h;

	if (is_thread(h))
		return t->state != T_READY;
	if (!is_obj(h))
		return -1;
	switch (o->type) {
	case O_MUTEX:
		if (o->count && o->owner != sched_cur->id)
			return 0;
		if (take) {
			o->owner = sched_cur->id;
			o->count++;
			if (o->abandoned) {
				o->abandoned = 0;
				*ab = 1;
			}
		}
		return 1;
	case O_EVENT:
		if (!o->sig)
			return 0;
		if (take && !o->manual)
			o->sig = 0;
		return 1;
	default:
		if (!o->count)
			return 0;
		if (take)
			o->count--;
		return 1;
	}
}

extern STD unsigned timeGetTime(void);

static void wait_yield(void)
{
	if (irq_active)
		thr_yield();
}

STD unsigned WaitForMultipleObjects(unsigned n, void *const *hs, int all, unsigned ms)
{
	unsigned start, i;

	thr_init();
	if (n == 0 || n > MAX_WAIT || !hs) {
		SetLastError(ERR_INVALID_PARAMETER);
		return WAIT_FAILED;
	}
	start = timeGetTime();
	for (;;) {
		int ab = 0;

		if (all) {
			int ok = 1;
			for (i = 0; i < n; i++) {
				int r = sig_state(hs[i], 0, &ab);
				if (r < 0) {
					SetLastError(ERR_INVALID_HANDLE);
					return WAIT_FAILED;
				}
				if (!r)
					ok = 0;
			}
			if (ok) {
				for (i = 0; i < n; i++)
					sig_state(hs[i], 1, &ab);
				return ab ? WAIT_ABANDONED : 0;
			}
		} else {
			for (i = 0; i < n; i++) {
				int r = sig_state(hs[i], 1, &ab);
				if (r < 0) {
					SetLastError(ERR_INVALID_HANDLE);
					return WAIT_FAILED;
				}
				if (r)
					return (ab ? WAIT_ABANDONED : 0) + i;
			}
		}
		if (ms != INFINITE && timeGetTime() - start >= ms)
			return WAIT_TIMEOUT;
		wait_yield();
	}
}

STD unsigned WaitForSingleObject(void *h, unsigned ms)
{
	return WaitForMultipleObjects(1, &h, 0, ms);
}

STD unsigned WaitForSingleObjectEx(void *h, unsigned ms, int alertable)
{
	(void)alertable;
	return WaitForSingleObject(h, ms);
}

STD void Sleep(unsigned ms)
{
	unsigned start;

	thr_init();
	if (trace_on && ms > 1) {
		dos_puts("Sleep ms=");
		put_dec(ms);
		dos_puts("\r\n");
	}
	if (ms == 0) {
		wait_yield();
		return;
	}
	start = timeGetTime();
	while (ms == INFINITE || timeGetTime() - start < ms)
		wait_yield();
}

STD unsigned GetTickCount(void)
{
	return timeGetTime();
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

STD int TryEnterCriticalSection(struct crit *c)
{
	unsigned me;

	thr_init();
	me = sched_cur->id;
	if (c->owner == 0) {
		c->owner = me;
		c->count = 1;
		return 1;
	}
	if (c->owner == me) {
		c->count++;
		return 1;
	}
	return 0;
}

STD void LeaveCriticalSection(struct crit *c)
{
	if (c->owner == sched_cur->id && --c->count == 0)
		c->owner = 0;
}

STD unsigned long GetCurrentThreadId(void)
{
	thr_init();
	return sched_cur->id;
}

/* 64 slots; values are per thread, zero in a new thread. */
static unsigned long long tls_used;

STD unsigned long TlsAlloc(void)
{
	unsigned i, j;

	for (i = 0; i < 64; i++) {
		if (tls_used & (1ULL << i))
			continue;
		tls_used |= 1ULL << i;
		for (j = 0; j < MAX_THREADS; j++)
			threads[j].tls[i] = 0;
		return i;
	}
	SetLastError(8);	/* ERROR_NOT_ENOUGH_MEMORY */
	return 0xFFFFFFFFul;
}

STD int TlsFree(unsigned long i)
{
	if (i >= 64 || !(tls_used & (1ULL << i))) {
		SetLastError(87);
		return 0;
	}
	tls_used &= ~(1ULL << i);
	return 1;
}

STD void *TlsGetValue(unsigned long i)
{
	if (i >= 64) {
		SetLastError(87);
		return 0;
	}
	SetLastError(0);
	return sched_cur->tls[i];
}

STD int TlsSetValue(unsigned long i, void *v)
{
	if (i >= 64 || !(tls_used & (1ULL << i))) {
		SetLastError(87);
		return 0;
	}
	sched_cur->tls[i] = v;
	return 1;
}

const struct k32_entry k32_thread_table[] = {
	{ "CreateThread", (void *)CreateThread },
	{ "ExitThread", (void *)ExitThread },
	{ "TerminateThread", (void *)TerminateThread },
	{ "ResumeThread", (void *)ResumeThread },
	{ "SuspendThread", (void *)SuspendThread },
	{ "SetThreadPriority", (void *)SetThreadPriority },
	{ "CreateMutexA", (void *)CreateMutexA },
	{ "CreateEventA", (void *)CreateEventA },
	{ "CreateSemaphoreA", (void *)CreateSemaphoreA },
	{ "SetEvent", (void *)SetEvent },
	{ "ResetEvent", (void *)ResetEvent },
	{ "PulseEvent", (void *)PulseEvent },
	{ "ReleaseMutex", (void *)ReleaseMutex },
	{ "ReleaseSemaphore", (void *)ReleaseSemaphore },
	{ "WaitForSingleObject", (void *)WaitForSingleObject },
	{ "WaitForSingleObjectEx", (void *)WaitForSingleObjectEx },
	{ "WaitForMultipleObjects", (void *)WaitForMultipleObjects },
	{ "Sleep", (void *)Sleep },
	{ "GetTickCount", (void *)GetTickCount },
	{ "InitializeCriticalSection", (void *)InitializeCriticalSection },
	{ "EnterCriticalSection", (void *)EnterCriticalSection },
	{ "TryEnterCriticalSection", (void *)TryEnterCriticalSection },
	{ "GetThreadPriority", (void *)GetThreadPriority },
	{ "GetExitCodeThread", (void *)GetExitCodeThread },
	{ "SleepEx", (void *)SleepEx },
	{ "LeaveCriticalSection", (void *)LeaveCriticalSection },
	{ "DeleteCriticalSection", (void *)DeleteCriticalSection },
	{ "GetCurrentThreadId", (void *)GetCurrentThreadId },
	{ "TlsAlloc", (void *)TlsAlloc },
	{ "TlsFree", (void *)TlsFree },
	{ "TlsGetValue", (void *)TlsGetValue },
	{ "TlsSetValue", (void *)TlsSetValue },
	{ 0, 0 }
};

/* Guard hook (guard.c): a thread stack must keep its low-end canary, and the
 * running thread's ESP must lie inside its own stack. Returns the offending
 * address (0 = fine; 1 = ESP out of range); now[] gets 8 bytes found there. */
unsigned thr_guard(unsigned char *now)
{
	unsigned i, j, k, esp;

	for (i = 1; i < MAX_THREADS; i++) {
		const unsigned char *st;
		struct thread *t = &threads[i];
		if (t->state == T_FREE || !t->stack)
			continue;
		st = t->stack;
		for (j = 0; j < CANARY; j++)
			if (st[j] != CANARY_BYTE) {
				for (k = 0; k < 8; k++)
					now[k] = st[(j & ~7u) + k];
				return (unsigned)st + (j & ~7u);
			}
	}
	if (sched_cur != &threads[0] && sched_cur->stack) {
		__asm__ volatile ("movl %%esp, %0" : "=r"(esp));
		if (esp < (unsigned)sched_cur->stack ||
		    esp > (unsigned)sched_cur->stack + sched_cur->stack_size) {
			for (k = 0; k < 8; k++)
				now[k] = 0;
			*(unsigned *)now = esp;
			*(unsigned *)(now + 4) = (unsigned)sched_cur->stack;
			return 1;
		}
	}
	return 0;
}
