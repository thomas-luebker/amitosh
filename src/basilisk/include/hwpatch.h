/*
 *  hwpatch.h - pattern patches for loaded resources (host-testable)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */

#ifndef HWPATCH_H
#define HWPATCH_H

/*
 *  LocalTalk install fails (atlk 1 printer port, atlk 3 modem port). The
 *  atlk dispatches its selector through a jump table:
 *      cmpi.w #8,d0 ; bhi.w err ; lsl.w #1,d0 ; move.w (tab,pc,d0.w),d0
 *      jmp (tab,pc,d0.w) ; tab: dc.w err-tab, install-tab, err-tab, ...
 *  err: movem.l (sp)+,... ; move.w #-1,d0 ; rts.
 *  Pointing selector 1 (install) at err makes it answer "not available",
 *  as for a port in use, before it loads an ltlk. Amitosh has no SCC: with
 *  Mac OS 8.1's Setup Assistant (AppleTalk on the modem port) ltlk 2 ran, wrote
 *  $0F to Amiga address 4 through SCCWr and stopped at a privileged
 *  move (sp),sr. Returns 1 if patched, -1 if it already was (the resource is
 *  loaded again from memory), 0 if the code was not recognised.
 */
static inline int hwpatch_atlk_off(unsigned char *p, unsigned long size)
{
	unsigned long o;
	for (o = 0; o + 12 <= size; o += 2) {
		unsigned long t, e;
		if (p[o] != 0x4e || p[o + 1] != 0xfb || p[o + 2] != 0x00 || p[o + 3] != 0x02)
			continue;			/* jmp (2,pc,d0.w): the table follows */
		if (o < 8 || p[o - 4] != 0x30 || p[o - 3] != 0x3b || p[o - 6] != 0xe3 || p[o - 5] != 0x48)
			continue;			/* lsl.w #1,d0 ; move.w (tab,pc,d0.w),d0 */
		t = o + 4;
		e = t + ((p[t] << 8) | p[t + 1]);	/* selector 0: the error exit */
		if (e + 10 > size || p[e] != 0x4c || p[e + 1] != 0xdf || p[e + 4] != 0x30 || p[e + 5] != 0x3c
				|| p[e + 6] != 0xff || p[e + 7] != 0xff || p[e + 8] != 0x4e || p[e + 9] != 0x75)
			continue;
		if (p[t + 2] == p[t] && p[t + 3] == p[t + 1])
			return -1;			/* already */
		p[t + 2] = p[t];
		p[t + 3] = p[t + 1];
		return 1;
	}
	return 0;
}

/*
 *  The LocalTalk driver (ltlk) waits for an SCC interrupt to clear a flag:
 *      movem.l d1-d4/a0-a3,-(sp) ; bsr.s x ; movem.l (sp)+,d0-d3/a0-a3
 *      tst.b d16(a2) ; bne.s *-4 ; cmpi.w #$8001,(a1)
 *  Replace the bne.s with a nop. d16 differs between System versions ($063e
 *  in 7.5.5, $03a6 in 8.0/8.1) and is not matched; the code around it is.
 *  Returns the number of loops patched.
 */
static inline int hwpatch_ltlk_wait(unsigned char *p, unsigned long size)
{
	/* -1: any word, -2: any bsr.s */
	static const int want[10] = {0x48e7, 0x78f0, -2, 0x4cdf, 0x0f1e, 0x4a2a, -1, 0x66fa, 0x0c51, 0x8001};
	int n = 0;
	unsigned long o;
	for (o = 0; o + 20 <= size; o += 2) {
		int i;
		for (i = 0; i < 10; i++) {
			const int w = (p[o + 2 * i] << 8) | p[o + 2 * i + 1];
			if (want[i] == -2 ? (w & 0xff00) != 0x6100 : (want[i] >= 0 && w != want[i]))
				break;
		}
		if (i == 10) {
			p[o + 14] = 0x4e;
			p[o + 15] = 0x71;
			n++;
		}
	}
	return n;
}

/*
 *  Appearance Extension (INIT -20233, Mac OS 8): its standard dialog filter
 *  reads WindowRecord fields through a NIL window pointer, i.e. Mac low
 *  memory. spareFlag ($71) is then a byte of the level-4 autovector, the ROM
 *  address of a handler. With the ROM at $408xxxxx (a real Quadra) that byte
 *  is $80 and nothing happens; Amitosh's ROM sits wherever the Amiga put it
 *  ($44Axxxxx on FS-UAE), bit 5 is set, and Appearance draws the default
 *  button ring of the NIL window: SetPort(NIL), FrameRoundRect, a jump
 *  through the low-memory vectors, the Mac runs its vector table (error
 *  type 3 or 10, address error loops, once an Amiga alert: the PPP control
 *  panel). Two patches, both with the code around them matched.
 *
 *  1. The filter takes the window from the event or FrontWindow() and goes
 *  on when it equals the dialog passed in, also when both are NIL:
 *      move.l a2,-(sp) ; jsr abs.l ; movea.l a0,a3 ; cmpa.l a6,a3
 *      addq.w #4,sp ; beq.s go ; clr.b 48(sp) ; bra.w out      (go: ...)
 *  becomes "and the window is not NIL", in the same 16 bytes:
 *      addq.w #4,sp ; movea.l a0,a3 ; cmpa.l a6,a3 ; bne.s no
 *      move.l a3,d0 ; bne.s go ; no: bra.w out-4    (out-4 is the clr.b)
 *  d0 is free there (go: starts with moveq #0,d0). Returns 1 if patched.
 */
