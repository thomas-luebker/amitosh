/*
 *  video_amiga.cpp - Video/graphics emulation, AmigaOS specific stuff
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include <exec/types.h>
#include <intuition/intuition.h>
#include <graphics/rastport.h>
#include <graphics/gfx.h>
#include <graphics/modeid.h>
#include <cybergraphics/cybergraphics.h>
#include <dos/dostags.h>
#include <devices/timer.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#if HAVE_P96API
#include <proto/Picasso96.h>
#endif
#include <proto/cybergraphics.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#if HAVE_P96API
#include <inline/Picasso96.h>
#else
extern struct Library *P96Base;	// opened in main_amiga.cpp
#endif
#include <inline/cybergraphics.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "adb.h"
#include "prefs.h"
#include "user_strings.h"
#ifdef AMITOSH_TRACE
extern "C" void kprintf(const char *, ...);
#endif
#include "video.h"
#include "agent.h"
#include "appdrop_amiga.h"
#include "video_logic.h"
#include "video_direct.h"
#include <proto/timer.h>
#include <inline/timer.h>

#define DEBUG 0
#include "debug.h"

extern "C" volatile uint32 FlushCounts[];	// main_amiga.cpp
extern "C" volatile uint32 FlineMacCount, FlineMacPC;	// main_amiga.cpp, asm_support.asm
extern "C" volatile uint32 Abs4Count, Abs4Last;		// main_amiga.cpp (abs4_guard.h)
extern uint32 aline_traps(void);			// main_amiga.cpp
extern void TickHeartbeat(void);			// main_amiga.cpp
extern void SuperHeartbeat(void);			// super_amiga.cpp

// Pref "directvideo" (docs/SUPERVISOR.md port 3). Off: every path as before.
static bool direct_video = false;
// Presenter work since the last heartbeat
static ULONG stat_bands, stat_pixels, stat_locked, stat_api, stat_eclocks, stat_frames, stat_efreq;


// Supported video modes
static vector<video_mode> VideoModes;

// Display types
enum {
	DISPLAY_WINDOW,
	DISPLAY_PIP,
	DISPLAY_SCREEN_P96,
	DISPLAY_SCREEN_CGFX
};

// Global variables
static int32 frame_skip;
static UWORD *null_pointer = NULL;			// Blank mouse pointer data
static UWORD *current_pointer = (UWORD *)-1;		// Currently visible mouse pointer data
static struct Process *periodic_proc = NULL;		// Periodic process

extern struct Task *MainTask;				// Pointer to main task (from main_amiga.cpp)


// Amiga -> Mac raw keycode translation table
static const uint8 keycode2mac[0x80] = {
	0x0a, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1a,	//   `   1   2   3   4   5   6   7
	0x1c, 0x19, 0x1d, 0x1b, 0x18, 0x2a, 0xff, 0x52,	//   8   9   0   -   =   \ inv   0
	0x0c, 0x0d, 0x0e, 0x0f, 0x11, 0x10, 0x20, 0x22,	//   Q   W   E   R   T   Y   U   I
	0x1f, 0x23, 0x21, 0x1e, 0xff, 0x53, 0x54, 0x55,	//   O   P   [   ] inv   1   2   3
	0x00, 0x01, 0x02, 0x03, 0x05, 0x04, 0x26, 0x28,	//   A   S   D   F   G   H   J   K
	0x25, 0x29, 0x27, 0x2a, 0xff, 0x56, 0x57, 0x58,	//   L   ;   '   # inv   4   5   6
	0x32, 0x06, 0x07, 0x08, 0x09, 0x0b, 0x2d, 0x2e,	//   <   Z   X   C   V   B   N   M
	0x2b, 0x2f, 0x2c, 0xff, 0x41, 0x59, 0x5b, 0x5c,	//   ,   .   / inv   .   7   8   9
	0x31, 0x33, 0x30, 0x4c, 0x24, 0x35, 0x75, 0xff,	// SPC BSP TAB ENT RET ESC DEL inv
	0xff, 0xff, 0x4e, 0xff, 0x3e, 0x3d, 0x3c, 0x3b,	// inv inv   - inv CUP CDN CRT CLF
	0x7a, 0x78, 0x63, 0x76, 0x60, 0x61, 0x62, 0x64,	//  F1  F2  F3  F4  F5  F6  F7  F8
	0x65, 0x6d, 0x47, 0x51, 0x4b, 0x43, 0x45, 0x72,	//  F9 F10   (   )   /   *   + HLP
	0x38, 0x38, 0x39, 0x36, 0x3a, 0x3a, 0x37, 0x37,	// SHL SHR CAP CTL ALL ALR AML AMR
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,	// inv inv inv inv inv inv inv inv
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,	// inv inv inv inv inv inv inv inv
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff	// inv inv inv inv inv inv inv inv
};


static bool depth_switch_active = false;	// the Mac may change colour depth (pref depthswitch, chunky displays only)
static bool res_switch_active = false;		// ... and the resolution (pref resswitch)
// Set by the first click or key press in the Mac. Until then no change of size is
// accepted: at start-up Mac OS (Display Manager) puts back the size it had last
// time, and every start must come up in the size of the preferences. A depth it
// remembers is accepted: when refused, Mac OS drew in that depth regardless
// (garbled picture, seen on the guest).
static volatile bool mac_user_acted = false;
static bool prism_rtg = false;			// cybergraphics.library is PrismRTG's

class Amiga_monitor_desc : public monitor_desc {
public:
	Amiga_monitor_desc(const vector<video_mode> &available_modes, video_depth default_depth, uint32 default_id, int default_display_type) 
		:  monitor_desc(available_modes, default_depth, default_id), display_type(default_display_type), depth_switch(depth_switch_active) {};
	~Amiga_monitor_desc() {};

	virtual bool switch_to_current_mode(void);
	virtual void set_palette(uint8 *pal, int num);

	bool video_open(void);
	void video_close(void);

	// Bytes the largest depth of this resolution needs (fixed buffer size)
	unsigned long max_buffer_bytes(void) const;
	// The card's row bytes for a direct screen. Only at VideoInit (before the
	// slot ROM is built) and only with a single offered mode.
	bool adopt_row_bytes(uint32 bytes_per_row);
public:
	int display_type;		// See enum above
	uint32 shown_x, shown_y;	// size of the mode last accepted
	bool depth_switch;		// The Mac may change depth: always the chunky presenter, one fixed frame buffer
};


/*
 *  Display "driver" classes
 */

class driver_base {
public:
	driver_base(Amiga_monitor_desc &m);
	virtual ~driver_base();

	virtual void set_palette(uint8 *pal, int num) {};
	virtual bool set_mode(const video_mode &m) { return false; }	// Mac changed depth/size: only the chunky presenter can
	virtual void adopt_mode(struct MsgPort *port) {}		// presenter process: apply it
	virtual void redraw() {}	// the window was damaged: paint everything again
	virtual bool can_ask() { return true; }	// may a requester be opened on top of this display?
	virtual struct BitMap *get_bitmap() { return NULL; };
	virtual void present() {};	// Convert and show the Mac frame buffer (chunky drivers)
	virtual bool needs_timer() { return get_bitmap() != NULL; }	// Needs the 60 Hz refresh tick
	virtual ULONG extra_idcmp() { return 0; }
	virtual void check() {}		// presenter process, once per heartbeat
public:
	Amiga_monitor_desc &monitor;	// Associated video monitor
	const video_mode &mode;		// Video mode handled by the driver
	BOOL init_ok;			// Initialization succeeded (we can't use exceptions because of -fomit-frame-pointer)
	struct Window *the_win;
};


class driver_window : public driver_base {
public:
	driver_window(Amiga_monitor_desc &m, int width, int height);
	~driver_window();

	struct BitMap *get_bitmap() { return the_bitmap; };
	// no requester on an own screen (see driver_chunky::can_ask)
	bool can_ask() { return own == NULL; }

private:
	LONG black_pen, white_pen;
	struct BitMap *the_bitmap;
	struct Screen *own;		// Workbench too small for the window: our screen
};

#if HAVE_P96API
class driver_pip : public driver_base {
public:
	driver_pip(Amiga_monitor_desc &m, int width, int height);
	~driver_pip();

	struct BitMap *get_bitmap() { return the_bitmap; };

private:
	struct BitMap *the_bitmap;
};

class driver_screen_p96 : public driver_base {
public:
	driver_screen_p96(Amiga_monitor_desc &m, ULONG mode_id);
	~driver_screen_p96();

	void set_palette(uint8 *pal, int num);

private:
	struct Screen *the_screen;
};

#endif // HAVE_P96API

class driver_screen_cgfx : public driver_base {
public:
	// soft (directvideo): take the card's row bytes, and on failure only log
	// why, so that the caller can fall back to the presenter
	driver_screen_cgfx(Amiga_monitor_desc &m, ULONG mode_id, bool soft_fail = false);
	~driver_screen_cgfx();

	// With directvideo the timer runs although nothing is copied: the
	// heartbeat and deferred log lines hang on it
	bool needs_timer() { return soft; }
	void check();

	void set_palette(uint8 *pal, int num);
	// The Mac draws straight into this screen's video memory, past the layers:
	// it would paint over a requester
	bool can_ask() { return false; }

private:
	struct Screen *the_screen;
	APTR pin;				// PrismRTG: bitmap lock held for the whole run
	bool soft;
	ULONG base;				// the address the Mac draws to
	void fail(ULONG message);
};


/*
 *  Chunky presenter: the Mac draws into a frame buffer in Fast RAM in its own
 *  pixel format (8 bit indexed, 15 bit xRGB, 32 bit xRGB, all big endian) and
 *  the changed bands are converted and written to a Workbench window or an
 *  exclusive RTG screen of any pixel format. This is the "graphics card" the
 *  Mac sees; it does not depend on what the Amiga card stores in video memory.
 */
class driver_chunky : public driver_base {
public:
	driver_chunky(Amiga_monitor_desc &m, ULONG screen_mode_id);	// 0 = Workbench window
	~driver_chunky();

	void set_palette(uint8 *pal, int num);
	void present();
	bool set_mode(const video_mode &m);
	void adopt_mode(struct MsgPort *port);
	bool needs_timer() { return true; }
	void redraw() { force = true; }
	// The presenter repaints only what changed, so a window must be told when a
	// part of it was uncovered
	ULONG extra_idcmp() { return screen_id ? 0 : IDCMP_REFRESHWINDOW; }
	// On an own screen the guest hung at the click after a requester was closed:
	// no requester there, the quit is immediate
	bool can_ask() { return screen_id == 0; }

private:
	bool open_display(ULONG w, ULONG h, int pos_x, int pos_y, struct Screen **scr, struct Window **win);
	ULONG screen_id;			// 0 = Workbench window
	ULONG win_w, win_h;			// size of the open window (Mac size unless a reopen failed)
	void visible(ULONG &w, ULONG &h);	// the part of the frame the window can show
	ULONG max_width;			// widest resolution offered (size of tmp)
	struct Screen *the_screen;
	UBYTE *buf, *shadow;
	ULONG *tmp;
	ULONG buf_bytes;			// size of buf and shadow: the largest depth offered
	ULONG width, height;		// size in use by present()
	ULONG bpr;				// row bytes in use by present()
	ULONG cur_depth;			// depth code in use by present()
	// A mode change is requested from the Mac's driver call (emulation task):
	// set_mode() makes req_seq odd, fills req_* and makes it even again. The
	// tick process adopts it between two frames (adopt_mode), so a frame is
	// never converted with half of the old and half of the new geometry, and
	// no window or screen is ever opened from inside the Mac's driver call.
	volatile ULONG req_seq, req_depth, req_bpr, req_w, req_h;
	ULONG done_seq;
	ULONG palette[256];
	bool force;
	int left, top;

	// directvideo
	bool cheap;
	ULONG phase;			// which rows the change detection looks at
	ULONG lut[256];			// palette in the card's pixel format
	int lut_fmt;
	bool told_fmt;
	void present_cheap();
	void show(ULONG y, ULONG rows, ULONG x0, ULONG x1);
	bool show_locked(ULONG y, ULONG rows, ULONG x0, ULONG x1);
};

#ifdef AMITOSH_VIDLOG
extern "C" void kprintf(const char *, ...);
extern "C" void vlog(const char *, ...);
extern "C" void kvlog(const char *, ...);
#define STEP(n) kprintf("CHUNKY step %ld\n", (long)(n))
#define XSTEP(n) kvlog("VCLOSE step %ld\n", (long)(n))
#else
#define STEP(n) do {} while (0)
#define XSTEP(n) do {} while (0)
#endif

static driver_base *drv = NULL;	// Pointer to currently used driver object

// Diagnostics for the unexplained hang at a click after an own screen was
// reopened: log the next clicks around their delivery, then a few seconds of
// life signs. PRESENTER lines also go to the log file on disk.
static int watch_clicks = 0, watch_after = 0, watch_ticks = 0;

