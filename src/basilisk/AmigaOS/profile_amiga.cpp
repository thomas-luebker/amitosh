/*
 *  profile_amiga.cpp - sampling profiler (pref profile)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  A timer.device request on a PA_SOFTINT port fires about 197 times a second
 *  (with random jitter, so it cannot run in step with the 60 Hz tick or the
 *  vertical blank). The software interrupt reads, without changing anything:
 *
 *  - ExecBase->ThisTask. While exec has no task to run, ThisTask still points
 *    to the last one, whose tc_State is then not TS_RUN: counted as idle.
 *  - for the running emulation task, the exception frame at the top of the
 *    supervisor stack (base measured with Supervisor()). It is believed only if it is a four word
 *    frame that came from user mode; its vector says whether an interrupt
 *    took the task from user code (then the PC is where it was) or the task
 *    is inside one of its own traps. No MMU, no exec internals.
 *
 *  A software interrupt runs after the hardware interrupts, so their time is
 *  charged to the task they interrupted, and time under Disable() shows at the
 *  Enable(). Not instrumented: supervisor mode (pref supervisor).
 */

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/tasks.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <inline/timer.h>

#include <string.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "emul_op.h"
#include "curop.h"
#include "profilelogic.h"
#include "profile_amiga.h"

#define PROF_MICROS 5076		// 197 Hz
#define PROF_JITTER 1023		// +- 512 us
#define PROF_HOT_SHIFT 6		// hot spots in 64 byte steps

extern "C" void hlog(const char *, ...);
extern "C" int hlog_enabled(void);
extern "C" ULONG ReadSSPBase(void);
extern uint16 EmulatedSR;				// main_amiga.cpp
extern uint16 NestIrqPref(void);
extern struct Task *MainTask;

extern "C" {
	UWORD ProfOn = 0;
	volatile ULONG prof_op = 0;
}

// cur: written by interrupts and tasks (under Disable); the others belong to
// the presenter process
static struct pl_stats cur, snap, acc;
static struct pl_irq irqst;
static unsigned int limits[PL_BUCKETS - 1];
static ULONG efreq = 709379, pair_clocks = 1400;
static ULONG win_start = 0, last_disp = 0, last_idle = 0;

static struct prof_soft {
	struct Interrupt irq;
	struct MsgPort port;
	struct timerequest io;
	ULONG rnd;
	int open;
	volatile int running, done;
} ps;

// base of the supervisor stack, measured (not assumed to be SysStkUpper)
static volatile ULONG ssp_base = 0;

// address ranges of our own program's hunks
#define MAX_SEGS 16
static ULONG seg_lo[MAX_SEGS], seg_hi[MAX_SEGS];
static int nsegs = 0;

static void find_own_code(void)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	BPTR seg = 0;
	struct CommandLineInterface *cli = (struct CommandLineInterface *)BADDR(me->pr_CLI);
	if (cli)
		seg = cli->cli_Module;
	else if (me->pr_SegList) {
		BPTR *list = (BPTR *)BADDR(me->pr_SegList);
		seg = list[3];
	}
	for (nsegs = 0; seg && nsegs < MAX_SEGS; nsegs++) {
		ULONG *p = (ULONG *)BADDR(seg);		// p[-1] = bytes allocated, p[0] = next
		seg_lo[nsegs] = (ULONG)(p + 1);
		seg_hi[nsegs] = (ULONG)p - 4 + p[-1];
		seg = (BPTR)p[0];
	}
}

static int classify_pc(ULONG pc)
{
	if (pc >= ROMBaseMac && pc < ROMBaseMac + ROMSize)
		return PW_ROM;
	if (pc >= RAMBaseMac && pc < RAMBaseMac + RAMSize)
		return PW_RAM;
	if (pc >= 0x00f80000 && pc < 0x01000000)
		return PW_KICK;
	for (int i = 0; i < nsegs; i++)
		if (pc >= seg_lo[i] && pc < seg_hi[i])
			return PW_AMITOSH;
	return PW_OTHER;
}

static void sample(void)
{
	struct Task *t = SysBase->ThisTask;
	cur.samples++;

	const int state = MainTask->tc_State;
	if (state == TS_READY) {
		cur.ready++;
		if (in_emulop)
			cur.ready_inop++;
	} else if (state == TS_WAIT) {
		cur.wait++;
		if (cur_op)
			cur.wait_marked++;
		else if (in_emulop)
			cur.wait_inop++;
	} else
		cur.run++;

	if (!t || t->tc_State != TS_RUN) {
		cur.idle++;
		return;
	}

	const char *cmd = NULL;
	int cmdlen = 0;
	if (t->tc_Node.ln_Type == NT_PROCESS && ((struct Process *)t)->pr_CLI) {
		struct CommandLineInterface *cli = (struct CommandLineInterface *)BADDR(((struct Process *)t)->pr_CLI);
		const UBYTE *b = (const UBYTE *)BADDR(cli->cli_CommandName);
		if (b) {
			cmdlen = b[0];
			cmd = (const char *)b + 1;
		}
	}
	pl_count_task(cur.tasks, &cur.tasks_lost, t, t->tc_Node.ln_Pri, t->tc_Node.ln_Name, cmd, cmdlen, 1);

	if (t != MainTask)
		return;

	const UBYTE *top = (const UBYTE *)ssp_base;
	const UWORD sr = *(const UWORD *)(top - 8);
	const ULONG pc = *(const ULONG *)(top - 6);
	const UWORD fmt = *(const UWORD *)(top - 2);
	int where = pl_frame(sr, fmt);
	if (where == PW_OTHER) {
		where = classify_pc(pc);
		if (where == PW_ROM || where == PW_RAM || where == PW_AMITOSH || where == PW_KICK || where == PW_OTHER)
			pl_count_hot(cur.hot, pc & ~((1UL << PROF_HOT_SHIFT) - 1), 1);
	}
	cur.where[where]++;

	if (in_emulop) {
		if (where == PW_ROM || where == PW_RAM)
			cur.inop_mac++;
		else
			cur.inop_host++;
		const ULONG op = prof_op & 0xff;
		cur.ops[op < PL_OPS ? op : PL_OPS - 1]++;
	} else {
		const int level = (EmulatedSR >> 8) & 7;
		if (level == 0)
			cur.sr0++;
		else if (level == 1)
			cur.sr1++;
		else
			cur.srhi++;
	}
	if (irqst.in_handler > 0)
		cur.inirq++;
}

