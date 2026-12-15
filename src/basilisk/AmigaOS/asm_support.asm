*
* asm_support.asm - AmigaOS utility functions in assembly language
*
* Basilisk II (C) 1997-2001 Christian Bauer
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation; either version 2 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program; if not, write to the Free Software
* Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
*

DEBUG_DETAIL	SET 1

		INCLUDE	"exec/types.i"
		INCLUDE	"exec/macros.i"
		INCLUDE	"exec/memory.i"
		INCLUDE	"exec/tasks.i"
		INCLUDE	"dos/dos.i"
		INCLUDE	"devices/timer.i"

;		INCLUDE	"asmsupp.i"

		XDEF	_AtomicAnd
		XDEF	_AtomicOr
		XDEF	_MoveVBR
		XDEF	_Cas2BlobStart
		XDEF	_Cas2BlobEnd
		XDEF	_Cas2GetVec
		XDEF	_Cas2SetVec
		XDEF	_AlineBlobStart
		XDEF	_AlineBlobEnd
		XDEF	_PrivBlobStart
		XDEF	_PrivBlobEnd
		XDEF	_PrivViolEntry
		XDEF	_VecGet
		XDEF	_VecSet
		XDEF	_AlineTestLoop
		XDEF	_AlineTestStub
		XDEF	_EmulTestOld
		XDEF	_EmulTestNew
		XDEF	_EmulTestHandler
		XDEF	_DisableSuperBypass
		XDEF	_Execute68k
		XDEF	_Execute68kTrap
		XDEF	_TrapHandlerAsm
		XDEF	_ExceptionHandlerAsm
		XDEF	_AsmTriggerNMI
		XDEF	_FlushBlobStart
		XDEF	_FlushBlobEnd

		XREF	_FlushCounts
		XREF	_SuperOn		;super_amiga.cpp: Mac code runs in supervisor mode
		XREF	_SuperEnter		;super_asm.asm
		XREF	_SV
		XREF	_EmulOpMask
		XREF	_PrivLogOn
		XREF	_PrivLogSite

		XREF	_OldTrapHandler
		XREF	_OldExceptionHandler
		XREF	_IllInstrHandler
		XREF	_PrivViolHandler
		XREF	_TrapCrashHandler
	IFD	AMITOSH_TRACE
		XREF	_TraceTrap
	ENDC
		XREF	_CrashVector
		XREF	_RAMBaseMac
		XREF	_RAMSize
		XREF	_ROMBaseMac
		XREF	_ROMSize
		XREF	_FlineMacCount		;F-line exceptions passed to the Mac (HEARTBEAT exc)
		XREF	_FlineMacPC
		XREF	_MacExcCount		;zero divide/CHK/TRAPV passed to the Mac (HEARTBEAT macexc)
		XREF	_MacExcVector
		XREF	_MacExcPC
		XREF	_MacExcAddr
		XREF	_EmulatedSR
		XREF	_IrqHold		;pref irqhold
		XREF	_ProfOn			;pref profile (profile_amiga.cpp)
		XREF	_prof_irq_enter
		XREF	_prof_irq_masked
		XREF	_prof_irq_deliver
		XREF	_prof_irq_return
		XREF	_irq_held
		XREF	_irq_nested
		XREF	_irq_inop
		XREF	_irq_srlow
		XREF	_in_emulop
		XREF	_cur_op
		XREF	_amiga_quit_request
		XREF	_quit_force
		XREF	_ExcStack
		XREF	_exc_count
		XREF	_ExcDepth
		XREF	_IRQSigMask
		XREF	_InterruptFlags
		XREF	_NestIrq
		XREF	_nest_missed
		XREF	_nest_depth
		XREF	_NestSP
		XREF	_irq_depth_max
		XREF	_MainTask
		XREF	_SysBase
		XREF	_quit_emulator

INFO_LEVEL	equ	0

; struct super_vars (super_amiga.h)
SV_ASSP		equ	12
SV_INMAC	equ	16
SV_INHIBIT	equ	18

; From Mac code (supervisor) back to the host (user), same stack
SUPER_LEAVE	MACRO
		move	#$2700,sr
		move.l	a0,-(sp)
		lea	4(sp),a0
		move.l	a0,usp
		move.l	(sp),a0
		clr.b	_SV+SV_INMAC
		move.l	_SV+SV_ASSP,sp
		andi.w	#$001f,sr
		ENDM

; End of Execute68k(Trap) in user mode, 2(sp) = EmulatedSR at entry. If the Mac
; code left the interrupt mask lower than the host code that called it had it,
; interrupts would be delivered on top of that host code (its DOS and device
; calls). Count it; with pref irqhold put the caller's SR back (supervisor mode
; always does). d0-d1 trashed.
CHECK_SR	MACRO
		move.w	2(sp),d0
		and.w	#$0700,d0
		move.w	_EmulatedSR,d1
		and.w	#$0700,d1
		cmp.w	d0,d1
		bcc.s	.srok\@
		addq.l	#1,_irq_srlow
		tst.w	_IrqHold
		beq.s	.srok\@
		move.w	2(sp),_EmulatedSR
.srok\@
		ENDM

; Before running Mac code from the host: keep the Mac's interrupts off as
; EmulatedSR says, but without raising the real interrupt level. d1 trashed.
SUPER_PREPARE	MACRO
		move.w	_EmulatedSR,d1
		and.w	#$0700,d1
		sne	_SV+SV_INHIBIT
		move.w	_EmulatedSR,d1
		and.w	#$f8ff,d1
		move.w	d1,_EmulatedSR
		ENDM

		SECTION	text,CODE

		MACHINE	68020

		IFGE	INFO_LEVEL
subSysName:	dc.b	'+',0
		ENDIF

