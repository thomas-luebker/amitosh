/*
 *  super_amiga.cpp - the Mac in 68k supervisor mode (pref supervisor)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *  The method is ShapeShifter's (Copyright (c) 2001 Christian Bauer, ISC
 *  licence, see super_asm.asm and NOTICE.md); design in docs/SUPERVISOR.md.
 */

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <exec/ports.h>
#include <exec/interrupts.h>
#include <devices/timer.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/dos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "emul_op.h"
#include "rom_patches.h"
#include "super.h"
#include "super_amiga.h"
#include "privpatch.h"

extern "C" void hlog(const char *, ...);	// kprintf.c: DOS-safe context only
extern "C" void mlog(const char *, ...);	// kprintf.c: no DOS
extern "C" volatile uint32 FlushCounts[];	// main_amiga.cpp
extern uint16 EmulatedSR;
extern uint32 InterruptFlags;
extern struct Task *MainTask;

extern "C" char SuperBlobStart[], SuperBlobEnd[], SuperEnter[];
extern "C" void TrapHandlerAsm(void);
extern "C" uint32 SuperGetSSP(void);
extern "C" uint32 VecGet(uint32 offset);
extern "C" void VecSet(uint32 offset, uint32 value);

extern "C" {
	struct super_vars SV;
	uint16 SuperOn = 0;
	uint16 EmulOpMask = 0xff00;
	uint16 PrivLogOn = 0;
}
bool SuperPatching = false;
int SuperStage = 0;

// Blob layout (super_asm.asm)
#define SB_SYS 4
#define SB_TASK 8
#define SB_VARS 12
#define SB_TRAP 16
#define SB_ENTER 20
#define SB_OLDEXIT 24
#define SB_OLDLAUNCH 28
#define SB_IS060 32
#define SB_VECTOR 36		// words: offsets of the entry points
#define SB_EXITINTR 38
#define SB_LAUNCH 40
#define SB_QUIT 42
#define SB_OLD 44
#define LVO_EXITINTR (-36)
#define AFF_68080_BIT (1 << 10)
#define PUSP_SIZE 16384
#define SOFT_MICROS 4000	// delivery point for Mac interrupts

static uint8 *blob = NULL;
static uint8 *pusp_mem = NULL;
static uint32 blob_len;
static bool hooks_installed = false;
static APTR saved_splower, saved_spupper;

#define BLOB_L(o) (*(volatile uint32 *)(blob + (o)))
#define BLOB_ENTRY(o) ((uint32)(blob + *(uint16 *)(blob + (o))))


/*
 *  Privileged instruction log (pref privlog): which sites does the Mac execute?
 */

#define PRIV_SITES 512		// a power of two: open hash on the PC
static struct priv_site { uint32 pc; uint16 op, ext; uint32 count; } priv_sites[PRIV_SITES];
static uint32 priv_nsites = 0, priv_dropped = 0, priv_safe = 0, priv_mbit = 0;

// Instructions that mean the same in real supervisor mode
static bool priv_is_safe(uint16 op)
{
	if ((op & 0xffc0) == 0x40c0 || (op & 0xffc0) == 0x46c0)	// move from/to sr
		return true;
	if (op == 0x007c || op == 0x027c || op == 0x0a7c || op == 0x4e73)	// ori/andi/eori sr, rte
		return true;
	if ((op & 0xff80) == 0xf300)							// fsave, frestore
		return true;
	if ((op & 0xff20) == 0xf420)							// cpush
		return true;
	return false;
}

// Every site is counted (the safe ones too: where the trap time goes)
static void priv_record(uint32 pc)
{
	uint16 op = *(uint16 *)pc;
	uint32 h = (pc >> 1) * 2654435761u;
	for (uint32 k = 0; k < 16; k++) {
		priv_site *s = &priv_sites[(h >> 23) + k & (PRIV_SITES - 1)];
		if (s->pc == pc && s->op == op) {
			s->count++;
			return;
		}
		if (!s->pc) {
			s->pc = pc;
			s->op = op;
			s->ext = *(uint16 *)(pc + 2);
			s->count = 1;
			priv_nsites++;
			return;
		}
	}
	priv_dropped++;
}