// Tester log (kprintf.c / pref log). Only from the presenter process or from
// VideoInit before the stack swap, never from Mac context.
extern "C" void hlog(const char *, ...);
// Window on an own (private, exclusive) screen while one is in front; the alert requesters open on
// its screen instead of the hidden Workbench (see main_amiga.cpp, ErrorAlert). NULL otherwise.
struct Window *amitosh_alert_win = NULL;
extern "C" int hlog_enabled(void);
extern "C" void hlog_disk_block(int on);
extern "C" void hlog_flush_deferred(void);
#include "curop.h"
#include "profile_amiga.h"
extern struct Task *MainTask;					// main_amiga.cpp
extern uint16 EmulatedSR;
extern void RequestQuit(void);					// main_amiga.cpp: same as Ctrl-C
extern void ChipListCheck(const char *when);	// main_amiga.cpp
extern volatile ULONG idle_waiting, idle_sleeps;	// timer_amiga.cpp
extern volatile ULONG tick_beats;				// main_amiga.cpp



// Prototypes
static void periodic_func(void);
static void quit_requester_close(void);
static void add_mode(uint32 width, uint32 height, uint32 resolution_id, uint32 bytes_per_row, video_depth depth);
static void add_modes(uint32 width, uint32 height, video_depth depth, bool screen = false);
static void add_depth_modes(uint32 width, uint32 height, unsigned depth_mask, uint32 id);
static void add_switch_modes(uint32 width, uint32 height, video_depth depth, bool screen);
static bool window_room(uint32 &w, uint32 &h);
static int screen_bits(struct Screen *scr);
static ULONG find_mode_for_depth(uint32 width, uint32 height, uint32 depth);
static ULONG preferred_mode_id = INVALID_ID;	// the mode the user picked
static ULONG bits_from_depth(video_depth depth);
static bool is_valid_modeid(int display_type, ULONG mode_id);
#if HAVE_P96API
static bool check_modeid_p96(ULONG mode_id);
#endif
static bool check_modeid_cgfx(ULONG mode_id);
static ULONG find_truecolour_mode(uint32 width, uint32 height);
static bool screen_mode_available(uint32 width, uint32 height, video_depth depth);
static ULONG find_exact_mode(uint32 width, uint32 height, video_depth depth);
static ULONG *tab15 = NULL;	// 15 bit Mac pixel -> 0x00RRGGBB


/*
 *  Initialization
 */


bool VideoInit(bool classic)
{
	video_depth default_depth = VDEPTH_1BIT;
	int default_width, default_height;
	int default_display_type = DISPLAY_WINDOW;
	int window_width, window_height;			// width and height for window display
	int window_depth = 1;				// 1 = black and white, 8, 16 or 32 = colour
	int screen_depth = 8;				// depth of the screen display: 8, 16 or 32
	ULONG screen_mode_id;				// mode ID for screen display

	// Allocate blank mouse pointer data
	null_pointer = (UWORD *)AllocMem(12, MEMF_PUBLIC | MEMF_CHIP | MEMF_CLEAR);
	if (null_pointer == NULL) {
		ErrorAlert(STR_NO_MEM_ERR);
		return false;
	}

	direct_video = PrefsFindBool("directvideo");

	// Read frame skip prefs
	frame_skip = PrefsFindInt32("frameskip");
	if (frame_skip == 0)
		frame_skip = 1;

	// PrismRTG: its cybergraphics.library says "Prism" in its IdString
	prism_rtg = CyberGfxBase && vl_is_prism((const char *)CyberGfxBase->lib_IdString);

	// Colour depth switching from the Monitors control panel. Only chunky
	// displays can do it (the depth is then a property of the presenter, the
	// Amiga window or screen stays as it is); it needs cybergraphics.library.
	bool want_switch = !classic && CyberGfxBase && PrefsFindBool("modeswitch");
	depth_switch_active = false;
	res_switch_active = want_switch && PrefsFindBool("resswitch");
	VideoModes.clear();

	// Get screen mode from preferences
	const char *mode_str;
	if (classic)
		mode_str = "win/512/342";
	else
		mode_str = PrefsFindString("screen");

	default_width = window_width = 512;
	default_height = window_height = 384;

	if (mode_str) {
		// %ld into longs: this runtime's %d is 16 bits wide (it garbled labels on a tester's machine)
		long pw = 0, ph = 0, pd = (long)window_depth, pd2 = (long)screen_depth;
		if (sscanf(mode_str, "win/%ld/%ld/%ld", &pw, &ph, &pd) >= 2) {
			window_width = (int)pw; window_height = (int)ph; window_depth = (int)pd;
			default_display_type = DISPLAY_WINDOW;
		}
#if HAVE_P96API
		else if (sscanf(mode_str, "pip/%ld/%ld", &pw, &ph) == 2 && (window_width = (int)pw, window_height = (int)ph, true) && P96Base && !prism_rtg)	// PrismRTG's PIP window stays empty (seen by ShapeShifter 3.21)
			default_display_type = DISPLAY_PIP;
#endif
		else if (sscanf(mode_str, "scr/%08lx/%ld", &screen_mode_id, &pd2) >= 1 && (screen_depth = (int)pd2, true) && (CyberGfxBase || P96Base)) {
#if HAVE_P96API
			if (P96Base && p96GetModeIDAttr(screen_mode_id, P96IDA_ISP96))
				default_display_type = DISPLAY_SCREEN_P96;
			else
#endif
			if (CyberGfxBase && IsCyberModeID(screen_mode_id))
				default_display_type = DISPLAY_SCREEN_CGFX;
			else {
				ErrorAlert(STR_NO_P96_MODE_ERR);
				return false;
			}
		}
	}

	D(bug("default_display_type %ld, window_width %ld, window_height %ld\n", (long)default_display_type, (long)window_width, (long)window_height));

	// A colour window on a Workbench where no Mac size fits (a 640x256 PAL Workbench):
	// Intuition would shrink the window and only the top left part of the Mac would be
	// seen. Take an own true colour RTG screen of the window size (or 640x480) instead.
	if (default_display_type == DISPLAY_WINDOW && !classic && window_depth != 1 && CyberGfxBase) {
		uint32 room_w, room_h;
		unsigned w = window_width, h = window_height;
		if (window_room(room_w, room_h) && (w > room_w || h > room_h) && !vl_clamp_window(&w, &h, room_w, room_h)) {
			ULONG id = find_truecolour_mode(window_width, window_height);
			if (id == INVALID_ID)
				id = find_truecolour_mode(640, 480);
			if (id != INVALID_ID) {
				hlog("VIDEO no Mac size fits the Workbench screen (room %ldx%ld): own screen %08lx, %ldx%ld",
					(long)room_w, (long)room_h, (long)id,
					(long)GetCyberIDAttr(CYBRIDATTR_WIDTH, id), (long)GetCyberIDAttr(CYBRIDATTR_HEIGHT, id));
				default_display_type = DISPLAY_SCREEN_CGFX;
				screen_mode_id = id;
				screen_depth = window_depth;
			} else
				hlog("VIDEO no Mac size fits the Workbench screen (room %ldx%ld) and no true colour screen mode: "
					"the window shows the top left part", (long)room_w, (long)room_h);
		}
	}

	// Construct list of supported modes
	switch (default_display_type) {
		case DISPLAY_WINDOW:
			// A window larger than the Workbench screen would not open at all
			if (!classic) {
				uint32 room_w, room_h;
				unsigned w = window_width, h = window_height;
				if (window_room(room_w, room_h) && vl_clamp_window(&w, &h, room_w, room_h)) {
					hlog("VIDEO window %ldx%ld does not fit the Workbench screen, using %ldx%ld",
						(long)window_width, (long)window_height, (long)w, (long)h);
					window_width = w;
					window_height = h;
				}
			}
			default_width = window_width;
			default_height = window_height;
			if (classic || (window_depth != 8 && window_depth != 16 && window_depth != 32))
				window_depth = 1;
			default_depth = window_depth == 8 ? VDEPTH_8BIT : window_depth == 16 ? VDEPTH_16BIT :
				window_depth == 32 ? VDEPTH_32BIT : VDEPTH_1BIT;
			if (want_switch && window_depth != 1) {
				// Every depth (and size), through the chunky presenter
				depth_switch_active = true;
				add_switch_modes(window_width, window_height, default_depth, false);
			} else
				// Like ShapeShifter 3.11, show the Mac exactly one depth: with several it
				// picks 1 bit from its empty PRAM and we would have to reopen the
				// display from inside the Mac's driver call
				add_modes(window_width, window_height, default_depth);
			break;

		case DISPLAY_PIP:
			default_width = window_width;
			default_height = window_height;
			default_depth = VDEPTH_16BIT;
			add_modes(window_width, window_height, VDEPTH_16BIT);
			break;

		case DISPLAY_SCREEN_P96:
		case DISPLAY_SCREEN_CGFX:
			struct DimensionInfo dimInfo;
			preferred_mode_id = screen_mode_id;
			DisplayInfoHandle handle = FindDisplayInfo(screen_mode_id);

			if (handle == NULL)
				return false;

			if (GetDisplayInfoData(handle, (UBYTE *) &dimInfo, sizeof(dimInfo), DTAG_DIMS, 0) <= 0)
				return false;

			default_width = 1 + dimInfo.Nominal.MaxX - dimInfo.Nominal.MinX;
			default_height = 1 + dimInfo.Nominal.MaxY - dimInfo.Nominal.MinY;
			if (default_display_type == DISPLAY_SCREEN_CGFX) {
				default_width = GetCyberIDAttr(CYBRIDATTR_WIDTH, screen_mode_id);
				default_height = GetCyberIDAttr(CYBRIDATTR_HEIGHT, screen_mode_id);
			}

			// Show the Mac exactly one depth (see the window case); 16 and 32 bit
			// work on any card because the chunky presenter converts
			default_depth = screen_depth == 32 ? VDEPTH_32BIT : screen_depth == 16 ? VDEPTH_16BIT : VDEPTH_8BIT;
			// Off unless asked for: after a size change on an own screen the guest
			// hung at the next click, and switching gives up the direct VRAM path
			if (want_switch && PrefsFindBool("screenswitch") && find_truecolour_mode(default_width, default_height) != INVALID_ID) {
				// Any true colour mode of this size will do: the presenter converts
				depth_switch_active = true;
				add_switch_modes(default_width, default_height, default_depth, true);
				break;
			}
			if (!screen_mode_available(default_width, default_height, default_depth))
				default_depth = VDEPTH_8BIT;
			if (direct_video)
				// One size: the card's row bytes can then be taken over, and no
				// screen is reopened from inside the Mac's driver call
				add_mode(default_width, default_height, 0x80, TrivialBytesPerRow(default_width, default_depth), default_depth);
			else
				add_modes(default_width, default_height, default_depth, true);
			break;
	}

#if DEBUG
	bug("Available video modes:\n");
	vector<video_mode>::const_iterator i = VideoModes.begin(), end = VideoModes.end();
	while (i != end) {
		bug(" %ld x %ld (ID %02lx), %ld colors\n", i->x, i->y, i->resolution_id, 1 << bits_from_depth(i->depth));
		++i;
	}
#endif

	D(bug("VideoInit/%ld: def_width=%ld  def_height=%ld  def_depth=%ld\n", \
		__LINE__, default_width, default_height, default_depth));

	// Find requested default mode and open display
	if (VideoModes.size() == 1) {
		uint32 default_id ;

		// Create Amiga_monitor_desc for this (the only) display
		default_id = VideoModes[0].resolution_id;
		D(bug("VideoInit/%ld: default_id=%ld\n", __LINE__, default_id));
		Amiga_monitor_desc *monitor = new Amiga_monitor_desc(VideoModes, default_depth, default_id, default_display_type);
		VideoMonitors.push_back(monitor);

		// Open display
		return monitor->video_open();

	} else {

		// Find mode with specified dimensions
		std::vector<video_mode>::const_iterator i, end = VideoModes.end();
		for (i = VideoModes.begin(); i != end; ++i) {
			D(bug("VideoInit/%ld: w=%ld  h=%ld  d=%ld\n", __LINE__, i->x, i->y, bits_from_depth(i->depth)));
			if (i->x == default_width && i->y == default_height && i->depth == default_depth) {
				// Create Amiga_monitor_desc for this (the only) display
				uint32 default_id = i->resolution_id;
				D(bug("VideoInit/%ld: default_id=%ld\n", __LINE__, default_id));
				Amiga_monitor_desc *monitor = new Amiga_monitor_desc(VideoModes, default_depth, default_id, default_display_type);
				VideoMonitors.push_back(monitor);

				// Open display
				return monitor->video_open();
			}
		}

		// Create Amiga_monitor_desc for this (the only) display
		uint32 default_id = VideoModes[0].resolution_id;
		D(bug("VideoInit/%ld: default_id=%ld\n", __LINE__, default_id));
		Amiga_monitor_desc *monitor = new Amiga_monitor_desc(VideoModes, default_depth, default_id, default_display_type);
		VideoMonitors.push_back(monitor);

		// Open display
		return monitor->video_open();
	}

	return true;
}


