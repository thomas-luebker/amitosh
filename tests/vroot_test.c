/*
 *  Host test for src/basilisk/AmigaOS/vroot.h ("All Amiga drives": volume names and paths).
 *      cc -Wall -o /tmp/vroot_test tests/vroot_test.c && /tmp/vroot_test
 */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/vroot.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define STREQ(a, b) do { checks++; if (strcmp((a), (b))) { fails++; printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

static const char *taken_list[8];
static int ntaken;

static int taken(void *ctx, const char *cand)
{
	int i;
	(void)ctx;
	for (i = 0; i < ntaken; i++)
		if (vroot_same(taken_list[i], cand))
			return 1;
	return 0;
}

int main(void)
{
	char out[64], first[32];
	const char *rest;

	CHECK(vroot_pref_is_all("*")); CHECK(!vroot_pref_is_all("WORK:")); CHECK(!vroot_pref_is_all(""));
	CHECK(!vroot_pref_is_all(NULL)); CHECK(!vroot_pref_is_all("**"));

	CHECK(vroot_same("Work", "WORK")); CHECK(vroot_same("\xc4rger", "\xe4rger")); CHECK(!vroot_same("Work", "Works"));

	vroot_mac_name("Work", out); STREQ(out, "Work");
	vroot_mac_name("RAM Disk", out); STREQ(out, "RAM Disk");
	vroot_mac_name(".hidden", out); STREQ(out, "_hidden");
	vroot_mac_name("a\tb", out); STREQ(out, "a_b");
	vroot_mac_name("", out); STREQ(out, "Unnamed");
	vroot_mac_name("A volume name that is far too long for HFS", out);
	CHECK(strlen(out) == 31); CHECK(strncmp(out, "A volume name that is far too l", 31) == 0);

	/* duplicates: "Empty", "Empty 2", ...; case-insensitive; the suffix fits in 31 */
	ntaken = 0;
	strcpy(out, "Empty"); CHECK(vroot_unique(out, taken, NULL)); STREQ(out, "Empty");
	taken_list[ntaken++] = "Empty";
	strcpy(out, "EMPTY"); CHECK(vroot_unique(out, taken, NULL)); STREQ(out, "EMPTY 2");
	taken_list[ntaken++] = "Empty 2";
	strcpy(out, "empty"); CHECK(vroot_unique(out, taken, NULL)); STREQ(out, "empty 3");
	ntaken = 0;
	taken_list[ntaken++] = "Amitosh Control";
	strcpy(out, "Amitosh Control"); CHECK(vroot_unique(out, taken, NULL)); STREQ(out, "Amitosh Control 2");
	ntaken = 0;
	taken_list[ntaken++] = "0123456789012345678901234567890";
	strcpy(out, "0123456789012345678901234567890"); CHECK(vroot_unique(out, taken, NULL));
	STREQ(out, "01234567890123456789012345678 2"); CHECK(strlen(out) == 31);

	/* paths below the virtual root */
	CHECK(vroot_split("*", first, sizeof(first), &rest) == 0);
	CHECK(vroot_split("*/", first, sizeof(first), &rest) == 0);
	CHECK(vroot_split("Work:x", first, sizeof(first), &rest) == -1);
	CHECK(vroot_split("*x", first, sizeof(first), &rest) == -1);
	CHECK(vroot_split("*/Work", first, sizeof(first), &rest) == 1); STREQ(first, "Work"); STREQ(rest, "");
	CHECK(vroot_split("*/RAM Disk/a/b c", first, sizeof(first), &rest) == 1);
	STREQ(first, "RAM Disk"); STREQ(rest, "a/b c");
	CHECK(vroot_split("*/.finf/Work", first, sizeof(first), &rest) == 1); STREQ(first, ".finf"); STREQ(rest, "Work");

	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}