// From doprivviol (supervisor mode, no OS calls)
extern "C" void PrivLogSite(uint32 pc)
{
	if (EmulatedSR & 0x1000)
		priv_mbit++;
	if (priv_is_safe(*(uint16 *)pc))
		priv_safe++;
	priv_record(pc);
}

// The 40 busiest sites (and their count): from the presenter at the Finder and at quit
void SuperPrivDump(void)
{
	if (!PrivLogOn)
		return;
	uint32 total = 0;
	for (uint32 i = 0; i < PRIV_SITES; i++)
		total += priv_sites[i].count;
	hlog("PRIVLOG %ld sites (%ld dropped), %ld traps, %ld safe traps, M bit seen %ld times",
		(long)priv_nsites, (long)priv_dropped, (long)total, (long)priv_safe, (long)priv_mbit);
	static unsigned char done[PRIV_SITES];
	memset(done, 0, sizeof(done));
	for (int k = 0; k < 40; k++) {
		int best = -1;
		for (int i = 0; i < PRIV_SITES; i++)
			if (!done[i] && priv_sites[i].count && (best < 0 || priv_sites[i].count > priv_sites[best].count))
				best = i;
		if (best < 0)
			break;
		done[best] = 1;
		const priv_site *s = &priv_sites[best];
		bool rom = s->pc >= ROMBaseMac && s->pc < ROMBaseMac + ROMSize;
		bool ram = s->pc >= RAMBaseMac && s->pc < RAMBaseMac + RAMSize;
		hlog("PRIVLOG %s %08lx op %04lx %04lx count %ld%s", rom ? "rom" : ram ? "ram" : "abs",
			(unsigned long)(rom ? s->pc - ROMBaseMac : ram ? s->pc - RAMBaseMac : s->pc),
			(unsigned long)s->op, (unsigned long)s->ext, (long)s->count, priv_is_safe(s->op) ? " (safe)" : "");
	}
}


/*
 *  Emulation of the patched instructions (737A, 737B): as doprivviol does it
 */

void SuperPrivEmulate(uint16 opcode, uint32 *regs, uint32 *pc)
{
	static uint32 fake_usp = 0;
	if (PrivLogOn)
		priv_record(*pc);
	uint16 ext = *(uint16 *)(*pc + 2);
	uint32 *reg = regs + (ext >> 12);
	uint16 cr = ext & 0x0fff;
	if (opcode == 0x737a) {			// movec cr,Rn
		uint32 val = cr == 0x002 ? 0x3111 : cr == 0x800 ? fake_usp : 0;	// VBR and MMU read as 0
		if ((ext >> 12) != 15)
			*reg = val;
	} else {						// movec Rn,cr
		if (cr == 0x002) {
			FlushCounts[1]++;
			FlushCounts[4] = *pc;
			CacheClearU();
		} else if (cr == 0x800)
			fake_usp = *reg;
	}
	*pc += 4;
}


/*
 *  Patches
 */

void SuperPatchROM(uint8 *rom, uint32 size)
{
	int cinv = 0, resets = 0;
	int n = priv_patch(rom, size, &cinv, EmulOpQuiet);
	// "reset" would reset the Amiga's peripherals. Offsets in the 1 MB ROMs:
	// 420DBFF3 (Quadra 700/900) has the third at 4ab6a, F1ACAD13/F1A6F343 at b9c1c.
	// Not 1cdb0: the 4e70 there is the displacement of a jsr (seen on the guest).
	static const uint32 reset_at[] = {0x9c, 0x4ab6a, 0xb9c1c};
	for (int i = 0; i < 3; i++)
		if (reset_at[i] < size && *(uint16 *)(rom + reset_at[i]) == 0x4e70) {
			*(uint16 *)(rom + reset_at[i]) = 0x4e71;
			resets++;
		}
	mlog("INIT supervisor ROM patches: %ld movec/fpu, %ld cinv, %ld reset", (long)n, (long)cinv, (long)resets);
}

