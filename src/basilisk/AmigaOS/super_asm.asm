*
* super_asm.asm - the Mac in 68k supervisor mode (pref supervisor), docs/SUPERVISOR.md
*
* Amitosh. GNU General Public License v2 or later, see COPYING.
*
* The scheduler patches (ExitIntr, LaunchPoint, the IntSchedule path), the idea
* of one vector handler with a task test and the 68060 FPU task switch patch are
* taken from ShapeShifter (MacEmul.asm, MacEmulPatches.asm),
* Copyright (c) 2001 Christian Bauer, ISC licence:
*
*   Permission to use, copy, modify, and/or distribute this software for any
*   purpose with or without fee is hereby granted, provided that the above
*   copyright notice and this permission notice appear in all copies.
*   THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
*   WITH REGARD TO THIS SOFTWARE.
*
* Unlike ShapeShifter only Mac code runs in supervisor mode. EmulOps and all
* host code stay in user mode on the Mac stack, as without the pref:
*
*   Mac code    supervisor, A7 = SSP = Mac stack, USP = a private block where
*               exec saves our context when it preempts us
*   host code   user, A7 = USP = Mac stack, SSP = the Amiga's system stack
*
* An EmulOp (illegal instruction vector) turns the frame into what exec's trap
* dispatcher would give TrapHandlerAsm. The way back is the "illegal" at
* SuperEnter, which expects [ccr.w][pc.l] on the stack, as "rtr" does.
*

		INCLUDE	"exec/types.i"
		INCLUDE	"exec/nodes.i"
		INCLUDE	"exec/lists.i"
		INCLUDE	"exec/tasks.i"
		INCLUDE	"exec/execbase.i"

		XDEF	_SuperBlobStart
		XDEF	_SuperBlobEnd
		XDEF	_SuperEnter
		XDEF	_SuperStart
		XDEF	_SuperGetSSP

		XREF	_SysBase

; struct super_vars (super_amiga.h)
SV_ESR		equ	0		;uint16 *EmulatedSR
SV_IRQ		equ	4		;uint32 *InterruptFlags
SV_PUSP		equ	8		;USP while in Mac code
SV_ASSP		equ	12		;the Amiga's SSP
SV_INMAC	equ	16		;byte: Mac code runs (or is preempted)
SV_DONTSW	equ	17		;byte: being switched out
SV_INHIBIT	equ	18		;byte: no Mac interrupts (Execute68k)
SV_FORCE	equ	19		;byte: forced quit asked
SV_NEXIT	equ	20
SV_NSWITCH	equ	24
SV_NLAUNCH	equ	28
SV_NDELIVER	equ	32
SV_NLEAVE	equ	36
SV_NUSP		equ	40

		SECTION	text,CODE
		MACHINE	68020

*
* The resident blob: position independent, copied to its own memory. Data
* offsets are fixed, super_amiga.cpp fills them in.
*
		CNOP	0,4
_SuperBlobStart	dc.l	'SUPV'			;0
sb_sys		dc.l	0			;4  exec base (the Mac owns address 4)
sb_task		dc.l	0			;8  emulation task, 0 = pass everything on
sb_vars		dc.l	0			;12 struct super_vars
sb_trap		dc.l	0			;16 TrapHandlerAsm
sb_enter	dc.l	0			;20 pc of SuperEnter
sb_oldexit	dc.l	0			;24
sb_oldlaunch	dc.l	0			;28
sb_is060	dc.l	0			;32
sb_entries	dc.w	sb_vector-_SuperBlobStart	;36
		dc.w	sb_exitintr-_SuperBlobStart	;38
		dc.w	sb_launch-_SuperBlobStart	;40
		dc.w	sb_quit-_SuperBlobStart		;42
sb_old		ds.l	64			;44 previous vectors $000-$0FC
sb_quit		dc.w	0			;M68K_EMUL_OP_SHUTDOWN (filled in)

*
* One handler for every vector we take. Stack after the three pushes:
* d0 (0), a0 (4), target slot (8), sr (12), pc (14), format/vector (18)
*
sb_vector	subq.l	#4,sp
		move.l	a0,-(sp)
		move.l	d0,-(sp)
		moveq	#0,d0
		move.w	18(sp),d0
		and.w	#$0fff,d0		;vector offset
		move.l	sb_sys(pc),a0
		move.l	ThisTask(a0),a0
		cmpa.l	sb_task(pc),a0
		bne.s	sb_chain
		btst	#5,12(sp)
		beq.s	sb_user

		move.l	sb_vars(pc),a0
		tst.b	SV_INMAC(a0)
		beq.s	sb_chain		;our own Supervisor() code
		cmp.w	#$10,d0
		bne.s	1$
		move.l	14(sp),a0		;EmulOp or patched privileged instruction?
		move.w	(a0),a0
		move.l	d0,-(sp)
		move.w	a0,d0
		and.w	#$fd00,d0
		cmp.w	#$7100,d0
		movem.l	(sp)+,d0		;(movem keeps the flags)
		beq	sb_leave
		bra.s	sb_mac