static void send_request(ULONG micros)
{
	ps.io.tr_node.io_Command = TR_ADDREQUEST;
	ps.io.tr_time.tv_secs = 0;
	ps.io.tr_time.tv_micro = micros;
	SendIO((struct IORequest *)&ps.io);
}

// Software interrupt: only interrupt-safe calls (GetMsg, ReadEClock, SendIO to
// timer.device)
static void prof_handler(register struct prof_soft *st __asm("a1"))
{
	GetMsg(&st->port);
	if (!st->running) {
		st->done = 1;
		return;
	}
	struct EClockVal a, b;
	ReadEClock(&a);
	sample();
	st->rnd = st->rnd * 1103515245UL + 12345;
	send_request(PROF_MICROS - (PROF_JITTER + 1) / 2 + ((st->rnd >> 16) & PROF_JITTER));
	ReadEClock(&b);
	cur.cost += b.ev_lo - a.ev_lo;
}

/*
 *  Calibration: the same two native loops, timed with interrupts off in three
 *  places. Tells "the task gets little CPU" (the profile shows that) from "code
 *  runs slowly" (the times here), and whether the memory or the moment matters.
 */

extern "C" void CalibStart(void), CalibMem(void), CalibEnd(void);
extern "C" ULONG ReadCACR(void);


#define CAL_REPS 20000
#define CAL_PLACES 3
#define CAL_LOOPS 2
#define CAL_DATA 2048			// offset of the loops' data in the copies

static const char *const cal_place[CAL_PLACES] = { "program", "allocated", "Mac block" };
static UBYTE *cal_code[CAL_PLACES];
static UBYTE *cal_alloc = NULL;
static ULONG cal_own_data[256];
static ULONG cal_efreq = 0;
// timings while the Mac runs (E clocks), since the last report
static ULONG cal_min[CAL_PLACES][CAL_LOOPS], cal_last[CAL_PLACES][CAL_LOOPS], cal_runs = 0, cal_next = 0;

static ULONG cal_time(int place, int loop)
{
	void *const code = cal_code[place] + (loop ? (UBYTE *)CalibMem - (UBYTE *)CalibStart : 0);
	void *const data = place ? (void *)(cal_code[place] + CAL_DATA) : (void *)cal_own_data;
	struct EClockVal a, b;
	Disable();
	ReadEClock(&a);
	{
		// only here: library calls would clobber these registers
		register ULONG d0 __asm("d0") = CAL_REPS;
		register void *a0 __asm("a0") = data;
		register void *a1 __asm("a1") = code;
		__asm volatile ("jsr (%2)" : "+d" (d0), "+a" (a0), "+a" (a1) : : "d1", "cc", "memory");
	}
	ReadEClock(&b);
	Enable();
	return b.ev_lo - a.ev_lo;
}

// tenths of a nanosecond per repetition
static ULONG cal_ns10(ULONG clocks)
{
	return (ULONG)((unsigned long long)clocks * 10000000000ULL / cal_efreq / CAL_REPS);
}

static int profile_wanted(void)
{
	return PrefsFindBool("profile") && hlog_enabled();
}

