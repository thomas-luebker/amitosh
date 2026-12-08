; traps.s - C callable glue for the Mac OS traps macos.c uses (vasm Motorola, hunk).
; Arguments are 32 bit on the stack. All registers the C compiler expects to survive
; are saved: Pascal traps may change d2 and a1.

	xdef	_host_call,_t_read,_t_write,_t_close,_t_flushvol,_t_hcreate,_t_hdelete
	xdef	_t_hrename,_t_hgetvinfo,_t_hgetfinfo,_t_hsetfinfo,_t_hopenrf,_t_hfsdispatch
	xdef	_t_fsmakefsspec,_t_process,_t_frontprocess,_t_launch,_t_aecreatedesc
	xdef	_t_aecreateevent,_t_aesend,_t_aedispose,_t_gestalt,_t_findfolder
	xdef	_t_waitnextevent,_t_postevent,_t_tickcount,_t_initgraf

SAVED	equ	44			; 11 registers
A1ARG	equ	SAVED+4
A2ARG	equ	SAVED+8
A3ARG	equ	SAVED+12
A4ARG	equ	SAVED+16
A5ARG	equ	SAVED+20
A6ARG	equ	SAVED+24
A7ARG	equ	SAVED+28

ENTER	macro
	movem.l	d2-d7/a2-a6,-(sp)
	movea.l	$904.w,a5		; CurrentA5: traps need it, the C code may use a5
	endm
LEAVE	macro
	movem.l	(sp)+,d2-d7/a2-a6
	rts
	endm
OSWORD	macro				; d0.w result -> d0.l
	ext.l	d0
	endm

	section	code,code

; long host_call(fn, d1, d2, d3, d4, a0, a1)
_host_call:
	ENTER
	movem.l	A1ARG(sp),d0-d4/a0-a1
	dc.w	$7139
	LEAVE

; register based: long t_xxx(void *pb)
PBTRAP	macro
_\1:	ENTER
	move.l	A1ARG(sp),a0
	dc.w	\2
	OSWORD
	LEAVE
	endm

	PBTRAP	t_read,$A002
	PBTRAP	t_write,$A003
	PBTRAP	t_close,$A001
	PBTRAP	t_flushvol,$A013
	PBTRAP	t_hcreate,$A208
	PBTRAP	t_hdelete,$A209
	PBTRAP	t_hrename,$A20B
	PBTRAP	t_hgetvinfo,$A207
	PBTRAP	t_hgetfinfo,$A20C
	PBTRAP	t_hsetfinfo,$A20D
	PBTRAP	t_hopenrf,$A20A
	PBTRAP	t_launch,$A9F2

; long t_hfsdispatch(selector, pb)
_t_hfsdispatch:
	ENTER
	move.l	A1ARG(sp),d0
	move.l	A2ARG(sp),a0
	dc.w	$A260
	OSWORD
	LEAVE

; long t_fsmakefsspec(vref, dir, name, spec)
_t_fsmakefsspec:
	ENTER
	movem.l	A1ARG(sp),d3-d6
	subq.w	#2,sp
	move.w	d3,-(sp)
	move.l	d4,-(sp)
	move.l	d5,-(sp)
	move.l	d6,-(sp)
	moveq	#1,d0
	dc.w	$AA52
	move.w	(sp)+,d0
	OSWORD
	LEAVE

; long t_process(selector, a, b): Process Manager; b = 0 for the one argument calls
_t_process:
	ENTER
	movem.l	A1ARG(sp),d3-d5
	subq.w	#2,sp
	move.l	d4,-(sp)
	tst.l	d5
	beq.s	.one
	move.l	d5,-(sp)
.one	move.w	d3,-(sp)
	dc.w	$A88F
	move.w	(sp)+,d0
	OSWORD
	LEAVE

; long t_frontprocess(psn): GetFrontProcess has a hidden argument of -1
_t_frontprocess:
	ENTER
	move.l	A1ARG(sp),d3
	subq.w	#2,sp
	move.l	d3,-(sp)
	moveq	#-1,d0
	move.l	d0,-(sp)
	move.w	#$39,-(sp)
	dc.w	$A88F
	move.w	(sp)+,d0
	OSWORD
	LEAVE

; long t_aecreatedesc(type, data, size, desc)
_t_aecreatedesc:
	ENTER
	movem.l	A1ARG(sp),d3-d6
	subq.w	#2,sp
	move.l	d3,-(sp)
	move.l	d4,-(sp)
	move.l	d5,-(sp)
	move.l	d6,-(sp)
	move.w	#$0825,d0
	dc.w	$A816
	move.w	(sp)+,d0
	OSWORD
	LEAVE

; long t_aecreateevent(class, id, target, returnid, transaction, event)
_t_aecreateevent:
	ENTER
	movem.l	A1ARG(sp),d2-d7
	subq.w	#2,sp
	move.l	d2,-(sp)
	move.l	d3,-(sp)
	move.l	d4,-(sp)
	move.w	d5,-(sp)
	move.l	d6,-(sp)
	move.l	d7,-(sp)
	move.w	#$0B14,d0
	dc.w	$A816
	move.w	(sp)+,d0
	OSWORD
	LEAVE

; long t_aesend(event, reply, mode, priority, timeout)
_t_aesend:
	ENTER
	movem.l	A1ARG(sp),d3-d7
	subq.w	#2,sp
	move.l	d3,-(sp)
	move.l	d4,-(sp)
	move.l	d5,-(sp)
	move.w	d6,-(sp)
	move.l	d7,-(sp)
	clr.l	-(sp)			; idle procedure
	clr.l	-(sp)			; filter procedure
	move.w	#$0D17,d0
	dc.w	$A816
	move.w	(sp)+,d0
	OSWORD
	LEAVE

_t_aedispose:
	ENTER
	move.l	A1ARG(sp),d3
	subq.w	#2,sp
	move.l	d3,-(sp)
	move.w	#$0204,d0
	dc.w	$A816
	move.w	(sp)+,d0
	OSWORD
	LEAVE

; long t_gestalt(selector, long *value)
_t_gestalt:
	ENTER
	move.l	A1ARG(sp),d0
	dc.w	$A1AD
	move.l	A2ARG(sp),a1
	move.l	a0,(a1)
	OSWORD
	LEAVE

; long t_findfolder(vref, type, create, short *vrefp, long *dirp)
_t_findfolder:
	ENTER
	movem.l	A1ARG(sp),d3-d7
	subq.w	#2,sp
	move.w	d3,-(sp)
	move.l	d4,-(sp)
	move.b	d5,-(sp)
	move.l	d6,-(sp)
	move.l	d7,-(sp)
	moveq	#0,d0
	dc.w	$A823
	move.w	(sp)+,d0
	OSWORD
	LEAVE

; void t_waitnextevent(mask, EventRecord *, sleep)
_t_waitnextevent:
	ENTER
	movem.l	A1ARG(sp),d3-d5
	subq.w	#2,sp
	move.w	d3,-(sp)
	move.l	d4,-(sp)
	move.l	d5,-(sp)
	clr.l	-(sp)			; mouse region
	dc.w	$A860
	addq.w	#2,sp
	LEAVE

_t_postevent:
	ENTER
	move.l	A1ARG(sp),a0
	move.l	A2ARG(sp),d0
	dc.w	$A02F
	LEAVE

_t_tickcount:
	ENTER
	subq.l	#4,sp
	dc.w	$A975
	move.l	(sp)+,d0
	LEAVE

; void t_initgraf(void): QuickDraw globals just below A5, as every application has them
_t_initgraf:
	ENTER
	pea	-4(a5)
	dc.w	$A86E
	LEAVE
