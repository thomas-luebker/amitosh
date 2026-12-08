/*
 *  diskthread_amiga.cpp - disk image I/O in its own process, see diskthread_amiga.h
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  The emulation task has task exceptions armed (emulated interrupts, Ctrl-C),
 *  so its private "done" signal must never be in the SetExcept() mask. A Ctrl-C
 *  exception may quit on top of the Wait() in diskthread_run(); the request then
 *  stays on the abandoned stack (inside Mac RAM, which is freed only after the
 *  drivers have closed) and diskthread_drain() waits for it.
 *
 *  A wait nested inside an exception eats the signal the interrupted Wait() is
 *  sleeping on, so every wait loop raises it again on the way out. All loops
 *  test a flag, an extra signal does no harm.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <string.h>

#include "diskthread_amiga.h"

#define BARRIER() __asm__ __volatile__("" : : : "memory")

struct disk_request {
	struct Message msg;
	diskthread_func func;		// NULL = quit
	void *handle;
	void *buffer;
	unsigned long long offset;
	size_t length;
	APTR window_ptr;		// the caller's pr_WindowPtr (DOS requesters)
	size_t result;
	volatile int done;
};

static struct Task *owner = NULL;		// the task that is served
static struct MsgPort *volatile disk_port = NULL;	// requests; created by the process
static volatile int proc_ready = 0, proc_ended = 0;
static BYTE done_sig = -1;
static ULONG done_mask = 0;
// Queued and finished requests: each counter has one writer
static volatile ULONG posted = 0, completed = 0;


static __saveds void disk_func(void)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	struct MsgPort *port = CreateMsgPort();
	struct MsgPort *devport = CreateMsgPort();
	if (port == NULL || devport == NULL) {
		if (port)
			DeleteMsgPort(port);
		if (devport)
			DeleteMsgPort(devport);
		Forbid();		// nothing may run between the flag and our end
		proc_ready = 1;
		Signal(owner, done_mask);
		return;
	}
	disk_port = port;
	proc_ready = 1;
	Signal(owner, done_mask);

	bool quit = false;
	while (!quit) {
		WaitPort(port);
		struct disk_request *r;
		while (!quit && (r = (struct disk_request *)GetMsg(port)) != NULL) {
			if (r->func == NULL) {
				quit = true;
				break;
			}
			me->pr_WindowPtr = r->window_ptr;
			r->result = r->func(r->handle, r->buffer, r->offset, r->length, devport);
			BARRIER();
			Forbid();	// the waiter must not free r before we are through with it
			r->done = 1;
			completed++;
			Signal(owner, done_mask);
			Permit();
		}
	}

	disk_port = NULL;
	DeleteMsgPort(port);
	DeleteMsgPort(devport);
	Forbid();
	proc_ended = 1;
	Signal(owner, done_mask);
}

bool diskthread_start(void)
{
	if (disk_port)
		return true;
	done_sig = AllocSignal(-1);
	if (done_sig < 0)
		return false;
	done_mask = 1UL << done_sig;
	owner = FindTask(NULL);
	proc_ready = proc_ended = 0;
	posted = completed = 0;
	SetSignal(0, done_mask);
	if (CreateNewProcTags(
		NP_Entry, (ULONG)disk_func,
		NP_Name, (ULONG)"Amitosh disk",
		NP_Priority, 0,
		NP_StackSize, 16384,
		TAG_END
	))
		while (!proc_ready)
			Wait(done_mask);
	if (disk_port == NULL) {
		FreeSignal(done_sig);
		done_sig = -1;
		owner = NULL;
		return false;
	}
	return true;
}

bool diskthread_active(void)
{
	return disk_port != NULL && FindTask(NULL) == owner;
}

void diskthread_drain(void)
{
	if (!diskthread_active())
		return;
	while (completed != posted)
		Wait(done_mask);
	Signal(owner, done_mask);		// see above
	BARRIER();
}

static void post(struct disk_request *r)
{
	r->msg.mn_Node.ln_Type = NT_MESSAGE;
	r->msg.mn_Length = sizeof(*r);
	r->msg.mn_ReplyPort = NULL;		// answered with done_mask, never replied
	r->done = 0;
	BARRIER();
	PutMsg(disk_port, &r->msg);
}

size_t diskthread_run(diskthread_func func, void *handle, void *buffer, unsigned long long offset, size_t length)
{
	struct disk_request r;
	memset(&r, 0, sizeof(r));
	r.func = func;
	r.handle = handle;
	r.buffer = buffer;
	r.offset = offset;
	r.length = length;
	if (owner->tc_Node.ln_Type == NT_PROCESS)
		r.window_ptr = ((struct Process *)owner)->pr_WindowPtr;
	posted++;
	post(&r);
	while (!r.done)
		Wait(done_mask);
	Signal(owner, done_mask);		// see above
	BARRIER();
	return r.result;
}

void diskthread_stop(void)
{
	if (!diskthread_active())
		return;
	diskthread_drain();
	static struct disk_request quit;
	quit.func = NULL;
	post(&quit);
	while (!proc_ended)
		Wait(done_mask);
	SetSignal(0, done_mask);
	FreeSignal(done_sig);
	done_sig = -1;
	owner = NULL;
}
