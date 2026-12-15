/* Host test of src/basilisk/include/hwpatch.h */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/include/hwpatch.h"

static int fails = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); fails++; } } while (0)

/* The Appearance 1.0 (Mac OS 8.0) layout: the filter's window check at $8b5e,
   the bra.w to $8c42 with clr.b 48(sp) at $8c3e. Offsets here are from $8b5e. */
static void appr_code(unsigned char *b, unsigned long size)
{
	static const unsigned char head[] = {
		0x2f,0x0a, 0x4e,0xb9,0x00,0x00,0x85,0xfe,	/* move.l a2,-(sp) ; jsr $85fe */
		0x26,0x48, 0xb7,0xce, 0x58,0x4f, 0x67,0x08,	/* movea.l a0,a3 ; cmpa.l a6,a3 ; addq.w #4,sp ; beq.s */
		0x42,0x2f,0x00,0x30, 0x60,0x00,0x00,0xce,	/* clr.b 48(sp) ; bra.w $8c42 */
		0x42,0x6f,0x00,0x12, 0x70,0x00			/* go: clr.w 18(sp) ; moveq #0,d0 */
	};
	memset(b, 0x4e, size);
	memcpy(b, head, sizeof(head));
	/* $8c3e: clr.b 48(sp), $8c42: lea 20(sp),sp */
	b[0xe0] = 0x42; b[0xe1] = 0x2f; b[0xe2] = 0x00; b[0xe3] = 0x30;
	b[0xe4] = 0x4f; b[0xe5] = 0xef; b[0xe6] = 0x00; b[0xe7] = 0x14;
}

int main(void)
{
	/* ltlk 2: the bne.s of the SCC wait becomes a nop */
	unsigned char l[] = {0x48,0xe7,0x78,0xf0, 0x61,0x10, 0x4c,0xdf,0x0f,0x1e, 0x4a,0x2a,0x03,0xa6, 0x66,0xfa, 0x0c,0x51,0x80,0x01};
	CHECK(hwpatch_ltlk_wait(l, sizeof(l)) == 1);
	CHECK(l[14] == 0x4e && l[15] == 0x71);

	/* atlk 1/3 (Mac OS 8.1): install (selector 1) goes to the error exit */
	{
		unsigned char t[0x200];
		static const unsigned char disp[] = {0x48,0xe7,0xff,0x7e, 0x0c,0x40,0x00,0x08, 0x62,0x00,0x01,0x76,
			0xe3,0x48, 0x30,0x3b,0x00,0x06, 0x4e,0xfb,0x00,0x02,
			0x01,0x6a, 0x00,0x12, 0x01,0x6a, 0x01,0x6a};		/* at $5a, table at $70 */
		static const unsigned char err[] = {0x4c,0xdf,0x7e,0xff, 0x30,0x3c,0xff,0xff, 0x4e,0x75};	/* at $1da */
		memset(t, 0x4e, sizeof(t));
		memcpy(t + 0x5a, disp, sizeof(disp));
		memcpy(t + 0x1da, err, sizeof(err));
		CHECK(hwpatch_atlk_off(t, sizeof(t)) == 1 && t[0x72] == 0x01 && t[0x73] == 0x6a);
		CHECK(t[0x70] == 0x01 && t[0x74] == 0x01);
		CHECK(hwpatch_atlk_off(t, sizeof(t)) == -1);			/* already */
		memcpy(t + 0x5a, disp, sizeof(disp));
		t[0x1df] = 0x00;						/* not move.w #-1,d0 there */
		CHECK(hwpatch_atlk_off(t, sizeof(t)) == 0 && t[0x73] == 0x12);
		memcpy(t + 0x1da, err, sizeof(err));
		CHECK(hwpatch_atlk_off(t, 0x1e0) == 0);				/* error exit cut off */
	}

	/* Appearance: the 16 bytes from movea.l a0,a3 become the NIL-safe check */
	unsigned char a[0x100];
	appr_code(a, sizeof(a));
	CHECK(hwpatch_appr_nilfilter(a, sizeof(a)) == 1);
	{
		static const unsigned char want[16] = {0x58,0x4f, 0x26,0x48, 0xb7,0xce, 0x66,0x04, 0x20,0x0b, 0x66,0x04, 0x60,0x00,0x00,0xca};
		CHECK(!memcmp(a + 8, want, 16));
		/* bne.s no -> the bra.w; bne.s go -> the old beq.s target; bra.w -> the clr.b before the old target */
		CHECK(8 + 6 + 2 + 4 == 20);
		CHECK(8 + 10 + 2 + 4 == 24 && a[24] == 0x42 && a[25] == 0x6f);
		CHECK(8 + 12 + 2 + 0xca == 0xe0 && a[0xe0] == 0x42 && a[0xe3] == 0x30);
	}
	/* already patched: not matched again */
	CHECK(hwpatch_appr_nilfilter(a, sizeof(a)) == 0);

	/* the target is not preceded by clr.b 48(sp): left alone */
	appr_code(a, sizeof(a));
	a[0xe1] = 0x2e;
	CHECK(hwpatch_appr_nilfilter(a, sizeof(a)) == 0 && a[8] == 0x26 && a[9] == 0x48);

	/* a target past the end of the resource: left alone */
	appr_code(a, sizeof(a));
	CHECK(hwpatch_appr_nilfilter(a, 0xe2) == 0 && a[8] == 0x26);

	/* pattern cut off by the end */
	appr_code(a, sizeof(a));
	CHECK(hwpatch_appr_nilfilter(a, 20) == 0);

	/* Appearance: FrontWindow() NIL check in the activate handler ($8dfe..$8e43 in 8.0) */
	{
		static const unsigned char fw[] = {
			0x59,0x4f, 0xa9,0x24, 0x20,0x5f, 0x10,0x28,0x00,0x71, 0x72,0x20, 0xc0,0x81, 0x67,0x14,
			0x1f,0x3c,0x00,0x01, 0x59,0x4f, 0xa9,0x24, 0x20,0x5f, 0x2f,0x08, 0x4e,0xb9,0x00,0x00,0x8e,0x44,
			0x5c,0x4f, 0x59,0x4f, 0xa9,0x24, 0x20,0x5f, 0x10,0x28,0x00,0x71, 0x72,0x08, 0xc0,0x81,
			0x67,0x10, 0x59,0x4f, 0xa9,0x24, 0x20,0x5f, 0x2f,0x08, 0x4e,0xb9,0x00,0x00,0x8f,0x1e,
			0x58,0x4f, 0x4e,0x75};
		static const unsigned char want[26] = {
			0x59,0x4f, 0xa9,0x24, 0x20,0x1f, 0x67,0x3c, 0x20,0x40, 0x08,0x28,0x00,0x05,0x00,0x71,
			0x67,0x12, 0x1f,0x3c,0x00,0x01, 0x4e,0x71, 0x4e,0x71};
		unsigned char b[0x60];
		memset(b, 0, sizeof(b));
		memcpy(b + 4, fw, sizeof(fw));
		CHECK(hwpatch_appr_frontwindow(b, sizeof(b)) == 1);
		CHECK(!memcmp(b + 4, want, 26));
		/* beq.s done lands on the rts, beq.s next on the second block, the push stays */
		CHECK(b[4 + 8 + 0x3c] == 0x4e && b[4 + 8 + 0x3c + 1] == 0x75);
		CHECK(b[4 + 18 + 0x12] == 0x59 && b[4 + 18 + 0x12 + 2] == 0xa9);
		CHECK(b[4 + 26] == 0x2f && b[4 + 27] == 0x08);
		CHECK(!memcmp(b + 4 + 26, fw + 26, sizeof(fw) - 26));
		CHECK(hwpatch_appr_frontwindow(b, sizeof(b)) == 0);

		/* no rts where the second beq.s goes: left alone */
		memset(b, 0, sizeof(b));
		memcpy(b + 4, fw, sizeof(fw));
		b[4 + sizeof(fw) - 1] = 0x71;
		CHECK(hwpatch_appr_frontwindow(b, sizeof(b)) == 0 && b[4 + 4] == 0x20 && b[4 + 5] == 0x5f);

		/* cut off before the rts */
		memset(b, 0, sizeof(b));
		memcpy(b + 4, fw, sizeof(fw));
		CHECK(hwpatch_appr_frontwindow(b, 4 + sizeof(fw) - 1) == 0);

		/* Mac OS 8.1: the handler ends in movem.l (sp)+,d4-d5/a2-a3 ; rts */
		memset(b, 0, sizeof(b));
		memcpy(b + 4, fw, sizeof(fw) - 2);
		b[4 + sizeof(fw) - 2] = 0x4c; b[4 + sizeof(fw) - 1] = 0xdf;
		b[4 + sizeof(fw)] = 0x0c; b[4 + sizeof(fw) + 1] = 0x00;
		b[4 + sizeof(fw) + 2] = 0x4e; b[4 + sizeof(fw) + 3] = 0x75;
		CHECK(hwpatch_appr_frontwindow(b, sizeof(b)) == 1);
		CHECK(!memcmp(b + 4, want, 26));
		CHECK(b[4 + 8 + 0x3c] == 0x4c && b[4 + 8 + 0x3c + 1] == 0xdf);

		/* movem.l without the rts after it: left alone */
		b[4 + sizeof(fw) + 2] = 0x4e; b[4 + sizeof(fw) + 3] = 0x71;
		memcpy(b + 4, fw, 26);
		CHECK(hwpatch_appr_frontwindow(b, sizeof(b)) == 0 && b[4 + 4] == 0x20 && b[4 + 5] == 0x5f);
	}

	if (fails) return 1;
	printf("hwpatch: all tests passed\n");
	return 0;
}
