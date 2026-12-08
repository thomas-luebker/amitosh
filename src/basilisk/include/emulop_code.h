/*
 *  emulop_code.h - the words Mac code executes to call the host
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Basilisk II's EmulOps are $71xx (MOVEQ with bit 8 set). Emu68 (PiStorm)
 *  translates such a word into code that prints "not implemented", both
 *  register sets and a memory dump over the serial line on every execution:
 *  about 20 ms each. An unused F-line word raises its exception silently there
 *  (unless Emu68 runs with debug_not_implemented). We use coprocessor id 7,
 *  which no Mac or Amiga has and which is not an A-trap:
 *
 *    $FE40..$FE7F  EmulOp $7100..$713F
 *    $FE80, $FE81  movec cr,Rn / Rn,cr  ($737A/$737B, pref supervisor)
 *    $FE82, $FE83  fsave -(sp) / frestore (sp)+  ($7327/$735F)
 *
 *  Both forms are always accepted. Inside the program the $71xx/$73xx numbers
 *  remain the names. Not for 68020/030, where an F-line word starts a
 *  coprocessor bus cycle. asm_support.asm and super_asm.asm know the range.
 *
 *  Plain C, tested on the build host.
 */

#ifndef EMULOP_CODE_H
#define EMULOP_CODE_H

#define EMULOP_QUIET_BASE 0xfe40
#define EMULOP_QUIET_PRIV 0xfe80
#define EMULOP_QUIET_LAST 0xfe83

// $71xx/$73xx number -> the word to put into Mac code
static inline unsigned short emulop_encode(unsigned short op, int quiet)
{
	if (!quiet)
		return op;
	if ((op & 0xffc0) == 0x7100)
		return EMULOP_QUIET_BASE + (op & 0x3f);
	switch (op) {
		case 0x737a: return EMULOP_QUIET_PRIV;
		case 0x737b: return EMULOP_QUIET_PRIV + 1;
		case 0x7327: return EMULOP_QUIET_PRIV + 2;
		case 0x735f: return EMULOP_QUIET_PRIV + 3;
	}
	return op;
}

// The word found in Mac code -> $71xx/$73xx number (other words unchanged)
static inline unsigned short emulop_decode(unsigned short word)
{
	static const unsigned short priv[4] = {0x737a, 0x737b, 0x7327, 0x735f};
	if (word >= EMULOP_QUIET_BASE && word < EMULOP_QUIET_PRIV)
		return 0x7100 + (word - EMULOP_QUIET_BASE);
	if (word >= EMULOP_QUIET_PRIV && word <= EMULOP_QUIET_LAST)
		return priv[word - EMULOP_QUIET_PRIV];
	return word;
}

#endif
