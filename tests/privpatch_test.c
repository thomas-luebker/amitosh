/* Host test of src/basilisk/include/privpatch.h */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/include/privpatch.h"

static int fails = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); fails++; } } while (0)

int main(void)
{
	/* movec vbr,a0 / movec d0,cacr / nop / cinva bc / reset-like data / 4E7A with no such register */
	unsigned char c[] = {0x4e,0x7a,0x88,0x01, 0x4e,0x7b,0x00,0x02, 0x4e,0x71, 0xf4,0xd8,
		0x4e,0x7a,0x0f,0xff};
	int cinv = 0;
	CHECK(priv_patch(c, sizeof(c), &cinv, 0) == 2);
	CHECK(c[0] == 0x73 && c[1] == 0x7a && c[2] == 0x88 && c[3] == 0x01);
	CHECK(c[4] == 0x73 && c[5] == 0x7b);
	CHECK(cinv == 1 && c[10] == 0xf4 && c[11] == 0xf8);
	CHECK(c[12] == 0x4e && c[13] == 0x7a);

	/* cinv far from any movec is left alone (it is data in the ROM) */
	unsigned char d[40];
	memset(d, 0, sizeof(d));
	d[20] = 0xf4; d[21] = 0xd8;
	cinv = 0;
	CHECK(priv_patch(d, sizeof(d), &cinv, 0) == 0 && cinv == 0 && d[21] == 0xd8);

	/* nothing past the end */
	unsigned char e[] = {0x00,0x00,0x4e,0x7a};
	CHECK(priv_patch(e, sizeof(e), NULL, 0) == 0);

	/* a branch displacement of 0x4E7A is not a movec: bra.w, bra.w (scod -16463) */
	unsigned char f[] = {0x60,0x00,0x4e,0x7a, 0x60,0x00,0x4f,0xb8};
	CHECK(priv_patch(f, sizeof(f), NULL, 0) == 0 && f[2] == 0x4e);

	/* fsave -(sp), tst.b (sp) ... frestore (sp)+, rte; the same words in data (lpch 31) */
	unsigned char g[] = {0xf3,0x27,0x4a,0x17, 0xf3,0x5f,0x4e,0x73, 0xf3,0x27,0x80,0x02, 0xeb,0xc8,0xf3,0x5f,0xf8,0xe5};
	CHECK(priv_patch(g, sizeof(g), NULL, 0) == 2);
	CHECK(g[0] == 0x73 && g[1] == 0x27 && g[4] == 0x73 && g[5] == 0x5f && g[8] == 0xf3 && g[14] == 0xf3);

	if (fails) return 1;
	printf("privpatch: all tests passed\n");
	return 0;
}
