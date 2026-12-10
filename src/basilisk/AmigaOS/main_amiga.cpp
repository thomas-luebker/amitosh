/*
 *  main_amiga.cpp - Startup code for AmigaOS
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

#include "chipcheck.h"
#include "../../amiga/gui/textwrap.h"		// text_wrap: EasyRequest does not wrap long messages
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <dos/dostags.h>
#include <dos/dosextens.h>
#include <workbench/startup.h>
#include <intuition/intuition.h>
#include <devices/timer.h>
#include <devices/ahi.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <proto/timer.h>
#include <inline/timer.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "xpram.h"
#include "timer.h"
#include "sony.h"
#include "disk.h"
#include "cdrom.h"
#include "scsi.h"
#include "audio.h"
#include "video.h"
#include "serial.h"
#include "ether.h"
#include "clip.h"
#include "appdrop_amiga.h"
#include "emul_op.h"
#include "agent.h"
#include "rom_patches.h"
#include "prefs.h"
#include "prefs_editor.h"
#include "sys.h"
#include "user_strings.h"
#include "version.h"
#include "super.h"
#include "super_amiga.h"
#include "tickclock.h"

#define DEBUG 0
#include "debug.h"


// Options for libnix
unsigned long __stack = 0x10000;		// Stack requirement
int __nocommandline = 1;			// Disable command line parsing


// Constants
static const char ROM_FILE_NAME[] = "ROM";
#define AMITOSH_VERSION "0.2.1"	// the release version: also dist-src/README.txt, TESTGUIDE.txt, README.md
static const char __ver[] = "$VER: " VERSION_STRING " " __DATE__;
static const int SCRATCH_MEM_SIZE = 65536;


// RAM and ROM pointers
uint32 RAMBaseMac;		// RAM base (Mac address space)
uint8 *RAMBaseHost;		// RAM base (host address space)
uint32 RAMSize;			// Size of RAM
uint32 ROMBaseMac;		// ROM base (Mac address space)
uint8 *ROMBaseHost;		// ROM base (host address space)
uint32 ROMSize;			// Size of ROM


// CPU and FPU type, addressing mode
int CPUType;
bool CPUIs68060;
int FPUType;
bool TwentyFourBitAddressing;


// Global variables
extern ExecBase *SysBase;
struct Library *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;
struct Library *GadToolsBase = NULL;
struct Library *IFFParseBase = NULL;
struct Library *AslBase = NULL;
struct Library *P96Base = NULL;
struct Library *CyberGfxBase = NULL;
struct Device *TimerBase = NULL;
// AHIBase lives in audio_amiga.cpp: ahi.device is opened there, when the sound back-end starts
struct Library *DiskBase = NULL;

struct Task *MainTask;							// Our task
extern "C" void hlog(const char *, ...);		// kprintf.c: tester log (pref log); DOS-safe context only
extern "C" void hlog_decide(int on);
extern "C" int hlog_enabled(void);
extern struct Window *amitosh_alert_win;	// video_amiga.cpp: window on the own screen, if any
// Requesters must open where the user can see them: on the own screen while it is in front (a requester
// on the hidden Workbench blocks, and freezes the Amigo guest). A second Amitosh finds the first one's
// window through the instance port (see instance_guard).
static struct Window **peer_win_var = NULL;
static struct Window *alert_window(void)
{
	if (amitosh_alert_win)
		return amitosh_alert_win;
	if (peer_win_var)
		return *peer_win_var;
	return NULL;
}
struct instance_port_t {		// a MsgPort that also tells where this Amitosh keeps its window pointer
	struct MsgPort mp;
	struct Window **win_var;
	ULONG magic;
};
#define INSTANCE_MAGIC 0x414D4954	/* "AMIT" */
static struct instance_port_t *instance_port = NULL;	// public port that marks a running Amitosh
#define INSTANCE_PORT "Amitosh Running"
#if defined(AMITOSH_QUITLOG) && !defined(AMITOSH_VIDLOG)
extern "C" void kvlog(const char *, ...);
#endif
#ifdef AMITOSH_VIDLOG
extern "C" void vlog(const char *, ...);
extern "C" void kvlog(const char *, ...);
extern "C" void dump_chip_freelist(const char *tag);
extern "C" void audio_stats(ULONG *, ULONG *, ULONG *, ULONG *);
#endif
volatile int amiga_quit_request = 0;			// set by the tick process, acted on in the 60Hz IRQ (Mac context)
uint8 *ScratchMem = NULL;						// Scratch memory for Mac ROM writes
APTR OldTrapHandler = NULL;						// Old trap handler
APTR OldExceptionHandler = NULL;				// Old exception handler
BYTE IRQSig = -1;								// "Interrupt" signal number
ULONG IRQSigMask = 0;							// "Interrupt" signal mask
BYTE IdleSig = -1;								// wakes the emulation task from idle_wait()
ULONG IdleSigMask = 0;
volatile ULONG tick_beats = 0;					// 60Hz ticks delivered (for the heartbeat log)
// 60 Hz bookkeeping (tickclock.h). tick_periods counts elapsed 60 Hz periods
// (pref tickirq: from the E clock, so late runs are made up for in the Mac's
// Ticks); the other counters are for the HEARTBEAT log.
static volatile ULONG tick_periods = 0, tick_taken = 0;
static ULONG tick_done = 0, tick_added = 0, tick_recovered = 0, tick_dropped = 0;
static volatile ULONG tick_soft_maxgap = 0, tick_task_maxgap = 0;
static volatile bool tick_soft_on = false;
// Emulated interrupt statistics (asm_support.asm counts them)
extern "C" {
	uint16 IrqHold = 0;				// pref irqhold
	volatile ULONG irq_held = 0;	// arrived during an EmulOp with the mask raised: delivered later
	volatile ULONG irq_nested = 0;	// delivered during an EmulOp (Mac code lowered the mask)
	volatile ULONG irq_inop = 0;	// of those: while a blocking host call was marked (curop.h)
	volatile ULONG irq_srlow = 0;	// Execute68k returned with the caller's mask lowered
	uint16 NestIrq = 0;				// pref nestirq (user mode only)
	volatile uint16 nest_missed = 0;
	volatile ULONG nest_depth = 0, irq_depth_max = 0;
	ULONG NestSP[4];				// NEST_MAX in asm_support.asm
}
// Time Manager statistics (timer.cpp, timer_amiga.cpp)
extern uint32 tm_peak, tm_short, tm_full;
extern volatile uint32 tm_exact_fires;
extern "C" {
}
// Heartbeat diagnostics (curop.h)
extern "C" {
	volatile ULONG cur_op = 0, cur_op_hi = 0, cur_op_lo = 0, cur_op_seq = 0;
	volatile ULONG emul_op_last = 0, emul_op_count = 0, in_emulop = 0;
	ULONG ExcStack[48];
	volatile ULONG exc_count = 0;
}
extern "C" void hlog_flush_deferred(void);
#include "profile_amiga.h"
#include "crash_logic.h"
#include "abs4_guard.h"
extern "C" int hlog_deferred_copy(char *dst, int max);
extern "C" void mlog(const char *, ...);

static struct timerequest *timereq = NULL;		// IORequest for timer

static struct Process *xpram_proc = NULL;		// XPRAM watchdog
static volatile bool xpram_proc_active = true;	// Flag for quitting the XPRAM watchdog

static struct Process *tick_proc = NULL;		// 60Hz process
static volatile bool tick_proc_active = true;	// Flag for quitting the 60Hz process

static bool stack_swapped = false;				// Stack swapping
static StackSwapStruct stack_swap;


// Assembly functions
struct trap_regs;
extern "C" void AtomicAnd(uint32 *p, uint32 val);
extern "C" void AtomicOr(uint32 *p, uint32 val);
extern "C" void MoveVBR(void);
extern "C" int low_memory_ready(void);		// gui/settings.c
bool SysStartDiskThread(void);				// sys_amiga.cpp
extern "C" void DisableSuperBypass(void);
extern "C" void TrapHandlerAsm(void);
extern "C" void ExceptionHandlerAsm(void);
// Cache flush statistics for the tester log: privileged instruction traps,
// cpusha/cacr traps, BlockMove flushes, native HWPriv/CacheFlush calls, last
// PC of a cpusha/cacr trap (asm_support.asm indexes these)
extern "C" { volatile uint32 FlushCounts[5] = {0, 0, 0, 0, 0}; }
extern "C" void IllInstrHandler(trap_regs *regs);
extern "C" void PrivViolHandler(trap_regs *regs);
extern "C" void TrapCrashHandler(trap_regs *regs);
extern "C" { uint32 CrashVector = 0; }	// set by asm_support for unexpected traps
extern "C" { volatile uint32 FlineMacCount = 0, FlineMacPC = 0; }	// F-line exceptions handed to the Mac (asm_support)
static void crash_report(const char *what, trap_regs *r);
#ifdef AMITOSH_TRACE
static void trace_init(void);
#endif
#ifdef AMITOSH_RINGONLY
static uint32 exc_ring[512][4];
static uint32 exc_frozen;
static uint32 abff_pc, abff_regs[4], abff_code[48];
static uint32 exc_ring_n;
struct ring2_ent { uint32 op, pc, d0, extra; char s1[28], s2[28]; };
static ring2_ent ring2[512];
static uint32 ring2_n;
static bool mac_ptr_ok(uint32 p) { return (p >= RAMBaseMac && p < RAMBaseMac + RAMSize - 64 && RAMBaseMac) || (p >= ROMBaseMac && p < ROMBaseMac + 0x100000); }
static void ring2_str(char *d, uint32 p, int pas, int n)
{
	int len = 0;
	d[0] = 0;
	if (!mac_ptr_ok(p)) return;
	const uint8 *b = (const uint8 *)p;
	if (pas) { len = b[0]; b++; }
	else len = n;
	if (len > 26) len = 26;
	for (int i = 0; i < len; i++) d[i] = (b[i] >= 32 && b[i] < 127) ? b[i] : '.';
	d[len] = 0;
}
#endif
extern "C" void quit_emulator(void);
static void unlink_low_chip_chunks(void);
void ChipListCheck(const char *when);	// also used by video_amiga.cpp
extern "C" void AsmTriggerNMI(void);
uint16 EmulatedSR;					// Emulated SR (supervisor bit and interrupt mask)


// CAS2 emulation for the 68060 (asm_support.asm): a blob that stays allocated, vector 61 points at it
extern "C" char Cas2BlobStart[], Cas2BlobEnd[];
extern "C" uint32 Cas2GetVec(void);
extern "C" void Cas2SetVec(void *blob);
static uint8 *cas2_blob = NULL;

static void install_cas2_hook(void)
{
#ifdef AMITOSH_TRACE
	kprintf("CAS2 install: start\n");
#endif
	uint32 vec = Cas2GetVec();
#ifdef AMITOSH_TRACE
	kprintf("CAS2 install: vec %lx\n", vec);
#endif
	uint8 *blob = NULL;
	uint32 blen = Cas2BlobEnd - Cas2BlobStart;
	if (vec > 0x1000 && !(vec & 1) && *(volatile uint32 *)(vec - 24) == 0x43415332 && !memcmp((void *)vec, Cas2BlobStart + 24, blen - 24)) {
		blob = (uint8 *)(vec - 24);							// left by an earlier run: reuse it
		hlog("INIT CAS2 emulation: reusing the handler at %lx", (ULONG)blob);
	} else {
		uint32 len = Cas2BlobEnd - Cas2BlobStart;
		blob = (uint8 *)AllocMem(len, MEMF_PUBLIC | MEMF_CLEAR);
		if (!blob) {
			hlog("INIT CAS2 emulation: out of memory");
			return;
		}
		memcpy(blob, Cas2BlobStart, len);
		*(uint32 *)(blob + 8) = (uint32)MainTask;
		*(uint32 *)(blob + 12) = (uint32)SysBase;
		Cas2SetVec(blob);							// stores the previous vector in the blob
#ifdef AMITOSH_TRACE
		kprintf("CAS2 install: set, blob %lx old %lx\n", (ULONG)blob, *(ULONG *)(blob + 4));
#endif
		hlog("INIT CAS2 emulation: handler at %lx, previous vector %lx", (ULONG)blob, *(ULONG *)(blob + 4));
	}
	*(volatile uint32 *)(blob + 12) = (uint32)SysBase;
	*(volatile uint32 *)(blob + 8) = (uint32)MainTask;
	cas2_blob = blob;
}