bool Amiga_monitor_desc::video_open()
{
	const video_mode &mode = get_current_mode();
	ULONG depth_bits = bits_from_depth(mode.depth);
	ULONG ID = find_mode_for_depth(mode.x, mode.y, depth_bits);

	shown_x = mode.x;
	shown_y = mode.y;
	D(bug("video_open/%ld: width=%ld  height=%ld  depth=%ld  ID=%08lx\n", __LINE__, mode.x, mode.y, depth_bits, ID));

	// More than 8 bit on an RTG screen is shown through the chunky presenter,
	// so any true colour mode of the right size will do
	// unless the card has a mode in exactly the Mac's pixel format: then the Mac
	// draws straight into card memory and nothing is copied or converted
	ULONG direct_ID = ID;
	if (display_type == DISPLAY_SCREEN_CGFX && (mode.depth > VDEPTH_8BIT || depth_switch)) {
		ID = find_truecolour_mode(mode.x, mode.y);
		if (PrefsFindInt32("nodirect") || depth_switch)	// one fixed buffer for all depths: never direct
			direct_ID = INVALID_ID;
	}

	// Only the screen modes need an RTG mode ID
	if (ID == INVALID_ID && (display_type == DISPLAY_SCREEN_P96 || display_type == DISPLAY_SCREEN_CGFX)) {
		ErrorAlert(STR_NO_VIDEO_MODE_ERR);
		return false;
	}

	D(bug("video_open/%ld: display_type=%ld\n", __LINE__, display_type));

	STEP(10);
	hlog("VIDEO opening display type %ld (0 window, other = screen/pip), mode %ldx%ld depth %ld bits, direct %ld",
		(long)display_type, (long)mode.x, (long)mode.y, (long)depth_bits, (long)(direct_ID != INVALID_ID));
	// Open display
	switch (display_type) {
		case DISPLAY_WINDOW:
			if (mode.depth == VDEPTH_1BIT && !depth_switch)
				drv = new driver_window(*this, mode.x, mode.y);
			else
				drv = new driver_chunky(*this, 0);
			break;

#if HAVE_P96API
		case DISPLAY_PIP:
			drv = new driver_pip(*this, mode.x, mode.y);
			break;

		case DISPLAY_SCREEN_P96:
			drv = new driver_screen_p96(*this, ID);
			break;

#endif

		case DISPLAY_SCREEN_CGFX:
			if (direct_video && !depth_switch) {
				const ULONG exact = PrefsFindInt32("nodirect") ? INVALID_ID : find_exact_mode(mode.x, mode.y, mode.depth);
				if (exact == INVALID_ID)
					hlog("VIDEO directvideo: %s", PrefsFindInt32("nodirect") ? "nodirect is set, using the presenter"
						: "no card mode of this size in the Mac's pixel format, using the presenter");
				else {
					drv = new driver_screen_cgfx(*this, exact, true);
					if (drv && !drv->init_ok) {
						delete drv;
						drv = NULL;
					}
				}
				if (drv)
					break;
				const ULONG any = find_truecolour_mode(mode.x, mode.y);
				if (any != INVALID_ID) {
					drv = new driver_chunky(*this, any);
					break;
				}
				// no true colour mode for the presenter: as without the pref
			}
			if ((mode.depth > VDEPTH_8BIT || depth_switch) && direct_ID == INVALID_ID)
				drv = new driver_chunky(*this, ID);
			else
				drv = new driver_screen_cgfx(*this, mode.depth > VDEPTH_8BIT ? direct_ID : ID);
			break;
	}

	D(bug("video_open/%ld: drv=%08lx\n", __LINE__, drv));

	if (drv == NULL)
		return false;

	D(bug("video_open/%ld: init_ok=%ld\n", __LINE__, drv->init_ok));
	if (!drv->init_ok) {
		delete drv;
		drv = NULL;
		return false;
	}

	STEP(11);
	hlog("VIDEO display open (window %lx, %s presenter), starting the IDCMP/refresh process",
		(ULONG)drv->the_win, drv->needs_timer() ? "chunky" : "direct");
	// Start periodic process
	periodic_proc = CreateNewProcTags(
		NP_Entry, (ULONG)periodic_func,
		NP_Name, (ULONG)"Basilisk II IDCMP Handler",
		NP_Priority, 0,
		NP_StackSize, 65536,	// CyberGraphX calls nest deeply; the default 4 KB overflows
		TAG_END
	);

	D(bug("video_open/%ld: periodic_proc=%08lx\n", __LINE__, periodic_proc));

	if (periodic_proc == NULL) {
		hlog("VIDEO CreateNewProc for the IDCMP/refresh process FAILED");
		ErrorAlert(STR_NO_MEM_ERR);
		return false;
	}
	hlog("VIDEO video_open done");
	{
		uint32 ring, count, n, size;
		VideoTraceWhere(&ring, &count, &n, &size);
		hlog("VIDEO driver call trace at %08lx (%ld entries of %ld bytes), count at %08lx", ring, (long)n, (long)size, count);
	}

	return true;
}


void Amiga_monitor_desc::video_close()
{
	STEP(20); XSTEP(20);
	// Stop periodic process
	if (periodic_proc) {
		SetSignal(0, SIGF_SINGLE);
		Signal(&periodic_proc->pr_Task, SIGBREAKF_CTRL_C);
		Wait(SIGF_SINGLE);
	}
	STEP(21); XSTEP(21);

	delete drv;
	drv = NULL;

	STEP(22); XSTEP(22);
	// The blank mouse pointer stays allocated: the next driver of a mode switch
	// needs it. VideoExit frees it.
}


/*
 *  Deinitialization
 */

void VideoExit(void)
{
	// Close displays
	vector<monitor_desc *>::iterator i, end = VideoMonitors.end();
	for (i = VideoMonitors.begin(); i != end; ++i)
		dynamic_cast<Amiga_monitor_desc *>(*i)->video_close();

	// the 15 bit lookup is shared by all drivers and outlives them: 128 KB that
	// every quit used to leave allocated (the free memory went down at each run)
	if (tab15) {
		FreeVec(tab15);
		tab15 = NULL;
	}

	if (null_pointer) {
		FreeMem(null_pointer, 12);
		null_pointer = NULL;
	}
}


/*
 *  Set palette
 */

void Amiga_monitor_desc::set_palette(uint8 *pal, int num)
{
	drv->set_palette(pal, num);
}


/*
 *  Switch video mode
 */

bool Amiga_monitor_desc::switch_to_current_mode()
{
	// Switching: the frame buffer and its base address stay as they are. The
	// presenter process picks up the new depth, size and row bytes in its next
	// tick and reopens the window or screen there if the size changed; nothing
	// is opened or closed from inside the Mac's driver call (that hung the
	// guest). If the driver refuses, the Mac stays in the old mode.
	if (depth_switch)
	{
		const video_mode &m = get_current_mode();
		if (drv == NULL || (!mac_user_acted && (m.x != shown_x || m.y != shown_y)) || !drv->set_mode(m))
			return false;
		shown_x = m.x;
		shown_y = m.y;
		return true;
	}

	// Anything else (a different size): close and reopen display
	video_close();
	if (!video_open()) {
		ErrorAlert(STR_OPEN_WINDOW_ERR);
		QuitEmulator();
	}
	return true;
}


unsigned long Amiga_monitor_desc::max_buffer_bytes(void) const
{
	// the largest of all offered modes: one buffer serves every one of them
	unsigned long n = 0;
	for (vector<video_mode>::const_iterator i = modes.begin(); i != modes.end(); ++i) {
		unsigned long b = (unsigned long)i->bytes_per_row * (i->y + 2);
		if (b > n)
			n = b;
	}
	return n;
}


bool Amiga_monitor_desc::adopt_row_bytes(uint32 bytes_per_row)
{
	if (current_mode->bytes_per_row == bytes_per_row)
		return true;
	if (modes.size() != 1)
		return false;
	modes[0].bytes_per_row = bytes_per_row;
	return true;
}


/*
 *  Close down full-screen mode (if bringing up error alerts is unsafe while in full-screen mode)
 */

void VideoQuitFullScreen(void)
{
}


/*
 *  Video message handling (not neccessary under AmigaOS, handled by periodic_func())
 */

void VideoInterrupt(void)
{
}


/*
 *  Process for window refresh and message handling
 */

#define IDCMP_FLAGS (IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY | IDCMP_CLOSEWINDOW | IDCMP_INACTIVEWINDOW)

/*
 *  "Really quit?" for the close gadget and the quit hotkey. A system requester
 *  that the presenter process polls, so the display keeps being refreshed and
 *  the Mac keeps running behind it. It opens on the screen of the Mac window,
 *  Window mode only (see can_ask). Ctrl-C / break does not come through here.
 */
static struct Window *quit_req = NULL;

static void quit_requester_close(void)
{
	if (quit_req == NULL)
		return;
	FreeSysRequest(quit_req);
	quit_req = NULL;
	if (drv && drv->the_win) {
		drv->redraw();		// the Mac window is simple refresh
		// the Mac window hides the Amiga pointer again at the next move
		if (drv->monitor.display_type == DISPLAY_SCREEN_CGFX || drv->monitor.display_type == DISPLAY_SCREEN_P96)
			SetPointer(drv->the_win, null_pointer, 1, 16, 0, 0);
		current_pointer = (UWORD *)-1;
		ActivateWindow(drv->the_win);
	}
}

static void quit_requester_open(void)
{
	// before the requester allocates anything
	ChipListCheck("PRESENTER quit asked");
	if (quit_req) {		// one is enough
		ScreenToFront(quit_req->WScreen);
		WindowToFront(quit_req);
		ActivateWindow(quit_req);
		return;
	}
	if (!drv->can_ask()) {
		hlog("PRESENTER own screen, no requester: quitting");
		RequestQuit();
		return;
	}
	// The releases of the hotkey's keys would go to the requester
	ADBKeyUp(0x36); ADBKeyUp(0x37); ADBKeyUp(0x38); ADBKeyUp(0x3a);
	ADBMouseUp(0);

	static struct EasyStruct es = {
		sizeof(struct EasyStruct), 0,
		(UBYTE *)"Amitosh",
		(UBYTE *)"Really quit Amitosh?\n\n"
			"Unsaved Mac data will be lost.\n"
			"Use Special > Shut Down in the Mac to save.",
		(UBYTE *)"Quit|Cancel"
	};
	struct Window *w = BuildEasyRequestArgs(drv->the_win, &es, 0, NULL);
	if (w == NULL || w == (struct Window *)1) {
		hlog("PRESENTER the quit requester did not open: not quitting");
		return;
	}
	quit_req = w;
	ClearPointer(drv->the_win);
	ScreenToFront(w->WScreen);
	ActivateWindow(w);
	hlog("PRESENTER asking before quitting");
}

static void quit_requester_poll(void)
{
	if (quit_req == NULL)
		return;
	static unsigned n = 0;
	if (++n % 16 == 0)	// the requester may have been dragged
		drv->redraw();
	// Only ask Intuition when there is something to read: SysReqHandler()
	// stopped the refresh until the next click otherwise (seen on the guest)
	struct MsgPort *rp = quit_req->UserPort;
	if (rp && rp->mp_MsgList.lh_Head->ln_Succ == NULL)
		return;
	LONG r = SysReqHandler(quit_req, NULL, FALSE);
	if (r == -2)
		return;			// nothing chosen yet
	quit_requester_close();
	if (r == 1) {
		hlog("PRESENTER quit confirmed: asking the emulation task to quit");
		RequestQuit();
	} else
		hlog("PRESENTER quit cancelled");
}


// Take our shared message port away from a window before closing it
static void detach_port(struct Window *win, struct MsgPort *port)
{
	Forbid();
	struct IntuiMessage *msg = (struct IntuiMessage *)port->mp_MsgList.lh_Head;
	struct Node *succ;
	while ((succ = msg->ExecMessage.mn_Node.ln_Succ) != NULL) {
		if (msg->IDCMPWindow == win) {
			Remove((struct Node *)msg);
			ReplyMsg((struct Message *)msg);
		}
		msg = (struct IntuiMessage *)succ;
	}
	win->UserPort = NULL;
	ModifyIDCMP(win, 0);
	Permit();
}

