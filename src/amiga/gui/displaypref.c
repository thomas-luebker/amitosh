/*
 *  displaypref.c - the Display setting, pure logic (see displaypref.h)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include <stdio.h>
#include <string.h>

#include "displaypref.h"

static const int size_table[DISP_SIZES][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 1024 } };
static char size_text[DISP_SIZES + 1][40];
static char kind_other_text[48];
static int extra_w, extra_h;

const char *display_kind_labels[4] = { "Window on Workbench", "Own screen", NULL, NULL };
const char *display_size_labels[DISP_SIZES + 2];
const char *display_colour_labels[COL_COUNT + 1] = {
	"Black and white", "256 colours", "Thousands of colours", "Millions of colours", NULL };

static void build_sizes(int extra)
{
	int i;
	for (i = 0; i < DISP_SIZES; i++) {
		sprintf(size_text[i], "%ld x %ld", (long)size_table[i][0], (long)size_table[i][1]);
		display_size_labels[i] = size_text[i];
	}
	display_size_labels[DISP_SIZES] = NULL;
	if (extra) {
		sprintf(size_text[DISP_SIZES], "%ld x %ld", (long)extra_w, (long)extra_h);
		display_size_labels[DISP_SIZES] = size_text[DISP_SIZES];
		display_size_labels[DISP_SIZES + 1] = NULL;
	}
}

static int colours_of(int bits)
{
	return bits == 8 ? COL_256 : bits == 16 ? COL_THOUSANDS : bits == 32 ? COL_MILLIONS : -1;
}

void display_parse(struct display *d, const char *screen)
{
	int w = 0, h = 0, bits = 0, n, i;
	unsigned long id = 0;
	long lw, lh, lb;

	memset(d, 0, sizeof(*d));
	d->kind = DISP_WINDOW;
	d->colours = COL_BW;
	d->mode_id = DISP_NO_MODE;
	extra_w = extra_h = 0;
	display_kind_labels[2] = NULL;
	if (!screen || !screen[0])
		screen = "win/640/480";

	lw = lh = lb = 0;
	if (strncmp(screen, "win/", 4) == 0 && (n = sscanf(screen, "win/%ld/%ld/%ld", &lw, &lh, &lb)) >= 2 &&
	    lw >= 64 && lh >= 64 && lw <= 4096 && lh <= 4096) {
		w = (int)lw; h = (int)lh; bits = n >= 3 ? (int)lb : 0;
		d->kind = DISP_WINDOW;
		d->colours = colours_of(bits) < 0 ? COL_BW : colours_of(bits);
		for (i = 0; i < DISP_SIZES; i++)
			if (size_table[i][0] == w && size_table[i][1] == h)
				break;
		d->size = i;
		if (i == DISP_SIZES) {
			extra_w = w; extra_h = h;
		}
	} else if (strncmp(screen, "scr/", 4) == 0 && (n = sscanf(screen, "scr/%lx/%ld", &id, &lb)) >= 1) {
		d->kind = DISP_SCREEN;
		d->mode_id = id;
		d->colours = n >= 2 && colours_of((int)lb) >= 0 ? colours_of((int)lb) : COL_256;
	} else {
		d->kind = DISP_OTHER;
		strncpy(d->raw, screen, sizeof(d->raw) - 1);
		sprintf(kind_other_text, "Other: %.30s", d->raw);
		display_kind_labels[2] = kind_other_text;
	}
	build_sizes(d->kind == DISP_WINDOW && d->size == DISP_SIZES);
}

void display_size(const struct display *d, int *w, int *h)
{
	if (d->size >= 0 && d->size < DISP_SIZES) {
		*w = size_table[d->size][0];
		*h = size_table[d->size][1];
	} else if (d->size == DISP_SIZES && extra_w) {
		*w = extra_w;
		*h = extra_h;
	} else {
		*w = 640;
		*h = 480;
	}
}

void display_format(const struct display *d, char *out)
{
	static const int bits[COL_COUNT] = { 0, 8, 16, 32 };
	int w, h, c = d->colours;

	if (c < 0 || c >= COL_COUNT)
		c = COL_BW;
	if (d->kind == DISP_OTHER) {
		strcpy(out, d->raw);
	} else if (d->kind == DISP_SCREEN) {
		sprintf(out, "scr/%08lx/%ld", d->mode_id, (long)(c == COL_BW ? 8 : bits[c]));
	} else {
		display_size(d, &w, &h);
		if (c == COL_BW)
			sprintf(out, "win/%ld/%ld", (long)w, (long)h);
		else
			sprintf(out, "win/%ld/%ld/%ld", (long)w, (long)h, (long)bits[c]);
	}
}

void display_set_kind(struct display *d, int kind, unsigned long default_mode)
{
	if (kind == d->kind)
		return;
	d->kind = kind;
	if (kind == DISP_SCREEN) {
		if (d->mode_id == DISP_NO_MODE)
			d->mode_id = default_mode;
		if (d->colours == COL_BW)
			d->colours = COL_THOUSANDS;
	}
}
