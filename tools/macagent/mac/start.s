; start.s - loader in front of the linked C image (macbuild.py; vasm -Fbin, PIC).
; The image is relocated in place once, the caches are flushed, then C runs.
; Layout:  this stub | image | long count, long offsets[count]
; APP defined: the CODE 1 segment of an application. Otherwise a routine inside another
; program: d0 = first C argument, d1 = second, result in d0.

	ifd	APP
	dc.w	0,1			; segment header: first jump table entry, count
	nop				; the jump table says offset 4 (build.py code0): harmless
	nop				; whether that counts from the resource or behind the header
	endc
start:
	movem.l	d0-d2/a0-a2,-(sp)
	lea	image(pc),a1
	lea	done(pc),a2
	tst.w	(a2)
	bne.s	run
	move.l	relocofs(pc),d0
	lea	(a1,d0.l),a0
	move.l	(a0)+,d1		; number of relocations
	move.l	a1,d2
rel:	subq.l	#1,d1
	bmi.s	flush
	move.l	(a0)+,d0
	add.l	d2,(a1,d0.l)
	bra.s	rel
flush:	move.w	#1,(a2)
	move.l	a1,a0			; BlockMove of the image onto itself: Amitosh flushes
	move.l	relocofs(pc),d0		; the host caches in its BlockMove hook
	dc.w	$A02E
	moveq	#1,d0			; _HWPriv FlushInstructionCache
	dc.w	$A198
run:	movem.l	(sp)+,d0-d2/a0-a2
	ifd	APP
	bsr.w	image
	dc.w	$A9F4			; ExitToShell
	else
	move.l	d1,-(sp)
	move.l	d0,-(sp)
	bsr.w	image
	addq.l	#8,sp
	rts
	endc
done:	dc.w	0
relocofs:
	dc.l	0			; filled in by macbuild.py (offset of the table from image)
image:
