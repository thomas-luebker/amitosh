* ReserveLow.asm - "Prepare Amitosh": keep the low Chip RAM free for the Mac
*
* Adapted for Amitosh from ReserveLow 1.1 (11.11.2026) by Laine Jones,
* https://github.com/lainejones/ShapeShifter commit 7b8373d, src/ReserveLow.asm.
* The part that stays in memory (from "What stays in memory" on) and the method
* are unchanged. Changes: started by prep_start.asm (Shell or Workbench);
* PrepareEmul.asm is linked in as the fallback where ReserveLow cannot work;
* the restart goes through PrepareEmul's disk check, flush and inhibit; also
* looks at the supervisor stack; A1200 and FORCE switches; Amitosh texts.
*
* ISC License
*
* Copyright (c) 2001 Christian Bauer <www.cebix.net>
*
* Permission to use, copy, modify, and/or distribute this software for any
* purpose with or without fee is hereby granted, provided that the above
* copyright notice and this permission notice appear in all copies.
*
* THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
* WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
* MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
* ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
* WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
* ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
* OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
*
*
* Which way is taken:
*   chip memory header at $2000 or higher  nothing to do
*   CHECK                                  report only (5: not reserved)
*   left mouse button or Caps Lock         nothing (FORCE overrides Caps Lock)
*   A1200 switch                           PrepareEmul
*   PrepareEmul's KickTag is resident      it did not work, no further restart
*   ExecBase or supervisor stack below $4020, or ReserveLow's restart did not
*   keep the memory free                   PrepareEmul
*   else                                   ReserveLow (reserves up to $4000)
* No step restarts twice, so a Startup-Sequence cannot loop.

		INCLUDE	"exec/types.i"
		INCLUDE	"exec/nodes.i"
		INCLUDE	"exec/lists.i"
		INCLUDE	"exec/memory.i"
		INCLUDE	"exec/execbase.i"
		INCLUDE	"exec/libraries.i"
		INCLUDE	"exec/io.i"
		INCLUDE	"devices/inputevent.i"
		INCLUDE	"lvo/exec_lib.i"
		INCLUDE	"lvo/dos_lib.i"

		XREF	_SysBase
		XREF	_DOSBase
		XREF	_wbstart
		XREF	PrepareEmulRun		;PrepareEmul.asm
		XREF	RestartMe		;PrepareEmul.asm: check disks, flush, reboot
		XREF	_busy			;set when RestartMe would not restart
		XREF	_dmb_S_A1200
		XDEF	_main

LOWTOP		= $4000			;Chip memory starts here afterwards
NEWFIRST	= LOWTOP+MH_SIZE	;... and its first free chunk here or above
_LVOPeekQualifier = -42			;input.device

; What the module found, for the next run
ST_NOTRUN	= 0
ST_DONE		= 1
ST_NOTKEPT	= 2			;Something is allocated in the low memory already
ST_NOCHIP	= 3
ST_EXECLOW	= 4
ST_SKIPPED	= 5			;Left mouse button held at that reset
MINLEFT		= 65536			;What the first chunk must still hold

CALL		MACRO
		jsr	_LVO\1(a6)
		ENDM

		SECTION	"CODE",CODE,CHIP

; d0: return code, 0 reserved (or restarting), 5 not reserved
_main		move.l	_SysBase,a6
		move.w	AttnFlags(a6),d0
		btst	#AFB_68020,d0
		beq	NoGood
		cmp.w	#37,LIB_VERSION(a6)
		blo	NoGood

		lea	ArgArray,a0		;A1200,FORCE,CHECK,QUIET
		clr.l	(a0)+
		clr.l	(a0)+
		clr.l	(a0)+
		clr.l	(a0)
		clr.l	_busy
		clr.l	_dmb_S_A1200
		tst.l	_wbstart		;Workbench: no command line
		bne	2$
		move.l	_DOSBase,a6
		move.l	#Template,d1
		move.l	#ArgArray,d2
		moveq	#0,d3
		CALL	ReadArgs
		move.l	d0,d1
		bne	1$
		lea	TxtUsage(pc),a0
		bsr	Say
		moveq	#20,d0
		rts
1$		CALL	FreeArgs		;switches only: the values stay valid

; Reserved already? (by either way, or by another tool)
2$		bsr	ChipHeader
		tst.l	d0
		beq	NoGood
		cmp.l	#$2000,d0
		blo	NotReserved
		lea	TxtIsReserved(pc),a0
		bsr	SayUnlessQuiet
		tst.l	ArgArray+8
		bne	3$
		bsr	KickTagResident		;As before: with its KickTag in place
		beq	3$			; PrepareEmul still moves the VBR
		bsr	PrepareEmulRun
3$		moveq	#0,d0
		rts

NotReserved	tst.l	ArgArray+8		;CHECK: say so, change nothing
		beq	1$
		lea	TxtNotReserved(pc),a0
		bra	Refuse

; Left mouse button held down, or Caps Lock on: leave everything alone
1$		btst	#6,$bfe001
		bne	2$
		lea	TxtButton(pc),a0
		bra	Refuse
2$		tst.l	ArgArray+4		;FORCE
		bne	3$
		bsr	CapsLock
		beq	3$
		lea	TxtCapsLock(pc),a0
		bra	Refuse

3$		tst.l	ArgArray		;A1200: PrepareEmul's Cold/CoolCapture way
		beq	4$
		move.l	#1,_dmb_S_A1200
		bra	Fallback

; PrepareEmul has had its restart already and the memory is still not free:
; do not start another round
4$		bsr	KickTagResident
		beq	5$
		lea	TxtPrepFailed(pc),a0
		bra	Refuse

; Our module is in memory and the memory is not reserved
5$		bsr	OurModule		;a0: CoolEntry in memory
		beq	6$
		cmp.l	#ST_SKIPPED,CoolStatus-CoolEntry(a0)
		bne	51$
		lea	TxtSkipped(pc),a0
		bra	Refuse
51$		bsr	Unhook			;It did not work: out of the way
		lea	TxtFailed(pc),a0
		bsr	Say
		bra	Fallback

; ExecBase (with its jump table) or the supervisor stack in the low memory:
; only PrepareEmul can move those
6$		move.l	_SysBase,a6
		move.l	a6,d0
		moveq	#0,d1
		move.w	LIB_NEGSIZE(a6),d1
		sub.l	d1,d0
		cmp.l	#NEWFIRST,d0
		blo	7$
		move.l	SysStkLower(a6),d0
		cmp.l	#NEWFIRST,d0
		bhs	Install
7$		lea	TxtExecLow(pc),a0
		bsr	SayUnlessQuiet
		bra	Fallback

; Put the module into memory that survives a reset, and restart
Install		move.l	#KickEnd-KickStart,d0	;Chip memory, at its top: it keeps its
		move.l	#MEMF_PUBLIC|MEMF_REVERSE|MEMF_CHIP,d1 ; contents over a reset
		CALL	AllocMem
		tst.l	d0
		beq	2$
		cmp.l	#NEWFIRST,d0		;In the low memory itself: the Mac would
		bhs	3$			; overwrite it
		move.l	d0,a1
		move.l	#KickEnd-KickStart,d0
		CALL	FreeMem
2$		lea	TxtNoMem(pc),a0
		bsr	Say
		bra	Fallback
3$		move.l	d0,a2			;a2: the block
		lea	KickStart,a0
		move.l	a2,a1
		move.l	#KickEnd-KickStart,d0
		CALL	CopyMem

		lea	TxtRestart(pc),a0
		bsr	SayUnlessQuiet
		move.l	_DOSBase,a6		;Let the text out
		moveq	#75,d1
		CALL	Delay
		move.l	_SysBase,a6