static void remove_cas2_hook(void)
{
	if (cas2_blob)
		*(volatile uint32 *)(cas2_blob + 8) = 0;		// the handler stays but passes everything on
}

// Direct A-line vector (pref directaline, asm_support.asm)
extern "C" char AlineBlobStart[], AlineBlobEnd[];
extern "C" uint32 VecGet(uint32 offset);
extern "C" void VecSet(uint32 offset, uint32 value);
extern "C" void AlineTestLoop(uint32 n);
extern "C" void AlineTestStub(void);
static uint8 *aline_blob = NULL;
#define ALINE_CODE 20

// AbsExecBase guard (abs4_guard.h): a stub in front of every CPU vector puts
// ExecBase back at address 4 when the Mac has overwritten it
extern "C" { volatile uint32 Abs4Count = 0, Abs4Last = 0; }	// heartbeat log
static uint8 *abs4_block = NULL;
static uint32 abs4_old[ABS4_VEC_LAST + 1];

static void install_abs4_guard(void)
{
	uint8 *b = (uint8 *)AllocMem((ABS4_VEC_LAST + 1) * ABS4_STUB_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
	if (!b) {
		hlog("INIT abs4 guard: out of memory");
		return;
	}
	int n = 0;
	Disable();
	for (int v = ABS4_VEC_FIRST; v <= ABS4_VEC_LAST; v++) {
		abs4_old[v] = VecGet(v * 4);
		if (abs4_wrap(abs4_old[v]))
			abs4_stub(b + v * ABS4_STUB_SIZE, (uint32)SysBase, (uint32)&Abs4Last, (uint32)&Abs4Count, abs4_old[v]);
	}
	CacheClearU();
	for (int v = ABS4_VEC_FIRST; v <= ABS4_VEC_LAST; v++)
		if (abs4_wrap(abs4_old[v])) {
			VecSet(v * 4, (uint32)(b + v * ABS4_STUB_SIZE));
			n++;
		}
	Enable();
	abs4_block = b;
	hlog("INIT abs4 guard: ExecBase %lx kept at address 4 by %ld vector stubs at %lx", (ULONG)SysBase, (long)n, (ULONG)b);
}

static void remove_abs4_guard(void)
{
	if (!abs4_block)
		return;
	uint8 *b = abs4_block;
	abs4_block = NULL;
	int kept = 0;
	Disable();
	*(volatile uint32 *)4 = (uint32)SysBase;
	for (int v = ABS4_VEC_FIRST; v <= ABS4_VEC_LAST; v++) {
		if (!abs4_wrap(abs4_old[v]))
			continue;
		if (VecGet(v * 4) == (uint32)(b + v * ABS4_STUB_SIZE))
			VecSet(v * 4, abs4_old[v]);
		else
			kept++;				// someone chained on top of us: the stub has to stay
	}
	CacheClearU();
	Enable();
	hlog("QUIT abs4 guard: the Mac overwrote address 4 %lu times (last value %lx)%s", (unsigned long)Abs4Count,
		(unsigned long)Abs4Last, kept ? ", vectors taken over, stubs left in memory" : "");
	if (!kept)
		FreeMem(b, (ABS4_VEC_LAST + 1) * ABS4_STUB_SIZE);
}

static void install_aline_hook(void)
{
	uint32 len = AlineBlobEnd - AlineBlobStart;
	uint8 *blob = (uint8 *)AllocMem(len, MEMF_PUBLIC);
	if (!blob) {
		hlog("INIT directaline: out of memory");
		return;
	}
	memcpy(blob, AlineBlobStart, len);
	*(uint32 *)(blob + 8) = (uint32)MainTask;
	*(uint32 *)(blob + 12) = (uint32)SysBase;
	Disable();
	*(uint32 *)(blob + 4) = VecGet(0x28);
	CacheClearU();
	VecSet(0x28, (uint32)(blob + ALINE_CODE));
	Enable();
	aline_blob = blob;
	hlog("INIT directaline: handler at %lx, previous vector %lx", (ULONG)blob, *(ULONG *)(blob + 4));
}

static void remove_aline_hook(void)
{
	if (!aline_blob)
		return;
	uint8 *blob = aline_blob;
	aline_blob = NULL;
	bool ours;
	Disable();
	*(volatile uint32 *)(blob + 8) = 0;		// passes everything on from now
	ours = VecGet(0x28) == (uint32)(blob + ALINE_CODE);
	if (ours)
		VecSet(0x28, *(uint32 *)(blob + 4));
	CacheClearU();
	Enable();
	hlog("QUIT directaline: %lu traps, %s", (unsigned long)*(uint32 *)(blob + 16),
		ours ? "vector restored" : "vector was taken over, handler left in memory");
	if (ours)
		FreeMem(blob, AlineBlobEnd - AlineBlobStart);
}

// Number of Mac traps taken by the direct vector (heartbeat log), 0 when off
uint32 aline_traps(void)
{
	return aline_blob ? *(volatile uint32 *)(aline_blob + 16) : 0;
}

// Time one EmulOp exception in the old and the new form: Emu68 prints register
// and memory dumps for the old one. One run to warm up, then five timed.
extern "C" void EmulTestOld(void);
extern "C" void EmulTestNew(void);
extern "C" void EmulTestHandler(void);

static void emulop_test(void)
{
	static void (*const fn[2])(void) = {EmulTestOld, EmulTestNew};
	ULONG us[2];
	OldTrapHandler = MainTask->tc_TrapCode;
	MainTask->tc_TrapCode = (APTR)EmulTestHandler;
	CacheClearU();
	for (int k = 0; k < 2; k++) {
		struct EClockVal a, b;
		fn[k]();
		const ULONG freq = ReadEClock(&a);
		for (int i = 0; i < 5; i++)
			fn[k]();
		ReadEClock(&b);
		us[k] = (ULONG)((unsigned long long)(b.ev_lo - a.ev_lo) * 1000000 / freq / 5);
	}
	MainTask->tc_TrapCode = OldTrapHandler;
	hlog("INIT EmulOp exception cost (average of 5): $71xx word %lu us, F-line word %lu us",
		(unsigned long)us[0], (unsigned long)us[1]);
}

// pref alinetest N: time N A-line traps through exec and through the direct vector.
// Only before the Mac starts: it borrows the Mac's vector at $28.
static void aline_test(uint32 n)
{
	uint32 saved = *(volatile uint32 *)0x28;
	*(volatile uint32 *)0x28 = (uint32)AlineTestStub;
	CacheClearU();
	for (int direct = 0; direct < 2; direct++) {
		if (direct)
			install_aline_hook();
		uint32 hi, a, b;
		Microseconds(hi, a);
		AlineTestLoop(n);
		Microseconds(hi, b);
		uint32 us = b - a;
		hlog("ALINETEST %s: %lu traps in %lu us", direct ? "direct vector" : "exec trap handler",
			(unsigned long)n, (unsigned long)us);
		if (direct)
			remove_aline_hook();
	}
	*(volatile uint32 *)0x28 = saved;
}

// Prototypes
static void jump_to_rom(void);
static void xpram_func(void);
static void tick_func(void);


/*
 *  Single instance. A public port marks a running Amitosh. If the port is
 *  there but its task is not in exec's task lists any more (the program was
 *  killed without cleaning up), the port is stale and is removed.
 */

static bool task_exists(struct Task *t)
{
	bool found = (t == FindTask(NULL));
	Forbid();
	for (struct Node *n = SysBase->TaskReady.lh_Head; !found && n->ln_Succ; n = n->ln_Succ)
		found = (n == (struct Node *)t);
	for (struct Node *n = SysBase->TaskWait.lh_Head; !found && n->ln_Succ; n = n->ln_Succ)
		found = (n == (struct Node *)t);
	Permit();
	return found;
}

// A second Amitosh is running (its public port is there and its task exists); says so and quits.
// Called before the settings window too, so a second double-click does not open a second window
// that would only be refused at Start.
static void instance_refuse(void)
{
	Forbid();
	struct MsgPort *old = FindPort((UBYTE *)INSTANCE_PORT);
	struct Task *owner = old ? (struct Task *)old->mp_SigTask : NULL;
	Permit();
	if (old && owner && task_exists(owner)) {
		hlog("INIT another Amitosh is running (task %lx): refusing to start", (ULONG)owner);
		{
			struct instance_port_t *ip = (struct instance_port_t *)old;
			Forbid();
			if (FindPort((UBYTE *)INSTANCE_PORT) == old && ip->magic == INSTANCE_MAGIC)
				peer_win_var = ip->win_var;
			Permit();
		}
		ErrorAlert("Amitosh is already running (or an earlier run is hung).\n"
			"Close its window, press Ctrl-C in its Shell, or use\n"
			"'Break <process number>' in a Shell (Status shows it), then start again.");
		QuitEmulator();
	}
}

static void instance_guard(void)
{
	instance_refuse();
	Forbid();
	struct MsgPort *old = FindPort((UBYTE *)INSTANCE_PORT);
	Permit();
	if (old) {
		hlog("INIT stale instance port %lx (task gone): removing it", (ULONG)old);
		Forbid();
		if (FindPort((UBYTE *)INSTANCE_PORT) == old)
			RemPort(old);
		Permit();
	}
	instance_port = (struct instance_port_t *)AllocMem(sizeof(struct instance_port_t), MEMF_PUBLIC | MEMF_CLEAR);
	if (instance_port) {
		struct MsgPort *mp = &instance_port->mp;
		mp->mp_Node.ln_Type = NT_MSGPORT;
		mp->mp_Node.ln_Name = (char *)INSTANCE_PORT;
		mp->mp_Node.ln_Pri = 0;
		mp->mp_Flags = PA_IGNORE;		// nobody sends to it: it only marks that we run
		mp->mp_SigTask = FindTask(NULL);
		mp->mp_MsgList.lh_Head = (struct Node *)&mp->mp_MsgList.lh_Tail;	// NewList()
		mp->mp_MsgList.lh_Tail = NULL;
		mp->mp_MsgList.lh_TailPred = (struct Node *)&mp->mp_MsgList.lh_Head;
		instance_port->win_var = &amitosh_alert_win;
		instance_port->magic = INSTANCE_MAGIC;
		AddPort(mp);
	}
}

static void instance_release(void)
{
	if (instance_port) {
		RemPort(&instance_port->mp);
		FreeMem(instance_port, sizeof(struct instance_port_t));
		instance_port = NULL;
	}
}

// Ask for a clean quit from any process (window close gadget, quit hotkey): the
// emulation task acts on the flag in its next interrupt (EMUL_OP_IRQ). IdleSig
// wakes it from idle_wait(). If it takes no interrupt, tick_func sends Ctrl-C
// after 3 s.
void RequestQuit(void)
{
	amiga_quit_request = 1;
	Signal(MainTask, IdleSigMask);
}

/*
 *  Main program
 */

extern void PrefsAmigaKeywords(int argc, char **argv);
extern void PrefsAmigaPreScan(int argc, char **argv);
extern bool PrefsPreStartCheck(void);

int main(int argc, char **argv)
{
	// Initialize variables
	RAMBaseHost = NULL;
	ROMBaseHost = NULL;
	MainTask = FindTask(NULL);
	hlog("INIT Amitosh " AMITOSH_VERSION ", main() entered, task %lx", (ULONG)MainTask);
	struct DateStamp ds;
	DateStamp(&ds);
	srand(ds.ds_Tick);

	// Print some info
	printf(GetString(STR_ABOUT_TEXT1), (long)VERSION_MAJOR, (long)VERSION_MINOR);
	printf(" %s\n", GetString(STR_ABOUT_TEXT2));

	// Open libraries
	hlog("INIT opening libraries");
	GfxBase = OpenLibrary((UBYTE *) "graphics.library", 39);
	if (GfxBase == NULL) {
		printf("Cannot open graphics.library V39.\n");
		exit(1);
	}
	IntuitionBase = (struct IntuitionBase *)OpenLibrary((UBYTE *) "intuition.library", 39);
	if (IntuitionBase == NULL) {
		printf("Cannot open intuition.library V39.\n");
		CloseLibrary(GfxBase);
		exit(1);
	}
	DiskBase = (struct Library *)OpenResource((UBYTE *) "disk.resource");
	if (DiskBase == NULL)
		QuitEmulator();
	GadToolsBase = OpenLibrary((UBYTE *) "gadtools.library", 39);
	if (GadToolsBase == NULL) {
		ErrorAlert(STR_NO_GADTOOLS_LIB_ERR);
		QuitEmulator();
	}
	IFFParseBase = OpenLibrary((UBYTE *) "iffparse.library", 39);
	if (IFFParseBase == NULL) {
		ErrorAlert(STR_NO_IFFPARSE_LIB_ERR);
		QuitEmulator();
	}
	AslBase = OpenLibrary((UBYTE *) "asl.library", 36);
	if (AslBase == NULL) {
		ErrorAlert(STR_NO_ASL_LIB_ERR);
		QuitEmulator();
	}

	if (FindTask((UBYTE *) "« Enforcer »")) {
		ErrorAlert(STR_ENFORCER_RUNNING_ERR);
		QuitEmulator();
	}

	// These two can fail (the respective gfx support won't be available, then)
	P96Base = OpenLibrary((UBYTE *) "Picasso96API.library", 2);
	CyberGfxBase = OpenLibrary((UBYTE *) "cybergraphics.library", 2);

	hlog("INIT libraries open: cybergraphics %s, picasso96 %s",
		CyberGfxBase ? "yes" : "NO", P96Base ? "yes" : "no");
	// Read preferences
	hlog("INIT reading preferences");
	PrefsAmigaPreScan(argc, argv);		// CONFIG=<name> must be known before the prefs load
	PrefsInit(NULL, argc, argv);
	PrefsAmigaKeywords(argc, argv);		// ASSISTANT, GADTOOLS (Shell words or tool types; CONFIG= was read before PrefsInit)

	// Tester log: pref "log", the Shell word / tool type LOG, or the file ENV:Amitosh-Log
	{
		// Tester builds always log; ENV:Amitosh-NoLog switches it off. (The pref "log" is
		// not consulted: the settings window saves "log false" into every configuration.)
		bool on = true;
		BPTR l = Lock((STRPTR)"ENV:Amitosh-NoLog", ACCESS_READ);
		if (l) {
			UnLock(l);
			on = false;
		}
		hlog_decide(on);
		hlog("INIT preferences read (screen %s, ramsize %ld, sound %s, agent %ld)",
			PrefsFindString("screen") ? PrefsFindString("screen") : "-",
			(long)PrefsFindInt32("ramsize"),
			PrefsFindString("sound") ? PrefsFindString("sound") : "-",
			(long)PrefsFindBool("agent"));
	}

	// Init system routines
	hlog("INIT SysInit");
	SysInit();
	hlog("INIT SysInit done");

	// One Amitosh at a time: say so before showing a second settings window
	instance_refuse();

	// Show preferences editor
	if (!PrefsFindBool("nogui"))
		if (!PrefsEditor())
			QuitEmulator();

	// Checks before the Mac starts (missing ROM or disk, too little memory, unknown
	// screen mode, ...). The settings window ran them already when Start was pressed.
	hlog("INIT start-up checks");
	if (!PrefsPreStartCheck())
		QuitEmulator();
	hlog("INIT start-up checks passed");

	// One Amitosh at a time: a second start would zero the first one's low memory
	// and hang. A port left behind by a task that is gone (unclean exit) is removed.
	instance_guard();

#ifdef AMITOSH_VIDLOG
	dump_chip_freelist("at start");
#endif
	// Check start of Chip memory (because we need access to 0x0000..0x2000)
	hlog("INIT checking low memory: chip header %08lx, ExecBase %08lx, supervisor stack %08lx",
		(ULONG)FindName(&SysBase->MemList, (UBYTE *) "chip memory"), (ULONG)SysBase, (ULONG)SysBase->SysStkLower);
	if (!low_memory_ready()) {
		ErrorAlert(STR_NO_PREPARE_EMUL_ERR);
		QuitEmulator();
	}
	unlink_low_chip_chunks();
#ifdef AMITOSH_VIDLOG
	dump_chip_freelist("after unlink");
#endif

	// Open timer.device
	hlog("INIT opening timer.device");
	timereq = (struct timerequest *)AllocVec(sizeof(timerequest), MEMF_PUBLIC | MEMF_CLEAR);
	if (timereq == NULL) {
		ErrorAlert(STR_NO_MEM_ERR);
		QuitEmulator();
	}
	if (OpenDevice((UBYTE *) TIMERNAME, UNIT_MICROHZ, (struct IORequest *)timereq, 0)) {
		ErrorAlert(STR_NO_TIMER_DEV_ERR);
		QuitEmulator();
	}
	TimerBase = timereq->tr_node.io_Device;

	// Allocate scratch memory
	hlog("INIT allocating scratch memory");
	ScratchMem = (uint8 *)AllocMem(SCRATCH_MEM_SIZE, MEMF_PUBLIC);
	if (ScratchMem == NULL) {
		ErrorAlert(STR_NO_MEM_ERR);
		QuitEmulator();
	}
	ScratchMem += SCRATCH_MEM_SIZE/2;	// ScratchMem points to middle of block

	// Create area for Mac RAM and ROM (ROM must be higher in memory,
	// so we allocate one big chunk and put the ROM at the top of it)
	RAMSize = PrefsFindInt32("ramsize") & 0xfff00000;	// Round down to 1MB boundary
	if (RAMSize < 1024*1024) {
		WarningAlert(GetString(STR_SMALL_RAM_WARN));
		RAMSize = 1024*1024;
	}
	hlog("INIT allocating Mac RAM, %ld bytes", (long)RAMSize);
	RAMBaseHost = (uint8 *)AllocVec(RAMSize + 0x100000 + CALIB_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
	if (RAMBaseHost == NULL) {
		// the ROM goes behind the RAM, so it has to fit in the same block
		uint32 newRAMSize = (AvailMem(MEMF_LARGEST) - 0x100000 - CALIB_BYTES - 64) & 0xfff00000;
		char xText[120];

		sprintf(xText, GetString(STR_NOT_ENOUGH_MEM_WARN), RAMSize, newRAMSize);

		if (ChoiceAlert(xText, "Use", "Quit") != 1)
			QuitEmulator();

		RAMSize = newRAMSize;
		RAMBaseHost = (uint8 *)AllocVec(RAMSize + 0x100000 + CALIB_BYTES, MEMF_PUBLIC);
		if (RAMBaseHost == NULL) {
			ErrorAlert(STR_NO_MEM_ERR);
			QuitEmulator();
		}
	}
	RAMBaseMac = (uint32)RAMBaseHost;
	hlog("INIT Mac RAM at %08lx, ROM at %08lx, largest free block %ld", (long)RAMBaseHost,
		(long)(RAMBaseHost + RAMSize), (long)AvailMem(MEMF_LARGEST));
	D(bug("Mac RAM starts at %08lx\n", RAMBaseHost));
	ROMBaseHost = RAMBaseHost + RAMSize;
	ROMBaseMac = (uint32)ROMBaseHost;
	D(bug("Mac ROM starts at %08lx\n", ROMBaseHost));

	// Get rom file path from preferences
	const char *rom_path = PrefsFindString("rom");

	// Load Mac ROM
	BPTR rom_fh = Open(rom_path ? (char *)rom_path : (char *)ROM_FILE_NAME, MODE_OLDFILE);
	if (rom_fh == 0) {
		ErrorAlert(STR_NO_ROM_FILE_ERR);
		QuitEmulator();
	}
	hlog("INIT reading ROM %s", rom_path ? rom_path : ROM_FILE_NAME);
	printf(GetString(STR_READING_ROM_FILE));
	Seek(rom_fh, 0, OFFSET_END);
	ROMSize = Seek(rom_fh, 0, OFFSET_CURRENT);
	if (ROMSize != 512*1024 && ROMSize != 1024*1024) {
		ErrorAlert(STR_ROM_SIZE_ERR);
		Close(rom_fh);
		QuitEmulator();
	}
	Seek(rom_fh, 0, OFFSET_BEGINNING);
	if (Read(rom_fh, ROMBaseHost, ROMSize) != ROMSize) {
		ErrorAlert(STR_ROM_FILE_READ_ERR);
		Close(rom_fh);
		QuitEmulator();
	}
	Close(rom_fh);		// or the file stays locked until the Amiga restarts

	CalibInit(RAMBaseHost + RAMSize + 0x100000);	// pref profile
	CalibPhase("early (before the Mac memory setup)");

	// Set CPU and FPU type
	UWORD attn = SysBase->AttnFlags;
	CPUType = attn & AFF_68040 ? 4 : (attn & AFF_68030 ? 3 : 2);
	CPUIs68060 = attn & AFF_68060;
	FPUType = attn & AFF_68881 ? 1 : 0;

	// 68020/030: an F-line word starts a coprocessor cycle, keep $71xx there
	EmulOpQuiet = CPUType >= 4 && !PrefsFindBool("oldemulops");
	hlog("INIT EmulOps as %s", EmulOpQuiet ? "F-line words ($FE40-$FE83)" : "$71xx words");

	SuperPrepare();		// pref supervisor: decides whether the ROM gets patched for it

	// Initialize everything
	hlog("INIT ROM loaded, %ld bytes; cpu attn %lx; InitAll", (long)ROMSize, (ULONG)attn);
	if (!InitAll(NULL)) {
		hlog("INIT InitAll FAILED");
		QuitEmulator();
	}
	hlog("INIT InitAll done");
	agent_init();
	hlog("INIT agent_init done");
	AppDropInit();		// pref appdrop: drag and drop from Workbench (needs the prefs of agent_init)

	// Move VBR away from 0 if neccessary
	hlog("INIT MoveVBR");
	MoveVBR();

	// On 68060, disable Super Bypass mode because of a CPU bug that is triggered by MacOS 8
	if (CPUIs68060)
		DisableSuperBypass();

	// On 68060, emulate CAS2 here (see asm_support.asm); Mac OS 8's Shared Library Manager uses it
	if (CPUIs68060)
		install_cas2_hook();

	if (CPUType >= 4)
		emulop_test();

	// The Mac owns address 4: keep exec's pointer there (Mac OS 8.1 Setup Assistant)
	install_abs4_guard();

	hlog("INIT clearing low memory, installing handlers");
	memset((UBYTE *) 8, 0, 0x2000-8);

	// Install trap handler
	EmulatedSR = 0x2700;
	OldTrapHandler = MainTask->tc_TrapCode;
	MainTask->tc_TrapCode = (APTR)TrapHandlerAsm;

	// Direct A-line vector (VBR is off address 0 since MoveVBR)
	if (PrefsFindInt32("alinetest") > 0)
		aline_test(PrefsFindInt32("alinetest"));
#ifndef AMITOSH_TRACE		// the trace build has to see every trap
	if (PrefsFindBool("directaline"))
		install_aline_hook();
#endif
	SuperInstall();		// on top of the A-line vector

	// Allocate signal for interrupt emulation and install exception handler
	IRQSig = AllocSignal(-1);
	IRQSigMask = 1 << IRQSig;
	IdleSig = AllocSignal(-1);
	IdleSigMask = IdleSig >= 0 ? 1UL << IdleSig : 0;
	OldExceptionHandler = MainTask->tc_ExceptCode;
	MainTask->tc_ExceptCode = (APTR)ExceptionHandlerAsm;
	SetExcept(SIGBREAKF_CTRL_C | IRQSigMask, SIGBREAKF_CTRL_C | IRQSigMask);

	// nestirq needs the mask restored after Execute68k: host code would
	// otherwise be open to Mac interrupt code
	IrqHold = PrefsFindBool("irqhold") || PrefsFindBool("nestirq");

	// Disk image I/O in its own process (pref diskthread); without it, as before
	if (PrefsFindBool("diskthread")) {
		bool ok = SysStartDiskThread();
		hlog("INIT disk I/O process %s", ok ? "started" : "NOT started, disk I/O stays in the emulation task");
	}

	// Start XPRAM watchdog process
	hlog("INIT starting XPRAM watchdog and 60Hz tick processes");
	xpram_proc = CreateNewProcTags(
		NP_Entry, (ULONG)xpram_func,
		NP_Name, (ULONG)"Basilisk II XPRAM Watchdog",
		NP_Priority, 0,
		TAG_END
	);

	// Start 60Hz process
	tick_proc = CreateNewProcTags(
		NP_Entry, (ULONG)tick_func,
		NP_Name, (ULONG)"Basilisk II 60Hz",
		NP_Priority, 5,
		TAG_END
	);

	ProfileStart();		// pref profile

	// Set task priority to -1 so we don't use all processing time
	SetTaskPri(MainTask, -1);

	WriteMacInt32(0xbff, 0);	// MacsBugFlags

	CalibPhase("before start (after the setup)");

	// Swap stack to Mac RAM area (no DOS calls, so no hlog, from this task after this point)
	hlog("INIT swapping stack and starting the ROM (last line from the emulation task)");
	stack_swap.stk_Lower = RAMBaseHost;
	stack_swap.stk_Upper = (ULONG)RAMBaseHost + RAMSize;
	stack_swap.stk_Pointer = RAMBaseHost + 0x8000;
	StackSwap(&stack_swap);
	stack_swapped = true;

	SuperGo();
	if (SuperOn)		// no task exceptions for a task in supervisor mode
		SetExcept(0, SIGBREAKF_CTRL_C | IRQSigMask);
	else
		NestIrq = PrefsFindBool("nestirq");

#ifdef AMITOSH_TRACE
	trace_init();
#endif

	// Jump to ROM boot routine
	Start680x0();

	QuitEmulator();
	return 0;
}

void Start680x0(void)
{
	if (SuperOn)
		SuperStart((uint32)ROMBaseHost + 0x2a);		// does not return
	typedef void (*rom_func)(void);
	rom_func fp = (rom_func)(ROMBaseHost + 0x2a);
	fp();
}


/*
 *  Quit emulator (__saveds because it might be called from an exception)
 */

// Assembly entry point
void __saveds quit_emulator(void)
{
	QuitEmulator();
}


/*
 *  Keep the Amiga's allocator out of the Mac's low memory.
 *
 *  Prepare Amitosh moves the Chip memory header up to $2000 or $4000 but leaves its lower
 *  bound at $1000 (the 68040.library needs that), so blocks the system
 *  allocated in $1000..$2000 before PrepareEmul ran can be freed later and
 *  turn into free chunks inside the Mac's low-memory globals. The Mac then
 *  overwrites the head of the free list, and the next AllocMem/FreeMem of any
 *  task (Workbench, amiagent, a screen grab) crashes the machine. Unlink every
 *  free chunk below $2000. Chunks are sorted, so only the first few matter.
 */
static void unlink_low_chip_chunks(void)
{
	Forbid();
	struct MemHeader *mh = (struct MemHeader *)FindName(&SysBase->MemList, (UBYTE *)"chip memory");
	if (mh && (ULONG)mh >= 0x2000) {
		struct MemChunk **pp = &mh->mh_First;
		while (*pp && (ULONG)*pp < 0x2000) {
			struct MemChunk *c = *pp;
			mh->mh_Free -= c->mc_Bytes;
			*pp = c->mc_Next;
		}
	}
	Permit();
}

/*
 *  Diagnostics for the hang at quit seen with the PrepareEmul reservation: log
 *  whether the Chip memory list is sound. DOS-safe context only. Silent while
 *  it is sound, except for "QUIT" and "PRESENTER" calls.
 */
void ChipListCheck(const char *when)
{
	int bad = -1;
	ULONG hdr = 0, first = 0, free = 0;
	Forbid();
	struct MemHeader *mh = (struct MemHeader *)FindName(&SysBase->MemList, (UBYTE *)"chip memory");
	if (mh) {
		hdr = (ULONG)mh;
		first = (ULONG)mh->mh_First;
		free = mh->mh_Free;
		bad = cc_check((const struct cc_chunk *)mh->mh_First, (const char *)mh->mh_Lower,
			(const char *)mh->mh_Upper, mh->mh_Free);
	}
	Permit();
	if (bad || strncmp(when, "WARNING", 7))
		hlog("%s: chip memory list %s (code %ld, header %08lx, first %08lx, free %lu)", when,
			bad ? "DAMAGED" : "sound", (long)bad, hdr, first, free);
}

#ifdef AMITOSH_VIDLOG
extern "C" void dump_chip_freelist(const char *tag)
{
	struct MemHeader *mh = (struct MemHeader *)FindName(&SysBase->MemList, (UBYTE *)"chip memory");
	if (!mh) { kvlog("FREELIST %s: no chip header\n", tag); return; }
	kvlog("FREELIST %s: hdr %lx lower %lx upper %lx free %ld first %lx\n", tag, (ULONG)mh, (ULONG)mh->mh_Lower, (ULONG)mh->mh_Upper, (long)mh->mh_Free, (ULONG)mh->mh_First);
	struct MemChunk *c = mh->mh_First;
	for (int i = 0; c && i < 12; i++) {
		kvlog("  chunk %lx bytes %ld next %lx\n", (ULONG)c, (long)c->mc_Bytes, (ULONG)c->mc_Next);
		if ((ULONG)c < (ULONG)mh->mh_Lower || (ULONG)c >= (ULONG)mh->mh_Upper) { kvlog("  BAD chunk pointer\n"); break; }
		c = c->mc_Next;
	}
}
#endif

/*
 *  A process of ours that we stopped waiting for (serial_amiga.cpp) still runs code
 *  of this program. When we return, the Shell (or Workbench) unloads the program and
 *  that process would run in freed memory. So the seglist is taken away from the
 *  loader and left in memory on purpose: a known leak instead of a crash.
 *  Main task, at the quit, with DOS usable.
 */
extern "C" struct WBStartup *_WBenchMsg;	// libnix startup code

void KeepCodeResident(const char *why)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	struct CommandLineInterface *cli = (struct CommandLineInterface *)BADDR(me->pr_CLI);
	BPTR seg = 0;
	const char *from = "nobody";
	if (cli && cli->cli_Module) {
		seg = cli->cli_Module;
		cli->cli_Module = 0;		// the Shell does not UnLoadSeg() what it does not see
		from = "Shell";
	} else if (_WBenchMsg && _WBenchMsg->sm_Segment) {
		seg = _WBenchMsg->sm_Segment;
		_WBenchMsg->sm_Segment = 0;	// Workbench unloads sm_Segment when it gets the message back
		from = "Workbench";
	}
	if (!seg) {
		hlog("WARNING QUIT %s: program code could NOT be kept in memory (no seglist found); a crash may follow", why);
		return;
	}
	ULONG bytes = 0;
	for (BPTR s = seg; s; s = *(BPTR *)BADDR(s))
		bytes += ((ULONG *)BADDR(s))[-1];
	hlog("WARNING QUIT %s: program code kept in memory on purpose (taken from the %s, seglist %lx, %ld bytes leaked until reboot)",
		why, from, (ULONG)seg, (long)bytes);
}

void QuitEmulator(void)
{
	// Called from the Ctrl-C exception handler this runs on the Mac's own stack, whose
	// stack pointer can be anywhere in Mac RAM. Anything that needs real stack depth (DOS
	// calls: agent_exit deletes the marker file and closes the log) waits until the
	// stack is back, otherwise it can overwrite Mac data and, rarely, reset the machine.
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT QuitEmulator entered, stack_swapped %ld\n", (long)stack_swapped);
#endif
	// A late fallback Ctrl-C from tick_func must not enter here a second time
	SetExcept(0, SIGBREAKF_CTRL_C | IRQSigMask);
	SuperStop();		// from here on Mac code (if any) runs in user mode
	if (!stack_swapped)
		hlog("QUIT QuitEmulator() entered");
#ifdef AMITOSH_VIDLOG
	kvlog("QUIT entered\n");
#ifdef AMITOSH_RINGONLY
	if (abff_pc) {
		vlog("ABFF pc %lx d0 %lx d1 %lx a0 %lx a1 %lx\n", abff_pc, abff_regs[0], abff_regs[1], abff_regs[2], abff_regs[3]);
		for (int i = 0; i < 48; i += 4)
			vlog("ABFFCODE %lx %lx %lx %lx\n", abff_code[i], abff_code[i+1], abff_code[i+2], abff_code[i+3]);
	}
	for (uint32 i = ring2_n > 512 ? ring2_n - 512 : 0; i < ring2_n; i++) {
		const ring2_ent *e = &ring2[i & 511];
		vlog("R2 %lx pc %lx d0 %lx x %lx [%s] [%s]\n", e->op, e->pc, e->d0, e->extra, e->s1, e->s2);
	}
	for (uint32 i = exc_ring_n > 512 ? exc_ring_n - 512 : 0; i < exc_ring_n; i++)
		vlog("EXC v%ld pc %lx op %lx code %lx\n", exc_ring[i & 511][0], exc_ring[i & 511][1], exc_ring[i & 511][2], exc_ring[i & 511][3]);
#endif
#endif
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT stopping 60Hz\n");
#endif
	// Stop 60Hz process
	if (tick_proc) {
		SetSignal(0, SIGF_SINGLE);
		tick_proc_active = false;
		Wait(SIGF_SINGLE);
	}

#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT stopping xpram\n");
#endif
	// Stop XPRAM watchdog process
	if (xpram_proc) {
		SetSignal(0, SIGF_SINGLE);
		xpram_proc_active = false;
		Wait(SIGF_SINGLE);
	}

	// Restore stack
	if (stack_swapped) {
		stack_swapped = false;
		StackSwap(&stack_swap);
	}
	TimerHostStop();					// before the interrupt signal is freed
	ProfileStop();
	CalibExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT mark 1\n");
#endif

	SetSignal(0, SIGBREAKF_CTRL_C);		// or the C library's break check ends the cleanup
	hlog_flush_deferred();				// lines from Mac context, now that DOS is safe
	ChipListCheck("QUIT stack restored");
	agent_exit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT agent_exit done\n");
#endif

	// Remove exception handler
	if (IRQSig >= 0) {
		SetExcept(0, SIGBREAKF_CTRL_C | IRQSigMask);
		MainTask->tc_ExceptCode = OldExceptionHandler;
		FreeSignal(IRQSig);
	}
	if (IdleSig >= 0) {
		FreeSignal(IdleSig);
		IdleSig = -1;
		IdleSigMask = 0;
	}

	// Remove the direct A-line vector, then the trap handler
	SuperRemove();
	remove_aline_hook();
	MainTask->tc_TrapCode = OldTrapHandler;
	remove_abs4_guard();
	hlog("QUIT handlers removed, closing down");
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT handlers removed\n");
#endif
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT mark 2\n");
#endif

#ifdef AMITOSH_VIDLOG
	dump_chip_freelist("before ExitAll");
#endif
	// Deinitialize everything
	remove_cas2_hook();
	ExitAll();
	ChipListCheck("QUIT drivers closed");
	AppDropExit();		// after the presenter process (in ExitAll) stopped sending it drops
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT ExitAll done\n");
#endif
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT mark 3\n");
#endif

	// Delete RAM/ROM area
	if (RAMBaseHost)
		FreeVec(RAMBaseHost);

	// Delete scratch memory area
	if (ScratchMem)
		FreeMem((void *)(ScratchMem - SCRATCH_MEM_SIZE/2), SCRATCH_MEM_SIZE);


#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT RAM/scratch freed\n");
#endif
	ChipListCheck("QUIT Mac memory freed");

	// Close timer.device
	if (TimerBase)
		CloseDevice((struct IORequest *)timereq);
	if (timereq)
		FreeVec(timereq);

	// Exit system routines
	SysExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT SysExit done\n");
#endif

	// Exit preferences
	PrefsExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT PrefsExit done\n");
#endif
	instance_release();
	hlog("QUIT done");

#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT closing libraries\n");
#endif
	// Close libraries
	if (CyberGfxBase)
		CloseLibrary(CyberGfxBase);
	if (P96Base)
		CloseLibrary(P96Base);
	if (AslBase)
		CloseLibrary(AslBase);
	if (IFFParseBase)
		CloseLibrary(IFFParseBase);
	if (GadToolsBase)
		CloseLibrary(GadToolsBase);
	if (IntuitionBase)
		CloseLibrary((struct Library *)IntuitionBase);
	if (GfxBase)
		CloseLibrary(GfxBase);

#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("QUIT exit(0)\n");
#endif
	exit(0);
}


/*
 *  Code was patched, flush caches if neccessary (i.e. when using a real 680x0
 *  or a dynamically recompiling emulator)
 */

void FlushCodeCache(void *start, uint32 size)
{
	CacheClearE(start, size, CACRF_ClearI | CACRF_ClearD);
}


/*
 *  Mutexes
 */

struct B2_mutex {
	int dummy;	//!!
};

B2_mutex *B2_create_mutex(void)
{
	return new B2_mutex;
}

void B2_lock_mutex(B2_mutex *mutex)
{
}

void B2_unlock_mutex(B2_mutex *mutex)
{
}

void B2_delete_mutex(B2_mutex *mutex)
{
	delete mutex;
}


/*
 *  Interrupt flags (must be handled atomically!)
 */

uint32 InterruptFlags;

void SetInterruptFlag(uint32 flag)
{
	AtomicOr(&InterruptFlags, flag);
}

void ClearInterruptFlag(uint32 flag)
{
	AtomicAnd(&InterruptFlags, ~flag);
}

void TriggerInterrupt(void)
{
	agent_irqs++;
	if (ProfOn)
		prof_trigger();
	Signal(MainTask, IRQSigMask | IdleSigMask);
}

uint16 NestIrqPref(void)
{
	return NestIrq;
}

void TriggerNMI(void)
{
	if (SuperOn)
		return;
	AsmTriggerNMI();
}


/*
 *  60Hz thread (really 60.15Hz)
 *
 *  Default: this process waits for timer.device and raises the interrupt, one
 *  per run. Pref tickirq: a software interrupt on a PA_SOFTINT port raises it,
 *  and counts the periods that have passed from the E clock; the process only
 *  does the housekeeping.
 */

// Mac Ticks to add in this 60Hz interrupt (EMUL_OP_IRQ). At most one second at
// a time: after a longer stop the rest is lost, as it was before.
uint32 TickAdvance(void)
{
	tick_taken++;
	uint32 n = 1;
	if (tick_soft_on) {
		const ULONG now = tick_periods;
		n = now - tick_done;
		tick_done = now;
		if (n > TICK_MAX_CATCHUP) {
			tick_dropped += n - TICK_MAX_CATCHUP;
			n = TICK_MAX_CATCHUP;
		}
		if (n > 1)
			tick_recovered += n - 1;
	}
	tick_added += n;
	return n;
}

// Called by the presenter process for the tester log
void TickHeartbeat(void)
{
	static ULONG last_e = 0, last_taken = 0, last_added = 0, last_periods = 0;
	struct EClockVal ev;
	const ULONG freq = ReadEClock(&ev);
	const ULONG taken = tick_taken, added = tick_added, periods = tick_periods;
	const ULONG per_ms = freq / 1000;
	const ULONG ms = per_ms ? (ev.ev_lo - last_e) / per_ms : 0;
	if (last_e && ms) {
		// rates in tenths per second
		const ULONG rt = (taken - last_taken) * 10000 / ms;
		const ULONG ra = (added - last_added) * 10000 / ms;
		const ULONG rp = (periods - last_periods) * 10000 / ms;
		hlog("HEARTBEAT tick: %s; interrupts taken %lu.%lu/s, Mac Ticks +%lu.%lu/s, periods %lu.%lu/s; "
			"longest gap: softint %lu ms, tick process %lu ms; recovered %lu, dropped %lu",
			tick_soft_on ? "softint" : "process", rt / 10, rt % 10, ra / 10, ra % 10, rp / 10, rp % 10,
			tick_soft_maxgap / per_ms, tick_task_maxgap / per_ms, tick_recovered, tick_dropped);
	}
	hlog("HEARTBEAT irq: irqhold %ld, deferred in host calls %lu, delivered inside an EmulOp %lu "
		"(%lu in a blocking call), SR left low by Execute68k %lu%s",
		(long)IrqHold, (ULONG)irq_held, (ULONG)irq_nested, (ULONG)irq_inop, (ULONG)irq_srlow,
		SuperOn ? " (supervisor mode: not counted)" : "");
	hlog("HEARTBEAT nest: nestirq %ld, depth now %lu, max %lu",
		(long)NestIrq, (ULONG)nest_depth, (ULONG)irq_depth_max);
	hlog("HEARTBEAT timer: exacttimer %ld, tasks peak %lu, delays under 16 ms %lu, "
		"exact wakeups %lu, refused (table full) %lu",
		(long)TimerHostExact(), (ULONG)tm_peak, (ULONG)tm_short,
		(ULONG)tm_exact_fires, (ULONG)tm_full);
	tick_soft_maxgap = tick_task_maxgap = 0;
	last_e = ev.ev_lo;
	last_taken = taken;
	last_added = added;
	last_periods = periods;
}

// All in the program's own memory: it must not be left behind when we exit
static struct tick_soft {
	struct Interrupt irq;
	struct MsgPort port;
	struct timerequest io;
	struct tickclock clk;
	struct Task *task;			// the tick process, signalled after each interrupt
	ULONG sigmask, last;
	volatile int running, done;
} tsoft;

static void tick_soft_send(tick_soft *st, ULONG micros)
{
	st->io.tr_node.io_Command = TR_ADDREQUEST;
	st->io.tr_time.tv_secs = 0;
	st->io.tr_time.tv_micro = micros;
	SendIO((struct IORequest *)&st->io);
}

// Software interrupt: only interrupt-safe calls (GetMsg, ReadEClock, SendIO to
// timer.device, Signal)
static void tick_soft_handler(register tick_soft *data __asm("a1"))
{
	tick_soft *st = data;
	GetMsg(&st->port);
	if (!st->running) {
		st->done = 1;
		return;
	}
	struct EClockVal ev;
	ReadEClock(&ev);
	const ULONG n = tickclock_advance(&st->clk, ev.ev_lo);
	tick_soft_send(st, tickclock_delay_us(&st->clk, ev.ev_lo));
	if (n) {
		if (ev.ev_lo - st->last > tick_soft_maxgap)
			tick_soft_maxgap = ev.ev_lo - st->last;
		st->last = ev.ev_lo;
		tick_periods += n;
		tick_beats++;
		SetInterruptFlag(INTFLAG_60HZ);
		TriggerInterrupt();
		Signal(st->task, st->sigmask);
	}
}

// From the tick process
static bool tick_soft_start(BYTE sigbit)
{
	memset(&tsoft, 0, sizeof(tsoft));
	tsoft.irq.is_Node.ln_Type = NT_INTERRUPT;
	tsoft.irq.is_Node.ln_Pri = 0;
	tsoft.irq.is_Node.ln_Name = (char *)"Amitosh 60Hz";
	tsoft.irq.is_Data = &tsoft;
	tsoft.irq.is_Code = (void (*)())tick_soft_handler;
	tsoft.port.mp_Node.ln_Type = NT_MSGPORT;
	tsoft.port.mp_Flags = PA_SOFTINT;
	tsoft.port.mp_SigTask = (struct Task *)&tsoft.irq;
	struct List *l = &tsoft.port.mp_MsgList;		// NewList()
	l->lh_Head = (struct Node *)&l->lh_Tail;
	l->lh_Tail = NULL;
	l->lh_TailPred = (struct Node *)&l->lh_Head;
	tsoft.io.tr_node.io_Message.mn_ReplyPort = &tsoft.port;
	tsoft.io.tr_node.io_Message.mn_Length = sizeof(struct timerequest);
	tsoft.task = FindTask(NULL);
	tsoft.sigmask = 1UL << sigbit;
	if (OpenDevice((UBYTE *)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)&tsoft.io, 0))
		return false;
	struct EClockVal ev;
	const ULONG freq = ReadEClock(&ev);
	tickclock_init(&tsoft.clk, freq, ev.ev_lo);
	tsoft.last = ev.ev_lo;
	tsoft.running = 1;
	tick_soft_on = true;
	tick_soft_send(&tsoft, TICK_MICROS);
	return true;
}

