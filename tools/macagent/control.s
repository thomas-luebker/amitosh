; Amitosh Control - classic 68k Mac application (APPL 'AMAG'), CODE 1 segment.
; A tabbed window: Info, Benchmark, Mount, Agent (keys i b m a, or click the tab).
; The benchmark is built like amibench (tools/amibench in amimcp):
;   - every phase self-calibrates: it starts small and quadruples its repetition
;     count until it runs >= 2 s (host microsecond clock when the Amitosh host
;     channel answers, else TickCount at 60 Hz = 120 ticks)
;   - buffers are 4 MB (halved when the partition is small)
;   - the BENCH lines in the host log carry raw reps / ticks / us / size
;     ('BENCH alu reps=1048576 ticks=214 us=3567000 size=0'); tools/macagent/benchparse.py
;     divides. The window shows a rate table (MB/s, kops/s, Mpix/s) computed from the same
;     numbers, 32 bit arithmetic only (no 64 bit mul/div: the 68060 does not have them)
;   - the whole suite runs 3 times in one launch
; Between benchmark phases the program services events and the host command file (bench_pump),
; so QUIT / EXIT / MOUNT / EJECT / MEDIA from the Amiga are not ignored during a run.
; Position independent: only PC-relative references and A5-world variables.
; Assemble: vasmm68k_mot -Fbin -m68020 -m68881 -pic control.s  (see build.py)
; Toolbox and OS traps are written as dc.w; numbers from Inside Macintosh.

; ---- traps ----
_InitGraf	equ $A86E
_InitFonts	equ $A8FE
_InitWindows	equ $A912
_InitMenus	equ $A930
_TEInit		equ $A9CC
_InitDialogs	equ $A97B
_InitCursor	equ $A850
_NewWindow	equ $A913
_SetPort	equ $A873
_ShowWindow	equ $A915
_BeginUpdate	equ $A922
_EndUpdate	equ $A923
_MoveTo		equ $A893
_LineTo		equ $A891
_DrawString	equ $A884
_TextFont	equ $A887
_TextFace	equ $A888
_TextSize	equ $A88A
_StringWidth	equ $A88C
_EraseRect	equ $A8A3
_PaintRect	equ $A8A2
_FillRect	equ $A8A5
_FrameRect	equ $A8A1
_InvertRect	equ $A8A4
_FrameRoundRect	equ $A8B0
_EraseRoundRect	equ $A8B2
_InvertRoundRect equ $A8B3
_FillRoundRect	equ $A8B4
_PenSize	equ $A89B
_PenMode	equ $A89C
_PenPat		equ $A89D
_PenNormal	equ $A89E
_ClipRect	equ $A87B
_CopyBits	equ $A8EC
_ScrollRect	equ $A8EF
_NewRgn		equ $A8D8
_DisposeRgn	equ $A8D9
_TickCount	equ $A975
_WaitNextEvent	equ $A860
_ExitToShell	equ $A9F4
_NewPtr		equ $A11E
_NewPtrClear	equ $A31E
_DisposePtr	equ $A01F
_MaxBlock	equ $A061
_MaxApplZone	equ $A063
_FreeMem	equ $A01C
_Gestalt	equ $A1AD
_Open		equ $A000
_Close		equ $A001
_Read		equ $A002
_Write		equ $A003
_Create		equ $A008
_Delete		equ $A009
_FlushVol	equ $A013
_GlobalToLocal	equ $A871
_SetWTitle	equ $A91A
_GetMouse	equ $A972
_StillDown	equ $A973
_FindWindow	equ $A92C
_DragWindow	equ $A925

; ---- A5 world (below A5; QuickDraw globals use -$CE..0) ----
V_WIN		equ -$104
V_HOST		equ -$108
V_RGN		equ -$10C
V_T0		equ -$110
V_H0		equ -$114
V_BUFA		equ -$118
V_BUFB		equ -$11C
V_BSZ		equ -$120
V_NL		equ -$124		; .w unused
V_TK		equ -$128
V_US		equ -$12C
V_HVER		equ -$130
V_HCPU		equ -$134
V_HFAST		equ -$138
V_HCHIP		equ -$13C
V_SINK		equ -$140
V_FOK		equ -$144
V_FBUF		equ -$148
V_FREF		equ -$14C		; .w
V_VREF		equ -$14E		; .w
V_RES		equ -$154
V_RESLEN	equ -$158
V_RUN		equ -$15C
V_PHI		equ -$160
V_FPU		equ -$164
V_EV		equ -$178		; 16 bytes
V_R1		equ -$188
V_R2		equ -$190
V_PB		equ -$1F0		; 80 byte parameter block
V_REPS		equ -$230		; 16 longs
V_RING		equ -$C30		; 10 pascal strings of 80 bytes: the last log lines (the Agent tab)
V_TMP		equ -$D30		; 256
V_CMD		equ -$E30		; 256
V_VIEW		equ -$E34		; .w current tab (0 info, 1 benchmark, 2 mount, 3 agent)
V_MNT		equ -$E38		; mount view: heap block (0 = not allocated)
V_MSEL		equ -$E3A		; .w selected list row + 1 (0 = none)
V_MSELM		equ -$E3C		; .w selected media row + 1
V_MTOP		equ -$E3E		; .w first directory entry on the page
V_MCNT		equ -$E40		; .w records on the page
V_MTOT		equ -$E42		; .w entries in the directory
V_MMED		equ -$E44		; .w media records fetched
V_MMTOT		equ -$E46		; .w media in all
V_MSUM		equ -$E4C		; checksum of the media list
V_MLAST		equ -$E50		; ticks of the last media / agent refresh
V_WW		equ -$E62		; .w window (content) width
V_WH		equ -$E64		; .w window (content) height
V_RUNNING	equ -$E66		; .w 1 while the benchmark runs
V_BSTATE	equ -$E68		; .w 0 never run, 1 running, 2 finished
V_CURRUN	equ -$E6A		; .w run being measured (1..RUNS)
V_CURPH		equ -$E6C		; .w phase being measured
V_DONE		equ -$E6E		; .w (run, phase) steps finished
V_SKIPM		equ -$E70		; .w bit per skipped phase
V_GOT		equ -$E72		; .w set by get_event when it received an event
V_RINGW		equ -$E74		; .w next ring slot (0..9)
V_RINGC		equ -$E76		; .w ring lines held (0..10)
V_POLLOK	equ -$E78		; .w the last command poll was answered
V_MARK		equ -$E7A		; .w marker file found
V_NPOLL		equ -$E7E		; command polls so far
V_NCMD		equ -$E82		; commands received
V_LPOLL		equ -$E86		; ticks of the last poll
V_SLEEP		equ -$E8A		; WaitNextEvent sleep
V_BT0		equ -$E8E		; ticks at the start of the benchmark
V_BTOT		equ -$E92		; ticks the benchmark took
V_RW		equ -$E96		; FindWindow result window
V_SCR		equ -$E9E		; screen rect (top left bottom right words)
V_BND		equ -$EA6		; drag bounds rect
V_TR		equ -$EAE		; scratch rect (clip, button tracking)
V_PT		equ -$EB2		; mouse point
V_CLIPR		equ -$EBA		; the whole window rect
V_ALAST		equ -$EBE
V_LASTC		equ -$EEE		; pascal string, last command from the Amiga (47 chars)
V_SKIPR		equ -$F06		; 11 words: offset of the skip reason string from ptable
V_RATE		equ -$F8A		; 33 longs: rate x10 per (phase*3 + run - 1), 0 = none
V_TAIL		equ -$12AC		; 10 records of 80 bytes: the last host log lines (function 12), C strings
V_LOGP		equ -$130C		; 96 bytes: the log file path from the host (function 13), C string, "" = unknown
V_CMDP		equ -$136C		; 96 bytes: the command file path from the host, C string
V_TAILN		equ -$136E		; .w host log lines held in V_TAIL (0 = none / host cannot)
V_TAILOFS	equ -$1372		; bytes the host has written to the log file
V_TAILSEQ	equ -$1376		; lines the host has logged since the start (changes when a line arrives)
V_REMOTE	equ -$137A		; .w remote control switch: 1 on, 0 off, -1 not allowed by the Amiga side
V_MCLKT		equ -$1380		; ticks (EventRecord.when) of the last click on a list row
V_MCLKR		equ -$1382		; .w that row + 1 (0 = none, -1 = list just changed): a second click in time is a double-click
V_LOW		equ -$1382		; lowest variable
V_HIGH		equ -$100

NLINES		equ 10
RUNS		equ 3
NPHASES		equ 11

PS	MACRO
	dc.b	e\@-s\@
s\@	dc.b	\1
e\@
	ENDM

SETR	MACRO			; \1 = rect var, top left bottom right
	move.w	#\2,\1(a5)
	move.w	#\3,\1+2(a5)
	move.w	#\4,\1+4(a5)
	move.w	#\5,\1+6(a5)
	ENDM

; ================= segment header =================
	dc.w	0,1			; first jump table entry, count

main:
	pea	-4(a5)
	dc.w	_InitGraf
	dc.w	_InitFonts
	dc.w	_InitWindows
	dc.w	_InitMenus
	dc.w	_TEInit
	clr.l	-(sp)
	dc.w	_InitDialogs
	dc.w	_InitCursor

	lea	V_LOW(a5),a0		; clear our variables
	move.w	#(((V_HIGH-V_LOW)/4)-1),d0
.z	clr.l	(a0)+
	dbra	d0,.z

	; window: the screen less the menu bar and a margin. The screen size comes
	; from the main GDevice (MainDevice $8A4, gdRect at offset 34), not from the
	; QuickDraw globals: guessing their layout left the window off screen.
	move.l	#$00000000,V_SCR(a5)
	move.l	#$01560200,V_SCR+4(a5)	; fallback 512x342
	move.l	$8A4.w,d0
	beq.s	.gotscr
	move.l	d0,a0
	move.l	(a0),d0
	beq.s	.gotscr
	move.l	d0,a0
	move.l	34(a0),V_SCR(a5)	; top, left
	move.l	38(a0),V_SCR+4(a5)	; bottom, right
.gotscr
	ifd	TEST512			; build.py never sets this: a test build that pretends to be a 512 x 342 screen
	move.l	#$00000000,V_SCR(a5)
	move.l	#$01560200,V_SCR+4(a5)
	endc
	move.l	V_SCR(a5),V_R1(a5)
	move.l	V_SCR+4(a5),V_R1+4(a5)
	add.w	#44,V_R1(a5)		; below the menu bar and title
	add.w	#6,V_R1+2(a5)
	sub.w	#6,V_R1+4(a5)
	sub.w	#6,V_R1+6(a5)
	move.w	V_R1+2(a5),d0		; at most 560 x 400 (the layout is made for 500 x 292)
	add.w	#560,d0
	cmp.w	V_R1+6(a5),d0
	bge.s	.wok
	move.w	d0,V_R1+6(a5)
.wok	move.w	V_R1(a5),d0
	add.w	#400,d0
	cmp.w	V_R1+4(a5),d0
	bge.s	.hok
	move.w	d0,V_R1+4(a5)
.hok	move.w	V_R1+6(a5),d0
	sub.w	V_R1+2(a5),d0
	move.w	d0,V_WW(a5)
	move.w	V_R1+4(a5),d0
	sub.w	V_R1(a5),d0
	move.w	d0,V_WH(a5)
	move.l	V_SCR(a5),V_BND(a5)	; the window may be dragged anywhere on the screen
	move.l	V_SCR+4(a5),V_BND+4(a5)
	add.w	#24,V_BND(a5)
	clr.l	V_CLIPR(a5)
	move.w	V_WH(a5),V_CLIPR+4(a5)
	move.w	V_WW(a5),V_CLIPR+6(a5)
	subq.l	#4,sp
	clr.l	-(sp)			; wStorage
	pea	V_R1(a5)
	pea	t_title(pc)
	move.b	#1,-(sp)		; visible
	clr.w	-(sp)			; documentProc
	move.l	#-1,-(sp)		; in front
	clr.b	-(sp)			; no go-away box
	clr.l	-(sp)
	dc.w	_NewWindow
	move.l	(sp)+,V_WIN(a5)
	move.l	V_WIN(a5),-(sp)
	dc.w	_SetPort
	move.l	#30,V_SLEEP(a5)

	; does the Amitosh host channel answer? (marker first: the opcode would
	; be an illegal instruction on any other Mac). The marker is a file the
	; host keeps next to this program in the shared drawer; it is never put
	; into Mac low memory, where it corrupted the Mac OS 8 boot.
	bsr	pb_clear
	lea	f_marker(pc),a0
	move.l	a0,V_PB+18(a5)
	clr.w	V_PB+22(a5)		; default volume (the one we were started from)
	move.b	#1,V_PB+27(a5)		; read
	lea	V_PB(a5),a0
	dc.w	_Open
	tst.w	d0
	bne.s	.anyvol
	lea	V_PB(a5),a0
	dc.w	_Close
	bra.s	.marked
.anyvol	bsr	marker_scan
	tst.l	d0
	beq.s	.nohost
.marked	move.w	#1,V_MARK(a5)
	bsr	host_hello
	tst.l	d0
	beq.s	.nohost
	move.l	#1,V_HOST(a5)
	move.w	#1,V_POLLOK(a5)
	bsr	get_us
	move.l	d0,V_H0(a5)
	bsr	fetch_paths
.nohost
	bsr	remote_query
	; FPU?
	move.l	#'fpu ',d0
	bsr	gestalt
	move.l	d0,V_FPU(a5)
	move.w	$210.w,V_VREF(a5)	; BootDrive
	bsr	alloc_bufs

	bsr	tmp_start		; first line of the Agent tab's log ring (not sent to the host log)
	lea	s_started(pc),a0
	bsr	cat_str
	lea	s_hoff(pc),a0
	tst.l	V_HOST(a5)
	beq.s	.st
	lea	s_ion(pc),a0
	bsr	cat_str
	move.l	V_HVER(a5),d0
	moveq	#0,d1
	bsr	cat_num
	bra.s	.st2
.st	bsr	cat_str
.st2	bsr	ring_add
	moveq	#0,d0			; start on the info tab; key b (or RUNBENCH) is the benchmark
	bsr	select_tab
.loop:
	bsr	poll_host
	bsr	get_event
	bsr	idle_tick
	bra.s	.loop

host_hello:				; d0 = 1 and V_HVER..V_HCHIP refreshed when the host answers, else 0
	moveq	#0,d0
	bsr	host_call
	cmp.l	#'AMIT',d0
	bne.s	.n
	move.l	d1,V_HVER(a5)
	move.l	d2,V_HCPU(a5)
	move.l	d3,V_HFAST(a5)
	move.l	d4,V_HCHIP(a5)
	moveq	#1,d0
	rts
.n	moveq	#0,d0
	rts

; ================= helpers =================
marker_scan:				; d0 = 1 when the marker is in the root of one of Amitosh's
	movem.l	d7/a0-a1,-(sp)		; own volumes (FSID 'ba'): the same file on any other disk
	moveq	#1,d7			; must not make us execute the opcode
.vol	bsr.s	.clear
	move.w	d7,V_TMP+28(a5)		; ioVolIndex
	lea	V_TMP(a5),a0
	dc.w	$A207			; _HGetVInfo
	tst.w	d0
	bne.s	.no
	cmp.w	#$6261,V_TMP+70(a5)	; ioVFSID
	bne.s	.next
	move.w	V_TMP+22(a5),d0		; ioVRefNum
	bsr.s	.clear
	move.w	d0,V_TMP+22(a5)
	lea	f_marker(pc),a0
	move.l	a0,V_TMP+18(a5)
	move.b	#1,V_TMP+27(a5)		; read
	move.l	#2,V_TMP+48(a5)		; the root directory
	lea	V_TMP(a5),a0
	dc.w	$A200			; _HOpen
	tst.w	d0
	bne.s	.next
	lea	V_TMP(a5),a0
	dc.w	_Close
	moveq	#1,d0
	bra.s	.x
.next	addq.w	#1,d7
	cmp.w	#32,d7
	blt.s	.vol
.no	moveq	#0,d0
.x	movem.l	(sp)+,d7/a0-a1
	rts
.clear	lea	V_TMP(a5),a0		; 128 bytes: an HVolumeParam has 122
	moveq	#31,d1
.c	clr.l	(a0)+
	dbra	d1,.c
	rts

host_call:
	dc.w	$7139			; M68K_EMUL_OP_AGENT, function in d0
	rts

get_ticks:
	subq.l	#4,sp
	dc.w	_TickCount
	move.l	(sp)+,d0
	rts

get_us:					; low 32 bits of the host microsecond clock, 0 without host
	tst.l	V_HOST(a5)
	bne.s	.h
	moveq	#0,d0
	rts
.h	moveq	#2,d0
	bsr	host_call
	move.l	d1,d0
	rts

gestalt:				; d0 selector -> d0 response (0 on error)
	dc.w	_Gestalt
	tst.w	d0
	bne.s	.e
	move.l	a0,d0
	rts
.e	moveq	#0,d0
	rts

