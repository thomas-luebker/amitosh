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

#include "keylayout.h"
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
#include "wheel_amiga.h"
#include "video_logic.h"
#include "video_direct.h"
#include "present_sched.h"
#include "qdaccel_amiga.h"
#include <proto/timer.h>
#include <inline/timer.h>

#define DEBUG 0
#include "debug.h"

extern "C" volatile uint32 FlushCounts[];	// main_amiga.cpp
extern "C" volatile uint32 FlineMacCount, FlineMacPC;	// main_amiga.cpp, asm_support.asm
extern "C" volatile uint32 MacExcCount, MacExcVector, MacExcPC, MacExcAddr;
extern "C" volatile uint32 *volatile Abs4Data;		// main_amiga.cpp (abs4_guard.h): count, last value
extern uint32 aline_traps(void);			// main_amiga.cpp
extern void TickHeartbeat(void);			// main_amiga.cpp
extern void SuperHeartbeat(void);			// super_amiga.cpp

// Pref "directvideo" (docs/SUPERVISOR.md port 3). Off: every path as before.
static bool direct_video = false;
// Presenter work since the last heartbeat
static ULONG stat_bands, stat_pixels, stat_locked, stat_api, stat_eclocks, stat_frames, stat_efreq;
// ... and its schedule (present_sched.h): bands in the frame at each tick, looked at, cursor areas changed
static ULONG stat_all, stat_looked, stat_cursor, stat_busy;
// changes found by the schedule, and how late at most (ms since the band's last look, sum and max)
static ULONG stat_found, stat_late_ms, stat_late_max;
// clicks after which a change was found, and after how many ms (sum, max): menus, buttons, windows
static ULONG stat_clicks, stat_click_ms, stat_click_max;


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


extern volatile int KeyLayoutMac;			// main_amiga.cpp: the Mac's keyboard layout (keylayout.h)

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
	// Microseconds to the next refresh tick (the chunky presenter slows down when nothing happens)
	virtual ULONG tick_us() { return 16667 * frame_skip; }
	// Input arrived: true if the next tick should come at once (it was slowed down)
	virtual bool wake() { return false; }
	// Where the Mac's pixel (0,0) is in the window, and how many Amiga pixels one Mac pixel is
	virtual int org_x() { return the_win ? the_win->BorderLeft : 0; }
	virtual int org_y() { return the_win ? the_win->BorderTop : 0; }
	virtual int scale() { return 1; }
	// The full screen hotkey: window <-> own screen. Only the chunky presenter can
	virtual bool toggle_screen(struct MsgPort *port) { return false; }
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
	int org_x() { return left; }
	int org_y() { return top; }
	int scale() { return zoom; }
	bool toggle_screen(struct MsgPort *port);
	// The presenter repaints only what changed, so a window must be told when a
	// part of it was uncovered
	ULONG extra_idcmp() { return screen_id ? 0 : IDCMP_REFRESHWINDOW; }
	// On an own screen the guest hung at the click after a requester was closed:
	// no requester there, the quit is immediate
	bool can_ask() { return screen_id == 0; }

private:
	bool open_display(ULONG w, ULONG h, int pos_x, int pos_y, struct Screen **scr, struct Window **win);
	void swap_display(struct Screen *new_screen, struct Window *new_win, struct MsgPort *port);
	void place(void);			// left, top and zoom for the_win
	// One area of the frame (rows y.., columns x0 to x1, at most 16 rows): has it
	// changed since the shadow copy? If so copy it and show it. "all": show it anyway.
	bool area(ULONG y, ULONG rows, ULONG x0, ULONG x1, ULONG draw_w, bool all);
	void paint(ULONG y, ULONG rows, ULONG x0, ULONG x1);	// from the shadow copy
	void show_zoomed(ULONG y, ULONG rows, ULONG x0, ULONG x1);
	ULONG cursor_areas(ULONG draw_w, ULONG draw_h);	// around the Mac's mouse, every tick
	struct ps_sched ps;			// which bands to look at (present_sched.h)
	ULONG quiet;				// ticks without input, change or mouse movement
	ULONG last_tick;			// E clock at the last tick (the budget grows with the time passed)
	ULONG tick_us() { return quiet >= idle_after() ? 2 * 16667 * frame_skip : 16667 * frame_skip; }
	ULONG idle_after() { return 60 / (frame_skip > 0 ? frame_skip : 1); }	// one second of ticks
	bool wake() { const bool slow = quiet >= idle_after(); quiet = 0; return slow; }
	ULONG ps_rows;				// the frame height ps was made for
	ULONG ps_clicks, ps_keys;		// ADBClicks, ADBKeys seen
	int mouse_h[3], mouse_v[3];		// the Mac's mouse at this and the last two ticks
	ULONG eclock_freq;
	ULONG screen_id;			// 0 = Workbench window
	int zoom;				// 1, or 2: a small Mac size twice as large in a window (pref scale2x)
	int win_x, win_y;			// where the Workbench window was before full screen
	UBYTE *row8;				// one row of colour indexes (zoom with 1 to 4 bits)
	ULONG win_w, win_h;			// size of the open window (Mac size unless a reopen failed)
	void visible(ULONG &w, ULONG &h);	// the part of the frame the window can show
	ULONG max_width;			// widest resolution offered (size of tmp)
	struct Screen *the_screen;
	UBYTE *buf, *shadow;
	bool buf_abs, shadow_abs;		// near_alloc: free with FreeMem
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
	ULONG lut[256];			// palette in the card's pixel format
	int lut_fmt;
	bool told_fmt;
	void show(ULONG y, ULONG rows, ULONG x0, ULONG x1);
	bool show_locked(ULONG y, ULONG rows, ULONG x0, ULONG x1);
	bool show_window(ULONG y, ULONG rows, ULONG x0, ULONG x1);
	void convert_rows(int fmt, UBYTE *dst, ULONG pitch, ULONG y, ULONG rows, ULONG x0, ULONG n);
	bool told_win;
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
extern volatile int amiga_quit_request;			// main_amiga.cpp
extern volatile uint32 agent_irqs;				// agent_amiga.cpp
#include "../../amiga/report.h"
#include "macos_util.h"
extern volatile int freeze_test_spin;			// below; emul_op.cpp spins on it
#include "../../amiga/report_logic.h"
extern "C" int hlog_tail_copy(char *dst, int max);	// kprintf.c
extern "C" const char amitosh_version[];		// main_amiga.cpp
extern void KeepCodeResident(const char *why);	// main_amiga.cpp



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
	wheel_init();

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

			// Mac OS draws its menu bar, dialogs and the Finder for at least 512x384.
			// On a smaller own screen it writes past the end of the card's picture:
			// 8.1 on a 320x240 mode took the A4000's DOS device list with it (2026-12-14).
			long sw = 0, sh = 0;
#if HAVE_P96API
			if (default_display_type == DISPLAY_SCREEN_P96) {
				sw = p96GetModeIDAttr(screen_mode_id, P96IDA_WIDTH);
				sh = p96GetModeIDAttr(screen_mode_id, P96IDA_HEIGHT);
			} else
#endif
			{
				sw = GetCyberIDAttr(CYBRIDATTR_WIDTH, screen_mode_id);
				sh = GetCyberIDAttr(CYBRIDATTR_HEIGHT, screen_mode_id);
			}
			if (sw < 512 || sh < 384) {
				static char msg[200];
				sprintf(msg, "The screen mode in the settings is %ld x %ld. The Macintosh needs at least 512 x 384. "
					"Please choose a larger screen mode on the Macintosh page of the settings.", sw, sh);
				hlog("ERROR VIDEO screen mode %08lx is %ldx%ld, smaller than 512x384: not started",
					(long)screen_mode_id, sw, sh);
				ErrorAlert(msg);
				return false;
			}
		}
	}

	// The same for a window: nothing smaller than the compact Mac's 512x342
	if (!classic && default_display_type == DISPLAY_WINDOW && (window_width < 512 || window_height < 342)) {
		hlog("VIDEO window %ldx%ld is too small for the Mac, using 512x384", (long)window_width, (long)window_height);
		window_width = 512;
		window_height = 384;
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

	// A report or freeze report still being written runs our code: wait for it
	freeze_test_spin = 0;
	report_state_hook = NULL;
	if (!report_wait(10))
		KeepCodeResident("the report worker is still running");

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

#define IDCMP_FLAGS (IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY | IDCMP_CLOSEWINDOW | IDCMP_INACTIVEWINDOW | wheel_idcmp())
#ifndef IDCMP_EXTENDEDMOUSE
#define IDCMP_EXTENDEDMOUSE 0x08000000
#define IMSGCODE_INTUIWHEELDATA (1 << 15)
struct IntuiWheelData { UWORD Version; UWORD Reserved; WORD WheelX; WORD WheelY; };
#endif

// The user's mouse, in Mac coordinates. Held back while the wheel clicks a scroll arrow.
static void mac_mouse(int x, int y)
{
	if (!wheel_mouse(x, y))
		ADBMouseMoved(x, y);
}

/*
 *  "Really quit?" for the close gadget and the quit hotkey. A system requester
 *  that the presenter process polls, so the display keeps being refreshed and
 *  the Mac keeps running behind it. It opens on the screen of the Mac window,
 *  Window mode only (see can_ask). Ctrl-C / break does not come through here.
 *
 *  Choices: "Shut down Mac" asks the Mac for Special > Shut Down (the Mac quits its
 *  programs, which ask about unsaved documents; Amitosh quits when the Mac powers
 *  off, as after a Shut Down from the Mac's menu), "Quit now" quits at once (as
 *  Ctrl-C, for a Mac that does not respond), "Cancel". If the Mac has not shut
 *  down after SHUTDOWN_WAIT seconds, a second requester offers "Quit now" again.
 *  On an own screen (no requester there) the hotkey asks the Mac to shut down,
 *  and the hotkey once more quits at once.
 */
#define SHUTDOWN_WAIT 20

static struct Window *quit_req = NULL;
static int quit_req_kind = 0;			// 0 = quit question, 1 = the Mac has not shut down yet
static ULONG shutdown_since = 0;		// seconds (CurrentTime) since the Mac was asked, 0 = not asked
static bool shutdown_told = false;		// own screen: the timeout was logged
static struct Window *shut_title_win = NULL;	// the window whose title says "shutting down"
static STRPTR shut_title_old = NULL;

static ULONG now_secs(void)
{
	ULONG secs, micros;
	CurrentTime(&secs, &micros);
	return secs ? secs : 1;
}

static void shutdown_title(bool on)
{
	if (on && drv && drv->the_win && drv->can_ask()) {
		if (shut_title_win != drv->the_win) {
			shut_title_win = drv->the_win;
			shut_title_old = drv->the_win->Title;
		}
		SetWindowTitles(drv->the_win, (CONST_STRPTR)GetString(STR_QUIT_SHUTTING_DOWN), (CONST_STRPTR)~0);
	} else if (!on && shut_title_win) {
		if (drv && drv->the_win == shut_title_win)
			SetWindowTitles(shut_title_win, shut_title_old, (CONST_STRPTR)~0);
		shut_title_win = NULL;
	}
}

static void start_mac_shutdown(void)
{
	hlog("PRESENTER Shut down Mac chosen: asking the Mac for Special > Shut Down, Amitosh quits after it "
		"(Quit now is offered again after %ld s)", (long)SHUTDOWN_WAIT);
	appdrop_request_shutdown();		// taken at the Mac's next task time
	shutdown_since = now_secs();
	shutdown_told = false;
	shutdown_title(true);
}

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

static bool quit_requester_build(int kind)
{
	static struct EasyStruct es;
	es.es_StructSize = sizeof(struct EasyStruct);
	es.es_Flags = 0;
	es.es_Title = (UBYTE *)GetString(STR_QUIT_REQ_TITLE);
	es.es_TextFormat = (UBYTE *)GetString(kind ? STR_QUIT_WAIT_TEXT : STR_QUIT_REQ_TEXT);
	es.es_GadgetFormat = (UBYTE *)GetString(kind ? STR_QUIT_WAIT_GADGETS : STR_QUIT_REQ_GADGETS);
	struct Window *w = BuildEasyRequestArgs(drv->the_win, &es, 0, NULL);
	if (w == NULL || w == (struct Window *)1)
		return false;
	quit_req = w;
	quit_req_kind = kind;
	ClearPointer(drv->the_win);
	ScreenToFront(w->WScreen);
	ActivateWindow(w);
	return true;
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
		if (shutdown_since) {
			hlog("PRESENTER own screen, quit hotkey again while the Mac shuts down: quitting now");
			RequestQuit();
		} else {
			hlog("PRESENTER own screen, no requester: the quit hotkey asks the Mac to shut down "
				"(the hotkey again quits at once)");
			start_mac_shutdown();
		}
		return;
	}
	// The releases of the hotkey's keys would go to the requester
	ADBKeyUp(0x36); ADBKeyUp(0x37); ADBKeyUp(0x38); ADBKeyUp(0x3a);
	ADBMouseUp(0);

	if (!quit_requester_build(0)) {
		hlog("PRESENTER the quit requester did not open: not quitting");
		return;
	}
	hlog("PRESENTER asking before quitting");
}