static void tick_soft_stop(void)
{
	tsoft.running = 0;
	while (!tsoft.done)		// the request in flight comes back within one period
		Delay(1);
	CloseDevice((struct IORequest *)&tsoft.io);
	tick_soft_on = false;
}

static __saveds void tick_func(void)
{
	int tick_counter = 0;
	bool no_timer = false;
	struct MsgPort *timer_port = NULL;
	struct timerequest *timer_io = NULL;
	ULONG timer_mask = 0;
	BYTE soft_sig = -1;
	bool soft = false;
	ULONG seen = 0, last_run = 0;

	if (PrefsFindBool("tickirq")) {
		soft_sig = AllocSignal(-1);
		soft = soft_sig >= 0 && tick_soft_start(soft_sig);
		hlog("TICK tickirq: %s", soft ? "60 Hz from a timer.device software interrupt"
			: "software interrupt NOT started, using the tick process");
	}

	// Start 60Hz timer
	if (!soft)
		timer_port = CreateMsgPort();
	if (timer_port) {
		timer_io = (struct timerequest *)CreateIORequest(timer_port, sizeof(struct timerequest));
		if (timer_io) {
			if (!OpenDevice((UBYTE *) TIMERNAME, UNIT_MICROHZ, (struct IORequest *)timer_io, 0)) {
				timer_mask = 1 << timer_port->mp_SigBit;
				timer_io->tr_node.io_Command = TR_ADDREQUEST;
				timer_io->tr_time.tv_secs = 0;
				timer_io->tr_time.tv_micro = TICK_MICROS;
				SendIO((struct IORequest *)timer_io);
			}
		}
	}

	if (!soft && !timer_mask) {
		// No timer.device request: Wait(0) would sleep for ever and the Mac would
		// never get an interrupt. Fall back to 50 Hz from dos.library's Delay().
		no_timer = true;
		hlog("TICK timer.device not available: polling with Delay (50 Hz)");
	}

	while (tick_proc_active) {
		ULONG n = 1;		// 60Hz periods covered by this run

		if (soft) {
			Wait(tsoft.sigmask);
			n = tick_periods - seen;
			seen += n;
			if (n == 0)
				continue;
		} else {
			if (no_timer) {
				Delay(1);
			} else {
				// Wait for timer tick
				Wait(timer_mask);
				if (!GetMsg(timer_port))	// off the port before it is sent again
					continue;

				// Restart timer
				timer_io->tr_node.io_Command = TR_ADDREQUEST;
				timer_io->tr_time.tv_secs = 0;
				timer_io->tr_time.tv_micro = TICK_MICROS;
				SendIO((struct IORequest *)timer_io);
			}
			tick_beats++;
			tick_periods++;
		}
		{
			struct EClockVal ev;
			ReadEClock(&ev);
			if (last_run && ev.ev_lo - last_run > tick_task_maxgap)
				tick_task_maxgap = ev.ev_lo - last_run;
			last_run = ev.ev_lo;
		}

		// Pseudo Mac 1Hz interrupt, update local time
		const int before = tick_counter;
		tick_counter += n;
		if (tick_counter > 60) {
			tick_counter = 0;
			WriteMacInt32(0x20c, TimerDateTime());
			agent_tick();
			SetInterruptFlag(INTFLAG_1HZ);
#ifdef AMITOSH_TRACE
			{
				static uint32 beats = 0;
				kprintf("beat %ld ticks %08lx\n", ++beats, *(volatile uint32 *)0x16a);
			}
#endif
			TriggerInterrupt();
		}

		if (before < 15 && tick_counter >= 15)
			unlink_low_chip_chunks();		// a late FreeMem into the Mac's low memory
#ifdef AMITOSH_VIDLOG
		if (tick_counter == 30 || tick_counter == 0) {
			ULONG st, wr, rd, un;
			static ULONG last_wr = 0xffffffff, last_rd = 0xffffffff;
			audio_stats(&st, &wr, &rd, &un);
			if (wr != last_wr || rd != last_rd || last_wr == 0xffffffff) {
				vlog("AUDIO state %lx produced %ld consumed %ld underruns %ld\n", (long)st, (long)wr, (long)rd, (long)un);
				last_wr = wr; last_rd = rd;
			}
		}
#endif
		// Ctrl-C (or the "runsecs" test timeout) asks for a clean quit; the
		// emulation task acts on it in its next interrupt
		{
			static uint32 total_ticks = 0;
			static int32 run_secs = -1;
			if (run_secs < 0)
				run_secs = PrefsFindInt32("runsecs");
			total_ticks += n;
			static uint32 quit_tick = 0, force_tick = 0;
			if (quit_tick == 0 && (amiga_quit_request || (MainTask->tc_SigRecvd & SIGBREAKF_CTRL_C) || (run_secs > 0 && total_ticks > (uint32)run_secs * 60))) {
				// Ask for a clean quit in the emulation task's next interrupt
				quit_tick = force_tick = total_ticks;
				amiga_quit_request = 1;
#ifdef AMITOSH_VIDLOG
				kvlog("TICK quit requested after %ld ticks\n", (long)total_ticks);
#endif
			} else if (quit_tick && total_ticks - force_tick >= 180 && tick_proc_active) {
				force_tick = total_ticks;
				// The Mac did not take the interrupt in 3 s (it is hung with interrupts
				// masked): quit through the Ctrl-C exception instead. Repeated, because
				// the exception handler ignores it while a DOS packet has just arrived
#ifdef AMITOSH_VIDLOG
				kvlog("TICK quit not acted on, sending Ctrl-C\n");
#endif
				if (!SuperForceQuit())		// supervisor mode: through ExitIntr instead
					Signal(MainTask, SIGBREAKF_CTRL_C);
			}
		}

		// Trigger 60Hz interrupt
		if (!soft) {
			SetInterruptFlag(INTFLAG_60HZ);
			TriggerInterrupt();
		}
	}

	if (soft)
		tick_soft_stop();
	if (soft_sig >= 0)
		FreeSignal(soft_sig);

	// Stop timer
	if (timer_io) {
		if (timer_mask) {
			if (!CheckIO((struct IORequest *)timer_io))
				AbortIO((struct IORequest *)timer_io);
			WaitIO((struct IORequest *)timer_io);
			CloseDevice((struct IORequest *)timer_io);
		}
		DeleteIORequest(timer_io);
	}
	if (timer_port)
		DeleteMsgPort(timer_port);

	// Main task asked for termination, send signal
	Forbid();
	Signal(MainTask, SIGF_SINGLE);
}