// One heartbeat block of the tester log: every 3 s into RAM:, every 30 s also to
// the disk file, and at once when the Mac's tick counter stops.
static void heartbeat_task(void)
{
	ULONG state, sigwait, sigrecvd, sigexcept, op, hi, lo, seq;
	Forbid();
	state = MainTask->tc_State;
	sigwait = MainTask->tc_SigWait;
	sigrecvd = MainTask->tc_SigRecvd;
	sigexcept = MainTask->tc_SigExcept;
	op = cur_op; hi = cur_op_hi; lo = cur_op_lo; seq = cur_op_seq;
	Permit();
	char word[5];
	word[0] = op >> 24; word[1] = op >> 16; word[2] = op >> 8; word[3] = op; word[4] = 0;
	hlog("HEARTBEAT task: state %ld (2 run, 3 ready, 4 wait), sigwait %08lx, sigrecvd %08lx, sigexcept %08lx, "
		"SR %04lx, intflags %08lx", (long)state, sigwait, sigrecvd, sigexcept,
		(ULONG)EmulatedSR, (ULONG)InterruptFlags);
	hlog("HEARTBEAT emul: last op %04lx, ops %lu, doing %s, offset %08lx%08lx, mark %lu",
		(ULONG)emul_op_last, (ULONG)emul_op_count, op ? word : "-", hi, lo, seq);
	// Raw stack of the last task exception: the interrupted PC is among the values
	// that fall into the Mac ROM or RAM ("code" lists those, in stack order)
	ULONG st[48], code[8];
	Forbid();
	memcpy(st, ExcStack, sizeof(st));
	const ULONG excs = exc_count;
	Permit();
	int n = 0;
	for (int i = 0; i < 8; i++)
		code[i] = 0;
	for (int i = 0; i < 48 && n < 8; i++)
		if (!(st[i] & 1) && ((st[i] >= ROMBaseMac && st[i] < ROMBaseMac + ROMSize) ||
				(st[i] >= RAMBaseMac + 0x100 && st[i] < RAMBaseMac + RAMSize)))
			code[n++] = st[i];
	// Exec saves PC, then SR, then the registers: the interrupted Mac PC is the
	// code address followed by a user mode SR (seen so on a 68060 with FPU)
	ULONG pc = 0;
	for (int i = 0; i < 47 && !pc; i++)
		if (!(st[i] & 1) && !((st[i + 1] >> 16) & 0xffe0) &&
				((st[i] >= ROMBaseMac && st[i] < ROMBaseMac + ROMSize) ||
				(st[i] >= RAMBaseMac + 0x100 && st[i] < RAMBaseMac + RAMSize)))
			pc = st[i];
	hlog("HEARTBEAT exc: mac pc %08lx (guess), %lu exceptions, in_emulop %lu, rom %08lx, ram %08lx, code %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx",
		pc, excs, (ULONG)in_emulop, (ULONG)ROMBaseMac, (ULONG)RAMBaseMac,
		code[0], code[1], code[2], code[3], code[4], code[5], code[6], code[7]);
	if (Abs4Count)			// Mac OS 8.1 Setup Assistant: was a Guru 80000004 and an Amiga reboot
		hlog("HEARTBEAT abs4: the Mac overwrote address 4 (ExecBase) %lu times, last value %lx, put back",
			(ULONG)Abs4Count, (ULONG)Abs4Last);
	if (FlineMacCount) {	// a Sad Mac 0000000F/0000000A starts here
		const ULONG fpc = FlineMacPC;
		const bool rom = fpc >= ROMBaseMac && fpc < ROMBaseMac + ROMSize;
		hlog("HEARTBEAT fline: %lu F-line exceptions passed to the Mac, last at %08lx (%s %08lx), opcode %04lx",
			(ULONG)FlineMacCount, fpc, rom ? "rom" : "ram", rom ? fpc - ROMBaseMac : fpc - RAMBaseMac,
			(fpc >= RAMBaseMac && fpc < ROMBaseMac + ROMSize && !(fpc & 1)) ? (ULONG)*(const uint16 *)fpc : 0UL);
	}
	for (int i = 0; i < 48; i += 12)
		hlog("HEARTBEAT stack %02ld: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx", (long)i,
			st[i], st[i+1], st[i+2], st[i+3], st[i+4], st[i+5], st[i+6], st[i+7], st[i+8], st[i+9], st[i+10], st[i+11]);
}

static __saveds void periodic_func(void)
{
	STEP(30);
	struct MsgPort *timer_port = NULL;
	struct timerequest *timer_io = NULL;
	struct IntuiMessage *msg;
	ULONG win_mask = 0, timer_mask = 0;

	D(bug("periodic_func/%ld: \n", __LINE__));
	hlog("PRESENTER process started");

	// Create message port for window and attach it
	struct MsgPort *win_port = CreateMsgPort();
	if (!win_port)
		hlog("PRESENTER no message port: the window will not get mouse or keys");
	if (win_port) {
		win_mask = 1 << win_port->mp_SigBit;
		drv->the_win->UserPort = win_port;
		ModifyIDCMP(drv->the_win, IDCMP_FLAGS | 
			(drv->monitor.display_type == DISPLAY_SCREEN_P96 ? IDCMP_DELTAMOVE : 0) | drv->extra_idcmp());
	}

	D(bug("periodic_func/%ld: IDCMP attached\n", __LINE__));
	hlog("PRESENTER IDCMP attached (port %lx, window %lx, user port %lx)", (ULONG)win_port,
		(ULONG)drv->the_win, (ULONG)drv->the_win->UserPort);

	// Drag and drop from Workbench (pref appdrop): the window becomes an AppWindow
	const ULONG app_mask = appdrop_open();
	appdrop_sync(drv->the_win);

	STEP(31);
	// Start 60Hz timer for window refresh
	if (drv->needs_timer()) {
		timer_port = CreateMsgPort();
		if (timer_port) {
			timer_io = (struct timerequest *)CreateIORequest(timer_port, sizeof(struct timerequest));
			if (timer_io) {
				if (!OpenDevice((UBYTE *) TIMERNAME, UNIT_MICROHZ, (struct IORequest *)timer_io, 0)) {
					timer_mask = 1 << timer_port->mp_SigBit;
					timer_io->tr_node.io_Command = TR_ADDREQUEST;
					timer_io->tr_time.tv_secs = 0;
					timer_io->tr_time.tv_micro = 16667 * frame_skip;
					SendIO((struct IORequest *)timer_io);
				}
			}
		}
	}

	D(bug("periodic_func/%ld: \n", __LINE__));

	// Without timer.device the display would never be refreshed: poll at 25 Hz
	const bool poll = drv->needs_timer() && timer_mask == 0;
	if (poll)
		hlog("PRESENTER timer.device unavailable: refreshing by polling (25 Hz)");

	// Heartbeat for the tester log: where does it stall? Every ~3 s.
	ULONG frames = 0, idcmp_n = 0, idcmp_last_frame = 0, moves = 0, buttons = 0, keys = 0;
	ULONG hb_beat = 0, hb_disk_beat = 0, hb_ticks = 0;
	bool hb_stalled = false;

	STEP(32);
	hlog("PRESENTER entering the main loop");
	// Main loop
	ULONG woke = 0;		// profiler: when this round began
	for (;;) {
		// Wait for timer and/or window (CTRL_C is used for quitting the task)
		ULONG sig;
		if (woke)
			prof_video_busy(prof_now() - woke);
		if (poll) {
			Delay(2);
			sig = SetSignal(0, win_mask | app_mask | SIGBREAKF_CTRL_C) & (win_mask | app_mask | SIGBREAKF_CTRL_C);
		} else
			sig = Wait(win_mask | timer_mask | app_mask | SIGBREAKF_CTRL_C |
				(quit_req && quit_req->UserPort ? 1L << quit_req->UserPort->mp_SigBit : 0));

		woke = prof_now();

		if (sig & SIGBREAKF_CTRL_C)
			break;

		quit_requester_poll();
	
//		D(bug("periodic_func/%ld: display_type=%ld  the_win=%08lx\n", __LINE__, drv->monitor.display_type, drv->the_win));

		if ((sig & timer_mask) || poll) {
			drv->adopt_mode(win_port);	// the Mac changed depth or size
			appdrop_sync(drv->the_win);	// a new window must take drops again
			appdrop_title(drv->the_win);
			const video_mode &mode = drv->monitor.get_current_mode();
			struct EClockVal t0, t1;
			if (TimerBase)
				ReadEClock(&t0);
			if (drv->get_bitmap()) {
				// Timer tick, update display
				BltTemplate(drv->get_bitmap()->Planes[0], 0,
					drv->get_bitmap()->BytesPerRow, drv->the_win->RPort,
					drv->the_win->BorderLeft, drv->the_win->BorderTop,
					mode.x, mode.y);
			} else
				drv->present();
			if (TimerBase) {
				stat_efreq = ReadEClock(&t1);
				stat_eclocks += t1.ev_lo - t0.ev_lo;
				stat_frames++;
				prof_video_frame(t1.ev_lo - t0.ev_lo);
			}
			agent_frames++;
			frames++;

			// Restart timer
			if (timer_mask) {
				timer_io->tr_node.io_Command = TR_ADDREQUEST;
				timer_io->tr_time.tv_secs = 0;
				timer_io->tr_time.tv_micro = 16667 * frame_skip;
				SendIO((struct IORequest *)timer_io);
			}

			hlog_flush_deferred();
			if (watch_after && ++watch_ticks >= 60) {		// once a second
				watch_ticks = 0;
				watch_after--;
				hlog("PRESENTER after the click: frames %ld, mac ticks %ld, SR %04lx, intflags %08lx, task state %ld",
					(long)frames, (long)*(volatile uint32 *)0x16a, (ULONG)EmulatedSR,
					(ULONG)InterruptFlags, (long)MainTask->tc_State);
			}
			if (frames == 1 || tick_beats - hb_beat >= 180) {
				const ULONG mac_ticks = *(volatile uint32 *)0x16a;
				const bool stalled = frames != 1 && mac_ticks == hb_ticks;
				const bool to_disk = frames == 1 || tick_beats - hb_disk_beat >= 1800 || stalled != hb_stalled;
				hb_beat = tick_beats;
				hb_ticks = mac_ticks;
				if (to_disk) {
					hb_disk_beat = tick_beats;
					hlog_disk_block(1);
				}
				if (stalled != hb_stalled)
					hlog(stalled ? "HEARTBEAT the Mac ticks have STOPPED" : "HEARTBEAT the Mac ticks run again");
				hb_stalled = stalled;
				// "mac ticks" is the Mac's own Ticks counter (low memory $16a): it
				// stops when the Mac hangs. "idle" says the emulation task is asleep
				// in idle_wait (normal when the Mac has nothing to do).
				hlog("HEARTBEAT frames %ld, mac ticks %ld, tick beats %ld, irqs %ld, idle sleeps %ld (%s), "
					"IDCMP msgs %ld (moves %ld, buttons %ld, keys %ld), last IDCMP %ld frames ago%s",
					(long)frames, (long)*(volatile uint32 *)0x16a, (long)tick_beats, (long)agent_irqs,
					(long)idle_sleeps, idle_waiting ? "asleep now" : "running now",
					(long)idcmp_n, (long)moves, (long)buttons, (long)keys,
					(long)(frames - idcmp_last_frame), idcmp_n ? "" : " (none yet)");
				hlog("HEARTBEAT flush: priv traps %lu, cpusha/cacr traps %lu (last pc %08lx), "
					"BlockMove flushes %lu, native flush calls %lu",
					(unsigned long)FlushCounts[0], (unsigned long)FlushCounts[1],
					(unsigned long)FlushCounts[4], (unsigned long)FlushCounts[2],
					(unsigned long)FlushCounts[3]);
				if (aline_traps())
					hlog("HEARTBEAT directaline: %lu traps", (unsigned long)aline_traps());
				TickHeartbeat();
				ChipListCheck("WARNING heartbeat");
				SuperHeartbeat();
				if (stat_frames && stat_efreq >= 1000)
					hlog("HEARTBEAT video: %lu frames, %lu us per frame; directvideo %ld: %lu areas, "
						"%lu kpixels, %lu locked, %lu through cybergraphics",
						stat_frames, (stat_eclocks / stat_frames) * 1000 / (stat_efreq / 1000),
						(long)direct_video, stat_bands, stat_pixels / 1000, stat_locked, stat_api);
				stat_frames = stat_eclocks = stat_bands = stat_pixels = stat_locked = stat_api = 0;
				drv->check();
				heartbeat_task();
				ProfileHeartbeat(to_disk);
				hlog_disk_block(0);
			}
		}

		if (sig & app_mask)
			appdrop_messages();

		if (sig & win_mask) {

			// Handle window messages
			while (msg = (struct IntuiMessage *)GetMsg(win_port)) {

				// Get data from message and reply
				ULONG cl = msg->Class;
				UWORD code = msg->Code;
				UWORD qualifier = msg->Qualifier;
				WORD mx = msg->MouseX;
				WORD my = msg->MouseY;
				ReplyMsg((struct Message *)msg);
				idcmp_n++;
				idcmp_last_frame = frames;
				if (cl == IDCMP_MOUSEMOVE) moves++;
				else if (cl == IDCMP_MOUSEBUTTONS) buttons++;
				else if (cl == IDCMP_RAWKEY) keys++;

				// Handle message according to class
				switch (cl) {
					case IDCMP_REFRESHWINDOW:	// presenter windows
						BeginRefresh(drv->the_win);
						EndRefresh(drv->the_win, TRUE);
						drv->redraw();
						break;

					case IDCMP_INACTIVEWINDOW:
						// The release of a held modifier goes to the other window, and
						// the Mac kept Command down (a plain W then closed its window)
						ADBKeyUp(0x36); ADBKeyUp(0x37); ADBKeyUp(0x38); ADBKeyUp(0x3a);
						break;

					case IDCMP_CLOSEWINDOW:
						// quitting this way does not flush the Mac's disks: ask first
						hlog("PRESENTER close gadget");
						quit_requester_open();
						break;

					case IDCMP_MOUSEMOVE:
						switch (drv->monitor.display_type) {
							case DISPLAY_SCREEN_P96:
							case DISPLAY_SCREEN_CGFX:
//								D(bug("periodic_func/%ld: IDCMP_MOUSEMOVE mx=%ld  my=%ld\n", __LINE__, mx, my));
								ADBMouseMoved(mx, my);
								break;
							default:
//								D(bug("periodic_func/%ld: IDCMP_MOUSEMOVE mx=%ld  my=%ld\n", __LINE__, mx - drv->the_win->BorderLeft, my - drv->the_win->BorderTop));
								ADBMouseMoved(mx - drv->the_win->BorderLeft, my - drv->the_win->BorderTop);
								if (mx < drv->the_win->BorderLeft
								 || my < drv->the_win->BorderTop
								 || mx >= drv->the_win->Width - drv->the_win->BorderRight
								 || my >= drv->the_win->Height - drv->the_win->BorderBottom) {
									if (current_pointer) {
										ClearPointer(drv->the_win);
										current_pointer = NULL;
									}
								} else {
									if (current_pointer != null_pointer) {
										// Hide mouse pointer inside window
										SetPointer(drv->the_win, null_pointer, 1, 16, 0, 0);
										current_pointer = null_pointer;
									}
								}
								break;
						}
						break;

					case IDCMP_MOUSEBUTTONS:
						mac_user_acted = true;
						if (watch_clicks) {
							watch_clicks--;
							watch_after = 5;
							watch_ticks = 0;
							hlog("PRESENTER click code %04lx at %ld,%ld: giving it to the Mac", (ULONG)code, (long)mx, (long)my);
						}
						if (code == SELECTDOWN)
							ADBMouseDown(0);
						else if (code == SELECTUP)
							ADBMouseUp(0);
						else if (code == MENUDOWN)
							ADBMouseDown(1);
						else if (code == MENUUP)
							ADBMouseUp(1);
						else if (code == MIDDLEDOWN)
							ADBMouseDown(2);
						else if (code == MIDDLEUP)
							ADBMouseUp(2);
						break;

					case IDCMP_RAWKEY:
						if (qualifier & IEQUALIFIER_REPEAT)	// Keyboard repeat is done by MacOS
							break;
						if ((qualifier & (IEQUALIFIER_LALT | IEQUALIFIER_LSHIFT | IEQUALIFIER_CONTROL)) ==
						    (IEQUALIFIER_LALT | IEQUALIFIER_LSHIFT | IEQUALIFIER_CONTROL) && code == 0x5f) {
							SetInterruptFlag(INTFLAG_NMI);
							TriggerInterrupt();
							break;
						}

						// Quit hotkey: Ctrl + Left Alt + Left Shift + Q (asks first, like the close gadget)
						if ((qualifier & (IEQUALIFIER_LALT | IEQUALIFIER_LSHIFT | IEQUALIFIER_CONTROL)) ==
						    (IEQUALIFIER_LALT | IEQUALIFIER_LSHIFT | IEQUALIFIER_CONTROL) && code == 0x10) {
							hlog("PRESENTER quit hotkey");
							quit_requester_open();
							break;
						}

						if (!(code & IECODE_UP_PREFIX) && code < 0x60)	// not a qualifier (Shift at boot)
							mac_user_acted = true;
						// No Mac key: mouse wheel (raw keys $7A-$7F), media keys. As $FF
						// they filled the 16 entry key buffer and wrote past key_states
						if (keycode2mac[code & 0x7f] == 0xff)
							break;
						if (code & IECODE_UP_PREFIX)
							ADBKeyUp(keycode2mac[code & 0x7f]);
						else
							ADBKeyDown(keycode2mac[code & 0x7f]);
						break;
				}
			}
		}
	}

	D(bug("periodic_func/%ld: \n", __LINE__));

	STEP(33);
	hlog("PRESENTER stopping");
	quit_requester_close();
	// Stop timer
	if (timer_io) {
		if (timer_mask) {
			if (!CheckIO((struct IORequest *)timer_io))
				AbortIO((struct IORequest *)timer_io);
			WaitIO((struct IORequest *)timer_io);
			CloseDevice((struct IORequest *)timer_io);
		}
		DeleteIORequest(timer_io);
	}
	if (timer_port)
		DeleteMsgPort(timer_port);

	appdrop_close();

	// Remove port from window and delete it
	if (win_port) {
		detach_port(drv->the_win, win_port);
		DeleteMsgPort(win_port);
	}

	STEP(34);
	// Main task asked for termination, send signal
	Forbid();
	Signal(MainTask, SIGF_SINGLE);
}