void CalibInit(void *mac_spot)
{
	if (!profile_wanted())
		return;
	struct EClockVal ev;
	cal_efreq = ReadEClock(&ev);
	const ULONG len = (UBYTE *)CalibEnd - (UBYTE *)CalibStart;
	cal_alloc = (UBYTE *)AllocVec(CALIB_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
	cal_code[0] = (UBYTE *)CalibStart;
	cal_code[1] = cal_alloc ? cal_alloc : (UBYTE *)CalibStart;
	cal_code[2] = (UBYTE *)mac_spot;
	for (int p = 1; p < CAL_PLACES; p++)
		if (cal_code[p] != (UBYTE *)CalibStart) {
			memcpy(cal_code[p], (void *)CalibStart, len);
			memset(cal_code[p] + CAL_DATA, 0, 1024);
			CacheClearE(cal_code[p], len, CACRF_ClearI | CACRF_ClearD);
		}
	cal_next = ev.ev_lo + 3 * cal_efreq;
	memset(cal_min, 0, sizeof(cal_min));
	cal_runs = 0;

	// memory list, and where things ended up
	struct { char name[24]; UWORD attr; BYTE pri; ULONG lower, upper, free; } mh[8];
	int n = 0;
	Forbid();
	for (struct MemHeader *m = (struct MemHeader *)SysBase->MemList.lh_Head; m->mh_Node.ln_Succ && n < 8;
		 m = (struct MemHeader *)m->mh_Node.ln_Succ, n++) {
		const char *s = m->mh_Node.ln_Name ? m->mh_Node.ln_Name : "";
		int k = 0;
		for (; s[k] && k < 23; k++)
			mh[n].name[k] = s[k];
		mh[n].name[k] = 0;
		mh[n].attr = m->mh_Attributes;
		mh[n].pri = m->mh_Node.ln_Pri;
		mh[n].lower = (ULONG)m->mh_Lower;
		mh[n].upper = (ULONG)m->mh_Upper;
		mh[n].free = m->mh_Free;
	}
	Permit();
	for (int i = 0; i < n; i++)
		hlog("CPU memory %ld: %08lx-%08lx attr %04lx pri %ld free %lu KB \"%s\"", (long)i, mh[i].lower, mh[i].upper,
			(ULONG)mh[i].attr, (long)mh[i].pri, mh[i].free / 1024, mh[i].name);
	ULONG here;
	hlog("CPU TypeOfMem: Mac RAM %08lx=%04lx, ROM %08lx=%04lx, program %08lx=%04lx, allocated %08lx=%04lx, "
		"Amiga stack %08lx=%04lx, supervisor stack %04lx, ExecBase %08lx=%04lx",
		(ULONG)RAMBaseMac, TypeOfMem((APTR)RAMBaseMac), (ULONG)ROMBaseMac, TypeOfMem((APTR)ROMBaseMac),
		(ULONG)cal_code[0], TypeOfMem(cal_code[0]), (ULONG)cal_code[1], TypeOfMem(cal_code[1]),
		(ULONG)&here, TypeOfMem(&here), TypeOfMem(SysBase->SysStkLower), (ULONG)SysBase, TypeOfMem(SysBase));
}

void CalibPhase(const char *phase)
{
	if (!cal_efreq)
		return;
	hlog("CPU %s: AttnFlags %04lx, CacheControl %08lx, CACR %08lx, task priority %ld, supervisor stack %ld bytes in use", phase,
		(ULONG)SysBase->AttnFlags, CacheControl(0, 0), ReadCACR(), (long)FindTask(NULL)->tc_Node.ln_Pri,
		(long)((ULONG)SysBase->SysStkUpper - ReadSSPBase()));
	for (int loop = 0; loop < CAL_LOOPS; loop++) {
		ULONG first[CAL_PLACES], best[CAL_PLACES];
		for (int p = 0; p < CAL_PLACES; p++) {
			if (p)		// forget translated or cached code: "first" includes that cost
				CacheClearE(cal_code[p], CAL_DATA, CACRF_ClearI | CACRF_ClearD);
			first[p] = cal_time(p, loop);
			best[p] = cal_time(p, loop);
			const ULONG t = cal_time(p, loop);
			if (t < best[p])
				best[p] = t;
		}
		hlog("CPU %s %s loop, ns per repetition first/best: %s %lu.%lu/%lu.%lu, %s %lu.%lu/%lu.%lu, %s %lu.%lu/%lu.%lu",
			phase, loop ? "call+memory" : "alu",
			cal_place[0], cal_ns10(first[0]) / 10, cal_ns10(first[0]) % 10, cal_ns10(best[0]) / 10, cal_ns10(best[0]) % 10,
			cal_place[1], cal_ns10(first[1]) / 10, cal_ns10(first[1]) % 10, cal_ns10(best[1]) / 10, cal_ns10(best[1]) % 10,
			cal_place[2], cal_ns10(first[2]) / 10, cal_ns10(first[2]) % 10, cal_ns10(best[2]) / 10, cal_ns10(best[2]) % 10);
	}
}

// every 15 seconds while the Mac runs
void CalibRunning(void)
{
	if (!cal_efreq || !ProfOn)
		return;
	struct EClockVal ev;
	ReadEClock(&ev);
	if ((LONG)(ev.ev_lo - cal_next) < 0)
		return;
	cal_next = ev.ev_lo + 15 * cal_efreq;
	for (int p = 0; p < CAL_PLACES; p++)
		for (int loop = 0; loop < CAL_LOOPS; loop++) {
			const ULONG t = cal_time(p, loop);
			cal_last[p][loop] = t;
			if (!cal_min[p][loop] || t < cal_min[p][loop])
				cal_min[p][loop] = t;
		}
	cal_runs++;
}

void CalibExit(void)
{
	if (cal_alloc)
		FreeVec(cal_alloc);
	cal_alloc = NULL;
	cal_efreq = 0;
}

static void cal_report(void)
{
	ssp_base = ReadSSPBase();
	hlog("PROF cpu: CacheControl %08lx, CACR %08lx, supervisor stack %ld bytes in use", CacheControl(0, 0), ReadCACR(),
		(long)((ULONG)SysBase->SysStkUpper - ssp_base));
	if (!cal_runs)
		return;
	for (int loop = 0; loop < CAL_LOOPS; loop++) {
		ULONG v[CAL_PLACES][2];
		for (int p = 0; p < CAL_PLACES; p++) {
			v[p][0] = cal_ns10(cal_last[p][loop]);
			v[p][1] = cal_ns10(cal_min[p][loop]);
		}
		hlog("PROF calib %s, Mac running, ns per repetition last/best: %s %lu.%lu/%lu.%lu, %s %lu.%lu/%lu.%lu, %s %lu.%lu/%lu.%lu (%lu runs)",
			loop ? "call+memory" : "alu",
			cal_place[0], v[0][0] / 10, v[0][0] % 10, v[0][1] / 10, v[0][1] % 10,
			cal_place[1], v[1][0] / 10, v[1][0] % 10, v[1][1] / 10, v[1][1] % 10,
			cal_place[2], v[2][0] / 10, v[2][0] % 10, v[2][1] / 10, v[2][1] % 10, cal_runs);
	}
}

void ProfileStart(void)
{
	if (!PrefsFindBool("profile") || !hlog_enabled())	// without the log there is nowhere to report
		return;
	memset(&ps, 0, sizeof(ps));
	ps.irq.is_Node.ln_Type = NT_INTERRUPT;
	ps.irq.is_Node.ln_Pri = 0;
	ps.irq.is_Node.ln_Name = (char *)"Amitosh profiler";
	ps.irq.is_Data = &ps;
	ps.irq.is_Code = (void (*)())prof_handler;
	ps.port.mp_Node.ln_Type = NT_MSGPORT;
	ps.port.mp_Flags = PA_SOFTINT;
	ps.port.mp_SigTask = (struct Task *)&ps.irq;
	struct List *l = &ps.port.mp_MsgList;		// NewList()
	l->lh_Head = (struct Node *)&l->lh_Tail;
	l->lh_Tail = NULL;
	l->lh_TailPred = (struct Node *)&l->lh_Head;
	ps.io.tr_node.io_Message.mn_ReplyPort = &ps.port;
	ps.io.tr_node.io_Message.mn_Length = sizeof(struct timerequest);
	if (OpenDevice((UBYTE *)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)&ps.io, 0)) {
		hlog("INIT profile: timer.device not opened, profiler off");
		return;
	}
	find_own_code();
	struct EClockVal ev;
	efreq = ReadEClock(&ev);
	pair_clocks = efreq / 500;			// 2 ms
	pl_limits(efreq, limits);
	ssp_base = ReadSSPBase();
	win_start = ev.ev_lo;
	last_disp = SysBase->DispCount;
	last_idle = SysBase->IdleCount;
	ps.rnd = ev.ev_lo;
	ps.open = 1;
	ps.running = 1;
	ProfOn = 1;
	send_request(PROF_MICROS);
	hlog("INIT profile: sampling at 197 Hz, E clock %ld Hz, supervisor stack top %08lx, %ld bytes already on it, own code %ld hunks from %08lx",
		(long)efreq, (ULONG)SysBase->SysStkUpper, (long)((ULONG)SysBase->SysStkUpper - ssp_base), (long)nsegs, seg_lo[0]);
}

