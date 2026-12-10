/*
 *  hwpriv_patch.h - _HWPriv selector 8 (EDisk protect) without an MMU
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  No system calls: used by rom_patches.cpp and by tests/hwpriv_test.c.
 *
 *  Special > Restart on Mac OS 8.0/8.1 ended in Sad Mac 0000000F/0000000A
 *  (F-line exception). On the restart the ROM's RAM disk driver (.EDisk, ROM
 *  $E7B08 on the Quadra 700/900 ROM) asks _HWPriv selector 8 to write-protect
 *  its memory. That code ($86EF0) checks only for 32-bit mode, then calls the
 *  MMU routine at $86D32, which uses movec dtt0 on a 68040 and pmove tt0
 *  otherwise. Amitosh tells the Mac there is no MMU (MMUType 0), so it took
 *  the pmove: an F-line exception on a 68040/060 (seen at ROM $86D3C).
 *  Without an MMU nothing can be protected: selector 8 now returns noErr at
 *  once.
 *
 *  _HWPriv ($A098) of the Mac II/Quadra ROMs starts with
 *      cmpi.w #10,d0 / bhi.s err / move.w (table,pc,d0.w*2),d0 / jmp (table,pc,d0.w)
 *  and the table holds 16-bit offsets from its own start.
 */
#ifndef HWPRIV_PATCH_H
#define HWPRIV_PATCH_H

#define HWPRIV_EDISK_PROTECT	8

static inline unsigned hwp_word(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }

/*
 *  ROM offset of the code for "selector" of the _HWPriv dispatcher at ROM
 *  offset "trap", or 0 if the dispatcher does not look as expected.
 */
static inline unsigned long hwpriv_selector_code(const unsigned char *rom, unsigned long size,
	unsigned long trap, unsigned selector)
{
	const unsigned char *p;
	unsigned max, ext1, ext2;
	unsigned long table, target;
	long off;
	if (trap == 0 || trap + 12 > size || (trap & 1))
		return 0;
	p = rom + trap;
	if (hwp_word(p) != 0x0c40 || (p[4] != 0x62) || hwp_word(p + 6) != 0x303b || hwp_word(p + 10) != 0x4efb)
		return 0;
	max = hwp_word(p + 2);
	if (selector > max)
		return 0;
	ext1 = hwp_word(p + 8);			/* brief extension word: d0.w*2, 8-bit displacement */
	ext2 = hwp_word(p + 12);		/* d0.w*1 */
	if ((ext1 & 0xff00) != 0x0200 || (ext2 & 0xff00) != 0x0000)
		return 0;
	off = (signed char)(ext1 & 0xff);
	table = trap + 8 + off;			/* pc of the extension word + displacement */
	if ((long)(trap + 12 + (signed char)(ext2 & 0xff)) != (long)table)
		return 0;				/* both must name the same table */
	if (table + 2 * (selector + 1) > size)
		return 0;
	off = (short)hwp_word(rom + table + 2 * selector);
	target = table + off;
	if (target + 6 > size || (target & 1))
		return 0;
	return target;
}

#endif