/*
 *  XPRAM watchdog thread (saves XPRAM every minute)
 */

static __saveds void xpram_func(void)
{
	uint8 last_xpram[XPRAM_SIZE];
	memcpy(last_xpram, XPRAM, XPRAM_SIZE);

	while (xpram_proc_active) {
		for (int i=0; i<60 && xpram_proc_active; i++)
			Delay(50);		// Only wait 1 second so we quit promptly when xpram_proc_active becomes false
		if (memcmp(last_xpram, XPRAM, XPRAM_SIZE)) {
			memcpy(last_xpram, XPRAM, XPRAM_SIZE);
			SaveXPRAM();
		}
	}

	// Main task asked for termination, send signal
	Forbid();
	Signal(MainTask, SIGF_SINGLE);
}


/*
 *  Display error alert
 */

void ErrorAlert(const char *text)
{
	if (!stack_swapped)
		hlog("ERROR requester (window %lx): %s", (ULONG)alert_window(), text);
	if (PrefsFindBool("nogui")) {
		printf(GetString(STR_SHELL_ERROR_PREFIX), text);
		return;
	}
	EasyStruct req;
	req.es_StructSize = sizeof(EasyStruct);
	req.es_Flags = 0;
	req.es_Title = (UBYTE *)GetString(STR_ERROR_ALERT_TITLE);
	req.es_TextFormat = (UBYTE *)GetString(STR_GUI_ERROR_PREFIX);
	req.es_GadgetFormat = (UBYTE *)GetString(STR_QUIT_BUTTON);
	char wrapped[1100];
	text_wrap(text, wrapped, sizeof(wrapped), 64);
	EasyRequest(alert_window(), &req, NULL, (ULONG)wrapped);
}