// Add mode to list of supported modes
static void add_mode(uint32 width, uint32 height, uint32 resolution_id, uint32 bytes_per_row, video_depth depth)
{
	video_mode mode;
	mode.x = width;
	mode.y = height;
	mode.resolution_id = resolution_id;
	mode.bytes_per_row = bytes_per_row;
	mode.depth = depth;

	D(bug("Added video mode: w=%ld  h=%ld  d=%ld\n", width, height, depth));

	VideoModes.push_back(mode);
}

// Add standard list of modes for given color depth
static void add_modes(uint32 width, uint32 height, video_depth depth, bool screen)
{
	static const uint16 sizes[][2] = {
		{512, 384}, {640, 480}, {800, 600}, {1024, 768}, {1152, 870}, {1280, 1024}, {1600, 1200}
	};

	D(bug("add_modes: w=%ld  h=%ld  d=%ld\n", width, height, depth));

	bool listed = false;
	for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		uint32 w = sizes[i][0], h = sizes[i][1];
		if (width < w || height < h)
			continue;
		if (screen && !screen_mode_available(w, h, depth))
			continue;
		add_mode(w, h, 0x80 + i, TrivialBytesPerRow(w, depth), depth);
		if (w == width && h == height)
			listed = true;
	}
	if (!listed)	// a size that is not in the table, e.g. 1280x720
		add_mode(width, height, 0x87, TrivialBytesPerRow(width, depth), depth);
}


// Add every depth of the mask in one size (switching: all modes share one
// frame buffer, and the display is always the chunky presenter)
static void add_depth_modes(uint32 width, uint32 height, unsigned depth_mask, uint32 id)
{
	for (unsigned d = 0; d < VL_DEPTHS; d++)
		if (depth_mask & (1u << d))
			add_mode(width, height, id, vl_bytes_per_row(width, d), video_depth(d));
}


// Largest inner size of a window on the Workbench screen
static bool window_room(uint32 &w, uint32 &h)
{
	struct Screen *scr = LockPubScreen(NULL);
	if (scr == NULL)
		return false;
	int rw = scr->Width - scr->WBorLeft - scr->WBorRight;
	int rh = scr->Height - (scr->WBorTop + scr->Font->ta_YSize + 1) - scr->WBorBottom;
	UnlockPubScreen(NULL, scr);
	w = rw > 0 ? rw : 0;
	h = rh > 0 ? rh : 0;
	return true;
}


// The modes the Mac is offered with switching: the boot size, and with
// resswitch also every size of a true colour RTG mode (own screen) or every
// common size that fits the Workbench screen (window), each in all depths
static void add_switch_modes(uint32 width, uint32 height, video_depth depth, bool screen)
{
	struct vl_size list[VL_MAX_SIZES];
	int n = 0;

	if (res_switch_active) {
		// Frame buffer and shadow are sized for the largest offered size:
		// do not take more than a quarter of the free memory for the two
		ULONG budget = AvailMem(MEMF_ANY) / 4;
		if (screen) {
			ULONG id = INVALID_ID;
			while ((id = NextDisplayInfo(id)) != INVALID_ID) {
				if (!IsCyberModeID(id) || GetCyberIDAttr(CYBRIDATTR_DEPTH, id) < 15)
					continue;
				uint32 w = GetCyberIDAttr(CYBRIDATTR_WIDTH, id), h = GetCyberIDAttr(CYBRIDATTR_HEIGHT, id);
				if (w * h * 8 <= budget)
					n = vl_add_size(list, n, w, h);
			}
		} else {
			uint32 room_w, room_h;
			if (window_room(room_w, room_h))
				for (int i = 0; i < VL_STD_SIZES; i++) {
					uint32 w = vl_std_sizes[i].w, h = vl_std_sizes[i].h;
					if (w <= room_w && h <= room_h && w * h * 8 <= budget)
						n = vl_add_size(list, n, w, h);
				}
		}
	}

	// The boot size is always there, whatever its dimensions
	bool listed = false;
	for (int i = 0; i < n; i++)
		if (list[i].w == width && list[i].h == height)
			listed = true;
	uint32 id = 0x80;
	for (int i = 0; i < n; i++, id++) {
		if (!listed && (uint32)list[i].w * list[i].h > width * height) {
			add_depth_modes(width, height, vl_depth_mask(1, depth, width), id++);
			listed = true;
		}
		add_depth_modes(list[i].w, list[i].h, vl_depth_mask(1, depth, list[i].w), id);
		hlog("VIDEO offering %ldx%ld", (long)list[i].w, (long)list[i].h);
	}
	if (!listed)
		add_depth_modes(width, height, vl_depth_mask(1, depth, width), id);
}


/* Bits per pixel of a screen: true colour needs 15 or more */
static int screen_bits(struct Screen *scr)
{
	if (scr == NULL)
		return 0;
	ULONG id = GetVPModeID(&scr->ViewPort);
	if (CyberGfxBase && id != INVALID_ID && IsCyberModeID(id))
		return (int)GetCyberIDAttr(CYBRIDATTR_DEPTH, id);
	return (int)GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH);
}


/* Does this RTG mode have exactly the wanted size and depth? */
static bool mode_fits(ULONG id, uint32 width, uint32 height, uint32 depth)
{
	if (id == INVALID_ID || CyberGfxBase == NULL || !IsCyberModeID(id))
		return false;
	uint32 d = GetCyberIDAttr(CYBRIDATTR_DEPTH, id);
	if (d == 24 && depth == 32)
		d = 32;
	if (d == 15 && depth == 16)
		d = 16;
	return GetCyberIDAttr(CYBRIDATTR_WIDTH, id) == width
		&& GetCyberIDAttr(CYBRIDATTR_HEIGHT, id) == height && d == depth;
}

static ULONG find_mode_for_depth(uint32 width, uint32 height, uint32 depth)
{
	if (mode_fits(preferred_mode_id, width, height, depth))
		return preferred_mode_id;

	// BestModeID() only treats the nominal size as a hint and returned a
	// 640x480 mode for 1024x768; the Mac then drew past the screen
	ULONG id = INVALID_ID;
	while ((id = NextDisplayInfo(id)) != INVALID_ID)
		if (mode_fits(id, width, height, depth) && check_modeid_cgfx(id))
			return id;
	return INVALID_ID;
}


/* A true colour RTG mode of exactly this size, in any pixel format */
static ULONG find_truecolour_mode(uint32 width, uint32 height)
{
	if (CyberGfxBase == NULL)
		return INVALID_ID;
	ULONG id = preferred_mode_id;
	if (id != INVALID_ID && IsCyberModeID(id) && GetCyberIDAttr(CYBRIDATTR_WIDTH, id) == width
	 && GetCyberIDAttr(CYBRIDATTR_HEIGHT, id) == height && GetCyberIDAttr(CYBRIDATTR_DEPTH, id) >= 15)
		return id;
	id = INVALID_ID;
	while ((id = NextDisplayInfo(id)) != INVALID_ID)
		if (IsCyberModeID(id) && GetCyberIDAttr(CYBRIDATTR_WIDTH, id) == width
		 && GetCyberIDAttr(CYBRIDATTR_HEIGHT, id) == height && GetCyberIDAttr(CYBRIDATTR_DEPTH, id) >= 15)
			return id;
	return INVALID_ID;
}

/* A mode of this size whose pixels are exactly the Mac's, going by the pixel
   format alone (cards differ in the depth they report) */
static bool exact_mode_fits(ULONG id, uint32 width, uint32 height, ULONG pixfmt)
{
	return id != INVALID_ID && IsCyberModeID(id) && GetCyberIDAttr(CYBRIDATTR_WIDTH, id) == width
		&& GetCyberIDAttr(CYBRIDATTR_HEIGHT, id) == height && GetCyberIDAttr(CYBRIDATTR_PIXFMT, id) == pixfmt;
}

static ULONG exact_pixfmt(video_depth depth)
{
	return depth == VDEPTH_32BIT ? PIXFMT_ARGB32 : depth == VDEPTH_16BIT ? PIXFMT_RGB15 : PIXFMT_LUT8;
}

static ULONG find_exact_mode(uint32 width, uint32 height, video_depth depth)
{
	if (CyberGfxBase == NULL || depth < VDEPTH_8BIT)
		return INVALID_ID;
	const ULONG fmt = exact_pixfmt(depth);
	if (exact_mode_fits(preferred_mode_id, width, height, fmt))
		return preferred_mode_id;
	ULONG id = INVALID_ID;
	while ((id = NextDisplayInfo(id)) != INVALID_ID)
		if (exact_mode_fits(id, width, height, fmt) && check_modeid_cgfx(id))
			return id;
	return INVALID_ID;
}

static bool screen_mode_available(uint32 width, uint32 height, video_depth depth)
{
	if (depth > VDEPTH_8BIT)
		return find_truecolour_mode(width, height) != INVALID_ID;
	return find_mode_for_depth(width, height, bits_from_depth(depth)) != INVALID_ID;
}


static ULONG bits_from_depth(video_depth depth)
{
	int bits = 1 << depth;
	if (bits == 16)
		bits = 15;
	else if (bits == 32)
		bits = 24;

	return bits;
}


static bool is_valid_modeid(int display_type, ULONG mode_id)
{
	if (INVALID_ID == mode_id)
		return false;

	switch (display_type) {
#if HAVE_P96API
		case DISPLAY_SCREEN_P96:
			return check_modeid_p96(mode_id);
			break;
#endif
		case DISPLAY_SCREEN_CGFX:
			return check_modeid_cgfx(mode_id);
			break;
		default:
			return false;
			break;
	}
}


