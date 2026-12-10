/* Host test of src/basilisk/include/clknomem.h (EmulOp CLKNOMEM, the clock chip / PRAM commands) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/include/clknomem.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static unsigned char xpram[256];
static int writes_to_01;

/* The EmulOp as emul_op.cpp runs it (without the LocalTalk/32-bit tweaks) */
static void clknomem(int rom32, unsigned long *d0, unsigned long *d1, unsigned long *d2)
{
	clk_cmd c = clk_decode(*d1 & 0xffff);
	unsigned char v = 0;
	int got = 0;
	if (c.kind == CLK_XPRAM || c.kind == CLK_PRAM) {
		if (c.is_read) {
			v = xpram[c.reg];
			got = 1;
		} else {
			xpram[c.reg] = (unsigned char)*d2;
			if (c.reg == 0x01)
				writes_to_01++;
		}
	}
	clk_result(rom32, got, v, d0, d1, d2);
}

static unsigned short ror8(unsigned short w) { return (unsigned short)((w >> 8) | (w << 8)); }

/*
 *  _ReadXPRam / _WriteXPRam of the Quadra 700/900 ROM ($B186/$B190 -> $15260 -> $B1AE):
 *  d0 = count << 16 | address. buf in/out.
 */
static void rom_xpram(int rom32, int write, unsigned addr, unsigned count, unsigned char *buf)
{
	unsigned long d1 = write ? 0x07e0 : 0x17e0;
	unsigned long d0, d2 = 0x12345600UL;
	unsigned w;
	/* $15260: and.b d0,d1 / add.w d1,d1 / andi.w #$1f,d0 / or.w d1,d0 */
	d1 = (d1 & 0xff00) | (d1 & addr & 0xff);
	d1 = (d1 + d1) & 0xffff;
	w = (addr & 0x1f) | d1;
	/* $B1AE: lsl.w #2,d0 */
	d0 = (unsigned long)count << 16 | ((w << 2) & 0xffff);
	while (count--) {
		unsigned long r1 = ror8((unsigned short)d0);	/* move.w d0,d1 / ror.w #8,d1 */
		d2 = (d2 & 0xffffff00UL) | *buf;				/* move.b (a1),d2 */
		{
			unsigned long save1 = r1;					/* $B16A saves d1 (not d0, not d2) */
			clknomem(rom32, &d0, &r1, &d2);
			r1 = save1;
		}
		*buf++ = (unsigned char)d2;						/* move.b d2,(a1)+ */
		w = (unsigned)(d0 & 0xffff);
		w |= 0x80;										/* ori.b #$80,d0 */
		w = (w + 4) & 0xffff;							/* addq.w #4,d0 */
		w &= 0xbfff;									/* andi.w #$bfff,d0 */
		w |= 0x3800;									/* ori.w #$3800,d0 */
		d0 = (d0 & 0xffff0000UL) | w;
	}
}

/* Power-on check at $B2FE: four reads from $0C with lsl.l #8,d2 between them */
static unsigned long rom_numc(int rom32)
{
	unsigned long d5 = 0xb830, d2 = 0, d0 = 0x11111111UL;
	int i;
	for (i = 0; i < 4; i++) {
		unsigned long d1 = ror8((unsigned short)d5);
		d2 <<= 8;
		clknomem(rom32, &d0, &d1, &d2);
		d5 = (d5 | 0x80) + 4;
	}
	return d2;
}

