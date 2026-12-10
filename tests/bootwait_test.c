/* Host test of src/basilisk/include/boot_wait.h (the ROM's wait for a SCSI startup disk) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/include/boot_wait.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* Quadra 700/900 ROM at $1460 (Start Manager, the wait for the default SCSI startup device) */
static const unsigned char q700_wait[] = {
	0x48, 0xe7, 0x04, 0x20,		/* movem.l d5/a2,-(sp) */
	0x30, 0x7c, 0x00, 0x02,		/* move.w #2,a0 */
	0xa0, 0x7f,			/* _InternalWait (GetWaitFlags) */
	0x02, 0x00, 0x00, 0x80,		/* andi.b #$80,d0 */
	0x66, 0x6e,			/* bne.s $14de */
	0x91, 0xc8,			/* suba.l a0,a0 */
	0xa0, 0x7f,			/* _InternalWait (GetTimeout) */
	0x66, 0x02,			/* bne.s */
	0x70, 0x14,			/* moveq #20,d0 */
};

int main(void)
{
	unsigned char rom[0x2000];
	unsigned long at;

	/* XPRAM $01 */
	CHECK(bw_timeout_secs(0x00) == 20);
	CHECK(bw_timeout_secs(0x80) == 20);
	CHECK(bw_timeout_secs(0x1f) == 31);
	CHECK(bw_timeout_secs(0x0e) == 14);
	CHECK(bw_timeout_secs(0xff) == 31);
	CHECK(bw_wait_enabled(0x00));
	CHECK(bw_wait_enabled(0x1f));
	CHECK(bw_wait_enabled(0x7f));
	CHECK(!bw_wait_enabled(0x80));
	CHECK(!bw_wait_enabled(0xff));

	/* default startup driver refnums */
	CHECK(bw_refnum_scsi_id(-33) == 0);
	CHECK(bw_refnum_scsi_id(-40) == 7);
	CHECK(bw_refnum_scsi_id(-32) == -1);
	CHECK(bw_refnum_scsi_id(-41) == -1);
	CHECK(bw_refnum_scsi_id(0) == -1);
	CHECK(bw_refnum_scsi_id(-62) == -1);	/* .AppleCD */

	/* found at the Quadra offset, the bne.s becomes bra.s with the same displacement */
	memset(rom, 0, sizeof(rom));
	memcpy(rom + 0x1460, q700_wait, sizeof(q700_wait));
	at = bw_find_wait(rom, sizeof(rom));
	CHECK(at == 0x146e);
	CHECK(bw_patch_wait(rom, sizeof(rom)) == 1);
	CHECK(rom[0x146e] == 0x60 && rom[0x146f] == 0x6e);
	CHECK(bw_find_wait(rom, sizeof(rom)) == 0);	/* patched code no longer matches */
	CHECK(bw_patch_wait(rom, sizeof(rom)) == 0);

	/* other places, but only word aligned */
	memset(rom, 0, sizeof(rom));
	memcpy(rom + 0x200, q700_wait + 4, sizeof(q700_wait) - 4);
	CHECK(bw_find_wait(rom, sizeof(rom)) == 0x20a);
	memset(rom, 0, sizeof(rom));
	memcpy(rom + 0x201, q700_wait + 4, sizeof(q700_wait) - 4);
	CHECK(bw_find_wait(rom, sizeof(rom)) == 0);

	/* near misses: different flag bit, no GetTimeout after it, bne.w (displacement 0) */
	memset(rom, 0, sizeof(rom));
	memcpy(rom + 0x100, q700_wait, sizeof(q700_wait));
	rom[0x100 + 13] = 0x40;
	CHECK(bw_find_wait(rom, sizeof(rom)) == 0);
	memcpy(rom + 0x100, q700_wait, sizeof(q700_wait));
	rom[0x100 + 17] = 0xc9;
	CHECK(bw_find_wait(rom, sizeof(rom)) == 0);
	memcpy(rom + 0x100, q700_wait, sizeof(q700_wait));
	rom[0x100 + 15] = 0x00;
	CHECK(bw_find_wait(rom, sizeof(rom)) == 0);

	/* pattern cut off by the end of the ROM, tiny ROM */
	memset(rom, 0, sizeof(rom));
	memcpy(rom + sizeof(rom) - 14, q700_wait + 4, 14);
	CHECK(bw_find_wait(rom, sizeof(rom)) == 0);
	CHECK(bw_find_wait(rom, 8) == 0);

	printf("bootwait_test: all passed\n");
	return 0;
}