void ProfileStop(void)
{
	ProfOn = 0;
	if (!ps.open)
		return;
	ps.running = 0;
	while (!ps.done)		// the request in flight comes back within one period
		Delay(1);
	CloseDevice((struct IORequest *)&ps.io);
	ps.open = 0;
}

ULONG prof_now(void)
{
	if (!ProfOn)
		return 0;
	struct EClockVal ev;
	ReadEClock(&ev);
	return ev.ev_lo;
}

void prof_trigger(void)
{
	Disable();
	pl_irq_signal(&irqst, &cur, prof_now(), MainTask->tc_State == TS_READY, in_emulop != 0, pair_clocks);
	Enable();
}

void prof_irq_enter(void)
{
	const int nest = NestIrqPref() != 0;
	Disable();
	pl_irq_enter(&irqst, &cur, limits, prof_now(), nest);
	Enable();
}

void prof_irq_masked(void)
{
	Disable();
	pl_irq_masked(&irqst, &cur, in_emulop != 0);
	Enable();
}

void prof_irq_deliver(void)
{
	Disable();
	pl_irq_deliver(&irqst, &cur, prof_now());
	Enable();
}

void prof_irq_return(void)
{
	Disable();
	pl_irq_return(&irqst, &cur, prof_now());
	Enable();
}

void prof_irq_run(int had60)
{
	if (!ProfOn)
		return;
	Disable();
	pl_irq_run(&irqst, &cur, limits, prof_now(), had60);
	Enable();
}

void prof_video_frame(ULONG total)
{
	static ULONG bands_before = 0;
	if (!ProfOn)
		return;
	Disable();
	cur.frames++;
	if (cur.bands != bands_before)
		cur.painted++;
	bands_before = cur.bands;
	cur.v_total += total;
	if (total > cur.v_max)
		cur.v_max = total;
	Enable();
}

void prof_video_band(ULONG copy, ULONG convert, ULONG blit)
{
	if (!ProfOn)
		return;
	Disable();
	cur.bands++;
	cur.v_copy += copy;
	cur.v_convert += convert;
	cur.v_blit += blit;
	Enable();
}

void prof_video_busy(ULONG busy)
{
	if (!ProfOn)
		return;
	Disable();
	cur.v_busy += busy;
	Enable();
}