1$		cmp.w	#$2c,d0			;F-line form of the same (emulop_code.h)?
		bne.s	3$
		cmp.w	#$002c,18(sp)		;format 0 frame
		bne.s	3$
		move.l	14(sp),a0
		move.l	d0,-(sp)
		move.w	(a0),d0
		sub.w	#$fe40,d0
		cmp.w	#$fe83-$fe40,d0
		movem.l	(sp)+,d0
		bls	sb_leave
3$		tst.l	sb_is060(pc)		;68060.library keeps the FPU vectors
		beq.s	sb_mac
		cmp.w	#$c0,d0
		bhs.s	sb_chain
		cmp.w	#$2c,d0
		bne.s	sb_mac
		move.l	14(sp),a0
		move.l	d0,-(sp)
		move.w	(a0),d0
		and.w	#$fe00,d0		;coprocessor 1 = FPU
		cmp.w	#$f200,d0
		movem.l	(sp)+,d0
		beq.s	sb_chain
sb_mac		cmp.w	#$28,d0
		beq.s	2$
		cmp.w	#$24,d0
		beq.s	2$
		movem.l	d1/a1,-(sp)		;remember it for the log
		move.l	sb_vars(pc),a1
		move.l	44(a1),d1
		addq.l	#1,44(a1)
		and.w	#7,d1
		lea	48(a1,d1.w*8),a1
		move.l	14+8(sp),(a1)+		;pc
		move.w	d0,(a1)+
		move.w	12+8(sp),(a1)		;sr
		movem.l	(sp)+,d1/a1
2$		move.w	d0,a0			;through the Mac's table at 0
		move.l	(a0),8(sp)
		bra.s	sb_go

sb_user		cmp.w	#$10,d0
		bne.s	sb_chain
		move.l	14(sp),a0
		cmpa.l	sb_enter(pc),a0
		beq	sb_toenter
sb_chain	lea	sb_old(pc),a0
		move.l	(a0,d0.w),8(sp)
sb_go		move.l	(sp)+,d0
		move.l	(sp)+,a0
		rts

; Mac code -> host: continue in TrapHandlerAsm as from exec's trap dispatcher
sb_leave	move	#$2700,sr
		lea	20(sp),a0
		move.l	a0,usp			;USP = Mac stack above the frame
		move.l	sp,a0			;saved d0/a0 and the frame
		move.l	sb_vars(pc),d0
		exg	d0,a0
		move.l	SV_ASSP(a0),sp		;the Amiga's system stack
		addq.l	#1,SV_NLEAVE(a0)
		clr.b	SV_INMAC(a0)
		move.l	SV_ESR(a0),a0
		exg	d0,a0			;a0: Mac stack data, d0: &EmulatedSR
		move.l	16(a0),-(sp)		;pc low, format
		move.l	12(a0),-(sp)		;sr, pc high
		move.l	a1,-(sp)
		move.l	d0,a1
		move.w	12(a0),d0
		and.w	#$e700,d0
		move.w	d0,(a1)			;EmulatedSR = the Mac's SR
		move.l	(sp)+,a1
		and.w	#$001f,(sp)		;"from user mode", condition codes kept
		pea	4.w			;vector number, as exec passes it
		move.l	sb_trap(pc),-(sp)
		movem.l	(a0),d0/a0
		rts

; host -> Mac code. Our frame is on the Amiga stack and is dropped;
; USP -> [ccr.w][pc.l] on the Mac stack
sb_toenter	move	#$2700,sr
		movem.l	d1/a1,-(sp)		;d1, a1, d0, a0, slot, frame
		move.l	usp,a0
		move.w	(a0)+,d0		;ccr
		move.l	(a0)+,d1		;pc
		and.w	#$001f,d0
		clr.w	-(a0)			;format 0
		move.l	d1,-(a0)		;pc
		move.l	sb_vars(pc),a1
		move.l	SV_ESR(a1),a1
		move.w	(a1),d1
		and.w	#$2700,d1
		or.w	#$2000,d1
		or.w	d1,d0
		move.w	d0,-(a0)		;sr: a0 = the new SSP
		move.l	sb_vars(pc),a1
		st	SV_INMAC(a1)
		clr.b	SV_DONTSW(a1)
		move.l	a0,16(sp)		;into the target slot
		moveq	#0,d0			;deliver an interrupt now?
		and.w	#$0700,d1
		bne.s	1$
		tst.b	SV_INHIBIT(a1)
		bne.s	1$
		move.l	SV_IRQ(a1),a0
		tst.l	(a0)
		beq.s	1$
		addq.l	#1,SV_NDELIVER(a1)
		moveq	#1,d0
1$		move.l	SV_PUSP(a1),a1
		move.l	a1,usp
		tst.l	d0
		movem.l	(sp)+,d1/a1		;movem and movea keep the flags
		movem.l	(sp)+,d0/a0
		movea.l	(sp),sp			;SSP = Mac stack
		bne.s	sb_irq
		rte
sb_irq		move.w	#$0064,6(sp)		;level 1 interrupt
		move	#$2100,sr
		move.l	$64.w,-(sp)
		rts