/*
 *  Display warning alert
 */

void WarningAlert(const char *text)
{
	if (!stack_swapped)
		hlog("WARNING requester: %s", text);
	if (PrefsFindBool("nogui")) {
		printf(GetString(STR_SHELL_WARNING_PREFIX), text);
		return;
	}
	EasyStruct req;
	req.es_StructSize = sizeof(EasyStruct);
	req.es_Flags = 0;
	req.es_Title = (UBYTE *)GetString(STR_WARNING_ALERT_TITLE);
	req.es_TextFormat = (UBYTE *)GetString(STR_GUI_WARNING_PREFIX);
	req.es_GadgetFormat = (UBYTE *)GetString(STR_OK_BUTTON);
	char wrapped[1100];
	text_wrap(text, wrapped, sizeof(wrapped), 64);
	EasyRequest(alert_window(), &req, NULL, (ULONG)wrapped);
}


/*
 *  Display choice alert
 */

bool ChoiceAlert(const char *text, const char *pos, const char *neg)
{
	char str[256];
	sprintf(str, "%s|%s", pos, neg);
	EasyStruct req;
	req.es_StructSize = sizeof(EasyStruct);
	req.es_Flags = 0;
	req.es_Title = (UBYTE *)GetString(STR_WARNING_ALERT_TITLE);
	req.es_TextFormat = (UBYTE *)GetString(STR_GUI_WARNING_PREFIX);
	req.es_GadgetFormat = (UBYTE *)str;
	char wrapped[1100];
	text_wrap(text, wrapped, sizeof(wrapped), 64);
	return EasyRequest(alert_window(), &req, NULL, (ULONG)wrapped);
}