void prof_video_sched(ULONG all, ULONG looked, ULONG deferred, int busy, ULONG cursor)
{
	if (!ProfOn)
		return;
	Disable();
	cur.vs_all += all;
	cur.vs_looked += looked;
	cur.vs_deferred += deferred;
	if (busy)
		cur.vs_busy++;
	cur.vs_cursor += cursor;
	Enable();
}

void prof_disk(int writing, ULONG bytes, ULONG start)
{
	if (!ProfOn)
		return;
	const ULONG t = prof_now() - start;
	Disable();
	if (writing)
		cur.writes++;
	else
		cur.reads++;
	cur.d_kb += (bytes + 512) / 1024;
	cur.d_total += t;
	if (t > cur.d_max)
		cur.d_max = t;
	Enable();
}


/*
 *  Report. hlog formats with RawDoFmt: %ld / %lu / %s only. A line stays under
 *  its 400 byte buffer.
 */

static ULONG ms(ULONG clocks)
{
	return (ULONG)((unsigned long long)clocks * 1000 / efreq);
}

static ULONG us(ULONG clocks)
{
	return (ULONG)((unsigned long long)clocks * 1000000 / efreq);
}

// append "text" formatted with RawDoFmt
static const UWORD put_chars[] = { 0x16c0, 0x4e75 };	// move.b d0,(a3)+ ; rts

static void add(char *line, const char *fmt, ...)
{
	char part[96];
	va_list args;
	va_start(args, fmt);
	RawDoFmt((CONST_STRPTR)fmt, (APTR)args, (void (*)())put_chars, part);
	va_end(args);
	if (strlen(line) + strlen(part) < 340)
		strcat(line, part);
}

// " label 12.3%"
static void pct(char *line, const char *label, ULONG part, ULONG total)
{
	const ULONG p = pl_permille(part, total);
	add(line, " %s %lu.%lu%%", label, p / 10, p % 10);
}

static const char *op_name(ULONG op)
{
	switch (op) {
		case M68K_EMUL_OP_IRQ: return "IRQ";
		case M68K_EMUL_OP_SONY_OPEN: case M68K_EMUL_OP_SONY_PRIME: case M68K_EMUL_OP_SONY_CONTROL:
		case M68K_EMUL_OP_SONY_STATUS: return "sony";
		case M68K_EMUL_OP_DISK_OPEN: case M68K_EMUL_OP_DISK_PRIME: case M68K_EMUL_OP_DISK_CONTROL:
		case M68K_EMUL_OP_DISK_STATUS: return "disk";
		case M68K_EMUL_OP_CDROM_OPEN: case M68K_EMUL_OP_CDROM_PRIME: case M68K_EMUL_OP_CDROM_CONTROL:
		case M68K_EMUL_OP_CDROM_STATUS: return "cdrom";
		case M68K_EMUL_OP_VIDEO_OPEN: case M68K_EMUL_OP_VIDEO_CONTROL: case M68K_EMUL_OP_VIDEO_STATUS: return "video";
		case M68K_EMUL_OP_SCSI_DISPATCH: return "scsi";
		case M68K_EMUL_OP_EXTFS_COMM: case M68K_EMUL_OP_EXTFS_HFS: return "extfs";
		case M68K_EMUL_OP_ADBOP: return "adb";
		case M68K_EMUL_OP_BLOCK_MOVE: return "blockmove";
		default: return "";
	}
}

static void print_lat(const char *what, const struct pl_stats *s, int w)
{
	const unsigned int *h = s->hist[w];
	hlog("PROF lat %s [<.1 <.5 <1 <2 <5 <10 <20 <50 >=50 ms]: %lu %lu %lu %lu %lu %lu %lu %lu %lu, max %lu us", what,
		(ULONG)h[0], (ULONG)h[1], (ULONG)h[2], (ULONG)h[3], (ULONG)h[4], (ULONG)h[5], (ULONG)h[6], (ULONG)h[7], (ULONG)h[8],
		us(s->latmax[w]));
}

