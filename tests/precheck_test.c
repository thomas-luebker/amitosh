/* Host test for the pure parts of the pre-start checks and configuration names.
   cc -I src/amiga/gui -o /tmp/precheck_test tests/precheck_test.c && /tmp/precheck_test */
#include <stdio.h>
#include <string.h>
#include "precheck.h"

static int failed;
static void name(const char *in, const char *want)
{
	char out[64];
	config_sanitize(in, out);
	if (strcmp(out, want)) {
		printf("FAIL: sanitize \"%s\" -> \"%s\", wanted \"%s\"\n", in, out, want);
		failed = 1;
	}
}
static void mem(int mb, unsigned long largest_mb, unsigned long free_mb, int want)
{
	char out[400];
	int got = precheck_memory(mb, largest_mb << 20, free_mb << 20, 1, out, sizeof(out));
	if (got != want) {
		printf("FAIL: %d MB, largest %lu, free %lu -> %d, wanted %d\n", mb, largest_mb, free_mb, got, want);
		failed = 1;
	}
}

int main(void)
{
	name("Mac8", "Mac8");
	name("  My Mac  ", "My Mac");
	name("a/b:c*d", "abcd");
	name("../../x", "x");
	name("Work_1-2", "Work_1-2");
	name("default", "Default");
	name("DEFAULT", "Default");
	name("", "");
	name("!!!", "");
	name("0123456789012345678901234567890123456789", "012345678901234567890123456789");
	name("12345678901234567890123456789 x", "12345678901234567890123456789");	/* cut at 30, trailing space dropped */

	mem(64, 100, 120, 0);		/* fits, 55 MB left */
	mem(64, 60, 120, 1);		/* largest block 60 < 65 */
	mem(64, 100, 68, 1);		/* leaves 3 MB */
	mem(64, 100, 69, 0);		/* leaves exactly 4 MB */
	mem(256, 100, 100, 1);
	puts(failed ? "precheck_test: FAILED" : "precheck_test: ok");
	return failed;
}