*
* Atomic bit operations (don't trust the compiler)
*

_AtomicAnd	move.l	4(sp),a0
		move.l	8(sp),d0
		and.l	d0,(a0)
		rts

_AtomicOr	move.l	4(sp),a0
		move.l	8(sp),d0
		or.l	d0,(a0)
		rts


*
* Native cache flush routines for the Mac (pref fastflush).
*
* Position independent; rom_patches.cpp copies this into the Mac ROM and fills
* in the slots. The code is called by the Mac in user mode and calls exec
* directly, so a Mac flush costs no privilege violation or illegal instruction
* trap of ours. Layout: exec base (0), &FlushCounts[0] (4), previous _HWPriv
* (8), then the offsets of the HWPriv, CacheFlush and BlockMove entries (12),
* a 68060 flag (18) and the largest range that is flushed line by line (20).
*
* A range flush through exec empties the whole cache on a 68060 for anything
* above a few lines (measured on a TF4060: 16 us for the call and up to 0.24 ms
* until the caches are full again), and the Mac flushes after every BlockMove.
* Ranges up to fl_max bytes are therefore pushed line by line in supervisor
* mode (0.5 us per line). Like exec this takes logical for physical addresses.
*

		CNOP	0,4
_FlushBlobStart
fl_sys		dc.l	0
fl_cnt		dc.l	0
fl_old		dc.l	0
		dc.w	fl_hwpriv-_FlushBlobStart
		dc.w	fl_cacheflush-_FlushBlobStart
		dc.w	fl_blockmove-_FlushBlobStart
fl_060		dc.w	0
fl_max		dc.l	0

fl_hwpriv	cmp.w	#1,d0			;FlushInstructionCache
		beq.s	fl_hwall
		cmp.w	#3,d0			;FlushDataCache
		beq.s	fl_hwall
		cmp.w	#6,d0			;FlushExtCache
		beq.s	fl_hwall
		cmp.w	#9,d0			;FlushCodeCacheRange (a0, a1 bytes)
		beq.s	fl_hwrange
		move.l	fl_old(pc),-(sp)	;everything else as before
		rts
fl_hwall	bsr.s	fl_all
		moveq	#0,d0
		rts
fl_hwrange	movem.l	d0-d1/a0-a1/a6,-(sp)
		move.l	fl_cnt(pc),a6
		addq.l	#1,12(a6)
		bsr.s	fl_range
		movem.l	(sp)+,d0-d1/a0-a1/a6
		moveq	#0,d0
		rts

fl_cacheflush	;must preserve all registers
fl_all		movem.l	d0-d1/a0-a1/a6,-(sp)
		move.l	fl_cnt(pc),a6
		addq.l	#1,12(a6)
		move.l	fl_sys(pc),a6
		jsr	-636(a6)		;CacheClearU
		movem.l	(sp)+,d0-d1/a0-a1/a6
		rts

fl_range	move.l	a1,d0			;length
		move.l	fl_sys(pc),a6
		cmp.l	fl_max(pc),d0
		bhi.s	fl_exec
		move.l	a5,-(sp)
		lea	fl_lines(pc),a5
		jsr	-30(a6)			;Supervisor()
		move.l	(sp)+,a5
		rts
fl_exec		move.l	#$0808,d1		;CACRF_ClearI|CACRF_ClearD
		jmp	-642(a6)		;CacheClearE

; supervisor mode: a0 start, d0 length
fl_lines	move.l	a0,d1
		add.l	d0,d1			;end
		move.l	a0,d0
		and.w	#$fff0,d0
		move.l	d0,a0
1$		dc.w	$f4e8			;cpushl bc,(a0)
		lea	16(a0),a0
		cmp.l	d1,a0
		bcs.s	1$
		tst.w	fl_060(pc)
		beq.s	2$
		dc.w	$4e7a,$0002		;movec cacr,d0
		bset	#22,d0			;clear the branch cache too
		dc.w	$4e7b,$0002		;movec d0,cacr
2$		rte

; replaces the cache push at the end of BlockMove (a0 start, a1 length)
fl_blockmove	movem.l	d1/a0-a1/a6,-(sp)
		move.l	fl_cnt(pc),a6
		addq.l	#1,8(a6)
		bsr.s	fl_range
		movem.l	(sp)+,d1/a0-a1/a6
		moveq	#0,d0
		rts
		CNOP	0,4
_FlushBlobEnd

*
* CAS2 emulation for the 68060.
*
* The 68060 has no CAS2; it raises "unimplemented integer instruction"
* (vector 61, offset $F4) and relies on the 68060.library integer support
* package to emulate it. That emulation is missing or broken on some set-ups
* (the Amigo/UAE guest hangs the whole machine on the first CAS2), and Mac OS
* 8 uses CAS2 in the Shared Library Manager (lock-free queues), so Amitosh
* handles CAS2 itself while its own task is running and passes everything
* else on to the previous handler.
*
* The handler is position independent (a blob that is copied to its own
* allocation and left there, so a vector that still points at it stays valid
* after Amitosh has quit). Blob layout: bra.w entry (4), signature 'CAS2' (4),
* previous vector (4), task of the emulation (4).
*

		CNOP	0,4
_Cas2BlobStart	dc.l	'CAS2'
c_old		dc.l	0
c_task		dc.l	0
c_sys		dc.l	0
c_cmine		dc.l	0
c_cother	dc.l	0

cas2_entry	subq.l	#4,sp			;slot for the user stack pointer (index 15)
		movem.l	d0-d7/a0-a6,-(sp)	;register image: d0-d7 (0-7), a0-a6 (8-14), usp (15)
		move.l	usp,a0
		btst	#5,64(sp)		;from supervisor mode (pref supervisor)?
		beq.s	1$
		lea	72(sp),a0
1$		move.l	a0,60(sp)
		move.l	c_sys(pc),a0		;exec base (the Mac owns address 4)
		move.l	276(a0),d0		;ThisTask
		cmp.l	c_task(pc),d0
		bne	cas2_other
		move.l	66(sp),a0		;pc of the instruction (frame: sr 64, pc 66)
		move.w	(a0),d6			;opcode
		move.w	2(a0),d1		;extension words
		move.w	4(a0),d2
		cmp.w	#$0EFC,d6
		beq.s	cas2_go
		cmp.w	#$0CFC,d6
		bne	cas_single
cas2_go		lea	c_cmine(pc),a0
		addq.l	#1,(a0)
		moveq	#12,d7
		moveq	#0,d3
		move.w	d1,d3
		lsr.w	d7,d3			;Rn1 (bit 3: address register)
		moveq	#0,d4
		move.w	d2,d4
		lsr.w	d7,d4			;Rn2
		move.l	(0,sp,d3.w*4),a1	;address 1
		move.l	(0,sp,d4.w*4),a2	;address 2
		moveq	#0,d3
		move.w	d1,d3
		lsr.w	#6,d3
		and.l	#7,d3			;Du1
		moveq	#0,d4
		move.w	d2,d4
		lsr.w	#6,d4
		and.l	#7,d4			;Du2
		and.l	#7,d1			;Dc1
		and.l	#7,d2			;Dc2
		cmp.w	#$0EFC,d6
		bne	cas2_word

		move.l	(0,sp,d1.w*4),d5	;long: compare pair 1
		move.l	(a1),d0
		cmp.l	d5,d0
		bne.s	3$
		move.l	(0,sp,d2.w*4),d5	;pair 2
		move.l	(a2),d0
		cmp.l	d5,d0
		bne.s	4$
		move	sr,d7			;flags of the compare (the stores below would change them)
		move.l	(0,sp,d3.w*4),(a1)	;both equal: store the update values
		move.l	(0,sp,d4.w*4),(a2)
		bra	cas2_done
3$		move	sr,d7			;first pair differs: load both compare registers
		move.l	d0,(0,sp,d1.w*4)
		move.l	(a2),(0,sp,d2.w*4)
		bra	cas2_done
4$		move	sr,d7			;second pair differs
		move.l	(a1),(0,sp,d1.w*4)
		move.l	d0,(0,sp,d2.w*4)
		bra	cas2_done

cas2_word	move.w	(2,sp,d1.w*4),d5	;word: low word of the data register = offset 2
		move.w	(a1),d0
		cmp.w	d5,d0
		bne.s	3$
		move.w	(2,sp,d2.w*4),d5
		move.w	(a2),d0
		cmp.w	d5,d0
		bne.s	4$
		move	sr,d7
		move.w	(2,sp,d3.w*4),(a1)
		move.w	(2,sp,d4.w*4),(a2)
		bra.s	cas2_done
3$		move	sr,d7
		move.w	d0,(2,sp,d1.w*4)
		move.w	(a2),(2,sp,d2.w*4)
		bra.s	cas2_done
4$		move	sr,d7
		move.w	(a1),(2,sp,d1.w*4)
		move.w	d0,(2,sp,d2.w*4)

cas2_done	move.w	64(sp),d0		;new ccr: N Z V C from the compare, X unchanged
		and.w	#$FFF0,d0
		and.w	#$000F,d7
		or.w	d7,d0
		move.w	d0,64(sp)
		addq.l	#6,66(sp)		;skip opcode and two extension words
	IFD	AMITOSH_RING8
		or.w	#$8000,64(sp)		;diagnostic build: single-step what follows
	ENDC
		movem.l	(sp)+,d0-d7/a0-a6
		addq.l	#4,sp
		rte

; CAS Dc,Du,<ea>  (byte, word, long; the Amigo's 68060 raises the unimplemented
; instruction exception for it as well). d6 = opcode, d1 = extension word.
cas_single	move.w	d6,d0
		and.w	#$F9C0,d0
		cmp.w	#$08C0,d0
		bne	cas2_notmine
		moveq	#0,d7
		move.w	d6,d7
		lsr.w	#8,d7
		lsr.w	#1,d7
		and.w	#3,d7			;1 byte, 2 word, 3 long
		beq	cas2_notmine
		lea	c_cmine(pc),a0
		addq.l	#1,(a0)
		moveq	#0,d3
		move.w	d6,d3
		lsr.w	#3,d3
		and.w	#7,d3			;ea mode
		moveq	#0,d4
		move.w	d6,d4
		and.w	#7,d4			;ea register
		move.l	66(sp),a0		;pc
		lea	4(a0),a2		;first ea extension word
		moveq	#4,d5			;operand size in bytes
		cmp.w	#3,d7
		beq.s	1$
		moveq	#2,d5
		cmp.w	#2,d7
		beq.s	1$
		moveq	#1,d5
1$		cmp.w	#2,d3
		beq.s	ea_ind
		cmp.w	#3,d3
		beq.s	ea_post
		cmp.w	#4,d3
		beq.s	ea_pre
		cmp.w	#5,d3
		beq.s	ea_d16
		cmp.w	#6,d3
		beq.s	ea_idx
		cmp.w	#7,d3
		bne	cas2_notmine
		tst.w	d4
		beq.s	ea_absw
		cmp.w	#1,d4
		beq.s	ea_absl
		bra	cas2_notmine
ea_ind		addq.w	#8,d4
		move.l	(0,sp,d4.w*4),a1
		bra.s	do_cas
ea_post		addq.w	#8,d4
		move.l	(0,sp,d4.w*4),a1
		move.l	a1,d0
		add.l	d5,d0
		move.l	d0,(0,sp,d4.w*4)
		bra.s	do_cas
ea_pre		addq.w	#8,d4
		move.l	(0,sp,d4.w*4),d0
		sub.l	d5,d0
		move.l	d0,(0,sp,d4.w*4)
		move.l	d0,a1
		bra.s	do_cas
ea_d16		addq.w	#8,d4
		move.l	(0,sp,d4.w*4),a1
		adda.w	(a2)+,a1
		bra.s	do_cas
ea_idx		move.w	(a2)+,d0		;brief extension word: index register, size, scale, 8 bit displacement
		btst	#8,d0
		bne	cas2_notmine		;full format: not handled
		addq.w	#8,d4
		move.l	(0,sp,d4.w*4),a1
		move.w	d0,d3
		lsr.w	#8,d3
		lsr.w	#4,d3			;index register 0-15
		move.l	(0,sp,d3.w*4),d4
		btst	#11,d0
		bne.s	2$
		ext.l	d4			;word sized index
2$		move.w	d0,d3
		lsr.w	#8,d3
		lsr.w	#1,d3
		and.w	#3,d3			;scale
		lsl.l	d3,d4
		adda.l	d4,a1
		move.b	d0,d3
		ext.w	d3
		ext.l	d3
		adda.l	d3,a1
		bra.s	do_cas
ea_absw		movea.w	(a2)+,a1
		bra.s	do_cas
ea_absl		move.l	(a2)+,a1

do_cas		moveq	#0,d3
		move.w	d1,d3
		lsr.w	#6,d3
		and.l	#7,d3			;Du
		and.l	#7,d1			;Dc
		cmp.w	#3,d7
		beq.s	cas_l
		cmp.w	#2,d7
		beq.s	cas_w
		move.b	(3,sp,d1.w*4),d5	;byte
		move.b	(a1),d0
		cmp.b	d5,d0
		bne.s	1$
		move	sr,d7
		move.b	(3,sp,d3.w*4),(a1)
		bra.s	cas1_done
1$		move	sr,d7
		move.b	d0,(3,sp,d1.w*4)
		bra.s	cas1_done
cas_w		move.w	(2,sp,d1.w*4),d5
		move.w	(a1),d0
		cmp.w	d5,d0
		bne.s	1$
		move	sr,d7
		move.w	(2,sp,d3.w*4),(a1)
		bra.s	cas1_done
1$		move	sr,d7
		move.w	d0,(2,sp,d1.w*4)
		bra.s	cas1_done
cas_l		move.l	(0,sp,d1.w*4),d5
		move.l	(a1),d0
		cmp.l	d5,d0
		bne.s	1$
		move	sr,d7
		move.l	(0,sp,d3.w*4),(a1)
		bra.s	cas1_done
1$		move	sr,d7
		move.l	d0,(0,sp,d1.w*4)

cas1_done	move.w	64(sp),d0
		and.w	#$FFF0,d0
		and.w	#$000F,d7
		or.w	d7,d0
		move.w	d0,64(sp)
		move.l	a2,d0			;new pc = end of the ea extension words
		move.l	d0,66(sp)
	IFD	AMITOSH_RING8
		or.w	#$8000,64(sp)
	ENDC
		movem.l	(sp)+,d0-d7/a0-a6
		addq.l	#4,sp
		rte

cas2_other	lea	c_cother(pc),a0
		addq.l	#1,(a0)
cas2_notmine	movem.l	(sp)+,d0-d7/a0-a6
		addq.l	#4,sp
		move.l	c_old(pc),-(sp)		;chain to the previous handler (frame stays as it was)
		rts
_Cas2BlobEnd

*
* ULONG Cas2GetVec(void): the current vector 61 (reads VBR)
*
_Cas2GetVec	movem.l	d1/a0-a1/a5-a6,-(sp)
		move.l	_SysBase,a6
		lea	1$,a5
		JSRLIB	Supervisor
		movem.l	(sp)+,d1/a0-a1/a5-a6
		rts
1$		movec	vbr,d1
		move.l	d1,a0
		move.l	$f4(a0),d0
		rte

*
* void Cas2SetVec(void *blob): store the old vector in the blob, point vector 61 at it
*
_Cas2SetVec	move.l	4(sp),a0
		movem.l	d0-d1/a0-a2/a5-a6,-(sp)
		move.l	_SysBase,a6
		lea	1$,a5
		JSRLIB	Supervisor
		JSRLIB	CacheClearU
		movem.l	(sp)+,d0-d1/a0-a2/a5-a6
		rts
1$		move	sr,d0
		ori	#$0700,sr
		movec	vbr,d1
		move.l	d1,a1
		move.l	$f4(a1),d1
		lea	24(a0),a2		;the vector: the handler code behind the 24 data bytes
		cmp.l	a2,d1			;already pointing at the blob?
		beq.s	2$
		move.l	d1,4(a0)		;previous vector
		move.l	a2,$f4(a1)
2$		move	d0,sr
		rte

*
* Direct A-line vector (pref directaline)
*
* Vector 10 of the Amiga's table points here, so a Mac system call does not go
* through exec's trap dispatcher and TrapHandlerAsm. The Mac stays in user mode;
* the effect is that of "doaline". Everything that is not our task in user mode
* goes to the previous vector. Position independent, copied to its own memory.
* Layout: 'ALIN' (0), previous vector (4), emulation task (8), exec base (12),
* number of Mac traps (16), code (20).
* After ShapeShifter's own A-line vector (MacEmul.asm "NewLineA",
* Copyright (c) Christian Bauer, ISC licence), with a task and mode test.
*
		CNOP	0,4
_AlineBlobStart	dc.l	'ALIN'
al_old		dc.l	0
al_task		dc.l	0
al_sys		dc.l	0
al_count	dc.l	0