; exec calls CoolCapture at every reset once its memory lists stand, before
; any module (expansion.library first) is set up
		CALL	Forbid
		move.l	a2,CoolSelf-KickStart(a2)
		move.l	CoolCapture(a6),CoolOld-KickStart(a2)
		lea	CoolEntry-KickStart(a2),a0
		move.l	a0,CoolCapture(a6)
		bsr	SumExec
		CALL	Permit
		bsr	RestartMe		;(normally does not come back)
		tst.l	_busy
		beq	4$			;shutdown.library restarts by itself
		bsr	Unhook
		lea	TxtBusy(pc),a0
		bra	Refuse
4$		moveq	#0,d0
		rts

Fallback	move.l	_SysBase,a6
		bsr	PrepareEmulRun		;comes back only if it did not restart
		tst.l	_busy
		beq	1$
		lea	TxtBusy(pc),a0
		bra	Refuse
1$		bsr	ChipHeader
		cmp.l	#$2000,d0
		blo	2$
		moveq	#0,d0
		rts
2$		lea	TxtNotReserved(pc),a0
Refuse		bsr	Say
		moveq	#5,d0			;(a warning: the Startup-Sequence goes on)
		rts

NoGood		moveq	#20,d0
		rts

; d0: the chip memory header (0: none)
ChipHeader	movem.l	a0-a1/a6,-(sp)
		move.l	_SysBase,a6
		CALL	Forbid
		lea	MemList(a6),a0
		lea	ChipName,a1
		CALL	FindName
		move.l	d0,-(sp)
		CALL	Permit
		move.l	(sp)+,d0
		movem.l	(sp)+,a0-a1/a6
		rts

; Z clear: PrepareEmul's KickTag was taken over at the last reset
KickTagResident	movem.l	d0-d1/a0-a1/a6,-(sp)
		move.l	_SysBase,a6
		lea	PrepName(pc),a1
		CALL	FindResident
		tst.l	d0
		movem.l	(sp)+,d0-d1/a0-a1/a6
		rts

; a0: our CoolEntry if CoolCapture points at it (Z set if not)
OurModule	move.l	_SysBase,a0
		move.l	CoolCapture(a0),d0
		beq	1$
		move.l	d0,a0
		cmp.l	#'RLOW',CoolMark-CoolEntry(a0)
		bne	1$
		move.l	a0,d0
		rts
1$		moveq	#0,d0
		rts

; Give CoolCapture back to whoever had it
Unhook		movem.l	d0-d1/a0-a1/a6,-(sp)
		move.l	_SysBase,a6
		CALL	Forbid
		bsr	OurModule
		beq	1$
		move.l	CoolOld-CoolEntry(a0),CoolCapture(a6)
		bsr	SumExec
1$		CALL	Permit
		movem.l	(sp)+,d0-d1/a0-a1/a6
		rts

; a6: ExecBase. Its checksum covers CoolCapture: the words from SoftVer up to
; ChkSum add up to $FFFF
SumExec		lea	SoftVer(a6),a0
		moveq	#0,d1
		moveq	#(ChkSum-SoftVer)/2-1,d0
1$		add.w	(a0)+,d1
		dbra	d0,1$
		not.w	d1
		move.w	d1,ChkSum(a6)
		CALL	CacheClearU
		rts

; Z clear: Caps Lock is on
CapsLock	movem.l	d1-d2/a0-a1/a6,-(sp)
		moveq	#0,d2
		move.l	_SysBase,a6
		lea	InputName(pc),a0
		moveq	#0,d0
		lea	InputReq,a1
		moveq	#0,d1
		CALL	OpenDevice
		tst.l	d0
		bne	1$
		move.l	InputReq+IO_DEVICE,a6
		CALL	PeekQualifier
		move.w	d0,d2
		move.l	_SysBase,a6
		lea	InputReq,a1
		CALL	CloseDevice
1$		and.w	#IEQUALIFIER_CAPSLOCK,d2
		movem.l	(sp)+,d1-d2/a0-a1/a6
		rts

SayUnlessQuiet	tst.l	ArgArray+12
		bne	SayNot
Say		movem.l	d0-d1/a0-a1/a6,-(sp)
		move.l	_DOSBase,a6
		move.l	a0,d1
		CALL	PutStr
		movem.l	(sp)+,d0-d1/a0-a1/a6