t_begin:
	bsr	get_ticks
	move.l	d0,V_T0(a5)
	bsr	get_us
	move.l	d0,V_H0(a5)
	rts

t_stop:
	bsr	get_ticks
	sub.l	V_T0(a5),d0
	move.l	d0,V_TK(a5)
	tst.l	V_HOST(a5)
	beq.s	.n
	bsr	get_us
	sub.l	V_H0(a5),d0
	move.l	d0,V_US(a5)
	rts
.n	clr.l	V_US(a5)
	rts

; ---- strings: dest pascal string at a2 ----
cat_ch:					; d0.b
	move.l	d2,-(sp)
	moveq	#0,d2
	move.b	(a2),d2
	addq.b	#1,(a2)
	move.b	d0,1(a2,d2.w)
	move.l	(sp)+,d2
	rts

cat_str:				; a0 = pascal string
	moveq	#0,d0
	move.b	(a0)+,d0
	beq.s	.x
	moveq	#0,d1
	move.b	(a2),d1
	lea	1(a2,d1.w),a1
	add.b	d0,(a2)
	subq.w	#1,d0
.l	move.b	(a0)+,(a1)+
	dbra	d0,.l
.x	rts

pad_to:					; d1 = length
.l	moveq	#0,d0
	move.b	(a2),d0
	cmp.w	d1,d0
	bcc.s	.x
	moveq	#32,d0
	bsr	cat_ch
	bra.s	.l
.x	rts

cat_num:				; d0 = unsigned value, d1 = minimum width
	movem.l	d2-d5/a0-a1,-(sp)
	lea	-16(sp),sp
	lea	16(sp),a1
	moveq	#0,d4
	move.l	d0,d2
.dl	move.l	d2,d3
	divu.l	#10,d3
	move.l	d3,d5
	lsl.l	#2,d5
	add.l	d3,d5
	add.l	d5,d5
	sub.l	d5,d2
	add.b	#'0',d2
	move.b	d2,-(a1)
	addq.w	#1,d4
	move.l	d3,d2
	bne.s	.dl
	move.w	d1,d5
	sub.w	d4,d5
	ble.s	.np
	subq.w	#1,d5
.pl	moveq	#32,d0
	bsr	cat_ch
	dbra	d5,.pl
.np	subq.w	#1,d4
.cl	move.b	(a1)+,d0
	bsr	cat_ch
	dbra	d4,.cl
	lea	16(sp),sp
	movem.l	(sp)+,d2-d5/a0-a1
	rts

cat_hex4:				; d0.w
	movem.l	d2-d3,-(sp)
	move.w	d0,d3
	moveq	#3,d2
.l	rol.w	#4,d3
	move.w	d3,d0
	and.w	#15,d0
	cmp.b	#10,d0
	bcs.s	.dg
	addq.b	#7,d0
.dg	add.b	#'0',d0
	bsr	cat_ch
	dbra	d2,.l
	movem.l	(sp)+,d2-d3
	rts

cat_signed:				; d0.w signed
	ext.l	d0
	bpl.s	.p
	neg.l	d0
	move.l	d0,-(sp)
	moveq	#'-',d0
	bsr	cat_ch
	move.l	(sp)+,d0
.p	moveq	#0,d1
	bra	cat_num

tmp_start:				; a2 = V_TMP, empty
	lea	V_TMP(a5),a2
	clr.b	(a2)
	rts

; ---- log lines: host log + the ring shown on the Agent tab ----
add_line:				; the text in V_TMP goes to the host log (and the ring)
	bra	log_tmp

ring_add:				; the text in V_TMP -> the next ring slot (last 10 lines)
	movem.l	d0-d2/a0-a1,-(sp)
	moveq	#0,d1
	move.w	V_RINGW(a5),d1
	mulu.w	#80,d1
	lea	V_RING(a5),a1
	add.l	d1,a1
	lea	V_TMP(a5),a0
	moveq	#0,d0
	move.b	(a0)+,d0
	cmp.b	#79,d0
	bls.s	.ok
	moveq	#79,d0
.ok	move.b	d0,(a1)+
	tst.w	d0
	beq.s	.d
	subq.w	#1,d0
.c	move.b	(a0)+,(a1)+
	dbra	d0,.c
.d	move.w	V_RINGW(a5),d0
	addq.w	#1,d0
	cmp.w	#NLINES,d0
	bcs.s	.w
	moveq	#0,d0
.w	move.w	d0,V_RINGW(a5)
	cmp.w	#NLINES,V_RINGC(a5)
	bcc.s	.x
	addq.w	#1,V_RINGC(a5)
.x	movem.l	(sp)+,d0-d2/a0-a1
	rts

log_tmp:
	bsr	ring_add
	tst.l	V_HOST(a5)
	beq.s	.x
	movem.l	d0-d1/a0-a1,-(sp)
	lea	V_TMP(a5),a0
	lea	V_CMD(a5),a1
	moveq	#0,d0
	move.b	(a0)+,d0
	beq.s	.z
	subq.w	#1,d0
.c	move.b	(a0)+,(a1)+
	dbra	d0,.c
.z	clr.b	(a1)
	lea	V_CMD(a5),a0
	moveq	#1,d0
	bsr	host_call
	movem.l	(sp)+,d0-d1/a0-a1
.x	rts

bench_line:				; add_line + keep a copy in the results buffer
	bsr	add_line
	movem.l	d0-d1/a0-a1,-(sp)
	move.l	V_RES(a5),d0
	beq.s	.x
	move.l	d0,a1
	add.l	V_RESLEN(a5),a1
	lea	V_TMP(a5),a0
	moveq	#0,d0
	move.b	(a0)+,d0
	move.l	V_RESLEN(a5),d1
	add.l	d0,d1
	cmp.l	#16000,d1
	bcc.s	.x
	tst.w	d0
	beq.s	.cr
	subq.w	#1,d0
.c	move.b	(a0)+,(a1)+
	dbra	d0,.c
.cr	move.b	#13,(a1)
	addq.l	#1,d1
	move.l	d1,V_RESLEN(a5)
.x	movem.l	(sp)+,d0-d1/a0-a1
	rts

put_bench:				; a0 = pascal string -> one BENCH line
	bsr	tmp_start
	bsr	cat_str
	bra	bench_line

; ---- number formatting ----
cat_fix10:				; d0 = value x 10 -> "123.4"
	movem.l	d2-d3,-(sp)
	move.l	d0,d2
	divu.l	#10,d2			; d2 = integer part
	move.l	d2,d3
	mulu.l	#10,d3
	sub.l	d3,d0			; d0 = tenths
	move.l	d0,d3
	move.l	d2,d0
	moveq	#0,d1
	bsr	cat_num
	moveq	#'.',d0
	bsr	cat_ch
	move.l	d3,d0
	add.b	#'0',d0
	bsr	cat_ch
	movem.l	(sp)+,d2-d3
	rts

cat_sysv:				; d0.w = Gestalt 'sysv' ($0800 -> "8.0", $0755 -> "7.5.5")
	movem.l	d2-d3,-(sp)
	move.w	d0,d3
	moveq	#0,d0
	move.w	d3,d0
	lsr.w	#8,d0
	and.w	#15,d0
	moveq	#0,d1
	bsr	cat_num
	moveq	#'.',d0
	bsr	cat_ch
	moveq	#0,d0
	move.w	d3,d0
	lsr.w	#4,d0
	and.w	#15,d0
	moveq	#0,d1
	bsr	cat_num
	move.w	d3,d0
	and.w	#15,d0
	beq.s	.x
	moveq	#'.',d0
	bsr	cat_ch
	moveq	#0,d0
	move.w	d3,d0
	and.w	#15,d0
	moveq	#0,d1
	bsr	cat_num
.x	movem.l	(sp)+,d2-d3
	rts

cat_dim:				; d0.w = a, d1.w = b -> "a x b"
	movem.l	d2-d3,-(sp)
	move.w	d1,d3
	and.l	#$FFFF,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_by(pc),a0
	bsr	cat_str
	moveq	#0,d0
	move.w	d3,d0
	moveq	#0,d1
	bsr	cat_num
	movem.l	(sp)+,d2-d3
	rts

; ---- text and rectangle drawing ----
set_font:				; d0 = font, d1 = size, plain
	move.w	d1,-(sp)		; stays on the stack as the TextSize argument
	move.w	d0,-(sp)
	dc.w	_TextFont
	dc.w	_TextSize
	clr.w	-(sp)
	dc.w	_TextFace
	rts

font_ui:
	moveq	#3,d0			; Geneva 9
	moveq	#9,d1
	bra	set_font
font_mono:
	moveq	#4,d0			; Monaco 9
	moveq	#9,d1
	bra	set_font
font_sys:
	moveq	#0,d0			; Chicago 12
	moveq	#12,d1
	bra	set_font
font_bold:
	move.b	#1,-(sp)
	dc.w	_TextFace
	rts

str_width:				; a0 = pascal string -> d0.w (a0 clobbered)
	subq.w	#2,sp
	move.l	a0,-(sp)
	dc.w	_StringWidth
	move.w	(sp)+,d0
	rts

draw_pstr:				; a0 = pascal string, d0.w = h, d1.w = v
	move.l	a2,-(sp)
	move.l	a0,a2			; toolbox traps clobber a0/a1/d0-d2, a2 survives
	move.w	d0,-(sp)
	move.w	d1,-(sp)
	dc.w	_MoveTo
	move.l	a2,-(sp)
	dc.w	_DrawString
	move.l	(sp)+,a2
	rts

draw_tmp:				; the text in V_TMP at h = d0.w, v = d1.w
	lea	V_TMP(a5),a0
	bra	draw_pstr

draw_tmp_right:				; the text in V_TMP, right edge at h = d0.w, v = d1.w
	movem.l	d3-d4,-(sp)
	move.w	d0,d3
	move.w	d1,d4
	lea	V_TMP(a5),a0
	bsr	str_width
	sub.w	d0,d3
	move.w	d3,d0
	move.w	d4,d1
	bsr	draw_tmp
	movem.l	(sp)+,d3-d4
	rts

draw_ctr:				; a0 = pascal string, centred between d0.w (left) and d3.w (right), baseline d1.w
	movem.l	d3-d5/a2,-(sp)
	move.l	a0,a2
	move.w	d0,d4
	move.w	d1,d5
	sub.w	d0,d3			; width of the space
	move.l	a2,a0
	bsr	str_width
	sub.w	d0,d3
	asr.w	#1,d3
	add.w	d4,d3
	move.l	a2,a0
	move.w	d3,d0
	move.w	d5,d1
	bsr	draw_pstr
	movem.l	(sp)+,d3-d5/a2
	rts

RECTOP	MACRO
	move.w	d3,-(sp)
	move.w	d2,-(sp)
	move.w	d1,-(sp)
	move.w	d0,-(sp)
	pea	(sp)
	dc.w	\1
	addq.l	#8,sp
	rts
	ENDM

RRECTOP	MACRO				; \1 trap, \2 oval width, \3 oval height
	move.w	d3,-(sp)
	move.w	d2,-(sp)
	move.w	d1,-(sp)
	move.w	d0,-(sp)
	pea	(sp)
	move.w	#\2,-(sp)
	move.w	#\3,-(sp)
	dc.w	\1
	addq.l	#8,sp
	rts
	ENDM

frame_r:				; d0 top, d1 left, d2 bottom, d3 right
	RECTOP	_FrameRect
erase_r:
	RECTOP	_EraseRect
invert_r:
	RECTOP	_InvertRect
paint_r:
	RECTOP	_PaintRect
frame_rr:
	RRECTOP	_FrameRoundRect,10,10
erase_rr:
	RRECTOP	_EraseRoundRect,10,10
invert_rr:
	RRECTOP	_InvertRoundRect,10,10
frame_tab:
	RRECTOP	_FrameRoundRect,8,8
erase_tab:
	RRECTOP	_EraseRoundRect,8,8

cat_cstr:				; append C string a0 (at most the last d1.w characters) to the pascal string at a2
	move.l	d2,-(sp)
	move.l	a0,a1
	moveq	#0,d2
.l	tst.b	(a1)+
	beq.s	.e
	addq.w	#1,d2
	bra.s	.l
.e	cmp.w	d1,d2
	bls.s	.go
	sub.w	d1,d2
	adda.w	d2,a0
.go	move.b	(a0)+,d0
	beq.s	.x
	bsr	cat_ch
	bra.s	.go
.x	move.l	(sp)+,d2
	rts

cat_chead:				; append at most the first d1.w characters of C string a0 to the pascal string at a2
.l	move.b	(a0)+,d0
	beq.s	.x
	subq.w	#1,d1
	bmi.s	.x
	bsr	cat_ch
	bra.s	.l
.x	rts

copy_cstr:				; a0 = source, a1 = destination
.l	move.b	(a0)+,(a1)+
	bne.s	.l
	rts

; ---- window frame: panel, tabs ----
clear_win:
	move.l	V_WIN(a5),a0
	lea	16(a0),a0
	move.l	a0,-(sp)
	dc.w	_EraseRect
	rts

draw_panel:				; the frame of the page under the tabs
	move.w	#22,d0
	moveq	#2,d1
	move.w	V_WH(a5),d2
	subq.w	#3,d2
	move.w	V_WW(a5),d3
	subq.w	#3,d3
	bra	frame_r

draw_tabs:
	movem.l	d3-d7/a2,-(sp)
	moveq	#0,d7
.t	cmp.w	#4,d7
	bcc	.x
	move.w	d7,d4
	mulu.w	#88,d4
	addq.w	#8,d4			; left
	move.w	d4,d5
	add.w	#84,d5			; right
	moveq	#6,d6			; top: the front tab is taller
	moveq	#22,d3			; clip bottom: keeps the page's top line under the inactive tabs
	cmp.w	V_VIEW(a5),d7
	bne.s	.in
	moveq	#2,d6
	moveq	#23,d3			; the front tab is open at the bottom
.in	clr.w	V_TR(a5)
	move.w	d4,d0
	subq.w	#1,d0
	move.w	d0,V_TR+2(a5)
	move.w	d3,V_TR+4(a5)
	move.w	d5,d0
	addq.w	#1,d0
	move.w	d0,V_TR+6(a5)
	pea	V_TR(a5)
	dc.w	_ClipRect
	move.w	d6,d0
	move.w	d4,d1
	moveq	#44,d2			; the lower corners lie below the clip rect
	move.w	d5,d3
	bsr	erase_tab
.fr	move.w	d6,d0
	move.w	d4,d1
	moveq	#44,d2
	move.w	d5,d3
	bsr	frame_tab
	bsr	font_sys
	lea	tabnames(pc),a0
	move.w	d7,d0
	add.w	d0,d0
	move.w	(a0,d0.w),d0
	lea	tabnames(pc),a0
	lea	(a0,d0.w),a0
	move.w	d4,d0
	move.w	d5,d3
	move.w	d6,d1
	add.w	#14,d1
	bsr	draw_ctr
	addq.w	#1,d7
	bra	.t
.x	pea	V_CLIPR(a5)
	dc.w	_ClipRect
	movem.l	(sp)+,d3-d7/a2
	rts

tabnames:
	dc.w	s_tab0-tabnames
	dc.w	s_tab1-tabnames
	dc.w	s_tab2-tabnames
	dc.w	s_tab3-tabnames

; ---- buttons ----
; entry (14 bytes): top, left, bottom, right (negative top/bottom = from the bottom edge of the window),
; label offset (from the entry), id, flags (bit 0 = default button)
BTN	MACRO				; top, left, bottom, right, label, id, flags
b\@	dc.w	\1,\2,\3,\4,\5-b\@,\6,\7
	ENDM

cur_btns:				; a4 = the button table of the current tab
	lea	btntabs(pc),a0
	move.w	V_VIEW(a5),d0
	add.w	d0,d0
	move.w	(a0,d0.w),d0
	lea	(a0,d0.w),a4
	rts

btn_rect:				; a4 = entry -> d0 top, d1 left, d2 bottom, d3 right
	move.w	(a4),d0
	bpl.s	.t
	add.w	V_WH(a5),d0
.t	move.w	2(a4),d1
	move.w	4(a4),d2
	bpl.s	.b
	add.w	V_WH(a5),d2
.b	move.w	6(a4),d3
	rts

btn_enabled:				; d0.w = id -> d0.l = 1 when enabled
	movem.l	d1/a3,-(sp)
	move.w	d0,d1
	moveq	#1,d0
	cmp.w	#7,d1			; Refresh (Info, Agent)
	beq	.x
	cmp.w	#14,d1			; Send report: needs the host
	bne.s	.n14
	tst.l	V_HOST(a5)
	bne	.x
	bra	.no
.n14
	cmp.w	#0,d1			; Run benchmark
	bne.s	.n0
	tst.w	V_RUNNING(a5)
	beq	.x
	bra	.no
.n0	cmp.w	#9,d1			; Install / Remove: need no host
	blt.s	.n9
	cmp.w	#11,d1
	bne	.x
	tst.w	V_REMOTE(a5)		; the switch: greyed when the Amiga side says no
	bpl	.x
	bra	.no