static void quit_requester_poll(void)
{
	// The Mac was asked to shut down and is still running after SHUTDOWN_WAIT seconds
	if (shutdown_since && !quit_req && now_secs() - shutdown_since >= SHUTDOWN_WAIT) {
		if (drv->can_ask()) {
			shutdown_since = now_secs();		// asked again after another wait if "Keep waiting"
			ADBKeyUp(0x36); ADBKeyUp(0x37); ADBKeyUp(0x38); ADBKeyUp(0x3a);
			ADBMouseUp(0);
			if (quit_requester_build(1))
				hlog("PRESENTER the Mac has not shut down after %ld s: offering Quit now again", (long)SHUTDOWN_WAIT);
			else
				hlog("PRESENTER the Mac has not shut down after %ld s (no requester)", (long)SHUTDOWN_WAIT);
		} else if (!shutdown_told) {
			shutdown_told = true;
			hlog("PRESENTER the Mac has not shut down after %ld s: the quit hotkey quits at once", (long)SHUTDOWN_WAIT);
		}
	}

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
	const int kind = quit_req_kind;
	quit_requester_close();
	if (kind == 0) {
		if (r == 1)
			start_mac_shutdown();
		else if (r == 2) {
			hlog("PRESENTER Quit now confirmed: asking the emulation task to quit");
			RequestQuit();
		} else
			hlog("PRESENTER quit cancelled");
	} else {
		if (r == 1)
			hlog("PRESENTER keep waiting for the Mac to shut down");
		else if (r == 2) {
			hlog("PRESENTER Quit now while waiting for the Mac to shut down: asking the emulation task to quit");
			RequestQuit();
		} else {
			// the Shut Down was cancelled on the Mac (or the user wants it back): stop waiting
			const int untaken = appdrop_cancel_shutdown();
			shutdown_since = 0;
			shutdown_title(false);
			hlog("PRESENTER back to the Mac: no longer waiting for it to shut down%s",
				untaken ? " (the Mac had not taken the request yet, withdrawn)" : "");
		}
	}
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

// Raw stack of the last task exception: the interrupted PC is among the values
// that fall into the Mac ROM or RAM ("code" lists those, in stack order)
static void exc_guess(ULONG st[48], ULONG code[8], ULONG *pcp, ULONG *excsp)
{
	Forbid();
	memcpy(st, ExcStack, 48 * sizeof(ULONG));
	*excsp = exc_count;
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
	*pcp = pc;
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
	ULONG st[48], code[8], pc, excs;
	exc_guess(st, code, &pc, &excs);
	hlog("HEARTBEAT exc: mac pc %08lx (guess), %lu exceptions, in_emulop %lu, rom %08lx, ram %08lx, code %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx",
		pc, excs, (ULONG)in_emulop, (ULONG)ROMBaseMac, (ULONG)RAMBaseMac,
		code[0], code[1], code[2], code[3], code[4], code[5], code[6], code[7]);
	volatile uint32 *a4 = Abs4Data;
	if (a4 && a4[0])		// Mac OS 8.1 Setup Assistant: was a Guru 80000004 and an Amiga reboot
		hlog("HEARTBEAT abs4: the Mac overwrote address 4 (ExecBase) %lu times, last value %lx, put back",
			(ULONG)a4[0], (ULONG)a4[1]);
	if (FlineMacCount) {	// a Sad Mac 0000000F/0000000A starts here
		const ULONG fpc = FlineMacPC;
		const bool rom = fpc >= ROMBaseMac && fpc < ROMBaseMac + ROMSize;
		hlog("HEARTBEAT fline: %lu F-line exceptions passed to the Mac, last at %08lx (%s %08lx), opcode %04lx",
			(ULONG)FlineMacCount, fpc, rom ? "rom" : "ram", rom ? fpc - ROMBaseMac : fpc - RAMBaseMac,
			(fpc >= RAMBaseMac && fpc < ROMBaseMac + ROMSize && !(fpc & 1)) ? (ULONG)*(const uint16 *)fpc : 0UL);
	}
	// Mac address 0 changed. Once at every start is normal: the ROM patch at $CCAA
	// (rom_patches.cpp) makes the long at 0 a fake master pointer to ScratchMem, so a
	// NIL handle writes there and not into the ROM. Anything else is logged (a jump
	// to 0 runs what is stored there).
	extern uint8 *ScratchMem;
	if (ZeroWatch.n > 1 || (ZeroWatch.n == 1 && ZeroWatch.e[0].value != (ULONG)ScratchMem)) {
		const ULONG n = ZeroWatch.n < ZERO_WATCH_MAX ? ZeroWatch.n : ZERO_WATCH_MAX;
		hlog("HEARTBEAT zero: Mac address 0 changed %lu times, now %08lx (ScratchMem %08lx)", (ULONG)ZeroWatch.n,
			*(volatile ULONG *)0, (ULONG)ScratchMem);
		for (ULONG i = 0; i < n; i++) {
			const ZeroWatchEntry &e = ZeroWatch.e[i];
			hlog("HEARTBEAT zero %lu: %08lx -> %08lx %s EmulOp %04lx (pc %08lx)%s, previous EmulOp %04lx (pc %08lx), op #%lu, Mac ticks %lu",
				i, e.old, e.value, e.inside ? "inside" : "before", e.opcode & 0xffff, e.pc,
				e.inside ? "" : ", i.e. Mac code after", e.prev_opcode & 0xffff, e.prev_pc, e.ops, e.ticks);
		}
	}
#ifdef AMITOSH_LOWWATCH
	{
		const volatile UBYTE *lw = (const volatile UBYTE *)0x2000;
		ULONG n = 0, lo = 0, hi = 0;
		for (ULONG i = 0; i < 0x2000; i++)
			if (lw[i] != 0xa5) {
				if (!n) lo = i;
				hi = i;
				n++;
			}
		hlog("HEARTBEAT lowwatch: %lu bytes of $2000-$3FFF changed, first $%04lx last $%04lx", n, lo + 0x2000, hi + 0x2000);
		ULONG runs = 0;
		for (ULONG i = 0; i < 0x2000 && runs < 12; ) {
			if (lw[i] == 0xa5) { i++; continue; }
			ULONG j = i;
			while (j < 0x2000 && lw[j] != 0xa5) j++;
			hlog("HEARTBEAT lowwatch run $%04lx-$%04lx: %02lx %02lx %02lx %02lx", i + 0x2000, j - 1 + 0x2000,
				(ULONG)lw[i], (ULONG)lw[i+1], (ULONG)lw[i+2], (ULONG)lw[i+3]);
			runs++;
			i = j;
		}
	}
#endif
	if (MacExcCount) {	// "error type 4/5/6": zero divide, CHK, TRAPV in Mac code
		const ULONG a = MacExcAddr;
		const bool rom = a >= ROMBaseMac && a < ROMBaseMac + ROMSize;
		const bool mac = a >= RAMBaseMac && a < ROMBaseMac + ROMSize && !(a & 1);
		hlog("HEARTBEAT macexc: %lu zero divide/CHK/TRAPV passed to the Mac, last vector %lu at %08lx (%s %08lx), next pc %08lx, code %08lx %08lx",
			(ULONG)MacExcCount, (ULONG)MacExcVector, a, rom ? "rom" : "ram", rom ? a - ROMBaseMac : a - RAMBaseMac,
			(ULONG)MacExcPC, mac ? *(const ULONG *)a : 0UL, mac ? *(const ULONG *)(a + 4) : 0UL);
	}
	for (int i = 0; i < 48; i += 12)
		hlog("HEARTBEAT stack %02ld: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx", (long)i,
			st[i], st[i+1], st[i+2], st[i+3], st[i+4], st[i+5], st[i+6], st[i+7], st[i+8], st[i+9], st[i+10], st[i+11]);
}

/*
 *  Send report (hotkey Ctrl + Left Alt + Left Shift + R, the Send report button of
 *  Amitosh Control in the Mac, report.c) and the freeze report (SYS:Amitosh-Freeze.txt).
 *  Both are written by report.c's worker process: the presenter only formats
 *  text and never waits for a disk.
 */
volatile int report_requested = 0;		// set by Amitosh Control (host function 21), any context
volatile int freeze_test_spin = 0;		// pref freezetest: the Mac's 60 Hz interrupt spins while set (emul_op.cpp)
extern volatile int hang_test_go;		// pref hangtest (main_amiga.cpp)
extern void QuitWatch(void);			// main_amiga.cpp: forced quit, about once a second
extern void TickWatch(void);			// main_amiga.cpp: a stalled 60 Hz process is woken

static struct Window *info_req = NULL;	// "the report is in ..." (window mode)
static char info_text[1300];
static struct freeze_watch fwatch;		// survives the presenter's restart at a mode switch
static bool fwatch_ready = false;
static ULONG fwatch_last = 0;			// DateStamp ticks of the last look
static bool freeze_pending = false;		// a freeze report waits for the worker
static ULONG ftest_start = 0, ftest_until = 0;	// pref freezetest: when the spin starts / ends
static bool ftest_done = false;

// Bounded RawDoFmt into a buffer (fmt_check: fz_add)
struct fz_buf { char *p; int n, max; };
static void fz_add(fz_buf *b, const char *fmt, ...)
{
	static const UWORD put[] = { 0x16c0, 0x4e75 };	// move.b d0,(a3)+ ; rts
	char line[400];
	va_list a;
	va_start(a, fmt);
	RawDoFmt((CONST_STRPTR)fmt, (APTR)a, (void (*)())put, line);
	va_end(a);
	line[sizeof(line) - 1] = 0;
	int n = strlen(line);
	if (b->n + n > b->max - 1)
		n = b->max - 1 - b->n;
	if (n > 0) {
		memcpy(b->p + b->n, line, n);
		b->n += n;
		b->p[b->n] = 0;
	}
}

static ULONG ds_now(void)		// 1/50 s
{
	struct DateStamp ds;
	DateStamp(&ds);
	return (ULONG)ds.ds_Days * 4320000UL + (ULONG)ds.ds_Minute * 3000UL + (ULONG)ds.ds_Tick;
}

// The emulation's state in a few lines: machine.txt of the report, and the freeze report
static void emul_state(fz_buf *b)
{
	ULONG state, sigwait, sigrecvd, op, seq;
	BYTE pri;
	Forbid();
	state = MainTask->tc_State;
	sigwait = MainTask->tc_SigWait;
	sigrecvd = MainTask->tc_SigRecvd;
	pri = MainTask->tc_Node.ln_Pri;
	op = cur_op; seq = cur_op_seq;
	Permit();
	char word[5];
	word[0] = op >> 24; word[1] = op >> 16; word[2] = op >> 8; word[3] = op; word[4] = 0;
	fz_add(b, "  Mac Ticks %lu, EmulOps %lu, last EmulOp %04lx, doing %s (mark %lu), in EmulOp %lu\n",
		(ULONG)ReadMacInt32(0x16a), (ULONG)emul_op_count, (ULONG)emul_op_last & 0xffff, op ? word : "-", seq,
		(ULONG)in_emulop);
	fz_add(b, "  emulation task: state %ld (2 run, 3 ready, 4 wait), pri %ld, sigwait %08lx, sigrecvd %08lx, idle sleeping %s\n",
		(long)state, (long)pri, sigwait, sigrecvd, idle_waiting ? "yes" : "no");
	fz_add(b, "  Mac SR %04lx (interrupt mask %ld), InterruptFlags %08lx, Amiga 60 Hz ticks %lu, Mac interrupts %lu\n",
		(ULONG)EmulatedSR, (long)((EmulatedSR >> 8) & 7), (ULONG)InterruptFlags, (ULONG)tick_beats, (ULONG)agent_irqs);
	ULONG st[48], code[8], pc, excs;
	exc_guess(st, code, &pc, &excs);
	fz_add(b, "  mac pc %08lx (guess), %lu task exceptions, rom %08lx+%lx, ram %08lx+%lx\n",
		pc, excs, (ULONG)ROMBaseMac, (ULONG)ROMSize, (ULONG)RAMBaseMac, (ULONG)RAMSize);
	fz_add(b, "  code addresses on the stack: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\n",
		code[0], code[1], code[2], code[3], code[4], code[5], code[6], code[7]);
	if (drv) {
		const video_mode &m = drv->monitor.get_current_mode();
		fz_add(b, "  display: %s, %ldx%ld, depth code %ld\n", drv->can_ask() ? "window" : "own screen",
			(long)m.x, (long)m.y, (long)m.depth);
	}
	fz_add(b, "  freezes reported in this run: %lu\n", fwatch.count);
}

static int report_state(char *out, int max)
{
	fz_buf b = { out, 0, max };
	out[0] = 0;
	emul_state(&b);
	return b.n;
}

#define FZ_TASKS 40
struct fz_task { char name[28]; BYTE pri; UBYTE state; ULONG sigwait; };
static fz_task fz_tasks[FZ_TASKS];

static int copy_tasks(void)
{
	int n = 0;
	Disable();		// the task lists change in interrupts (Signal): a short Disable for the copy
	struct List *lists[2] = { &SysBase->TaskReady, &SysBase->TaskWait };
	struct Task *me = SysBase->ThisTask;
	strncpy(fz_tasks[n].name, me->tc_Node.ln_Name ? me->tc_Node.ln_Name : "?", 27);
	fz_tasks[n].name[27] = 0;
	fz_tasks[n].pri = me->tc_Node.ln_Pri;
	fz_tasks[n].state = me->tc_State;
	fz_tasks[n].sigwait = me->tc_SigWait;
	n++;
	for (int l = 0; l < 2; l++)
		for (struct Node *nd = lists[l]->lh_Head; nd->ln_Succ && n < FZ_TASKS; nd = nd->ln_Succ) {
			struct Task *t = (struct Task *)nd;
			strncpy(fz_tasks[n].name, nd->ln_Name ? nd->ln_Name : "?", 27);
			fz_tasks[n].name[27] = 0;
			fz_tasks[n].pri = nd->ln_Pri;
			fz_tasks[n].state = t->tc_State;
			fz_tasks[n].sigwait = t->tc_SigWait;
			n++;
		}
	Enable();
	return n;
}

static void freeze_report(ULONG stalled_secs)
{
	static char text[8192];
	fz_buf b = { text, 0, sizeof(text) };
	text[0] = 0;
	struct DateStamp ds;
	DateStamp(&ds);
	const ULONG ops_moved = emul_op_count - fwatch.ops_since;
	fz_add(&b, "Amitosh freeze report\n=====================\n");
	fz_add(&b, "Amitosh %s. Amiga time: day %ld, %02ld:%02ld:%02ld (DateStamp)\n\n", amitosh_version,
		(long)ds.ds_Days, (long)(ds.ds_Minute / 60), (long)(ds.ds_Minute % 60), (long)(ds.ds_Tick / 50));
	fz_add(&b, "The Mac has made no progress for %lu s: its Ticks counter stands still.\n", stalled_secs);
	// a few: the EmulOp that is hanging was counted when it began, and one or two around it
	fz_add(&b, ops_moved > 8 ? "EmulOps went on during the stall (+%lu): Mac code still runs, probably with interrupts masked.\n" :
		"No EmulOp finished during the stall (+%lu): the emulation task is stuck in one host call (in EmulOp %lu deep), "
		"or the Mac loops with interrupts masked without calling the host.\n",
		ops_moved, (ULONG)in_emulop);
	fz_add(&b, "Please send this file (and SYS:Amitosh-Host.log) with Send report or as an issue at\n" REPORT_ISSUES "\n\n");
	fz_add(&b, "State (as the HEARTBEAT lines of the host log):\n");
	emul_state(&b);
	int n = copy_tasks();
	fz_add(&b, "\nTasks (name, priority, state 2 run / 3 ready / 4 wait, signals waited for):\n");
	for (int i = 0; i < n; i++)
		fz_add(&b, "  %-27s %4ld  %ld  %08lx\n", fz_tasks[i].name, (long)fz_tasks[i].pri,
			(long)fz_tasks[i].state, fz_tasks[i].sigwait);
	fz_add(&b, "\nLast log lines (oldest first):\n");
	if (b.n < b.max - 1)
		b.n += hlog_tail_copy(b.p + b.n, b.max - b.n);
	freeze_pending = !freeze_write_start(text, b.n);
	if (freeze_pending)
		hlog("WARNING FREEZE the report worker is busy: the freeze report is written when it is free");
}

static void info_requester_close(void)
{
	if (!info_req)
		return;
	FreeSysRequest(info_req);
	info_req = NULL;
	if (drv && drv->the_win) {
		drv->redraw();
		if (drv->monitor.display_type == DISPLAY_SCREEN_CGFX || drv->monitor.display_type == DISPLAY_SCREEN_P96)
			SetPointer(drv->the_win, null_pointer, 1, 16, 0, 0);
		current_pointer = (UWORD *)-1;
		ActivateWindow(drv->the_win);
	}
}

static void info_requester_open(const char *text)
{
	static struct EasyStruct es;
	static APTR args[1];
	info_requester_close();
	strncpy(info_text, text, sizeof(info_text) - 1);
	info_text[sizeof(info_text) - 1] = 0;
	es.es_StructSize = sizeof(struct EasyStruct);
	es.es_Flags = 0;
	es.es_Title = (UBYTE *)"Amitosh report";
	es.es_TextFormat = (UBYTE *)"%s";
	es.es_GadgetFormat = (UBYTE *)"OK";
	args[0] = info_text;
	ADBKeyUp(0x36); ADBKeyUp(0x37); ADBKeyUp(0x38); ADBKeyUp(0x3a);
	ADBMouseUp(0);
	struct Window *w = BuildEasyRequestArgs(drv->the_win, &es, 0, args);
	if (w == NULL || w == (struct Window *)1)
		return;
	info_req = w;
	ClearPointer(drv->the_win);
	ScreenToFront(w->WScreen);
	ActivateWindow(w);
}

static void info_requester_poll(void)
{
	if (!info_req)
		return;
	struct MsgPort *rp = info_req->UserPort;
	if (rp && rp->mp_MsgList.lh_Head->ln_Succ == NULL)
		return;
	if (SysReqHandler(info_req, NULL, FALSE) != -2)
		info_requester_close();
}

static void report_ask(const char *why)
{
	if (report_start(why))
		hlog("PRESENTER Send report (%s): the report is being made in the background", why);
	else {
		hlog("PRESENTER Send report (%s): a report is being made already", why);
		DisplayBeep(drv && drv->the_win ? drv->the_win->WScreen : NULL);
	}
}

// Once per timer tick of the presenter: report requests, results, the freeze watch
static void report_tick(void)
{
	static char msg[1200];
	report_state_hook = report_state;
	BootWatch();
	if (report_requested) {
		report_requested = 0;
		report_ask("Amitosh Control in the Mac");
	}
	if (report_result(msg, sizeof(msg))) {
		if (drv && drv->the_win && drv->can_ask() && !quit_req)
			info_requester_open(msg);
		else {
			hlog("PRESENTER the report is ready (own screen: no requester here)");
			DisplayBeep(drv && drv->the_win ? drv->the_win->WScreen : NULL);
		}
	}

	const ULONG now = ds_now();
	if (fwatch_ready && now - fwatch_last < FREEZE_HZ)
		return;
	fwatch_last = now;
	QuitWatch();
	TickWatch();
	if (!fwatch_ready) {
		freeze_init(&fwatch);
		fwatch_ready = true;
		const int32 t = PrefsFindInt32("freezetest");
		if (t > 0) {
			hlog("WARNING FREEZE pref freezetest %ld: the Mac will be stopped for %ld s, %ld s after it started",
				(long)t, (long)(FREEZE_SECS + 15), (long)t);
			ftest_start = (ULONG)t;
		}
	}

	// pref hangtest: hang the Mac for good (main_amiga.cpp IllInstrHandler), once
	{
		static LONG htest = 0;
		static ULONG hstarted = 0;
		static bool hread = false;
		if (!hread) {
			hread = true;
			htest = PrefsFindInt32("hangtest");
			if (htest)
				hlog("WARNING FREEZE pref hangtest %ld: the Mac will hang for good %ld s after it started "
					"(%s, interrupts off)", (long)htest, (long)(htest < 0 ? -htest : htest),
					htest < 0 ? "plain loop" : "privileged-instruction loop");
		}
		static bool hdone = false;
		if (htest && !hdone && HasMacStarted()) {
			if (!hstarted)
				hstarted = now;
			if (now - hstarted >= (ULONG)(htest < 0 ? -htest : htest) * FREEZE_HZ) {
				hlog("WARNING FREEZE hangtest: hanging the Mac now");
				hang_test_go = htest < 0 ? -1 : 1;
				hdone = true;
			}
		}
	}

	// pref freezetest: stop the Mac's 60 Hz interrupt for FREEZE_SECS + 15 seconds, once
	if (ftest_start && !ftest_done && HasMacStarted()) {
		static ULONG started = 0;
		if (!started)
			started = now;
		if (!freeze_test_spin && now - started >= ftest_start * FREEZE_HZ) {
			hlog("WARNING FREEZE freezetest: stopping the Mac now");
			ftest_until = now + (FREEZE_SECS + 15) * FREEZE_HZ;
			freeze_test_spin = 1;
		} else if (freeze_test_spin && ((LONG)(now - ftest_until) >= 0 || amiga_quit_request)) {
			freeze_test_spin = 0;
			ftest_done = true;
			hlog("WARNING FREEZE freezetest: letting the Mac run again");
		}
	}

	const bool running = HasMacStarted() && !amiga_quit_request && !shutdown_since;
	const int r = freeze_step(&fwatch, now, ReadMacInt32(0x16a), emul_op_count, running);
	if (r == FREEZE_NEW) {
		const ULONG secs = (now - fwatch.since) / FREEZE_HZ;
		freeze_report(secs);		// first: its last log lines are the ones before the freeze was seen
		hlog("WARNING FREEZE the Mac has made no progress for %lu s (Ticks %lu, EmulOps +%lu): writing %s",
			secs, (ULONG)ReadMacInt32(0x16a), (ULONG)(emul_op_count - fwatch.ops_since), FREEZE_FILE);
		hlog_disk_block(1);
		heartbeat_task();
		hlog_disk_block(0);
	} else if (r == FREEZE_OVER) {
		freeze_pending = false;
		hlog("WARNING FREEZE over: the Mac runs again after %lu s", fwatch.stalled_for / FREEZE_HZ);
	} else if (freeze_pending && fwatch.reported)
		freeze_report((now - fwatch.since) / FREEZE_HZ);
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
	// Start 60Hz timer for window refresh. A display the Mac draws into directly
	// needs no refresh, but gets a 1 s tick: the freeze watch, Send report and the
	// deferred log lines run on it (report_tick)
	const bool tick_only = !drv->needs_timer();
	{
		timer_port = CreateMsgPort();
		if (timer_port) {
			timer_io = (struct timerequest *)CreateIORequest(timer_port, sizeof(struct timerequest));
			if (timer_io) {
				if (!OpenDevice((UBYTE *) TIMERNAME, UNIT_MICROHZ, (struct IORequest *)timer_io, 0)) {
					timer_mask = 1 << timer_port->mp_SigBit;
					timer_io->tr_node.io_Command = TR_ADDREQUEST;
					timer_io->tr_time.tv_secs = tick_only ? 1 : 0;
					timer_io->tr_time.tv_micro = tick_only ? 0 : 16667 * frame_skip;
					SendIO((struct IORequest *)timer_io);
				}
			}
		}
	}

	// Watchdog on UNIT_VBLANK, once a second. Seen on FS-UAE (2026-12-09): UNIT_MICROHZ
	// stopped answering, for this process and the 60 Hz process at once, until some
	// other program sent a new MICROHZ request. The Mac then hangs without interrupts,
	// and the freeze watch, which runs on the refresh tick, saw nothing. The watchdog
	// runs the freeze watch on its own and sends an overdue refresh request again.
	struct MsgPort *wd_port = CreateMsgPort();
	struct timerequest *wd_io = NULL;
	ULONG wd_mask = 0;
	if (wd_port && (wd_io = (struct timerequest *)CreateIORequest(wd_port, sizeof(struct timerequest))) != NULL &&
			!OpenDevice((UBYTE *)TIMERNAME, UNIT_VBLANK, (struct IORequest *)wd_io, 0)) {
		wd_mask = 1L << wd_port->mp_SigBit;
		wd_io->tr_node.io_Command = TR_ADDREQUEST;
		wd_io->tr_time.tv_secs = 1;
		wd_io->tr_time.tv_micro = 0;
		SendIO((struct IORequest *)wd_io);
	}
	ULONG timer_back = ds_now();	// when the refresh timer last answered (1/50 s)
	const ULONG video_start = timer_back;
	int32 stall_test = PrefsFindInt32("timerstalltest");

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
			sig = SetSignal(0, win_mask | app_mask | wd_mask | SIGBREAKF_CTRL_C) & (win_mask | app_mask | wd_mask | SIGBREAKF_CTRL_C);
		} else
			sig = Wait(win_mask | timer_mask | app_mask | wd_mask | SIGBREAKF_CTRL_C |
				(quit_req && quit_req->UserPort ? 1L << quit_req->UserPort->mp_SigBit : 0) |
				(info_req && info_req->UserPort ? 1L << info_req->UserPort->mp_SigBit : 0));

		woke = prof_now();

		if (sig & SIGBREAKF_CTRL_C)
			break;

		quit_requester_poll();
		info_requester_poll();

		if (sig & timer_mask) {
			timer_back = ds_now();
			// take the reply off the port before the request is sent again
			while (GetMsg(timer_port))
				;
		}
		if (sig & wd_mask) {
			while (GetMsg(wd_port))
				;
			wd_io->tr_node.io_Command = TR_ADDREQUEST;
			wd_io->tr_time.tv_secs = 1;
			wd_io->tr_time.tv_micro = 0;
			SendIO((struct IORequest *)wd_io);
			const ULONG now = ds_now();
			if (timer_mask && now - timer_back > 3 * FREEZE_HZ) {
				hlog("WARNING PRESENTER timer.device (UNIT_MICROHZ) has not answered for %ld s: asking again",
					(long)((now - timer_back) / FREEZE_HZ));
				timer_back = now;
				// The abort replies at once; if it is back already, the signal went
				// missing. Either way the refresh branch (next round) sends a new request
				if (!CheckIO((struct IORequest *)timer_io))
					AbortIO((struct IORequest *)timer_io);
				else
					SetSignal(timer_mask, timer_mask);
			}
			hlog_flush_deferred();
			report_tick();
		}

//		D(bug("periodic_func/%ld: display_type=%ld  the_win=%08lx\n", __LINE__, drv->monitor.display_type, drv->the_win));

		if (tick_only && (sig & timer_mask)) {
			wheel_tick();
			extern int BootWatching(void);		// profile_amiga.cpp: BOOT times to 17 ms, not to 1 s
			const bool fast = wheel_busy() || BootWatching();	// the wheel's clicks go step by step, frame by frame
			timer_io->tr_node.io_Command = TR_ADDREQUEST;
			timer_io->tr_time.tv_secs = fast ? 0 : 1;
			timer_io->tr_time.tv_micro = fast ? 16667 : 0;
			SendIO((struct IORequest *)timer_io);
			hlog_flush_deferred();
			report_tick();
			QDAccelReport(ds_now());
			// The Mac draws straight into the card: no frames here, so the heartbeat
			// block of the buffered modes never came after the first one. Every 30 s
			// (these ticks are 1 s apart unless the wheel turns).
			{
				static ULONG direct_beats = 0, direct_ticks = 0;
				if (!fast && ++direct_beats >= 30) {
					direct_beats = 0;
					const ULONG mac_ticks = *(volatile uint32 *)0x16a;
					hlog("HEARTBEAT own screen: mac ticks %lu (%lu in the last 30 s)%s", mac_ticks,
						mac_ticks - direct_ticks, mac_ticks == direct_ticks ? ": the Mac ticks have STOPPED" : "");
					direct_ticks = mac_ticks;
					heartbeat_task();
				}
			}
		} else if ((sig & timer_mask) || poll) {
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
			wheel_tick();

			// Restart timer
			if (timer_mask) {
				timer_io->tr_node.io_Command = TR_ADDREQUEST;
				timer_io->tr_time.tv_secs = 0;
				timer_io->tr_time.tv_micro = drv->tick_us();
				if (stall_test > 0 && ds_now() - video_start >= (ULONG)stall_test * FREEZE_HZ) {
					stall_test = 0;
					timer_io->tr_time.tv_secs = 3600;
					hlog("TEST timerstalltest: this refresh request comes back in an hour (the watchdog should ask again)");
				}
				SendIO((struct IORequest *)timer_io);
			}

			hlog_flush_deferred();
			report_tick();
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
				if (stat_all)
					hlog("HEARTBEAT refresh: bands looked at %lu of %lu, %lu cursor areas changed, %lu busy ticks; "
						"%lu changes found, at most %lu ms late (avg %lu); %lu clicks answered, first change "
						"after %lu ms (max %lu)",
						stat_looked, stat_all, stat_cursor, stat_busy, stat_found, stat_late_max,
						stat_found ? stat_late_ms / stat_found : 0, stat_clicks,
						stat_clicks ? stat_click_ms / stat_clicks : 0, stat_click_max);
				stat_frames = stat_eclocks = stat_bands = stat_pixels = stat_locked = stat_api = 0;
				stat_all = stat_looked = stat_cursor = stat_busy = stat_found = stat_late_ms = stat_late_max = 0;
				stat_clicks = stat_click_ms = stat_click_max = 0;
				drv->check();
				QDAccelReport(ds_now());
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
				WORD wheel_x = 0, wheel_y = 0;		// IntuiWheelData lives only until the reply
				if (cl == IDCMP_EXTENDEDMOUSE && (code & IMSGCODE_INTUIWHEELDATA) && msg->IAddress) {
					const struct IntuiWheelData *wd = (const struct IntuiWheelData *)msg->IAddress;
					wheel_x = wd->WheelX;
					wheel_y = wd->WheelY;
				}
				ReplyMsg((struct Message *)msg);
				idcmp_n++;
				idcmp_last_frame = frames;
				if (cl == IDCMP_MOUSEMOVE) moves++;
				else if (cl == IDCMP_MOUSEBUTTONS) buttons++;
				else if (cl == IDCMP_RAWKEY) keys++;
				// The refresh had slowed down (nothing happened for a while): the next tick at once
				if ((cl == IDCMP_MOUSEMOVE || cl == IDCMP_MOUSEBUTTONS || cl == IDCMP_RAWKEY) && drv->wake() &&
						timer_mask && !tick_only && !CheckIO((struct IORequest *)timer_io))
					AbortIO((struct IORequest *)timer_io);

				// Handle message according to class
				switch (cl) {
					case IDCMP_REFRESHWINDOW:	// presenter windows
						BeginRefresh(drv->the_win);
						EndRefresh(drv->the_win, TRUE);
						drv->redraw();
						break;

					case IDCMP_EXTENDEDMOUSE:	// Intuition V47: the wheel
						wheel_extended(wheel_x, wheel_y);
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
							case DISPLAY_SCREEN_P96:		// relative (IDCMP_DELTAMOVE)
								mac_mouse(mx, my);
								break;
							case DISPLAY_SCREEN_CGFX:		// the Mac may sit in the middle of a larger screen
								mac_mouse(mx - drv->org_x(), my - drv->org_y());
								break;
							default:
								// window: inside the borders; twice as large with scale2x
								mac_mouse((mx - drv->org_x()) / drv->scale(), (my - drv->org_y()) / drv->scale());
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
						wheel_button();		// the user's click: the wheel's clicks stop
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

						// Send report: Ctrl + Left Alt + Left Shift + R (SYS:Amitosh-Report.lha, in the background)
						if ((qualifier & (IEQUALIFIER_LALT | IEQUALIFIER_LSHIFT | IEQUALIFIER_CONTROL)) ==
						    (IEQUALIFIER_LALT | IEQUALIFIER_LSHIFT | IEQUALIFIER_CONTROL) && (code & 0x7f) == 0x13) {
							if (!(code & IECODE_UP_PREFIX))
								report_ask("the report hotkey");
							break;
						}

						// Full screen hotkey: Ctrl + Left Alt + Left Shift + F (window <-> own screen)
						if ((qualifier & (IEQUALIFIER_LALT | IEQUALIFIER_LSHIFT | IEQUALIFIER_CONTROL)) ==
						    (IEQUALIFIER_LALT | IEQUALIFIER_LSHIFT | IEQUALIFIER_CONTROL) && (code & 0x7f) == 0x23) {
							if (!(code & IECODE_UP_PREFIX)) {
								hlog("PRESENTER full screen hotkey");
								if (!drv->toggle_screen(win_port)) {
									hlog("PRESENTER full screen hotkey: not possible with this display (only the chunky "
										"presenter can switch: a colour window, or an own screen in thousands or "
										"millions of colours that the Mac does not draw into directly)");
									DisplayBeep(NULL);
								}
							}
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
						// Mouse wheel (NewMouse raw keys $7A-$7D): scrolls (pref wheel)
						if (wheel_rawkey(code))
							break;
						// No Mac key: buttons 4 and 5 ($7E/$7F), media keys. As $FF
						// they filled the 16 entry key buffer and wrote past key_states
						if (keycode2mac[code & 0x7f] == 0xff)
							break;
						{
							// the ` ~ and \ | keys with U.S. and British layouts (keylayout.h)
							const int adb = kl_adb(KeyLayoutMac, code & 0x7f, keycode2mac[code & 0x7f]);
							if (code & IECODE_UP_PREFIX)
								ADBKeyUp(adb);
							else
								ADBKeyDown(adb);
						}
						break;
				}
			}
		}
	}

	D(bug("periodic_func/%ld: \n", __LINE__));

	STEP(33);
	hlog("PRESENTER stopping");
	wheel_stop();
	quit_requester_close();
	info_requester_close();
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
	if (wd_mask) {
		if (!CheckIO((struct IORequest *)wd_io))
			AbortIO((struct IORequest *)wd_io);
		WaitIO((struct IORequest *)wd_io);
		CloseDevice((struct IORequest *)wd_io);
	}
	if (wd_io)
		DeleteIORequest(wd_io);
	if (wd_port)
		DeleteMsgPort(wd_port);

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
// SA_Depth for an RTG mode: Intuition refuses more than 24 (OSERR_TOODEEP, seen on
// Picasso96 with a ZZ9000 32 bit mode), so a 32 bit mode is opened with 24 as with
// CyberGraphX; below 8 the default would be a 2-colour screen
static ULONG sa_depth(ULONG depth)
{
	return depth > 24 ? 24 : depth < 8 ? 8 : depth;
}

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

