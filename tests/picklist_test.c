/*
 *  Host test for src/amiga/gui/picklist.h (when a choice becomes a list requester) and the
 *  real list sizes the windows feed it (24 network cards, 32 configurations).
 *      cc -Wall -Isrc/amiga/gui -o /tmp/picklist_test tests/picklist_test.c && /tmp/picklist_test
 */
#include <stdio.h>
#include <string.h>
#include "picklist.h"
#include "config.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define STREQ(a, b) do { checks++; if (strcmp((a), (b))) { fails++; printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

int main(void)
{
	char out[100];
	const char *l[] = { "None", "Built-in", "uaenet.device", "Zeta", "alpha", "Beta", "beta2" };

	/* the threshold */
	CHECK(!pick_is_list(0)); CHECK(!pick_is_list(1)); CHECK(!pick_is_list(8)); CHECK(pick_is_list(9));
	CHECK(pick_is_list(24)); CHECK(pick_is_list(32));
	CHECK(MAX_CONFIGS > PICK_CYCLE_MAX);		/* the configuration list can become long */
	CHECK(PICK_LIST_MAX >= MAX_CONFIGS);		/* and the requester can show all of it */
	CHECK(PICK_LIST_MAX >= 24);			/* MAX_ETHERS in settings.h */

	CHECK(pick_clamp(-3, 5) == 0); CHECK(pick_clamp(2, 5) == 2); CHECK(pick_clamp(9, 5) == 4); CHECK(pick_clamp(3, 0) == 0);

	/* the stand-in text */
	pick_button_text(out, sizeof(out), "Default", 12, 40); STREQ(out, "Default (of 12)");
	pick_button_text(out, sizeof(out), "Built-in (uses your TCP/IP stack)", 24, 40);
	STREQ(out, "Built-in (uses your TCP/IP sta.. (of 24)"); CHECK(strlen(out) == 40);
	pick_button_text(out, sizeof(out), "Built-in (uses your TCP/IP stack)", 24, 54);
	STREQ(out, "Built-in (uses your TCP/IP stack) (of 24)");
	pick_button_text(out, sizeof(out), "Some long configuration name", 9, 22); CHECK(strlen(out) <= 22);
	CHECK(strstr(out, "(of 9)") != NULL); CHECK(strncmp(out, "Some", 4) == 0);
	pick_button_text(out, sizeof(out), "Some long configuration name", 9, 6); STREQ(out, "(of 9)"); /* no room: count alone, may exceed */
	pick_button_text(out, 12, "abcdefghijkl", 100, 80); CHECK(strlen(out) <= 11);
	pick_button_text(out, sizeof(out), "", 10, 40); STREQ(out, " (of 10)");

	/* the list window */
	CHECK(pick_rows(24, 480, 8) == 12);		/* a normal screen: 12 rows */
	CHECK(pick_rows(24, 200, 8) == 12);		/* 200*2/3/8 = 16 fit */
	CHECK(pick_rows(24, 128, 8) == 10);		/* 85/8 = 10 fit */
	CHECK(pick_rows(24, 40, 8) == PICK_ROWS_MIN);	/* tiny screen: still 4 rows */
	CHECK(pick_rows(9, 480, 8) == 9);
	CHECK(pick_rows(3, 480, 8) == 3);		/* never more rows than entries */
	CHECK(pick_rows(0, 480, 8) == 1);

	/* type-ahead */
	CHECK(pick_find_char(l, 7, 0, 'u') == 2);
	CHECK(pick_find_char(l, 7, 2, 'U') == 2);		/* wraps all the way round to itself */
	CHECK(pick_find_char(l, 7, 0, 'b') == 1 || pick_find_char(l, 7, 0, 'b') == 5);
	CHECK(pick_find_char(l, 7, 0, 'b') == 1);
	CHECK(pick_find_char(l, 7, 1, 'b') == 5);		/* next one with that letter */
	CHECK(pick_find_char(l, 7, 5, 'b') == 6);
	CHECK(pick_find_char(l, 7, 6, 'b') == 1);		/* wraps */
	CHECK(pick_find_char(l, 7, 0, 'q') == -1);
	CHECK(pick_find_char(l, 7, 0, 'z') == 3);

	printf("%d checks, %d failed\n", checks, fails);
	return fails ? 1 : 0;
}
