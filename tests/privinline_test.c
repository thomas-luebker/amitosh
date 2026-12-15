/* privinline_test.c - src/basilisk/include/privinline.h on the build host */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/include/privinline.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
	/* the ROM's enqueue: move sr,-(sp); ori #$0700,sr; ... ; move (sp)+,sr; rts */
	unsigned char a[] = { 0x4e,0x71, 0x40,0xe7, 0x00,0x7c, 0x07,0x00, 0x54,0x49, 0x46,0xdf, 0x4e,0x75 };
	unsigned char a0[sizeof(a)];
	memcpy(a0, a, sizeof(a));
	CHECK(privinline_patch(a, sizeof(a), 0x11223344, 0x55667788, 0x99aabbcc) == 1);
	CHECK(a[0] == 0x4e && a[1] == 0x71);
	CHECK(a[2] == 0x4e && a[3] == 0xb9 && a[4] == 0x11 && a[5] == 0x22 && a[6] == 0x33 && a[7] == 0x44);
	CHECK(memcmp(a + 8, a0 + 8, sizeof(a) - 8) == 0);		/* the restore is untouched */

	/* mask 6 alone, and mask 6 followed by andi #$feff */
	unsigned char b[] = { 0x40,0xe7, 0x00,0x7c, 0x06,0x00, 0x4e,0x75 };
	CHECK(privinline_patch(b, sizeof(b), 1, 0x55667788, 3) == 1);
	CHECK(b[1] == 0xb9 && b[2] == 0x55 && b[5] == 0x88 && b[6] == 0x4e && b[7] == 0x75);
	unsigned char c[] = { 0x40,0xe7, 0x00,0x7c, 0x06,0x00, 0x02,0x7c, 0xfe,0xff, 0x46,0xdf };
	CHECK(privinline_patch(c, sizeof(c), 1, 2, 0x99aabbcc) == 1);
	CHECK(c[1] == 0xb9 && c[2] == 0x99 && c[5] == 0xcc && c[6] == 0x4e && c[7] == 0x71 && c[8] == 0x4e && c[9] == 0x71);
	CHECK(c[10] == 0x46 && c[11] == 0xdf);

	/* not ours: odd offset, another immediate, another destination, too short */
	unsigned char d[] = { 0x00, 0x40,0xe7, 0x00,0x7c, 0x07,0x00, 0x00 };
	unsigned char d0[sizeof(d)];
	memcpy(d0, d, sizeof(d));
	CHECK(privinline_patch(d, sizeof(d), 1, 2, 3) == 0 && memcmp(d, d0, sizeof(d)) == 0);
	unsigned char e[] = { 0x40,0xe7, 0x00,0x7c, 0x03,0x00, 0x40,0xc1, 0x00,0x7c, 0x07,0x00, 0x40,0xe7, 0x00,0x7c, 0x07,0x01 };
	unsigned char e0[sizeof(e)];
	memcpy(e0, e, sizeof(e));
	CHECK(privinline_patch(e, sizeof(e), 1, 2, 3) == 0 && memcmp(e, e0, sizeof(e)) == 0);
	unsigned char f[] = { 0x40,0xe7, 0x00,0x7c, 0x07 };
	CHECK(privinline_patch(f, sizeof(f), 1, 2, 3) == 0);

	/* two in a row */
	unsigned char g[] = { 0x40,0xe7, 0x00,0x7c, 0x07,0x00, 0x40,0xe7, 0x00,0x7c, 0x07,0x00 };
	CHECK(privinline_patch(g, sizeof(g), 0x01020304, 2, 3) == 2);
	CHECK(g[6] == 0x4e && g[7] == 0xb9 && g[11] == 0x04);

	if (fails) { printf("privinline_test: %d FAILED\n", fails); return 1; }
	printf("privinline_test: ok\n");
	return 0;
}