void SuperPatchResource(uint32 type, int16 id, uint8 *p, uint32 size)
{
	static const uint32 code_types[] = {
		'boot', 'PTCH', 'ptch', 'gpch', 'lpch', 'lodr', 'krnl', 'scod', 'DRVR', 'INIT', 'PACK', 'CODE',
		'CDEF', 'MDEF', 'WDEF', 'LDEF', 'ndrv', 'proc', 'nsnd', 'ltlk', 'thng', 'nift', 'sift', 'cdev'
	};
	if (!p || size < 4)
		return;
	for (unsigned i = 0; i < sizeof(code_types) / sizeof(code_types[0]); i++) {
		if (type != code_types[i])
			continue;
		int cinv = 0;
		int n = priv_patch(p, size, &cinv, EmulOpQuiet);
		if (n || cinv) {
			FlushCodeCache(p, size);
			mlog("INIT supervisor patch: %08lx id %ld, %ld movec/fpu, %ld cinv", (unsigned long)type, (long)id, (long)n, (long)cinv);
		}
		break;
	}
}


/*
 *  Soft interrupt every few ms: a point where ExitIntr runs while the Mac is
 *  the current task (the tick process preempts it, and the return is not an
 *  interrupt exit)
 */

static struct soft_tick {
	struct Interrupt irq;
	struct MsgPort port;
	struct timerequest io;
	volatile int running, done;
} *soft = NULL;

static void soft_send(soft_tick *st)
{
	st->io.tr_node.io_Command = TR_ADDREQUEST;
	st->io.tr_time.tv_secs = 0;
	st->io.tr_time.tv_micro = SOFT_MICROS;
	SendIO((struct IORequest *)&st->io);
}

static void soft_handler(register soft_tick *st __asm("a1"))
{
	soft_tick *s = st;
	GetMsg(&s->port);
	if (s->running)
		soft_send(s);
	else
		s->done = 1;
}

static bool soft_start(void)
{
	soft = (soft_tick *)AllocMem(sizeof(soft_tick), MEMF_PUBLIC | MEMF_CLEAR);
	if (!soft)
		return false;
	soft->irq.is_Node.ln_Type = NT_INTERRUPT;
	soft->irq.is_Node.ln_Pri = 0;
	soft->irq.is_Node.ln_Name = (char *)"Amitosh supervisor tick";
	soft->irq.is_Data = soft;
	soft->irq.is_Code = (void (*)())soft_handler;
	soft->port.mp_Node.ln_Type = NT_MSGPORT;
	soft->port.mp_Flags = PA_SOFTINT;
	soft->port.mp_SigTask = (struct Task *)&soft->irq;
	struct List *l = &soft->port.mp_MsgList;		// NewList()
	l->lh_Head = (struct Node *)&l->lh_Tail;
	l->lh_Tail = NULL;
	l->lh_TailPred = (struct Node *)&l->lh_Head;
	soft->io.tr_node.io_Message.mn_ReplyPort = &soft->port;
	soft->io.tr_node.io_Message.mn_Length = sizeof(struct timerequest);
	if (OpenDevice((UBYTE *)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)&soft->io, 0)) {
		FreeMem(soft, sizeof(soft_tick));
		soft = NULL;
		return false;
	}
	soft->running = 1;
	soft_send(soft);
	return true;
}

static void soft_free(void)
{
	if (!soft)
		return;
	soft->running = 0;
	for (int i = 0; i < 50 && !soft->done; i++)
		Delay(1);
	if (soft->done) {		// otherwise leave it allocated
		CloseDevice((struct IORequest *)&soft->io);
		FreeMem(soft, sizeof(soft_tick));
	}
	soft = NULL;
}


/*
 *  Setup and removal
 */

void SuperPrepare(void)
{
	PrivLogOn = PrefsFindBool("privlog") ? 1 : 0;
	if (!PrefsFindBool("supervisor"))
		return;
	int stage = PrefsFindInt32("supervisorstage");
	if (stage < 1 || stage > 3)
		stage = 3;
	const char *why = NULL;
#ifdef AMITOSH_TRACE
	why = "this is a trace build";
#endif
	if (SysBase->AttnFlags & AFF_68080_BIT)
		why = "not tried on a 68080";
	Forbid();
	if (FindSemaphore((UBYTE *)"ShapeShifter Semaphore"))
		why = "ShapeShifter is running";
	Permit();
	if (why) {
		hlog("WARNING supervisor mode off: %s", why);
		return;
	}
	SuperStage = stage;
	SuperPatching = true;
	EmulOpMask = 0xfd00;
	hlog("INIT supervisor stage %ld", (long)stage);
}

