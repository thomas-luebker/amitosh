/*
 *  Just enough exec/dos on pthreads for tests/diskthread_test.cpp.
 *  One lock for everything; Forbid() is that lock held (recursive), and a
 *  process that ends under Forbid() releases it, as on the Amiga.
 */
#ifndef EXEC_SHIM_H
#define EXEC_SHIM_H

#include <pthread.h>
#include <stdint.h>
#include <deque>

typedef uintptr_t ULONG;	// NP_Entry carries a function pointer
typedef signed char BYTE;
typedef void *APTR;
#define __saveds
#define NT_MESSAGE 5
#define NT_PROCESS 13
#define TAG_END 0
enum { NP_Entry = 1, NP_Name, NP_Priority, NP_StackSize };

struct Node { int ln_Type; };
struct Task { Node tc_Node; ULONG sigs, alloc; };
struct Process : Task { APTR pr_WindowPtr; };
struct MsgPort;
struct Message { Node mn_Node; MsgPort *mn_ReplyPort; unsigned mn_Length; };
struct MsgPort { Task *task; std::deque<Message *> q; };

static pthread_mutex_t shim_lock;
static pthread_cond_t shim_cond = PTHREAD_COND_INITIALIZER;
static thread_local Process *shim_self;
static thread_local int shim_forbid;
static void (*shim_wait_hook)(void);	// stands for a task exception during Wait()
static int shim_fail_proc;

static Process *shim_new_process(void)
{
	Process *p = new Process();
	p->tc_Node.ln_Type = NT_PROCESS;
	return p;
}
static void shim_init(void)
{
	pthread_mutexattr_t a;
	pthread_mutexattr_init(&a);
	pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(&shim_lock, &a);
	shim_self = shim_new_process();
}
static Task *FindTask(const char *) { return shim_self; }
static void Forbid(void) { pthread_mutex_lock(&shim_lock); shim_forbid++; }
static void Permit(void) { shim_forbid--; pthread_mutex_unlock(&shim_lock); }
static void Signal(Task *t, ULONG s)
{
	pthread_mutex_lock(&shim_lock);
	t->sigs |= s;
	pthread_cond_broadcast(&shim_cond);
	pthread_mutex_unlock(&shim_lock);
}
static ULONG SetSignal(ULONG n, ULONG m)
{
	pthread_mutex_lock(&shim_lock);
	ULONG old = shim_self->sigs;
	shim_self->sigs = (old & ~m) | (n & m);
	pthread_mutex_unlock(&shim_lock);
	return old;
}
static ULONG Wait(ULONG m)
{
	if (shim_wait_hook) {
		void (*h)(void) = shim_wait_hook;
		shim_wait_hook = 0;
		h();
	}
	pthread_mutex_lock(&shim_lock);
	while (!(shim_self->sigs & m))
		pthread_cond_wait(&shim_cond, &shim_lock);
	ULONG got = shim_self->sigs & m;
	shim_self->sigs &= ~m;
	pthread_mutex_unlock(&shim_lock);
	return got;
}
static int AllocSignal(int)
{
	for (int i = 16; i < 31; i++)
		if (!(shim_self->alloc & (1UL << i))) {
			shim_self->alloc |= 1UL << i;
			return i;
		}
	return -1;
}
static void FreeSignal(int s) { if (s >= 0) shim_self->alloc &= ~(1UL << s); }
static MsgPort *CreateMsgPort(void) { MsgPort *p = new MsgPort(); p->task = shim_self; return p; }
static void DeleteMsgPort(MsgPort *p) { delete p; }
static void PutMsg(MsgPort *p, Message *m)
{
	pthread_mutex_lock(&shim_lock);
	p->q.push_back(m);
	pthread_cond_broadcast(&shim_cond);
	pthread_mutex_unlock(&shim_lock);
}
static Message *GetMsg(MsgPort *p)
{
	pthread_mutex_lock(&shim_lock);
	Message *m = 0;
	if (!p->q.empty()) {
		m = p->q.front();
		p->q.pop_front();
	}
	pthread_mutex_unlock(&shim_lock);
	return m;
}
static void WaitPort(MsgPort *p)
{
	pthread_mutex_lock(&shim_lock);
	while (p->q.empty())
		pthread_cond_wait(&shim_cond, &shim_lock);
	pthread_mutex_unlock(&shim_lock);
}
static void *shim_entry(void *f)
{
	shim_self = shim_new_process();
	((void (*)(void))f)();
	while (shim_forbid)
		Permit();
	return 0;
}
static Process *CreateNewProcTags(ULONG, ULONG entry, ...)
{
	static Process dummy;
	pthread_t t;
	if (shim_fail_proc || pthread_create(&t, 0, shim_entry, (void *)entry))
		return 0;
	pthread_detach(t);
	return &dummy;
}
#endif