/*
 *  Illegal Instruction and Privilege Violation trap handlers
 */

struct trap_regs {	// This must match the layout of M68kRegisters
	uint32 d[8];
	uint32 a[8];
	uint16 sr;
	uint32 pc;
};

#ifdef AMITOSH_TRACE
/*
 *  Serial breadcrumbs: they still arrive when AmigaOS itself has stopped.
 *  Watches the two things the Mac could trample: AbsExecBase and the header
 *  of the Chip memory list.
 */

static uint32 trace_exec, trace_hdr[6];

static void trace_snapshot(uint32 *h)
{
	// $2000 (PrepareEmul) or $4000 (ReserveLow)
	static const volatile uint32 *c;
	if (!c)
		c = (const volatile uint32 *)FindName(&SysBase->MemList, (UBYTE *)"chip memory");
	h[0] = c[0]; h[1] = c[1]; h[2] = c[2]; h[3] = c[3] & 0xffffff00;	// succ, pred, type/pri/name
	h[4] = c[5]; h[5] = c[6];											// lower, upper
}

static void trace_init(void)
{
	*(volatile uint16 *)0xdff032 = 1;	// SERPER: as fast as it goes
	trace_exec = *(volatile uint32 *)4;
	trace_snapshot(trace_hdr);
	kprintf("\nTRACE start exec %08lx rom %08lx ram %08lx chip %08lx %08lx %08lx %08lx %08lx %08lx\n",
		trace_exec, ROMBaseMac, RAMBaseMac, trace_hdr[0], trace_hdr[1], trace_hdr[2], trace_hdr[3], trace_hdr[4], trace_hdr[5]);
}

static void trace_check(const char *where, uint32 pc)
{
	static bool reported_exec = false, reported_chip = false;
	uint32 h[6];
	if (!reported_exec && *(volatile uint32 *)4 != trace_exec) {
		reported_exec = true;
		kprintf("!!! AbsExecBase changed to %08lx (%s pc %08lx)\n", *(volatile uint32 *)4, where, pc);
	}
	trace_snapshot(h);
	for (int i = 0; i < 6; i++)
		if (!reported_chip && h[i] != trace_hdr[i]) {
			reported_chip = true;
			kprintf("!!! Chip MemHeader field %ld changed %08lx -> %08lx (%s pc %08lx)\n", (long)i, trace_hdr[i], h[i], where, pc);
		}
}