*
* ExitIntr: (sp) = exec base for a6, then d0-d1/a0-a1/a5-a6, then the frame.
* Only an interrupt that hit our Mac code is handled here; everything else goes
* to the original, unchanged.
*
sb_exitintr	move.l	a0,-(sp)
		move.l	4(sp),a0
		move.l	ThisTask(a0),a0
		cmpa.l	sb_task(pc),a0
		movea.l	(sp)+,a0
		bne.s	sb_exitold
		btst	#5,28(sp)
		beq.s	sb_exitold
		move.l	a0,-(sp)
		move.l	sb_vars(pc),a0
		tst.b	SV_INMAC(a0)
		movea.l	(sp)+,a0
		beq.s	sb_exitold

		move.l	(sp)+,a6
		move.l	sb_vars(pc),a5
		addq.l	#1,SV_NEXIT(a5)
		tst.b	SV_DONTSW(a5)
		bne	sb_exitout
		cmp.b	#$20,24(sp)		;supervisor, no trace, ISP, IPL 0
		bne	sb_exitout
		btst	#2,$dff01d		;SOFTINT enabled: not inside a soft interrupt
		beq	sb_exitout
		tst.b	TDNestCnt(a6)
		bge.s	sb_deliver
		tst.w	SysFlags(a6)		;scheduling attention?
		bpl.s	sb_deliver

; IntSchedule
		move.l	ThisTask(a6),a1
		move	#$2700,sr
		and.w	#$7fff,SysFlags(a6)	;SF_SAR
		btst	#TB_EXCEPT,TC_FLAGS(a1)
		bne.s	sb_switch
		lea	TaskReady(a6),a0
		cmp.l	LH_TAILPRED(a0),a0
		beq.s	sb_noswitch
		move.l	LH_HEAD(a0),a0
		move.b	LN_PRI(a0),d1
		cmp.b	LN_PRI(a1),d1
		bgt.s	sb_switch
		btst	#6,SysFlags(a6)		;SB_TQE (bit 14)
		beq.s	sb_noswitch
sb_switch	st	SV_DONTSW(a5)		;no second switch until launched again
		addq.l	#1,SV_NSWITCH(a5)
		move.l	usp,a0			;a Mac "move to usp" must not reach exec:
		cmpa.l	SV_PUSP(a5),a0		;exec saves our context below USP
		beq.s	1$
		addq.l	#1,SV_NUSP(a5)
		move.l	SV_PUSP(a5),a0
		move.l	a0,usp
1$		lea	TaskReady(a6),a0
		jsr	-270(a6)		;Enqueue
		move.b	#TS_READY,TC_STATE(a1)
		move	#$2000,sr
		movem.l	(sp)+,d0-d1/a0-a1/a5
		move.l	(sp),-(sp)		;into exec's Switch, a6 on the stack
		move.l	-52(a6),4(sp)
		move.l	(sp)+,a6
		rts
sb_noswitch	move	#$2000,sr

sb_deliver	tst.b	SV_INHIBIT(a5)
		bne.s	sb_exitout
		tst.b	SV_FORCE(a5)
		beq.s	1$
		clr.b	SV_FORCE(a5)
		lea	sb_quit(pc),a0		;the Mac executes the shutdown EmulOp
		move.l	a0,26(sp)
		bra.s	sb_exitout
1$		move.l	SV_IRQ(a5),a0
		tst.l	(a0)
		beq.s	sb_exitout
		addq.l	#1,SV_NDELIVER(a5)
		and.w	#$f000,30(sp)
		or.w	#$0064,30(sp)
		movem.l	(sp)+,d0-d1/a0-a1/a5-a6
		move	#$2100,sr
		move.l	$64.w,-(sp)
		rts

sb_exitout	movem.l	(sp)+,d0-d1/a0-a1/a5-a6
		rte
sb_exitold	move.l	sb_oldexit(pc),-(sp)
		rts

*
* ex_LaunchPoint: a3 = the task about to run
*
sb_launch	cmpa.l	sb_task(pc),a3
		bne.s	1$
		move	#$2700,sr		;until the task's own SR is back
		move.l	a0,-(sp)
		move.l	sb_vars(pc),a0
		clr.b	SV_DONTSW(a0)
		addq.l	#1,SV_NLAUNCH(a0)
		move.l	(sp)+,a0
1$		move.l	sb_oldlaunch(pc),-(sp)
		rts
		CNOP	0,4
_SuperBlobEnd

*
* Back into Mac code: jmp here with [ccr.w][pc.l] on the stack
*
_SuperEnter	illegal

; void SuperStart(uint32 pc): first entry, does not return
_SuperStart	move.l	4(sp),-(sp)
		clr.w	-(sp)
		bra.s	_SuperEnter

; uint32 SuperGetSSP(void): the supervisor stack pointer a user task sees
_SuperGetSSP	movem.l	a5-a6,-(sp)
		move.l	_SysBase,a6
		lea	1$,a5
		jsr	-30(a6)			;Supervisor
		movem.l	(sp)+,a5-a6
		rts
1$		lea	8(sp),a0
		move.l	a0,d0
		rte

		END
