/*
 *  curop.h - what the emulation task is doing right now, for the HEARTBEAT log.
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  A CurOpMark around a call that can block sets a four letter word and a byte
 *  offset; leaving the scope restores the previous ones. Plain stores, no
 *  system calls. The presenter process reads them. "seq" counts the marks: the
 *  same word with the same seq in two heartbeats is one call that hangs.
 */
#ifndef CUROP_H
#define CUROP_H

#include <exec/types.h>
#include <exec/io.h>
#include <proto/exec.h>

extern "C" {
	extern volatile ULONG cur_op;			// four characters, 0 = nothing marked
	extern volatile ULONG cur_op_hi, cur_op_lo;	// byte offset (or length/selector)
	extern volatile ULONG cur_op_seq;
	extern volatile ULONG emul_op_last, emul_op_count;
	extern volatile ULONG in_emulop;			// EmulOp nesting depth (IllInstrHandler)
	// The stack as the last emulated interrupt's task exception found it: it holds
	// the saved context of the interrupted Mac code, with its PC (asm_support.asm)
	extern ULONG ExcStack[48];
	extern volatile ULONG exc_count;
}

// Who writes Mac address 0 (main_amiga.cpp, compared around every EmulOp; HEARTBEAT zero)
#define ZERO_WATCH_MAX 8
struct ZeroWatchEntry {
	ULONG inside;		// 1: changed during the EmulOp, 0: between prev_op and opcode (Mac code)
	ULONG old, value, opcode, prev_opcode, pc, prev_pc, ops, ticks;
};
struct ZeroWatchData {
	volatile ULONG n;	// changes seen (the first ZERO_WATCH_MAX are kept)
	ULONG seen, prev_op, prev_pc;
	ZeroWatchEntry e[ZERO_WATCH_MAX];
};
extern ZeroWatchData ZeroWatch;

#define CUROP(a, b, c, d) (((ULONG)(a) << 24) | ((ULONG)(b) << 16) | ((ULONG)(c) << 8) | (ULONG)(d))

struct CurOpMark {
	ULONG op, hi, lo;
	CurOpMark(ULONG what, ULONG off_lo = 0, ULONG off_hi = 0) : op(cur_op), hi(cur_op_hi), lo(cur_op_lo)
	{
		cur_op_hi = off_hi;
		cur_op_lo = off_lo;
		cur_op = what;
		cur_op_seq++;
	}
	~CurOpMark()
	{
		cur_op = op;
		cur_op_hi = hi;
		cur_op_lo = lo;
	}
};

// DoIO with a mark ("DOIO", offset = io_Command)
static inline BYTE marked_DoIO(struct IORequest *io)
{
	CurOpMark m(CUROP('D', 'O', 'I', 'O'), io->io_Command);
	return DoIO(io);
}

#endif
