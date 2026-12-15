/*
 *  timer_amiga.cpp - Time Manager emulation, AmigaOS specific stuff
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include <exec/types.h>
#include <exec/interrupts.h>
#include <devices/timer.h>
#include <string.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/timer.h>
#include <proto/intuition.h>
#include <proto/dos.h>
#include <inline/timer.h>
#include <inline/intuition.h>

#include "sysdeps.h"
#include "timer.h"
#include "agent.h"
#include "main.h"
#include "prefs.h"
#include "timerlogic.h"

#define DEBUG 0
#include "debug.h"


/*
 *  Pref exacttimer: time is the E clock (monotonic: setting the Amiga's clock
 *  does not move it), and a software interrupt raises INTFLAG_TIMER when the
 *  next task is due.
 *
 *  All requests are sent by the software interrupt and none is ever aborted:
 *  none runs longer than EXACT_MAX_US, so they all come back by themselves.
 */

#define EXACT_REQS 4

extern void TriggerInterrupt(void);		// main_amiga.cpp

static int exact_on = 0;
static ULONG eclock_freq = 0;
volatile uint32 tm_exact_fires = 0;

static struct exact_timer {
	struct Interrupt irq;
	struct MsgPort port;
	struct timerequest io[EXACT_REQS];
	uint64 due[EXACT_REQS];		// E clock when each request comes back
	volatile int sent[EXACT_REQS];
	uint64 target;				// next task, E clock
	volatile int wanted, running;
	int open;
} xt;

static uint64 eclock_now(void)
{
	struct EClockVal ev;
	ReadEClock(&ev);
	return ((uint64)ev.ev_hi << 32) | ev.ev_lo;
}

// Software interrupt: only interrupt-safe calls
static void exact_handler(register exact_timer *t __asm("a1"))
{
	struct Message *m;
	bool came_back = false;
	while ((m = GetMsg(&t->port)) != NULL) {
		for (int i = 0; i < EXACT_REQS; i++)
			if (m == &t->io[i].tr_node.io_Message) {
				t->sent[i] = 0;
				came_back = true;
			}
	}
	if (!t->running || !t->wanted)
		return;

	const uint64 now = eclock_now();
	if (came_back && now >= t->target) {
		t->wanted = 0;
		tm_exact_fires++;
		SetInterruptFlag(INTFLAG_TIMER);
		TriggerInterrupt();
		return;
	}

	const uint32 us = timerlogic_delay_us(now, t->target, eclock_freq);
	const uint64 due = now + (uint64)us * eclock_freq / 1000000;
	int free_req = -1;
	for (int i = 0; i < EXACT_REQS; i++) {
		if (!t->sent[i])
			free_req = i;
		else if (t->due[i] <= due)
			return;				// one comes back early enough
	}
	if (free_req < 0)
		return;					// the 60 Hz interrupt is the fallback
	struct timerequest *io = &t->io[free_req];
	t->due[free_req] = due;
	t->sent[free_req] = 1;
	io->tr_node.io_Command = TR_ADDREQUEST;
	io->tr_time.tv_secs = 0;
	io->tr_time.tv_micro = us;
	SendIO((struct IORequest *)io);
}

void TimerHostStart(void)
{
	if (exact_on || !PrefsFindBool("exacttimer"))
		return;
	struct EClockVal ev;
	eclock_freq = ReadEClock(&ev);
	if (!eclock_freq)
		return;
	memset(&xt, 0, sizeof(xt));
	xt.irq.is_Node.ln_Type = NT_INTERRUPT;
	xt.irq.is_Node.ln_Name = (char *)"Amitosh Time Manager";
	xt.irq.is_Data = &xt;
	xt.irq.is_Code = (void (*)())exact_handler;
	xt.port.mp_Node.ln_Type = NT_MSGPORT;
	xt.port.mp_Flags = PA_SOFTINT;
	xt.port.mp_SigTask = (struct Task *)&xt.irq;
	struct List *l = &xt.port.mp_MsgList;		// NewList()
	l->lh_Head = (struct Node *)&l->lh_Tail;
	l->lh_Tail = NULL;
	l->lh_TailPred = (struct Node *)&l->lh_Head;
	xt.io[0].tr_node.io_Message.mn_ReplyPort = &xt.port;
	xt.io[0].tr_node.io_Message.mn_Length = sizeof(struct timerequest);
	if (OpenDevice((UBYTE *)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)&xt.io[0], 0))
		return;
	for (int i = 1; i < EXACT_REQS; i++)
		xt.io[i] = xt.io[0];
	xt.open = 1;
	xt.running = 1;
	exact_on = 1;
}

