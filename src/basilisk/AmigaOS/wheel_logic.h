/*
 *  wheel_logic.h - mouse wheel scrolling for Mac programs: the pure part
 *
 *  Mac OS 7.5 to 8.1 knows no mouse wheel (8.6 was the first with any). Amitosh
 *  scrolls by clicking a scroll arrow of the Mac window for each step of the wheel:
 *  every program that has standard scroll bars (Control Manager) then scrolls by
 *  itself, the way a user's click would. This header picks the window, the scroll
 *  bar and the point of the arrow from the window list read out of Mac memory
 *  (hostctl.h, hc_ui_read). No AmigaOS and no Mac memory access, so tests/wheel_test.c
 *  runs it with the host compiler (C subset only).
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#ifndef WHEEL_LOGIC_H
#define WHEEL_LOGIC_H

#include "hostctl.h"

/* A scroll bar is a control without a title, this narrow (the standard one is 16 pixels;
   Appearance draws 15 or 16) and at least this long. Buttons have titles. */
#define WL_BAR_MIN 13
#define WL_BAR_MAX 18
#define WL_BAR_LEN 40

enum { WL_OK = 0, WL_NO_WINDOW, WL_NO_BAR, WL_COVERED };

static int wl_inside(const hc_rect *r, int x, int y)
{
	return x >= r->left && x < r->right && y >= r->top && y < r->bottom;
}

/* Is control k a usable scroll bar of the wanted direction? vertical: 1 = up/down */
static int wl_is_bar(const hc_control *k, int vertical)
{
	int w = k->r.right - k->r.left, h = k->r.bottom - k->r.top;
	/* max <= min: nothing to scroll (the Finder leaves such a bar active but empty) */
	if (!k->visible || !k->enabled || k->title[0] || k->max <= k->min)
		return 0;
	if (vertical)
		return w >= WL_BAR_MIN && w <= WL_BAR_MAX && h >= WL_BAR_LEN && h >= 3 * w;
	return h >= WL_BAR_MIN && h <= WL_BAR_MAX && w >= WL_BAR_LEN && w >= 3 * h;
}

static int wl_abs(int v)
{
	return v < 0 ? -v : v;
}

/*
 *  The window a wheel step at (px, py) scrolls: the window under the pointer if it is
 *  the active one, else the active window (a click into an inactive window would only
 *  bring it to the front). Mac windows are listed front to back. -1 = none.
 */
static int wl_window(const hc_ui *ui, int px, int py)
{
	int i, active = -1, under = -1;
	for (i = 0; i < ui->nwin; i++) {
		const hc_window *w = &ui->win[i];
		if (!w->visible)
			continue;
		if (under < 0 && wl_inside(&w->r, px, py))
			under = i;
		if (active < 0 && w->active)
			active = i;
	}
	return under >= 0 && ui->win[under].active ? under : active;
}

/*
 *  Where to click for one step: the arrow of the scroll bar of the chosen window.
 *  vertical 1: up (dir < 0) or down (dir > 0); vertical 0: left (dir < 0) or right.
 *  With several bars (split views) the one nearest to the pointer that spans its row
 *  (or column) wins. *x, *y get the point in global (screen) coordinates.
 */
static int wl_pick(const hc_ui *ui, int px, int py, int vertical, int dir, int *x, int *y)
{
	int win = wl_window(ui, px, py), best = -1, best_score = 0, i;
	if (win < 0)
		return WL_NO_WINDOW;
	for (i = 0; i < ui->nctl; i++) {
		const hc_control *k = &ui->ctl[i];
		int score;
		if (k->window != win || !wl_is_bar(k, vertical))
			continue;
		if (vertical)
			score = (py >= k->r.top && py < k->r.bottom ? 0 : 100000) + wl_abs((k->r.left + k->r.right) / 2 - px);
		else
			score = (px >= k->r.left && px < k->r.right ? 0 : 100000) + wl_abs((k->r.top + k->r.bottom) / 2 - py);
		if (best < 0 || score < best_score) {
			best = i;
			best_score = score;
		}
	}
	if (best < 0)
		return WL_NO_BAR;
	{
		const hc_rect *r = &ui->ctl[best].r;
		if (vertical) {
			int half = (r->right - r->left) / 2;
			*x = (r->left + r->right) / 2;
			*y = dir < 0 ? r->top + half : r->bottom - 1 - half;
		} else {
			int half = (r->bottom - r->top) / 2;
			*y = (r->top + r->bottom) / 2;
			*x = dir < 0 ? r->left + half : r->right - 1 - half;
		}
	}
	/* a window in front of the chosen one (a floating palette) must not be hit */
	for (i = 0; i < win; i++)
		if (ui->win[i].visible && wl_inside(&ui->win[i].r, *x, *y))
			return WL_COVERED;
	return WL_OK;
}

/* Clicks for a number of wheel steps: lines per step, at most max in one go */
static int wl_clicks(int steps, int lines, int max)
{
	long n = (long)wl_abs(steps) * (lines < 1 ? 1 : lines);
	return n > max ? max : (int)n;
}

#endif