static uint32 vector_list(int i)	// 0 after the last one
{
	static const uint8 v[] = {0x0c, 0x10, 0x14, 0x18, 0x1c, 0x24, 0x28, 0x2c, 0x38,
		0x80, 0x84, 0x88, 0x8c, 0x90, 0x94, 0x98, 0x9c, 0xa0, 0xa4, 0xa8, 0xac, 0xb0, 0xb4, 0xb8, 0xbc,
		0xc0, 0xc4, 0xc8, 0xcc, 0xd0, 0xd4, 0xd8, 0xdc};
	return i < (int)sizeof(v) ? v[i] : 0;
}

void SuperInstall(void)
{
	if (SuperStage < 2)
		return;
	if (ROMVersion != ROM_VERSION_32) {
		hlog("WARNING supervisor mode off: needs a 32 bit clean (1 MB) ROM");
		SuperStage = 1;
		return;
	}
	blob_len = SuperBlobEnd - SuperBlobStart;
	blob = (uint8 *)AllocMem(blob_len, MEMF_PUBLIC);
	pusp_mem = (uint8 *)AllocMem(PUSP_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
	if (!blob || !pusp_mem) {
		hlog("WARNING supervisor mode off: out of memory");
		SuperStage = 1;
		return;
	}
	memcpy(blob, SuperBlobStart, blob_len);
	memset(&SV, 0, sizeof(SV));
	SV.esr = &EmulatedSR;
	SV.irq = &InterruptFlags;
	SV.pusp = (uint32)pusp_mem + PUSP_SIZE - 16;
	SV.assp = SuperGetSSP();
	BLOB_L(SB_SYS) = (uint32)SysBase;
	BLOB_L(SB_TASK) = (uint32)MainTask;
	BLOB_L(SB_VARS) = (uint32)&SV;
	BLOB_L(SB_TRAP) = (uint32)TrapHandlerAsm;
	BLOB_L(SB_ENTER) = (uint32)SuperEnter;
	BLOB_L(SB_IS060) = CPUIs68060 ? 1 : 0;
	*(uint16 *)(blob + *(uint16 *)(blob + SB_QUIT)) = EmulOpWord(M68K_EMUL_OP_SHUTDOWN);

	Disable();
	for (int i = 0; vector_list(i); i++)
		BLOB_L(SB_OLD + vector_list(i)) = VecGet(vector_list(i));
	BLOB_L(SB_OLDLAUNCH) = SysBase->ex_LaunchPoint;
	BLOB_L(SB_OLDEXIT) = (uint32)SetFunction((struct Library *)SysBase, LVO_EXITINTR, (ULONG (*)())BLOB_ENTRY(SB_EXITINTR));
	CacheClearU();
	SysBase->ex_LaunchPoint = BLOB_ENTRY(SB_LAUNCH);
	for (int i = 0; vector_list(i); i++)
		VecSet(vector_list(i), BLOB_ENTRY(SB_VECTOR));
	CacheClearU();
	Enable();
	hooks_installed = true;
	hlog("INIT supervisor hooks installed: blob %lx, SSP %lx, ExitIntr was %lx, LaunchPoint was %lx",
		(ULONG)blob, (ULONG)SV.assp, (ULONG)BLOB_L(SB_OLDEXIT), (ULONG)BLOB_L(SB_OLDLAUNCH));
}

void SuperGo(void)
{
	if (SuperStage != 3 || !hooks_installed)
		return;
	if (!soft_start()) {
		mlog("WARNING supervisor mode off: no timer.device");
		return;
	}
	// exec saves our context in the private block while the Mac runs: keep it inside the task's stack bounds
	saved_splower = MainTask->tc_SPLower;
	saved_spupper = MainTask->tc_SPUpper;
	if ((uint8 *)MainTask->tc_SPLower > pusp_mem)
		MainTask->tc_SPLower = (APTR)pusp_mem;
	if ((uint8 *)MainTask->tc_SPUpper < pusp_mem + PUSP_SIZE)
		MainTask->tc_SPUpper = (APTR)(pusp_mem + PUSP_SIZE);
	SuperOn = 1;
}

void SuperStop(void)
{
	if (soft)
		soft->running = 0;
	if (SuperOn) {
		SuperOn = 0;
		MainTask->tc_SPLower = saved_splower;
		MainTask->tc_SPUpper = saved_spupper;
	}
	SV.force = 0;
}

void SuperRemove(void)
{
	SuperStop();
	SuperPrivDump();
	soft_free();
	if (!hooks_installed)
		return;
	hooks_installed = false;
	SuperHeartbeat();

	bool clean = true;
	Disable();
	BLOB_L(SB_TASK) = 0;		// everything passes through from now
	for (int i = 0; vector_list(i); i++) {
		if (VecGet(vector_list(i)) == BLOB_ENTRY(SB_VECTOR))
			VecSet(vector_list(i), BLOB_L(SB_OLD + vector_list(i)));
		else
			clean = false;
	}
	if (SysBase->ex_LaunchPoint == BLOB_ENTRY(SB_LAUNCH))
		SysBase->ex_LaunchPoint = BLOB_L(SB_OLDLAUNCH);
	else
		clean = false;
	uint32 was = (uint32)SetFunction((struct Library *)SysBase, LVO_EXITINTR, (ULONG (*)())BLOB_L(SB_OLDEXIT));
	if (was != BLOB_ENTRY(SB_EXITINTR)) {		// patched on top of us: put theirs back
		SetFunction((struct Library *)SysBase, LVO_EXITINTR, (ULONG (*)())was);
		clean = false;
	}
	CacheClearU();
	Enable();
	Delay(2);		// another task may still be inside
	hlog("QUIT supervisor hooks %s", clean ? "removed" : "partly taken over, code left in memory");
	if (clean) {
		FreeMem(blob, blob_len);
		FreeMem(pusp_mem, PUSP_SIZE);
	}
	blob = NULL;
}

bool SuperForceQuit(void)
{
	if (!SuperOn)
		return false;
	SV.force = 1;
	return true;
}

void SuperHeartbeat(void)
{
	if (!SuperStage || SuperStage < 2)
		return;
	hlog("HEARTBEAT supervisor: on %ld, exits %lu, switches %lu, launches %lu, interrupts %lu, "
		"emulops %lu, usp reset %lu", (long)SuperOn, (unsigned long)SV.n_exit, (unsigned long)SV.n_switch,
		(unsigned long)SV.n_launch, (unsigned long)SV.n_deliver, (unsigned long)SV.n_leave, (unsigned long)SV.n_usp);
	static uint32 seen = 0;
	uint32 n = SV.n_exc;
	if (n - seen > 8)
		seen = n - 8;
	for (; seen != n; seen++) {
		uint32 pc = SV.exc[seen & 7][0], v = SV.exc[seen & 7][1];
		const uint16 *c = (const uint16 *)pc;
		bool ok = TypeOfMem((APTR)pc) != 0 && !(pc & 1);
		hlog("HEARTBEAT supervisor exception %lu: vector %02lx sr %04lx pc %08lx code %04lx %04lx %04lx",
			(unsigned long)seen, (unsigned long)(v >> 16), (unsigned long)(v & 0xffff), (unsigned long)pc,
			(unsigned long)(ok ? c[0] : 0), (unsigned long)(ok ? c[1] : 0), (unsigned long)(ok ? c[2] : 0));
		if (ok) {
			const uint32 *l = (const uint32 *)pc;
			hlog("HEARTBEAT supervisor code -64: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx", l[-16], l[-15], l[-14], l[-13], l[-12], l[-11], l[-10], l[-9]);
			hlog("HEARTBEAT supervisor code -32: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx", l[-8], l[-7], l[-6], l[-5], l[-4], l[-3], l[-2], l[-1]);
		}
	}
}
