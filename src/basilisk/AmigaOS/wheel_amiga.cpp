/*
 *  wheel_amiga.cpp - the mouse wheel scrolls Mac windows (pref "wheel", see wheel_amiga.h)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  One click on a scroll arrow, step by step, one per state each frame:
 *    WARP   the Mac's mouse goes to the arrow, the cursor stays where it is
 *    DOWN   button down; wait until the Mac has posted the mouseDown (MBState) and the
 *           program has taken it out of the event queue (it then tracks the click)
 *    UP     button up; wait until the mouseUp was posted and taken (TrackControl
 *           ends with it: one line scrolled); the next click, or
 *    back   the mouse goes back to where the user has it, the cursor follows again.
 *  The user's mouse moves wait until the clicks are done (a few frames); a button of
 *  the user stops the clicks at once.
 */

#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <string.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "adb.h"
#include "macos_util.h"
#include "wheel_logic.h"
#include "wheel_amiga.h"

extern "C" void hlog(const char *, ...);		// kprintf.c (processes only)
extern struct IntuitionBase *IntuitionBase;

#ifndef IDCMP_EXTENDEDMOUSE
#define IDCMP_EXTENDEDMOUSE 0x08000000
#endif

#define WHEEL_MAX_CLICKS 24		// clicks in one go (a fast spin of the wheel)
#define WHEEL_WAIT 30			// frames to wait for the Mac to take an event, at most
#define WHEEL_RAW_QUIET 50		// frames: raw wheel keys are ignored after IDCMP_EXTENDEDMOUSE

static bool on = false;
static int lines = 3;			// clicks (lines) per wheel step
static ULONG idcmp = 0;

static int pend_x = 0, pend_y = 0;	// wheel steps not yet started (+ = right/down)
static int user_x = 0, user_y = 0;	// the user's mouse moved to here during the clicks (Mac coordinates)
static bool user_moved = false;

enum { S_IDLE, S_WARP, S_DOWN, S_UP };
static int state = S_IDLE;
static int clicks = 0;			// still to do after the current one
static int vertical = 1, dir = 1;	// the run under way
static int tx = 0, ty = 0;		// the arrow
static int frames = 0;			// in the current state
static ULONG frame_no = 0, ext_frame = 0;
static bool ext_seen = false;
static int told = 0;			// log lines about failures (at most a few)
static ULONG runs = 0;
static int tries = 0;			// reads of the window list without an active window (start)

static hc_ui ui;			// 20 KB: static, the presenter's stack is not for this

// Mac memory, read only and validated (as hostctl_amiga.cpp)
static uint32_t mr8(void *, uint32_t a) { return ReadMacInt8(a); }
static uint32_t mr16(void *, uint32_t a) { return ReadMacInt16(a); }
static uint32_t mr32(void *, uint32_t a) { return ReadMacInt32(a); }
static int mvalid(void *, uint32_t a, uint32_t len)
{
	if (len > 0x10000)
		return 0;
	if (a + len <= 0x2000)
		return 1;
	if (a >= RAMBaseMac && a + len <= RAMBaseMac + RAMSize && a + len > a)
		return 1;
	return a >= ROMBaseMac && a + len <= ROMBaseMac + ROMSize && a + len > a;
}
static const hc_mem mac_mem = { mr8, mr16, mr32, mvalid, NULL };

void wheel_init(void)
{
	on = PrefsFindBool("wheel");
	lines = PrefsFindInt32("wheellines");
	if (lines < 1 || lines > 10)
		lines = 3;
	// Intuition V47 (AmigaOS 3.2) reports the wheel as IDCMP_EXTENDEDMOUSE
	idcmp = on && IntuitionBase && IntuitionBase->LibNode.lib_Version >= 47 ? IDCMP_EXTENDEDMOUSE : 0;
	hlog("INIT wheel: %s, %ld lines per step%s", on ? "scrolls Mac windows" : "off (pref wheel false)",
		(long)lines, idcmp ? ", IDCMP_EXTENDEDMOUSE (Intuition V47)" : "");
}

unsigned long wheel_idcmp(void)
{
	return idcmp;
}

