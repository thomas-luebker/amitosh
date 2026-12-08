* prep_start.asm - startup for Prepare Amitosh, from a Shell or from Workbench
* Amitosh. GNU General Public License v2 or later, see COPYING.
* Must be linked first.
*
* From Workbench (pr_CLI = 0) a process must take its startup message off
* pr_MsgPort before it calls DOS: a DOS packet reply arriving behind it is an
* "unexpected packet" (Guru 87000004, AN_AsyncPkt). Output() is 0 there too, so a
* small console window is opened for the messages. The message is replied to
* last, after Forbid(), as the Workbench expects.

	XREF	_main
	XDEF	_SysBase
	XDEF	_DOSBase
	XDEF	_wbstart

LVOOpenLibrary	EQU	-552
LVOCloseLibrary	EQU	-414
LVOFindTask	EQU	-294
LVOGetMsg	EQU	-372
LVOReplyMsg	EQU	-378
LVOWaitPort	EQU	-384
LVOForbid	EQU	-132
LVOOpen		EQU	-30
LVOClose	EQU	-36
LVOSelectInput	EQU	-294
LVOSelectOutput	EQU	-300
LVOPutStr	EQU	-948
LVOFindName	EQU	-276
LVOEasyRequestArgs	EQU	-588
MemList		EQU	322

pr_MsgPort	EQU	92
pr_CLI		EQU	172
MODE_NEWFILE	EQU	1006

	SECTION	"CODE",CODE,CHIP

start	movem.l	d2-d7/a2-a6,-(sp)
	movem.l	d0/a0,-(sp)
	move.l	4.w,a6
	move.l	a6,_SysBase
	clr.l	_wbmsg
	clr.l	_wbstart
	clr.l	_confh
	sub.l	a1,a1
	jsr	LVOFindTask(a6)
	move.l	d0,a4
	tst.l	pr_CLI(a4)
	bne.s	havecli
	; started from Workbench: take the startup message first
	lea	pr_MsgPort(a4),a2
	move.l	a2,a0
	jsr	LVOWaitPort(a6)
	move.l	a2,a0
	jsr	LVOGetMsg(a6)
	move.l	d0,_wbmsg
	move.l	#1,_wbstart
havecli	lea	dosname(pc),a1
	moveq	#37,d0
	jsr	LVOOpenLibrary(a6)
	move.l	d0,_DOSBase
	beq	fail
	tst.l	_wbstart
	beq	run
	; Workbench: a console window for the messages (stays open until closed)
	move.l	d0,a6
	move.l	#conname,d1
	move.l	#MODE_NEWFILE,d2
	jsr	LVOOpen(a6)
	move.l	d0,_confh
	beq	run
	move.l	d0,d1
	jsr	LVOSelectOutput(a6)
	move.l	_confh,d1
	jsr	LVOSelectInput(a6)
	move.l	#s_work,d1
	jsr	LVOPutStr(a6)
	; Workbench: the machine is about to be restarted (when the low memory is not reserved yet).
	; Say so first: nobody double-clicking an icon expects the Amiga to reboot under them.
	tst.l	_wbstart
	beq	run
	move.l	4.w,a6
	lea	MemList(a6),a0
	lea	chipname(pc),a1
	jsr	LVOFindName(a6)
	cmp.l	#$2000,d0
	bhs	run			; already reserved: nothing will restart
	lea	intname(pc),a1
	moveq	#36,d0
	jsr	LVOOpenLibrary(a6)
	tst.l	d0
	beq	run			; no Intuition to ask with: go on as before
	move.l	d0,a5
	move.l	a5,a6
	sub.l	a0,a0
	lea	easy(pc),a1
	sub.l	a2,a2
	sub.l	a3,a3
	jsr	LVOEasyRequestArgs(a6)
	move.l	d0,d3
	move.l	a5,a1
	move.l	4.w,a6
	jsr	LVOCloseLibrary(a6)
	tst.l	d3
	beq.s	cancel			; "Cancel" returns 0
run	movem.l	(sp)+,d0/a0
	jsr	_main
	move.l	d0,d2
	; still here: nothing was rebooted
	tst.l	_wbstart
	beq.s	closedos
	tst.l	_confh
	beq.s	closedos
	move.l	_DOSBase,a6
	move.l	#s_done,d1
	tst.l	d2
	beq.s	say
	move.l	#s_notdone,d1
say	jsr	LVOPutStr(a6)
waitclose
	move.l	_confh,d1
	jsr	LVOClose(a6)		; WAIT: returns when the window is closed
closedos
	move.l	_DOSBase,a1
	move.l	4.w,a6
	jsr	LVOCloseLibrary(a6)
	move.l	d2,d0
	bra.s	done
cancel	addq.l	#8,sp			; drop the saved d0/a0
	moveq	#0,d2
	tst.l	_confh
	beq.s	closedos
	move.l	_DOSBase,a6
	move.l	#s_cancel,d1
	jsr	LVOPutStr(a6)
	bra.s	waitclose
fail	addq.l	#8,sp
	moveq	#20,d0
done	move.l	d0,d2
	tst.l	_wbmsg
	beq.s	out
	move.l	4.w,a6
	jsr	LVOForbid(a6)
	move.l	_wbmsg,a1
	jsr	LVOReplyMsg(a6)
out	move.l	d2,d0
	movem.l	(sp)+,d2-d7/a2-a6
	rts

dosname	dc.b	"dos.library",0
intname	dc.b	"intuition.library",0
chipname	dc.b	"chip memory",0
	EVEN
easy	dc.l	20,0,e_title,e_text,e_gads
e_title	dc.b	"Prepare Amitosh",0
e_text	dc.b	"Amitosh needs a small area of memory kept for itself.",10
	dc.b	"To reserve it, Prepare Amitosh must RESTART this Amiga now.",10,10
	dc.b	"Save your work in other programs first.",0
e_gads	dc.b	"Restart now|Cancel",0
conname	dc.b	"CON:40/40/460/110/Prepare Amitosh/AUTO/CLOSE/WAIT",0
s_work	dc.b	"Prepare Amitosh: checking the system...",10,0
s_cancel	dc.b	10,"Cancelled: the Amiga was not restarted. Run Prepare Amitosh again when you are ready.",10,0
s_done	dc.b	10,"Nothing more to do (the memory is reserved, or this Amiga needs no preparation).",10
	dc.b	"If the Amiga did not restart, you can close this window and start Amitosh.",10,0
s_notdone	dc.b	10,"The memory is NOT reserved; see above. Amitosh will not start yet.",10,0
	EVEN

	SECTION	"BSS",BSS
_SysBase	ds.l	1
_DOSBase	ds.l	1
_wbstart	ds.l	1
_wbmsg		ds.l	1
_confh		ds.l	1
