/* Host test of src/basilisk/include/hwpriv_patch.h (_HWPriv selector 8 without an MMU) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/include/hwpriv_patch.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* Quadra 700/900 ROM $5430: the selector table, then _HWPriv at $5448 */
static const unsigned char q700[] = {
	0x00, 0x2e, 0x00, 0x4c, 0x00, 0x5c, 0x00, 0x7a, 0x00, 0x8a, 0x00, 0xc4,	/* table: 0..5 */
	0x00, 0xde, 0x00, 0x00, 0x00, 0x34, 0x00, 0x56, 0x02, 0xc4, 0x00, 0x00,	/* 6..10, pad */
	0x0c, 0x40, 0x00, 0x0a,			/* $5448 cmpi.w #10,d0 */
	0x62, 0x08,				/* bhi.s */
	0x30, 0x3b, 0x02, 0xe0,			/* move.w (table,pc,d0.w*2),d0 */
	0x4e, 0xfb, 0x00, 0xdc,			/* jmp (table,pc,d0.w) */
	0x20, 0x3c, 0xff, 0xff, 0xfe, 0x0a,	/* move.l #-502,d0 */
	0x4e, 0x75,				/* rts */
	0x60, 0xff, 0x00, 0x08, 0x1b, 0xa0,	/* $545E selector 0: bra.l */
	0x60, 0xff, 0x00, 0x08, 0x1a, 0x8a,	/* $5464 selector 8: bra.l $86EF0 */
};

int main(void)
{
	unsigned char rom[0x6000];
	const unsigned long base = 0x5430, trap = 0x5448;
	memset(rom, 0, sizeof(rom));
	memcpy(rom + base, q700, sizeof(q700));

	CHECK(hwpriv_selector_code(rom, sizeof(rom), trap, HWPRIV_EDISK_PROTECT) == 0x5464);
	CHECK(hwpriv_selector_code(rom, sizeof(rom), trap, 0) == 0x545e);
	CHECK(hwpriv_selector_code(rom, sizeof(rom), trap, 9) == 0x5486);
	CHECK(hwpriv_selector_code(rom, sizeof(rom), trap, 11) == 0);	/* above the dispatcher's limit */
	CHECK(hwpriv_selector_code(rom, sizeof(rom), 0, 8) == 0);
	CHECK(hwpriv_selector_code(rom, sizeof(rom), trap + 2, 8) == 0);
	CHECK(hwpriv_selector_code(rom, 0x5450, trap, 8) == 0);		/* cut off */

	/* a dispatcher that looks different is left alone */
	rom[trap + 6] = 0x4e;
	CHECK(hwpriv_selector_code(rom, sizeof(rom), trap, 8) == 0);
	rom[trap + 6] = 0x30;
	rom[trap + 13] = 0xde;			/* jmp names another table */
	CHECK(hwpriv_selector_code(rom, sizeof(rom), trap, 8) == 0);
	rom[trap + 13] = 0xdc;
	CHECK(hwpriv_selector_code(rom, sizeof(rom), trap, 8) == 0x5464);

	printf("hwpriv_test: all passed\n");
	return 0;
}