void TimerHostStop(void)
{
	if (!xt.open)
		return;
	xt.running = 0;			// the time base stays: exact_on is not cleared
	for (int i = 0; i < EXACT_REQS; i++)
		while (xt.sent[i])
			Delay(1);
	CloseDevice((struct IORequest *)&xt.io[0]);
	xt.open = 0;
}

int TimerHostExact(void)
{
	return exact_on;
}

void TimerHostWakeup(const tm_time_t *when)
{
	if (!xt.running)
		return;
	Disable();
	if (when) {
		xt.target = timerlogic_to_eclock(when->tv_secs, when->tv_micro, eclock_freq);
		xt.wanted = 1;
	} else
		xt.wanted = 0;
	Enable();
	if (when)
		Cause(&xt.irq);
}

static void host_time(struct timeval *tv)
{
	if (exact_on) {
		unsigned int secs, micro;
		timerlogic_from_eclock(eclock_now(), eclock_freq, &secs, &micro);
		tv->tv_secs = secs;
		tv->tv_micro = micro;
	} else
		GetSysTime(tv);
}


/*
 *  Return microseconds since boot (64 bit)
 */

void Microseconds(uint32 &hi, uint32 &lo)
{
	D(bug("Microseconds\n"));
	struct timeval tv;
	host_time(&tv);
	uint64 tl = (uint64)tv.tv_secs * 1000000 + tv.tv_micro;
	hi = tl >> 32;
	lo = tl;
}


/*
 *  Return local date/time in Mac format (seconds since 1.1.1904)
 */

uint32 TimerDateTime(void)
{
	ULONG secs, mics;
	CurrentTime(&secs, &mics);
	return secs + 0x8b31ef80;
}


/*
 *  Get current time
 */

void timer_current_time(tm_time_t &t)
{
	host_time(&t);
}


/*
 *  Add times
 */

void timer_add_time(tm_time_t &res, tm_time_t a, tm_time_t b)
{
	res = a;
	AddTime(&res, &b);
}


/*
 *  Subtract times
 */

void timer_sub_time(tm_time_t &res, tm_time_t a, tm_time_t b)
{
	res = a;
	SubTime(&res, &b);
}


/*
 *  Compare times (<0: a < b, =0: a = b, >0: a > b)
 */

int timer_cmp_time(tm_time_t a, tm_time_t b)
{
	return CmpTime(&b, &a);
}


/*
 *  Convert Mac time value (>0: microseconds, <0: microseconds) to tm_time_t
 */

void timer_mac2host_time(tm_time_t &res, int32 mactime)
{
	if (mactime > 0) {
		res.tv_secs = mactime / 1000;			// Time in milliseconds
		res.tv_micro = (mactime % 1000) * 1000;
	} else {
		res.tv_secs = -mactime / 1000000;		// Time in negative microseconds
		res.tv_micro = -mactime % 1000000;
	}
}


/*
 *  Convert positive tm_time_t to Mac time value (>0: microseconds, <0: microseconds)
 *  A negative input value for hosttime results in a zero return value
 *  As long as the microseconds value fits in 32 bit, it must not be converted to milliseconds!
 */

int32 timer_host2mac_time(tm_time_t hosttime)
{
	if (hosttime.tv_secs < 0)
		return 0;
	else {
		uint64 t = (uint64)hosttime.tv_secs * 1000000 + hosttime.tv_micro;
		if (t > 0x7fffffff)
			return t / 1000;	// Time in milliseconds
		else
			return -t;			// Time in negative microseconds
	}
}


/*
 *  Suspend emulator thread, virtual CPU in idle mode
 */

extern ULONG IdleSigMask;				// main_amiga.cpp: set by every TriggerInterrupt()

#ifdef AMITOSH_VIDLOG
extern "C" void vlog(const char *, ...);
#endif
volatile ULONG idle_waiting = 0;			// 1 while the emulation task sleeps in idle_wait (heartbeat log)
volatile ULONG idle_sleeps = 0;				// how often it went to sleep
bool IdleSleepPref = true;					// pref idlesleep (the patch is in either way)
void idle_wait(void)
{
	agent_idle_calls++;
#ifdef AMITOSH_VIDLOG
	{ static int n = 0; if ((n++ & 1023) == 0) vlog("idle_wait call %ld\n", (long)n); }
#endif
	// The Mac has nothing to do: give the CPU back until the next interrupt
	// (the 60 Hz tick at the latest, or network/audio/serial activity)
	// (Ctrl-C and the IRQ signal are exception signals: they interrupt this Wait
	// by running the exception handler, so a quit request cannot be slept through)
	if (IdleSigMask) {
		idle_sleeps++;
		idle_waiting = 1;
		Wait(IdleSigMask);
		idle_waiting = 0;
	}
}


/*
 *  Resume execution of emulator thread, events just arrived
 */

void idle_resume(void)
{
}
