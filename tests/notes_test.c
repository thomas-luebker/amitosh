/* Host test: src/amiga/gui/notes.h, the lines of ENVARC:Amitosh_notes (notes shown once) */
#include <stdio.h>
#include "notes.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

int main(void)
{
	CHECK(!notes_has("", "copyback-68060"));
	CHECK(notes_has("copyback-68060", "copyback-68060"));
	CHECK(notes_has("copyback-68060\n", "copyback-68060"));
	CHECK(notes_has("ahi-mode-cafe0000\ncopyback-68060\n", "copyback-68060"));
	CHECK(notes_has("ahi-mode-cafe0000\r\ncopyback-68060 \r\n", "ahi-mode-cafe0000"));
	CHECK(notes_has("a\n\nb\n", "b"));
	/* whole lines only */
	CHECK(!notes_has("copyback-68060x\n", "copyback-68060"));
	CHECK(!notes_has("xcopyback-68060\n", "copyback-68060"));
	CHECK(!notes_has("copyback\n", "copyback-68060"));
	CHECK(!notes_has("ahi-mode-cafe0000\n", "ahi-mode-cafe000"));
	CHECK(!notes_has("anything\n", ""));
	puts(failed ? "notes_test: FAILED" : "notes_test: ok");
	return failed;
}