#if HAVE_P96API
static bool check_modeid_p96(ULONG mode_id)
{
	// Check if the mode is one we can handle
	uint32 depth = p96GetModeIDAttr(mode_id, P96IDA_DEPTH);
	uint32 format = p96GetModeIDAttr(mode_id, P96IDA_RGBFORMAT);

	D(bug("check_modeid_p96: mode_id=%08lx  depth=%ld  format=%ld\n", mode_id, depth, format));

	if (!p96GetModeIDAttr(mode_id, P96IDA_ISP96))
		return false;

	switch (depth) {
		case 8:
			break;
		case 15:
		case 16:
			if (format != RGBFB_R5G5B5)
				return false;
			break;
		case 24:
		case 32:
			if (format != RGBFB_A8R8G8B8)
				return false;
			break;
		default:
			return false;
	}

	return true;
}


#endif // HAVE_P96API

static bool check_modeid_cgfx(ULONG mode_id)
{
	uint32 depth = GetCyberIDAttr(CYBRIDATTR_DEPTH, mode_id);
	uint32 format = GetCyberIDAttr(CYBRIDATTR_PIXFMT, mode_id);

	D(bug("check_modeid_cgfx: mode_id=%08lx  depth=%ld  format=%ld\n", mode_id, depth, format));

	if (!IsCyberModeID(mode_id))
		return false;

	switch (depth) {
		case 8:
			break;
		case 15:
		case 16:
			if (format != PIXFMT_RGB15)
				return false;
			break;
		case 24:
		case 32:
			if (format != PIXFMT_ARGB32)
				return false;
			break;
		default:
			return false;
	}

	return true;
}


/*
 *  Chunky presenter
 */

/* Fast RAM when there is any: Chip RAM is scarce and the Mac does not need it */
static void *fast_alloc(ULONG size, bool clear)
{
	ULONG flags = MEMF_PUBLIC | (clear ? MEMF_CLEAR : 0);
	void *p = AllocVec(size, flags | MEMF_FAST);
	return p ? p : AllocVec(size, flags);
}

driver_chunky::driver_chunky(Amiga_monitor_desc &m, ULONG screen_mode_id)
	: driver_base(m), screen_id(screen_mode_id), win_w(0), win_h(0), max_width(0),
	  the_screen(NULL), buf(NULL), shadow(NULL), tmp(NULL), buf_bytes(0),
	  req_seq(0), req_depth(0), req_bpr(0), req_w(0), req_h(0), done_seq(0), force(true), left(0), top(0),
	  cheap(direct_video), phase(0), lut_fmt(VD_NONE), told_fmt(false)
{
	STEP(1);
	ADBSetRelMouseMode(false);

	width = mode.x;
	height = mode.y;
	bpr = mode.bytes_per_row;
	cur_depth = mode.depth;
	memset(palette, 0, sizeof(palette));

	if (CyberGfxBase == NULL) {
		ErrorAlert(STR_WRONG_SCREEN_FORMAT_ERR);
		return;
	}

	// The Mac's frame buffer: plain Fast RAM, quicker for the Mac than card memory.
	// With depth switching it is sized for the largest depth and never moves:
	// the Mac reads its base address from the slot ROM before it sets a mode.
	buf_bytes = m.max_buffer_bytes();
	buf = (UBYTE *)fast_alloc(buf_bytes, true);
	shadow = (UBYTE *)fast_alloc(buf_bytes, true);
	max_width = width;
	for (vector<video_mode>::const_iterator i = VideoModes.begin(); i != VideoModes.end(); ++i)
		if (i->x > max_width)
			max_width = i->x;
	tmp = (ULONG *)fast_alloc(max_width * 16 * 4, false);
	STEP(2);
	if (!buf || !shadow || !tmp) {
		ErrorAlert(STR_NO_MEM_ERR);
		return;
	}

	// 15 bit lookup shared by all instances (the Mac's xRGB1555 -> 0x00RRGGBB)
	bool need15 = mode.depth == VDEPTH_16BIT || m.has_depth(VDEPTH_16BIT);
	if (!tab15 && need15) {
		tab15 = (ULONG *)fast_alloc(32768 * 4, false);
		if (tab15)
			for (ULONG i = 0; i < 32768; i++) {
				ULONG r = (i >> 10) & 31, g = (i >> 5) & 31, b = i & 31;
				r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
				tab15[i] = (r << 16) | (g << 8) | b;
			}
	}
	if (need15 && !tab15) {
		ErrorAlert(STR_NO_MEM_ERR);
		return;
	}

	STEP(3);
	if (!open_display(width, height, 0, 0, &the_screen, &the_win)) {
		ErrorAlert(screen_id ? STR_OPEN_SCREEN_ERR : STR_OPEN_WINDOW_ERR);
		return;
	}
	win_w = width;
	win_h = height;
	if (screen_id) {
		amitosh_alert_win = the_win;
	} else {
		left = the_win->BorderLeft;
		top = the_win->BorderTop;

		// The window is only as colourful as the screen it sits on (the
		// Workbench screen): below 15 bit CyberGraphX has to approximate
		// every pixel with the screen's pens. Nothing to fix, but worth a log line.
		int bits = screen_bits(the_win->WScreen);
		hlog("VIDEO window %ldx%ld at border %ld,%ld on a %ldx%ld screen of %ld bits (Mac %ldx%ld)",
			(long)the_win->Width, (long)the_win->Height, (long)left, (long)top,
			(long)the_win->WScreen->Width, (long)the_win->WScreen->Height, (long)bits,
			(long)width, (long)height);
#ifdef AMITOSH_VIDLOG
		vlog("VID window on a %ld bit screen: %s\n", (long)bits, vl_screen_true_colour(bits) ? "true colour" : "colours approximated to the palette");
#endif
	}

	STEP(4);
	monitor.set_mac_frame_base((uint32)buf);
	init_ok = true;
}


driver_chunky::~driver_chunky()
{
	if (the_win) {
		if (amitosh_alert_win == the_win)
			amitosh_alert_win = NULL;
		CloseWindow(the_win);
		the_win = NULL;
	}
	if (the_screen) {
		CloseScreen(the_screen);
		the_screen = NULL;
	}
	if (tmp) FreeVec(tmp);
	if (shadow) FreeVec(shadow);
	if (buf) FreeVec(buf);
}


/* Open the window (and screen) for one Mac size. No IDCMP: the presenter
   process attaches its port. */
bool driver_chunky::open_display(ULONG w, ULONG h, int pos_x, int pos_y, struct Screen **scr, struct Window **win)
{
	*scr = NULL;
	*win = NULL;
	if (screen_id != 0) {
		ULONG id = find_truecolour_mode(w, h);
		if (id == INVALID_ID)
			return false;
		*scr = OpenScreenTags(NULL,
			SA_DisplayID, id,
			SA_Width, w,
			SA_Height, h,
			SA_Depth, GetCyberIDAttr(CYBRIDATTR_DEPTH, id),
			SA_Title, (ULONG)GetString(STR_WINDOW_TITLE),
			SA_Quiet, true,
			SA_Exclusive, true,
			TAG_END
		);
		if (*scr == NULL)
			return false;
		*win = OpenWindowTags(NULL,
			WA_Left, 0, WA_Top, 0,
			WA_Width, w, WA_Height, h,
			WA_SimpleRefresh, true,
			WA_NoCareRefresh, true,
			WA_Borderless, true,
			WA_Activate, true,
			WA_RMBTrap, true,
			WA_ReportMouse, true,
			WA_CustomScreen, (ULONG)*scr,
			TAG_END
		);
		if (*win == NULL) {
			CloseScreen(*scr);
			*scr = NULL;
			return false;
		}
		ScreenToFront(*scr);
		SetPointer(*win, null_pointer, 1, 16, 0, 0);
	} else {
		*win = OpenWindowTags(NULL,
			WA_Left, pos_x, WA_Top, pos_y,
			WA_InnerWidth, w, WA_InnerHeight, h,
			WA_AutoAdjust, true,
			WA_SimpleRefresh, true,
			WA_NoCareRefresh, false,
			WA_Activate, true,
			WA_RMBTrap, true,
			WA_ReportMouse, true,
			WA_DragBar, true,
			WA_DepthGadget, true,
			WA_CloseGadget, true,
			WA_SizeGadget, false,
			WA_Title, (ULONG)GetString(STR_WINDOW_TITLE),
			TAG_END
		);
		if (*win == NULL)
			return false;
	}
	return true;
}


/* The Mac frame, clipped to the window's inner area: WA_AutoAdjust shrinks a
   window that is larger than its screen */
void driver_chunky::visible(ULONG &w, ULONG &h)
{
	w = width < win_w ? width : win_w;
	h = height < win_h ? height : win_h;
	if (screen_id == 0) {
		const ULONG iw = the_win->Width - the_win->BorderLeft - the_win->BorderRight;
		const ULONG ih = the_win->Height - the_win->BorderTop - the_win->BorderBottom;
		if (w > iw)
			w = iw;
		if (h > ih)
			h = ih;
	}
}


/* Presenter process: take over what the Mac asked for since the last frame.
   A new size gets a new window or screen, opened before the old one is closed:
   if that fails the old one stays and shows the part that fits. */
void driver_chunky::adopt_mode(struct MsgPort *port)
{
	ULONG seq = req_seq;
	if (seq == done_seq || (seq & 1))
		return;
	ULONG d = req_depth, rb = req_bpr, w = req_w, h = req_h;
	if (req_seq != seq)
		return;			// being rewritten: next tick
	done_seq = seq;
	cur_depth = d;
	bpr = rb;
	width = w;
	height = h;
	force = true;
	if (w == win_w && h == win_h)
		return;

	struct Screen *new_screen;
	struct Window *new_win;
	if (!open_display(w, h, the_win->LeftEdge, the_win->TopEdge, &new_screen, &new_win)) {
		hlog("VIDEO could not open a display of %ldx%ld, keeping the old one", (long)w, (long)h);
		return;
	}
	quit_requester_close();		// it would keep the old screen open
	if (port)
		detach_port(the_win, port);
	if (amitosh_alert_win == the_win)
		amitosh_alert_win = NULL;
	appdrop_forget(the_win);
	CloseWindow(the_win);
	if (the_screen)
		CloseScreen(the_screen);
	the_win = new_win;
	the_screen = new_screen;
	win_w = w;
	win_h = h;
	if (the_screen) {
		amitosh_alert_win = the_win;
		watch_clicks = 4;
		hlog("PRESENTER own screen reopened: screen %lx window %lx (active %lx)", (ULONG)the_screen,
			(ULONG)the_win, (ULONG)IntuitionBase->ActiveWindow);
	} else {
		left = the_win->BorderLeft;
		top = the_win->BorderTop;
	}
	if (port) {
		the_win->UserPort = port;
		ModifyIDCMP(the_win, IDCMP_FLAGS | extra_idcmp());
	}
	current_pointer = (UWORD *)-1;
	// A button released while there was no window would stick
	ADBMouseUp(0);
	ADBMouseUp(1);
	ADBMouseUp(2);
	hlog("VIDEO display reopened at %ldx%ld", (long)w, (long)h);
}


void driver_chunky::set_palette(uint8 *pal, int num)
{
	// Mac OS sets the same colours again and again: only a change costs a repaint,
	// and only in the indexed depths (a depth change repaints by itself)
	if (vl_set_palette(palette, pal, num) && cur_depth <= VDEPTH_8BIT)
		force = true;
}


void driver_chunky::present()
{
	static int test = -1;		// debugging switch: pref "chunkytest" 1 = never draw
	if (test < 0)
		test = PrefsFindInt32("chunkytest");
	if (test == 1)
		return;
	if (cheap) {
		present_cheap();
		return;
	}
#ifdef AMITOSH_VIDLOG
	static ULONG ticks = 0, painted = 0;
	if (++ticks % 120 == 0)
		vlog("PRESENT ticks %ld bands painted %ld first long %lx\n", (long)ticks, (long)painted, (long)*(ULONG *)buf);
#define PAINTED() painted++
#else
#define PAINTED() do {} while (0)
#endif
	const ULONG depth = cur_depth, rb = bpr;	// this frame's geometry
	const ULONG longs = rb / 4;
	STEP(5);
	struct RastPort *rp = the_win->RPort;

	ULONG draw_w, draw_h;
	visible(draw_w, draw_h);
	const bool all = force;
	force = false;		// first: a request during this frame counts for the next

	for (ULONG y = 0; y < draw_h; y += 16) {
		ULONG rows = draw_h - y < 16 ? draw_h - y : 16;
		ULONG *a = (ULONG *)(buf + y * rb);
		ULONG *b = (ULONG *)(shadow + y * rb);
		ULONG n = rows * longs;

		if (!all) {
			ULONG i = 0;
			while (i < n && a[i] == b[i])
				i++;
			if (i == n)
				continue;		// band unchanged
		}
		const ULONG p0 = prof_now();
		CopyMem(a, b, rows * rb);
		const ULONG p1 = prof_now();
		ULONG p2 = p1;		// after the conversion, if there is one
		PAINTED();

		switch (depth) {
			case VDEPTH_32BIT:
				WritePixelArray(a, 0, 0, rb, rp, left, top + y, draw_w, rows, RECTFMT_ARGB);
				break;

			case VDEPTH_16BIT: {
				const UWORD *src = (const UWORD *)a;
				ULONG *dst = tmp;
				for (ULONG r = 0; r < rows; r++) {
					for (ULONG x = 0; x < width; x++)
						*dst++ = tab15[src[x] & 0x7fff];
					src += rb / 2;
				}
				p2 = prof_now();
				WritePixelArray(tmp, 0, 0, width * 4, rp, left, top + y, draw_w, rows, RECTFMT_ARGB);
				break;
			}

			case VDEPTH_8BIT:
				WriteLUTPixelArray(a, 0, 0, rb, rp, palette, left, top + y, draw_w, rows, CTABFMT_XRGB8);
				break;

			default: {		// 1, 2 and 4 bit: one colour index per byte, then the palette
				UBYTE *dst = (UBYTE *)tmp;
				const UBYTE *src = (const UBYTE *)a;
				for (ULONG r = 0; r < rows; r++) {
					vl_unpack_row(src, dst, width, depth);
					src += rb;
					dst += width;
				}
				p2 = prof_now();
				WriteLUTPixelArray(tmp, 0, 0, width, rp, palette, left, top + y, draw_w, rows, CTABFMT_XRGB8);
				break;
			}
		}
		prof_video_band(p1 - p0, p2 - p1, prof_now() - p2);
	}
}


