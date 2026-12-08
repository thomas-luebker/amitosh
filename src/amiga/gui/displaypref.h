/*
 *  displaypref.h - the Display setting as the preference windows edit it
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  The setting used to be one cycle gadget listing every window size, every
 *  graphics-card mode and every depth. On a machine with dozens of screen
 *  modes that list is too long for the cycle gadget to open. It is now four
 *  short choices: Window on Workbench / Own screen, the window size, the
 *  colours, and (own screen) one screen mode picked in the system's own
 *  screen mode requester.
 *
 *  This file is the pure part (no Amiga headers, host-tested). The pref string
 *  is the one the emulator reads (video_amiga.cpp):
 *    win/<w>/<h>          window, black and white
 *    win/<w>/<h>/<8|16|32>  window, colour
 *    scr/<hex mode id>/<8|16|32>   own screen (the depth may be missing: 8)
 *    anything else (pip/<w>/<h>, hand-edited)  kept as it is, DISP_OTHER
 */
#ifndef AMITOSH_DISPLAYPREF_H
#define AMITOSH_DISPLAYPREF_H

#ifdef __cplusplus
extern "C" {
#endif

enum { DISP_WINDOW = 0, DISP_SCREEN, DISP_OTHER };
enum { COL_BW = 0, COL_256, COL_THOUSANDS, COL_MILLIONS, COL_COUNT };

#define DISP_SIZES 4			/* window sizes in the list; one more entry holds a size we do not list */
#define DISP_NO_MODE 0xFFFFFFFFUL	/* no screen mode chosen */

struct display {
	int  kind;				/* DISP_WINDOW, DISP_SCREEN or DISP_OTHER (raw is kept) */
	int  size;				/* window: index into display_size_labels */
	int  colours;			/* COL_* */
	unsigned long mode_id;	/* own screen: the display mode ID, DISP_NO_MODE = none yet */
	char raw[32];			/* DISP_OTHER: the pref string, written back unchanged */
};

/* Labels for the cycle gadgets. They are rebuilt by display_parse (the kind list gets a
   third entry for DISP_OTHER, the size list a last one for a window size we do not list):
   take them after display_parse, and tell the gadget again. All are NULL terminated. */
extern const char *display_kind_labels[4];
extern const char *display_size_labels[DISP_SIZES + 2];
extern const char *display_colour_labels[COL_COUNT + 1];

/* Read a pref string into *d (also an empty or unknown one) */
void display_parse(struct display *d, const char *screen);
/* Change the kind of display. Going to an own screen starts from default_mode when no mode is
   chosen yet (the caller finds one: display_default_mode) and from thousands of colours when
   the colours were black and white (an own screen has no black and white) */
void display_set_kind(struct display *d, int kind, unsigned long default_mode);
/* The pref string for *d; out holds at least 32 characters */
void display_format(const struct display *d, char *out);
/* The window size of *d (from the list or the extra entry); 0 = fine */
void display_size(const struct display *d, int *w, int *h);

#ifdef __cplusplus
}
#endif
#endif
