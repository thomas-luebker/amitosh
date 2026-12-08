/*
 *  super_amiga.h - host side of the supervisor mode (pref supervisor)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */

#ifndef SUPER_AMIGA_H
#define SUPER_AMIGA_H

struct super_vars {		// offsets are used in super_asm.asm and asm_support.asm
	uint16 *esr;			// 0
	uint32 *irq;			// 4
	uint32 pusp;			// 8
	uint32 assp;			// 12
	uint8 inmac;			// 16
	uint8 dontswitch;		// 17
	uint8 inhibit;			// 18
	uint8 force;			// 19
	uint32 n_exit;			// 20
	uint32 n_switch;		// 24
	uint32 n_launch;		// 28
	uint32 n_deliver;		// 32
	uint32 n_leave;			// 36
	uint32 n_usp;			// 40
	uint32 n_exc;			// 44  exceptions given to the Mac (not line A, trace)
	uint32 exc[8][2];		// 48  ring: pc, vector offset << 16 | sr
};

extern "C" {
	extern struct super_vars SV;
	extern uint16 SuperOn;			// Mac code runs in supervisor mode
	extern uint16 EmulOpMask;		// $ff00, or $fd00 with patched privileged instructions
	extern uint16 PrivLogOn;
	void PrivLogSite(uint32 pc);
	void SuperStart(uint32 pc);
}

extern void SuperPrepare(void);				// before InitAll()
extern void SuperInstall(void);				// after MoveVBR() and the trap handler
extern void SuperGo(void);					// after the stack swap, before the ROM
extern void SuperStop(void);				// quit or crash: no more supervisor mode (DOS-free)
extern void SuperRemove(void);				// after the stack is back
extern bool SuperForceQuit(void);			// true if it takes care of a hung Mac
extern void SuperPrivEmulate(uint16 opcode, uint32 *regs, uint32 *pc);	// regs: d0-d7, a0-a7
extern void SuperHeartbeat(void);

#endif
