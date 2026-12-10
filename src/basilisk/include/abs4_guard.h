/*
 *  abs4_guard.h - keep AbsExecBase (address 4) intact under a Mac guest
 *
 *  The Mac owns low memory, address 4 included, and a Mac program that
 *  writes through a null pointer clears it. Mac OS 8.1's Setup Assistant
 *  does (proved on FS-UAE, 2026-12-08: $4 read 0 right after the last
 *  privilege trap). Exec's exception dispatch reads ExecBase from $4
 *  (Kickstart 3.2: movea.l $4.w,a0 / ThisTask / tc_TrapCode), so the next
 *  exception jumped to address 0 in supervisor mode: Guru 80000004, then
 *  exec rebooted the whole Amiga. Interrupt code reads it too.
 *  ShapeShifter 3.20 solved the same thing with FIX4 before its handlers.
 *
 *  Here every CPU vector 2-63 gets a small stub in front of it that puts
 *  ExecBase back if it changed, counts that, and goes on to the old handler:
 *
 *	move.w	sr,-(sp)		; keep the ccr of the interrupted code
 *	cmpi.l	#ExecBase,$4.w
 *	beq.s	1$
 *	move.l	$4.w,last		; what the Mac wrote (for the log)
 *	move.l	#ExecBase,$4.w
 *	addq.l	#1,count
 *  1$	move.w	(sp)+,sr
 *	jmp	old
 *
 *  Copyright (C) 2026 Amitosh contributors. GPL v2, see COPYING.
 */

#ifndef ABS4_GUARD_H
#define ABS4_GUARD_H

#define ABS4_STUB_SIZE 44		// bytes per stub, a multiple of 4
#define ABS4_VEC_FIRST 2		// vectors 0/1 are the reset SSP/PC
#define ABS4_VEC_LAST 63
#define ABS4_STUB_OLD 38		// offset of the old vector in a stub

static inline void abs4_put16(unsigned char *p, unsigned v)
{
	p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v;
}

static inline void abs4_put32(unsigned char *p, unsigned long v)
{
	abs4_put16(p, (unsigned)(v >> 16) & 0xffff); abs4_put16(p + 2, (unsigned)v & 0xffff);
}

static inline unsigned long abs4_get32(const unsigned char *p)
{
	return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3];
}

// Is this vector worth a stub? Not empty, not odd (no code there).
static inline int abs4_wrap(unsigned long old)
{
	return old != 0 && !(old & 1);
}

// Write one stub at s (ABS4_STUB_SIZE bytes).
static inline void abs4_stub(unsigned char *s, unsigned long exec, unsigned long last_addr,
	unsigned long count_addr, unsigned long old)
{
	abs4_put16(s + 0, 0x40e7);					// move.w sr,-(sp)
	abs4_put16(s + 2, 0x0cb8);					// cmpi.l #exec,$4.w
	abs4_put32(s + 4, exec);
	abs4_put16(s + 8, 0x0004);
	abs4_put16(s + 10, 0x6716);					// beq.s 1$ (+22, to 34)
	abs4_put16(s + 12, 0x23f8);					// move.l $4.w,last.l
	abs4_put16(s + 14, 0x0004);
	abs4_put32(s + 16, last_addr);
	abs4_put16(s + 20, 0x21fc);					// move.l #exec,$4.w
	abs4_put32(s + 22, exec);
	abs4_put16(s + 26, 0x0004);
	abs4_put16(s + 28, 0x52b9);					// addq.l #1,count.l
	abs4_put32(s + 30, count_addr);
	abs4_put16(s + 34, 0x46df);					// 1$ move.w (sp)+,sr
	abs4_put16(s + 36, 0x4ef9);					// jmp old.l
	abs4_put32(s + 38, old);
	abs4_put16(s + 42, 0x4e71);					// nop (padding)
}

#endif
