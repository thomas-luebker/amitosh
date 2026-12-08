/* cc -I src/amiga/gui -o /tmp/textwrap_test tests/textwrap_test.c && /tmp/textwrap_test */
#include <stdio.h>
#include <string.h>
#include "textwrap.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

static int longest(const char *s)
{
	int best = 0, col = 0;
	for (; *s; s++) {
		if (*s == '\n') col = 0; else if (++col > best) best = col;
	}
	return best;
}

int main(void)
{
	char out[400];
	const char *t = "The 68060 data cache is in copyback mode on a UAE-based emulator. Emulators based on UAE and "
		"some 68060 setups then run the Mac unreliably. Switch copyback off before starting Amitosh: type CPU "
		"NOCOPYBACK in a Shell.";
	text_wrap(t, out, sizeof(out), 60);
	CHECK(longest(out) <= 60);
	CHECK(strchr(out, '\n') != NULL);
	{	/* the text is the same apart from the breaks */
		char a[400], b[400]; int i, k = 0;
		for (i = 0; out[i]; i++) a[k++] = out[i] == '\n' ? ' ' : out[i];
		a[k] = 0; strcpy(b, t); CHECK(strcmp(a, b) == 0);
	}
	text_wrap("one\ntwo three", out, sizeof(out), 60);
	CHECK(strcmp(out, "one\ntwo three") == 0);
	text_wrap("averyveryverylongwordthatdoesnotfit and more", out, sizeof(out), 10);
	CHECK(strcmp(out, "averyveryverylongwordthatdoesnotfit\nand more") == 0);
	text_wrap("short", out, 4, 60);					/* always terminated, never overruns */
	CHECK(strlen(out) <= 3);
	puts(failed ? "textwrap_test: FAILED" : "textwrap_test: ok");
	return failed;
}