al_entry	move.l	a0,-(sp)
		move.l	al_sys(pc),a0		;never address 4: the Mac owns it
		move.l	276(a0),a0		;ThisTask
		cmpa.l	al_task(pc),a0
		bne.s	al_chain
		btst	#5,4(sp)		;from supervisor mode: not the Mac
		bne.s	al_chain
		lea	al_count(pc),a0
		addq.l	#1,(a0)
		move.l	usp,a0
		move.l	8(sp),-(a0)		;frame to the Mac stack: pc low, format
		move.l	4(sp),-(a0)		;sr, pc high
		bset	#5,(a0)			;faked supervisor bit
		move.l	a0,usp
		andi.w	#$001f,4(sp)		;stay in user mode, keep the condition codes
		move.l	$28.w,6(sp)		;continue in the Mac's A-line handler
		move.l	(sp)+,a0
		rte
al_chain	move.l	(sp)+,a0
		move.l	al_old(pc),-(sp)	;the stack is as the CPU left it
		rts
		CNOP	0,4
_AlineBlobEnd

*
* Direct privilege violation vector (pref directtraps)
*
* The same for vector 8: a privileged instruction of the Mac goes straight to
* "doprivviol" (2.5 us less per instruction on a 68060 at 50 MHz than through
* exec). Only for our task, from user mode and with the pc in the Mac's memory:
* exec's own Supervisor() raises this exception on purpose and stays exec's.
* Layout: 'PRIV' (0), previous vector (4), emulation task (8), exec base (12),
* handler (16), lowest (20) and end (24) of the Mac's memory, code (28).
*
		CNOP	0,4
_PrivBlobStart	dc.l	'PRIV'
pv_old		dc.l	0
pv_task		dc.l	0
pv_sys		dc.l	0
pv_handler	dc.l	0
pv_lo		dc.l	0
pv_hi		dc.l	0

pv_entry	move.l	a0,-(sp)
		move.l	pv_sys(pc),a0
		move.l	276(a0),a0		;ThisTask
		cmpa.l	pv_task(pc),a0
		bne.s	pv_chain
		btst	#5,4(sp)		;from supervisor mode: not the Mac
		bne.s	pv_chain
		move.l	6(sp),a0		;pc
		cmpa.l	pv_lo(pc),a0
		bcs.s	pv_chain
		cmpa.l	pv_hi(pc),a0
		bcc.s	pv_chain
		move.l	(sp),a0			;the slot stays: doprivviol keeps d0 there
		move.l	pv_handler(pc),-(sp)
		rts
pv_chain	move.l	(sp)+,a0
		move.l	pv_old(pc),-(sp)
		rts
		CNOP	0,4
_PrivBlobEnd

*
* ULONG VecGet(ULONG offset) / void VecSet(ULONG offset, ULONG value):
* a vector in the table at VBR
*
_VecGet		move.l	4(sp),d1
		movem.l	a5-a6,-(sp)
		move.l	_SysBase,a6
		lea	1$,a5
		JSRLIB	Supervisor
		movem.l	(sp)+,a5-a6
		rts
1$		movec	vbr,a0
		move.l	(a0,d1.l),d0
		rte

_VecSet		move.l	4(sp),d1
		move.l	8(sp),d0
		movem.l	a5-a6,-(sp)
		move.l	_SysBase,a6
		lea	1$,a5
		JSRLIB	Supervisor
		movem.l	(sp)+,a5-a6
		rts
1$		movec	vbr,a0
		move.l	d0,(a0,d1.l)
		rte

*
* Timing test (pref alinetest), before the Mac starts: void AlineTestLoop(ULONG n)
* executes n A-line traps; AlineTestStub stands in for the Mac's handler at $28.
*
_AlineTestLoop	move.l	4(sp),d1
1$		dc.w	$a000
		subq.l	#1,d1
		bne.s	1$
		rts

_AlineTestStub	move.l	2(sp),d0		;pc of the trap word
		addq.l	#2,d0
		addq.l	#8,sp
		move.l	d0,-(sp)
		rts

*
* Startup timing of one EmulOp exception in each form (main_amiga.cpp).
* EmulTestHandler is the task's trap handler meanwhile: skip the word.
*
_EmulTestOld	dc.w	$713f			;unused EmulOp number
		rts
_EmulTestNew	dc.w	$fe7f			;the same, F-line form
		rts

_EmulTestHandler
		cmp.l	#4,(sp)			;illegal instruction
		beq.s	1$
		cmp.l	#11,(sp)		;F-line
		beq.s	1$
		move.l	_OldTrapHandler,-(sp)
		rts
1$		addq.l	#4,sp
		addq.l	#2,2(sp)
		rte

*
* Move VBR away from 0 if neccessary
*

_MoveVBR	movem.l	d0-d1/a0-a1/a5-a6,-(sp)
		move.l	_SysBase,a6

		lea	getvbr,a5		;VBR at 0?
		JSRLIB	Supervisor
		tst.l	d0
		bne.s	1$

		move.l	#$400,d0		;Yes, allocate memory for new table
		move.l	#MEMF_PUBLIC,d1
		JSRLIB	AllocMem
		tst.l	d0
		beq.s	1$

		JSRLIB	Disable

		move.l	d0,a5			;Copy old table
		move.l	d0,a1
		sub.l	a0,a0
		move.l	#$400,d0
		JSRLIB	CopyMem
		JSRLIB	CacheClearU

		move.l	a5,d0			;Set VBR
		lea	setvbr,a5
		JSRLIB	Supervisor

		JSRLIB	Enable

1$		movem.l	(sp)+,d0-d1/a0-a1/a5-a6
		rts

getvbr		movec	vbr,d0
		rte

setvbr		movec	d0,vbr
		rte

*
* Disable 68060 Super Bypass mode
*

_DisableSuperBypass
		movem.l	d0-d1/a0-a1/a5-a6,-(sp)
		move.l	_SysBase,a6

		lea	dissb,a5
		JSRLIB	Supervisor

		movem.l	(sp)+,d0-d1/a0-a1/a5-a6
		rts

		MACHINE	68060

dissb		movec	pcr,d0
		bset	#5,d0
		movec	d0,pcr
		rte

		MACHINE	68020

*
* Execute 68k subroutine (must be ended with rts)
* r->a[7] and r->sr are unused!
*

; void Execute68k(uint32 addr, M68kRegisters *r);
_Execute68k
		move.l	4(sp),d0		;Get arguments
		move.l	8(sp),a0

		movem.l	d2-d7/a2-a6,-(sp)	;Save registers

		move.w	_EmulatedSR,-(sp)	;(restored in supervisor mode only)
		move.b	_SV+SV_INHIBIT,-(sp)
		move.l	a0,-(sp)		;Push pointer to M68kRegisters on stack
		pea	1$			;Push return address on stack
		move.l	d0,-(sp)		;Push pointer to 68k routine on stack
		tst.w	_SuperOn
		beq.s	3$
		SUPER_PREPARE
3$		movem.l	(a0),d0-d7/a0-a6	;Load registers from M68kRegisters

		tst.w	_SuperOn
		beq.s	4$
		clr.w	-(sp)			;condition codes
		jmp	_SuperEnter
4$		rts				;Jump into 68k routine

1$		tst.w	_SuperOn
		beq.s	2$
		SUPER_LEAVE
2$		move.l	a6,-(sp)		;Save a6
		move.l	4(sp),a6		;Get pointer to M68kRegisters
		movem.l	d0-d7/a0-a5,(a6)	;Save d0-d7/a0-a5 to M68kRegisters
		move.l	(sp)+,56(a6)		;Save a6 to M68kRegisters
		addq.l	#4,sp			;Remove pointer from stack

		tst.w	_SuperOn
		beq.s	6$
		move.b	(sp),_SV+SV_INHIBIT
		move.w	2(sp),_EmulatedSR
		bra.s	5$
6$		CHECK_SR
5$		addq.l	#4,sp
		movem.l	(sp)+,d2-d7/a2-a6	;Restore registers
		rts

*
* Execute MacOS 68k trap
* r->a[7] and r->sr are unused!
*

; void Execute68kTrap(uint16 trap, M68kRegisters *r);
_Execute68kTrap
		move.l	4(sp),d0		;Get arguments
		move.l	8(sp),a0

		movem.l	d2-d7/a2-a6,-(sp)	;Save registers

		move.w	_EmulatedSR,-(sp)
		move.b	_SV+SV_INHIBIT,-(sp)
		tst.w	_SuperOn
		beq.s	3$
		SUPER_PREPARE
3$		move.l	a0,-(sp)		;Push pointer to M68kRegisters on stack
		move.w	d0,-(sp)		;Push trap word on stack
		subq.l	#8,sp			;Create fake A-Line exception frame
		movem.l	(a0),d0-d7/a0-a6	;Load registers from M68kRegisters

		move.l	a2,-(sp)		;Save a2 and d2
		move.l	d2,-(sp)
		lea	1$,a2			;a2 points to return address
		move.w	16(sp),d2		;Load trap word into d2

		tst.w	_SuperOn
		beq.s	4$
		pea	([$28.w],10)
		clr.w	-(sp)
		jmp	_SuperEnter
4$		jmp	([$28.w],10)		;Jump into MacOS A-Line handler

1$		tst.w	_SuperOn
		beq.s	2$
		SUPER_LEAVE
2$		move.l	a6,-(sp)		;Save a6
		move.l	6(sp),a6		;Get pointer to M68kRegisters
		movem.l	d0-d7/a0-a5,(a6)	;Save d0-d7/a0-a5 to M68kRegisters
		move.l	(sp)+,56(a6)		;Save a6 to M68kRegisters
		addq.l	#6,sp			;Remove pointer and trap word from stack

		tst.w	_SuperOn
		beq.s	6$
		move.b	(sp),_SV+SV_INHIBIT
		move.w	2(sp),_EmulatedSR
		bra.s	5$
6$		CHECK_SR
5$		addq.l	#4,sp
		movem.l	(sp)+,d2-d7/a2-a6	;Restore registers
		rts

*
* Exception handler of main task (for interrupts)
*

NEST_MAX	equ	4		;as NestSP[] in main_amiga.cpp

;
; Calibration loops (pref profile, profile_amiga.cpp). Position independent:
; copied to other memory and run there. d0.l = repetitions, a0 = 1 KB of data.
; The ALU loop is the one of Amitosh Control's "alu" benchmark, so its time per
; repetition compares directly with the Mac results.
;
		XDEF	_CalibStart
		XDEF	_CalibMem
		XDEF	_CalibEnd
		XDEF	_ReadCACR

		cnop	0,16
_CalibStart:
		movem.l	d2-d7,-(sp)
		move.l	#12345,d1
		moveq	#7,d6
		move.l	#$10001,d7
		move.w	#77,d4
		moveq	#3,d5
		moveq	#0,d2
		moveq	#99,d3
.l		add.l	d1,d2
		sub.l	d3,d2
		mulu.w	d4,d5
		lsl.l	#3,d2
		lsr.l	#2,d2
		move.l	d3,d7
		divu.w	d6,d7
		eor.l	d2,d1
		ror.l	#5,d1
		add.l	d5,d3
		subq.l	#1,d0
		bne.s	.l
		movem.l	(sp)+,d2-d7
		rts

		cnop	0,16
_CalibMem:				;one repetition: subroutine call, memory read and write
		moveq	#0,d1
.l		move.l	d0,d1
		and.w	#$00ff,d1
		bsr.s	.s
		subq.l	#1,d0
		bne.s	.l
		rts
