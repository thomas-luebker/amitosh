/*
 *  clknomem.h - EmulOp CLKNOMEM: the Mac's clock chip / PRAM commands
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  No system calls: used by emul_op.cpp and by tests/clknomem_test.c.
 *
 *  The ROM talks to the clock chip through ClkNoMem (trap $A053, also
 *  JClkNoMem at $054C): d1.w = command (low byte first byte, high byte the
 *  second byte of an extended XPRAM command), d2.b = data in or out.
 *
 *    first byte  z0111aaa   extended (XPRAM) command, aaa = address bits 5-7
 *    second byte xaaaaa00   address bits 0-4; bit 7 is not part of it (the
 *                           ROM's _ReadXPRam/_WriteXPRam loop sets it on every
 *                           byte after the first, so $8438 = write XPRAM $01)
 *    z0aaaa01    classic command: seconds ($00-$07), PRAM $08-$0B and $10-$1F
 *    z = 1 read, 0 write
 *
 *  What the real routine does (Quadra 700/900 ROM at $841BA): it saves and
 *  restores d1/d3/d4, never touches d0, and on a read shifts the byte into the
 *  LOW BYTE of d2 (roxl.b), so the upper 24 bits of d2 survive. The ROM relies
 *  on all three:
 *
 *  - _ReadXPRam/_WriteXPRam ($B1AE) keep the next command in d0 across
 *    ClkNoMem. Basilisk II's EmulOp returned d0 = 0, so every byte after the
 *    first became command $8438 (a WRITE to XPRAM $01 of the caller's buffer
 *    byte) and the read gave back the buffer unchanged: multi-byte reads and
 *    writes were broken (garbage in $01, random values read).
 *  - The power-on PRAM check ($B2FE) collects "NuMc" from $0C-$0F with
 *    lsl.l #8,d2 between four reads. With d2 replaced by each byte it saw
 *    $00000063, so it wrote "NuMc" again and cleared $00-$07 and $20-$FF on
 *    every start: PRAM settings never survived a restart of Amitosh.
 *
 *  Upstream behaviour (d0 = 0, d1 = d2, d2 = byte) is kept for the classic
 *  ROMs (Plus/SE), whose ClkNoMem is not this routine.
 */
#ifndef CLKNOMEM_H
#define CLKNOMEM_H

#define CLK_XPRAM	1	/* extended command: XPRAM byte reg ($00-$FF) */
#define CLK_PRAM	2	/* classic PRAM byte ($08-$0B, $10-$1F; reg = XPRAM index) */
#define CLK_SECONDS	3	/* clock byte reg 0..3 (read only here) */
#define CLK_OTHER	4	/* test / write-protect register and the like: ignored */

typedef struct {
	int kind;		/* CLK_... */
	int is_read;
	unsigned reg;	/* XPRAM index for CLK_XPRAM/CLK_PRAM, byte 0..3 for CLK_SECONDS */
} clk_cmd;

static inline clk_cmd clk_decode(unsigned long d1)
{
	clk_cmd c;
	c.is_read = (d1 & 0x80) != 0;
	if ((d1 & 0x78) == 0x38) {
		c.kind = CLK_XPRAM;
		c.reg = ((d1 << 5) & 0xe0) | ((d1 >> 10) & 0x1f);
	} else {
		unsigned r = (d1 >> 2) & 0x1f;
		c.reg = r;
		if (r >= 0x10 || (r >= 0x08 && r < 0x0c))
			c.kind = CLK_PRAM;
		else if (r < 0x08) {
			c.kind = CLK_SECONDS;
			c.reg = r & 3;
		} else
			c.kind = CLK_OTHER;
	}
	return c;
}

/*
 *  Registers after the command, as the ROM's routine leaves them. byte is the
 *  value read (ignored for a write). rom32: the Mac II/Quadra family ROM.
 */
static inline void clk_result(int rom32, int is_read, unsigned char byte,
	unsigned long *d0, unsigned long *d1, unsigned long *d2)
{
	if (rom32) {
		if (is_read)
			*d2 = (*d2 & 0xffffff00UL) | byte;
		/* d0 and d1 untouched */
	} else {
		if (is_read)
			*d2 = byte;
		*d0 = 0;
		*d1 = *d2;
	}
}

#endif
