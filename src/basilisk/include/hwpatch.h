/*
 *  hwpatch.h - pattern patches for loaded resources (host-testable)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */

#ifndef HWPATCH_H
#define HWPATCH_H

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

#endif