/*
 *  directvideo: find the changed rectangle of each band of 16 rows, copy it to
 *  the shadow buffer and show it from there.
 */
void driver_chunky::present_cheap()
{
	const ULONG depth = cur_depth, rb = bpr;
	ULONG draw_w, draw_h;
	visible(draw_w, draw_h);
	const ULONG bits = 1u << depth;
	const ULONG used = (width * bits + 7) / 8;		// row bytes without padding
	const bool all = force;
	force = false;		// first: a palette change during this frame counts for the next
	if (all)
		lut_fmt = VD_NONE;
	phase = (phase + 1) % VD_PHASES;

	for (ULONG y = 0; y < draw_h; y += 16) {
		const ULONG rows = draw_h - y < 16 ? draw_h - y : 16;
		const UBYTE *a = buf + y * rb;
		UBYTE *b = shadow + y * rb;
		unsigned lo = used, hi = 0, r0 = rows, r1 = 0;

		if (all) {
			CopyMem((APTR)a, b, rows * rb);
			lo = 0; hi = used; r0 = 0; r1 = rows;
		} else {
			if (!vd_band_probe(a, b, rb, used, rows, phase))
				continue;
			for (unsigned r = 0; r < rows; r++)
				if (vd_row_diff(a + r * rb, b + r * rb, used, &lo, &hi)) {
					if (r < r0)
						r0 = r;
					r1 = r + 1;
				}
		}
		const ULONG x0 = lo * 8 / bits;
		ULONG x1 = hi * 8 / bits;
		if (x1 > draw_w)
			x1 = draw_w;
		if (r0 >= r1 || x0 >= x1)
			continue;
		const ULONG p0 = prof_now();
		show(y + r0, r1 - r0, x0, x1);
		prof_video_band(0, 0, prof_now() - p0);
		stat_bands++;
		stat_pixels += (x1 - x0) * (r1 - r0);
	}
}


/* Show rows y.. of the shadow buffer, columns x0 to x1 (at most 16 rows) */
void driver_chunky::show(ULONG y, ULONG rows, ULONG x0, ULONG x1)
{
	// On an own screen, with nothing on top of our window, write into the card
	// ourselves; "nodirect 1" forbids that too
	if (screen_id && the_screen && the_screen->FirstWindow == the_win && the_win->NextWindow == NULL
			&& PrefsFindInt32("nodirect") != 1 && show_locked(y, rows, x0, x1)) {
		stat_locked++;
		return;
	}
	stat_api++;

	struct RastPort *rp = the_win->RPort;
	const ULONG depth = cur_depth, rb = bpr, n = x1 - x0;
	UBYTE *src = shadow + y * rb;
	switch (depth) {
		case VDEPTH_32BIT:
			WritePixelArray(src, x0, 0, rb, rp, left + x0, top + y, n, rows, RECTFMT_ARGB);
			break;

		case VDEPTH_16BIT:
			for (ULONG r = 0; r < rows; r++)
				vd_row_555(VD_ARGB32, (const UWORD *)(src + r * rb) + x0, (vd_u32 *)tmp + r * n, n, (const vd_u32 *)tab15);
			WritePixelArray(tmp, 0, 0, n * 4, rp, left + x0, top + y, n, rows, RECTFMT_ARGB);
			break;

		case VDEPTH_8BIT:
			WriteLUTPixelArray(src, x0, 0, rb, rp, palette, left + x0, top + y, n, rows, CTABFMT_XRGB8);
			break;

		default:
			for (ULONG r = 0; r < rows; r++)
				vl_unpack_row(src + r * rb + ((x0 << depth) >> 3), (UBYTE *)tmp + r * n, n, depth);
			WriteLUTPixelArray(tmp, 0, 0, n, rp, palette, left + x0, top + y, n, rows, CTABFMT_XRGB8);
			break;
	}
}


static int vd_format(ULONG pixfmt)
{
	switch (pixfmt) {
		case PIXFMT_RGB15: return VD_RGB15;
		case PIXFMT_BGR15: return VD_BGR15;
		case PIXFMT_RGB15PC: return VD_RGB15PC;
		case PIXFMT_BGR15PC: return VD_BGR15PC;
		case PIXFMT_RGB16: return VD_RGB16;
		case PIXFMT_BGR16: return VD_BGR16;
		case PIXFMT_RGB16PC: return VD_RGB16PC;
		case PIXFMT_BGR16PC: return VD_BGR16PC;
		case PIXFMT_ARGB32: return VD_ARGB32;
		case PIXFMT_BGRA32: return VD_BGRA32;
		case PIXFMT_RGBA32: return VD_RGBA32;
		default: return VD_NONE;		// 24 bit, LUT8: leave it to cybergraphics
	}
}


bool driver_chunky::show_locked(ULONG y, ULONG rows, ULONG x0, ULONG x1)
{
	ULONG base = 0, pitch = 0, pixfmt = ~0, w = 0, h = 0;
	APTR lock = LockBitMapTags(the_screen->RastPort.BitMap,
		LBMI_BASEADDRESS, (ULONG)&base, LBMI_BYTESPERROW, (ULONG)&pitch,
		LBMI_PIXFMT, (ULONG)&pixfmt, LBMI_WIDTH, (ULONG)&w, LBMI_HEIGHT, (ULONG)&h, TAG_END);
	if (lock == NULL)
		return false;
	const int fmt = vd_format(pixfmt);
	const bool ok = fmt != VD_NONE && base && x1 <= w && y + rows <= h;
	if (ok) {
		const ULONG depth = cur_depth, rb = bpr, n = x1 - x0;
		UBYTE *dst = (UBYTE *)base + y * pitch + x0 * vd_bytes(fmt);
		const UBYTE *src = shadow + y * rb;
		if (depth <= VDEPTH_8BIT && lut_fmt != fmt) {
			for (int i = 0; i < 256; i++)
				lut[i] = vd_pack888(fmt, palette[i]);
			lut_fmt = fmt;
		}
		for (ULONG r = 0; r < rows; r++, src += rb, dst += pitch)
			if (depth == VDEPTH_32BIT)
				vd_row_888(fmt, (const vd_u32 *)src + x0, dst, n);
			else if (depth == VDEPTH_16BIT)
				vd_row_555(fmt, (const UWORD *)src + x0, dst, n, (const vd_u32 *)tab15);
			else if (depth == VDEPTH_8BIT)
				vd_row_index(fmt, src + x0, dst, n, (const vd_u32 *)lut);
			else {
				vl_unpack_row(src + ((x0 << depth) >> 3), (UBYTE *)tmp, n, depth);
				vd_row_index(fmt, (UBYTE *)tmp, dst, n, (const vd_u32 *)lut);
			}
	}
	UnLockBitMap(lock);
	if (!told_fmt) {		// after the unlock: no OS calls while locked
		told_fmt = true;
		hlog("VIDEO directvideo: own screen pixel format %ld, row bytes %ld: %s", (long)pixfmt, (long)pitch,
			ok ? "converting into card memory" : "not a format we write, using cybergraphics");
	}
	return ok;
}


/*
 *  The Mac changed its colour depth or resolution (called from the Mac's driver
 *  call). Same buffer: only size, row bytes and pixel format change, and the
 *  presenter process adopts them in its next tick. Fails (the Mac stays in the
 *  old mode and gets an error) for a mode this driver was not built for.
 */
bool driver_chunky::set_mode(const video_mode &m)
{
	if ((unsigned)m.depth >= VL_DEPTHS || m.x > max_width)
		return false;
	if ((unsigned long)m.bytes_per_row * (m.y + 2) > buf_bytes)
		return false;
	if (m.depth == VDEPTH_16BIT && !tab15)
		return false;

	// Blank the part of the buffer the new format uses, so the old pixels are
	// not shown in the new format while the Mac redraws
	memset(buf, 0, (size_t)m.bytes_per_row * (m.y + 2));
	req_seq = req_seq + 1;		// odd: being written
	req_depth = m.depth;
	req_bpr = m.bytes_per_row;
	req_w = m.x;
	req_h = m.y;
	req_seq = req_seq + 1;		// even: published
	return true;
}


driver_base::driver_base(Amiga_monitor_desc &m)
 : monitor(m), mode(m.get_current_mode()), init_ok(false), the_win(NULL)
{
}

driver_base::~driver_base()
{
}


// Open window
driver_window::driver_window(Amiga_monitor_desc &m, int width, int height)
	: black_pen(-1), white_pen(-1), the_bitmap(NULL), own(NULL), driver_base(m)
{
	// Set absolute mouse mode
	ADBSetRelMouseMode(false);

	// A window that does not fit the Workbench screen does not open at all (a
	// 640x256 PAL Workbench). Take an interlaced two colour screen instead;
	// what is still not visible scrolls with the mouse.
	uint32 room_w, room_h;
	if (window_room(room_w, room_h) && ((uint32)width > room_w || (uint32)height > room_h)) {
		static ULONG colours[] = {		// pen 0 white, pen 1 black
			2UL << 16, 0xffffffff, 0xffffffff, 0xffffffff, 0, 0, 0, 0
		};
		own = OpenScreenTags(NULL,
			SA_DisplayID, HIRESLACE_KEY,
			SA_Width, width < 640 ? 640 : width,
			SA_Height, height,
			SA_Depth, 1,
			SA_Overscan, OSCAN_TEXT,
			SA_AutoScroll, true,
			SA_Colors32, (ULONG)colours,
			SA_Quiet, true,
			SA_Title, (ULONG)GetString(STR_WINDOW_TITLE),
			TAG_END
		);
		hlog("VIDEO %ldx%ld does not fit the Workbench screen: own interlaced screen %s",
			(long)width, (long)height, own ? "opened" : "did NOT open");
	}

	// Open window
	if (own)
		the_win = OpenWindowTags(NULL,
			WA_Left, 0, WA_Top, 0,
			WA_Width, width, WA_Height, height,
			WA_SimpleRefresh, true,
			WA_NoCareRefresh, true,
			WA_Borderless, true,
			WA_Activate, true,
			WA_RMBTrap, true,
			WA_ReportMouse, true,
			WA_CustomScreen, (ULONG)own,
			TAG_END
		);
	else
		the_win = OpenWindowTags(NULL,
		WA_Left, 0, WA_Top, 0,
		WA_InnerWidth, width, WA_InnerHeight, height,
		WA_SimpleRefresh, true,
		WA_NoCareRefresh, true,
		WA_Activate, true,
		WA_RMBTrap, true,
		WA_ReportMouse, true,
		WA_DragBar, true,
		WA_DepthGadget, true,
			WA_CloseGadget, true,
		WA_SizeGadget, false,
		WA_Title, (ULONG)GetString(STR_WINDOW_TITLE),
		TAG_END
	);
	if (the_win == NULL) {
		init_ok = false;
		ErrorAlert(STR_OPEN_WINDOW_ERR);
		return;
	}

	// Create bitmap ("height + 2" for safety)
	the_bitmap = AllocBitMap(width, height + 2, 1, BMF_CLEAR, NULL);
	if (the_bitmap == NULL) {
		init_ok = false;
		ErrorAlert(STR_NO_MEM_ERR);
		return;
	}

	// Add resolution and set VideoMonitor
	monitor.set_mac_frame_base((uint32)the_bitmap->Planes[0]);

	// Set FgPen and BgPen
	if (own) {
		SetAPen(the_win->RPort, 1);
		SetBPen(the_win->RPort, 0);
		ScreenToFront(own);
		SetPointer(the_win, null_pointer, 1, 16, 0, 0);
		amitosh_alert_win = the_win;
	} else {
		black_pen = ObtainBestPenA(the_win->WScreen->ViewPort.ColorMap, 0, 0, 0, NULL);
		white_pen = ObtainBestPenA(the_win->WScreen->ViewPort.ColorMap, 0xffffffff, 0xffffffff, 0xffffffff, NULL);
		SetAPen(the_win->RPort, black_pen);
		SetBPen(the_win->RPort, white_pen);
	}
	SetDrMd(the_win->RPort, JAM2);

	init_ok = true;
}


