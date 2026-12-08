/* Host test for the Display setting's pure part: src/amiga/gui/displaypref.c */
#include <stdio.h>
#include <string.h>
#include "displaypref.h"
#include "../src/amiga/gui/displaypref.c"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

/* parse then format must give the same pref string (the saved prefs stay as they were) */
static void same(const char *pref)
{
	struct display d;
	char out[40];
	display_parse(&d, pref);
	display_format(&d, out);
	if (strcmp(out, pref) != 0) {
		printf("FAIL: \"%s\" came back as \"%s\"\n", pref, out);
		failed = 1;
	}
}

int main(void)
{
	struct display d;
	char out[40];
	int w, h, i;

	/* every string the old cycle gadget could save, and the sizes of the new one */
	same("win/640/480");
	same("win/800/600/8");
	same("win/1024/768/16");
	same("win/1280/1024/32");
	same("win/640/480/16");
	same("scr/50051000/8");
	same("scr/50051000/16");
	same("scr/0004f000/32");
	same("pip/640/480");				/* kept as it is */
	same("something/else");
	same("win/9999/480");				/* out of range: kept, not mangled */
	same("win/1152/870/16");			/* a size we do not list */

	/* an old pref without depth: the emulator uses 8 bit for a screen */
	display_parse(&d, "scr/50051000");
	CHECK(d.kind == DISP_SCREEN && d.mode_id == 0x50051000UL && d.colours == COL_256);
	display_format(&d, out);
	CHECK(strcmp(out, "scr/50051000/8") == 0);

	/* an old window pref: black and white */
	display_parse(&d, "win/640/480");
	CHECK(d.kind == DISP_WINDOW && d.colours == COL_BW && d.size == 0);
	display_size(&d, &w, &h);
	CHECK(w == 640 && h == 480);

	/* empty prefs: the default window */
	display_parse(&d, "");
	display_format(&d, out);
	CHECK(strcmp(out, "win/640/480") == 0);

	/* the extra size entry */
	display_parse(&d, "win/1152/870/16");
	CHECK(d.size == DISP_SIZES && display_size_labels[DISP_SIZES] && strcmp(display_size_labels[DISP_SIZES], "1152 x 870") == 0);
	CHECK(display_size_labels[DISP_SIZES + 1] == NULL);
	display_parse(&d, "win/800/600/16");
	CHECK(d.size == 1 && display_size_labels[DISP_SIZES] == NULL);

	/* the lists are short */
	for (i = 0; display_size_labels[i]; i++) ;
	CHECK(i == DISP_SIZES);
	for (i = 0; display_colour_labels[i]; i++) ;
	CHECK(i == COL_COUNT);
	display_parse(&d, "pip/640/480");
	CHECK(d.kind == DISP_OTHER && display_kind_labels[2] && !display_kind_labels[3]);
	display_parse(&d, "win/640/480");
	CHECK(display_kind_labels[2] == NULL);

	/* switching to an own screen: gets the default mode, never black and white */
	display_parse(&d, "win/640/480");
	display_set_kind(&d, DISP_SCREEN, 0x50011000UL);
	CHECK(d.kind == DISP_SCREEN && d.mode_id == 0x50011000UL && d.colours == COL_THOUSANDS);
	display_format(&d, out);
	CHECK(strcmp(out, "scr/50011000/16") == 0);
	d.mode_id = 0x50051000UL;			/* the requester chose another one */
	display_set_kind(&d, DISP_WINDOW, 0x50011000UL);
	display_format(&d, out);
	CHECK(strcmp(out, "win/640/480/16") == 0);
	display_set_kind(&d, DISP_SCREEN, 0x50011000UL);
	display_format(&d, out);
	CHECK(strcmp(out, "scr/50051000/16") == 0);	/* the chosen mode is kept */

	puts(failed ? "displaypref_test: FAILED" : "displaypref_test: ok");
	return failed;
}
