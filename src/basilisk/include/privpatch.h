/*
 *  privpatch.h - find and replace privileged instructions in Mac code
 *  (pref supervisor, docs/SUPERVISOR.md). Plain C, tested on the build host.
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  movec         4E7A/4E7B -> 737A/737B (illegal on every 680x0, emulated by
 *                us; the extension word stays)
 *  fsave -(sp), frestore (sp)+
 *                F327/F35F -> 7327/735F, faked as doprivviol does. For real,
 *                a 68060 pushes a 12 byte frame where the Mac expects 4. Only
 *                in the surroundings seen in the ROM and System: the words
 *                also occur in data (lpch 31), and patching those froze the
 *                guest. The d16(a5) forms have no real site to recognise.
 *  cinv ic/bc    -> cpush, when it follows a movec of CACR (the ROM's cache
 *                routines): an invalidate would lose the Amiga's dirty lines
 *
 *  With "quiet" the replacements are the F-line words of emulop_code.h.
 *
 *  The buffers are big endian 68k code.
 */

#ifndef PRIVPATCH_H
#define PRIVPATCH_H

#include "emulop_code.h"

static inline unsigned priv_word(const unsigned char *p)
{
	return (p[0] << 8) | p[1];
}

// Is this movec extension word one that exists (register in the top 4 bits)?
static inline int priv_movec_ext(unsigned ext)
{
	unsigned cr = ext & 0x0fff;
	return cr <= 0x008 || (cr >= 0x800 && cr <= 0x808);
}

// Does this opcode take a 16 bit displacement? The word after it is then not
// an instruction: "bra.w *+$4E7C" is 6000 4E7A (Mac OS 7.5.5, scod -16463).
static inline int priv_takes_disp(unsigned op)
{
	return (op & 0xf0ff) == 0x6000			// bra.w, bsr.w, bcc.w
		|| (op & 0xf0f8) == 0x50c8			// dbcc
		|| op == 0x4eba || op == 0x4efa		// jsr/jmp d16(pc)
		|| (op & 0xfff8) == 0x4ea8 || (op & 0xfff8) == 0x4ee8;	// jsr/jmp d16(an)
}

// Is the F327 / F35F at p[i] code?
static inline int priv_fpu_idiom(const unsigned char *p, unsigned long size, unsigned long i)
{
	unsigned op = priv_word(p + i);
	unsigned next = i + 4 <= size ? priv_word(p + i + 2) : 0;
	if (op == 0xf327)		// followed by a look at the frame, or by saving registers
		return next == 0x4a17 || next == 0x3017 || next == 0x1017 || next == 0x0c57 || next == 0x48ee
			|| next == 0x08af || next == 0x4a2e || next == 0x4a2f || next == 0xf200;
	if (op == 0xf35f)
		return next == 0x4e75 || next == 0x4e73 || next == 0x4e5e || next == 0x4e5a || next == 0xf280
			|| next == 0xf229 || next == 0xf327 || next == 0x7e00 || next == 0x7a01;
	return 0;
}

static inline void priv_put(unsigned char *p, unsigned short op, int quiet)
{
	op = emulop_encode(op, quiet);
	p[0] = op >> 8;
	p[1] = op & 0xff;
}

// Returns the number of instructions changed
static inline int priv_patch(unsigned char *p, unsigned long size, int *cinv_count, int quiet)
{
	int n = 0;
	unsigned long last_cacr = 0;
	int have_cacr = 0;
	for (unsigned long i = 0; i + 4 <= size; i += 2) {
		unsigned op = priv_word(p + i);
		if (i >= 2 && priv_takes_disp(priv_word(p + i - 2)))
			continue;
		if ((op == 0x4e7a || op == 0x4e7b) && priv_movec_ext(priv_word(p + i + 2))) {
			if ((priv_word(p + i + 2) & 0x0fff) == 0x002) {
				last_cacr = i;
				have_cacr = 1;
			}
			priv_put(p + i, 0x7300 | (op & 0xff), quiet);
			n++;
			i += 2;		// the extension word is data
		} else if (priv_fpu_idiom(p, size, i)) {
			priv_put(p + i, 0x7300 | (op & 0xff), quiet);
			n++;
		} else if ((op == 0xf498 || op == 0xf4d8) && have_cacr && i - last_cacr <= 16) {
			p[i + 1] |= 0x20;
			if (cinv_count)
				(*cinv_count)++;
		}
	}
	return n;
}

#endif
