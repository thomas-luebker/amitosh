/*
 *  profile_amiga.h - sampling profiler and interrupt/presenter/disk timing (pref profile)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#ifndef PROFILE_AMIGA_H
#define PROFILE_AMIGA_H

#include <exec/types.h>

extern "C" {
	extern UWORD ProfOn;					// asm_support.asm tests it too
	extern volatile ULONG prof_op;			// EmulOp being run (0 = none)
	// from the emulation task's exception handler (asm_support.asm)
	void prof_irq_enter(void);
	void prof_irq_masked(void);
	void prof_irq_deliver(void);
	void prof_irq_return(void);
}

// calibration loops: "own program", "new AllocVec" and "behind the Mac ROM"
// (mac_spot: CALIB_BYTES the Mac never touches)
#define CALIB_BYTES 4096
void CalibInit(void *mac_spot);			// main task, DOS-safe
void CalibPhase(const char *phase);		// main task, DOS-safe: CPU state and timings to the log
void CalibRunning(void);				// emulation task, from EMUL_OP_IRQ
void CalibExit(void);

void ProfileStart(void);				// main task, DOS-safe
void ProfileStop(void);					// main task, DOS-safe
void prof_trigger(void);				// any context: IRQSig is about to be sent
void prof_irq_run(int had60);			// EMUL_OP_IRQ

ULONG prof_now(void);					// E clock; 0 with the profiler off
// presenter: times are E clock differences
void prof_video_frame(ULONG total);
void prof_video_band(ULONG copy, ULONG convert, ULONG blit);
void prof_video_busy(ULONG busy);
// one presenter tick: bands in the frame, looked at, due but left for later,
// with the busy budget or not, cursor areas that had changed
void prof_video_sched(ULONG all, ULONG looked, ULONG deferred, int busy, ULONG cursor);
void prof_disk(int writing, ULONG bytes, ULONG start);

// presenter process, DOS-safe: the window since the last call; with "total" the
// whole stretch since the last total (the heartbeat that also goes to disk)
void ProfileHeartbeat(int total);

// Boot timeline (always on, a few log lines): BootMark(0) when main() starts,
// BootMark(1) as the ROM starts (main task, before the stack swap). BootWatch()
// from the presenter at each tick: logs every change of the Mac's current
// application (CurApName) with the time since both marks, and once the Finder
// is current, what the boot cost (EmulOps, traps).
void BootMark(int which);
void BootStep(const char *what);			// main task, DOS-safe: a start-up phase is done
void BootWatch(void);
extern "C" volatile ULONG EmulOpCount[256];	// emul_op.cpp counts every EmulOp

#endif