SayNot		rts

InputName	dc.b	"input.device",0
PrepName	dc.b	"PrepareEmul",0
Template	dc.b	"A1200/S,FORCE/S,CHECK/S,QUIET/S",0
		dc.b	"$VER: PrepareAmitosh 2.0 (07.12.2026)",0
TxtUsage	dc.b	"Prepare Amitosh [CHECK] [QUIET] [FORCE] [A1200]",10,0
TxtIsReserved	dc.b	"The low memory is reserved for Amitosh.",10,0
TxtNotReserved	dc.b	"The low memory is not reserved.",10,0
TxtRestart	dc.b	"Reserving the low memory for Amitosh. The Amiga restarts once.",10,0
TxtCapsLock	dc.b	"Caps Lock is on, nothing done (FORCE overrides).",10,0
TxtButton	dc.b	"The left mouse button is held down, nothing done.",10,0
TxtSkipped	dc.b	"The left mouse button was held down at this start: the low memory is not",10
		dc.b	"reserved until the next reset.",10,0
TxtNoMem	dc.b	"Not enough memory for ReserveLow, trying PrepareEmul.",10,0
TxtExecLow	dc.b	"The system itself lies in the low memory: using PrepareEmul.",10,0
TxtFailed	dc.b	"ReserveLow did not keep the memory free: trying PrepareEmul.",10,0
TxtPrepFailed	dc.b	"The low memory could not be reserved on this Amiga. Nothing was changed.",10
		dc.b	"Switch the Amiga off and on before trying again.",10,0
TxtBusy		dc.b	"A disk is being validated. Not restarted: wait for it, then try again.",10,0
		EVEN

		SECTION	"BSS",BSS,CHIP
ArgArray	ds.l	4			;A1200, FORCE, CHECK, QUIET
InputReq	ds.b	IOSTD_SIZE

		SECTION	"CODE",CODE,CHIP

**
** What stays in memory (copied as it is: position independent)
**

		CNOP	0,4
KickStart
CoolSelf	dc.l	0			;Where this block is
CoolOld		dc.l	0			;The CoolCapture that was there before
CoolStatus	dc.l	ST_NOTRUN
CoolMark	dc.l	'RLOW'
ChipName	dc.b	"chip memory",0
		CNOP	0,4

; Called by exec at every reset, when ExecBase and the memory lists stand and
; nothing else has been allocated. Take this block out of the free memory
; (after a reset it is free again), then the low memory.
CoolEntry	movem.l	d0-d3/a0-a3/a6,-(sp)
		move.l	4.w,a6
		move.l	CoolOld(pc),d0		;Whoever was there first
		beq	10$
		move.l	d0,a0
		jsr	(a0)
		move.l	4.w,a6
10$		move.l	#KickEnd-KickStart,d0
		move.l	CoolSelf(pc),a1
		CALL	AllocAbs

; The way out when an Amiga does not start with the low memory reserved:
; with the left mouse button held down at a reset, nothing is changed
		moveq	#ST_SKIPPED,d2
		btst	#6,$bfe001
		beq	9$

		moveq	#ST_NOCHIP,d2		;d2: status
		lea	MemList(a6),a0
		lea	ChipName(pc),a1
		CALL	FindName
		tst.l	d0
		beq	9$
		move.l	d0,a2			;a2: chip memory header
		moveq	#ST_DONE,d2
		cmp.l	#LOWTOP,a2		;Up there already
		bhs	9$

; ExecBase (with its jump table below it) must not be in the low memory
		moveq	#ST_EXECLOW,d2
		move.l	a6,d0
		moveq	#0,d1
		move.w	LIB_NEGSIZE(a6),d1
		sub.l	d1,d0
		cmp.l	#NEWFIRST,d0
		blo	9$

; Take everything below NEWFIRST out of the free list. First see what would
; be left
		moveq	#ST_NOTKEPT,d2
		moveq	#0,d3			;d3: free bytes at and above NEWFIRST
		move.l	MH_FIRST(a2),d0
