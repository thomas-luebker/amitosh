/* Host test for src/basilisk/AmigaOS/wheel_logic.h: which scroll arrow a wheel step clicks.
   cc -Wall -o /tmp/wheel_test tests/wheel_test.c && /tmp/wheel_test */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/wheel_logic.h"

static int failed;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); failed = 1; } } while (0)

static hc_ui ui;

static int win(int top, int left, int bottom, int right, int visible, int active)
{
	hc_window *w = &ui.win[ui.nwin];
	w->r.top = top; w->r.left = left; w->r.bottom = bottom; w->r.right = right;
	w->visible = visible;
	w->active = active;
	return ui.nwin++;
}

static int ctl(int window, int top, int left, int bottom, int right)
{
	hc_control *k = &ui.ctl[ui.nctl];
	k->window = window;
	k->r.top = top; k->r.left = left; k->r.bottom = bottom; k->r.right = right;
	k->visible = 1;
	k->enabled = 1;
	k->min = 0;
	k->max = 100;
	return ui.nctl++;
}

/* A document window: content 40,10 - 340,410, scroll bars on the right and at the bottom
   (the standard layout: 16 wide, overlapping the frame by one pixel) */
static int doc(int dy, int active)
{
	int w = win(40 + dy, 10, 340 + dy, 410, 1, active);
	ctl(w, 39 + dy, 395, 326 + dy, 411);	/* vertical */
	ctl(w, 325 + dy, 9, 341 + dy, 396);	/* horizontal */
	strcpy(ui.ctl[ctl(w, 50 + dy, 20, 66 + dy, 100)].title, "OK");	/* a button: not a scroll bar */
	return w;
}

int main(void)
{
	int x, y, r;

	/* one active document window, pointer inside */
	memset(&ui, 0, sizeof(ui));
	doc(0, 1);
	r = wl_pick(&ui, 200, 200, 1, 1, &x, &y);
	CHECK(r == WL_OK && x == 403 && y == 317, "down arrow: r %d at %d,%d", r, x, y);
	r = wl_pick(&ui, 200, 200, 1, -1, &x, &y);
	CHECK(r == WL_OK && x == 403 && y == 47, "up arrow: r %d at %d,%d", r, x, y);
	r = wl_pick(&ui, 200, 200, 0, 1, &x, &y);
	CHECK(r == WL_OK && y == 333 && x == 387, "right arrow: r %d at %d,%d", r, x, y);
	r = wl_pick(&ui, 200, 200, 0, -1, &x, &y);
	CHECK(r == WL_OK && y == 333 && x == 17, "left arrow: r %d at %d,%d", r, x, y);

	/* pointer outside every window (desktop, menu bar): the active window scrolls */
	r = wl_pick(&ui, 600, 20, 1, 1, &x, &y);
	CHECK(r == WL_OK && x == 403, "outside: active window, r %d", r);

	/* the button is never taken for a scroll bar; a window with only buttons has none */
	memset(&ui, 0, sizeof(ui));
	ctl(win(40, 10, 200, 300, 1, 1), 150, 200, 170, 280);	/* 20 high: too thick */
	strcpy(ui.ctl[ctl(0, 120, 200, 136, 280)].title, "Cancel");	/* 16 high, titled */
	CHECK(wl_pick(&ui, 100, 100, 1, 1, &x, &y) == WL_NO_BAR, "no bar");
	CHECK(wl_pick(&ui, 100, 100, 0, 1, &x, &y) == WL_NO_BAR, "no horizontal bar");

	/* disabled or invisible bars do not count */
	memset(&ui, 0, sizeof(ui));
	doc(0, 1);
	ui.ctl[0].enabled = 0;
	CHECK(wl_pick(&ui, 200, 200, 1, 1, &x, &y) == WL_NO_BAR, "disabled bar");
	ui.ctl[0].enabled = 1;
	ui.ctl[0].visible = 0;
	CHECK(wl_pick(&ui, 200, 200, 1, 1, &x, &y) == WL_NO_BAR, "invisible bar");
	/* nothing to scroll: max <= min (Finder, negative values) */
	ui.ctl[0].visible = 1;
	ui.ctl[0].min = ui.ctl[0].max = -27;
	CHECK(wl_pick(&ui, 200, 200, 1, 1, &x, &y) == WL_NO_BAR, "max == min");
	ui.ctl[0].min = -27; ui.ctl[0].max = 188;
	CHECK(wl_pick(&ui, 200, 200, 1, 1, &x, &y) == WL_OK, "negative min");

	/* no window at all, or none active (a background application's list) */
	memset(&ui, 0, sizeof(ui));
	CHECK(wl_pick(&ui, 200, 200, 1, 1, &x, &y) == WL_NO_WINDOW, "no window");
	doc(0, 0);
	CHECK(wl_pick(&ui, 200, 200, 1, 1, &x, &y) == WL_NO_WINDOW, "no active window");

	/* pointer over an inactive window behind the active one: the active one scrolls,
	   never the one under the pointer (a click there would only activate it) */
	memset(&ui, 0, sizeof(ui));
	doc(0, 1);			/* window 0, active, in front */
	doc(400, 0);			/* window 1, below it, inactive */
	r = wl_pick(&ui, 200, 600, 1, 1, &x, &y);
	CHECK(r == WL_OK && y == 317, "inactive under pointer: the active window, r %d y %d", r, y);

	/* a floating palette in front covering the arrow: refuse */
	memset(&ui, 0, sizeof(ui));
	win(300, 380, 340, 420, 1, 1);	/* palette, active too (floating windows are hilited) */
	doc(0, 1);
	r = wl_pick(&ui, 200, 200, 1, 1, &x, &y);
	CHECK(r == WL_COVERED, "covered arrow: r %d", r);
	/* an invisible one does not cover */
	ui.win[0].visible = 0;
	CHECK(wl_pick(&ui, 200, 200, 1, 1, &x, &y) == WL_OK, "invisible palette");

	/* pointer inside a small active palette without bars: the palette has none */
	memset(&ui, 0, sizeof(ui));
	win(60, 600, 200, 700, 1, 1);
	doc(0, 1);
	CHECK(wl_pick(&ui, 650, 100, 1, 1, &x, &y) == WL_NO_BAR, "palette under the pointer has no bar");

	/* split view: two vertical bars, the one beside the pointer's row wins */
	memset(&ui, 0, sizeof(ui));
	{
		int w = win(40, 10, 640, 410, 1, 1);
		ctl(w, 39, 395, 330, 411);	/* upper pane */
		ctl(w, 340, 395, 626, 411);	/* lower pane */
	}
	r = wl_pick(&ui, 200, 500, 1, -1, &x, &y);
	CHECK(r == WL_OK && y == 348, "lower pane up arrow: r %d y %d", r, y);
	r = wl_pick(&ui, 200, 100, 1, 1, &x, &y);
	CHECK(r == WL_OK && y == 321, "upper pane down arrow: r %d y %d", r, y);

	/* clicks per wheel step */
	CHECK(wl_clicks(1, 3, 30) == 3, "1 step, 3 lines");
	CHECK(wl_clicks(-2, 3, 30) == 6, "2 steps up");
	CHECK(wl_clicks(50, 3, 30) == 30, "capped");
	CHECK(wl_clicks(2, 0, 30) == 2, "lines 0 counts as 1");

	if (!failed)
		printf("wheel_test: all passed\n");
	return failed;
}