// A source that never stops (the Amigo emulator sent about 60 wheel-down raw keys a
// second, with nobody at the wheel) would scroll the Mac for ever. More than
// WHEEL_NOISE steps a second for WHEEL_NOISE_SECS seconds in a row is not a hand:
// the wheel is ignored for the rest of the run.
#define WHEEL_NOISE 40
#define WHEEL_NOISE_SECS 3
static ULONG noise_sec = 0, noise_count = 0, noise_secs = 0;
static bool noisy = false;

static bool too_many(void)
{
	ULONG secs, micros;
	CurrentTime(&secs, &micros);
	if (secs != noise_sec) {
		noise_secs = (noise_count > WHEEL_NOISE && secs == noise_sec + 1) ? noise_secs + 1 : 0;
		noise_sec = secs;
		noise_count = 0;
		if (noise_secs >= WHEEL_NOISE_SECS && !noisy) {
			noisy = true;
			pend_x = pend_y = 0;
			hlog("WHEEL more than %ld wheel steps a second for %ld s: a stuck or noisy source, the wheel is "
				"ignored until Amitosh quits", (long)WHEEL_NOISE, (long)WHEEL_NOISE_SECS);
		}
	}
	noise_count++;
	return noisy;
}

static void add(int dx, int dy)
{
	if (!on || !HasMacStarted() || too_many())
		return;
	pend_x += dx;
	pend_y += dy;
	// a wheel spun far ahead of the Mac: forget what is too much
	if (pend_x > 8) pend_x = 8;
	if (pend_x < -8) pend_x = -8;
	if (pend_y > 8) pend_y = 8;
	if (pend_y < -8) pend_y = -8;
}

bool wheel_rawkey(unsigned code)
{
	const unsigned k = code & 0x7f;
	if (k < 0x7a || k > 0x7d)
		return false;
	static bool first = true;
	if (first) {
		first = false;
		hlog("WHEEL first wheel raw key $%02lx%s", (unsigned long)code, on ? "" : " (pref wheel is off: ignored)");
	}
	// only the press counts; the release (if the driver sends one) does nothing. With
	// IDCMP_EXTENDEDMOUSE the same step may come both ways: then the raw key is ignored
	if (!(code & 0x80) && !(ext_seen && frame_no - ext_frame < WHEEL_RAW_QUIET)) {
		switch (k) {
			case 0x7a: add(0, -1); break;	// NM_WHEEL_UP
			case 0x7b: add(0, 1); break;	// NM_WHEEL_DOWN
			case 0x7c: add(-1, 0); break;	// NM_WHEEL_LEFT
			case 0x7d: add(1, 0); break;	// NM_WHEEL_RIGHT
		}
	}
	return true;
}

void wheel_extended(int dx, int dy)
{
	if (!ext_seen)
		hlog("WHEEL first IDCMP_EXTENDEDMOUSE: wheel %ld,%ld (raw wheel keys are ignored for a second after each)",
			(long)dx, (long)dy);
	ext_seen = true;
	ext_frame = frame_no;
	add(dx > 0 ? 1 : dx < 0 ? -1 : 0, dy > 0 ? 1 : dy < 0 ? -1 : 0);
}

bool wheel_mouse(int x, int y)
{
	if (state == S_IDLE)
		return false;
	user_x = x;
	user_y = y;
	user_moved = true;
	return true;
}

bool wheel_busy(void)
{
	return state != S_IDLE || pend_x || pend_y;
}

// The mouse back to the user, the cursor follows again
static void finish(void)
{
	if (state == S_DOWN)
		ADBMouseUp(0);
	if (state != S_IDLE) {
		ADBMouseWarp(false, 0, 0);		// back to the position of the last ADBMouseMoved
		if (user_moved)
			ADBMouseMoved(user_x, user_y);
	}
	state = S_IDLE;
	clicks = 0;
	user_moved = false;
}

void wheel_button(void)
{
	pend_x = pend_y = 0;
	tries = 0;
	finish();
}

void wheel_stop(void)
{
	pend_x = pend_y = 0;
	tries = 0;
	finish();
}

// Is an event of this kind (1 mouseDown, 2 mouseUp) still in the Mac's event queue?
static bool queued(int what)
{
	uint32 e = ReadMacInt32(0x14c);		// EventQueue.qHead
	for (int n = 0; e && n < 40; n++) {
		if ((e & 1) || !mvalid(NULL, e, 22))
			return false;
		if ((int16)ReadMacInt16(e + 6) == what)	// evtQWhat
			return true;
		e = ReadMacInt32(e);			// qLink
	}
	return false;
}

