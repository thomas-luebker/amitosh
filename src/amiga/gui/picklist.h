/*
 *  picklist.h - when a choice is too long for a cycle gadget (pure logic, host-tested)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  A cycle gadget (GadTools) or cycle popup (MUI) opens a list as tall as the choice
 *  has entries. On a screen that is not tall enough the list does not open at all
 *  (a tester with many graphics card modes could not open the Display cycle). The
 *  Network card and Configuration choices can grow the same way (24 and 32 entries).
 *  So with more than PICK_CYCLE_MAX entries both preference windows and the
 *  first-boot assistants show the current choice on a gadget that opens a list
 *  requester (ask_choice in settings.c: a listview with OK / Cancel) instead.
 *  The pref values are not touched: the choice is still an index into the same list.
 *
 *  Header only, valid C and C++; tests/picklist_test.c.
 */
#ifndef AMITOSH_PICKLIST_H
#define AMITOSH_PICKLIST_H

#include <string.h>

#define PICK_CYCLE_MAX 8		/* up to this many entries: a cycle gadget */
#define PICK_LIST_MAX 64		/* the list requester shows at most this many */
#define PICK_ROWS_MAX 12		/* visible rows of the list requester */
#define PICK_ROWS_MIN 4

/* 1: use the list requester */
static inline int pick_is_list(int count)
{
	return count > PICK_CYCLE_MAX;
}

static inline int pick_clamp(int active, int count)
{
	if (count <= 0)
		return 0;
	return active < 0 ? 0 : active >= count ? count - 1 : active;
}

/* The text on the gadget that stands in for the cycle: "<label> (of N)". The label is cut
   with ".." so that the whole text is at most maxchars characters (and outsize - 1). */
static inline void pick_button_text(char *out, int outsize, const char *label, int count, int maxchars)
{
	char tail[24];
	int n, tl, room, ll;
	if (outsize <= 0)
		return;
	/* the tail is built by hand: this runtime's sprintf is not trusted with %d */
	{
		char digits[12];
		int c = count < 0 ? 0 : count, k = 0, i;
		do { digits[k++] = (char)('0' + c % 10); c /= 10; } while (c && k < 11);
		strcpy(tail, " (of ");
		n = (int)strlen(tail);
		for (i = k - 1; i >= 0; i--)
			tail[n++] = digits[i];
		tail[n++] = ')';
		tail[n] = 0;
	}
	tl = (int)strlen(tail);
	if (maxchars > outsize - 1)
		maxchars = outsize - 1;
	room = maxchars - tl;
	ll = (int)strlen(label);
	if (room < 3) {			/* no room for a label: the count alone, without the leading space */
		strncpy(out, tail + 1, (size_t)(outsize - 1));
		out[outsize - 1] = 0;
		return;
	}
	if (ll > room) {
		memcpy(out, label, (size_t)(room - 2));
		out[room - 2] = '.';
		out[room - 1] = '.';
		out[room] = 0;
	} else {
		memcpy(out, label, (size_t)ll);
		out[ll] = 0;
	}
	strcat(out, tail);
}

/* Visible rows of the list requester: the entries, at most PICK_ROWS_MAX, at most two thirds
   of the screen height, at least PICK_ROWS_MIN (or fewer when the list has fewer) */
static inline int pick_rows(int count, int screen_h, int row_h)
{
	int fit, rows = count;
	if (count <= 0)
		return 1;
	if (row_h < 1)
		row_h = 8;
	fit = (screen_h * 2 / 3) / row_h;
	if (rows > PICK_ROWS_MAX)
		rows = PICK_ROWS_MAX;
	if (rows > fit)
		rows = fit;
	if (rows < PICK_ROWS_MIN)
		rows = PICK_ROWS_MIN;
	if (rows > count)
		rows = count;
	return rows;
}

/* Type-ahead in the list: the first entry at or after start whose label begins with the
   character c (case-insensitive), wrapping round; -1 = none */
static inline int pick_find_char(const char **labels, int count, int start, int c)
{
	int i, k;
	if (c >= 'A' && c <= 'Z')
		c += 32;
	for (k = 1; k <= count; k++) {
		int ch;
		i = (start + k) % count;
		ch = (unsigned char)labels[i][0];
		if (ch >= 'A' && ch <= 'Z')
			ch += 32;
		if (ch == c)
			return i;
	}
	return -1;
}

#endif