static void report(const struct pl_stats *s, const char *window)
{
	char line[400];
	unsigned char done[PL_OPS];
	const ULONG n = s->samples, wall = s->eclocks;
	const ULONG len = ms(wall);
	if (!n || len < 1000)		// the first heartbeat comes at once
		return;

	line[0] = 0;
	pct(line, "idle", s->idle, n);
	pct(line, "profiler cost", s->cost, wall);
	hlog("PROF %s %lu.%lu s, %lu samples (%lu/s);%s; dispatches %lu/s, exec idle entries %lu/s", window,
		len / 1000, (len % 1000) / 100, n, (ULONG)((unsigned long long)n * 1000 / len), line,
		(ULONG)((unsigned long long)s->disp * 1000 / len), (ULONG)((unsigned long long)s->idlecnt * 1000 / len));

	// top 8 tasks, as share of all samples
	memset(done, 0, sizeof(done));
	line[0] = 0;
	for (int k = 0; k < 8; k++) {
		const int i = pl_next_max(&s->tasks[0].n, sizeof(s->tasks[0]) / sizeof(unsigned int), PL_TASKS, done);
		if (i < 0)
			break;
		const ULONG p = pl_permille(s->tasks[i].n, n);
		add(line, " | %s%s (%ld) %lu.%lu%%", s->tasks[i].task == MainTask ? "*" : "", s->tasks[i].name,
			(long)s->tasks[i].pri, p / 10, p % 10);
		if (k == 3) {
			hlog("PROF tasks 1-4:%s", line);
			line[0] = 0;
		}
	}
	if (line[0])
		hlog("PROF tasks 5-8:%s", line);

	line[0] = 0;
	pct(line, "running", s->run, n);
	pct(line, "ready (waits for the CPU)", s->ready, n);
	pct(line, "of that in EmulOp", s->ready_inop, n);
	pct(line, "waiting", s->wait, n);
	pct(line, "of that disk/device call", s->wait_marked, n);
	pct(line, "other EmulOp", s->wait_inop, n);
	hlog("PROF emul task, of all time:%s", line);

	ULONG m = 0;
	for (int i = 0; i < PW_COUNT; i++)
		m += s->where[i];
	line[0] = 0;
	pct(line, "ROM", s->where[PW_ROM], m);
	pct(line, "RAM", s->where[PW_RAM], m);
	pct(line, "Amitosh", s->where[PW_AMITOSH], m);
	pct(line, "Kickstart", s->where[PW_KICK], m);
	pct(line, "other code", s->where[PW_OTHER], m);
	pct(line, "trap priv", s->where[PW_TRAP_PRIV], m);
	pct(line, "A-line", s->where[PW_TRAP_ALINE], m);
	pct(line, "illegal", s->where[PW_TRAP_ILL], m);
	pct(line, "other trap", s->where[PW_TRAP_OTHER], m);
	pct(line, "unknown", s->where[PW_UNKNOWN], m);
	hlog("PROF mac where (%lu running samples):%s", m, line);
	line[0] = 0;
	pct(line, "EmulOp host", s->inop_host, m);
	pct(line, "EmulOp running Mac code", s->inop_mac, m);
	pct(line, "SR level 0", s->sr0, m);
	pct(line, "level 1", s->sr1, m);
	pct(line, "level 2-7", s->srhi, m);
	pct(line, "in Mac interrupt", s->inirq, m);
	hlog("PROF mac state:%s", line);

	memset(done, 0, sizeof(done));
	line[0] = 0;
	for (int k = 0; k < 6; k++) {
		const int i = pl_next_max(s->ops, 1, PL_OPS, done);
		if (i < 0)
			break;
		const ULONG p = pl_permille(s->ops[i], m);
		add(line, " | %04lx %s %lu.%lu%%", (ULONG)(0x7100 + i), op_name(0x7100 + i), p / 10, p % 10);
	}
	if (line[0])
		hlog("PROF emulops (of running samples):%s", line);

	memset(done, 0, sizeof(done));
	line[0] = 0;
	for (int k = 0; k < 8; k++) {
		const int i = pl_next_max(&s->hot[0].n, 2, PL_HOT, done);
		if (i < 0)
			break;
		const ULONG a = s->hot[i].addr, p = pl_permille(s->hot[i].n, m);
		if (a >= ROMBaseMac && a < ROMBaseMac + ROMSize)
			add(line, " rom+%lx %lu.%lu%%", a - (ULONG)ROMBaseMac, p / 10, p % 10);
		else if (a >= RAMBaseMac && a < RAMBaseMac + RAMSize)
			add(line, " ram+%lx %lu.%lu%%", a - (ULONG)RAMBaseMac, p / 10, p % 10);
		else
			add(line, " %08lx %lu.%lu%%", a, p / 10, p % 10);
	}
	if (line[0])
		hlog("PROF hot:%s", line);

	hlog("PROF irq: signals %lu (%lu while a Mac handler ran), handler entries %lu, masked %lu in EmulOp + %lu by Mac SR, "
		"delivered %lu, EMUL_OP_IRQ %lu (%lu with 60Hz)",
		(ULONG)s->signals, (ULONG)s->in_handler_sigs, (ULONG)s->enters, (ULONG)s->masked_op, (ULONG)s->masked_sr,
		(ULONG)s->delivered, (ULONG)s->runs, (ULONG)s->runs60);
	line[0] = 0;
	pct(line, "of wall time", s->handler_total, wall);
	hlog("PROF irq lost: task not scheduled %lu, signal not taken %lu, masked in EmulOp %lu, masked by Mac SR %lu, "
		"Mac handler still running %lu; handler avg %lu us, max %lu us,%s",
		(ULONG)s->lost[PR_NOT_SCHEDULED], (ULONG)s->lost[PR_NOT_TAKEN], (ULONG)s->lost[PR_MASK_EMULOP],
		(ULONG)s->lost[PR_MASK_SR], (ULONG)s->lost[PR_IN_HANDLER],
		s->handler_n ? us(s->handler_total / s->handler_n) : 0, us(s->handler_max), line);
	print_lat("signal>handler", s, PL_SIG_ENTER);
	print_lat("handler>EmulOp", s, PL_ENTER_RUN);
	print_lat("signal>EmulOp", s, PL_SIG_RUN);

	const ULONG rest = s->v_copy + s->v_convert + s->v_blit;
	line[0] = 0;
	pct(line, "frames", s->v_total, wall);
	pct(line, "whole presenter process", s->v_busy, wall);
	hlog("PROF video: %lu frames (%lu painted, %lu bands), ms: compare %lu, copy %lu, convert %lu, blit %lu, "
		"max frame %lu us; of wall time:%s",
		(ULONG)s->frames, (ULONG)s->painted, (ULONG)s->bands, ms(s->v_total > rest ? s->v_total - rest : 0),
		ms(s->v_copy), ms(s->v_convert), ms(s->v_blit), us(s->v_max), line);

	// The presenter's cost in one line: what a tick costs, its share of the CPU,
	// and how much of the frame it looked at (the rest was not due or over budget)
	if (s->frames) {
		const ULONG per = (ULONG)((unsigned long long)us(s->v_busy) / s->frames);
		const ULONG cpu = pl_permille(s->v_busy, wall);
		const ULONG seen = s->vs_all ? pl_permille(s->vs_looked, s->vs_all) : 1000;
		const ULONG busy = pl_permille(s->vs_busy, s->frames);
		hlog("PROF presenter: %lu ticks (%lu/s), %lu.%lu ms per tick, CPU %lu.%lu%%; bands looked at %lu of %lu "
			"(%lu.%lu%%), %lu due left for later, %lu cursor areas changed; busy budget %lu.%lu%% of ticks",
			(ULONG)s->frames, (ULONG)((unsigned long long)s->frames * 1000 / len), per / 1000, (per % 1000) / 100,
			cpu / 10, cpu % 10, (ULONG)s->vs_looked, (ULONG)s->vs_all, seen / 10, seen % 10,
			(ULONG)s->vs_deferred, (ULONG)s->vs_cursor, busy / 10, busy % 10);
	}

	line[0] = 0;
	pct(line, "of wall time", s->d_total, wall);
	hlog("PROF disk: %lu reads, %lu writes, %lu KB, %lu ms, max %lu us,%s",
		(ULONG)s->reads, (ULONG)s->writes, (ULONG)s->d_kb, ms(s->d_total), us(s->d_max), line);
}

