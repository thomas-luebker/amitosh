/* Host test for the pure parts of the first-boot assistant.
   cc -I src/amiga/gui -o /tmp/assistant_test tests/assistant_test.c && /tmp/assistant_test */
#include <stdio.h>
#include "assistant.h"

static const int sizes[6] = { 8, 16, 32, 64, 128, 256 };

static int failed;
static void check(unsigned long free_mb, int want)
{
	int got = memory_suggest(free_mb * 1024UL * 1024UL, sizes, 6);
	if (got != want) {
		printf("FAIL: %lu MB free -> index %d, wanted %d\n", free_mb, got, want);
		failed = 1;
	}
}

int main(void)
{
	check(0, 0);		/* no Fast RAM: the minimum, 8 MB */
	check(16, 0);		/* a quarter is 4 MB: still 8 MB */
	check(64, 1);		/* 16 MB */
	check(130, 2);		/* 32 MB quarter -> 32 */
	check(260, 3);		/* quarter 65 -> 64 MB */
	check(512, 4);		/* 128 MB */
	check(4000, 5);		/* capped at 256 MB */
	if (!assistant_shared_is_builtin("WORK:") || !assistant_shared_is_builtin("work:") || !assistant_shared_is_builtin("*") || assistant_shared_is_builtin("**") ||
	    assistant_shared_is_builtin("Work:Shared") || assistant_shared_is_builtin("") ||
	    assistant_shared_is_builtin("WORK:x") || assistant_shared_is_builtin("WOR")) {
		puts("FAIL: assistant_shared_is_builtin");
		failed = 1;
	}
	puts(failed ? "assistant_test: FAILED" : "assistant_test: ok");
	return failed;
}