20$		beq	22$
		move.l	d0,a0
		move.l	a0,d1
		add.l	MC_BYTES(a0),d1		;d1: end of this chunk
		sub.l	#NEWFIRST,d1
		bls	21$			;All of it below
		cmp.l	#NEWFIRST,a0
		blo	23$
		move.l	MC_BYTES(a0),d1		;All of it above
23$		add.l	d1,d3
21$		move.l	MC_NEXT(a0),d0
		bra	20$
22$		cmp.l	#MINLEFT,d3
		blo	9$

		move.l	MH_FIRST(a2),a0		;Now do it. a0: chunk
24$		cmp.l	#NEWFIRST,a0
		bhs	27$			;This one and the rest stay
		move.l	a0,d1
		add.l	MC_BYTES(a0),d1
		sub.l	#NEWFIRST,d1		;d1: what of it lies above
		bls	25$
		cmp.l	#MEM_BLOCKSIZE*2,d1
		blo	25$
		move.l	#NEWFIRST,a1		;It reaches across: the upper part stays
		move.l	MC_NEXT(a0),MC_NEXT(a1)
		move.l	d1,MC_BYTES(a1)
		move.l	a1,a0
		bra	27$
25$		move.l	MC_NEXT(a0),d0		;Gone
		beq	26$
		move.l	d0,a0
		bra	24$
26$		sub.l	a0,a0
27$		move.l	a0,MH_FIRST(a2)
		moveq	#0,d1			;Count again what is free
		move.l	a0,d0
28$		beq	29$
		move.l	d0,a0
		add.l	MC_BYTES(a0),d1
		move.l	MC_NEXT(a0),d0
		bra	28$
29$		move.l	d1,MH_FREE(a2)