/* $01000000 to $0fffffff: motherboard and accelerator Fast RAM on the CPU's own
   32 bit bus (A3000/A4000 motherboard RAM, CPU-slot accelerators). Zorro III
   boards (also memory on a graphics card such as the ZZ9000's) sit from
   $10000000 up, Zorro II RAM below $01000000 (16 bit): both several times
   slower to read. On an A1200 accelerator RAM may sit at $40000000; there is
   nothing in the near range then, and nothing moves. */
#define NEAR_LOW 0x01000000UL
#define NEAR_LIMIT 0x10000000UL
static inline bool is_near(ULONG a) { return a >= NEAR_LOW && a < NEAR_LIMIT; }

/* The frame buffer and its shadow copy are read in full by the change detection:
   where they are matters. Fast RAM below NEAR_LIMIT when the system has some with
   room; else wherever AllocVec puts them. "abs" says how to free (FreeMem). */
static void *near_alloc(ULONG size, bool clear, bool &abs)
{
	abs = false;
	void *p = fast_alloc(size, clear);
	if (p == NULL || is_near((ULONG)p))
		return p;
	void *q = NULL;
	Forbid();
	for (struct MemHeader *mh = (struct MemHeader *)SysBase->MemList.lh_Head;
			q == NULL && mh->mh_Node.ln_Succ; mh = (struct MemHeader *)mh->mh_Node.ln_Succ) {
		if (!(mh->mh_Attributes & MEMF_FAST) || !is_near((ULONG)mh->mh_Lower) || mh->mh_Free < size)
			continue;
		for (struct MemChunk *mc = mh->mh_First; mc; mc = mc->mc_Next)
			if (mc->mc_Bytes >= size && is_near((ULONG)mc) && (ULONG)mc + size <= NEAR_LIMIT) {
				q = AllocAbs(size, (APTR)mc);
				if (q)
					break;
			}
	}
	Permit();
	if (q == NULL)
		return p;
	FreeVec(p);
	abs = true;
	if (clear)
		memset(q, 0, size);
	return q;
}

static void near_free(void *p, ULONG size, bool abs)
{
	if (p == NULL)
		return;
	if (abs)
		FreeMem(p, size);
	else
		FreeVec(p);
}

/* Log line: which memory a buffer landed in */
static void log_where(const char *what, const void *a, ULONG size)
{
	char name[40];
	ULONG lo = 0, hi = 0, attr = 0;
	long pri = 0;
	name[0] = 0;
	Forbid();
	for (struct MemHeader *mh = (struct MemHeader *)SysBase->MemList.lh_Head; mh->mh_Node.ln_Succ;
			mh = (struct MemHeader *)mh->mh_Node.ln_Succ)
		if ((ULONG)a >= (ULONG)mh->mh_Lower && (ULONG)a < (ULONG)mh->mh_Upper) {
			strncpy(name, mh->mh_Node.ln_Name ? mh->mh_Node.ln_Name : "", sizeof(name) - 1);
			name[sizeof(name) - 1] = 0;
			lo = (ULONG)mh->mh_Lower;
			hi = (ULONG)mh->mh_Upper;
			attr = mh->mh_Attributes;
			pri = mh->mh_Node.ln_Pri;
			break;
		}
	Permit();
	hlog("VIDEO %s: %lu KB at %08lx in \"%s\" (%08lx-%08lx, priority %ld, %s%s)", what, size / 1024, (ULONG)a, name,
		lo, hi, pri, attr & MEMF_CHIP ? "Chip" : attr & MEMF_FAST ? "Fast" : "?",
		(ULONG)a >= NEAR_LIMIT ? ", Zorro III space: slow to read on an A3000/A4000" :
		(ULONG)a < NEAR_LOW ? ", 24 bit space (Zorro II): slow to read" : "");
}

driver_chunky::driver_chunky(Amiga_monitor_desc &m, ULONG screen_mode_id)
	: driver_base(m), screen_id(screen_mode_id), zoom(1), win_x(0), win_y(0), row8(NULL), win_w(0), win_h(0), max_width(0),
	  the_screen(NULL), buf(NULL), shadow(NULL), tmp(NULL), buf_bytes(0),
	  req_seq(0), req_depth(0), req_bpr(0), req_w(0), req_h(0), done_seq(0), force(true), left(0), top(0),
	  cheap(direct_video), lut_fmt(VD_NONE), told_fmt(false), told_win(false)
{
	memset(&ps, 0, sizeof(ps));
	ps_rows = 0;
	quiet = 0;
	last_tick = 0;
	ps_clicks = ADBClicks;
	ps_keys = ADBKeys;
	eclock_freq = 0;
	for (int i = 0; i < 3; i++)
		mouse_h[i] = mouse_v[i] = -1000;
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
	buf = (UBYTE *)near_alloc(buf_bytes, true, buf_abs);
	shadow = (UBYTE *)near_alloc(buf_bytes, true, shadow_abs);
	if (buf && shadow) {
		log_where("Mac frame buffer", buf, buf_bytes);
		log_where("shadow copy", shadow, buf_bytes);
		log_where("Mac RAM", RAMBaseHost, RAMSize);
	}
	max_width = width;
	for (vector<video_mode>::const_iterator i = VideoModes.begin(); i != VideoModes.end(); ++i)
		if (i->x > max_width)
			max_width = i->x;
	tmp = (ULONG *)fast_alloc(max_width * 16 * 4, false);
	row8 = (UBYTE *)fast_alloc(max_width + 16, false);
	STEP(2);
	if (!buf || !shadow || !tmp || !row8) {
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
	place();
	if (screen_id) {
		amitosh_alert_win = the_win;
	} else {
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
	QDAccelSetBuffered((uint32)buf, height);
	init_ok = true;
}


driver_chunky::~driver_chunky()
{
	QDAccelClear();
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
	if (row8) FreeVec(row8);
	if (tmp) FreeVec(tmp);
	near_free(shadow, buf_bytes, shadow_abs);
	near_free(buf, buf_bytes, buf_abs);
}


/* The smallest true colour screen mode at least w x h (for a Mac size the card has no mode of) */
static ULONG find_larger_truecolour_mode(uint32 w, uint32 h)
{
	ULONG id = INVALID_ID, best = INVALID_ID, best_area = 0;
	if (CyberGfxBase == NULL)
		return INVALID_ID;
	while ((id = NextDisplayInfo(id)) != INVALID_ID) {
		if (!IsCyberModeID(id) || GetCyberIDAttr(CYBRIDATTR_DEPTH, id) < 15)
			continue;
		const ULONG mw = GetCyberIDAttr(CYBRIDATTR_WIDTH, id), mh = GetCyberIDAttr(CYBRIDATTR_HEIGHT, id);
		if (mw >= w && mh >= h && (best == INVALID_ID || mw * mh < best_area)) {
			best = id;
			best_area = mw * mh;
		}
	}
	return best;
}

/* Does a window of w x h (inner size) fit the Workbench screen? */
static bool window_fits(ULONG w, ULONG h)
{
	uint32 room_w, room_h;
	return window_room(room_w, room_h) && w <= room_w && h <= room_h;
}

/* Open the window (and screen) for one Mac size. No IDCMP: the presenter
   process attaches its port. An own screen is a true colour mode of this size,
   else the smallest larger one with the Mac in the middle; its window covers the
   whole screen, so a click beside the Mac picture does not deactivate it. A
   window shows a small Mac size twice as large when the pref scale2x is on and
   it fits the Workbench (place() then finds zoom 2 from the window's size). */
bool driver_chunky::open_display(ULONG w, ULONG h, int pos_x, int pos_y, struct Screen **scr, struct Window **win)
{
	*scr = NULL;
	*win = NULL;
	if (screen_id != 0) {
		ULONG id = find_truecolour_mode(w, h);
		if (id == INVALID_ID)
			id = find_larger_truecolour_mode(w, h);
		if (id == INVALID_ID)
			return false;
		const ULONG sw = GetCyberIDAttr(CYBRIDATTR_WIDTH, id), sh = GetCyberIDAttr(CYBRIDATTR_HEIGHT, id);
		*scr = OpenScreenTags(NULL,
			SA_DisplayID, id,
			SA_Width, sw,
			SA_Height, sh,
			SA_Depth, sa_depth(GetCyberIDAttr(CYBRIDATTR_DEPTH, id)),
			SA_Title, (ULONG)GetString(STR_WINDOW_TITLE),
			SA_Quiet, true,
			SA_Exclusive, true,
			TAG_END
		);
		if (*scr == NULL)
			return false;
		*win = OpenWindowTags(NULL,
			WA_Left, 0, WA_Top, 0,
			WA_Width, sw, WA_Height, sh,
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
		if (sw > w || sh > h) {
			FillPixelArray((*win)->RPort, 0, 0, sw, sh, 0);		// black around the Mac
			hlog("VIDEO no %ldx%ld screen mode: the Mac sits in the middle of a %ldx%ld screen (%08lx)",
				(long)w, (long)h, (long)sw, (long)sh, (long)id);
		}
		ScreenToFront(*scr);
		SetPointer(*win, null_pointer, 1, 16, 0, 0);
	} else {
		const ULONG z = PrefsFindBool("scale2x") && window_fits(2 * w, 2 * h) ? 2 : 1;
		*win = OpenWindowTags(NULL,
			WA_Left, pos_x, WA_Top, pos_y,
			WA_InnerWidth, z * w, WA_InnerHeight, z * h,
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


/* left, top (where the Mac's pixel 0,0 is in the_win) and zoom, from the open window */
void driver_chunky::place(void)
{
	if (screen_id) {
		zoom = 1;
		left = the_win->Width > (WORD)width ? (the_win->Width - width) / 2 : 0;
		top = the_win->Height > (WORD)height ? (the_win->Height - height) / 2 : 0;
	} else {
		left = the_win->BorderLeft;
		top = the_win->BorderTop;
		const ULONG iw = the_win->Width - the_win->BorderLeft - the_win->BorderRight;
		const ULONG ih = the_win->Height - the_win->BorderTop - the_win->BorderBottom;
		zoom = iw >= 2 * width && ih >= 2 * height ? 2 : 1;
	}
}


/* The Mac frame, clipped to the window's inner area: WA_AutoAdjust shrinks a
   window that is larger than its screen */
void driver_chunky::visible(ULONG &w, ULONG &h)
{
	w = width < win_w ? width : win_w;
	h = height < win_h ? height : win_h;
	if (screen_id == 0) {
		const ULONG iw = (the_win->Width - the_win->BorderLeft - the_win->BorderRight) / zoom;
		const ULONG ih = (the_win->Height - the_win->BorderTop - the_win->BorderBottom) / zoom;
		if (w > iw)
			w = iw;
		if (h > ih)
			h = ih;
	} else {
		const ULONG sw = the_win->Width - left, sh = the_win->Height - top;
		if (w > sw)
			w = sw;
		if (h > sh)
			h = sh;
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
	QDAccelSetBuffered((uint32)buf, h);
	if (w == win_w && h == win_h)
		return;

	struct Screen *new_screen;
	struct Window *new_win;
	if (!open_display(w, h, the_win->LeftEdge, the_win->TopEdge, &new_screen, &new_win)) {
		hlog("VIDEO could not open a display of %ldx%ld, keeping the old one", (long)w, (long)h);
		return;
	}
	swap_display(new_screen, new_win, port);
	hlog("VIDEO display reopened at %ldx%ld%s", (long)w, (long)h, zoom == 2 ? ", twice as large" : "");
}


/* The new window (and screen) takes over from the old one, which is closed */
void driver_chunky::swap_display(struct Screen *new_screen, struct Window *new_win, struct MsgPort *port)
{
	quit_requester_close();		// it would keep the old screen open
	info_requester_close();
	wheel_stop();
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
	win_w = width;
	win_h = height;
	place();
	force = true;
	lut_fmt = VD_NONE;
	told_fmt = false;
	told_win = false;
	if (the_screen) {
		amitosh_alert_win = the_win;
		watch_clicks = 4;
		hlog("PRESENTER own screen opened: screen %lx window %lx (active %lx)", (ULONG)the_screen,
			(ULONG)the_win, (ULONG)IntuitionBase->ActiveWindow);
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
}


/* The full screen hotkey (presenter process): the Workbench window becomes an own
   true colour screen of the Mac's size, or the other way round. The Mac notices
   nothing: its frame buffer stays where it is. */
bool driver_chunky::toggle_screen(struct MsgPort *port)
{
	const ULONG old_id = screen_id;
	ULONG new_id;
	if (screen_id == 0) {
		new_id = find_truecolour_mode(width, height);
		if (new_id == INVALID_ID)
			new_id = find_larger_truecolour_mode(width, height);
		if (new_id == INVALID_ID) {
			hlog("VIDEO full screen: no true colour (15 bit or more) screen mode of %ldx%ld or larger",
				(long)width, (long)height);
			return false;
		}
		win_x = the_win->LeftEdge;
		win_y = the_win->TopEdge;
	} else {
		new_id = 0;
		if (!window_fits(width, height)) {
			hlog("VIDEO back to a window: the Mac's %ldx%ld does not fit the Workbench screen", (long)width, (long)height);
			return false;
		}
	}
	struct Screen *new_screen;
	struct Window *new_win;
	screen_id = new_id;
	if (!open_display(width, height, win_x, win_y, &new_screen, &new_win)) {
		screen_id = old_id;
		hlog("VIDEO %s did not open, staying as it is", new_id ? "the screen" : "the window");
		return false;
	}
	swap_display(new_screen, new_win, port);
	monitor.display_type = screen_id ? DISPLAY_SCREEN_CGFX : DISPLAY_WINDOW;
	if (!screen_id)
		ScreenToFront(the_win->WScreen);
	hlog("VIDEO %s: %ldx%ld%s", screen_id ? "full screen" : "back to a window", (long)width, (long)height,
		zoom == 2 ? ", twice as large" : "");
	return true;
}


void driver_chunky::set_palette(uint8 *pal, int num)
{
	// Mac OS sets the same colours again and again: only a change costs a repaint,
	// and only in the indexed depths (a depth change repaints by itself)
	if (vl_set_palette(palette, pal, num) && cur_depth <= VDEPTH_8BIT)
		force = true;
}


static inline ULONG eclock_now(void)
{
	struct EClockVal v;
	ReadEClock(&v);
	return v.ev_lo;
}


/*
 *  One tick of the chunky presenter. Not the whole frame is compared at every
 *  tick (a full 800x600x16 compare took 58 ms on a 50 MHz 68060): the area
 *  around the Mac's mouse is, then the bands that present_sched.h finds due,
 *  as far as this tick's budget goes. A forced repaint does every band.
 */
static void mark_hint(unsigned band, void *ctx)
{
	ps_hint((struct ps_sched *)ctx, band);
}

void driver_chunky::present()
{
	static int test = -1;		// debugging switch: pref "chunkytest" 1 = never draw
	static int idle_pct, busy_pct, boot_pct;
	if (test < 0) {
		test = PrefsFindInt32("chunkytest");
		idle_pct = PrefsFindInt32("refreshidle");
		busy_pct = PrefsFindInt32("refreshbusy");
		boot_pct = PrefsFindInt32("refreshboot");
		if (idle_pct < 1)
			idle_pct = 1;
		if (idle_pct > 100)
			idle_pct = 100;
		if (busy_pct < 0)
			busy_pct = 0;
		if (busy_pct > 100)
			busy_pct = 100;
		if (busy_pct && busy_pct < idle_pct)
			busy_pct = idle_pct;
		if (!TimerBase)
			busy_pct = 0;		// no clock to measure a budget with: every band at every tick
		if (boot_pct < idle_pct)
			boot_pct = idle_pct;
		if (boot_pct > busy_pct)
			boot_pct = busy_pct;
		if (busy_pct)
			hlog("VIDEO refresh budget: %ld%% of the CPU when idle, %ld%% after input or while the picture moves, %ld%% while the Mac boots",
				(long)idle_pct, (long)busy_pct, (long)boot_pct);
		else
			hlog("VIDEO refresh budget: none, the whole frame at every tick (refreshbusy 0)");
	}
	if (test == 1)
		return;
	if (!eclock_freq && TimerBase) {
		struct EClockVal v;
		eclock_freq = ReadEClock(&v);
	}

	ULONG draw_w, draw_h;
	visible(draw_w, draw_h);
	const bool all = force;
	force = false;		// first: a request during this frame counts for the next
	if (all)
		lut_fmt = VD_NONE;
	const ULONG nb = (draw_h + 15) / 16;
	if (nb != ps.nb || draw_h != ps_rows) {
		ps_init(&ps, nb, 16667 * frame_skip, idle_pct, busy_pct);
		ps_rows = draw_h;
	}

	if (all) {
		for (ULONG y = 0; y < draw_h; y += 16)
			area(y, draw_h - y < 16 ? draw_h - y : 16, 0, draw_w, draw_w, true);
		stat_all += nb;
		stat_looked += nb;
		prof_video_sched(nb, nb, 0, 0, 0);
		return;
	}

	// While the Mac boots the picture changes all the time, and at the busy share
	// the compares took 19 to 28 % of a 68060 that the boot itself was waiting
	// for (A4000, 800x600 window: the boot was 3 s longer than on an own screen).
	// A smaller share for the band scheduler drew the boot screen in stripes, so
	// here the whole frame is compared in one pass, and the next pass waits until
	// the passes cost boot_pct of the time (2 to 8 passes a second).
	if (busy_pct && eclock_freq) {
		extern int BootWatching(void);		// profile_amiga.cpp
		static ULONG boot_due = 0;
		static bool boot_due_set = false;
		if (BootWatching()) {
			cursor_areas(draw_w, draw_h);
			const ULONG t0 = eclock_now();
			if (boot_due_set && (LONG)(t0 - boot_due) < 0)
				return;
			for (ULONG y = 0; y < draw_h; y += 16)
				area(y, draw_h - y < 16 ? draw_h - y : 16, 0, draw_w, draw_w, false);
			const ULONG t1 = eclock_now();
			ULONG wait = (ULONG)((unsigned long long)(t1 - t0) * (100 - boot_pct) / boot_pct);
			if (wait < eclock_freq / 8)
				wait = eclock_freq / 8;
			if (wait > eclock_freq / 2)
				wait = eclock_freq / 2;
			boot_due = t1 + wait;
			boot_due_set = true;
			last_tick = 0;
			stat_all += nb;
			stat_looked += nb;
			return;
		}
		boot_due_set = false;
	}

	// Input since the last tick: a click looks at the whole screen from the
	// mouse's row on, a key at most every 0.4 s
	const ULONG clicks = ADBClicks, keys = ADBKeys;
	if (clicks != ps_clicks) {
		ps_clicks = clicks;
		const int v = (int16)ReadMacInt16(0x830);
		ps_click(&ps, v >= 0 && (ULONG)v < draw_h ? v / 16 : -1);
	}
	if (keys != ps_keys) {
		ps_keys = keys;
		ps_key(&ps);
	}
	if (ADBButtonHeld())
		ps_held(&ps);

	ULONG t = eclock_freq ? eclock_now() : 0;
	const ULONG since = last_tick && eclock_freq ? (ULONG)((unsigned long long)(t - last_tick) * 1000000 / eclock_freq) : 0;
	last_tick = t;
	ps_begin(&ps, since);
	// Bands QuickDraw drew into since the last tick (pref qdaccel): first in line
	QDAccelTakeBands(nb, mark_hint, &ps);
	const int busy = ps_busy(&ps);
	const ULONG looked0 = ps.st_looked, deferred0 = ps.st_deferred;
	const ULONG changed0 = ps.st_changed, late0 = ps.st_late_sum;
	const ULONG clicks0 = ps.st_click_n, click0 = ps.st_click_sum;
	ps.st_click_max = 0;
	ps.st_late_max = 0;
	const int moved = mouse_h[0] != (int16)ReadMacInt16(0x832) || mouse_v[0] != (int16)ReadMacInt16(0x830);
	const ULONG cursor = cursor_areas(draw_w, draw_h);
	int b;
	for (;;) {
		ULONG t1 = eclock_freq ? eclock_now() : 0;
		ps.credit -= (long)((unsigned long long)(t1 - t) * 1000000 / (eclock_freq ? eclock_freq : 1));
		t = t1;
		if ((b = ps_next(&ps)) < 0)
			break;
		const ULONG y = (ULONG)b * 16;
		const bool changed = area(y, draw_h - y < 16 ? draw_h - y : 16, 0, draw_w, draw_w, false);
		ps_done(&ps, b, changed, 0);		// the time is taken off above
		if (eclock_freq) {			// what showing it took beyond a compare is given back
			const ULONG t2 = eclock_now();
			ps_refund(&ps, changed, (unsigned long)((unsigned long long)(t2 - t) * 1000000 / eclock_freq));
		}
	}
	// Nothing for a second (no input, no change, the mouse still): tick_us() halves the rate
	if (busy || moved || cursor || ps.changed_now)
		quiet = 0;
	else if (quiet < 0x7fffffff)
		quiet++;
	ps_end(&ps);
	{
		const ULONG tick_ms = 16667 * frame_skip / 1000;
		stat_found += ps.st_changed - changed0;
		stat_late_ms += (ps.st_late_sum - late0) * tick_ms;
		if (ps.st_late_max * tick_ms > stat_late_max)
			stat_late_max = ps.st_late_max * tick_ms;
		stat_clicks += ps.st_click_n - clicks0;
		stat_click_ms += (ps.st_click_sum - click0) * tick_ms;
		if (ps.st_click_max * tick_ms > stat_click_max)
			stat_click_max = ps.st_click_max * tick_ms;
	}
	stat_all += nb;
	stat_looked += ps.st_looked - looked0;
	stat_cursor += cursor;
	if (busy)
		stat_busy++;
	prof_video_sched(nb, ps.st_looked - looked0, ps.st_deferred - deferred0, busy, cursor);
}


/* The area around the Mac's mouse, where its cursor is drawn: at this tick's
   position and at the last two (the Mac moves the cursor at its own 60 Hz
   interrupt, the low memory position may be ahead of the picture). A few KB
   to compare, so this happens at every tick, outside of the budget. */
ULONG driver_chunky::cursor_areas(ULONG draw_w, ULONG draw_h)
{
	mouse_h[2] = mouse_h[1];
	mouse_v[2] = mouse_v[1];
	mouse_h[1] = mouse_h[0];
	mouse_v[1] = mouse_v[0];
	mouse_h[0] = (int16)ReadMacInt16(0x832);		// Mouse (low memory): v at $830, h at $832
	mouse_v[0] = (int16)ReadMacInt16(0x830);
	ULONG changed = 0;
	for (int i = 0; i < 3; i++) {
		bool again = false;
		for (int j = 0; j < i; j++)
			if (mouse_h[j] == mouse_h[i] && mouse_v[j] == mouse_v[i])
				again = true;
		if (again)
			continue;
		// a 16 x 16 cursor with its hot spot anywhere in it
		const int x0 = mouse_h[i] - 16 < 0 ? 0 : mouse_h[i] - 16;
		const int y0 = mouse_v[i] - 16 < 0 ? 0 : mouse_v[i] - 16;
		const int x1 = mouse_h[i] + 17 > (int)draw_w ? (int)draw_w : mouse_h[i] + 17;
		const int y1 = mouse_v[i] + 17 > (int)draw_h ? (int)draw_h : mouse_v[i] + 17;
		for (int y = y0; y < y1; y += 16)
			if (x0 < x1 && area(y, y1 - y < 16 ? y1 - y : 16, x0, x1, draw_w, false))
				changed++;
	}
	return changed;
}


/* Rows y.. (at most 16), columns x0 to x1 of the Mac frame: if they differ from
   the shadow copy (or "all"), copy them there and show them. With directvideo
   only the changed rectangle inside is shown. */
bool driver_chunky::area(ULONG y, ULONG rows, ULONG x0, ULONG x1, ULONG draw_w, bool all)
{
	const ULONG depth = cur_depth, rb = bpr;
	const ULONG bits = 1u << depth;
	ULONG used = (width * bits + 7) / 8;		// row bytes without padding
	used = (used + 3) & ~3u;
	if (used > rb)
		used = rb;
	unsigned b0, b1;
	vd_byte_span(x0, x1, depth, used, &b0, &b1);
	if (b0 >= b1 || rows == 0)
		return false;
	const UBYTE *a = buf + y * rb;
	UBYTE *s = shadow + y * rb;

	// Only the changed span of the band is shown: with directvideo, and always
	// in a window. A whole 800-pixel band per changed row cost a Finder window
	// half a second more to appear than on an own screen (A4000, 2026-12-14).
	if ((cheap || !screen_id) && !all) {
		unsigned lo = b1 - b0, hi = 0, r0 = rows, r1 = 0;
		for (unsigned r = 0; r < rows; r++)
			if (vd_row_diff(a + r * rb + b0, s + r * rb + b0, b1 - b0, &lo, &hi)) {
				if (r < r0)
					r0 = r;
				r1 = r + 1;
			}
		if (r0 >= r1)
			return false;
		const ULONG px0 = (b0 + lo) * 8 / bits;
		ULONG px1 = (b0 + hi) * 8 / bits;
		if (px1 > draw_w)
			px1 = draw_w;
		if (px0 < px1)
			paint(y + r0, r1 - r0, px0, px1);
		return true;
	}

	if (!all) {
		ULONG r = 0;
		while (r < rows && vd_same_bytes(a + r * rb + b0, s + r * rb + b0, b1 - b0))
			r++;
		if (r == rows)
			return false;
	}
	const ULONG p0 = prof_now();
	if (b0 == 0 && b1 == rb)
		CopyMem((APTR)a, s, rows * rb);
	else
		for (ULONG r = 0; r < rows; r++)
			CopyMem((APTR)(a + r * rb + b0), s + r * rb + b0, b1 - b0);
	const ULONG p1 = prof_now();
	const ULONG px0 = b0 * 8 / bits;
	ULONG px1 = b1 * 8 / bits;
	if (px1 > draw_w)
		px1 = draw_w;
	if (px0 < px1)
		paint(y, rows, px0, px1);
	prof_video_band(p1 - p0, 0, prof_now() - p1);
	return true;
}


void driver_chunky::paint(ULONG y, ULONG rows, ULONG x0, ULONG x1)
{
	if (zoom == 2)
		show_zoomed(y, rows, x0, x1);
	else
		show(y, rows, x0, x1);
	stat_bands++;
	stat_pixels += (x1 - x0) * rows;
}


/*
 *  Twice as large (pref scale2x, window only): each Mac pixel becomes 2 x 2.
 *  Rows y.. of the shadow copy, columns x0 to x1, are converted to ARGB with
 *  every pixel and row doubled, 4 Mac rows (8 window rows) at a time, which
 *  fits tmp.
 */
void driver_chunky::show_zoomed(ULONG y, ULONG rows, ULONG x0, ULONG x1)
{
	const ULONG depth = cur_depth, rb = bpr, n = x1 - x0;
	struct RastPort *rp = the_win->RPort;
	for (ULONG r0 = 0; r0 < rows; r0 += 4) {
		const ULONG nr = rows - r0 < 4 ? rows - r0 : 4;
		ULONG *dst = tmp;
		for (ULONG r = 0; r < nr; r++) {
			const UBYTE *src = shadow + (y + r0 + r) * rb;
			ULONG *line = dst;
			switch (depth) {
				case VDEPTH_32BIT: {
					const ULONG *s32 = (const ULONG *)src + x0;
					for (ULONG x = 0; x < n; x++) {
						const ULONG v = s32[x] & 0xffffff;
						*dst++ = v;
						*dst++ = v;
					}
					break;
				}
				case VDEPTH_16BIT: {
					const UWORD *s16 = (const UWORD *)src + x0;
					for (ULONG x = 0; x < n; x++) {
						const ULONG v = tab15[s16[x] & 0x7fff];
						*dst++ = v;
						*dst++ = v;
					}
					break;
				}
				case VDEPTH_8BIT:
					for (ULONG x = 0; x < n; x++) {
						const ULONG v = palette[src[x0 + x]];
						*dst++ = v;
						*dst++ = v;
					}
					break;
				default:		// 1, 2 and 4 bit
					vl_unpack_row(src + ((x0 << depth) >> 3), row8, n, depth);
					for (ULONG x = 0; x < n; x++) {
						const ULONG v = palette[row8[x]];
						*dst++ = v;
						*dst++ = v;
					}
					break;
			}
			CopyMem(line, dst, n * 2 * 4);		// the same row once more
			dst += n * 2;
		}
		WritePixelArray(tmp, 0, 0, n * 2 * 4, rp, left + 2 * x0, top + 2 * (y + r0), n * 2, nr * 2, RECTFMT_ARGB);
	}
}


/* Show rows y.. of the shadow buffer, columns x0 to x1 (at most 16 rows) */
void driver_chunky::show(ULONG y, ULONG rows, ULONG x0, ULONG x1)
{
	// directvideo on an own screen, with nothing on top of our window: write into
	// the card ourselves; "nodirect 1" forbids that too
	if (cheap && screen_id && the_screen && the_screen->FirstWindow == the_win && the_win->NextWindow == NULL
			&& PrefsFindInt32("nodirect") != 1 && show_locked(y, rows, x0, x1)) {
		stat_locked++;
		return;
	}
	// a window on an RTG screen: write the visible parts into the card ourselves
	// in its own pixel format ("nodirect 1" forbids that too)
	if (!screen_id && PrefsFindInt32("nodirect") != 1 && show_window(y, rows, x0, x1)) {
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


/* Rows y.. of the shadow copy, columns x0.. (n of them), converted into the
   card's pixel format at dst. Called with the bitmap locked: no OS calls. */
void driver_chunky::convert_rows(int fmt, UBYTE *dst, ULONG pitch, ULONG y, ULONG rows, ULONG x0, ULONG n)
{
	const ULONG depth = cur_depth, rb = bpr;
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


/*
 *  The window on an RTG screen: the parts of the band that are visible are
 *  written into the screen's bitmap in the card's own pixel format. Through
 *  WritePixelArray a 16-bit Mac band was widened to ARGB here and narrowed
 *  again by Picasso96, pixel by pixel: 12.7 ms for one 800x16 band on the
 *  A4000 (ZZ9000, Zorro III, 2026-12-14), where the 25 KB take about 3 ms to
 *  write. Menus and windows took up to a second to appear.
 *
 *  The layer is locked, so no window can move over ours meanwhile. A band
 *  that is partly behind another window goes the old way (false): a smart
 *  refresh window keeps the hidden part in a backing bitmap, which only the
 *  graphics library fills.
 */
bool driver_chunky::show_window(ULONG y, ULONG rows, ULONG x0, ULONG x1)
{
	struct Layer *l = the_win ? the_win->WLayer : NULL;
	if (l == NULL || the_win->WScreen == NULL)
		return false;
	enum { MAXVIS = 16 };
	struct Rectangle vis[MAXVIS];
	int nvis = 0;
	bool ok = true;
	ULONG base = 0, pitch = 0, pixfmt = ~0, w = 0, h = 0;
	LockLayerRom(l);
	const LONG ox = l->bounds.MinX + left, oy = l->bounds.MinY + top;	// Mac (0,0) in bitmap coordinates
	const LONG bx0 = ox + (LONG)x0, by0 = oy + (LONG)y;
	const LONG bx1 = ox + (LONG)x1 - 1, by1 = oy + (LONG)(y + rows) - 1;
	for (struct ClipRect *cr = l->ClipRect; cr && ok; cr = cr->Next) {
		const LONG cx0 = cr->bounds.MinX > bx0 ? cr->bounds.MinX : bx0;
		const LONG cy0 = cr->bounds.MinY > by0 ? cr->bounds.MinY : by0;
		const LONG cx1 = cr->bounds.MaxX < bx1 ? cr->bounds.MaxX : bx1;
		const LONG cy1 = cr->bounds.MaxY < by1 ? cr->bounds.MaxY : by1;
		if (cx0 > cx1 || cy0 > cy1)
			continue;
		if (cr->obscured != 0 || nvis == MAXVIS) {	// "lobs" in older NDKs
			ok = false;
			break;
		}
		vis[nvis].MinX = cx0;
		vis[nvis].MinY = cy0;
		vis[nvis].MaxX = cx1;
		vis[nvis].MaxY = cy1;
		nvis++;
	}
	APTR lock = NULL;
	int fmt = VD_NONE;
	if (ok && nvis) {
		lock = LockBitMapTags(the_win->WScreen->RastPort.BitMap,
			LBMI_BASEADDRESS, (ULONG)&base, LBMI_BYTESPERROW, (ULONG)&pitch,
			LBMI_PIXFMT, (ULONG)&pixfmt, LBMI_WIDTH, (ULONG)&w, LBMI_HEIGHT, (ULONG)&h, TAG_END);
		if (lock == NULL)
			ok = false;
		else {
			fmt = vd_format(pixfmt);
			if (fmt == VD_NONE || base == 0)
				ok = false;
			for (int i = 0; ok && i < nvis; i++)
				if (vis[i].MinX < 0 || vis[i].MinY < 0 || (ULONG)vis[i].MaxX >= w || (ULONG)vis[i].MaxY >= h)
					ok = false;
			for (int i = 0; ok && i < nvis; i++) {
				const ULONG vx = (ULONG)(vis[i].MinX - ox), vy = (ULONG)(vis[i].MinY - oy);
				UBYTE *dst = (UBYTE *)base + vis[i].MinY * pitch + vis[i].MinX * vd_bytes(fmt);
				convert_rows(fmt, dst, pitch, vy, vis[i].MaxY - vis[i].MinY + 1, vx, vis[i].MaxX - vis[i].MinX + 1);
			}
			UnLockBitMap(lock);
		}
	}
	UnlockLayerRom(l);
	if (!told_win && lock != NULL) {	// after the unlocks: no OS calls while locked
		told_win = true;
		hlog("VIDEO window: screen pixel format %ld, row bytes %ld: %s", (long)pixfmt, (long)pitch,
			ok ? "converting into card memory" : "not a format we write, using cybergraphics");
	}
	return ok;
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
	const bool ok = fmt != VD_NONE && base && x1 + left <= w && y + rows + top <= h;
	if (ok) {
		UBYTE *dst = (UBYTE *)base + (y + top) * pitch + (x0 + left) * vd_bytes(fmt);
		convert_rows(fmt, dst, pitch, y, rows, x0, x1 - x0);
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
		SA_Depth, sa_depth(depth),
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
	{
		const video_mode &cm = monitor.get_current_mode();
		QDAccelSetDirect(the_screen->RastPort.BitMap, frame_base, cm.bytes_per_row, cm.x, cm.y,
			1 << cm.depth);
	}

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
	QDAccelClear();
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