/* Every exception except the 71xx opcodes, called in supervisor mode */
extern "C" void TraceTrap(uint32 *frame)
{
	uint32 vector = frame[0];
	const uint16 *f = (const uint16 *)(frame + 1);
	uint32 pc = ((uint32)f[1] << 16) | f[2];
	uint32 op = (pc & 1) ? 0 : *(const uint16 *)pc;
	if ((vector == 4 && (op & 0xff00) == 0x7100) || (vector == 11 && emulop_decode(op) != op))
		return;
#ifdef AMITOSH_RINGONLY
	/* Remember the last exceptions in memory; dumped to the log at quit. */
#ifdef AMITOSH_RING8
	if (vector == 4 && pc < 0x100 && !exc_frozen) {		// jump into low memory: dump the history to the serial line
		exc_frozen = 1;
		for (uint32 i = exc_ring_n > 512 ? exc_ring_n - 512 : 0; i < exc_ring_n; i++)
			kprintf("RING v%ld pc %lx op %lx code %lx\n", exc_ring[i & 511][0], exc_ring[i & 511][1], exc_ring[i & 511][2], exc_ring[i & 511][3]);
		{
			uint32 lp = exc_ring[(exc_ring_n - 1) & 511][1];
			const uint32 *c = (const uint32 *)((lp & ~3) - 64);
			for (int i = 0; i < 48; i += 4)
				kprintf("RCODE@%lx: %lx %lx %lx %lx\n", (uint32)(c + i), c[i], c[i+1], c[i+2], c[i+3]);
			{
				const uint32 *c2 = (const uint32 *)0x4125A700;	// debug: callee of the last call before the crash
				for (int i = 0; i < 128; i += 4)
					kprintf("RCODE2@%lx: %lx %lx %lx %lx\n", (uint32)(c2 + i), c2[i], c2[i+1], c2[i+2], c2[i+3]);
			}
			const uint32 *usp;
			__asm__ volatile ("move.l %%usp,%0" : "=a" (usp));
			for (int i = 0; i < 24; i += 4)
				kprintf("RSTK %lx %lx %lx %lx\n", usp[i], usp[i+1], usp[i+2], usp[i+3]);
			{
				const uint16 *w = (const uint16 *)(((uint32)usp & ~1) - 32);
				for (int i = 0; i < 32; i += 8)
					kprintf("RSTKW@%lx: %lx %lx %lx %lx %lx %lx %lx %lx\n", (uint32)(w + i), (uint32)w[i], (uint32)w[i+1], (uint32)w[i+2], (uint32)w[i+3], (uint32)w[i+4], (uint32)w[i+5], (uint32)w[i+6], (uint32)w[i+7]);
				kprintf("RUSP %lx\n", (uint32)usp);
			}
			kprintf("RSR emulated %lx frame sr %lx pc %lx\n", (uint32)EmulatedSR, (uint32)f[0], pc);
		}
		kprintf("RVEC 60: %lx %lx %lx %lx  58: %lx %lx 28: %lx 2c %lx\n", *(const uint32 *)0x60, *(const uint32 *)0x64, *(const uint32 *)0x68, *(const uint32 *)0x6c, *(const uint32 *)0x58, *(const uint32 *)0x5c, *(const uint32 *)0x28, *(const uint32 *)0x2c);
		{
			const uint32 *c3 = (const uint32 *)0x411ABF00;
			kprintf("RSLOT %lx %lx %lx %lx / %lx %lx %lx %lx\n", c3[0], c3[1], c3[2], c3[3], c3[4], c3[5], c3[6], c3[7]);
			uint32 tgt = *(const uint32 *)0x411ABF0A;
			kprintf("RSLOT target %lx\n", tgt);
			if (tgt > 0x1000 && tgt < 0x7fffffff && !(tgt & 1)) {
				const uint32 *c4 = (const uint32 *)(tgt & ~3);
				for (int i = 0; i < 32; i += 4)
					kprintf("RTGT@%lx: %lx %lx %lx %lx\n", (uint32)(c4 + i), c4[i], c4[i+1], c4[i+2], c4[i+3]);
			}
			const uint32 *c5 = (const uint32 *)0x4125AA60;
			for (int i = 0; i < 16; i += 4)
				kprintf("RLDR@%lx: %lx %lx %lx %lx\n", (uint32)(c5 + i), c5[i], c5[i+1], c5[i+2], c5[i+3]);
		}
		if (cas2_blob) kprintf("RCAS2 mine %lx other %lx task %lx\n", *(volatile uint32 *)(cas2_blob + 16), *(volatile uint32 *)(cas2_blob + 20), *(volatile uint32 *)(cas2_blob + 8));
		kprintf("RING END, vec28 %lx m6F4 %lx\n", *(const uint32 *)0x28, *(const uint32 *)0x6f4);
	}
	if (!exc_frozen) {
#else
	if (vector != 8 && !exc_frozen) {
#endif
		exc_ring[exc_ring_n & 511][0] = vector;
		exc_ring[exc_ring_n & 511][1] = pc;
		exc_ring[exc_ring_n & 511][2] = op;
		exc_ring[exc_ring_n & 511][3] = *(const uint32 *)(pc & ~1);
		if (vector == 9) {
			const uint32 *usp9;
			__asm__ volatile ("move.l %%usp,%0" : "=a" (usp9));
			exc_ring[exc_ring_n & 511][3] = (uint32)usp9;		// trace: the user stack pointer instead of the code
		}
		exc_ring_n++;
		if (vector == 10 && (op & 0xf800) == 0xa000) {
			const uint32 *rg = frame - 4;		// d0 d1 a0 a1
			uint32 num = op & 0xff;
			ring2_ent *e = &ring2[ring2_n & 511];
			e->op = op; e->pc = pc; e->d0 = rg[0]; e->extra = 0; e->s1[0] = 0; e->s2[0] = 0;
			if (num <= 0x0f || num == 0x60) {		// file manager: ioNamePtr, vref, refnum, permission
				if (mac_ptr_ok(rg[2])) {
					const uint8 *pb = (const uint8 *)rg[2];
					ring2_str(e->s1, *(const uint32 *)(pb + 18), 1, 0);
					e->extra = ((uint32)*(const uint16 *)(pb + 22) << 16) | *(const uint16 *)(pb + 24);
				}
				ring2_n++;
			} else if (num == 0x3c || num == 0x50 || num == 0x54) {	// CmpString, RelString, UprString
				ring2_str(e->s1, rg[2], 0, (rg[0] >> 16) & 0xffff);
				ring2_str(e->s2, rg[3], 0, rg[0] & 0xffff);
				ring2_n++;
			}
		}
		if (vector == 10 && op == 0xabff && !abff_pc) {
			abff_pc = pc;
			for (int i = 0; i < 4; i++) abff_regs[i] = (frame - 4)[i];
			for (int i = 0; i < 48; i++) abff_code[i] = ((const uint32 *)((pc & ~1) - 96))[i];
		}
		// SysError(12) (unimplemented trap) or ExitToShell: keep the history that led to it
		if (vector != 10 && vector != 8 && vector < 32
#ifdef AMITOSH_RING8
			&& vector != 9
#endif
			)	// a real exception (bus/address/illegal/trace/F-line...): the history that led to it
			exc_frozen = 1;
		if (vector == 10 && ((op == 0xa9c9 && ((frame - 4)[0] & 0xffff) != 0) || op == 0xa9f4))
			exc_frozen = 1;
	}
	return;
#endif
#ifndef AMITOSH_TRACE_ALINE
	if (vector == 10)		// A-line: far too many for normal tracing
		return;
#endif
	trace_check("trap", pc);
	if (vector == 8 && op == 0xF4F8) {
		static int ncp = 0;
		if (++ncp == 1500) {
			const uint32 *usp;
			__asm__ volatile ("move.l %%usp,%0" : "=a" (usp));
			kprintf("CPUSHA#1500 pc %lx usp %lx vec28 %lx m6F4 %lx\n", pc, (uint32)usp, *(const uint32 *)0x28, *(const uint32 *)0x6f4);
			const uint16 *c = (const uint16 *)((pc & ~1) - 128);
			for (int i = 0; i < 96; i += 8)
				kprintf("CODE@%lx: %04lx %04lx %04lx %04lx %04lx %04lx %04lx %04lx\n", (uint32)(c + i),
					(unsigned long)c[i], (unsigned long)c[i+1], (unsigned long)c[i+2], (unsigned long)c[i+3], (unsigned long)c[i+4], (unsigned long)c[i+5], (unsigned long)c[i+6], (unsigned long)c[i+7]);
			for (int i = 0; i < 16; i += 4)
				kprintf("STK %lx %lx %lx %lx\n", usp[i], usp[i+1], usp[i+2], usp[i+3]);
		}
	}
	if (pc < 0x100) {
		static bool dumped = false;
		if (!dumped) {
			dumped = true;
			const uint32 *usp;
			__asm__ volatile ("move.l %%usp,%0" : "=a" (usp));
			const uint32 *regs = frame - 4;		// d0 d1 a0 a1
			kprintf("NULLJUMP pc %lx d0 %lx d1 %lx a0 %lx a1 %lx usp %lx\n", pc, regs[0], regs[1], regs[2], regs[3], (uint32)usp);
			for (int i = 0; i < 24; i += 4)
				kprintf("STK %lx %lx %lx %lx\n", usp[i], usp[i + 1], usp[i + 2], usp[i + 3]);
			for (int i = 0; i < 4; i++) {
				uint32 ret = usp[i];
				if (ret >= RAMBaseMac + 16 && ret < ROMBaseMac + ROMSize && !(ret & 1)) {
					const uint16 *c = (const uint16 *)ret - 8;
					kprintf("CODE@%lx: %04lx%04lx %04lx%04lx %04lx%04lx %04lx%04lx | %04lx%04lx\n", ret,
						(unsigned long)c[0], (unsigned long)c[1], (unsigned long)c[2], (unsigned long)c[3], (unsigned long)c[4], (unsigned long)c[5], (unsigned long)c[6], (unsigned long)c[7], (unsigned long)c[8], (unsigned long)c[9]);
				}
			}
		}
	}
	kprintf("T%lx %04lx %lx %04lx\n", vector, op, pc, (uint32)f[0]);
}

static void trace_op(uint16 opcode, trap_regs *r)
{
	static uint32 irqs = 0;
	trace_check("EmulOp", r->pc);
	if (opcode == M68K_EMUL_OP_IRQ) {
		if ((++irqs & 63) == 0)
			kprintf("irq %ld\n", irqs);
		return;
	}
	kprintf("E %04lx %lx d0 %lx d1 %lx a0 %lx a1 %lx\n", (uint32)opcode, r->pc, r->d[0], r->d[1], r->a[0], r->a[1]);
}
#endif

/*
 *  Fatal fault inside the Mac context. Tearing the emulator down from here
 *  takes the whole Amiga with it, so write a report, park this task and
 *  leave AmigaOS running.
 */

/*
 *  The report is limited (crash_logic.h): never more than CRASH_MAX_BYTES,
 *  less when the volume is nearly full, and nothing more after a failed or
 *  short Write(). Memory is only read inside Mac RAM, ROM and low memory.
 *  Everything here is static: we run on the Mac's stack.
 */
static BPTR crash_fh;
static struct crash_out crash_o;
static char crash_buf[1600];
static char crash_line[256];
static unsigned char crash_io[4096];
static struct InfoData crash_info __attribute__((aligned(4)));	// Info() wants a long-word aligned InfoData
static volatile int crash_entered = 0;

static void crash_put(const char *p, unsigned long n)
{
	while (n) {
		unsigned long k = crash_take(&crash_o, n);
		if (!k)
			return;
		LONG got = Write(crash_fh, (APTR)p, k);
		crash_wrote(&crash_o, k, got);
		if (crash_o.failed)
			return;
		p += k;
		n -= k;
	}
}

static void crash_puts(const char *s)
{
	crash_put(s, strlen(s));
}

static unsigned long long crash_free_space(void)
{
	unsigned long long f = CRASH_FREE_UNKNOWN;
	BPTR lock = Lock((STRPTR)"PROGDIR:", SHARED_LOCK);
	if (lock) {
		if (Info(lock, &crash_info))
			f = crash_free_bytes(crash_info.id_NumBlocks, crash_info.id_NumBlocksUsed, crash_info.id_BytesPerBlock);
		UnLock(lock);
	}
	return f;
}

// Is [a, a+1) inside memory we may read without a bus error?
static int crash_range(unsigned long a, unsigned long *lo, unsigned long *size)
{
	if (a >= RAMBaseMac && a - RAMBaseMac < RAMSize) {
		*lo = RAMBaseMac;
		*size = RAMSize;
		return 1;
	}
	if (a >= ROMBaseMac && a - ROMBaseMac < ROMSize) {
		*lo = ROMBaseMac;
		*size = ROMSize;
		return 1;
	}
	if (a < 0x2000) {	// Mac low memory globals (Amiga Chip RAM)
		*lo = 0;
		*size = 0x2000;
		return 1;
	}
	return 0;
}

static void crash_dump(const char *title, unsigned long center, unsigned long before, unsigned long after)
{
	unsigned long lo, size, start, len;
	if (crash_o.failed || !crash_range(center, &lo, &size) || !crash_window(center, before, after, lo, size, &start, &len))
		return;
	sprintf(crash_line, "\n%s (%08lx, %ld bytes from %08lx)\n", title, center, (long)len, start);
	crash_puts(crash_line);
	for (unsigned long a = start; a < start + len && !crash_o.failed; a += 16) {
		int n = start + len - a < 16 ? (int)(start + len - a) : 16;
		crash_put(crash_line, crash_hexline(crash_line, a, (const unsigned char *)a, n));
	}
}

// The last bytes of the host log in RAM:, up to CRASH_LOG_TAIL
static void crash_log_tail(void)
{
	BPTR f = Open((STRPTR)"RAM:Amitosh-Host.log", MODE_OLDFILE);
	if (!f)
		return;
	Seek(f, 0, OFFSET_END);
	LONG size = Seek(f, 0, OFFSET_BEGINNING);
	if (size > 0) {
		LONG from = size > (LONG)CRASH_LOG_TAIL ? size - (LONG)CRASH_LOG_TAIL : 0;
		sprintf(crash_line, "\nhost log, last %ld of %ld bytes (RAM:Amitosh-Host.log)\n", (long)(size - from), (long)size);
		crash_puts(crash_line);
		if (Seek(f, from, OFFSET_BEGINNING) >= 0) {
			LONG left = size - from;
			while (left > 0 && !crash_o.failed) {
				LONG got = Read(f, crash_io, left < (LONG)sizeof(crash_io) ? left : (LONG)sizeof(crash_io));
				if (got <= 0)
					break;
				crash_put((const char *)crash_io, got);
				left -= got;
			}
		}
	}
	Close(f);
}

static void crash_report(const char *what, trap_regs *r)
{
	EmulatedSR |= 0x0700;
	SetExcept(0, 0xffffffff);	// no more emulated interrupts
	SuperStop();				// we are in user mode (EmulOp or trap handler)
	if (aline_blob)
		*(volatile uint32 *)(aline_blob + 8) = 0;	// the task is about to be parked
	if (crash_entered++) {		// a fault while writing the report: no second report, no loop
		kprintf("Amitosh: second crash while writing the report (%s, vector %ld)\n", what, CrashVector);
		for (;;)
			Wait(0);
	}

	uint32 pc = r->pc;
	unsigned long lo, size;
	int code_ok = crash_range(pc & ~1, &lo, &size) && (pc & ~1) + 12 <= lo + size;
	const uint16 *code = (const uint16 *)(pc & ~1);
	// sprintf here is amiga.lib's (RawDoFmt): every argument needs an l format and
	// a long, and its return value is not the length. Before, n was a pointer-sized
	// number, so the report went on writing memory until the size limit (2 MB, once
	// 1.4 GB before the limit), with a header whose values were shifted by 16 bits.
	sprintf(crash_buf,
		"Amitosh crash: %s (vector %ld)\n"
		"Amitosh " AMITOSH_VERSION "\n"
		"pc %08lx  sr %04lx  rom %08lx+%lx  ram %08lx+%lx\n",
		what, (long)CrashVector,
		(unsigned long)pc, (unsigned long)r->sr, (unsigned long)ROMBaseMac, (unsigned long)ROMSize,
		(unsigned long)RAMBaseMac, (unsigned long)RAMSize);
	int n = strlen(crash_buf);
	if (code_ok)
		sprintf(crash_buf + n, "code %04lx %04lx %04lx %04lx %04lx %04lx\n",
			(unsigned long)code[0], (unsigned long)code[1], (unsigned long)code[2],
			(unsigned long)code[3], (unsigned long)code[4], (unsigned long)code[5]);
	else
		sprintf(crash_buf + n, "code: pc outside Mac RAM/ROM, not read\n");
	n += strlen(crash_buf + n);
	sprintf(crash_buf + n, "last EmulOp %04lx, %ld EmulOps so far\n", (unsigned long)(uint16)emul_op_last, (long)emul_op_count);
	n += strlen(crash_buf + n);
	for (int i = 0; i < 8; i++) {
		sprintf(crash_buf + n, "d%ld %08lx  a%ld %08lx\n", (long)i, (unsigned long)r->d[i], (long)i, (unsigned long)r->a[i]);
		n += strlen(crash_buf + n);
	}

	mlog("ERROR crash: %s, vector %ld, pc %08lx (PROGDIR:Amitosh.crash)", what, (long)CrashVector, (long)pc);
	kprintf("%s", crash_buf);

	// An old report (maybe a huge one) goes first, so its space counts as free
	DeleteFile((STRPTR)"PROGDIR:Amitosh.crash");
	unsigned long long free_bytes = crash_free_space();
	crash_out_init(&crash_o, crash_budget(free_bytes));
	crash_fh = crash_o.budget ? Open((STRPTR)"PROGDIR:Amitosh.crash", MODE_NEWFILE) : 0;
	if (crash_fh) {
		crash_put(crash_buf, n);	// header and registers first: the part that matters on a full disk
		crash_dump("code around pc", pc & ~1, CRASH_CODE_BEFORE, CRASH_CODE_AFTER);
		crash_dump("stack (a7 upwards)", r->a[7], 0, CRASH_STACK_BYTES);
		for (int i = 0; i < 7; i++) {
			static const char *const names[7] = {"at a0", "at a1", "at a2", "at a3", "at a4", "at a5", "at a6"};
			crash_dump(names[i], r->a[i], 0, CRASH_AREG_BYTES);
		}
		crash_puts("\nvideo driver calls (oldest first)\n");
		crash_put((const char *)crash_io, VideoTraceFormat((char *)crash_io, sizeof(crash_io)));
		int q = hlog_deferred_copy((char *)crash_io, sizeof(crash_io));
		if (q > 0) {
			crash_puts("\nlog lines not yet written\n");
			crash_put((const char *)crash_io, q);
		}
		crash_log_tail();
		if (crash_o.truncated && !crash_o.failed) {
			// the budget is used up: the note goes to the serial port and the log only
			kprintf("Amitosh: crash report cut at %ld bytes\n", (long)crash_o.written);
		}
		Close(crash_fh);
		crash_fh = 0;
	}
	mlog("ERROR crash report: %ld bytes%s%s (limit %ld, free %ld KB)", (long)crash_o.written,
		crash_o.truncated ? ", cut at the limit" : "", crash_o.failed ? ", write failed (disk full?)" : "",
		(long)crash_o.budget, free_bytes == CRASH_FREE_UNKNOWN ? -1L : (long)(free_bytes > 0x7fffffffULL * 1024 ? 0x7fffffff : free_bytes / 1024));
	for (;;)
		Wait(0);
}

void __saveds TrapCrashHandler(trap_regs *r)
{
	crash_report("unexpected CPU exception", r);
}

void __saveds IllInstrHandler(trap_regs *r)
{
//	D(bug("IllInstrHandler/%ld\n", __LINE__));

	const uint16 word = *(uint16 *)(r->pc);
	const uint16 opcode = emulop_decode(word);	// F-line form -> $71xx/$73xx
	if (r->pc < 0x2000) {	// the Mac jumped into its low memory globals
#ifdef AMITOSH_TRACE
		const uint32 *sp = (const uint32 *)r->a[7];
		kprintf("NULLOP %lx op %lx a7 %lx a6 %lx\n", r->pc, (uint32)opcode, r->a[7], r->a[6]);
		for (int i = 0; i < 8; i++)
			kprintf("REG d%ld %lx a%ld %lx\n", (long)i, r->d[i], (long)i, r->a[i]);
		for (int i = -4; i < 28; i += 4)
			kprintf("STK %ld: %lx %lx %lx %lx\n", (long)i * 4, sp[i], sp[i + 1], sp[i + 2], sp[i + 3]);
		for (int i = -4; i < 12; i++) {
			uint32 ret = sp[i];
			if (ret >= RAMBaseMac + 32 && ret < ROMBaseMac + ROMSize && !(ret & 1)) {
				const uint16 *c = (const uint16 *)ret - 12;
				kprintf("CODE %lx [%ld]: %04lx%04lx %04lx%04lx %04lx%04lx %04lx%04lx %04lx%04lx %04lx%04lx | %04lx%04lx\n", ret, (long)i * 4,
					(unsigned long)c[0], (unsigned long)c[1], (unsigned long)c[2], (unsigned long)c[3], (unsigned long)c[4], (unsigned long)c[5], (unsigned long)c[6], (unsigned long)c[7], (unsigned long)c[8], (unsigned long)c[9], (unsigned long)c[10], (unsigned long)c[11], (unsigned long)c[12], (unsigned long)c[13]);
			}
		}
		kprintf("LOW 0 %lx 4 %lx\n", *(volatile uint32 *)0, *(volatile uint32 *)4);
#endif
		crash_report("jump into low memory", r);
	}
	if ((opcode & 0xff00) == 0x7300 && EmulOpMask == 0xfd00) {
		if (opcode != 0x737a && opcode != 0x737b)
			crash_report("illegal instruction", r);
		SuperPrivEmulate(opcode, r->d, &r->pc);
	} else if ((opcode & 0xff00) != 0x7100) {
		crash_report("illegal instruction", r);
	} else {
		// AmitoshAgent on the user's disks executes $7139: rewrite the loaded
		// copy, so that only the first call pays for Emu68's dumps
		if (word == M68K_EMUL_OP_AGENT && EmulOpQuiet && r->pc - ROMBaseMac >= ROMSize) {
			*(uint16 *)(r->pc) = EmulOpWord(M68K_EMUL_OP_AGENT);
			FlushCodeCache((void *)(r->pc), 2);
		}

		// Disable interrupts
		uint16 sr = EmulatedSR;
		EmulatedSR |= 0x0700;

		// Call opcode routine
		emul_op_last = opcode;
#ifdef AMITOSH_TRACE
		trace_op(opcode, r);
#endif
		emul_op_count++;
		const ULONG outer_op = prof_op;		// profiler
		prof_op = opcode;
		in_emulop++;
		EmulOp(opcode, (M68kRegisters *)r);
		in_emulop--;
		r->pc += 2;

		// Restore interrupts. RESET replaces the ROM's move #$2700,sr at $8C:
		// a Special > Restart must not come back with interrupts enabled
		// while the ROM rebuilds the vectors.
		prof_op = outer_op;
		EmulatedSR = opcode == M68K_EMUL_OP_RESET ? (uint16)0x2700 : sr;
		if ((EmulatedSR & 0x0700) == 0 && InterruptFlags)
			Signal(MainTask, IRQSigMask);
	}
}

void __saveds PrivViolHandler(trap_regs *r)
{
	CrashVector = 8;
	crash_report("privileged instruction we do not emulate", r);
}