int main(void)
{
	clk_cmd c;
	unsigned char buf[8];

	/* decoding */
	c = clk_decode(0x30b8);		/* first byte of _ReadXPRam($0C) */
	CHECK(c.kind == CLK_XPRAM && c.is_read && c.reg == 0x0c);
	c = clk_decode(0x8438);		/* second and later bytes carry bit 15: XPRAM $01, a write */
	CHECK(c.kind == CLK_XPRAM && !c.is_read && c.reg == 0x01);
	c = clk_decode(0xb4b8);
	CHECK(c.kind == CLK_XPRAM && c.is_read && c.reg == 0x0d);
	c = clk_decode(0x58bb);		/* z0111011 0101 1000: XPRAM $76, read */
	CHECK(c.kind == CLK_XPRAM && c.is_read && c.reg == 0x76);
	c = clk_decode(0x81);		/* seconds byte 0, read */
	CHECK(c.kind == CLK_SECONDS && c.is_read && c.reg == 0);
	c = clk_decode(0x8d);
	CHECK(c.kind == CLK_SECONDS && c.reg == 3);
	c = clk_decode(0x35);		/* write-protect register */
	CHECK(c.kind == CLK_OTHER && !c.is_read);
	c = clk_decode(0x31);		/* test register */
	CHECK(c.kind == CLK_OTHER);
	c = clk_decode(0xa1);		/* PRAM $08, read */
	CHECK(c.kind == CLK_PRAM && c.is_read && c.reg == 0x08);
	c = clk_decode(0xc1);		/* PRAM $10, read */
	CHECK(c.kind == CLK_PRAM && c.is_read && c.reg == 0x10);

	/* registers after the command */
	{
		unsigned long d0 = 0x0004b8b4UL, d1 = 0x30b8, d2 = 0xabcdef00UL;
		clk_result(1, 1, 0x4e, &d0, &d1, &d2);
		CHECK(d0 == 0x0004b8b4UL && d1 == 0x30b8 && d2 == 0xabcdef4eUL);
		clk_result(1, 0, 0x00, &d0, &d1, &d2);
		CHECK(d0 == 0x0004b8b4UL && d1 == 0x30b8 && d2 == 0xabcdef4eUL);
		clk_result(0, 1, 0x63, &d0, &d1, &d2);		/* classic ROMs: as upstream */
		CHECK(d0 == 0 && d1 == 0x63 && d2 == 0x63);
	}

	/* the ROM's power-on signature check sees "NuMc" */
	memset(xpram, 0, sizeof(xpram));
	memcpy(xpram + 0x0c, "NuMc", 4);
	CHECK(rom_numc(1) == 0x4e754d63UL);
	CHECK(rom_numc(0) != 0x4e754d63UL);			/* the old behaviour: PRAM wiped at every start */

	/* _ReadXPRam($0C, 4) as InitUtil does it */
	memset(buf, 0xee, sizeof(buf));
	writes_to_01 = 0;
	rom_xpram(1, 0, 0x0c, 4, buf);
	CHECK(!memcmp(buf, "NuMc", 4) && writes_to_01 == 0 && xpram[1] == 0);
	memset(buf, 0xee, sizeof(buf));
	rom_xpram(0, 0, 0x0c, 4, buf);				/* old: one byte read, three written to $01 */
	CHECK(buf[0] == 'N' && buf[1] == 0xee && writes_to_01 == 3 && xpram[1] == 0xee);

	/* _WriteXPRam($76, 6) and back, also across the $7F/$80 and $FF/$00 address carries */
	memset(xpram, 0, sizeof(xpram));
	writes_to_01 = 0;
	{
		static const unsigned char d[6] = {0x00, 0x01, 0xff, 0xff, 0xff, 0xdf};
		memcpy(buf, d, 6);
		rom_xpram(1, 1, 0x76, 6, buf);
		CHECK(!memcmp(xpram + 0x76, d, 6) && writes_to_01 == 0);
		memset(buf, 0, sizeof(buf));
		rom_xpram(1, 0, 0x76, 6, buf);
		CHECK(!memcmp(buf, d, 6));
	}
	{
		unsigned a;
		for (a = 0; a < 256; a++)
			xpram[a] = (unsigned char)(a ^ 0x5a);
		for (a = 0; a < 256; a++) {
			unsigned n = a > 248 ? 256 - a : 8, i;
			memset(buf, 0, sizeof(buf));
			rom_xpram(1, 0, a, n, buf);
			for (i = 0; i < n; i++)
				CHECK(buf[i] == (unsigned char)((a + i) ^ 0x5a));
		}
	}
	/* a write that starts at $FC runs on into $00 as the ROM's clear loop does */
	memset(xpram, 0x11, sizeof(xpram));
	memset(buf, 0, 8);
	rom_xpram(1, 1, 0xfc, 4, buf);
	CHECK(xpram[0xfc] == 0 && xpram[0xff] == 0 && xpram[0x00] == 0x11);

	printf("clknomem_test: all passed\n");
	return 0;
}
