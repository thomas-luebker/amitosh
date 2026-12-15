/* Host test for src/basilisk/AmigaOS/keylayout.h: the Mac keyboard layout from the Amiga keymap.
   cc -Wall -o /tmp/keylayout_test tests/keylayout_test.c && /tmp/keylayout_test */
#include <stdio.h>
#include "../src/basilisk/AmigaOS/keylayout.h"

static int failed;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); failed = 1; } } while (0)

int main(void)
{
	/* keymap names */
	CHECK(kl_choose(NULL, "d") == 3, "d -> German");
	CHECK(kl_choose("auto", "D") == 3, "case");
	CHECK(kl_choose("", "usa") == 0, "usa -> U.S.");
	CHECK(kl_choose(NULL, "gb") == 2, "gb -> British");
	CHECK(kl_choose(NULL, "ch2") == 19, "ch2 -> Swiss German");
	CHECK(kl_choose(NULL, "ch1") == 18, "ch1 -> Swiss French");
	CHECK(kl_choose(NULL, "f") == 1, "f -> French");
	CHECK(kl_choose(NULL, "s") == 7, "s -> Swedish");
	CHECK(kl_choose(NULL, "usa2") == KL_KEEP, "usa2 (Dvorak) -> keep");
	CHECK(kl_choose(NULL, "rusd") == KL_KEEP, "rusd -> keep");
	CHECK(kl_choose(NULL, "") == KL_KEEP, "no name -> keep");
	CHECK(kl_choose(NULL, NULL) == KL_KEEP, "NULL -> keep");
	CHECK(kl_choose(NULL, "dd") == KL_KEEP, "no prefix match");
	/* the pref */
	CHECK(kl_choose("mac", "d") == KL_KEEP, "mac -> keep");
	CHECK(kl_choose("off", "d") == KL_KEEP, "off -> keep");
	CHECK(kl_choose("19", "d") == 19, "number wins");
	CHECK(kl_choose("0", "d") == 0, "0 = U.S.");
	CHECK(kl_choose("12x", "d") == KL_KEEP, "bad number");
	CHECK(kl_choose("99999", "d") == KL_KEEP, "too big");
	CHECK(kl_find("d") && kl_find("d")->mac[0] == 'G', "name");
	/* itlb */
	CHECK(kl_itlb_keys(0, 3) == 3, "U.S. -> German");
	CHECK(kl_itlb_keys(3, 0) == 0, "German -> U.S. (the Amiga keymap wins)");
	CHECK(kl_itlb_keys(3, KL_KEEP) == 3, "keep");
	/* keys */
	CHECK(kl_adb(0, 0x00, 0x0a) == 0x32, "U.S.: ` key");
	CHECK(kl_adb(2, 0x30, 0x32) == 0x2a, "British: \\ key left of Z");
	CHECK(kl_adb(0, 0x15, 0x10) == 0x10, "U.S.: Y unchanged");
	CHECK(kl_adb(3, 0x00, 0x0a) == 0x0a, "German: ^ key unchanged");
	CHECK(kl_adb(3, 0x30, 0x32) == 0x32, "German: < key unchanged");
	CHECK(kl_adb(19, 0x00, 0x0a) == 0x0a, "Swiss German unchanged");

	puts(failed ? "keylayout_test: FAILED" : "keylayout_test: ok");
	return failed;
}