static inline int hwpatch_appr_nilfilter(unsigned char *p, unsigned long size)
{
	/* -1: any word */
	static const int want[12] = {0x2f0a, 0x4eb9, -1, -1, 0x2648, 0xb7ce, 0x584f, 0x6708, 0x422f, 0x0030, 0x6000, -1};
	unsigned long o;
	for (o = 0; o + 24 <= size; o += 2) {
		int i;
		for (i = 0; i < 12; i++) {
			const int w = (p[o + 2 * i] << 8) | p[o + 2 * i + 1];
			if (want[i] >= 0 && w != want[i])
				break;
		}
		if (i < 12)
			continue;
		{
			unsigned char *q = p + o + 8;		/* movea.l a0,a3 */
			const int disp = (short)((q[14] << 8) | q[15]);
			const long out = (long)(o + 8 + 14) + disp;	/* the bra.w target */
			if (disp < 4 || out < 4 || (unsigned long)out + 2 > size
					|| p[out - 4] != 0x42 || p[out - 3] != 0x2f || p[out - 2] != 0x00 || p[out - 1] != 0x30)
				continue;
			{
				static const unsigned char rep[12] = {0x58, 0x4f, 0x26, 0x48, 0xb7, 0xce, 0x66, 0x04, 0x20, 0x0b, 0x66, 0x04};
				const int nd = disp - 4;
				int k;
				for (k = 0; k < 12; k++)
					q[k] = rep[k];
				q[12] = 0x60;
				q[13] = 0x00;
				q[14] = (unsigned char)((nd >> 8) & 0xff);
				q[15] = (unsigned char)(nd & 0xff);
			}
			return 1;
		}
	}
	return 0;
}

/*
 *  2. For an activate event the window comes from the event and passes the
 *  check above; the handler then asks FrontWindow() for itself and reads its
 *  spareFlag without a NIL check; FrontWindow() is NIL while the PPP control
 *  panel opens. This is the call that crashed (seen on FS-UAE):
 *      subq.w #4,sp ; _FrontWindow ; movea.l (sp)+,a0 ; move.b 113(a0),d0
 *      moveq #32,d1 ; and.l d1,d0 ; beq.s next ; move.b #1,-(sp)
 *      subq.w #4,sp ; _FrontWindow ; movea.l (sp)+,a0 ; move.l a0,-(sp) ; jsr abs.l
 *      addq.w #6,sp
 *  next: the same with bit 3 ... beq.s done ... done: rts (Mac OS 8.0)
 *  or done: movem.l (sp)+,regs ; rts (Mac OS 8.1, whose handler saves registers)
 *  becomes, in the 26 bytes up to the second move.l a0,-(sp):
 *      subq.w #4,sp ; _FrontWindow ; move.l (sp)+,d0 ; beq.s done
 *      movea.l d0,a0 ; btst #5,113(a0) ; beq.s next ; move.b #1,-(sp) ; nop ; nop
 *  (one _FrontWindow less: a0 still holds the window). Returns 1 if patched.
 */
static inline int hwpatch_appr_frontwindow(unsigned char *p, unsigned long size)
{
	/* -1: any word, -3: beq.s with any displacement */
	static const int want[26] = {
		0x594f, 0xa924, 0x205f, 0x1028, 0x0071, 0x7220, 0xc081, 0x6714, 0x1f3c, 0x0001,
		0x594f, 0xa924, 0x205f, 0x2f08, 0x4eb9, -1, -1, 0x5c4f,
		0x594f, 0xa924, 0x205f, 0x1028, 0x0071, 0x7208, 0xc081, -3};
	unsigned long o;
	for (o = 0; o + 52 <= size; o += 2) {
		int i;
		for (i = 0; i < 26; i++) {
			const int w = (p[o + 2 * i] << 8) | p[o + 2 * i + 1];
			if (want[i] == -3 ? (w & 0xff00) != 0x6700 || (w & 0xff) == 0 || (w & 0x81) != 0
					: (want[i] >= 0 && w != want[i]))
				break;
		}
		if (i < 26)
			continue;
		{
			const unsigned long done = o + 52 + p[o + 51];	/* the second beq.s target */
			const unsigned long disp = done - (o + 8);	/* from the new beq.s */
			const int rts = done + 2 <= size && p[done] == 0x4e && p[done + 1] == 0x75;
			const int movem_rts = done + 6 <= size && p[done] == 0x4c && p[done + 1] == 0xdf
				&& p[done + 4] == 0x4e && p[done + 5] == 0x75;
			if (!(rts || movem_rts) || disp > 0x7e)
				continue;
			{
				static const unsigned char rep[26] = {
					0x59,0x4f, 0xa9,0x24, 0x20,0x1f, 0x67,0x00, 0x20,0x40, 0x08,0x28,0x00,0x05,0x00,0x71,
					0x67,0x12, 0x1f,0x3c,0x00,0x01, 0x4e,0x71, 0x4e,0x71};
				int k;
				for (k = 0; k < 26; k++)
					p[o + k] = rep[k];
				p[o + 7] = (unsigned char)disp;
			}
			return 1;
		}
	}
	return 0;
}

#endif