.n9	cmp.w	#8,d1			; Ping host
	bne.s	.n8
	tst.l	V_HOST(a5)
	bne	.x
	bra	.no
.n8	tst.l	V_HOST(a5)		; the mount buttons need the host and the mount block
	beq	.no
	move.l	V_MNT(a5),d0
	beq	.no
	move.l	d0,a3
	moveq	#1,d0
	cmp.w	#6,d1			; Refresh (Mount)
	beq	.x
	cmp.w	#1,d1
	beq.s	.sel
	cmp.w	#2,d1
	beq.s	.sel
	cmp.w	#3,d1			; Eject needs a selected medium
	bne.s	.n3
	tst.w	V_MSELM(a5)
	bne	.x
	bra.s	.no
.n3	cmp.w	#4,d1			; Prev
	bne.s	.n4
	tst.w	V_MTOP(a5)
	bne	.x
	bra.s	.no
.n4	bsr	mnt_pagesize		; Next
	move.w	V_MTOP(a5),d0
	add.w	d1,d0
	cmp.w	V_MTOT(a5),d0
	bcc.s	.no
	moveq	#1,d0
	bra.s	.x
.sel	tst.b	M_SEL(a3)		; Mount, Mount R/W need a selected image
	bne.s	.x
.no	moveq	#0,d0
.x	movem.l	(sp)+,d1/a3
	rts

draw_btn:				; a4 = entry
	movem.l	d3-d7/a2,-(sp)
	move.w	10(a4),d0
	bsr	btn_enabled
	move.w	d0,-(sp)		; enabled flag on the stack
	bsr	btn_rect
	move.w	d0,d4
	move.w	d1,d5
	move.w	d2,d6
	move.w	d3,d7
	btst	#0,13(a4)
	beq.s	.nd
	tst.w	(sp)
	beq.s	.nd
	move.w	d4,d0			; the default button ring: two outlines outside the button
	move.w	d5,d1
	move.w	d6,d2
	move.w	d7,d3
	subq.w	#2,d0
	subq.w	#2,d1
	addq.w	#2,d2
	addq.w	#2,d3
	bsr	frame_rr
	move.w	d4,d0
	move.w	d5,d1
	move.w	d6,d2
	move.w	d7,d3
	subq.w	#3,d0
	subq.w	#3,d1
	addq.w	#3,d2
	addq.w	#3,d3
	bsr	frame_rr
.nd	move.w	d4,d0
	move.w	d5,d1
	move.w	d6,d2
	move.w	d7,d3
	bsr	erase_rr
	move.w	d4,d0
	move.w	d5,d1
	move.w	d6,d2
	move.w	d7,d3
	bsr	frame_rr
	bsr	font_sys
	move.w	8(a4),d0
	lea	(a4,d0.w),a0
	cmp.w	#11,10(a4)		; the switch shows its state
	bne.s	.lab
	cmp.w	#1,V_REMOTE(a5)
	bne.s	.lab
	lea	s_bremon(pc),a0
.lab	move.w	d5,d0
	move.w	d7,d3
	move.w	d6,d1
	subq.w	#6,d1
	bsr	draw_ctr
	tst.w	(sp)+
	bne.s	.x
	; disabled: knock out every other pixel (grey pattern, bic mode) over the button
	pea	pat_dim(pc)		; a pattern of our own: the QuickDraw 'gray' at -28(a5) did not always dim
	dc.w	_PenPat
	move.w	#11,-(sp)		; patBic
	dc.w	_PenMode
	move.w	d4,d0
	move.w	d5,d1
	move.w	d6,d2
	move.w	d7,d3
	addq.w	#2,d0
	addq.w	#4,d1
	subq.w	#2,d2
	subq.w	#4,d3
	bsr	paint_r
	dc.w	_PenNormal
.x	movem.l	(sp)+,d3-d7/a2
	rts

draw_buttons:
	movem.l	a4,-(sp)
	bsr	cur_btns
.l	tst.w	(a4)
	beq.s	.x
	bsr	draw_btn
	lea	14(a4),a4
	bra.s	.l
.x	movem.l	(sp)+,a4
	rts

btn_hit:				; d5 = v, d6 = h (local) -> a4 = entry, d0 = 1 when a button is there
	bsr	cur_btns
.l	tst.w	(a4)
	beq.s	.no
	bsr	btn_rect
	cmp.w	d0,d5
	blt.s	.n
	cmp.w	d2,d5
	bge.s	.n
	cmp.w	d1,d6
	blt.s	.n
	cmp.w	d3,d6
	bge.s	.n
	moveq	#1,d0
	rts
.n	lea	14(a4),a4
	bra.s	.l
.no	moveq	#0,d0
	rts

track_rect:				; V_TR = rect (global to the window); inverts it while the mouse is down inside
	movem.l	d3-d6,-(sp)		; returns d0 = 1 when the button was released inside
	bsr	invert_tr
	moveq	#1,d5			; 1 = inverted (mouse inside)
.l	subq.w	#2,sp
	dc.w	_StillDown
	move.w	(sp)+,d0
	lsr.w	#8,d0
	beq.s	.up
	pea	V_PT(a5)
	dc.w	_GetMouse
	moveq	#0,d4
	move.w	V_PT(a5),d0		; v
	cmp.w	V_TR(a5),d0
	blt.s	.out
	cmp.w	V_TR+4(a5),d0
	bge.s	.out
	move.w	V_PT+2(a5),d0		; h
	cmp.w	V_TR+2(a5),d0
	blt.s	.out
	cmp.w	V_TR+6(a5),d0
	bge.s	.out
	moveq	#1,d4
.out	cmp.w	d4,d5
	beq.s	.l
	move.w	d4,d5
	bsr	invert_tr
	bra.s	.l
.up	tst.w	d5
	beq.s	.no
	bsr	invert_tr
	moveq	#1,d0
	bra.s	.x
.no	moveq	#0,d0
.x	movem.l	(sp)+,d3-d6
	rts

invert_tr:				; invert the rounded rect V_TR
	move.w	V_TR(a5),d0
	move.w	V_TR+2(a5),d1
	move.w	V_TR+4(a5),d2
	move.w	V_TR+6(a5),d3
	bra	invert_rr

; ---- the whole window ----
redraw_window:				; everything (preserves all registers; used from update events too)
	movem.l	d0-d7/a0-a4,-(sp)
	bsr	clear_win
	bsr	draw_panel
	bsr	draw_tabs
	bsr	paint_content
	movem.l	(sp)+,d0-d7/a0-a4
	rts

redraw_content:				; the page under the tabs only (no flicker in the tab strip)
	movem.l	d0-d7/a0-a4,-(sp)
	moveq	#23,d0
	moveq	#3,d1
	move.w	V_WH(a5),d2
	subq.w	#4,d2
	move.w	V_WW(a5),d3
	subq.w	#4,d3
	bsr	erase_r
	bsr	paint_content
	movem.l	(sp)+,d0-d7/a0-a4
	rts

paint_content:
	bsr	font_ui
	move.w	V_VIEW(a5),d0
	lea	views(pc),a0
	add.w	d0,d0
	move.w	(a0,d0.w),d0
	jsr	(a0,d0.w)
	bra	draw_buttons

select_tab:				; d0 = tab index; draws the window
	move.w	d0,V_VIEW(a5)
	cmp.w	#2,d0
	bne.s	.d
	bsr	mnt_init
.d	bra	redraw_window

views:
	dc.w	tab_info-views
	dc.w	tab_bench-views
	dc.w	tab_mount-views
	dc.w	tab_agent-views

; ================= memory =================
alloc_bufs:
	movem.l	d2-d3,-(sp)
	dc.w	_MaxApplZone		; grow the heap to the SIZE limit first, or MaxBlock only sees the small initial heap
	move.l	#16384,d0
	dc.w	_NewPtrClear
	tst.w	d0
	bne.s	.r
	move.l	a0,V_RES(a5)
.r	move.l	#65536,d0
	dc.w	_NewPtr
	tst.w	d0
	bne.s	.s
	move.l	a0,V_FBUF(a5)
.s	move.l	#$400000,d3
.try	cmp.l	#$10000,d3
	bcs.s	.none
	dc.w	_MaxBlock
	move.l	d3,d1
	add.l	d1,d1
	add.l	#$60000,d1
	cmp.l	d1,d0
	bcs.s	.half
	move.l	d3,d0
	dc.w	_NewPtrClear
	tst.w	d0
	bne.s	.half
	move.l	a0,d2
	move.l	d3,d0
	dc.w	_NewPtrClear
	tst.w	d0
	bne.s	.fb
	move.l	a0,V_BUFB(a5)
	move.l	d2,V_BUFA(a5)
	move.l	d3,V_BSZ(a5)
	bra.s	.x
.fb	move.l	d2,a0
	dc.w	_DisposePtr
.half	lsr.l	#1,d3
	bra.s	.try
.none	clr.l	V_BSZ(a5)
.x	movem.l	(sp)+,d2-d3
	rts

; ================= tabs =================
heading:				; a0 = pascal string, d7.w = baseline: bold text and a rule; d7 += 16
	move.l	a0,-(sp)
	bsr	font_ui
	bsr	font_bold
	move.l	(sp)+,a0
	moveq	#10,d0
	move.w	d7,d1
	bsr	draw_pstr
	moveq	#10,d0			; the rule
	move.w	d0,-(sp)
	move.w	d7,d0
	addq.w	#3,d0
	move.w	d0,-(sp)
	dc.w	_MoveTo
	move.w	V_WW(a5),d0
	sub.w	#12,d0
	move.w	d0,-(sp)
	move.w	d7,d0
	addq.w	#3,d0
	move.w	d0,-(sp)
	dc.w	_LineTo
	add.w	#16,d7
	bra	font_ui

irow:					; a0 = label; the value is in V_TMP; d7.w = baseline; d7 += 14
	move.l	a0,-(sp)
	bsr	font_ui
	move.l	(sp)+,a0
	moveq	#14,d0
	move.w	d7,d1
	bsr	draw_pstr
	bsr	font_mono
	move.w	#150,d0
	move.w	d7,d1
	bsr	draw_tmp
	add.w	#14,d7
	rts

draw_hint:				; keys, beside the buttons
	bsr	font_ui
	lea	s_hint(pc),a0
	move.w	#200,d0
	move.w	V_WH(a5),d1
	sub.w	#16,d1
	bra	draw_pstr

; ---- tab 0: information ----
tab_info:
	movem.l	d7/a2-a4,-(sp)
	moveq	#38,d7
	lea	s_hmac(pc),a0
	bsr	heading
	bsr	tmp_start			; CPU
	move.l	#'proc',d0
	bsr	gestalt
	cmp.l	#6,d0
	bls.s	.c1
	moveq	#0,d0
.c1	lea	cpu_tab(pc),a1
	add.w	d0,d0
	move.w	(a1,d0.w),d0
	lea	(a1,d0.w),a0
	bsr	cat_str
	lea	s_lcpu(pc),a0
	bsr	irow
	bsr	tmp_start			; FPU
	lea	s_yes(pc),a0
	tst.l	V_FPU(a5)
	bne.s	.f1
	lea	s_no(pc),a0
.f1	bsr	cat_str
	lea	s_lfpu(pc),a0
	bsr	irow
	bsr	tmp_start			; system version
	move.l	#'sysv',d0
	bsr	gestalt
	bsr	cat_sysv
	lea	s_lsys(pc),a0
	bsr	irow
	bsr	tmp_start			; screen
	moveq	#0,d0
	move.w	V_SCR+6(a5),d0
	sub.w	V_SCR+2(a5),d0
	move.w	V_SCR+4(a5),d1
	sub.w	V_SCR(a5),d1
	bsr	cat_dim
	lea	s_lscr(pc),a0
	bsr	irow
	bsr	tmp_start			; window
	moveq	#0,d0
	move.w	V_WW(a5),d0
	move.w	V_WH(a5),d1
	bsr	cat_dim
	lea	s_lwin(pc),a0
	bsr	irow
	bsr	tmp_start			; free memory
	dc.w	_FreeMem
	lsr.l	#8,d0
	lsr.l	#2,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_kb(pc),a0
	bsr	cat_str
	lea	s_lfree(pc),a0
	bsr	irow
	bsr	tmp_start			; largest block
	dc.w	_MaxBlock
	lsr.l	#8,d0
	lsr.l	#2,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_kb(pc),a0
	bsr	cat_str
	lea	s_lmax(pc),a0
	bsr	irow
	bsr	tmp_start			; benchmark buffers
	move.l	V_BSZ(a5),d0
	bne.s	.b1
	lea	s_none(pc),a0
	bsr	cat_str
	bra.s	.b2
.b1	lea	s_2x(pc),a0
	bsr	cat_str
	move.l	V_BSZ(a5),d0
	lsr.l	#8,d0
	lsr.l	#2,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_kb(pc),a0
	bsr	cat_str
.b2	lea	s_lbuf(pc),a0
	bsr	irow
	addq.w	#4,d7
	lea	s_hhost(pc),a0
	bsr	heading
	bsr	tmp_start			; host agent
	tst.l	V_HOST(a5)
	bne.s	.h1
	lea	s_hoff(pc),a0
	bsr	cat_str
	bra.s	.h2
.h1	lea	s_ion(pc),a0
	bsr	cat_str
	move.l	V_HVER(a5),d0
	moveq	#0,d1
	bsr	cat_num
.h2	lea	s_lagent(pc),a0
	bsr	irow
	bsr	tmp_start			; marker file
	lea	s_mfound(pc),a0
	tst.w	V_MARK(a5)
	bne.s	.m1
	lea	s_mnot(pc),a0
.m1	bsr	cat_str
	lea	s_lmark(pc),a0
	bsr	irow
	bsr	tmp_start			; Amiga CPU
	tst.l	V_HOST(a5)
	beq.s	.q0
	lea	s_c680(pc),a0
	bsr	cat_str
	move.l	V_HCPU(a5),d0
	moveq	#0,d1
	bsr	cat_num
.q0	lea	s_lacpu(pc),a0
	bsr	irow
	bsr	tmp_start			; Amiga free memory
	tst.l	V_HOST(a5)
	beq.s	.q1
	lea	s_fast(pc),a0
	bsr	cat_str
	move.l	V_HFAST(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_chip(pc),a0
	bsr	cat_str
	move.l	V_HCHIP(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_kb(pc),a0
	bsr	cat_str
.q1	lea	s_lamem(pc),a0
	bsr	irow
	bsr	tmp_start			; timer
	lea	s_tick(pc),a0
	tst.l	V_HOST(a5)
	beq.s	.t1
	lea	s_hclock(pc),a0
.t1	bsr	cat_str
	lea	s_ltimer(pc),a0
	bsr	irow
	movem.l	(sp)+,d7/a2-a4
	rts

; ---- tab 3: the host agent ----
tab_agent:
	movem.l	d7/a2-a4,-(sp)
	moveq	#38,d7
	lea	s_hchan(pc),a0
	bsr	heading
	bsr	tmp_start			; host agent
	tst.l	V_HOST(a5)
	bne.s	.h1
	lea	s_hoff(pc),a0
	bsr	cat_str
	bra.s	.h2
.h1	lea	s_ion(pc),a0
	bsr	cat_str
	move.l	V_HVER(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_amiga(pc),a0
	bsr	cat_str
	move.l	V_HCPU(a5),d0
	moveq	#0,d1
	bsr	cat_num
.h2	lea	s_lagent(pc),a0
	bsr	irow
	bsr	tmp_start			; marker file
	lea	s_mfound(pc),a0
	tst.w	V_MARK(a5)
	bne.s	.m1
	lea	s_mnot(pc),a0
.m1	bsr	cat_str
	lea	s_lmark(pc),a0
	bsr	irow
	bsr	fetch_tail
	movem.l	(sp)+,d7/a2-a4
	; the live part follows
agent_dyn:				; file paths, command channel, last command, the host log tail (also redrawn every 1.5 s)
	movem.l	d0-d7/a0-a4,-(sp)
	moveq	#72,d0
	moveq	#4,d1
	move.w	#250,d2
	move.w	V_WW(a5),d3
	subq.w	#5,d3
	bsr	erase_r
	moveq	#82,d7
	bsr	tmp_start			; command file: what the host says, else the default
	tst.b	V_CMDP(a5)
	beq.s	.f1
	lea	V_CMDP(a5),a0
	moveq	#56,d1
	bsr	cat_cstr
	bra.s	.f2
.f1	lea	s_cmdfile(pc),a0
	bsr	cat_str
.f2	lea	s_lcmd(pc),a0
	bsr	irow
	bsr	tmp_start			; log file
	tst.b	V_LOGP(a5)
	beq.s	.f3
	lea	V_LOGP(a5),a0
	moveq	#56,d1
	bsr	cat_cstr
	bra.s	.f4
.f3	lea	s_logfile(pc),a0
	bsr	cat_str
.f4	lea	s_llog(pc),a0
	bsr	irow
	bsr	tmp_start			; command channel
	tst.l	V_HOST(a5)
	bne.s	.c1
	lea	s_choff(pc),a0
	bsr	cat_str
	bra.s	.c3
.c1	tst.w	V_POLLOK(a5)
	bne.s	.c2
	lea	s_chdead(pc),a0
	bsr	cat_str
	bra.s	.c3
.c2	lea	s_chalive(pc),a0
	bsr	cat_str
	move.l	V_NCMD(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_chalive2(pc),a0
	bsr	cat_str
.c3	lea	s_lchan(pc),a0
	bsr	irow
	bsr	tmp_start			; last command
	tst.b	V_LASTC(a5)
	bne.s	.l1
	lea	s_nonecmd(pc),a0
	bsr	cat_str
	bra.s	.l2
.l1	lea	V_LASTC(a5),a0
	bsr	cat_str
.l2	lea	s_llast(pc),a0
	bsr	irow
	tst.w	V_TAILN(a5)
	beq	.ring
	bsr	tmp_start			; heading: Amiga log, last N lines, B bytes written
	lea	s_htail1(pc),a0
	bsr	cat_str
	moveq	#0,d0
	move.w	V_TAILN(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_htail2(pc),a0
	bsr	cat_str
	move.l	V_TAILOFS(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_htail3(pc),a0
	bsr	cat_str
	lea	V_TMP(a5),a0
	bsr	heading
	bsr	font_mono
	moveq	#0,d5				; i
.t	cmp.w	V_TAILN(a5),d5
	bcc.s	.rd
	move.w	d5,d0
	mulu.w	#80,d0
	lea	V_TAIL(a5),a0
	adda.l	d0,a0
	bsr	tmp_start
	moveq	#79,d1
	bsr	cat_cstr
	moveq	#10,d0
	move.w	d7,d1
	bsr	draw_tmp
	add.w	#10,d7
	addq.w	#1,d5
	bra.s	.t
.ring	lea	s_hring(pc),a0
	bsr	heading
	bsr	font_mono
	move.w	V_RINGC(a5),d6			; lines held
	moveq	#0,d5				; i
.r	cmp.w	d6,d5
	bcc.s	.rd
	move.w	V_RINGW(a5),d0			; oldest = (W - C + i) mod 10
	sub.w	d6,d0
	add.w	d5,d0
	add.w	#NLINES,d0
	cmp.w	#NLINES,d0
	bcs.s	.ri
	sub.w	#NLINES,d0
.ri	mulu.w	#80,d0
	lea	V_RING(a5),a0
	adda.l	d0,a0
	moveq	#10,d0
	move.w	d7,d1
	bsr	draw_pstr
	addq.w	#1,d7
	add.w	#9,d7
	addq.w	#1,d5
	bra.s	.r
.rd	movem.l	(sp)+,d0-d7/a0-a4
	rts

fetch_paths:				; the configured log / command file paths from the host (function 13); "" when it cannot
	clr.b	V_LOGP(a5)
	clr.b	V_CMDP(a5)
	tst.l	V_HOST(a5)
	beq.s	.x
	moveq	#13,d0
	lea	V_LOGP(a5),a0
	moveq	#58,d1
	moveq	#0,d2			; 0 = the log file
	bsr	host_call
	moveq	#13,d0
	lea	V_CMDP(a5),a0
	moveq	#58,d1
	moveq	#1,d2			; 1 = the command file
	bsr	host_call
.x	rts

fetch_tail:				; the host's last log lines (function 12) -> V_TAIL, V_TAILN, V_TAILOFS, V_TAILSEQ
	clr.w	V_TAILN(a5)
	tst.l	V_HOST(a5)
	beq.s	.x
	moveq	#12,d0
	lea	V_TAIL(a5),a0
	move.l	#800,d1
	moveq	#10,d2
	bsr	host_call
	cmp.l	#10,d0			; an older host answers $FFFFFFFF
	bhi.s	.x
	move.w	d0,V_TAILN(a5)
	move.l	d1,V_TAILOFS(a5)
	move.l	d2,V_TAILSEQ(a5)
.x	rts

agent_idle:				; every 1.5 s while the Agent tab is visible, only when something changed
	cmp.w	#3,V_VIEW(a5)
	bne.s	.x
	bsr	get_ticks
	move.l	d0,d1
	sub.l	V_MLAST(a5),d1
	cmp.l	#90,d1
	bcs.s	.x
	move.l	d0,V_MLAST(a5)
	bsr	fetch_tail
	moveq	#0,d0
	move.w	V_RINGW(a5),d0
	add.l	V_NCMD(a5),d0
	add.l	V_TAILSEQ(a5),d0
	moveq	#0,d1
	move.w	V_POLLOK(a5),d1
	lsl.l	#8,d1
	add.l	d1,d0
	cmp.l	V_ALAST(a5),d0
	beq.s	.x
	move.l	d0,V_ALAST(a5)
	bra	agent_dyn
.x	rts

; ---- tab 1: benchmark ----
BCR1	equ 246			; right edges of the columns
BCR2	equ 294
BCR3	equ 342
BCRA	equ 394
BUNIT	equ 404
BBARL	equ 70			; bar slot
BBARR	equ 192

tab_bench:
	bsr	bench_table
	bsr	bench_status
	bra	draw_hint

bench_table:				; header and the 11 rows (preserves all registers)
	movem.l	d0-d7/a0-a4,-(sp)
	bsr	font_mono
	lea	s_htest(pc),a0
	moveq	#14,d0
	moveq	#38,d1
	bsr	draw_pstr
	lea	s_hbar(pc),a0
	moveq	#BBARL,d0
	moveq	#38,d1
	bsr	draw_pstr
	lea	s_hrun1(pc),a0
	move.w	#BCR1,d0
	bsr	hdr_right
	lea	s_hrun2(pc),a0
	move.w	#BCR2,d0
	bsr	hdr_right
	lea	s_hrun3(pc),a0
	move.w	#BCR3,d0
	bsr	hdr_right
	lea	s_havg(pc),a0
	move.w	#BCRA,d0
	bsr	hdr_right
	moveq	#14,d0				; rule under the header
	move.w	d0,-(sp)
	moveq	#41,d0
	move.w	d0,-(sp)
	dc.w	_MoveTo
	move.w	V_WW(a5),d0
	sub.w	#12,d0
	move.w	d0,-(sp)
	moveq	#41,d0
	move.w	d0,-(sp)
	dc.w	_LineTo
	moveq	#0,d7
.r	move.w	d7,d0
	bsr	bench_row
	addq.w	#1,d7
	cmp.w	#NPHASES,d7
	bcs.s	.r
	movem.l	(sp)+,d0-d7/a0-a4
	rts

hdr_right:				; a0 = text, d0.w = right edge, baseline 38
	move.l	a0,-(sp)
	move.w	d0,-(sp)
	bsr	str_width
	move.w	(sp)+,d1
	sub.w	d0,d1
	move.w	d1,d0
	moveq	#38,d1
	move.l	(sp)+,a0
	bra	draw_pstr

bench_row:				; d0.w = phase: erase and draw its row
	movem.l	d3-d7/a2-a4,-(sp)
	move.w	d0,d7
	mulu.w	#13,d0
	add.w	#52,d0
	move.w	d0,d6				; baseline
	move.w	d6,d0
	sub.w	#10,d0
	moveq	#4,d1
	move.w	d6,d2
	addq.w	#3,d2
	move.w	V_WW(a5),d3
	sub.w	#6,d3
	bsr	erase_r
	bsr	font_mono
	tst.w	V_RUNNING(a5)			; marker on the running test
	beq.s	.nm
	cmp.w	V_CURPH(a5),d7
	bne.s	.nm
	lea	s_mark(pc),a0
	moveq	#4,d0
	move.w	d6,d1
	bsr	draw_pstr
.nm	lea	ptable(pc),a3
	move.w	d7,d0
	mulu.w	#20,d0
	add.l	d0,a3
	lea	ptable(pc),a0
	add.l	(a3),a0
	moveq	#14,d0
	move.w	d6,d1
	bsr	draw_pstr
	move.w	V_SKIPM(a5),d0
	btst	d7,d0
	beq.s	.data
	bsr	tmp_start			; skipped: nofpu ...
	lea	s_skipd(pc),a0
	bsr	cat_str
	lea	V_SKIPR(a5),a1
	move.w	d7,d0
	add.w	d0,d0
	move.w	(a1,d0.w),d0
	lea	ptable(pc),a0
	adda.w	d0,a0
	bsr	cat_str
	moveq	#BBARL,d0
	move.w	d6,d1
	bsr	draw_tmp
	bra	.x
.data	move.w	d7,d0
	bsr	avg_rate
	move.l	d0,d4				; average
	lea	punit(pc),a0
	moveq	#0,d0
	move.b	(a0,d7.w),d0
	bsr	group_max
	move.l	d0,d5				; best average of this unit
	move.w	d6,d0				; bar slot
	subq.w	#8,d0
	moveq	#BBARL,d1
	move.w	d6,d2
	move.w	#BBARR,d3
	bsr	frame_r
	tst.l	d4
	beq.s	.nb
	tst.l	d5
	beq.s	.nb
	move.l	d4,d3
	mulu.l	#(BBARR-BBARL-3),d3
	divu.l	d5,d3
	addq.l	#1,d3
	add.w	#(BBARL+1),d3
	move.w	d6,d0
	subq.w	#7,d0
	moveq	#(BBARL+1),d1
	move.w	d6,d2
	subq.w	#1,d2
	bsr	paint_r
.nb	moveq	#0,d3				; the three runs
.run	lea	V_RATE(a5),a0
	move.w	d7,d0
	mulu.w	#3,d0
	add.w	d3,d0
	lsl.w	#2,d0
	move.l	(a0,d0.w),d0
	bsr	tmp_start
	tst.l	d0
	bne.s	.rv
	moveq	#'-',d0
	bsr	cat_ch
	bra.s	.rp
.rv	bsr	cat_fix10
.rp	lea	bcols(pc),a0
	move.w	d3,d0
	add.w	d0,d0
	move.w	(a0,d0.w),d0
	move.w	d6,d1
	bsr	draw_tmp_right
	addq.w	#1,d3
	cmp.w	#RUNS,d3
	bcs.s	.run
	bsr	tmp_start			; the average
	move.l	d4,d0
	bne.s	.av
	moveq	#'-',d0
	bsr	cat_ch
	bra.s	.ap
.av	bsr	cat_fix10
.ap	bsr	font_bold
	move.w	#BCRA,d0
	move.w	d6,d1
	bsr	draw_tmp_right
	bsr	font_mono
	lea	punit(pc),a0
	moveq	#0,d0
	move.b	(a0,d7.w),d0
	add.w	d0,d0
	lea	unit_tab(pc),a0
	move.w	(a0,d0.w),d0
	lea	unit_tab(pc),a0
	lea	(a0,d0.w),a0
	move.w	#BUNIT,d0
	move.w	d6,d1
	bsr	draw_pstr
.x	movem.l	(sp)+,d3-d7/a2-a4
	rts

bcols:	dc.w	BCR1,BCR2,BCR3

avg_rate:				; d0.w = phase -> d0 = average x10 of the finished runs, d1 = how many
	movem.l	d2-d3/a0,-(sp)
	and.l	#$FFFF,d0
	mulu.w	#12,d0
	lea	V_RATE(a5),a0
	add.l	d0,a0
	moveq	#0,d1
	moveq	#0,d2
	moveq	#RUNS-1,d3
.l	move.l	(a0)+,d0
	beq.s	.s
	add.l	d0,d2
	addq.l	#1,d1
.s	dbra	d3,.l
	move.l	d2,d0
	tst.l	d1
	beq.s	.x
	divu.l	d1,d0
.x	movem.l	(sp)+,d2-d3/a0
	rts

group_max:				; d0 = unit -> d0 = the best average among the phases of that unit
	movem.l	d1-d4/a0,-(sp)
	move.l	d0,d4
	moveq	#0,d3
	moveq	#0,d2
.l	lea	punit(pc),a0
	moveq	#0,d0
	move.b	(a0,d2.w),d0
	cmp.l	d4,d0
	bne.s	.n
	move.l	d2,d0
	bsr	avg_rate
	cmp.l	d3,d0
	bls.s	.n
	move.l	d0,d3
.n	addq.w	#1,d2
	cmp.w	#NPHASES,d2
	bcs.s	.l
	move.l	d3,d0
	movem.l	(sp)+,d1-d4/a0
	rts

sum_item:				; d0.w = phase: "name 12.3 unit   " appended to the string at a2 (when it has a result)
	movem.l	d3-d4/a3,-(sp)
	move.w	d0,d4
	bsr	avg_rate
	tst.l	d0
	beq.s	.x
	move.l	d0,d3
	lea	ptable(pc),a3
	move.w	d4,d0
	mulu.w	#20,d0
	add.l	d0,a3
	lea	ptable(pc),a0
	add.l	(a3),a0
	bsr	cat_str
	moveq	#' ',d0
	bsr	cat_ch
	move.l	d3,d0
	bsr	cat_fix10
	moveq	#' ',d0
	bsr	cat_ch
	lea	punit(pc),a0
	moveq	#0,d0
	move.b	(a0,d4.w),d0
	add.w	d0,d0
	lea	unit_tab(pc),a0
	move.w	(a0,d0.w),d0
	lea	unit_tab(pc),a0
	lea	(a0,d0.w),a0
	bsr	cat_str
	lea	s_gap(pc),a0
	bsr	cat_str
.x	movem.l	(sp)+,d3-d4/a3
	rts

bench_status:				; progress bar, status line and summary (preserves all registers)
	movem.l	d0-d7/a0-a4,-(sp)
	move.w	#188,d0
	moveq	#4,d1
	move.w	#254,d2
	move.w	V_WW(a5),d3
	sub.w	#6,d3
	bsr	erase_r
	move.w	#192,d0				; progress bar
	moveq	#12,d1
	move.w	#204,d2
	move.w	#392,d3
	bsr	frame_r
	moveq	#0,d3
	move.w	V_DONE(a5),d3
	mulu.l	#378,d3
	divu.l	#(RUNS*NPHASES),d3
	beq.s	.nf
	add.w	#13,d3
	move.w	#193,d0
	moveq	#13,d1
	move.w	#203,d2
	bsr	paint_r
.nf	bsr	font_ui
	bsr	tmp_start			; percent
	moveq	#0,d0
	move.w	V_DONE(a5),d0
	mulu.l	#100,d0
	divu.l	#(RUNS*NPHASES),d0
	moveq	#3,d1
	bsr	cat_num
	lea	s_pct(pc),a0
	bsr	cat_str
	move.w	#400,d0
	move.w	#203,d1
	bsr	draw_tmp
	bsr	tmp_start			; status
	move.w	V_BSTATE(a5),d0
	beq.s	.s0
	cmp.w	#1,d0
	beq.s	.s1
	lea	s_fin(pc),a0			; finished
	bsr	cat_str
	move.l	V_BTOT(a5),d0
	divu.l	#60,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_fin2(pc),a0
	bsr	cat_str
	lea	s_tick(pc),a0
	tst.l	V_HOST(a5)
	beq.s	.f1
	lea	s_hclock(pc),a0
.f1	bsr	cat_str
	lea	s_fin3(pc),a0
	bsr	cat_str
	bra.s	.sd
.s0	lea	s_bnever(pc),a0
	bsr	cat_str
	bra.s	.sd
.s1	lea	s_running(pc),a0
	bsr	cat_str
	moveq	#0,d0
	move.w	V_CURRUN(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_of3(pc),a0
	bsr	cat_str
	lea	ptable(pc),a3
	move.w	V_CURPH(a5),d0
	mulu.w	#20,d0
	add.l	d0,a3
	lea	ptable(pc),a0
	add.l	(a3),a0
	bsr	cat_str
	lea	s_el1(pc),a0
	bsr	cat_str
	bsr	get_ticks
	sub.l	V_BT0(a5),d0
	divu.l	#60,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_el2(pc),a0
	bsr	cat_str
.sd	moveq	#12,d0
	move.w	#220,d1
	bsr	draw_tmp
	bsr	tmp_start			; summary of the averages
	moveq	#0,d0
	bsr	sum_item
	moveq	#2,d0
	bsr	sum_item
	moveq	#5,d0
	bsr	sum_item
	moveq	#9,d0
	bsr	sum_item
	tst.b	(a2)
	beq.s	.x
	moveq	#12,d0
	move.w	#234,d1
	bsr	draw_tmp
	lea	s_note(pc),a0
	moveq	#12,d0
	move.w	#248,d1
	bsr	draw_pstr
.x	movem.l	(sp)+,d0-d7/a0-a4
	rts

bench_ui:				; repaint the table and the progress when the benchmark tab is showing
	cmp.w	#1,V_VIEW(a5)
	bne.s	.x
	bsr	bench_table
	bra	bench_status
.x	rts

bench_start:				; RUNBENCH, the Run benchmark button
	tst.w	V_RUNNING(a5)
	bne.s	.show
	moveq	#1,d0
	bsr	select_tab
	bra	bench_run
.show	moveq	#1,d0
	cmp.w	V_VIEW(a5),d0
	beq.s	.x
	bra	select_tab
.x	rts

bench_pump:				; between phases: the host command file and the event queue
	movem.l	d0-d7/a0-a4,-(sp)
	bsr	poll_host
	clr.l	V_SLEEP(a5)
	move.w	#8,-(sp)
.l	clr.w	V_GOT(a5)
	bsr	get_event
	tst.w	V_GOT(a5)
	beq.s	.d
	subq.w	#1,(sp)
	bne.s	.l
.d	addq.l	#2,sp
	move.l	#30,V_SLEEP(a5)
	movem.l	(sp)+,d0-d7/a0-a4
	rts

bench_run:				; the benchmark: RUNS runs of NPHASES phases
	movem.l	d2-d3,-(sp)
	move.w	#1,V_RUNNING(a5)
	move.w	#1,V_BSTATE(a5)
	clr.w	V_DONE(a5)
	clr.w	V_SKIPM(a5)
	clr.l	V_RESLEN(a5)
	lea	V_RATE(a5),a0
	moveq	#(RUNS*NPHASES)-1,d0
.rc	clr.l	(a0)+
	dbra	d0,.rc
	bsr	get_ticks
	move.l	d0,V_BT0(a5)
	bsr	redraw_window		; Run benchmark dimmed, table empty
	moveq	#1,d2			; run number
.run	move.l	d2,V_RUN(a5)
	move.w	d2,V_CURRUN(a5)
	bsr	tmp_start
	lea	s_run(pc),a0
	bsr	cat_str
	move.l	d2,d0
	moveq	#0,d1
	bsr	cat_num
	bsr	bench_line
	cmp.w	#1,d2
	bne.s	.nohdr
	bsr	bench_header
.nohdr	moveq	#0,d3
.ph	bsr	bench_pump
	move.w	d3,V_CURPH(a5)
	bsr	bench_ui
	move.l	d3,d0
	bsr	run_phase
	addq.w	#1,V_DONE(a5)
	bsr	bench_ui
	addq.w	#1,d3
	cmp.w	#NPHASES,d3
	bcs.s	.ph
	addq.w	#1,d2
	cmp.w	#RUNS,d2
	bls	.run
	; host counters
	tst.l	V_HOST(a5)
	beq.s	.nc
	moveq	#3,d0
	bsr	host_call
	move.l	d0,d3
	move.l	d1,d4
	move.l	d2,d5
	bsr	tmp_start
	lea	s_hcnt(pc),a0
	bsr	cat_str
	move.l	d3,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_idle(pc),a0
	bsr	cat_str
	move.l	d4,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_irqs(pc),a0
	bsr	cat_str
	move.l	d5,d0
	moveq	#0,d1
	bsr	cat_num
	bsr	bench_line
.nc	lea	s_done(pc),a0
	bsr	put_bench
	bsr	save_results
	bsr	get_ticks
	sub.l	V_BT0(a5),d0
	move.l	d0,V_BTOT(a5)
	clr.w	V_RUNNING(a5)
	move.w	#2,V_BSTATE(a5)
	bsr	redraw_window		; a clean window again (the QuickDraw phases painted over it)
	movem.l	(sp)+,d2-d3
	rts

bench_header:
	bsr	tmp_start
	lea	s_info(pc),a0
	bsr	cat_str
	move.l	V_BSZ(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_host(pc),a0
	bsr	cat_str
	move.l	V_HOST(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_fpu(pc),a0
	bsr	cat_str
	move.l	V_FPU(a5),d0
	beq.s	.f
	moveq	#1,d0
.f	moveq	#0,d1
	bsr	cat_num
	lea	s_runs(pc),a0
	bsr	cat_str
	moveq	#RUNS,d0
	moveq	#0,d1
	bsr	cat_num
	bsr	bench_line
	tst.l	V_HOST(a5)
	beq.s	.x
	bsr	tmp_start
	lea	s_hinfo(pc),a0
	bsr	cat_str
	move.l	V_HVER(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_hcpu(pc),a0
	bsr	cat_str
	move.l	V_HCPU(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_hfast(pc),a0
	bsr	cat_str
	move.l	V_HFAST(a5),d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_hchip(pc),a0
	bsr	cat_str
	move.l	V_HCHIP(a5),d0
	moveq	#0,d1
	bsr	cat_num
	bsr	bench_line
.x	rts

; ================= phase driver =================
; ptable entry (20 bytes): name offset, run routine offset, first rep count,
; working-set size (-1 = buffer size), flags
F_BUF	equ 0
F_FPU	equ 1
F_QD	equ 2
F_FSETUP equ 3
F_NEEDF	equ 4
F_FEND	equ 5

PHASE	MACRO			; name, run, start, size, flags
	dc.l	\1-ptable,\2-ptable,\3,\4,\5
	ENDM

ptable:
	PHASE	n_alu,run_alu,262144,0,0
	PHASE	n_fpu,run_fpu,65536,0,2
	PHASE	n_memcpy,run_memcpy,1,-1,1
	PHASE	n_memset,run_memset,1,-1,1
	PHASE	n_read,run_read,1,-1,1
	PHASE	n_rect,run_rect,256,40000,4
	PHASE	n_copybits,run_copybits,64,32768,4
	PHASE	n_scroll,run_scroll,64,120000,4
	PHASE	n_text,run_text,1024,0,4
	PHASE	n_fwrite,run_fwrite,1,4194304,24
	PHASE	n_fread,run_fread,1,4194304,$30

run_phase:				; d0 = phase index
	movem.l	d2-d7/a2-a4,-(sp)
	move.l	d0,V_PHI(a5)
	lea	ptable(pc),a3
	mulu.w	#20,d0
	add.l	d0,a3
	move.l	16(a3),d4
	btst	#F_FPU,d4
	beq.s	.nf
	tst.l	V_FPU(a5)
	bne.s	.nf
	lea	r_nofpu(pc),a0
	bra	.skip
.nf	btst	#F_BUF,d4
	beq.s	.nb
	tst.l	V_BSZ(a5)
	bne.s	.nb
	lea	r_nomem(pc),a0
	bra	.skip
.nb	btst	#F_FSETUP,d4
	beq.s	.nfs
	bsr	file_setup
.nfs	btst	#F_NEEDF,d4
	beq.s	.go
	tst.l	V_FOK(a5)
	bne.s	.go
	lea	r_nofile(pc),a0
	bra	.skip
.go	move.l	V_PHI(a5),d0
	lsl.l	#2,d0
	lea	V_REPS(a5),a0
	move.l	(a0,d0.l),d6
	bne.s	.try
	move.l	8(a3),d6
.try	bsr	t_begin
	lea	ptable(pc),a0
	add.l	4(a3),a0
	move.l	d6,d0
	movem.l	d4/d6/a3,-(sp)
	jsr	(a0)
	movem.l	(sp)+,d4/d6/a3
	bsr	t_stop
	btst	#F_NEEDF,d4		; a failed disk call ends the phase at once
	beq.s	.nfc
	tst.l	V_FOK(a5)
	bne.s	.nfc
	lea	r_ioerr(pc),a0
	bra	.skip
.nfc	tst.l	V_HOST(a5)
	beq.s	.tk
	cmp.l	#2000000,V_US(a5)
	bcc.s	.ok
	bra.s	.more
.tk	cmp.l	#120,V_TK(a5)
	bcc.s	.ok
.more	cmp.l	#$20000000,d6
	bcc.s	.ok
	lsl.l	#2,d6
	bra.s	.try
.ok	move.l	V_PHI(a5),d0
	lsl.l	#2,d0
	lea	V_REPS(a5),a0
	move.l	d6,(a0,d0.l)
	bsr	store_rate
	btst	#F_QD,d4
	beq.s	.nq
	bsr	redraw_window
.nq	bsr	tmp_start
	lea	s_bench(pc),a0
	bsr	cat_str
	lea	ptable(pc),a0
	add.l	(a3),a0
	bsr	cat_str
	lea	s_reps(pc),a0
	bsr	cat_str
	move.l	d6,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_ticks(pc),a0
	bsr	cat_str
	move.l	V_TK(a5),d0
	moveq	#0,d1
	bsr	cat_num
	tst.l	V_HOST(a5)
	beq.s	.nu
	lea	s_us(pc),a0
	bsr	cat_str
	move.l	V_US(a5),d0
	moveq	#0,d1
	bsr	cat_num
.nu	lea	s_size(pc),a0
	bsr	cat_str
	move.l	12(a3),d0
	cmp.l	#-1,d0
	bne.s	.sz
	move.l	V_BSZ(a5),d0
.sz	moveq	#0,d1
	bsr	cat_num
	bsr	bench_line
	bra.s	.end
.skip	move.l	a0,a4
	move.w	V_SKIPM(a5),d1		; remember the skip for the table
	move.l	V_PHI(a5),d0
	bset	d0,d1
	move.w	d1,V_SKIPM(a5)
	move.l	a4,d1
	lea	ptable(pc),a1
	sub.l	a1,d1
	lea	V_SKIPR(a5),a1
	add.w	d0,d0
	move.w	d1,(a1,d0.w)
	bsr	tmp_start
	lea	s_bench(pc),a0
	bsr	cat_str
	lea	ptable(pc),a0
	add.l	(a3),a0
	bsr	cat_str
	lea	s_skip(pc),a0
	bsr	cat_str
	move.l	a4,a0
	bsr	cat_str
	bsr	bench_line
.end	btst	#F_FEND,d4
	beq.s	.nfe
	bsr	file_end
.nfe	movem.l	(sp)+,d2-d7/a2-a4
	rts

; ================= the phases (d0 = repetitions) =================
run_alu:
	move.l	#12345,d1
	moveq	#7,d6
	move.l	#$10001,d7
	move.w	#77,d4
	moveq	#3,d5
	moveq	#0,d2
	moveq	#99,d3
.l	add.l	d1,d2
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
	move.l	d1,V_SINK(a5)
	rts

run_fpu:
	fmove.l	#1,fp0
	fmove.l	#3,fp1
	fmove.l	#2,fp2
.l	fmul.x	fp1,fp0
	fdiv.x	fp1,fp0
	fadd.x	fp2,fp0
	fsub.x	fp2,fp0
	subq.l	#1,d0
	bne.s	.l
	rts

run_memcpy:
	move.l	d0,d7
.p	move.l	V_BUFA(a5),a0
	move.l	V_BUFB(a5),a1
	move.l	V_BSZ(a5),d0
	lsr.l	#4,d0
.c	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	subq.l	#1,d0
	bne.s	.c
	subq.l	#1,d7
	bne.s	.p
	rts

run_memset:
	move.l	d0,d7
	move.l	#$A5A5A5A5,d2
.p	move.l	V_BUFB(a5),a1
	move.l	V_BSZ(a5),d0
	lsr.l	#4,d0
.c	move.l	d2,(a1)+
	move.l	d2,(a1)+
	move.l	d2,(a1)+
	move.l	d2,(a1)+
	subq.l	#1,d0
	bne.s	.c
	subq.l	#1,d7
	bne.s	.p
	rts

run_read:
	move.l	d0,d7
	moveq	#0,d1
.p	move.l	V_BUFA(a5),a0
	move.l	V_BSZ(a5),d0
	lsr.l	#4,d0
.c	add.l	(a0)+,d1
	add.l	(a0)+,d1
	add.l	(a0)+,d1
	add.l	(a0)+,d1
	subq.l	#1,d0
	bne.s	.c
	subq.l	#1,d7
	bne.s	.p
	move.l	d1,V_SINK(a5)
	rts

run_rect:				; one rep = PaintRect + FillRect of 200x200
	move.l	d0,d7
	SETR	V_R1,60,60,260,260
.l	pea	V_R1(a5)
	dc.w	_PaintRect
	pea	V_R1(a5)
	pea	-28(a5)
	dc.w	_FillRect
	subq.l	#1,d7
	bne.s	.l
	rts

run_copybits:				; one rep = one 256x128 CopyBits
	move.l	d0,d7			; both rects inside the 560x400 window: until
	SETR	V_R1,40,20,296,148	; 0.2.4 the destination was (40,300)-(296,556),
	SETR	V_R2,40,150,296,278	; clipped away, and only the call was timed
	pea	V_R1(a5)
	pea	-28(a5)
	dc.w	_FillRect
.l	move.l	-4(a5),a0
	lea	2(a0),a0
	move.l	a0,-(sp)
	move.l	a0,-(sp)
	pea	V_R1(a5)
	pea	V_R2(a5)
	clr.w	-(sp)
	clr.l	-(sp)
	dc.w	_CopyBits
	subq.l	#1,d7
	bne.s	.l
	rts

run_scroll:				; one rep = one ScrollRect of 400x300
	move.l	d0,d7
	SETR	V_R1,40,20,340,420
	subq.l	#4,sp
	dc.w	_NewRgn
	move.l	(sp)+,V_RGN(a5)
	pea	V_R1(a5)
	pea	-28(a5)
	dc.w	_FillRect
.l	pea	V_R1(a5)
	clr.w	-(sp)
	move.w	#3,-(sp)
	move.l	V_RGN(a5),-(sp)
	dc.w	_ScrollRect
	subq.l	#1,d7
	bne.s	.l
	move.l	V_RGN(a5),-(sp)
	dc.w	_DisposeRgn
	rts

run_text:				; one rep = one DrawString (Monaco 12, as ever)
	move.l	d0,-(sp)
	moveq	#4,d0
	moveq	#12,d1
	bsr	set_font
	move.l	(sp)+,d7
	moveq	#0,d6
.l	move.w	d6,d0
	and.w	#7,d0
	mulu.w	#40,d0
	add.w	#20,d0
	move.w	d0,-(sp)
	move.w	d6,d0
	and.w	#31,d0
	mulu.w	#12,d0
	add.w	#30,d0
	move.w	d0,-(sp)
	dc.w	_MoveTo
	pea	s_sample(pc)
	dc.w	_DrawString
	addq.w	#1,d6
	subq.l	#1,d7
	bne.s	.l
	rts

; ---- File Manager: one rep = write / read 4 MB in 64 KB blocks ----
pb_clear:
	lea	V_PB(a5),a0
	moveq	#19,d0
.c	clr.l	(a0)+
	dbra	d0,.c
	rts

file_setup:				; V_FOK = 1 when a 4 MB temp file is open
	clr.l	V_FOK(a5)
	tst.l	V_FBUF(a5)
	beq	.fail
.again	bsr	pb_clear
	lea	f_name(pc),a0
	move.l	a0,V_PB+18(a5)
	move.w	V_VREF(a5),V_PB+22(a5)
	lea	V_PB(a5),a0
	dc.w	_Delete
	bsr	pb_clear
	lea	f_name(pc),a0
	move.l	a0,V_PB+18(a5)
	move.w	V_VREF(a5),V_PB+22(a5)
	lea	V_PB(a5),a0
	dc.w	_Create
	tst.w	d0
	beq.s	.created
	tst.w	V_VREF(a5)		; BootDrive guess failed: try the default volume
	beq.s	.cerr
	clr.w	V_VREF(a5)
	bra.s	.again
.cerr	lea	s_fcreate(pc),a0
	bra.s	.err
.created
	bsr	pb_clear
	lea	f_name(pc),a0
	move.l	a0,V_PB+18(a5)
	move.w	V_VREF(a5),V_PB+22(a5)
	move.b	#3,V_PB+27(a5)
	lea	V_PB(a5),a0
	dc.w	_Open
	tst.w	d0
	bne.s	.oerr
	move.w	V_PB+24(a5),V_FREF(a5)
	move.l	#1,V_FOK(a5)
	rts
.oerr	lea	s_fopen(pc),a0
.err	move.l	a0,a4
	move.w	d0,d3
	bsr	tmp_start
	lea	s_fileerr(pc),a0
	bsr	cat_str
	move.l	a4,a0
	bsr	cat_str
	lea	s_err(pc),a0
	bsr	cat_str
	move.w	d3,d0
	bsr	cat_signed
	bsr	bench_line
.fail	rts

file_io:				; d0 = reps, a1 -> trap id: 0 write, 1 read; clears V_FOK on error
	move.l	d0,d7
.pass	moveq	#64,d6
	moveq	#1,d5			; first block: fsFromStart, offset 0
.blk	bsr	pb_fill
	move.w	d5,V_PB+44(a5)
	lea	V_PB(a5),a0
	tst.w	d3
	bne.s	.rd
	dc.w	_Write
	bra.s	.chk
.rd	dc.w	_Read
.chk	tst.w	d0
	bne.s	.bad
	moveq	#0,d5			; later blocks: at mark
	subq.w	#1,d6
	bne.s	.blk
	subq.l	#1,d7
	bne.s	.pass
	tst.w	d3
	bne.s	.x
	bsr	pb_clear
	move.w	V_VREF(a5),V_PB+22(a5)
	lea	V_PB(a5),a0
	dc.w	_FlushVol
.x	rts
.bad	clr.l	V_FOK(a5)
	rts

pb_fill:
	bsr	pb_clear
	move.w	V_FREF(a5),V_PB+24(a5)
	move.l	V_FBUF(a5),V_PB+32(a5)
	move.l	#65536,V_PB+36(a5)
	rts

run_fwrite:
	moveq	#0,d3
	bra	file_io
run_fread:
	moveq	#1,d3
	bra	file_io

file_end:
	tst.l	V_FBUF(a5)
	beq.s	.x
	bsr	pb_clear
	move.w	V_FREF(a5),V_PB+24(a5)
	lea	V_PB(a5),a0
	dc.w	_Close
	bsr	pb_clear
	lea	f_name(pc),a0
	move.l	a0,V_PB+18(a5)
	move.w	V_VREF(a5),V_PB+22(a5)
	lea	V_PB(a5),a0
	dc.w	_Delete
	clr.l	V_FOK(a5)
.x	rts

save_results:				; BENCH lines -> "Amitosh Control Results.txt" next to the program
	tst.l	V_RES(a5)
	beq.s	.x
	bsr	pb_clear
	lea	r_name(pc),a0
	move.l	a0,V_PB+18(a5)
	lea	V_PB(a5),a0
	dc.w	_Delete
	bsr	pb_clear
	lea	r_name(pc),a0
	move.l	a0,V_PB+18(a5)
	lea	V_PB(a5),a0
	dc.w	_Create
	bsr	pb_clear
	lea	r_name(pc),a0
	move.l	a0,V_PB+18(a5)
	move.b	#2,V_PB+27(a5)
	lea	V_PB(a5),a0
	dc.w	_Open
	tst.w	d0
	bne.s	.x
	move.w	V_PB+24(a5),d3
	bsr	pb_clear
	move.w	d3,V_PB+24(a5)
	move.l	V_RES(a5),V_PB+32(a5)
	move.l	V_RESLEN(a5),V_PB+36(a5)
	lea	V_PB(a5),a0
	dc.w	_Write
	bsr	pb_clear
	move.w	d3,V_PB+24(a5)
	lea	V_PB(a5),a0
	dc.w	_Close
.x	rts

store_rate:				; d6 = reps, a3 = ptable entry: rate x10 -> V_RATE (all registers kept)
	movem.l	d0-d5/a0,-(sp)
	move.l	V_TK(a5),d2
	mulu.l	#133,d2
	lsr.l	#3,d2			; ms from ticks (16.6 ms per tick)
	tst.l	V_HOST(a5)
	beq.s	.ms
	move.l	V_US(a5),d2
	divu.l	#1000,d2
.ms	tst.l	d2
	bne.s	.m1
	moveq	#1,d2
.m1	move.l	V_PHI(a5),d0
	lea	punit(pc),a0
	moveq	#0,d1
	move.b	(a0,d0.w),d1
	move.l	12(a3),d3		; working set per rep
	cmp.l	#-1,d3
	bne.s	.sz
	move.l	V_BSZ(a5),d3
.sz	tst.w	d1
	beq.s	.mb
	cmp.w	#1,d1
	beq.s	.ops
	divu.l	#100,d3			; Mpix/s x10 = reps * (pixels / 100) / ms
	mulu.l	d6,d3
	divu.l	d2,d3
	move.l	d3,d0
	bra.s	.st
.ops	move.l	d6,d3			; kops/s x10 = reps * 10 / ms
	mulu.l	#10,d3
	divu.l	d2,d3
	move.l	d3,d0
	bra.s	.st
.mb	lsr.l	#8,d3			; MB/s x10 = (KB of work) * 625 / (ms * 64)
	lsr.l	#2,d3
	mulu.l	d6,d3
	cmp.l	#6000000,d3
	bcs.s	.nb
	lsr.l	#4,d3
	lsr.l	#4,d2
	bne.s	.nb
	moveq	#1,d2
.nb	mulu.l	#625,d3
	lsl.l	#6,d2
	divu.l	d2,d3
	move.l	d3,d0
.st	tst.l	d0
	bne.s	.s1
	moveq	#1,d0
.s1	move.l	V_PHI(a5),d1
	mulu.w	#3,d1
	add.l	V_RUN(a5),d1
	subq.l	#1,d1
	lsl.l	#2,d1
	lea	V_RATE(a5),a0
	move.l	d0,(a0,d1.l)
	movem.l	(sp)+,d0-d5/a0
	rts

; ================= events and host commands =================
get_event:
	clr.w	-(sp)
	move.w	#$FFFF,-(sp)
	pea	V_EV(a5)
	move.l	V_SLEEP(a5),-(sp)
	clr.l	-(sp)
	dc.w	_WaitNextEvent
	move.w	(sp)+,d0
	lsr.w	#8,d0
	beq.s	.x
	move.w	#1,V_GOT(a5)
	move.w	V_EV(a5),d0
	cmp.w	#6,d0
	beq.s	.upd
	cmp.w	#3,d0
	beq.s	.key
	cmp.w	#1,d0
	beq	on_mouse
	cmp.w	#7,d0
	beq	mnt_diskevent
	cmp.w	#23,d0			; high level event: class in message, ID in where
	bne.s	.x
	cmp.l	#'aevt',V_EV+2(a5)	; quit (Shut Down, Restart); all others are ignored
	bne.s	.x
	cmp.l	#'quit',V_EV+10(a5)
	beq	do_exit
.x	rts
.upd	move.l	V_EV+2(a5),-(sp)
	dc.w	_BeginUpdate
	bsr	redraw_window
	move.l	V_EV+2(a5),-(sp)
	dc.w	_EndUpdate
	rts
.key	move.b	V_EV+5(a5),d0
	cmp.b	#13,d0
	beq.s	.enter
	cmp.b	#3,d0
	beq.s	.enter
	or.b	#$20,d0
	cmp.b	#'q',d0
	beq	do_exit
	cmp.b	#'r',d0
	beq.s	.ret
	cmp.b	#'s',d0
	beq	send_report
	moveq	#0,d1
	cmp.b	#'i',d0
	beq.s	.sel
	moveq	#1,d1
	cmp.b	#'b',d0
	beq.s	.sel
	moveq	#2,d1
	cmp.b	#'m',d0
	beq.s	.sel
	moveq	#3,d1
	cmp.b	#'a',d0
	bne.s	.x
.sel	move.w	d1,d0
	bra	select_tab
.enter	cmp.w	#2,V_VIEW(a5)		; Return / Enter on the Mount tab with an image selected: Mount
	bne.s	.ret
	move.l	V_MNT(a5),d0
	beq.s	.ret
	move.l	d0,a0
	tst.b	M_SEL(a0)
	beq.s	.ret
	moveq	#1,d0
	bra	btn_action
.ret	cmp.w	#1,V_VIEW(a5)		; Return / r: run the benchmark, refresh the other tabs
	bne.s	.r2
	bra	bench_start
.r2	moveq	#7,d0
	cmp.w	#2,V_VIEW(a5)
	bne.s	.r3
	moveq	#6,d0
.r3	bra	btn_action

do_exit:
	tst.l	V_FOK(a5)		; a benchmark run is leaving its temp file open
	beq.s	.n
	bsr	file_end
.n	dc.w	_ExitToShell

get_mouse:				; mouse down: d3 = v, d4 = h in window coordinates
	pea	V_EV+10(a5)
	dc.w	_GlobalToLocal
	move.w	V_EV+10(a5),d3
	move.w	V_EV+12(a5),d4
	rts

on_mouse:
	subq.w	#2,sp
	move.l	V_EV+10(a5),-(sp)
	pea	V_RW(a5)
	dc.w	_FindWindow
	move.w	(sp)+,d0
	cmp.w	#4,d0			; inDrag: move the window
	bne.s	.nd
	move.l	V_WIN(a5),-(sp)
	move.l	V_EV+10(a5),-(sp)
	pea	V_BND(a5)
	dc.w	_DragWindow
	rts
.nd	cmp.w	#3,d0			; inContent
	bne.s	.x
	bsr	get_mouse
	move.w	d3,d5
	move.w	d4,d6
	cmp.w	#22,d5
	bge.s	.body
	move.w	d6,d0			; the tab strip
	subq.w	#8,d0
	bmi.s	.x
	and.l	#$FFFF,d0
	divu.w	#88,d0			; quotient = tab, remainder = position inside it
	move.l	d0,d1
	swap	d1
	cmp.w	#84,d1
	bge.s	.x
	cmp.w	#4,d0
	bcc.s	.x
	and.l	#$FFFF,d0
	bra	select_tab
.body	bsr	btn_hit
	tst.w	d0
	beq.s	.nobtn
	move.w	10(a4),d0
	bsr	btn_enabled
	tst.w	d0
	beq.s	.x
	bsr	btn_rect
	move.w	d0,V_TR(a5)
	move.w	d1,V_TR+2(a5)
	move.w	d2,V_TR+4(a5)
	move.w	d3,V_TR+6(a5)
	bsr	track_rect
	tst.w	d0
	beq.s	.x
	move.w	10(a4),d0
	bra	btn_action
.nobtn	cmp.w	#2,V_VIEW(a5)
	bne.s	.x
	bra	mnt_click_body
.x	rts

btn_action:				; d0 = button id (see the button tables)
	cmp.w	#0,d0
	beq	bench_start
	cmp.w	#7,d0
	beq	refresh_tab
	cmp.w	#8,d0
	beq	ping_host
	cmp.w	#14,d0
	beq	send_report
	cmp.w	#9,d0
	bge	setup_button
	tst.l	V_MNT(a5)
	beq.s	.x
	subq.w	#1,d0			; 1..6 = the mount buttons 0..5
	bra	mnt_button
.x	rts

setup_button:				; d0 = button id 9..13; the answer becomes the window title
	lea	setup_ids(pc),a0
	sub.w	#9,d0
	move.b	(a0,d0.w),d0
	and.l	#$FF,d0
	bsr	setup_call
	tst.l	d0
	beq.s	.x
	move.l	d0,a0
	move.l	V_WIN(a5),-(sp)
	move.l	a0,-(sp)
	dc.w	_SetWTitle
.x	bsr	remote_query
	bra	redraw_window

remote_query:				; the switch state, asked here so that starting up runs no C code
	movem.l	d1-d4/a0-a1,-(sp)
	moveq	#-1,d0
	tst.l	V_HOST(a5)
	beq.s	.s
	moveq	#19,d0			; function 19, d1 = 2: ask
	moveq	#2,d1
	bsr	host_call
	cmp.l	#1,d0			; 0 off, 1 on; anything else: not allowed
	bls.s	.s
	moveq	#-1,d0
.s	move.w	d0,V_REMOTE(a5)
	movem.l	(sp)+,d1-d4/a0-a1
	rts

setup_call:				; d0 = action (mac/setup.c) -> d0
	movem.l	d1-d7/a0-a4/a6,-(sp)
	move.l	V_HOST(a5),d1
	lea	setup_blob(pc),a0
	jsr	(a0)
	movem.l	(sp)+,d1-d7/a0-a4/a6
	rts

setup_ids:	dc.b	2,3,1,4,5
	even

refresh_tab:				; Refresh on Info / Agent: ask the host again, repaint
	tst.l	V_HOST(a5)
	beq.s	.d
	bsr	host_hello
	bsr	fetch_paths
.d	bsr	remote_query
	bra	redraw_content

send_report:				; Send report (Info tab, key s): the Amiga side packs logs, prefs and
	tst.l	V_HOST(a5)		; machine info into SYS:Amitosh-Report.lha (host function 21) and
	beq.s	.x			; tells where it is in a requester on the Amiga side
	moveq	#21,d0
	bsr	host_call
	move.l	V_WIN(a5),-(sp)
	pea	s_trep(pc)
	dc.w	_SetWTitle
.x	rts

ping_host:				; a line in the Amiga log: shows that the channel works
	bsr	tmp_start
	lea	s_ping(pc),a0
	bsr	cat_str
	bsr	get_ticks
	moveq	#0,d1
	bsr	cat_num
	bsr	log_tmp
	bsr	host_hello
	bra	redraw_content

idle_tick:
	cmp.w	#2,V_VIEW(a5)
	beq	mnt_idle
	bra	agent_idle

poll_host:				; commands from the Amiga: QUIT (leave the emulator), EXIT, RUNBENCH, INFO, AGENT
	tst.l	V_HOST(a5)
	beq	.x
	lea	V_CMD(a5),a0
	move.l	#255,d1
	moveq	#4,d0
	bsr	host_call
	move.l	d0,d7
	addq.l	#1,V_NPOLL(a5)
	move.w	#1,V_POLLOK(a5)
	cmp.l	#-1,d7
	bne.s	.ok
	clr.w	V_POLLOK(a5)
.ok	tst.l	d7
	ble	.x
	addq.l	#1,V_NCMD(a5)
	lea	V_LASTC(a5),a2		; keep the command for the Agent tab
	clr.b	(a2)
	lea	V_CMD(a5),a0
	moveq	#47,d1
	bsr	cat_chead
	bsr	tmp_start
	lea	s_cmdin(pc),a0
	bsr	cat_str
	lea	V_CMD(a5),a0
	moveq	#60,d1
	bsr	cat_chead
	bsr	ring_add
	lea	c_quit(pc),a1
	bsr	cmd_is
	bne.s	.1
	moveq	#5,d0
	bsr	host_call
	bra	do_exit
.1	lea	c_exit(pc),a1
	bsr	cmd_is
	beq	do_exit
	lea	c_bench(pc),a1
	bsr	cmd_is
	beq	bench_start
	lea	c_info(pc),a1
	bsr	cmd_is
	bne.s	.2
	moveq	#0,d0
	bra	select_tab
.2	lea	c_agent(pc),a1
	bsr	cmd_is
	bne	.x
	moveq	#3,d0
	bra	select_tab
.x	rts

cmd_is:					; a1 = C string; Z set when V_CMD equals it
	lea	V_CMD(a5),a0
.l	move.b	(a1)+,d0
	beq.s	.e
	cmp.b	(a0)+,d0
	beq.s	.l
	moveq	#1,d0
	rts
.e	tst.b	(a0)
	rts


; ================= tab 2: mount images (host functions 6..11) =================
; Browse the Amiga (volumes, folders, files) and mount / eject disk images while the Mac runs.
; Never touches the host unless V_HOST is set (marker 'AMIT' and hello answered).
; The heap block V_MNT (MBLK bytes) holds:
M_DIR		equ 0		; 256  current Amiga directory, C string ("" = the volume list)
M_SEL		equ 256		; 256  selected image file (full path), C string, "" = none
M_ERR		equ 512		; 128  status line text, C string
M_REC		equ 640		; 9*36 directory records of the page (400 reserved)
M_MED		equ 1040	; 4*168 media records (680 reserved)
M_PATH		equ 1720	; 256  scratch: path of the clicked entry
MBLK		equ 2048

MNT_FILE	equ 2
MNT_DIR		equ 1
MNT_VOL		equ 3
MNT_CD		equ 2
MNT_HD		equ 3

ROWS		equ 8		; directory rows (12 high)
ROWH		equ 12
LIST_T		equ 46		; top of row 0
MED_T		equ 180		; top of media row 0 (rows are 14 high), 4 rows
MEDH		equ 14
ST_V		equ 250		; status line baseline

mnt_init:				; allocate the mount block and read the volume list (first visit)
	movem.l	d2-d3/a2-a3,-(sp)
	tst.l	V_HOST(a5)
	beq.s	.x
	tst.l	V_MNT(a5)
	bne.s	.x
	move.l	#MBLK,d0
	dc.w	_NewPtrClear
	tst.w	d0
	bne.s	.x
	move.l	a0,V_MNT(a5)
	move.l	a0,a3
	bsr	mnt_help
	bsr	mnt_load
	bsr	mnt_media_load
.x	movem.l	(sp)+,d2-d3/a2-a3
	rts

mnt_help:				; a3 = mount block: the status line says what to do next
	lea	s_mhelpv(pc),a0		; the volume list: the drives are on the Mac already
	tst.b	M_DIR(a3)
	beq.s	.v
	lea	s_mhelp(pc),a0		; in a folder: pick an image
.v	bra	status_from_pascal

mnt_pagesize:				; a3 = mount block -> d1 = list rows per page
	moveq	#ROWS,d1
	tst.b	M_DIR(a3)
	beq.s	.x
	subq.w	#1,d1
.x	rts

status_from_pascal:			; a0 = pascal string -> status text (M_ERR)
	move.l	V_MNT(a5),d0
	beq.s	.x
	move.l	d0,a1
	lea	M_ERR(a1),a1
	moveq	#0,d0
	move.b	(a0)+,d0
	cmp.w	#120,d0
	bls.s	.o
	moveq	#120,d0
.o	tst.w	d0
	beq.s	.z
	subq.w	#1,d0
.c	move.b	(a0)+,(a1)+
	dbra	d0,.c
.z	clr.b	(a1)
.x	rts

status_ring:				; the status text -> the ring of the Agent tab
	movem.l	d0-d1/a0/a2-a3,-(sp)
	move.l	V_MNT(a5),d0
	beq.s	.x
	move.l	d0,a3
	bsr	tmp_start
	lea	s_mring(pc),a0
	bsr	cat_str
	lea	M_ERR(a3),a0
	moveq	#70,d1
	bsr	cat_chead
	bsr	ring_add
.x	movem.l	(sp)+,d0-d1/a0/a2-a3
	rts

mnt_status_draw:			; erase and draw the status line
	movem.l	d3/a2-a3,-(sp)
	move.l	V_MNT(a5),a3
	move.w	#(ST_V-11),d0
	moveq	#6,d1
	move.w	#(ST_V+5),d2
	move.w	V_WW(a5),d3
	sub.w	#6,d3
	bsr	erase_r
	bsr	font_ui
	bsr	tmp_start
	lea	M_ERR(a3),a0
	move.w	V_WW(a5),d1
	sub.w	#20,d1
	divu.w	#5,d1
	and.l	#$FFFF,d1
	bsr	cat_chead
	moveq	#10,d0
	move.w	#ST_V,d1
	bsr	draw_tmp
	movem.l	(sp)+,d3/a2-a3
	rts

; ---- talking to the host ----
mnt_fetch_err:				; the last host error text -> status line
	move.l	V_MNT(a5),d0
	beq.s	.x
	move.l	d0,a0
	lea	M_ERR(a0),a0
	moveq	#120,d1
	moveq	#10,d0
	bsr	host_call
	bsr	status_ring
.x	rts

mnt_load:				; read the page of directory records for M_DIR / V_MTOP
	movem.l	d2-d3/a3,-(sp)
	move.l	V_MNT(a5),a3
	clr.w	V_MSEL(a5)
	moveq	#ROWS,d3
	tst.b	M_DIR(a3)
	beq.s	.nu
	subq.w	#1,d3
.nu	mulu.w	#36,d3
	lea	M_DIR(a3),a0
	lea	M_REC(a3),a1
	move.l	d3,d1
	moveq	#0,d2
	move.w	V_MTOP(a5),d2
	moveq	#6,d0
	bsr	host_call
	tst.l	d0
	bmi.s	.err
	move.w	d0,V_MCNT(a5)
	move.w	d1,V_MTOT(a5)
	bra.s	.x
.err	clr.w	V_MCNT(a5)
	clr.w	V_MTOT(a5)
	bsr	mnt_fetch_err
.x	movem.l	(sp)+,d2-d3/a3
	rts

mnt_media_load:				; list of mounted media; d0 = 1 when it changed since the last call
	movem.l	d2-d3/a3,-(sp)
	move.l	V_MNT(a5),a3
	lea	M_MED(a3),a0
	move.l	#(4*168),d1
	moveq	#9,d0
	bsr	host_call
	tst.l	d0
	bpl.s	.ok
	moveq	#0,d0
	moveq	#0,d1
.ok	move.w	d0,V_MMED(a5)
	move.w	d1,V_MMTOT(a5)
	; checksum of what was returned (and of the count)
	mulu.w	#168,d0
	moveq	#0,d2
	move.w	V_MMED(a5),d2
	lea	M_MED(a3),a0
	tst.w	d0
	beq.s	.cs
	subq.w	#1,d0
.sl	moveq	#0,d3
	move.b	(a0)+,d3
	add.l	d3,d2
	rol.l	#3,d2
	dbra	d0,.sl
.cs	moveq	#0,d0
	cmp.l	V_MSUM(a5),d2
	beq.s	.same
	moveq	#1,d0
.same	move.l	d2,V_MSUM(a5)
	move.w	V_MSELM(a5),d1
	cmp.w	V_MMED(a5),d1
	bls.s	.x
	clr.w	V_MSELM(a5)
.x	movem.l	(sp)+,d2-d3/a3
	rts

; ---- drawing ----
tab_mount:
	movem.l	d3-d7/a2-a4,-(sp)
	tst.l	V_HOST(a5)
	bne.s	.on
	lea	s_mhoff(pc),a0
	moveq	#10,d0
	moveq	#44,d1
	bsr	draw_pstr
	bra	.x
.on	move.l	V_MNT(a5),d0
	bne.s	.mem
	lea	s_mnomem(pc),a0
	moveq	#10,d0
	moveq	#44,d1
	bsr	draw_pstr
	bra	.x
.mem	move.l	d0,a3
	; title: the directory
	bsr	tmp_start
	lea	s_mtitle(pc),a0
	bsr	cat_str
	tst.b	M_DIR(a3)
	bne.s	.dir
	lea	s_mvols(pc),a0
	bsr	cat_str
	bra.s	.dt
.dir	lea	M_DIR(a3),a0
	moveq	#62,d1
	bsr	cat_cstr
.dt	moveq	#10,d0
	moveq	#38,d1
	bsr	draw_tmp
	; list frame and rows
	moveq	#(LIST_T-2),d0
	moveq	#6,d1
	move.w	#(LIST_T+ROWS*ROWH+2),d2
	move.w	V_WW(a5),d3
	sub.w	#7,d3
	bsr	frame_r
	bsr	font_mono
	moveq	#0,d5			; 1 when ".." is the first row
	tst.b	M_DIR(a3)
	beq.s	.nu
	moveq	#1,d5
.nu	moveq	#0,d7
.row	cmp.w	#ROWS,d7
	bcc	.rows_done
	move.w	d7,d6
	sub.w	d5,d6			; index in the page, -1 = the ".." row
	bsr	tmp_start
	tst.w	d6
	bpl.s	.rec
	lea	s_mup(pc),a0
	bsr	cat_str
	bra	.rowdraw
.rec	cmp.w	V_MCNT(a5),d6
	bcc	.next
	move.w	d6,d0
	mulu.w	#36,d0
	lea	M_REC(a3),a4
	adda.l	d0,a4
	move.b	(a4),d0
	and.b	#3,d0
	lea	s_mfile(pc),a0
	btst	#6,(a4)			; the host says: looks like a disk image
	beq.s	.t0
	lea	s_mimg(pc),a0
.t0	cmp.b	#MNT_DIR,d0
	bne.s	.t1
	lea	s_mdir(pc),a0
.t1	cmp.b	#MNT_VOL,d0
	bne.s	.t2
	lea	s_mvol(pc),a0
.t2	bsr	cat_str
	lea	5(a4),a0
	moveq	#30,d1
	bsr	cat_cstr
	moveq	#38,d1
	bsr	pad_to
	move.b	(a4),d0
	and.b	#3,d0
	cmp.b	#MNT_FILE,d0
	bne.s	.rowdraw
	moveq	#0,d0			; size, big endian at an odd address: byte by byte
	move.b	1(a4),d0
	lsl.l	#8,d0
	move.b	2(a4),d0
	lsl.l	#8,d0
	move.b	3(a4),d0
	lsl.l	#8,d0
	move.b	4(a4),d0
	add.l	#1023,d0
	lsr.l	#8,d0
	lsr.l	#2,d0
	moveq	#8,d1
	bsr	cat_num
	lea	s_kb(pc),a0
	bsr	cat_str
.rowdraw
	move.w	d7,d1
	mulu.w	#ROWH,d1
	add.w	#(LIST_T+9),d1
	moveq	#10,d0
	bsr	draw_tmp
	move.w	V_MSEL(a5),d0
	subq.w	#1,d0
	cmp.w	d7,d0
	bne.s	.next
	move.w	d7,d0
	mulu.w	#ROWH,d0
	add.w	#LIST_T,d0
	move.w	d0,d2
	add.w	#ROWH,d2
	moveq	#7,d1
	move.w	V_WW(a5),d3
	sub.w	#8,d3
	bsr	invert_r
.next	addq.w	#1,d7
	bra	.row
.rows_done
	bsr	font_ui
	; selected image
	bsr	tmp_start
	lea	s_msel(pc),a0
	bsr	cat_str
	tst.b	M_SEL(a3)
	bne.s	.hs
	lea	s_mnone(pc),a0
	bsr	cat_str
	bra.s	.sd
.hs	lea	M_SEL(a3),a0
	moveq	#66,d1
	bsr	cat_cstr
.sd	moveq	#10,d0
	move.w	#(LIST_T+ROWS*ROWH+16),d1
	bsr	draw_tmp
	; page info "a-b of n" beside the Prev / Next buttons
	bsr	tmp_start
	move.w	V_MTOT(a5),d0
	beq.s	.empty
	moveq	#0,d0
	move.w	V_MTOP(a5),d0
	addq.l	#1,d0
	moveq	#0,d1
	bsr	cat_num
	moveq	#'-',d0
	bsr	cat_ch
	moveq	#0,d0
	move.w	V_MTOP(a5),d0
	moveq	#0,d1
	move.w	V_MCNT(a5),d1
	add.l	d1,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_mof(pc),a0
	bsr	cat_str
	moveq	#0,d0
	move.w	V_MTOT(a5),d0
	moveq	#0,d1
	bsr	cat_num
	bra.s	.pi
.empty	lea	s_mempty(pc),a0
	bsr	cat_str
.pi	move.w	#292,d0
	move.w	V_WH(a5),d1
	sub.w	#16,d1
	bsr	draw_tmp
	; mounted media
	lea	s_mmed(pc),a0
	moveq	#10,d0
	move.w	#(MED_T-6),d1
	bsr	draw_pstr
	bsr	font_mono
	tst.w	V_MMED(a5)
	bne.s	.mrows
	lea	s_mnone(pc),a0
	moveq	#12,d0
	move.w	#(MED_T+11),d1
	bsr	draw_pstr
	bra	.status
.mrows	moveq	#0,d7
.mr	cmp.w	V_MMED(a5),d7
	bcc	.status
	move.w	d7,d0
	mulu.w	#168,d0
	lea	M_MED(a3),a4
	adda.l	d0,a4
	bsr	tmp_start
	moveq	#0,d0
	move.b	(a4),d0
	moveq	#0,d1
	bsr	cat_num
	moveq	#' ',d0
	bsr	cat_ch
	lea	s_kfloppy(pc),a0
	move.b	1(a4),d0
	cmp.b	#MNT_CD,d0
	bne.s	.k1
	lea	s_kcd(pc),a0
.k1	cmp.b	#MNT_HD,d0
	bne.s	.k2
	lea	s_khd(pc),a0
.k2	bsr	cat_str
	lea	s_mro(pc),a0
	tst.b	2(a4)
	bne.s	.k3
	lea	s_mrw(pc),a0
.k3	bsr	cat_str
	cmp.b	#1,3(a4)		; state: 1 = the Mac shows a volume
	bne.s	.nov
	lea	136(a4),a0
	moveq	#31,d1
	bsr	cat_cstr
	bra.s	.pp
.nov	lea	s_mpend(pc),a0
	cmp.b	#2,3(a4)
	bne.s	.n2
	lea	s_mnovol(pc),a0
.n2	bsr	cat_str
.pp	moveq	#38,d1
	bsr	pad_to
	moveq	#' ',d0
	bsr	cat_ch
	lea	8(a4),a0
	moveq	#20,d1
	bsr	cat_cstr
	move.w	d7,d1
	mulu.w	#MEDH,d1
	add.w	#(MED_T+11),d1
	moveq	#12,d0
	bsr	draw_tmp
	; the Eject button of the row
	move.w	d7,d0
	mulu.w	#MEDH,d0
	add.w	#(MED_T+1),d0
	move.w	d0,d2
	add.w	#12,d2
	move.w	V_WW(a5),d3
	sub.w	#10,d3
	move.w	d3,d1
	sub.w	#58,d1
	bsr	frame_rr
	bsr	font_ui
	lea	s_beject(pc),a0
	move.w	V_WW(a5),d3
	sub.w	#10,d3
	move.w	d3,d0
	sub.w	#58,d0
	move.w	d7,d1
	mulu.w	#MEDH,d1
	add.w	#(MED_T+11),d1
	bsr	draw_ctr
	bsr	font_mono
	; selected row
	move.w	V_MSELM(a5),d0
	subq.w	#1,d0
	cmp.w	d7,d0
	bne.s	.mn
	move.w	d7,d0
	mulu.w	#MEDH,d0
	add.w	#MED_T,d0
	move.w	d0,d2
	add.w	#MEDH,d2
	moveq	#6,d1
	move.w	V_WW(a5),d3
	sub.w	#72,d3
	bsr	invert_r
.mn	addq.w	#1,d7
	bra	.mr
.status	bsr	mnt_status_draw
.x	movem.l	(sp)+,d3-d7/a2-a4
	rts

; ---- mouse ----
mnt_click_body:				; a click in the page of the Mount tab (d5 = v, d6 = h; buttons are handled already)
	tst.l	V_HOST(a5)
	beq	.x
	tst.l	V_MNT(a5)
	beq	.x
	move.w	d5,d3
	move.w	d6,d4
	cmp.w	#LIST_T,d3
	blt.s	.nolist
	cmp.w	#(LIST_T+ROWS*ROWH),d3
	bge.s	.nolist
	sub.w	#LIST_T,d3
	and.l	#$FFFF,d3
	divu.w	#ROWH,d3
	and.l	#$FFFF,d3
	bra	mnt_list_click		; d3.w = row
.nolist	cmp.w	#MED_T,d3
	blt.s	.x
	cmp.w	#(MED_T+4*MEDH),d3
	bge.s	.x
	sub.w	#MED_T,d3
	and.l	#$FFFF,d3
	divu.w	#MEDH,d3
	and.l	#$FFFF,d3		; media row
	cmp.w	V_MMED(a5),d3
	bcc.s	.x
	move.w	V_WW(a5),d0
	sub.w	#68,d0
	cmp.w	d0,d4
	bge.s	.eject			; the Eject button of that row
	addq.w	#1,d3
	move.w	d3,V_MSELM(a5)
	bra	redraw_content
.eject	move.w	d3,d0
	mulu.w	#MEDH,d0
	add.w	#(MED_T+1),d0
	move.w	d0,V_TR(a5)
	add.w	#12,d0
	move.w	d0,V_TR+4(a5)
	move.w	V_WW(a5),d0
	sub.w	#10,d0
	move.w	d0,V_TR+6(a5)
	sub.w	#58,d0
	move.w	d0,V_TR+2(a5)
	bsr	track_rect
	tst.w	d0
	beq.s	.x
	bra	mnt_eject_row
.x	rts

mnt_list_click:				; d3.w = row of the list
	movem.l	d2-d6/a3-a4,-(sp)
	move.l	V_MNT(a5),a3
	; the click that completes a double-click which opened this list lands on
	; a row of the new list: ignore it (V_MCLKR = -1 after a list change)
	cmp.w	#-1,V_MCLKR(a5)
	bne.s	.live
	clr.w	V_MCLKR(a5)
	move.l	V_EV+6(a5),d1		; EventRecord.when
	sub.l	V_MCLKT(a5),d1
	cmp.l	$2F0.w,d1		; DoubleTime (ticks)
	bls	.x
.live
	moveq	#0,d4
	tst.b	M_DIR(a3)
	beq.s	.nu
	moveq	#1,d4
.nu	move.w	d3,d5
	sub.w	d4,d5			; index in the page, -1 = ".."
	bpl.s	.rec
	lea	M_DIR(a3),a0
	lea	M_PATH(a3),a1
	move.l	#256,d1
	moveq	#-1,d2
	moveq	#11,d0
	bsr	host_call
	tst.l	d0
	bmi	.err
	bra	.enter
.rec	cmp.w	V_MCNT(a5),d5
	bcc	.x
	moveq	#0,d2
	move.w	V_MTOP(a5),d2
	moveq	#0,d0
	move.w	d5,d0
	add.l	d0,d2
	lea	M_DIR(a3),a0
	lea	M_PATH(a3),a1
	move.l	#256,d1
	moveq	#11,d0
	bsr	host_call
	tst.l	d0
	bmi	.err
	mulu.w	#36,d5
	lea	M_REC(a3),a4
	adda.l	d5,a4
	move.b	(a4),d0
	and.b	#3,d0
	cmp.b	#MNT_FILE,d0
	bne.s	.enter
	lea	M_PATH(a3),a0		; an image file: select it
	lea	M_SEL(a3),a1
	bsr	copy_cstr
	addq.w	#1,d3
	move.w	d3,V_MSEL(a5)
	lea	s_mselok(pc),a0
	btst	#6,(a4)
	bne.s	.img
	lea	s_mselno(pc),a0		; not an image by name or size: say so, Mount still tries
.img	bsr	status_from_pascal
	; a second click on the same row within the double-click time: Mount
	move.l	V_EV+6(a5),d0		; EventRecord.when
	cmp.w	V_MCLKR(a5),d3
	bne.s	.first
	move.l	d0,d1
	sub.l	V_MCLKT(a5),d1
	cmp.l	$2F0.w,d1		; DoubleTime (ticks)
	bhi.s	.first
	clr.w	V_MCLKR(a5)
	moveq	#0,d0			; button 0: Mount (read-only)
	bsr	mnt_button
	bra.s	.x
.first	move.l	d0,V_MCLKT(a5)
	move.w	d3,V_MCLKR(a5)
	bra.s	.draw
.enter	lea	M_PATH(a3),a0		; a folder or volume (or the parent): go there
	lea	M_DIR(a3),a1
	bsr	copy_cstr
	clr.b	M_SEL(a3)
	clr.w	V_MTOP(a5)
	move.l	V_EV+6(a5),V_MCLKT(a5)	; a second click in the double-click time is ignored
	move.w	#-1,V_MCLKR(a5)
	bsr	mnt_help
	bsr	mnt_load
	bra.s	.draw
.err	bsr	mnt_fetch_err
.draw	bsr	redraw_content
.x	movem.l	(sp)+,d2-d6/a3-a4
	rts

mnt_button:				; d0 = button: 0 Mount, 1 Mount R/W, 2 Eject, 3 Prev, 4 Next, 5 Refresh
	movem.l	d2-d6/a3,-(sp)
	move.l	V_MNT(a5),a3
	cmp.w	#2,d0
	beq	.eject
	cmp.w	#3,d0
	beq	.prev
	cmp.w	#4,d0
	beq	.next
	cmp.w	#5,d0
	beq	.refresh
	; Mount (flags 1: read-only) / Mount R/W (flags 2: write)
	moveq	#1,d6
	tst.w	d0
	beq.s	.go
	moveq	#2,d6
.go	tst.b	M_SEL(a3)
	bne.s	.have
	lea	s_mnosel(pc),a0
	bsr	status_from_pascal
	bra	.draw
.have	lea	M_SEL(a3),a0
	moveq	#0,d1			; kind: auto
	move.l	d6,d2
	moveq	#7,d0
	bsr	host_call
	tst.l	d0
	bmi.s	.err
	move.l	d0,d3
	bsr	tmp_start
	lea	s_mok(pc),a0
	bsr	cat_str
	move.l	d3,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_mok2(pc),a0
	bsr	cat_str
	lea	V_TMP(a5),a0
	bsr	status_from_pascal
	bsr	status_ring
	bsr	mnt_media_load
	bra.s	.draw
.err	bsr	mnt_fetch_err
	bsr	mnt_media_load
	bra.s	.draw
.prev	moveq	#ROWS,d1
	tst.b	M_DIR(a3)
	beq.s	.p1
	subq.w	#1,d1
.p1	move.w	V_MTOP(a5),d0
	sub.w	d1,d0
	bpl.s	.p2
	moveq	#0,d0
.p2	move.w	d0,V_MTOP(a5)
	bsr	mnt_load
	bra.s	.draw
.next	moveq	#ROWS,d1
	tst.b	M_DIR(a3)
	beq.s	.n1
	subq.w	#1,d1
.n1	move.w	V_MTOP(a5),d0
	add.w	d1,d0
	cmp.w	V_MTOT(a5),d0
	bcc.s	.draw
	move.w	d0,V_MTOP(a5)
	bsr	mnt_load
	bra.s	.draw
.refresh
	bsr	mnt_load
	bsr	mnt_media_load
	bsr	mnt_help
	bra.s	.draw
.eject	move.w	V_MSELM(a5),d3
	beq.s	.nosel
	subq.w	#1,d3
	bsr	mnt_eject_row_d3
	bra.s	.x
.nosel	lea	s_mnosele(pc),a0
	bsr	status_from_pascal
.draw	bsr	redraw_content
.x	movem.l	(sp)+,d2-d6/a3
	rts

mnt_eject_row:				; d3.w = row of the media list (a click on its Eject box)
mnt_eject_row_d3:
	movem.l	d2-d3/a3,-(sp)
	move.l	V_MNT(a5),a3
	move.w	d3,d0
	mulu.w	#168,d0
	lea	M_MED(a3),a0
	adda.l	d0,a0
	moveq	#0,d1
	move.b	(a0),d1			; handle
	moveq	#0,d2
	btst	#3,V_EV+14(a5)		; Option key (modifiers bit 11): force
	beq.s	.nf
	moveq	#4,d2
.nf	moveq	#8,d0
	bsr	host_call
	tst.l	d0
	bmi.s	.err
	lea	s_mejok(pc),a0
	bsr	status_from_pascal
	bsr	status_ring
	bra.s	.re
.err	bsr	mnt_fetch_err
.re	bsr	mnt_media_load
	bsr	redraw_content
	movem.l	(sp)+,d2-d3/a3
	rts

mnt_idle:				; every 1.5 s: see what the Mac did with the media (volume appeared, guest ejected)
	cmp.w	#2,V_VIEW(a5)
	bne.s	.x
	tst.l	V_HOST(a5)
	beq.s	.x
	tst.l	V_MNT(a5)
	beq.s	.x
	bsr	get_ticks
	move.l	d0,d1
	sub.l	V_MLAST(a5),d1
	cmp.l	#90,d1
	bcs.s	.x
	move.l	d0,V_MLAST(a5)
	bsr	mnt_media_load
	tst.l	d0
	beq.s	.x
	bra	redraw_content
.x	rts

mnt_diskevent:				; disk-inserted event whose high word is an error: the Mac could not mount it
	move.l	V_EV+2(a5),d3
	swap	d3
	tst.w	d3
	beq.s	.x
	swap	d3
	bsr	tmp_start
	lea	s_mdiske(pc),a0
	bsr	cat_str
	moveq	#0,d0
	move.w	d3,d0
	moveq	#0,d1
	bsr	cat_num
	lea	s_mdiske2(pc),a0
	bsr	cat_str
	swap	d3
	move.w	d3,d0
	bsr	cat_signed
	bsr	log_tmp
	lea	V_TMP(a5),a0
	bsr	status_from_pascal
	cmp.w	#2,V_VIEW(a5)
	bne.s	.x
	tst.l	V_MNT(a5)
	beq.s	.x
	bra	mnt_status_draw
.x	rts

; ================= data =================
t_title:	PS	<'Amitosh Control'>
s_bench:	PS	<'BENCH '>
s_reps:		PS	<' reps='>
s_ticks:	PS	<' ticks='>
s_us:		PS	<' us='>
s_size:		PS	<' size='>
s_skip:		PS	<' skipped reason='>
s_run:		PS	<'BENCH run='>
s_info:		PS	<'BENCH info bufsz='>
s_host:		PS	<' host='>
s_fpu:		PS	<' fpu='>
s_runs:		PS	<' runs='>
s_hinfo:	PS	<'BENCH hostinfo ver='>
s_hcpu:		PS	<' cpu='>
s_hfast:	PS	<' fastkb='>
s_hchip:	PS	<' chipkb='>
s_hcnt:		PS	<'BENCH hostcounters frames='>
s_idle:		PS	<' idle='>
s_irqs:		PS	<' irqs='>
s_done:		PS	<'BENCH done'>
s_fileerr:	PS	<'BENCH fileerr '>
s_err:		PS	<' err='>
s_fcreate:	PS	<'create'>
s_fopen:	PS	<'open'>
s_sample:	PS	<'Amitosh Control text drawing'>
r_nofpu:	PS	<'nofpu'>
r_nomem:	PS	<'nomem'>
r_nofile:	PS	<'nofile'>
r_ioerr:	PS	<'ioerror'>
n_alu:		PS	<'alu'>
n_fpu:		PS	<'fpu'>
n_memcpy:	PS	<'memcpy'>
n_memset:	PS	<'memset'>
n_read:		PS	<'read'>
n_rect:		PS	<'rect'>
n_copybits:	PS	<'copybits'>
n_scroll:	PS	<'scroll'>
n_text:		PS	<'text'>
n_fwrite:	PS	<'fwrite'>
n_fread:	PS	<'fread'>
f_name:		PS	<'Amitosh Control Temp'>
f_marker:	PS	<'Amitosh Host Agent'>
r_name:		PS	<'Amitosh Control Results.txt'>
; tabs and common
s_tab0:		PS	<'Info'>
s_tab1:		PS	<'Benchmark'>
s_tab2:		PS	<'Mount'>
s_tab3:		PS	<'Agent'>
pat_dim:	dc.b	$AA,$55,$AA,$55,$AA,$55,$AA,$55
s_by:		PS	<' x '>
s_started:	PS	<'Amitosh Control started, host agent: '>
s_yes:		PS	<'yes'>
s_no:		PS	<'no'>
s_kb:		PS	<' KB'>
s_hint:		PS	<'Keys: i b m a = tabs, r = run / refresh, s = send report, q = quit'>
s_cmdin:	PS	<'CMD '>
s_ping:		PS	<'PING from Amitosh Control, tick '>
s_mring:	PS	<'MOUNT: '>
s_tick:		PS	<'TickCount (60 Hz)'>
s_hclock:	PS	<'host microsecond clock'>
; buttons
s_brun:		PS	<'Run benchmark'>
s_brefresh:	PS	<'Refresh'>
s_bping:	PS	<'Ping host'>
s_breport:	PS	<'Send report'>
s_trep:		PS	<'Report: being written to SYS:Amitosh-Report.lha (see the Amiga)'>
s_binstc:	PS	<'Install Control'>
s_bremc:	PS	<'Remove Control'>
s_binsta:	PS	<'Install Agent'>
s_brema:	PS	<'Remove Agent'>
s_bremon:	PS	<'Remote: On'>
s_bremoff:	PS	<'Remote: Off'>
s_bmount:	PS	<'Mount'>
s_bmrw:		PS	<'Mount R/W'>
s_beject:	PS	<'Eject'>
s_bprev:	PS	<'Prev'>
s_bnext:	PS	<'Next'>
; info tab
s_hmac:		PS	<'This Macintosh'>
s_hhost:	PS	<'Amitosh host agent (the Amiga side)'>
s_lcpu:		PS	<'Mac CPU'>
s_lfpu:		PS	<'Mac FPU'>
s_lsys:		PS	<'System version'>
s_lscr:		PS	<'Screen'>
s_lwin:		PS	<'Window'>
s_lfree:	PS	<'Free memory'>
s_lmax:		PS	<'Largest free block'>
s_lbuf:		PS	<'Benchmark buffers'>
s_none:		PS	<'none (not enough memory)'>
s_2x:		PS	<'2 x '>
s_lagent:	PS	<'Host agent'>
s_lmark:	PS	<'Marker file'>
s_lacpu:	PS	<'Amiga CPU'>
s_lamem:	PS	<'Amiga free memory'>
s_ltimer:	PS	<'Benchmark timer'>
s_ion:		PS	<'on, protocol v'>
s_hoff:		PS	<'off (not under Amitosh, or pref agent is off)'>
s_mfound:	PS	<'found: Amitosh Host Agent'>
s_mnot:		PS	<'not found next to this program'>
s_c680:		PS	<'680'>
s_amiga:	PS	<', Amiga 680'>
s_fast:		PS	<'Fast '>
s_chip:		PS	<' KB, Chip '>
cpu_tab:	dc.w	s_c0-cpu_tab,s_c1-cpu_tab,s_c2-cpu_tab,s_c3-cpu_tab,s_c4-cpu_tab,s_c5-cpu_tab,s_c6-cpu_tab
s_c0:		PS	<'unknown'>
s_c1:		PS	<'68000'>
s_c2:		PS	<'68010'>
s_c3:		PS	<'68020'>
s_c4:		PS	<'68030'>
s_c5:		PS	<'68040'>
s_c6:		PS	<'68060'>
; agent tab
s_hchan:	PS	<'Host channel'>
s_lcmd:		PS	<'Command file'>
s_llog:		PS	<'Log file'>
s_lchan:	PS	<'Command channel'>
s_llast:	PS	<'Last command'>
s_cmdfile:	PS	<'RAM:Amitosh-Mac.cmd   (default of pref maccmd)'>
s_logfile:	PS	<'RAM:Amitosh-Mac.log   (default of pref maclog)'>
s_choff:	PS	<'off - no host agent, nothing is polled'>
s_chdead:	PS	<'NO ANSWER from the host to the command poll'>
s_chalive:	PS	<'alive - polled every 0.5 s, '>
s_chalive2:	PS	<' command(s) for this app'>
s_nonecmd:	PS	<'(none yet)'>
s_hring:	PS	<'Last 10 lines this program logged (the host log tail is not available)'>
s_htail1:	PS	<'Amiga log, last '>
s_htail2:	PS	<' lines, newest last ('>
s_htail3:	PS	<' bytes written)'>
; benchmark tab
s_htest:	PS	<'Test'>
s_hbar:		PS	<'average, same unit'>
s_hrun1:	PS	<'Run 1'>
s_hrun2:	PS	<'Run 2'>
s_hrun3:	PS	<'Run 3'>
s_havg:		PS	<'Average'>
s_mark:		PS	<'>'>
s_skipd:	PS	<'skipped: '>
s_pct:		PS	<' %'>
s_fin:		PS	<'Finished: 3 runs in '>
s_fin2:		PS	<' s. Timer: '>
s_fin3:		PS	<'. Results: Amitosh Control Results.txt'>
s_bnever:	PS	<'Not run yet. Click Run benchmark (or send RUNBENCH): 3 runs of 11 tests.'>
s_running:	PS	<'Running: run '>
s_of3:		PS	<' of 3 - '>
s_el1:		PS	<'   ('>
s_el2:		PS	<' s elapsed)'>
s_gap:		PS	<'   '>
s_note:		PS	<'Bars compare tests of the same unit. Run 1 includes warm-up.'>
punit:		dc.b	1,1,0,0,0,2,2,2,1,0,0		; 0 MB/s, 1 kops/s, 2 Mpix/s
		even
unit_tab:	dc.w	s_u0-unit_tab,s_u1-unit_tab,s_u2-unit_tab
s_u0:		PS	<'MB/s'>
s_u1:		PS	<'kops/s'>
s_u2:		PS	<'Mpix/s'>
; mount tab
s_mhoff:	PS	<'Mount images: host agent off (not under Amitosh, or pref agent is off)'>
s_mnomem:	PS	<'Mount images: not enough memory'>
s_mtitle:	PS	<'Amiga: '>
s_mvols:	PS	<'(volumes)'>
s_mup:		PS	<'[..] parent'>
s_mfile:	PS	<'    '>
s_mimg:		PS	<'[I] '>
s_mdir:		PS	<'[D] '>
s_mvol:		PS	<'[V] '>
s_mof:		PS	<' of '>
s_mempty:	PS	<'(empty)'>
s_msel:		PS	<'Selected: '>
s_mnone:	PS	<'(none)'>
s_mmed:		PS	<'Mounted media (Option-click Eject forces):'>
s_kfloppy:	PS	<'floppy '>
s_kcd:		PS	<'cd '>
s_khd:		PS	<'hd '>
s_mro:		PS	<'ro '>
s_mrw:		PS	<'rw '>
s_mpend:	PS	<'(waiting for the Mac)'>
s_mnovol:	PS	<'(no volume appeared)'>
s_mhelp:	PS	<'Select a disk image ([I]: .iso .img .hfv .dsk ...) and click Mount, or double-click it.'>
s_mhelpv:	PS	<'Amiga drives are folders in the Mac volume Amiga. To mount an image: open a drive here.'>
s_mselok:	PS	<'Selected. Mount or Return = read-only; Mount R/W = writable (floppy, HD).'>
s_mselno:	PS	<'Selected, but not a known disk image type ([I]). Mount tries it anyway.'>
s_mnosel:	PS	<'Select a disk image ([I]) in the list first. A click opens a folder.'>
s_mnosele:	PS	<'Select a mounted item below first (or use its Eject button).'>
s_mok:		PS	<'Mounted, handle '>
s_mok2:		PS	<' - the Mac mounts it within a second.'>
s_mejok:	PS	<'Ejected.'>
s_mdiske:	PS	<'MACERR diskEvent: the Mac could not mount drive '>
s_mdiske2:	PS	<' error '>
c_quit:		dc.b	'QUIT',0
c_exit:		dc.b	'EXIT',0
c_bench:	dc.b	'RUNBENCH',0
c_info:		dc.b	'INFO',0
c_agent:	dc.b	'AGENT',0
	even

; button tables: see BTN
btntabs:	dc.w	bt_info-btntabs,bt_bench-btntabs,bt_mount-btntabs,bt_agent-btntabs
bt_info:	BTN	-34,10,-12,90,s_brefresh,7,0
		BTN	-34,98,-12,218,s_binstc,9,0
		BTN	-34,226,-12,346,s_bremc,10,0
		BTN	-34,354,-12,454,s_breport,14,0
		dc.w	0
bt_bench:	BTN	-34,12,-12,142,s_brun,0,1
		dc.w	0
bt_mount:	BTN	-34,10,-12,70,s_bmount,1,1
		BTN	-34,78,-12,158,s_bmrw,2,0
		BTN	-34,166,-12,216,s_beject,3,0
		BTN	-34,224,-12,284,s_brefresh,6,0
		BTN	-34,350,-12,396,s_bprev,4,0
		BTN	-34,402,-12,448,s_bnext,5,0
		dc.w	0
bt_agent:	BTN	-34,10,-12,80,s_brefresh,7,0
		BTN	-34,86,-12,156,s_bping,8,0
		BTN	-34,166,-12,270,s_bremoff,11,0
		BTN	-34,282,-12,382,s_binsta,12,0
		BTN	-34,388,-12,488,s_brema,13,0
		dc.w	0

; ================= the C part (mac/setup.c, built by build.py) =================
	even
setup_blob:
	incbin	"setup.bin"
