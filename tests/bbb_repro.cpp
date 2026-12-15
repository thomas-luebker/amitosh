/*
 *  bbb_repro.cpp - the shape of monitor_desc::set_gamma_table() (video.cpp) that bebbo's
 *  peephole pass "e" miscompiled in the 68020 build: after "moveq #-50,d0" (the error
 *  value, hoisted above the branch) it dropped the "clr.l d0" in front of the 16-bit
 *  load of gFormulaSize, so the upper word stayed $FFFF, the size became -65268 and the
 *  memcpy behind it overwrote all of memory. tests/bbb_check.py compiles this with the
 *  Makefile's flags and checks that every 16-bit load used as a long is zero-extended.
 *  Never linked or run.
 */

typedef unsigned int uint32;
typedef unsigned short uint16;

static inline uint32 rd16(uint32 a) { return *(uint16 *)a; }
extern bool alloc(int size);
extern void copy(uint32 d, uint32 s, int n);
extern uint32 table;

short set_table(uint32 user)
{
	if (rd16(user + 0))
		return -50;
	if (rd16(user + 2))
		return -50;
	int chans = rd16(user + 6);
	if (chans != 1 && chans != 3)
		return -50;
	int width = rd16(user + 10);
	if (width > 8)
		return -50;
	int cnt = rd16(user + 8);
	if (cnt != (1 << width))
		return -50;
	int size = 12 + rd16(user + 4) + chans * cnt;
	if (!alloc(size))
		return -108;
	copy(table, user, size);
	return 0;
}