// MBState: the button as the Mac last saw it (bit 7 clear = down). Set when the ADB
// interrupt has posted the event, before that the queue says nothing.
static bool button_down(void)
{
	return !(ReadMacInt8(0x172) & 0x80);
}

static const char *why(int r)
{
	switch (r) {
		case WL_NO_WINDOW: return "no active Mac window";
		case WL_NO_BAR: return "the active window has no scroll bar for this direction";
		case WL_COVERED: return "the scroll arrow is covered by another window";
		default: return "?";
	}
}

// Start the clicks for what is pending: vertical first.
// The window list in low memory belongs to the process that runs at this moment (the
// Process Manager switches it). In a background process's context no window is active:
// then the next frames try again, until the front application is current.
#define WHEEL_TRIES 40

static void start(void)
{
	const int is_vertical = pend_y != 0;
	const int steps = is_vertical ? pend_y : pend_x;
	const int d = steps < 0 ? -1 : 1;
	// where the Mac has the mouse now (Mouse, low memory): the window under it
	const int px = (int16)ReadMacInt16(0x832), py = (int16)ReadMacInt16(0x830);
	hc_ui_read(&mac_mem, &ui);
	const int r = wl_pick(&ui, px, py, is_vertical, d, &tx, &ty);
	if (r == WL_NO_WINDOW && ++tries < WHEEL_TRIES)
		return;				// next frame, maybe in the front application's context
	tries = 0;
	if (is_vertical)
		pend_y = 0;
	else
		pend_x = 0;
	vertical = is_vertical;
	dir = d;
	if (r != WL_OK) {
		if (told < 5) {
			told++;
			hlog("WHEEL %s at %ld,%ld in \"%s\" (%s): not scrolled%s", vertical ? "vertical" : "horizontal",
				(long)px, (long)py, ui.app, why(r), told == 5 ? " (no more of these lines)" : "");
		}
		return;
	}
	clicks = wl_clicks(steps, lines, WHEEL_MAX_CLICKS) - 1;
	if (runs++ < 3)
		hlog("WHEEL %ld step(s) %s in \"%s\": clicking the arrow at %ld,%ld (mouse at %ld,%ld)", (long)steps,
			vertical ? (dir < 0 ? "up" : "down") : (dir < 0 ? "left" : "right"), ui.app,
			(long)tx, (long)ty, (long)px, (long)py);
	ADBMouseWarp(true, tx, ty);
	state = S_WARP;
	frames = 0;
}

void wheel_tick(void)
{
	frame_no++;
	if (!on)
		return;
	frames++;
	switch (state) {
		case S_IDLE:
			if ((pend_x || pend_y) && HasMacStarted())
				start();
			break;

		case S_WARP:		// the position reached the Mac in the last interrupt
			ADBMouseDown(0);
			state = S_DOWN;
			frames = 0;
			break;

		case S_DOWN:		// up once the program has the mouseDown (TrackControl then runs)
			if ((button_down() && !queued(1)) || frames >= WHEEL_WAIT) {
				ADBMouseUp(0);
				state = S_UP;
				frames = 0;
			}
			break;

		case S_UP:		// TrackControl ends when it takes the mouseUp
			if ((!button_down() && !queued(2)) || frames >= WHEEL_WAIT) {
				// more steps the same way came in meanwhile: go on with them
				if (vertical && pend_y && (pend_y < 0) == (dir < 0)) {
					clicks += wl_clicks(pend_y, lines, WHEEL_MAX_CLICKS);
					pend_y = 0;
				} else if (!vertical && pend_x && (pend_x < 0) == (dir < 0)) {
					clicks += wl_clicks(pend_x, lines, WHEEL_MAX_CLICKS);
					pend_x = 0;
				}
				if (clicks > WHEEL_MAX_CLICKS)
					clicks = WHEEL_MAX_CLICKS;
				if (clicks > 0) {
					clicks--;
					ADBMouseDown(0);
					state = S_DOWN;
					frames = 0;
				} else
					finish();
			}
			break;
	}
}