driver_window::~driver_window()
{
	// Window mode, free bitmap
	if (the_bitmap) {
		WaitBlit();
		FreeBitMap(the_bitmap);
	}

	// Free pens and close window
	if (the_win) {
		if (!own) {
			ReleasePen(the_win->WScreen->ViewPort.ColorMap, black_pen);
			ReleasePen(the_win->WScreen->ViewPort.ColorMap, white_pen);
		}

		if (amitosh_alert_win == the_win)
			amitosh_alert_win = NULL;
		CloseWindow(the_win);
		the_win = NULL;
	}
	if (own)
		CloseScreen(own);
}


#if HAVE_P96API
// Open PIP (requires Picasso96)
driver_pip::driver_pip(Amiga_monitor_desc &m, int width, int height)
	: driver_base(m)
{
	// Set absolute mouse mode
	ADBSetRelMouseMode(false);

	D(bug("driver_pip(%ld,%ld)\n", (long)width, (long)height));

	// Open window
	ULONG error = 0;
	the_win = p96PIP_OpenTags(
		P96PIP_SourceFormat, RGBFB_R5G5B5,
		P96PIP_SourceWidth, width,
		P96PIP_SourceHeight, height,
		P96PIP_ErrorCode, (ULONG)&error,
		P96PIP_AllowCropping, true,
		WA_Left, 0, WA_Top, 0,
		WA_InnerWidth, width, WA_InnerHeight, height,
		WA_SimpleRefresh, true,
		WA_NoCareRefresh, true,
		WA_Activate, true,
		WA_RMBTrap, true,
		WA_ReportMouse, true,
		WA_DragBar, true,
		WA_DepthGadget, true,
			WA_CloseGadget, true,
		WA_SizeGadget, false,
		WA_Title, (ULONG)GetString(STR_WINDOW_TITLE),
		WA_PubScreenName, (ULONG)"Workbench",
		TAG_END
	);
	if (the_win == NULL || error) {
		init_ok = false;
		ErrorAlert(STR_OPEN_WINDOW_ERR);
		return;
	}

	// Find bitmap
	p96PIP_GetTags(the_win, P96PIP_SourceBitMap, (ULONG)&the_bitmap, TAG_END);

	// Add resolution and set VideoMonitor
	monitor.set_mac_frame_base(p96GetBitMapAttr(the_bitmap, P96BMA_MEMORY));

	init_ok = true;
}

driver_pip::~driver_pip()
{
	// Close PIP
	if (the_win)
		p96PIP_Close(the_win);
}


// Open Picasso96 screen
driver_screen_p96::driver_screen_p96(Amiga_monitor_desc &m, ULONG mode_id)
	: driver_base(m)
{
	// Set relative mouse mode
	ADBSetRelMouseMode(true);

	// Check if the mode is one we can handle
	if (!check_modeid_p96(mode_id))
		{
		init_ok = false;
		ErrorAlert(STR_WRONG_SCREEN_FORMAT_ERR);
		return;
		}

	// Yes, get width and height
	uint32 depth = p96GetModeIDAttr(mode_id, P96IDA_DEPTH);
	uint32 width = p96GetModeIDAttr(mode_id, P96IDA_WIDTH);
	uint32 height = p96GetModeIDAttr(mode_id, P96IDA_HEIGHT);

	// Open screen
	the_screen = p96OpenScreenTags(
		P96SA_DisplayID, mode_id,
		P96SA_Title, (ULONG)GetString(STR_WINDOW_TITLE),
		P96SA_Quiet, true,
		P96SA_NoMemory, true,
		P96SA_NoSprite, true,
		P96SA_Exclusive, true,
		TAG_END
	);
	if (the_screen == NULL) {
		ErrorAlert(STR_OPEN_SCREEN_ERR);
		init_ok = false;
		return;
	}

	// Open window
	the_win = OpenWindowTags(NULL,
		WA_Left, 0, WA_Top, 0,
		WA_Width, width, WA_Height, height,
		WA_SimpleRefresh, true,
		WA_NoCareRefresh, true,
		WA_Borderless, true,
		WA_Activate, true,
		WA_RMBTrap, true,
		WA_ReportMouse, true,
		WA_CustomScreen, (ULONG)the_screen,
		TAG_END
	);
	if (the_win == NULL) {
		ErrorAlert(STR_OPEN_WINDOW_ERR);
		init_ok = false;
		return;
	}

	ScreenToFront(the_screen);
	amitosh_alert_win = the_win;

	// Add resolution and set VideoMonitor
	monitor.set_mac_frame_base(p96GetBitMapAttr(the_screen->RastPort.BitMap, P96BMA_MEMORY));

	init_ok = true;
}


driver_screen_p96::~driver_screen_p96()
{
	// Close window
	if (the_win)
		{
		if (amitosh_alert_win == the_win)
			amitosh_alert_win = NULL;
		CloseWindow(the_win);
		the_win = NULL;
		}

	// Close screen
	if (the_screen) {
		p96CloseScreen(the_screen);
		the_screen = NULL;
	}
}


void driver_screen_p96::set_palette(uint8 *pal, int num)
{
	// Convert palette to 32 bits
	ULONG table[2 + 256 * 3];
	table[0] = num << 16;
	table[num * 3 + 1] = 0;
	for (int i=0; i<num; i++) {
		table[i*3+1] = pal[i*3] * 0x01010101;
		table[i*3+2] = pal[i*3+1] * 0x01010101;
		table[i*3+3] = pal[i*3+2] * 0x01010101;
	}

	// And load it
	LoadRGB32(&the_screen->ViewPort, table);
}


#endif // HAVE_P96API

// Open CyberGraphX screen
void driver_screen_cgfx::fail(ULONG message)
{
	if (soft)
		hlog("VIDEO directvideo: cannot draw directly (%s), falling back", GetString(message));
	else
		ErrorAlert(message);
	init_ok = false;
}

driver_screen_cgfx::driver_screen_cgfx(Amiga_monitor_desc &m, ULONG mode_id, bool soft_fail)
	: driver_base(m), the_screen(NULL), pin(NULL), soft(soft_fail), base(0)
{
	D(bug("driver_screen_cgfx/%ld: mode_id=%08lx\n", __LINE__, mode_id));

	// Absolute coordinates: relative mouse mode crashed Mac OS during boot
	ADBSetRelMouseMode(false);

	// Check if the mode is one we can handle
	if (!check_modeid_cgfx(mode_id))
		{
		fail(STR_WRONG_SCREEN_FORMAT_ERR);
		return;
		}

	// Yes, get width and height
	uint32 depth = GetCyberIDAttr(CYBRIDATTR_DEPTH, mode_id);
	uint32 width = GetCyberIDAttr(CYBRIDATTR_WIDTH, mode_id);
	uint32 height = GetCyberIDAttr(CYBRIDATTR_HEIGHT, mode_id);

	// Open screen
	the_screen = OpenScreenTags(NULL,
		SA_DisplayID, mode_id,
		SA_Depth, depth > 8 ? depth : 8,	// default would be a 2-colour screen
		SA_Title, (ULONG)GetString(STR_WINDOW_TITLE),
		SA_Quiet, true,
		SA_Exclusive, true,
		TAG_END
	);
	if (the_screen == NULL) {
		fail(STR_OPEN_SCREEN_ERR);
		return;
	}

	// Open window
	the_win = OpenWindowTags(NULL,
		WA_Left, 0, WA_Top, 0,
		WA_Width, width, WA_Height, height,
		WA_SimpleRefresh, true,
		WA_NoCareRefresh, true,
		WA_Borderless, true,
		WA_Activate, true,
		WA_RMBTrap, true,
		WA_ReportMouse, true,
		WA_CustomScreen, (ULONG)the_screen,
		TAG_END
	);
	if (the_win == NULL) {
		fail(STR_OPEN_WINDOW_ERR);
		return;
	}

	ScreenToFront(the_screen);
	amitosh_alert_win = the_win;
	// Hide the mouse pointer. Sprite data must be Chip memory with a real size
	SetPointer(the_win, null_pointer, 1, 16, 0, 0);

	// Set VideoMonitor
	ULONG frame_base = 0, card_pitch = 0, card_fmt = ~0;
	APTR handle = LockBitMapTags(the_screen->RastPort.BitMap,
		LBMI_BASEADDRESS, (ULONG)&frame_base,
		LBMI_BYTESPERROW, (ULONG)&card_pitch,
		LBMI_PIXFMT, (ULONG)&card_fmt,
		TAG_END
	);
	// PrismRTG moves bitmaps that are not on display out of card memory unless
	// they are locked, but the Mac keeps writing to this address. A Prism lock
	// is only a counter and blocks nothing, so hold it until we close (ShapeShifter
	// 3.24 does the same). On CyberGraphX and Picasso96 long locks are not allowed.
	if (prism_rtg && handle)
		pin = handle;
	else if (handle)
		UnLockBitMap(handle);

	D(bug("driver_screen_cgfx/%ld: frame_base=%08lx\n", __LINE__, frame_base));

#ifdef AMITOSH_TRACE
	{
		ULONG base = 0, bpr = 0, w = 0, h = 0, d = 0;
		APTR lh = LockBitMapTags(the_screen->RastPort.BitMap, LBMI_BASEADDRESS, (ULONG)&base,
			LBMI_BYTESPERROW, (ULONG)&bpr, LBMI_WIDTH, (ULONG)&w, LBMI_HEIGHT, (ULONG)&h, LBMI_DEPTH, (ULONG)&d, TAG_END);
		if (lh) UnLockBitMap(lh);
		kprintf("SCREEN id %lx mode %lux%lu mac %lux%lu bpr %lu; bitmap base %lx bpr %lu %lux%lu d%lu lock %lx\n",
			mode_id, width, height, (ULONG)mode.x, (ULONG)mode.y, (ULONG)mode.bytes_per_row, base, bpr, w, h, d, (ULONG)lh);
	}
#endif
	if (soft) {
		const ULONG bytes = mode.depth == VDEPTH_32BIT ? 4 : mode.depth == VDEPTH_16BIT ? 2 : 1;
		hlog("VIDEO directvideo: mode %08lx, pixel format %ld, card row bytes %ld, Mac row bytes %ld",
			mode_id, (long)card_fmt, (long)card_pitch, (long)mode.bytes_per_row);
		if (handle == NULL || !frame_base || card_fmt != exact_pixfmt(mode.depth) || width < mode.x || height < mode.y
				|| !vd_pitch_ok(card_pitch, mode.x, bytes) || !monitor.adopt_row_bytes(card_pitch)) {
			fail(STR_WRONG_SCREEN_FORMAT_ERR);
			return;
		}
		base = frame_base;
		hlog("VIDEO directvideo: the Mac draws straight into card memory at %08lx", frame_base);
	} else
	// Never let the Mac draw into a screen that is smaller than it thinks
	{
		ULONG bpr = GetBitMapAttr(the_screen->RastPort.BitMap, BMA_WIDTH);
		APTR lh = LockBitMapTags(the_screen->RastPort.BitMap, LBMI_BYTESPERROW, (ULONG)&bpr, TAG_END);
		if (lh)
			UnLockBitMap(lh);
		if (width < mode.x || height < mode.y || bpr != mode.bytes_per_row) {
			ErrorAlert(STR_WRONG_SCREEN_FORMAT_ERR);
			init_ok = false;
			return;
		}
	}

	monitor.set_mac_frame_base(frame_base);

	init_ok = true;
}


/* The Mac keeps the address it was given: report a card that moved the bitmap */
void driver_screen_cgfx::check()
{
	if (!soft || the_screen == NULL)
		return;
	ULONG now = 0;
	APTR lock = LockBitMapTags(the_screen->RastPort.BitMap, LBMI_BASEADDRESS, (ULONG)&now, TAG_END);
	if (lock == NULL)
		return;
	UnLockBitMap(lock);
	if (now != base)
		hlog("VIDEO directvideo: WARNING the screen bitmap is at %08lx now, the Mac draws to %08lx", now, base);
}


driver_screen_cgfx::~driver_screen_cgfx()
{
	D(bug("~driver_screen_cgfx/%ld: \n", __LINE__));

	if (pin) {
		UnLockBitMap(pin);
		pin = NULL;
	}

	// Close window
	if (the_win)
		{
		if (amitosh_alert_win == the_win)
			amitosh_alert_win = NULL;
		CloseWindow(the_win);
		the_win = NULL;
		}

	// Close screen
	if (the_screen) {
		CloseScreen(the_screen);
		the_screen = NULL;
	}
}


void driver_screen_cgfx::set_palette(uint8 *pal, int num)
{
	// Convert palette to 32 bits
	static ULONG table[2 + 256 * 3];	// static: we run on a small Mac stack
	table[0] = num << 16;
	table[num * 3 + 1] = 0;
	for (int i=0; i<num; i++) {
		table[i*3+1] = pal[i*3] * 0x01010101;
		table[i*3+2] = pal[i*3+1] * 0x01010101;
		table[i*3+3] = pal[i*3+2] * 0x01010101;
	}

	// And load it
	LoadRGB32(&the_screen->ViewPort, table);
}