; The header moves to LOWTOP. MH_LOWER stays below it, as the header's own
; place always was (and at $1000 like Reserve Warm has it: with $4000 the
; 68040.library would mark the page there invalid, says PrepareEmul's source)
		move.l	a2,a1
		CALL	Remove
		move.l	#LOWTOP,a1
		move.l	a2,a0
		moveq	#MH_SIZE/4-1,d0
1$		move.l	(a0)+,(a1)+
		dbra	d0,1$
		move.l	#LOWTOP,a1
		move.l	#$1000,MH_LOWER(a1)
		lea	MemList(a6),a0
		CALL	Enqueue

; What expansion.library has put into the low memory has to come out of it:
; the Mac will write there. Nothing else exists yet. Memory allocated from
; here on is above NEWFIRST.
		bsr	MoveExpansion
		moveq	#ST_DONE,d2

9$		lea	CoolStatus(pc),a0
		move.l	d2,(a0)
		movem.l	(sp)+,d0-d3/a0-a3/a6
		rts

; expansion.library is set up before anything of ours can run. On an Amiga
; where it finds no better memory, its library base and the ConfigDevs of the
; boards lie at the start of chip memory. Move them: the ConfigDevs by putting
; a copy in their place in the board list, the base as a whole.
; Only what <libraries/expansionbase.h> and <libraries/configvars.h> lay down
; is relied on: the board list and the mount list in the base, and a
; ConfigDev's node and cd_NextCD.
EB_BOARDLIST	= $3c			;eb_Private05: the ConfigDevs
EB_MOUNTLIST	= $4a			;eb_MountList
CD_NEXTCD	= $30			;cd_NextCD
CDCOPY		= 128			;A ConfigDev is 68 bytes (72 as allocated)

MoveExpansion	movem.l	d2-d5/a2-a5,-(sp)
		lea	LibList(a6),a0
		lea	ExpName(pc),a1
		CALL	FindName
		tst.l	d0
		beq	90$
		move.l	d0,a4			;a4: ExpansionBase

; The ConfigDevs
		move.l	EB_BOARDLIST(a4),a2	;a2: ConfigDev
30$		move.l	(a2),d4			;d4: the next one
		beq	40$
		cmp.l	#NEWFIRST,a2
		bhs	35$
; The copy goes into chip memory, which at this point starts right above
; the header: it stays below 32 KB. The TF4060's firmware (spirom.strap 1.0)
; reads its ConfigDev with a 16 bit index (move.l 20(d0.w),d0) and crashed
; with a copy in fast memory (A4000, guru 8000 0004 at every start).
		move.l	#CDCOPY,d0
		move.l	#MEMF_PUBLIC|MEMF_CHIP,d1
		CALL	AllocMem
		tst.l	d0
		beq	35$
		move.l	d0,a3			;a3: the copy
		move.l	a2,a0
		move.l	a3,a1
		moveq	#CDCOPY/4-1,d0
31$		move.l	(a0)+,(a1)+
		dbra	d0,31$
		move.l	LN_PRED(a2),a0		;Into the list in its place
		move.l	a3,LN_SUCC(a0)
		move.l	LN_SUCC(a2),a0
		move.l	a3,LN_PRED(a0)
		move.l	EB_BOARDLIST(a4),a0	;Who has it as cd_NextCD?
32$		tst.l	(a0)
		beq	35$
		cmp.l	CD_NEXTCD(a0),a2
		bne	33$
		move.l	a3,CD_NEXTCD(a0)
33$		move.l	(a0),a0
		bra	32$
35$		move.l	d4,a2
		bra	30$

; The library base, with the jump table below it
40$		moveq	#0,d2
		move.w	LIB_NEGSIZE(a4),d2	;d2: bytes below the base
		moveq	#0,d3
		move.w	LIB_POSSIZE(a4),d3	;d3: bytes from the base on
		move.l	a4,d0
		sub.l	d2,d0
		cmp.l	#NEWFIRST,d0
		bhs	90$
		move.l	d2,d0
		add.l	d3,d0
		move.l	#MEMF_PUBLIC,d1
		CALL	AllocMem
		tst.l	d0
		beq	90$
		move.l	d0,a1
		move.l	a4,a0
		sub.l	d2,a0
		move.l	d2,d0
		add.l	d3,d0
		move.l	a1,a5
		add.l	d2,a5			;a5: the new base
		CALL	CopyMem

; Pointers of the base to itself (empty lists, a semaphore's queue ...)
		move.l	a5,d5
		sub.l	a4,d5			;d5: how far it has moved
		lea	LIB_SIZE(a5),a0
		move.l	d3,d0
		sub.l	#LIB_SIZE+4,d0
		bls	44$
		lsr.l	#1,d0
41$		move.l	(a0),d1
		cmp.l	a4,d1
		blo	42$
		sub.l	a4,d1
		cmp.l	d3,d1
		bhs	42$
		add.l	d5,(a0)
		addq.l	#2,a0			;(a pointer: not also the next word)
		subq.l	#1,d0
		bls	44$
42$		addq.l	#2,a0
		subq.l	#1,d0
		bhi	41$
44$
; Nodes on its two lists point back at the list heads
		lea	EB_BOARDLIST(a5),a0
		bsr	FixList
		lea	EB_MOUNTLIST(a5),a0
		bsr	FixList

; In the library list in place of the old one
		move.l	a4,a1
		CALL	Remove
		lea	LibList(a6),a0
		move.l	a5,a1
		CALL	Enqueue
		move.l	a5,a1
		or.b	#LIBF_CHANGED,LIB_FLAGS(a1)
		CALL	SumLibrary
		CALL	CacheClearU
90$		movem.l	(sp)+,d2-d5/a2-a5
		rts

; a0: a list header that has been copied. Its first and last node still point
; to the old header.
FixList		move.l	LH_HEAD(a0),a1
		tst.l	(a1)
		beq	1$			;Empty (and pointing to itself: done above)
		move.l	a0,LN_PRED(a1)
		move.l	LH_TAILPRED(a0),a1
		lea	LH_TAIL(a0),a0
		move.l	a0,LN_SUCC(a1)
1$		rts

ExpName		dc.b	"expansion.library",0
		CNOP	0,4
KickEnd

		END