void ProfileHeartbeat(int total)
{
	if (!ps.open)
		return;
	struct EClockVal ev;
	ReadEClock(&ev);
	Disable();
	memcpy(&snap, &cur, sizeof(snap));
	memset(&cur, 0, sizeof(cur));
	snap.eclocks = ev.ev_lo - win_start;
	win_start = ev.ev_lo;
	snap.disp = SysBase->DispCount - last_disp;
	snap.idlecnt = SysBase->IdleCount - last_idle;
	last_disp += snap.disp;
	last_idle += snap.idlecnt;
	Enable();
	pl_add(&acc, &snap);
	if (total) {
		report(&acc, "total");
		memset(&acc, 0, sizeof(acc));
	} else
		report(&snap, "window");
	cal_report();
}


/*
 *  Boot timeline: the time from the start to each new current application,
 *  the Finder above all, and what the boot cost on the way
 */

extern "C" volatile ULONG EmulOpCount[256] = {0};
extern "C" volatile ULONG EmulOpClocks[256] = {0};
extern "C" volatile uint32 FlushCounts[];	// main_amiga.cpp
extern uint32 aline_traps(void);				// main_amiga.cpp (pref directaline)
void SuperPrivDump(void);					// super_amiga.cpp (pref privlog)
void DiskTraceDump(void);					// sys_amiga.cpp (pref disktrace)
void DiskCacheStats(ULONG *hits, ULONG *misses, ULONG *bypass);	// sys_amiga.cpp (pref diskcache)

extern "C" volatile ULONG IdleSynchCalls = 0;	// SynchIdleTime calls (emul_op.cpp)
extern bool IdleSleepPref;					// timer_amiga.cpp

#define BOOT_WIN_MS 250			// "settled": SynchIdleTime called in each of
#define BOOT_WIN_IDLE 4			// BOOT_SETTLE windows of this length, at least
#define BOOT_SETTLE 8			// BOOT_WIN_IDLE times per window

static ULONG boot_ms[2] = {0, 0};
static int boot_marked[2] = {0, 0};
static char boot_app[34] = "";
static int boot_changes = 0, boot_done = 0, boot_streak = 0;
static ULONG boot_first_idle = 0, boot_win_start = 0, boot_win_calls = 0, boot_streak_ms = 0;
static ULONG boot_streak_ticks = 0, boot_streak_priv = 0;

static ULONG ds_ms(void)
{
	struct DateStamp ds;
	DateStamp(&ds);
	return ((ULONG)ds.ds_Days * 1440UL + (ULONG)ds.ds_Minute) * 60000UL + (ULONG)ds.ds_Tick * 20UL;
}

// Start-up phases of the host before the ROM runs, in ms since main()
void BootStep(const char *what)
{
	if (!boot_marked[0] || boot_marked[1])		// only the start-up (InitAll's steps run again at quit)
		return;
	const ULONG t = ds_ms() - boot_ms[0];
	hlog("BOOT step %s: %lu.%03lu s after main", what, t / 1000, t % 1000);
}

void BootMark(int which)
{
	if (which < 0 || which > 1)
		return;
	if (which == 1)
		BootStep("ROM start");
	boot_ms[which] = ds_ms();
	boot_marked[which] = 1;
	if (which == 1) {
		IdleSleepPref = PrefsFindBool("idlesleep");
		boot_app[0] = 0;
		boot_changes = boot_done = boot_streak = 0;
		boot_first_idle = boot_win_calls = 0;
		boot_win_start = boot_ms[1];
		IdleSynchCalls = 0;
		memset((void *)EmulOpCount, 0, sizeof(EmulOpCount));
		memset((void *)EmulOpClocks, 0, sizeof(EmulOpClocks));
	}
}

