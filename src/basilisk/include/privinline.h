/*
 *  privinline.h - replace the Mac's "save SR, mask interrupts" idiom by a jsr
 *  to a native routine (pref privinline; asm_support.asm: _PrivPushMask7 ...).
 *  Plain C, tested on the build host (tests/privinline_test.c).
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *    40E7 007C 0700            move sr,-(sp); ori #$0700,sr      -> jsr mask7
 *    40E7 007C 0600            move sr,-(sp); ori #$0600,sr      -> jsr mask6
 *    40E7 007C 0600 027C FEFF  the same, then andi #$feff,sr     -> jsr set6; nop; nop
 *
 *  Six bytes become the six bytes of "jsr abs.l". Only at even offsets. The
 *  restore (move (sp)+,sr, two bytes) stays a trap.
 *
 *  The buffer is big endian 68k code. Returns the number of places changed.
 */

#ifndef PRIVINLINE_H
#define PRIVINLINE_H

static inline void privinline_jsr(unsigned char *p, unsigned long target)
{
	p[0] = 0x4e; p[1] = 0xb9;
	p[2] = target >> 24; p[3] = target >> 16; p[4] = target >> 8; p[5] = target;
}

static inline unsigned long privinline_patch(unsigned char *p, unsigned long size,
	unsigned long mask7, unsigned long mask6, unsigned long set6)
{
	unsigned long n = 0, i;
	if (size < 6)
		return 0;
	for (i = 0; i + 6 <= size; i += 2) {
		if (p[i] != 0x40 || p[i + 1] != 0xe7 || p[i + 2] != 0x00 || p[i + 3] != 0x7c || p[i + 5] != 0x00)
			continue;
		if (p[i + 4] == 0x07) {
			privinline_jsr(p + i, mask7);
		} else if (p[i + 4] == 0x06) {
			if (i + 10 <= size && p[i + 6] == 0x02 && p[i + 7] == 0x7c && p[i + 8] == 0xfe && p[i + 9] == 0xff) {
				privinline_jsr(p + i, set6);
				p[i + 6] = 0x4e; p[i + 7] = 0x71; p[i + 8] = 0x4e; p[i + 9] = 0x71;
				i += 4;
			} else
				privinline_jsr(p + i, mask6);
		} else
			continue;
		n++;
		i += 4;
	}
	return n;
}

#endif