.s		add.l	d0,(a0,d1.w*4)
		rts
_CalibEnd:

; ULONG ReadCACR(void): the raw cache control register
_ReadCACR:
		movem.l	a5-a6,-(sp)
		move.l	_SysBase,a6
		lea	.super(pc),a5
		jsr	-30(a6)			;Supervisor()
		movem.l	(sp)+,a5-a6
		rts
.super		dc.w	$4e7a,$0002		;movec cacr,d0
		rte

; ULONG ReadSSPBase(void): where the supervisor stack really starts, that is the
; address above the frame of an exception taken from user mode. Normally
; ExecBase->SysStkUpper; lower if something left data on that stack.
		XDEF	_ReadSSPBase
		XDEF	_SspDrop
_ReadSSPBase:
		movem.l	a5-a6,-(sp)
		move.l	_SysBase,a6
		lea	.super(pc),a5
		jsr	-30(a6)			;Supervisor()
		movem.l	(sp)+,a5-a6
		rts
.super		move.l	sp,d0
		addq.l	#8,d0
		rte

; ULONG SspDrop(ULONG base, ULONG bytes): take bytes (a multiple of 4) off the
; supervisor stack, but only if its base (as ReadSSPBase) is exactly base - bytes,
; that is, if precisely those bytes were left there since base was measured.
; Returns the base found (before any drop). For QuitEmulator: quitting inside
; our task exception leaves exec's Exception() return address there for good.
_SspDrop	movem.l	d2/a5-a6,-(sp)
		movem.l	16(sp),d1-d2		;d1 base, d2 bytes
		move.l	_SysBase,a6
		lea	.drop(pc),a5
		jsr	-30(a6)			;Supervisor()
		movem.l	(sp)+,d2/a5-a6
		rts
.drop		ori	#$0700,sr		;nothing in between
		lea	8(sp),a0		;the base: above Supervisor()'s format 0 frame
		move.l	a0,d0
		tst.l	d2
		beq.s	1$
		sub.l	d2,d1
		cmp.l	a0,d1			;exactly those bytes?
		bne.s	1$
		move.l	4(sp),4(sp,d2.l)	;move the frame up over them (upper half first)
		move.l	(sp),(sp,d2.l)
		add.l	d2,sp
1$		rte

; Profiler hook: no registers changed (the condition codes are)
PROF		MACRO
		tst.w	_ProfOn
		beq.s	.noprof\@
		movem.l	d0-d1/a0-a1,-(sp)
		jsr	\1
		movem.l	(sp)+,d0-d1/a0-a1
.noprof\@
		ENDM

_ExceptionHandlerAsm
		move.l	d0,-(sp)		;Save d0
		addq.l	#1,_ExcDepth		;exec's Exception() has its return address on the
						;supervisor stack until we return (QuitEmulator, SspDrop)

		and.l	#SIGBREAKF_CTRL_C,d0	;CTRL-C?
		bne	2$

		movem.l	a0-a1,-(sp)		;Amitosh: keep the stack for the HEARTBEAT log
		lea	12(sp),a0		;(above a0/a1 and the saved d0)
		lea	_ExcStack,a1
		moveq	#48-1,d0
6$		move.l	(a0)+,(a1)+
		dbra	d0,6$
		addq.l	#1,_exc_count
		movem.l	(sp)+,a0-a1

		PROF	_prof_irq_enter
		move.w	_EmulatedSR,d0		;Interrupts enabled in emulated SR?
		and.w	#$0700,d0
		bne	8$
		tst.l	_in_emulop		;(statistics)
		beq.s	7$
		addq.l	#1,_irq_nested
		tst.l	_cur_op
		beq.s	7$
		addq.l	#1,_irq_inop
7$		PROF	_prof_irq_deliver
		move.w	#$0064,-(sp)		;Yes, fake interrupt stack frame
		pea	1$
		move.w	_EmulatedSR,d0
		move.w	d0,-(sp)
		or.w	#$2100,d0		;Set interrupt level in SR, enter (virtual) supervisor mode
		move.w	d0,_EmulatedSR
		tst.w	_NestIrq		;pref nestirq
		beq.s	9$

; exec has taken the interrupt signal out of tc_SigExcept until this handler
; returns. Put it back, so that Mac code which lowers its mask gets further
; interrupts, up to NEST_MAX levels (each costs an exec context on the Mac stack).
		movem.l	d0-d1/a0-a1,-(sp)
		move.l	_nest_depth,d0
		lea	_NestSP,a0
10$		tst.l	d0			;forget levels that never returned here:
		beq.s	11$			;their stack is not above us any more
		cmp.l	-4(a0,d0.l*4),sp
		blo.s	11$
		subq.l	#1,d0
		bra.s	10$
11$		cmp.l	#NEST_MAX,d0
		blo.s	12$
		moveq	#NEST_MAX-1,d0
12$		move.l	sp,(a0,d0.l*4)
		addq.l	#1,d0
		move.l	d0,_nest_depth
		cmp.l	_irq_depth_max,d0
		bls.s	13$
		move.l	d0,_irq_depth_max
13$		cmp.l	#NEST_MAX,d0
		bhs.s	14$			;deepest level: no further exceptions
		move.l	_IRQSigMask,d0
		move.l	d0,d1
		JSRLIB	SetExcept		;a pending signal is taken here, masked
14$		movem.l	(sp)+,d0-d1/a0-a1

9$		move.l	$64.w,-(sp)		;Jump to MacOS interrupt handler
		rts

1$		PROF	_prof_irq_return
		tst.w	_NestIrq
		bne.s	15$
		move.l	(sp)+,d0		;Restore d0
		subq.l	#1,_ExcDepth
		rts

15$		movem.l	d0-d1/a0-a1/a6,-(sp)
		move.l	_SysBase,a6
		moveq	#0,d0			;off again while unwinding
		move.l	_IRQSigMask,d1
		JSRLIB	SetExcept
		tst.l	_nest_depth
		beq.s	16$
		subq.l	#1,_nest_depth
16$		tst.w	_nest_missed		;a signal was used up while masked:
		beq.s	17$			;raise it again, exec delivers it
		clr.w	_nest_missed		;when we return
		tst.l	_InterruptFlags
		beq.s	17$
		move.l	_MainTask,a1
		move.l	_IRQSigMask,d0
		JSRLIB	Signal
17$		movem.l	(sp)+,d0-d1/a0-a1/a6
		move.l	(sp)+,d0		;the signals exec re-enables
		or.l	_IRQSigMask,d0
		subq.l	#1,_ExcDepth
		rts

8$		move.w	#1,_nest_missed		;(only read with pref nestirq)
		tst.l	_in_emulop		;masked: delivered after the EmulOp
		beq.s	18$
		addq.l	#1,_irq_held
18$		PROF	_prof_irq_masked
		move.l	(sp)+,d0		;Restore d0
		subq.l	#1,_ExcDepth
		rts

2$		tst.l	_quit_force		;forced quit (QuitWatch): do not wait for DOS
		bne.s	21$
		JSRLIB	Forbid			;Waiting for Dos signal?
		sub.l	a1,a1
		JSRLIB	FindTask
		move.l	d0,a0
		move.l	TC_SIGWAIT(a0),d0
		move.l	TC_SIGRECVD(a0),d1
		JSRLIB	Permit
		btst	#SIGB_DOS,d0
		beq	3$
		btst	#SIGB_DOS,d1
		bne	5$

		bra.s	3$
21$		sub.l	a1,a1
		JSRLIB	FindTask
		move.l	d0,a0
3$		lea	TC_SIZE(a0),a0		;No, remove pending Dos packets
		JSRLIB	GetMsg

		move.w	_EmulatedSR,d0
		or.w	#$0700,d0		;Disable all interrupts
		move.w	d0,_EmulatedSR
		moveq	#0,d0			;Disable all exception signals
		moveq	#-1,d1
		JSRLIB	SetExcept
		jsr	_quit_emulator		;CTRL-C, quit emulator (does not return)
4$		move.l	(sp)+,d0
		subq.l	#1,_ExcDepth
		rts

5$		move.l	#1,_amiga_quit_request	;not now: remember it (EMUL_OP_IRQ, tick_func)
		bra	4$

*
* Trap handler of main task
*

_TrapHandlerAsm:
	IFEQ	INFO_LEVEL-1002
	move.w	([6,a0]),-(sp)
	move.w	#0,-(sp)
	move.l	(4+6,a0),-(sp)
	PUTMSG	0,'%s/TrapHandlerAsm:  addr=%08lx  opcode=%04lx'
	lea	(2*4,sp),sp
	ENDC

	IFD	AMITOSH_TRACE
		movem.l	d0-d1/a0-a1,-(sp)
		pea	16(sp)
		jsr	_TraceTrap
		addq.l	#4,sp
		movem.l	(sp)+,d0-d1/a0-a1
	ENDC

		cmp.l	#4,(sp)			;Illegal instruction?
		beq.s	doillinstr
		cmp.l	#10,(sp)		;A-Line exception?
		beq.s	doaline
		cmp.l	#8,(sp)			;Privilege violation?
		beq.s	doprivviol

		cmp.l	#9,(sp)			;Trace?
		beq	dotrace
		cmp.l	#3,(sp)			;Illegal Address?
		beq.s	doilladdr
		cmp.l	#11,(sp)		;F-Line exception
		beq.s	dofline
		cmp.l	#5,(sp)			;Zero divide, CHK, TRAPV: the Mac's own
		blo.s	3$			;errors when raised by Mac code
		cmp.l	#7,(sp)
		bls	domacexc
3$

		cmp.l	#32,(sp)
		blt	1$
		cmp.l	#47,(sp)
		ble	doTrapXX		; Vector 32-47 : TRAP #0 - 15 Instruction Vectors

1$:
		cmp.l	#48,(sp)
		blt	2$
		cmp.l	#55,(sp)
		ble	doTrapFPU
2$:
	IFEQ	INFO_LEVEL-1009
	PUTMSG	0,'%s/TrapHandlerAsm:  stack=%08lx %08lx %08lx %08lx'
	ENDC

trapcrash	move.l	(sp),_CrashVector	;Amitosh: record it, the old handler
		move.l	d0,(sp)			;cannot cope with the Mac context
		move.l	a6,(sp)
		move.l	usp,a6
		move.l	a6,-10(a6)		;Push USP (a7)
		move.l	6(sp),-(a6)		;Push PC
		move.w	4(sp),-(a6)		;Push SR
		subq.l	#4,a6			;Skip saved USP
		move.l	(sp),-(a6)		;Push old a6
		movem.l	d0-d7/a0-a5,-(a6)	;Push remaining registers
		move.l	a6,usp
		add.w	#12,sp
		andi	#$d8ff,sr		;Switch to user mode, enable interrupts
		move.l	a6,-(sp)
		jsr	_TrapCrashHandler	;does not return

;
; Zero divide (5), CHK (6), TRAPV (7): format 2 frame (6 words) on every 68020+.
; Raised by Mac code (pc in Mac RAM or ROM) they go to the Mac's handler, as on a
; Mac and as in ShapeShifter: the Mac shows "error type 4" and quits the
; application. Before, any of them parked Amitosh with a crash report (an
; application's bug took the emulation down). Raised elsewhere (Amitosh's own code
; in an EmulOp): crash report as before.
;
domacexc	movem.l	d0/a0-a1,-(sp)		;0 d0, 4 a0, 8 a1, 12 vector, 16 SR, 18 PC, 22 format, 24 address
		move.l	18(sp),d0
		sub.l	_RAMBaseMac,d0
		cmp.l	_RAMSize,d0
		blo.s	1$
		move.l	18(sp),d0
		sub.l	_ROMBaseMac,d0
		cmp.l	_ROMSize,d0
		blo.s	1$
		movem.l	(sp)+,d0/a0-a1
		bra	trapcrash
1$		addq.l	#1,_MacExcCount		;HEARTBEAT macexc: which instruction
		move.l	12(sp),_MacExcVector
		move.l	18(sp),_MacExcPC
		move.l	24(sp),_MacExcAddr
		move.l	12(sp),d0
		lsl.l	#2,d0
		move.l	d0,a1			;Mac vector (the Mac's table is at 0)
		move.l	usp,a0
		move.l	24(sp),-(a0)		;Copy the 6-word frame to the user stack
		move.l	20(sp),-(a0)
		move.l	16(sp),-(a0)
		or.w	#$2000,(a0)		;set Supervisor bit in SR
		move.l	(a1),-(a0)		;Mac handler, taken by the rts below
		move.l	a0,usp
		movem.l	(sp)+,d0/a0-a1
		lea	4+12(sp),sp		;Remove vector number and frame
		andi	#$d8ff,sr		;Switch to user mode, enable interrupts
		rts

*
* TRAP #0 - 15 Instruction Vectors
*

doTrapXX:
	IFEQ	INFO_LEVEL-1009
	PUTMSG	0,'%s/doTrapXX:  stack=%08lx %08lx %08lx %08lx'
	ENDC

		movem.l	a0/d0,-(sp)		;Save a0,d0
		move.l	(2*4,sp),d0		;vector number 32-47

		move.l	usp,a0			;Get user stack pointer
		move.l	(4*4,sp),-(a0)		;Copy 4-word stack frame to user stack
		move.l	(3*4,sp),-(a0)
		move.l	a0,usp			;Update USP
		or.w	#$2000,(a0)		;set Supervisor bit in SR

		lsl.l	#2,d0			;convert vector number to vector offset
		move.l	d0,a0
		move.l	(a0),d0			;get mac trap vector

		move.l	usp,a0			;Get user stack pointer
		move.l	d0,-(a0)		;store vector offset as return address
		move.l	a0,usp			;Update USP

		movem.l	(sp)+,a0/d0		;Restore a0,d0
		add.w	#3*4,sp			;Remove vector number and 4-word frame from the supervisor
						;stack (Basilisk took 8: every Mac TRAP #n left 4 bytes there)

		andi	#$d8ff,sr		;Switch to user mode, enable interrupts
		rts


*
* FPU Exception Instruction Vectors
*

doTrapFPU:
		move.l	d0,(sp)
		fmove.l	fpcr,d0
		and.w	#$00ff,d0		;disable FPU exceptions
		fmove.l	d0,fpcr
		move.l	(sp)+,d0		;Restore d0
		rte


*
* trace Vector
*

dotrace
	IFD	AMITOSH_RING8
		addq.l	#4,sp			;diagnostic build: trace exceptions only feed the ring, execution goes on
		rte
	ENDC
	IFEQ	INFO_LEVEL-1009
	PUTMSG	0,'%s/dotrace:  stack=%08lx %08lx %08lx %08lx'
	ENDC

		move.l	a0,(sp)			;Save a0
		move.l	usp,a0			;Get user stack pointer

	IFEQ	INFO_LEVEL-1009
	move.l	(12,a0),-(sp)
	move.l	(8,a0),-(sp)
	move.l	(4,a0),-(sp)
	move.l	(0,a0),-(sp)
	move.l	a0,-(sp)
	move.l	a7,-(sp)
	PUTMSG	0,'%s/dotrace:  sp=%08lx  usp=%08lx (%08lx %08lx %08lx %08lx)'
	lea	(6*4,sp),sp
	ENDC

		move.l	3*4(sp),-(a0)		;Copy 6-word stack frame to user stack
		move.l	2*4(sp),-(a0)
		move.l	1*4(sp),-(a0)
		move.l	a0,usp			;Update USP
		or.w	#$2000,(a0)		;set Supervisor bit in SR
		move.l	(sp)+,a0		;Restore a0

		lea	6*2(sp),sp		;Remove exception frame from supervisor stack
		andi	#$18ff,sr		;Switch to user mode, enable interrupts, disable trace

		move.l	$24.w,-(sp)		;Jump to MacOS exception handler
		rts


*
* A-Line handler: call MacOS A-Line handler
*

doaline		move.l	a0,(sp)			;Save a0
		move.l	usp,a0			;Get user stack pointer
		move.l	8(sp),-(a0)		;Copy stack frame to user stack
		move.l	4(sp),-(a0)
		move.l	a0,usp			;Update USP

		or.w	#$2000,(a0)		;set Supervisor bit in SR
		move.l	(sp)+,a0		;Restore a0

		addq.l	#8,sp			;Remove exception frame from supervisor stack
		andi	#$d8ff,sr		;Switch to user mode, enable interrupts

;		and.w	#$f8ff,_EmulatedSR	;enable interrupts in EmulatedSR

		move.l	$28.w,-(sp)		;Jump to MacOS exception handler
		rts

*
* F-Line handler: call F-Line exception handler
*

dofline		cmp.w	#$002c,10(sp)		;format 0 frame: one of our words (emulop_code.h)?
		bne.s	dofline_mac
		move.l	d0,-(sp)
		move.w	([6+4,sp]),d0
		sub.w	#$fe40,d0
		cmp.w	#$fe83-$fe40,d0
		movem.l	(sp)+,d0		;keeps the flags
		bls	doillinstr
dofline_mac	addq.l	#1,_FlineMacCount	;not ours: the Mac's handler gets it (a Sad Mac
		move.l	6(sp),_FlineMacPC	;0000000F/0000000A if it is the ROM's)
		move.l	a0,(sp)			;Save a0
		move.l	usp,a0			;Get user stack pointer
		move.l	8(sp),-(a0)		;Copy stack frame to user stack
		move.l	4(sp),-(a0)
		move.l	a0,usp			;Update USP
		or.w	#$2000,(a0)		;set Supervisor bit in SR
		move.l	(sp)+,a0		;Restore a0

		addq.l	#8,sp			;Remove exception frame from supervisor stack
		andi	#$d8ff,sr		;Switch to user mode, enable interrupts

		and.w	#$f8ff,_EmulatedSR	;enable interrupts in EmulatedSR

		move.l	$2c.w,-(sp)		;Jump to MacOS exception handler
		rts

*
* Illegal address handler
*

doilladdr:
	IFEQ	INFO_LEVEL-1009
	PUTMSG	0,'%s/doilladdr:  stack=%08lx %08lx %08lx %08lx'
	ENDC

		move.l	a0,(sp)			;Save a0

		move.l	usp,a0			;Get user stack pointer
		move.l	3*4(sp),-(a0)		;Copy 6-word stack frame to user stack
		move.l	2*4(sp),-(a0)
		move.l	1*4(sp),-(a0)
		move.l	a0,usp			;Update USP
		or.w	#$2000,(a0)		;set Supervisor bit in SR
		move.l	(sp)+,a0		;Restore a0

		lea	6*2(sp),sp		;Remove exception frame from supervisor stack
		andi	#$d8ff,sr		;Switch to user mode, enable interrupts

		move.l	$0c.w,-(sp)		;Jump to MacOS exception handler
		rts


*
* Illegal instruction handler: call IllInstrHandler() (which calls EmulOp())
*   to execute extended opcodes (see emul_op.h)
*

doillinstr	movem.l	a0/d0,-(sp)
		move.w	([6+2*4,sp]),d0
		cmp.w	#$7327,d0		;pref supervisor: patched fsave/frestore
		beq	fp_save
		cmp.w	#$735f,d0
		beq	fp_restore
		cmp.w	#$fe82,d0		;the same, F-line form (emulop_code.h)
		beq	fp_save
		cmp.w	#$fe83,d0
		beq	fp_restore
		cmp.w	#$fe40,d0
		blo.s	illop_old
		cmp.w	#$fe81,d0
		bhi.s	illop_old
		cmp.w	d0,d0			;ours: Z set
		bra.s	illop_test
illop_old	and.w	_EmulOpMask,d0		;$fd00: also 73xx (patched movec)
		cmp.w	#$7100,d0
illop_test
	IFEQ	INFO_LEVEL-1009
	move.l	d0,-(sp)
	PUTMSG	0,'%s/doillinst:  d0=%08lx stack=%08lx %08lx %08lx %08lx'
	lea	(1*4,sp),sp
	ENDC
		movem.l	(sp)+,a0/d0
		beq	1$

		move.l	a0,(sp)			;Save a0
		move.l	usp,a0			;Get user stack pointer
		move.l	8(sp),-(a0)		;Copy stack frame to user stack
		move.l	4(sp),-(a0)
		move.l	a0,usp			;Update USP
		or.w	#$2000,(a0)		;set Supervisor bit in SR
		move.l	(sp)+,a0		;Restore a0

		add.w	#3*4,sp			;Remove exception frame from supervisor stack
		andi	#$d8ff,sr		;Switch to user mode, enable interrupts

		move.l	$10.w,-(sp)		;Jump to MacOS exception handler
		rts

1$:
		move.l	a6,(sp)			;Save a6
		move.l	usp,a6			;Get user stack pointer

		move.l	a6,-10(a6)		;Push USP (a7)
		move.l	6(sp),-(a6)		;Push PC
		move.w	4(sp),-(a6)		;Push SR
		subq.l	#4,a6			;Skip saved USP
		move.l	(sp),-(a6)		;Push old a6
		movem.l	d0-d7/a0-a5,-(a6)	;Push remaining registers
		move.l	a6,usp			;Update USP

		add.w	#12,sp			;Remove exception frame from supervisor stack
		andi	#$d8ff,sr		;Switch to user mode, enable interrupts

		move.l	a6,-(sp)		;Jump to IllInstrHandler() in main.cpp
		jsr	_IllInstrHandler
		addq.l	#4,sp

		movem.l	(sp)+,d0-d7/a0-a6	;Restore registers
		addq.l	#4,sp			;Skip saved USP (!!)
		tst.w	_SuperOn		;pref supervisor: Mac code runs there
		bne.s	2$
		rtr				;Return from exception
2$		jmp	_SuperEnter		;takes the same [ccr][pc]

*
* The patched fsave/frestore, faked as below in doprivviol. d0: opcode;
* (sp): saved d0, saved a0, vector number, sr, pc. Leaves [ccr][pc] on the
* Mac stack and returns the way an EmulOp does.
*
fp_save		move.l	usp,a0
		move.l	#$41000000,-(a0)	;idle frame
		moveq	#2,d0
		bra.s	fp_done
fp_restore	move.l	usp,a0
		addq.l	#4,a0
		moveq	#2,d0
fp_done		add.l	6+2*4(sp),d0		;new pc
		move.l	d0,-(a0)
		move.w	4+2*4(sp),d0		;sr
		and.w	#$001f,d0
		move.w	d0,-(a0)
		move.l	a0,usp
		movem.l	(sp)+,a0/d0
		lea	12(sp),sp		;vector number, sr, pc, format
		andi	#$d8ff,sr		;user mode
		tst.w	_SuperOn
		bne.s	1$
		rtr
1$		jmp	_SuperEnter

*
* Privilege violation handler: MacOS runs in supervisor mode,
*   so we have to emulate certain privileged instructions
*

_PrivViolEntry
doprivviol	addq.l	#1,_FlushCounts		;privileged instruction traps
		tst.w	_PrivLogOn
		beq.s	1$
		movem.l	d0-d1/a0-a1,-(sp)
		move.l	22(sp),-(sp)		;pc
		jsr	_PrivLogSite
		addq.l	#4,sp
		movem.l	(sp)+,d0-d1/a0-a1
1$
		move.l	d0,(sp)			;Save d0
		move.w	([6,sp]),d0		;Get instruction word

	IFEQ	INFO_LEVEL-1001
	move.w	([6,a0]),-(sp)
	move.w	#0,-(sp)
	PUTMSG	0,'%s/doprivviol:  opcode=%04lx'
	lea	(1*4,sp),sp
	ENDC

		cmp.w	#$40e7,d0		;move sr,-(sp)?
		beq	pushsr
		cmp.w	#$46df,d0		;move (sp)+,sr?
		beq	popsr

		cmp.w	#$007c,d0		;ori #xxxx,sr?
		beq	orisr
		cmp.w	#$027c,d0		;andi #xxxx,sr?
		beq	andisr

		cmp.w	#$46fc,d0		;move #xxxx,sr?
		beq	movetosrimm

		cmp.w	#$46ef,d0		;move (xxxx,sp),sr?
		beq	movetosrsprel
		cmp.w	#$46d7,d0		;move (sp),sr? (SCC LocalTalk drivers)
		beq	movetosrsp
		cmp.w	#$46d8,d0		;move (a0)+,sr?
		beq	movetosra0p
		cmp.w	#$46d9,d0		;move (a1)+,sr?
		beq	movetosra1p

		cmp.w	#$40f8,d0		;move sr,xxxx.w?
		beq	movefromsrabs
		cmp.w	#$40d0,d0		;move sr,(a0)?
		beq	movefromsra0
		cmp.w	#$40d7,d0		;move sr,(sp)?
		beq	movefromsrsp

		cmp.w	#$f327,d0		;fsave -(sp)?
		beq	fsavepush
		cmp.w	#$f35f,d0		;frestore (sp)+?
		beq	frestorepop
		cmp.w	#$f32d,d0		;fsave xxx(a5) ?
		beq	fsavea5
		cmp.w	#$f36d,d0		;frestore xxx(a5) ?
		beq	frestorea5

		cmp.w	#$4e73,d0		;rte?
		beq	pvrte

		cmp.w	#$40c0,d0		;move sr,d0?
		beq	movefromsrd0
		cmp.w	#$40c1,d0		;move sr,d1?
		beq	movefromsrd1
		cmp.w	#$40c2,d0		;move sr,d2?
		beq	movefromsrd2
		cmp.w	#$40c3,d0		;move sr,d3?
		beq	movefromsrd3
		cmp.w	#$40c4,d0		;move sr,d4?
		beq	movefromsrd4
		cmp.w	#$40c5,d0		;move sr,d5?
		beq	movefromsrd5
		cmp.w	#$40c6,d0		;move sr,d6?
		beq	movefromsrd6
		cmp.w	#$40c7,d0		;move sr,d7?
		beq	movefromsrd7

		cmp.w	#$46c0,d0		;move d0,sr?
		beq	movetosrd0
		cmp.w	#$46c1,d0		;move d1,sr?
		beq	movetosrd1
		cmp.w	#$46c2,d0		;move d2,sr?
		beq	movetosrd2
		cmp.w	#$46c3,d0		;move d3,sr?
		beq	movetosrd3
		cmp.w	#$46c4,d0		;move d4,sr?
		beq	movetosrd4
		cmp.w	#$46c5,d0		;move d5,sr?
		beq	movetosrd5
		cmp.w	#$46c6,d0		;move d6,sr?
		beq	movetosrd6
		cmp.w	#$46c7,d0		;move d7,sr?
		beq	movetosrd7

		cmp.w	#$4e7a,d0		;movec cr,x?
		beq	movecfromcr
		cmp.w	#$4e7b,d0		;movec x,cr?
		beq	movectocr

		cmp.w	#$f478,d0		;cpusha dc?
		beq	cpushadc
		cmp.w	#$f4f8,d0		;cpusha dc/ic?
		beq	cpushadcic

		cmp.w	#$4e69,d0		;move usp,a1
		beq	moveuspa1
		cmp.w	#$4e68,d0		;move usp,a0
		beq	moveuspa0

		cmp.w	#$4e61,d0		;move a1,usp
		beq	moved1usp

pv_unhandled	move.l	(sp),d0			;Unhandled instruction, jump to handler in main.cpp
		move.l	a6,(sp)			;Save a6
		move.l	usp,a6			;Get user stack pointer

		move.l	a6,-10(a6)		;Push USP (a7)
		move.l	6(sp),-(a6)		;Push PC
		move.w	4(sp),-(a6)		;Push SR
		subq.l	#4,a6			;Skip saved USP
		move.l	(sp),-(a6)		;Push old a6
		movem.l	d0-d7/a0-a5,-(a6)	;Push remaining registers
		move.l	a6,usp			;Update USP

		add.w	#12,sp			;Remove exception frame from supervisor stack
		andi	#$d8ff,sr		;Switch to user mode, enable interrupts

		move.l	a6,-(sp)		;Jump to PrivViolHandler() in main.cpp
		jsr	_PrivViolHandler
		addq.l	#4,sp

		movem.l	(sp)+,d0-d7/a0-a6	;Restore registers
		addq.l	#4,sp			;Skip saved USP
		rtr				;Return from exception

; move sr,-(sp)
pushsr		move.l	a0,-(sp)		;Save a0
		move.l	usp,a0			;Get user stack pointer
		move.w	8(sp),d0		;Get CCR from exception stack frame
		or.w	_EmulatedSR,d0		;Add emulated supervisor bits
		move.w	d0,-(a0)		;Store SR on user stack
		move.l	a0,usp			;Update USP
		move.l	(sp)+,a0		;Restore a0
		move.l	(sp)+,d0		;Restore d0
		addq.l	#2,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; move (sp)+,sr
popsr		move.l	a0,-(sp)		;Save a0
		move.l	usp,a0			;Get user stack pointer
		move.w	(a0)+,d0		;Get SR from user stack
		move.w	d0,8(sp)		;Store into CCR on exception stack frame
		and.w	#$00ff,8(sp)
		and.w	#$e700,d0		;Extract supervisor bits
		move.w	d0,_EmulatedSR		;And save them

		and.w	#$0700,d0		;Rethrow exception if interrupts are pending and reenabled
		bne	1$
		tst.l	_InterruptFlags
		beq	1$
		movem.l	d0-d1/a0-a1/a6,-(sp)
		move.l	_SysBase,a6
		move.l	_MainTask,a1
		move.l	_IRQSigMask,d0
		JSRLIB	Signal
		movem.l	(sp)+,d0-d1/a0-a1/a6
1$
		move.l	a0,usp			;Update USP
		move.l	(sp)+,a0		;Restore a0
		move.l	(sp)+,d0		;Restore d0
		addq.l	#2,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; ori #xxxx,sr
orisr		move.w	4(sp),d0		;Get CCR from stack
		or.w	_EmulatedSR,d0		;Add emulated supervisor bits
		or.w	([6,sp],2),d0		;Or with immediate value
		move.w	d0,4(sp)		;Store into CCR on stack
		and.w	#$00ff,4(sp)
		and.w	#$e700,d0		;Extract supervisor bits
		move.w	d0,_EmulatedSR		;And save them
		move.l	(sp)+,d0		;Restore d0
		addq.l	#4,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; andi #xxxx,sr
andisr		move.w	4(sp),d0		;Get CCR from stack
		or.w	_EmulatedSR,d0		;Add emulated supervisor bits
		and.w	([6,sp],2),d0		;And with immediate value
storesr4	move.w	d0,4(sp)		;Store into CCR on stack
		and.w	#$00ff,4(sp)
		and.w	#$e700,d0		;Extract supervisor bits
		move.w	d0,_EmulatedSR		;And save them

		and.w	#$0700,d0		;Interrupts pending and reenabled: take them now, before the next instruction
		bne.s	1$
		tst.l	_InterruptFlags
		bne	deliver_irq4
1$		move.l	(sp)+,d0		;Restore d0
		addq.l	#4,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; move #xxxx,sr
movetosrimm	move.w	([6,sp],2),d0		;Get immediate value
		bra.s	storesr4

; move (xxxx,sp),sr
movetosrsprel	move.l	a0,-(sp)		;Save a0
		move.l	usp,a0			;Get user stack pointer
		move.w	([10,sp],2),d0		;Get offset
		move.w	(a0,d0.w),d0		;Read word
		move.l	(sp)+,a0		;Restore a0
		bra.s	storesr4

; move (sp),sr: the word on top of the Mac stack, the stack stays
movetosrsp	move.l	a0,-(sp)		;Save a0
		move.l	usp,a0			;Get user stack pointer
		move.w	(a0),d0			;Read word
		move.l	(sp)+,a0		;Restore a0
		bra	storesr2

; move (a0)+,sr
movetosra0p	move.w	(a0)+,d0		;Read word
		bra	storesr2

; move (a1)+,sr
movetosra1p	move.w	(a1)+,d0		;Read word
		bra	storesr2

; move sr,xxxx.w
movefromsrabs	move.l	a0,-(sp)		;Save a0
		move.w	([10,sp],2),a0		;Get address
		move.w	8(sp),d0		;Get CCR
		or.w	_EmulatedSR,d0		;Add emulated supervisor bits
		move.w	d0,(a0)			;Store SR
		move.l	(sp)+,a0		;Restore a0
		move.l	(sp)+,d0		;Restore d0
		addq.l	#4,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; move sr,(a0)
movefromsra0	move.w	4(sp),d0		;Get CCR
		or.w	_EmulatedSR,d0		;Add emulated supervisor bits
		move.w	d0,(a0)			;Store SR
		move.l	(sp)+,d0		;Restore d0
		addq.l	#2,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; move sr,(sp)
movefromsrsp	move.l	a0,-(sp)		;Save a0
		move.l	usp,a0			;Get user stack pointer
		move.w	8(sp),d0		;Get CCR
		or.w	_EmulatedSR,d0		;Add emulated supervisor bits
		move.w	d0,(a0)			;Store SR
		move.l	(sp)+,a0		;Restore a0
		move.l	(sp)+,d0		;Restore d0
		addq.l	#2,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; fsave -(sp)
fsavepush	move.l	(sp),d0			;Restore d0
		move.l	a0,(sp)			;Save a0
		move.l	usp,a0			;Get user stack pointer
		move.l	#$41000000,-(a0)	;Push idle frame
		move.l	a0,usp			;Update USP
		move.l	(sp)+,a0		;Restore a0
		addq.l	#2,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; fsave xxx(a5)
fsavea5		move.l	(sp),d0			;Restore d0
		move.l	a0,(sp)			;Save a0
		move.l	a5,a0			;Get base register
		add.w	([6,sp],2),a0		;Add offset to base register
		move.l	#$41000000,(a0)		;Push idle frame
		move.l	(sp)+,a0		;Restore a0
		addq.l	#4,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; frestore (sp)+
frestorepop	move.l	(sp),d0			;Restore d0
		move.l	a0,(sp)			;Save a0
		move.l	usp,a0			;Get user stack pointer
		addq.l	#4,a0			;Nothing to do...
		move.l	a0,usp			;Update USP
		move.l	(sp)+,a0		;Restore a0
		addq.l	#2,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; frestore xxx(a5)
frestorea5	move.l	(sp),d0			;Restore d0
		move.l	a0,(sp)			;Save a0
		move.l	(sp)+,a0		;Restore a0
		addq.l	#4,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; rte
pvrte		movem.l	a0/a1,-(sp)		;Save a0 and a1
		move.l	usp,a0			;Get user stack pointer

		move.w	(a0)+,d0		;Get SR from user stack
		move.w	d0,8+4(sp)		;Store into CCR on exception stack frame
		and.w	#$c0ff,8+4(sp)
		and.w	#$e700,d0		;Extract supervisor bits
		move.w	d0,_EmulatedSR		;And save them
		move.l	(a0)+,10+4(sp)		;Store return address in exception stack frame

		move.w	(a0)+,d0		;get format word
		lsr.w	#7,d0			;get stack frame Id 
		lsr.w	#4,d0
		and.w	#$001e,d0
		move.w	(StackFormatTable,pc,d0.w),d0	; get total stack frame length
		subq.w	#4,d0			; count only extra words
		lea	16+4(sp),a1		; destination address (in supervisor stack)
		bra	1$

2$		move.w	(a0)+,(a1)+		; copy additional stack words back to supervisor stack
1$		dbf	d0,2$

		move.l	a0,usp			;Update USP
		movem.l	(sp)+,a0/a1		;Restore a0 and a1
		move.l	(sp)+,d0		;Restore d0

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; sizes of exceptions stack frames
StackFormatTable:
		dc.w	4			; Four-word stack frame, format $0
		dc.w	4			; Throwaway four-word stack frame, format $1
		dc.w	6			; Six-word stack frame, format $2
		dc.w	6			; MC68040 floating-point post-instruction stack frame, format $3
		dc.w	8			; MC68EC040 and MC68LC040 floating-point unimplemented stack frame, format $4
		dc.w	4			; Format $5
		dc.w	4			; Format $6
		dc.w	30			; MC68040 access error stack frame, Format $7
		dc.w	29			; MC68010 bus and address error stack frame, format $8
		dc.w	10			; MC68020 and MC68030 coprocessor mid-instruction stack frame, format $9
		dc.w	16			; MC68020 and MC68030 short bus cycle stack frame, format $a
		dc.w	46			; MC68020 and MC68030 long bus cycle stack frame, format $b
		dc.w	12			; CPU32 bus error for prefetches and operands stack frame, format $c
		dc.w	4			; Format $d
		dc.w	4			; Format $e
		dc.w	4			; Format $f

; move sr,dx
movefromsrd0	addq.l	#4,sp			;Skip saved d0
		moveq	#0,d0
		move.w	(sp),d0			;Get CCR
		or.w	_EmulatedSR,d0		;Add emulated supervisor bits
		addq.l	#2,2(sp)		;Skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

movefromsrd1	move.l	(sp)+,d0
		moveq	#0,d1
		move.w	(sp),d1
		or.w	_EmulatedSR,d1
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

movefromsrd2	move.l	(sp)+,d0
		moveq	#0,d2
		move.w	(sp),d2
		or.w	_EmulatedSR,d2
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

movefromsrd3	move.l	(sp)+,d0
		moveq	#0,d3
		move.w	(sp),d3
		or.w	_EmulatedSR,d3
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

movefromsrd4	move.l	(sp)+,d0
		moveq	#0,d4
		move.w	(sp),d4
		or.w	_EmulatedSR,d4
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

movefromsrd5	move.l	(sp)+,d0
		moveq	#0,d5
		move.w	(sp),d5
		or.w	_EmulatedSR,d5
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

movefromsrd6	move.l	(sp)+,d0
		moveq	#0,d6
		move.w	(sp),d6
		or.w	_EmulatedSR,d6
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

movefromsrd7	move.l	(sp)+,d0
		moveq	#0,d7
		move.w	(sp),d7
		or.w	_EmulatedSR,d7
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; move dx,sr
movetosrd0	move.l	(sp),d0
storesr2	move.w	d0,4(sp)
		and.w	#$00ff,4(sp)
		and.w	#$e700,d0
		move.w	d0,_EmulatedSR

		and.w	#$0700,d0		;Interrupts pending and reenabled: take them now, before the next instruction
		bne.s	1$
		tst.l	_InterruptFlags
		bne	deliver_irq2
1$		move.l	(sp)+,d0
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

movetosrd1	move.l	d1,d0
		bra.s	storesr2

movetosrd2	move.l	d2,d0
		bra.s	storesr2

movetosrd3	move.l	d3,d0
		bra.s	storesr2

movetosrd4	move.l	d4,d0
		bra.s	storesr2

movetosrd5	move.l	d5,d0
		bra.s	storesr2

movetosrd6	move.l	d6,d0
		bra.s	storesr2

movetosrd7	move.l	d7,d0
		bra.s	storesr2

; movec cr,x
movecfromcr	move.w	([6,sp],2),d0		;Get next instruction word

		cmp.w	#$8801,d0		;movec vbr,a0?
		beq.s	movecvbra0
		cmp.w	#$9801,d0		;movec vbr,a1?
		beq.s	movecvbra1
		cmp.w	#$A801,d0		;movec vbr,a2?
		beq.s	movecvbra2
		cmp.w	#$1801,d0		;movec vbr,d1?
		beq	movecvbrd1
		cmp.w	#$0002,d0		;movec cacr,d0?
		beq.s	moveccacrd0
		cmp.w	#$1002,d0		;movec cacr,d1?
		beq.s	moveccacrd1
		cmp.w	#$0003,d0		;movec tc,d0?
		beq.s	movectcd0
		cmp.w	#$1003,d0		;movec tc,d1?
		beq.s	movectcd1
		cmp.w	#$1000,d0		;movec sfc,d1?
		beq	movecsfcd1
		cmp.w	#$1001,d0		;movec dfc,d1?
		beq	movecdfcd1
		cmp.w	#$0806,d0		;movec urp,d0?
		beq	movecurpd0
		cmp.w	#$0807,d0		;movec srp,d0?
		beq.s	movecsrpd0
		cmp.w	#$0004,d0		;movec itt0,d0
		beq.s	movecitt0d0
		cmp.w	#$0005,d0		;movec itt1,d0
		beq.s	movecitt1d0
		cmp.w	#$0006,d0		;movec dtt0,d0
		beq.s	movecdtt0d0
		cmp.w	#$0007,d0		;movec dtt1,d0
		beq.s	movecdtt1d0

		move.w	d0,-(sp)		;movec vbr into any other register?
		and.w	#$0fff,d0
		cmp.w	#$0801,d0
		bne.s	.notvbr
		move.w	(sp)+,d0
		bra.s	movecvbrany
.notvbr		addq.l	#2,sp
		bra	pv_unhandled

; movec vbr,Rn for the registers not handled above: Rn = 0, as there. SoftwareFPU
; (Mac OS 7.5.5 image, loads only when there is no FPU: 68020/68030 Amigas) reads
; the VBR with "movec vbr,d7" from user mode below Mac OS 8.5.
movecvbrany	lsr.w	#8,d0
		lsr.w	#4,d0			;0-7 d0-d7, 8-15 a0-a7
		cmp.w	#15,d0			;a7: not emulated
		beq	pv_unhandled
		jmp	.vbrtab(pc,d0.w*4)
.vbrtab		clr.l	(sp)			;d0 (saved on the stack)
		bra.s	.vbrdone
		moveq	#0,d1
		bra.s	.vbrdone
		moveq	#0,d2
		bra.s	.vbrdone
		moveq	#0,d3
		bra.s	.vbrdone
		moveq	#0,d4
		bra.s	.vbrdone
		moveq	#0,d5
		bra.s	.vbrdone
		moveq	#0,d6
		bra.s	.vbrdone
		moveq	#0,d7
		bra.s	.vbrdone
		sub.l	a0,a0
		bra.s	.vbrdone
		sub.l	a1,a1
		bra.s	.vbrdone
		sub.l	a2,a2
		bra.s	.vbrdone
		sub.l	a3,a3
		bra.s	.vbrdone
		sub.l	a4,a4
		bra.s	.vbrdone
		sub.l	a5,a5
		bra.s	.vbrdone
		sub.l	a6,a6
.vbrdone	move.l	(sp)+,d0
		addq.l	#4,2(sp)
		rte

; movec cacr,d0
moveccacrd0	move.l	(sp)+,d0
		move.l	#$3111,d0		;All caches and bursts on
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec cacr,d1
moveccacrd1	move.l	(sp)+,d0
		move.l	#$3111,d1		;All caches and bursts on
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec vbr,a0
movecvbra0	move.l	(sp)+,d0
		sub.l	a0,a0			;VBR always appears to be at 0
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec vbr,a1
movecvbra1	move.l	(sp)+,d0
		sub.l	a1,a1			;VBR always appears to be at 0
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec vbr,a2
movecvbra2	move.l	(sp)+,d0
		sub.l	a2,a2			;VBR always appears to be at 0
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec vbr,d1
movecvbrd1	move.l	(sp)+,d0
		moveq.l	#0,d1			;VBR always appears to be at 0
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec tc,d0
movectcd0	addq.l	#4,sp
		moveq	#0,d0			;MMU is always off
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec tc,d1	+jl+
movectcd1	move.l	(sp)+,d0		;Restore d0
		moveq	#0,d1			;MMU is always off
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec sfc,d1	+jl+
movecsfcd1	move.l	(sp)+,d0		;Restore d0
		moveq	#0,d1
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec dfc,d1	+jl+
movecdfcd1	move.l	(sp)+,d0		;Restore d0
		moveq	#0,d1
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

movecurpd0		; movec urp,d0	+jl+
movecsrpd0		; movec srp,d0
movecitt0d0		; movec itt0,d0
movecitt1d0		; movec itt1,d0
movecdtt0d0		; movec dtt0,d0
movecdtt1d0		; movec dtt1,d0
		addq.l	#4,sp
		moveq.l	#0,d0			;MMU is always off
		addq.l	#4,2(sp)		;skip instruction

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec x,cr
movectocr	move.w	([6,sp],2),d0		;Get next instruction word

		cmp.w	#$0801,d0		;movec d0,vbr?
		beq.s	movectovbr
		cmp.w	#$1801,d0		;movec d1,vbr?
		beq.s	movectovbr
		cmp.w	#$A801,d0		;movec a2,vbr?
		beq.s	movectovbr
		cmp.w	#$0002,d0		;movec d0,cacr?
		beq.s	movectocacr
		cmp.w	#$1002,d0		;movec d1,cacr?
		beq.s	movectocacr
		cmp.w	#$1000,d0		;movec d1,sfc?
		beq.s	movectoxfc
		cmp.w	#$1001,d0		;movec d1,dfc?
		beq.s	movectoxfc

		bra	pv_unhandled

; movec x,vbr
movectovbr	move.l	(sp)+,d0		;Ignore moves to VBR
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec dx,cacr
movectocacr	addq.l	#1,_FlushCounts+4	;cpusha/cacr traps
		move.l	6(sp),_FlushCounts+16	;(sp: d0, sr, pc)
		movem.l	d1/a0-a1/a6,-(sp)	;Move to CACR, clear caches
		move.l	_SysBase,a6
		JSRLIB	CacheClearU
		movem.l	(sp)+,d1/a0-a1/a6
		move.l	(sp)+,d0
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; movec x,sfc
; movec x,dfc
movectoxfc	move.l	(sp)+,d0		;Ignore moves to SFC, DFC
		addq.l	#4,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

; cpusha
cpushadc
cpushadcic
	IFEQ	INFO_LEVEL-1003
	move.l	(4),-(sp)
	move.l	d0,-(sp)
	PUTMSG	0,'%s/cpushadc:  opcode=%04lx  Execbase=%08lx'
	lea	(2*4,sp),sp
	ENDC
		addq.l	#1,_FlushCounts+4	;cpusha/cacr traps
		move.l	6(sp),_FlushCounts+16
		movem.l	d1/a0-a1/a6,-(sp)	;Clear caches
		move.l	_SysBase,a6
		JSRLIB	CacheClearU
		movem.l	(sp)+,d1/a0-a1/a6
		move.l	(sp)+,d0
		addq.l	#2,2(sp)
		rte


; Interrupt delivery on the spot. The Mac has just lowered its interrupt mask
; (move to sr / andi to sr) with an interrupt pending. Instead of signalling the
; main task (the exception handler then lands at an arbitrary later place) push
; a Mac interrupt frame (format/vector word, return pc, sr) on the user stack,
; enter the Mac's level 1 handler at ([$64]) and take the (virtual) supervisor
; state with the interrupt mask raised, exactly like ExceptionHandlerAsm.
; Entered with (sp) = saved d0, 4(sp) = frame sr, 6(sp) = frame pc.
deliver_irq4	moveq	#4,d0			;length of the interrupted instruction
		bra.s	deliver_irq
deliver_irq2	moveq	#2,d0
deliver_irq	move.l	a0,-(sp)		;Save a0
		move.l	usp,a0
		move.w	#$0064,-(a0)		;format 0, vector offset $64
		add.l	10(sp),d0		;return pc = next instruction
		move.l	d0,-(a0)
		move.w	_EmulatedSR,d0
		or.w	8(sp),d0		;full SR: emulated bits + ccr
		move.w	d0,-(a0)
		move.l	a0,usp
		move.w	_EmulatedSR,d0
		or.w	#$2100,d0		;level 1 interrupt, supervisor
		move.w	d0,_EmulatedSR
		clr.w	8(sp)			;ccr
		move.l	$64.w,10(sp)		;continue in the Mac interrupt handler
		move.l	(sp)+,a0
		move.l	(sp)+,d0
		rte

; move usp,a1	+jl+
moveuspa1	move.l	(sp)+,d0
		move	usp,a1
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1009
	move.l	a1,-(sp)
	move.l	a7,-(sp)
	PUTMSG	0,'%s/moveuspa1:  a7=%08lx  a1=%08lx'
	lea	(2*4,sp),sp
	ENDC

		rte

; move usp,a0	+jl+
moveuspa0	move.l	(sp)+,d0
		move	usp,a0
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1009
	move.l	a0,-(sp)
	move.l	a7,-(sp)
	PUTMSG	0,'%s/moveuspa0:  a7=%08lx  a0=%08lx'
	lea	(2*4,sp),sp
	ENDC

		rte

; move a1,usp	+jl+
moved1usp	move.l	(sp)+,d0
		move	a1,usp
		addq.l	#2,2(sp)

	IFEQ	INFO_LEVEL-1001
	move.l	(4),-(sp)
	PUTMSG	0,'%s/doprivviol END:  Execbase=%08lx'
	lea	(1*4,sp),sp
	ENDC
		rte

;
; Trigger NMI (Pop up debugger)
;

_AsmTriggerNMI	move.l	d0,-(sp)		;Save d0
		move.w	#$007c,-(sp)		;Yes, fake NMI stack frame
		pea	1$
		move.w	_EmulatedSR,d0
		and.w	#$f8ff,d0		;Set interrupt level in SR
		move.w	d0,-(sp)
		move.w	d0,_EmulatedSR

		move.l	$7c.w,-(sp)		;Jump to MacOS NMI handler
		rts

1$		move.l	(sp)+,d0		;Restore d0
		rts


CopyTrapStack:
		movem.l	d0/a0/a1,-(sp)

		move.w	(5*4+6,sp),d0		;get format word
		lsr.w	#7,d0			;get stack frame Id 
		lsr.w	#4,d0
		and.w	#$001e,d0
		move.w	(StackFormatTable,pc,d0.w),d0	; get total stack frame length

		lea	(5*4,sp),a0		;get start of exception stack frame
		move.l	usp,a1			;Get user stack pointer
		bra	1$

2$		move.w	(a0)+,(a1)+		; copy additional stack words back to supervisor stack
1$		dbf	d0,2$

		move.l	(3*4,sp),-(a0)		;copy return address to new top of stack 
		move.l	a0,sp
		rts

*
* QuickDraw acceleration (qdaccel_amiga.cpp, include/qdaccel.h). Once the
* System is up the Mac's BitBlt vector ($1A00) points at one of these. Same
* technique as ShapeShifter's MacEmulQDAccel.asm (Christian Bauer, ISC); our
* own code. Registers as QuickDraw passes them: a2 source rect, a3 destination
* rect, a4 source PixMap, a5 destination PixMap, a6 the caller's frame.
* Anything not taken goes on to the old routine with every register intact.
*
		XDEF	_PrivPushMask7
		XDEF	_PrivPushMask6
		XDEF	_PrivPushSet6

*
* Pref privinline: "move sr,-(sp)" followed by "ori #$0700,sr" is the Mac's way
* of switching interrupts off for a moment (queues, Memory Manager, drivers).
* In user mode each of the two is a privilege violation, about 8 us on a 68060
* at 50 MHz, and a boot of 7.5.5 makes 40,000 such pairs. The six bytes are
* replaced by a jsr to one of these (privinline.h): same result, no trap.
*   in:  (sp) return address
*   out: (sp) the SR word as pushsr would have pushed it (EmulatedSR's high
*        byte, the condition codes below), EmulatedSR masked, condition codes
*        and all registers unchanged
* _PrivPushMask7: ori #$0700     _PrivPushMask6: ori #$0600
* _PrivPushSet6:  ori #$0600 + andi #$feff (the mask ends as 6)
*
_PrivPushMask7	move.w	ccr,-(sp)		;[ccr.w][ret.l]
		move.l	d0,-(sp)
		move.l	6(sp),d0		;return address
		move.w	4(sp),8(sp)		;condition codes into the low byte of the SR word
		move.b	_EmulatedSR,8(sp)	;its high byte
		move.l	d0,4(sp)
		or.b	#$07,_EmulatedSR
		move.l	(sp)+,d0
		move.w	4(sp),ccr
		rts

_PrivPushMask6	move.w	ccr,-(sp)
		move.l	d0,-(sp)
		move.l	6(sp),d0
		move.w	4(sp),8(sp)
		move.b	_EmulatedSR,8(sp)
		move.l	d0,4(sp)
		or.b	#$06,_EmulatedSR
		move.l	(sp)+,d0
		move.w	4(sp),ccr
		rts

_PrivPushSet6	move.w	ccr,-(sp)
		move.l	d0,-(sp)
		move.l	6(sp),d0
		move.w	4(sp),8(sp)
		move.b	_EmulatedSR,8(sp)
		move.l	d0,4(sp)
		or.b	#$06,_EmulatedSR
		and.b	#$fe,_EmulatedSR
		move.l	(sp)+,d0
		move.w	4(sp),ccr
		rts

		XDEF	_QDBltDirect
		XDEF	_QDBltDirty
		XDEF	_QDBltOp
		XREF	_QDBltOld
		XREF	_QDScreenBase
		XREF	_QDHeight
		XREF	_QDDirtyBands
		XREF	_QDSkips
		XREF	_QDSmall
		XREF	_QDAll
		XREF	_QDMinPix
		XREF	_QDMinHalf

* The Mac draws into the card's memory: fills, inverts and screen-to-screen
* copies go to the host (one EmulOp, d0 = 1 when it did the work). The quick
* tests here keep the EmulOp off every other call (text, off-screen drawing,
* rectangles too small to be worth the card).
_QDBltDirect	movem.l	d0-d2,-(sp)
		tst.l	_QDAll			;pref qdaccellog: every call to the host
		bne.s	qd_call
		move.l	(a5),d0			;destination baseAddr
		cmp.l	_QDScreenBase,d0
		bne.s	qd_skip
		move.l	_QDMinHalf,d1		;smallest copy or invert, pixels
		move.w	-152(a6),d2		;transfer mode
		beq.s	1$			;srcCopy
		cmp.w	#10,d2			;patXor
		beq.s	2$
		cmp.w	#8,d2			;patCopy
		bne.s	qd_skip
		move.l	_QDMinPix,d1		;smallest fill, pixels
		bra.s	2$
1$		move.l	(a4),d0			;srcCopy: the source must be the screen too
		cmp.l	_QDScreenBase,d0
		bne.s	qd_skip
2$		move.w	6(a3),d0		;destination width (before the clip)
		sub.w	2(a3),d0
		ble.s	qd_skip
		move.w	4(a3),d2		;height
		sub.w	(a3),d2
		ble.s	qd_skip
		mulu.w	d2,d0
		cmp.l	d1,d0
		blo.s	qd_small
qd_call		movem.l	(sp)+,d0-d2
		move.l	d0,-(sp)
_QDBltOp	dc.w	$713b			;EmulOp QDACCEL (the install writes the form in use)
		tst.l	d0
		movem.l	(sp)+,d0		;movem leaves the flags alone
		beq.s	qd_old
		rts
qd_small	addq.l	#1,_QDSmall
		bra.s	qd_rest
qd_skip		addq.l	#1,_QDSkips
qd_rest		movem.l	(sp)+,d0-d2
qd_old		move.l	_QDBltOld,-(sp)
		rts

* The Mac draws into a frame buffer the presenter copies: the Mac's own
* routine draws, and the 16-row bands of the destination rectangle are
* marked for the presenter, which looks at them at its next tick.
_QDBltDirty	movem.l	d0-d2/a0,-(sp)
		move.l	(a5),d0
		cmp.l	_QDScreenBase,d0
		bne.s	9$
		move.w	6(a5),d2		;bounds.top
		move.w	(a3),d0			;destination top, local
		sub.w	d2,d0
		bpl.s	1$
		moveq	#0,d0
1$		move.w	4(a3),d1		;bottom
		sub.w	d2,d1
		cmp.w	_QDHeight+2,d1
		ble.s	2$
		move.w	_QDHeight+2,d1
2$		cmp.w	d0,d1
		ble.s	9$
		subq.w	#1,d1
		lsr.w	#4,d0			;first band
		lsr.w	#4,d1			;last band
		sub.w	d0,d1
		lea	_QDDirtyBands,a0
		add.w	d0,a0
3$		st	(a0)+
		dbra	d1,3$
9$		movem.l	(sp)+,d0-d2/a0
		move.l	_QDBltOld,-(sp)
		rts

		END