static void boot_summary(ULONG since_rom)
{
	char line[400];
	unsigned char done[PL_OPS];
	unsigned int n[PL_OPS];
	ULONG total = 0;
	for (int i = 0; i < PL_OPS; i++) {
		n[i] = EmulOpCount[i];
		total += n[i];
	}
	memset(done, 0, sizeof(done));
	line[0] = 0;
	for (int k = 0; k < 10; k++) {
		const int i = pl_next_max(n, 1, PL_OPS, done);
		if (i < 0 || !n[i])
			break;
		add(line, " | %04lx %s %lu", (ULONG)(0x7100 + i), op_name(0x7100 + i), (ULONG)n[i]);
	}
	hlog("BOOT emulops to the Finder: %lu (%lu/s);%s", total,
		since_rom ? (ULONG)((unsigned long long)total * 1000 / since_rom) : 0, line);
	if (ProfOn) {		// time inside each EmulOp (needs the profiler's E clock)
		unsigned int ms_[PL_OPS];
		for (int i = 0; i < PL_OPS; i++)
			ms_[i] = ms(EmulOpClocks[i]);
		memset(done, 0, sizeof(done));
		line[0] = 0;
		for (int k = 0; k < 10; k++) {
			const int i = pl_next_max(ms_, 1, PL_OPS, done);
			if (i < 0 || !ms_[i])
				break;
			add(line, " | %04lx %s %lu ms", (ULONG)(0x7100 + i), op_name(0x7100 + i), (ULONG)ms_[i]);
		}
		hlog("BOOT time in emulops to the Finder:%s", line);
	}
	hlog("BOOT traps to the Finder: priv %lu (%lu/s), cpusha/cacr %lu, BlockMove flushes %lu, native flush calls %lu, "
		"directaline %lu", (ULONG)FlushCounts[0],
		since_rom ? (ULONG)((unsigned long long)FlushCounts[0] * 1000 / since_rom) : 0,
		(ULONG)FlushCounts[1], (ULONG)FlushCounts[2], (ULONG)FlushCounts[3], aline_traps());
	ULONG dh, dm, db;
	DiskCacheStats(&dh, &dm, &db);
	hlog("BOOT disk cache to the Finder: %lu chunk hits, %lu chunk reads, %lu reads past the cache", dh, dm, db);
	SuperPrivDump();
	DiskTraceDump();
}

static void boot_app_watch(ULONG now)
{
	if (boot_changes >= 24)
		return;
	const UBYTE *p = (const UBYTE *)0x910;		// CurApName, a Pascal string
	const int len = p[0];
	if (len < 1 || len > 31)
		return;
	char name[34];
	for (int i = 0; i < len; i++) {
		const UBYTE c = p[1 + i];
		if (c < 0x20 || c == 0x7f)
			return;
		name[i] = c;
	}
	name[len] = 0;
	if (!strcmp(name, boot_app))
		return;
	strcpy(boot_app, name);
	boot_changes++;
	const ULONG rom = now - boot_ms[1];
	hlog("BOOT current application \"%s\" at %lu.%03lu s after the ROM start, Mac ticks %lu", name,
		rom / 1000, rom % 1000, (ULONG)*(volatile ULONG *)0x16a);
}

// On an own screen the presenter ticks once a second, which made every BOOT time a
// whole second. While this says 1 it ticks at 60 Hz (at most two minutes).
int BootWatching(void)
{
	return boot_marked[1] && !boot_done && ds_ms() - boot_ms[1] < 120000;
}

// From the presenter at each of its ticks. "Booted" is the start of the first
// two seconds in which the Mac called SynchIdleTime in every quarter second:
// the Process Manager had nothing left to run (the Finder is up and waits).
void BootWatch(void)
{
	if (!boot_marked[1])
		return;
	const ULONG now = ds_ms();
	boot_app_watch(now);
	if (boot_done)
		return;
	const ULONG calls = IdleSynchCalls;
	if (calls && !boot_first_idle) {
		boot_first_idle = now;
		const ULONG rom = now - boot_ms[1];
		hlog("BOOT first SynchIdleTime call %lu.%03lu s after the ROM start, Mac ticks %lu", rom / 1000, rom % 1000,
			(ULONG)*(volatile ULONG *)0x16a);
	}
	if (now - boot_win_start < BOOT_WIN_MS)
		return;
	const ULONG n = calls - boot_win_calls;
	boot_win_calls = calls;
	if (n >= BOOT_WIN_IDLE) {
		if (!boot_streak++) {
			boot_streak_ms = boot_win_start;
			boot_streak_ticks = *(volatile ULONG *)0x16a;
			boot_streak_priv = FlushCounts[0];
		}
	} else
		boot_streak = 0;
	boot_win_start = now;
	if (boot_streak < BOOT_SETTLE)
		return;
	boot_done = 1;
	const ULONG rom = boot_streak_ms - boot_ms[1], all = boot_marked[0] ? boot_streak_ms - boot_ms[0] : 0;
	hlog("BOOT settled (the Mac idles) %lu.%03lu s after the ROM start, %lu.%03lu s after main; Mac ticks %lu; "
		"idlesleep %ld", rom / 1000, rom % 1000, all / 1000, all % 1000, boot_streak_ticks, (long)IdleSleepPref);
	boot_summary(rom);
}
