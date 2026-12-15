/*
 *  hostctl_amiga.cpp - remote control of the running Mac from the Amiga side
 *  (docs/MACAGENT.md, "Remote control"). Pure parts: hostctl.cpp.
 *
 *  A process of its own reads command lines from a file and writes one reply
 *  file per command. It does not depend on the emulation task, so screenshots,
 *  input and the diagnostic report work while the Mac boots or hangs. Requests
 *  for the Mac application AmitoshAgent are queued and fetched by it through the
 *  host channel (functions 14..19, called in the emulation task).
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <dos/stdio.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <string.h>
#include <stdio.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "adb.h"
#include "video.h"
#include "rom_patches.h"
#include "macos_util.h"
#include "agent.h"
#include "appdrop_amiga.h"
extern "C" void hlog(const char *, ...);	// kprintf.c
#include "hostctl.h"
#include "../../amiga/report.h"

extern "C" void audio_status_line(char *out);
extern "C" int extfs_trace_dump(char *out, int max);	// audio_amiga.cpp

extern void RequestQuit(void);		// main_amiga.cpp
extern struct Task *MainTask;
extern prefs_desc common_prefs_items[], platform_prefs_items[];

volatile int hostctl_ui_wanted = 0;

#define SLOTS 4
#define DATA_MAX 32768
#define HOST_LOG "RAM:Amitosh-Host.log"		// kprintf.c
#define AGENT_APP "AmitoshAgent"

enum { S_FREE, S_QUEUED, S_TAKEN, S_DONE };

struct slot_t {
	volatile int state;
	uint32 id;
	int xfer;				// 1 = GET (Mac -> Amiga), 2 = PUT (Amiga -> Mac)
	ULONG deadline, timeout;
	ULONG len;
	int truncated;
	char *data;
	char line[HC_LINE];			// what the Mac application gets
	char path[256];				// the Amiga file of a transfer: the Mac never sees or chooses it
	char reply[300];
	char status[200];
};

static slot_t slots[SLOTS];
static struct Process *volatile proc = NULL;
static volatile int stop_request = 0;
static bool remote_pref = false;		// pref "remote": the Amiga side allows remote control
static volatile int switch_on = 1;		// the switch in Amitosh Control
static volatile ULONG agent_seen = 0;	// when AmitoshAgent last polled (0 = never)
static const char *cmd_path = "RAM:Amitosh-Host.cmd";
static const char *reply_base = "RAM:Amitosh-Reply";
static const char *maclog_path = "RAM:Amitosh-Mac.log";
static char off_path[300];				// "the switch is off" marker in the shared drawer

static hc_ui ui;						// filled in the emulation task (or unsynchronised by us)
static char ui_app[32];
static volatile int ui_ready = 0;
static char text_buf[DATA_MAX];

static ULONG now_ticks(void)			// 50 Hz
{
	struct DateStamp ds;
	DateStamp(&ds);
	return (ULONG)ds.ds_Days * 4320000UL + (ULONG)ds.ds_Minute * 3000UL + (ULONG)ds.ds_Tick;
}

static bool agent_alive(void)
{
	return agent_seen && now_ticks() - agent_seen < 250;
}

// ===========================================================================
//  Mac memory (read only, validated)
// ===========================================================================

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

// Called by the emulation task from the 60 Hz interrupt and the idle hook, only while
// hostctl_ui_wanted: copy the windows and menus of whatever application is current.
void hostctl_sample(void)
{
	if (!hostctl_ui_wanted || !HasMacStarted())
		return;
	char app[32];
	hc_read_pstr(&mac_mem, 0x910, app, sizeof(app));
	if (hc_same(app, AGENT_APP) || (ui_app[0] && !hc_same(app, ui_app)))
		return;
	hc_ui_read(&mac_mem, &ui);
	if (!ui.nwin && !ui.nmenu)
		return;
	hostctl_ui_wanted = 0;
	ui_ready = 1;
}

// true = read in the context of an application; false = read as memory stands now
static bool ui_snapshot(const char *app)
{
	strncpy(ui_app, app, sizeof(ui_app) - 1);
	ui_ready = 0;
	hostctl_ui_wanted = 1;
	for (int i = 0; i < 100 && !ui_ready && !stop_request; i++)
		Delay(1);
	hostctl_ui_wanted = 0;
	if (ui_ready)
		return true;
	hc_ui_read(&mac_mem, &ui);
	return false;
}

// ===========================================================================
//  Files
// ===========================================================================

static bool write_file(const char *path, const char *a, ULONG alen, const char *b, ULONG blen)
{
	char tmp[320];
	sprintf(tmp, "%.300s.tmp", path);
	BPTR f = Open((STRPTR)tmp, MODE_NEWFILE);
	if (!f)
		return false;
	bool ok = (!alen || Write(f, (APTR)a, alen) == (LONG)alen) && (!blen || Write(f, (APTR)b, blen) == (LONG)blen);
	Close(f);
	if (ok) {
		DeleteFile((STRPTR)path);
		ok = Rename((STRPTR)tmp, (STRPTR)path) != 0;
	}
	if (!ok)
		DeleteFile((STRPTR)tmp);
	return ok;
}

static void reply(const char *path, const char *status, const char *data = NULL, ULONG len = 0)
{
	char head[260];
	sprintf(head, "%.250s\n", status);
	write_file(path, head, strlen(head), data, len);
}

static void reply_id(uint32 id, const char *status, const char *data = NULL, ULONG len = 0)
{
	char path[300];
	sprintf(path, "%.270s.%lu", reply_base, (unsigned long)id);
	reply(path, status, data, len);
}

static bool copy_file(const char *from, const char *to)
{
	static char buf[4096];
	BPTR in = Open((STRPTR)from, MODE_OLDFILE);
	if (!in)
		return false;
	BPTR out = Open((STRPTR)to, MODE_NEWFILE);
	bool ok = out != 0;
	ULONG total = 0;
	LONG n;
	while (ok && total < 524288 && (n = Read(in, buf, sizeof(buf))) > 0) {
		ok = Write(out, buf, n) == n;
		total += n;
	}
	if (out)
		Close(out);
	Close(in);
	return ok;
}

// ===========================================================================
//  Screenshot
// ===========================================================================

static int png_write(void *ctx, const void *d, size_t n)
{
	return FWrite((BPTR)ctx, (APTR)d, 1, n) == (LONG)n;
}

// The Mac's frame buffer, as it is right now. Returns NULL or an error text.
static const char *screenshot(const char *path, char *info)
{
	if (VideoMonitors.empty())
		return "no Mac display";
	monitor_desc *mon = VideoMonitors[0];
	const video_mode &m = mon->get_current_mode();
	uint32 width = m.x, height = m.y, bpr = m.bytes_per_row, base = mon->get_mac_frame_base();
	int depth = m.depth;
	if (!base || !width || !height || width > 4096 || height > 4096)
		return "no frame buffer";

	bool indexed = depth <= 3;
	uint8 pal[256 * 3];
	int ncolors = 1 << (1 << (depth <= 3 ? depth : 0));
	if (indexed)
		memcpy(pal, mon->get_palette(), ncolors * 3);
	uint32 out_bytes = indexed ? width : width * 3;
	uint8 *row = (uint8 *)AllocVec(out_bytes + bpr, MEMF_ANY);
	if (!row)
		return "no memory";
	uint8 *src = row + out_bytes;

	const char *err = NULL;
	BPTR f = Open((STRPTR)path, MODE_NEWFILE);
	if (!f)
		err = "cannot create the file";
	else {
		static hc_png png;
		SetVBuf(f, NULL, BUF_FULL, 16384);
		bool ok = hc_png_begin(&png, png_write, (void *)f, width, height, indexed ? pal : NULL, ncolors) != 0;
		for (uint32 y = 0; ok && y < height && !stop_request; y++) {
			CopyMem((APTR)(base + y * bpr), src, bpr);
			hc_convert_row(src, row, width, depth);
			ok = hc_png_row(&png, row) != 0;
		}
		ok = ok && hc_png_end(&png);
		if (!Close(f) || !ok) {
			err = "write failed (disk full?)";
			DeleteFile((STRPTR)path);
		}
	}
	FreeVec(row);
	if (!err && info)
		sprintf(info, "width=%lu height=%lu bits=%lu", (unsigned long)width, (unsigned long)height,
			(unsigned long)(1u << depth));
	return err;
}

// ===========================================================================
//  Input (raw ADB, so it works with no software in the Mac)
// ===========================================================================

static void mouse_to(int x, int y)
{
	ADBMouseMoved(x, y);
	Delay(3);
}

static void button(int b, bool down)
{
	if (down)
		ADBMouseDown(b);
	else
		ADBMouseUp(b);
	Delay(3);
}

static void key(int code, bool down)
{
	if (down)
		ADBKeyDown(code);
	else
		ADBKeyUp(code);
	Delay(2);
}

static void key_tap(const uint8 *mods, int nmods, int code)
{
	for (int i = 0; i < nmods; i++)
		key(mods[i], true);
	key(code, true);
	key(code, false);
	for (int i = nmods - 1; i >= 0; i--)
		key(mods[i], false);
}

static bool want_numbers(const hc_cmd *c, int n, long *v)
{
	if (c->argc < n)
		return false;
	for (int i = 0; i < n; i++)
		if (!hc_number(c->argv[i], &v[i]))
			return false;
	return true;
}

// Returns false when the verb is not an input verb
static bool input_verb(const hc_cmd *c)
{
	long v[4];
	uint8 mods[4], code;
	uint32 t0 = ReadMacInt32(0x16a);
	if (!strcmp(c->verb, "MOVE")) {
		if (!want_numbers(c, 2, v))
			goto bad;
		mouse_to(v[0], v[1]);
	} else if (!strcmp(c->verb, "CLICK")) {		// x y [button 0..2] [count]
		long b = 0, count = 1;
		if (!want_numbers(c, 2, v) || (c->argc > 2 && !hc_number(c->argv[2], &b)) ||
		    (c->argc > 3 && !hc_number(c->argv[3], &count)) || b < 0 || b > 2 || count < 1 || count > 3)
			goto bad;
		mouse_to(v[0], v[1]);
		for (int i = 0; i < count; i++) {
			button(b, true);
			button(b, false);
		}
	} else if (!strcmp(c->verb, "DRAG")) {		// x1 y1 x2 y2
		if (!want_numbers(c, 4, v))
			goto bad;
		mouse_to(v[0], v[1]);
		button(0, true);
		for (int i = 1; i <= 8; i++)
			mouse_to(v[0] + (v[2] - v[0]) * i / 8, v[1] + (v[3] - v[1]) * i / 8);
		Delay(5);
		button(0, false);
	} else if (!strcmp(c->verb, "BUTTON")) {	// button down(0/1)
		if (!want_numbers(c, 2, v) || v[0] < 0 || v[0] > 2)
			goto bad;
		button(v[0], v[1] != 0);
	} else if (!strcmp(c->verb, "KEY") || !strcmp(c->verb, "KEYDOWN") || !strcmp(c->verb, "KEYUP")) {
		int nm = c->argc >= 1 ? hc_key_combo(c->argv[0], mods, &code) : -1;
		if (nm < 0)
			goto bad;
		if (!c->verb[3])
			key_tap(mods, nm, code);
		else
			key(code, c->verb[3] == 'D');
	} else if (!strcmp(c->verb, "TEXT")) {
		if (c->argc < 1)
			goto bad;
		int shift;
		for (const char *p = c->argv[0]; *p; p++)
			if (hc_char_key((uint8)*p, &shift) < 0) {
				reply_id(c->id, "ERR args character has no key on the US layout (use TYPE, needs AmitoshAgent)");
				return true;
			}
		for (const char *p = c->argv[0]; *p && !stop_request; p++) {
			int k = hc_char_key((uint8)*p, &shift);
			uint8 sh = HC_MOD_SHIFT;
			key_tap(&sh, shift, k);
		}
	} else
		return false;
	{
		char s[100];
		Delay(5);
		// ticks=0: the Mac is not running its interrupts, the input is not being processed
		sprintf(s, "OK mac_started=%ld ticks=%lu", HasMacStarted() ? 1L : 0L, (unsigned long)(ReadMacInt32(0x16a) - t0));
		reply_id(c->id, s);
	}
	return true;
bad:
	reply_id(c->id, "ERR args bad or missing arguments");
	return true;
}

// ===========================================================================
//  Windows, controls and menus by name
// ===========================================================================

static void menu_select(const hc_cmd *c, bool synced)
{
	int m = hc_ui_find_menu(&ui, c->argv[0]);
	if (m < 0) {
		reply_id(c->id, "ERR notfound no such menu in the current application (see UI)");
		return;
	}
	int i = hc_ui_find_item(&ui, m, c->argv[1]);
	if (i < 0) {
		reply_id(c->id, "ERR notfound no such item in that menu (submenus are not supported)");
		return;
	}
	const hc_item *it = &ui.items[i];
	char s[120];
	if (!it->enabled) {
		reply_id(c->id, "ERR disabled_item the menu item is disabled");
		return;
	}
	if (it->key > 32) {				// the command key is the reliable way
		uint8 cmd = HC_MOD_CMD;
		int shift;
		int k = hc_char_key((uint8)((it->key >= 'A' && it->key <= 'Z') ? it->key + 32 : it->key), &shift);
		if (k >= 0) {
			key_tap(&cmd, 1, k);
			sprintf(s, "OK via=commandkey synced=%ld", synced ? 1L : 0L);
			reply_id(c->id, s);
			return;
		}
	}
	// Pull the menu down and move over it until the menu definition says it is on our item
	// (MenuDisable, $B54: menu ID and item under the mouse). No guessing of item heights.
	int x = ui.menu[m].left + 12;
	uint32 height = VideoMonitors.empty() ? 480 : VideoMonitors[0]->get_current_mode().y;
	uint32 width = VideoMonitors.empty() ? 640 : VideoMonitors[0]->get_current_mode().x;
	uint32 target = ((uint32)(uint16)ui.menu[m].id << 16) | (uint32)it->item;
	mouse_to(x, 8);
	WriteMacInt32(0xb54, 0);
	button(0, true);
	Delay(10);
	bool hit = false;
	for (uint32 y = 24; y < height - 2 && !hit && !stop_request; y += 5) {
		mouse_to(x, y);
		hit = ReadMacInt32(0xb54) == target;
	}
	if (!hit)
		mouse_to(width - 2, height - 2);	// release away from the menu: nothing is chosen
	button(0, false);
	if (hit) {
		sprintf(s, "OK via=mouse synced=%ld", synced ? 1L : 0L);
		reply_id(c->id, s);
	} else
		reply_id(c->id, "ERR notfound could not reach the item with the mouse (nothing was chosen)");
}

static bool ui_verb(const hc_cmd *c)
{
	bool is_ui = !strcmp(c->verb, "UI"), click = !strcmp(c->verb, "UICLICK"), menu = !strcmp(c->verb, "MENU");
	if (!is_ui && !click && !menu)
		return false;
	if ((click || menu) && c->argc < 2) {
		reply_id(c->id, "ERR args two names needed");
		return true;
	}
	if (!HasMacStarted()) {
		reply_id(c->id, "ERR nomac the Mac has not started yet");
		return true;
	}
	// optional last argument: the application whose windows are meant
	int app_arg = is_ui ? 0 : 2;
	bool synced = ui_snapshot(c->argc > app_arg ? c->argv[app_arg] : "");
	if (is_ui) {
		char s[80];
		size_t n = hc_ui_format(&ui, text_buf, sizeof(text_buf));
		sprintf(s, "OK synced=%ld windows=%ld menus=%ld", synced ? 1L : 0L, (long)ui.nwin, (long)ui.nmenu);
		reply_id(c->id, s, text_buf, n);
	} else if (!synced) {
		reply_id(c->id, "ERR timeout the application never became current (hung, or wrong name); see UI");
	} else if (menu) {
		menu_select(c, synced);
	} else {
		int k = hc_ui_find_control(&ui, c->argv[0], c->argv[1]);
		if (k < 0)
			reply_id(c->id, "ERR notfound no visible control with that window and title (see UI)");
		else if (!ui.ctl[k].enabled)
			reply_id(c->id, "ERR disabled_item the control is disabled");
		else {
			const hc_rect *r = &ui.ctl[k].r;
			int x = (r->left + r->right) / 2, y = (r->top + r->bottom) / 2;
			mouse_to(x, y);
			button(0, true);
			button(0, false);
			char s[80];
			sprintf(s, "OK x=%ld y=%ld", (long)x, (long)y);
			reply_id(c->id, s);
		}
	}
	return true;
}

// ===========================================================================
//  Requests for AmitoshAgent
// ===========================================================================

// Queue a request. NULL = queued, else the ERR line
static const char *forward(const hc_cmd *c, const char *reply_path, ULONG timeout_secs)
{
	if (!agent_alive())
		return "ERR noagent AmitoshAgent is not polling (not running, or the Mac is hung or booting)";
	slot_t *s = NULL;
	for (int i = 0; i < SLOTS; i++)
		if (slots[i].state == S_FREE) {
			s = &slots[i];
			break;
		}
	if (!s || !s->data)
		return "ERR busy too many requests are waiting for the Mac";
	int skip = -1;			// the argument that is an Amiga path
	s->xfer = 0;
	s->path[0] = 0;
	if (!strcmp(c->verb, "GET")) {
		s->xfer = 1;
		skip = 1;
	} else if (!strcmp(c->verb, "PUT")) {
		s->xfer = 2;
		skip = 0;
	}
	if (skip >= 0) {
		if (strlen(c->argv[skip]) >= sizeof(s->path) || !c->argv[skip][0])
			return "ERR args bad Amiga path";
		strcpy(s->path, c->argv[skip]);
		if (s->xfer == 2) {
			BPTR l = Lock((STRPTR)s->path, ACCESS_READ);
			if (!l)
				return "ERR notfound the Amiga file does not exist";
			UnLock(l);
		}
	}
	char line[HC_LINE + 40];
	sprintf(line, "%lu\t%s", (unsigned long)c->id, c->verb);
	for (int i = 0; i < c->argc; i++)
		if (i != skip) {
			if (strlen(line) + strlen(c->argv[i]) + 2 >= sizeof(s->line))
				return "ERR args line too long";
			strcat(line, "\t");
			strcat(line, c->argv[i]);
		}
	strcpy(s->line, line);
	s->id = c->id;
	s->len = 0;
	s->truncated = 0;
	s->status[0] = 0;
	s->timeout = timeout_secs * 50;
	s->deadline = now_ticks() + s->timeout;
	strncpy(s->reply, reply_path, sizeof(s->reply) - 1);
	s->state = S_QUEUED;
	return NULL;
}

// Write the replies of finished and timed-out requests
static void finish_slots(void)
{
	for (int i = 0; i < SLOTS; i++) {
		slot_t *s = &slots[i];
		if (s->state == S_DONE) {
			char st[240];
			sprintf(st, "%.200s%s", s->status, s->truncated ? " truncated=1" : "");
			reply(s->reply, st, s->data, s->len);
			s->state = S_FREE;
		} else if (s->state != S_FREE && (LONG)(now_ticks() - s->deadline) > 0) {
			Forbid();
			int was = s->state;
			s->state = S_FREE;
			Permit();
			reply(s->reply, was == S_QUEUED ? "ERR timeout AmitoshAgent did not fetch the request" :
				"ERR timeout AmitoshAgent did not finish the request");
		}
	}
}

// ===========================================================================
//  Status and diagnostic report
// ===========================================================================

static void build_info(char *out)
{
	uint32 t0 = ReadMacInt32(0x16a), irq0 = agent_irqs, idle0 = agent_idle_calls, fr0 = agent_frames;
	Delay(50);
	char app[32];
	hc_read_pstr(&mac_mem, 0x910, app, sizeof(app));
	uint32 w = 0, h = 0, bits = 0;
	if (!VideoMonitors.empty()) {
		const video_mode &m = VideoMonitors[0]->get_current_mode();
		w = m.x;
		h = m.y;
		bits = 1u << m.depth;
	}
	uint16 sysv = ReadMacInt16(0x15a);
	sprintf(out,
		"host_agent_version=%ld\n"
		"mac_started=%ld\n"
		"mac_ticks=%lu\n"
		"mac_ticks_per_second=%lu\n"
		"interrupts_per_second=%lu\n"
		"idle_calls_per_second=%lu\n"
		"frames_per_second=%lu\n",
		(long)AGENT_VERSION, HasMacStarted() ? 1L : 0L, (unsigned long)ReadMacInt32(0x16a),
		(unsigned long)(ReadMacInt32(0x16a) - t0), (unsigned long)(agent_irqs - irq0),
		(unsigned long)(agent_idle_calls - idle0), (unsigned long)(agent_frames - fr0));
	sprintf(out + strlen(out),
		"mac_system_version=%lx.%lx.%lx\n"
		"current_application=%s\n"
		"last_system_error=%ld\n"
		"screen=%lux%lux%lu\n"
		"remote_pref=%ld\n"
		"remote_switch=%ld\n"
		"agent_alive=%ld\n",
		(unsigned long)((sysv >> 8) & 15), (unsigned long)((sysv >> 4) & 15), (unsigned long)(sysv & 15), app, (long)(int16)ReadMacInt16(0xaf0),
		(unsigned long)w, (unsigned long)h, (unsigned long)bits, remote_pref ? 1L : 0L, (long)switch_on, agent_alive() ? 1L : 0L);
	sprintf(out + strlen(out),
		"rom_size=%lu\n"
		"rom_version=%04lx\n"
		"rom_checksum=%08lx\n"
		"mac_ram=%lu\n"
		"amiga_attnflags=%04lx\n"
		"amiga_free_fast=%lu\n"
		"amiga_free_chip=%lu\n",
		(unsigned long)ROMSize, (unsigned long)ROMVersion, (unsigned long)ReadMacInt32(ROMBaseMac), (unsigned long)RAMSize,
		(unsigned long)SysBase->AttnFlags, (unsigned long)AvailMem(MEMF_FAST), (unsigned long)AvailMem(MEMF_CHIP));
	audio_status_line(out + strlen(out));
	{	// pref extfstrace: the last calls to the shared volume
		static char xt[96 * 130];
		int n = extfs_trace_dump(xt, sizeof(xt));
		if (n > 0) {
			BPTR f = Open((STRPTR)"RAM:Amitosh-ExtFS.txt", MODE_NEWFILE);
			if (f) {
				Write(f, xt, n);
				Close(f);
			}
		}
	}
}

static void dump_prefs(const prefs_desc *list, char *out, size_t max)
{
	for (; list->type != TYPE_END; list++) {
		char line[400];
		line[0] = 0;
		if (list->type == TYPE_STRING) {
			const char *s;
			for (int i = 0; (s = PrefsFindString(list->name, i)) != NULL && i < 16; i++) {
				sprintf(line, "%.40s %.300s\n", list->name, s);
				if (strlen(out) + strlen(line) < max)
					strcat(out, line);
			}
			continue;
		}
		if (list->type == TYPE_BOOLEAN)
			sprintf(line, "%.40s %s\n", list->name, PrefsFindBool(list->name) ? "true" : "false");
		else
			sprintf(line, "%.40s %ld\n", list->name, (long)PrefsFindInt32(list->name));
		if (strlen(out) + strlen(line) < max)
			strcat(out, line);
	}
}

static void join(char *out, const char *dir, const char *name)
{
	strcpy(out, dir);
	AddPart((STRPTR)out, (STRPTR)name, 290);
}

static void diag(const hc_cmd *c)
{
	if (c->argc < 1 || !c->argv[0][0] || strlen(c->argv[0]) > 240) {
		reply_id(c->id, "ERR args DIAG needs an Amiga drawer");
		return;
	}
	const char *dir = c->argv[0];
	BPTR l = Lock((STRPTR)dir, ACCESS_READ);
	if (!l)
		l = CreateDir((STRPTR)dir);
	if (!l) {
		reply_id(c->id, "ERR io cannot create the drawer");
		return;
	}
	UnLock(l);

	static char report[2048];
	char path[300], s[120];
	report[0] = 0;
#define NOTE(name, result) do { sprintf(report + strlen(report), "%s\t%.80s\n", name, result); } while (0)

	join(path, dir, "screenshot.png");
	const char *err = screenshot(path, s);
	NOTE("screenshot.png", err ? err : s);

	join(path, dir, "info.txt");
	build_info(text_buf);
	NOTE("info.txt", write_file(path, text_buf, strlen(text_buf), NULL, 0) ? "ok" : "write failed");

	join(path, dir, "prefs.txt");
	text_buf[0] = 0;
	dump_prefs(common_prefs_items, text_buf, sizeof(text_buf));
	dump_prefs(platform_prefs_items, text_buf, sizeof(text_buf));
	NOTE("prefs.txt", write_file(path, text_buf, strlen(text_buf), NULL, 0) ? "ok" : "write failed");

	join(path, dir, "mac.log");
	NOTE("mac.log", copy_file(maclog_path, path) ? "ok" : "not available (nothing logged yet)");
	join(path, dir, "host.log");
	NOTE("host.log", copy_file(HOST_LOG, path) ? "ok" : "not available (pref log off)");

	join(path, dir, "ui.txt");
	bool synced = HasMacStarted() && ui_snapshot("");
	if (!HasMacStarted())
		memset(&ui, 0, sizeof(ui));
	size_t n = hc_ui_format(&ui, text_buf, sizeof(text_buf));
	NOTE("ui.txt", !write_file(path, text_buf, n, NULL, 0) ? "write failed" :
		synced ? "ok" : "unsynchronised (no application became current: Mac hung or booting)");

	// What only the Mac application can tell
	static const struct { const char *verb, *file; } ask[] = {
		{"SYSINFO", "sysinfo.txt"}, {"PS", "processes.txt"}, {"VOLUMES", "volumes.txt"}
	};
	for (int i = 0; i < 3 && !stop_request; i++) {
		hc_cmd q;
		memset(&q, 0, sizeof(q));
		q.id = 4000000000UL + i;
		strcpy(q.verb, ask[i].verb);
		join(path, dir, ask[i].file);
		DeleteFile((STRPTR)path);
		const char *e = switch_on ? forward(&q, path, 8) : "ERR switched_off the Agent tab switch is off";
		if (e) {
			NOTE(ask[i].file, e);
			continue;
		}
		BPTR got = 0;
		for (int t = 0; t < 100 && !got && !stop_request; t++) {
			Delay(5);
			finish_slots();
			got = Lock((STRPTR)path, ACCESS_READ);
		}
		if (got)
			UnLock(got);
		NOTE(ask[i].file, got ? "ok" : "no answer");
	}
	join(path, dir, "report.txt");
	write_file(path, report, strlen(report), NULL, 0);
	reply_id(c->id, "OK", report, strlen(report));
#undef NOTE
}

// ===========================================================================
//  The process
// ===========================================================================

static void run_line(const char *line)
{
	static hc_cmd c;
	int r = hc_parse(line, &c);
	if (r == -1)
		return;
	if (r < 0) {
		reply_id(c.id, "ERR args cannot parse the line");
		return;
	}
	if (!strcmp(c.verb, "STATUS")) {
		build_info(text_buf);
		reply_id(c.id, "OK", text_buf, strlen(text_buf));
		return;
	}
	// The diagnostic report is for the user's own troubleshooting: it needs only "agent"
	if (!strcmp(c.verb, "DIAG")) {
		diag(&c);
		return;
	}
	// Send report (SYS:Amitosh-Report.lha), as the button and the hotkey: also only "agent"
	if (!strcmp(c.verb, "REPORT")) {
		static char msg[1200];
		int ok = report_make("remote control (REPORT)", msg, sizeof(msg));
		reply_id(c.id, ok ? "OK" : "ERR io report not written", msg, strlen(msg));
		return;
	}
	if (!remote_pref) {
		reply_id(c.id, "ERR remote_off remote control is off: set the pref \"remote true\" and restart Amitosh");
		return;
	}
	if (!switch_on) {
		reply_id(c.id, "ERR switched_off remote control is switched off in Amitosh Control (Agent tab)");
		return;
	}
	if (!strcmp(c.verb, "SHOT")) {
		char info[100], s[120];
		if (c.argc < 1) {
			reply_id(c.id, "ERR args SHOT needs a file name");
			return;
		}
		const char *err = screenshot(c.argv[0], info);
		sprintf(s, "%s %s", err ? "ERR io" : "OK", err ? err : info);
		reply_id(c.id, s);
	} else if (!strcmp(c.verb, "QUITEMU")) {
		reply_id(c.id, "OK quit requested");
		RequestQuit();
	} else if (!strcmp(c.verb, "SHUTMAC")) {
		// as "Shut down Mac" in the quit requester: Special > Shut Down, then Amitosh quits
		reply_id(c.id, "OK Mac Shut Down requested");
		hlog("REMOTE SHUTMAC: asking the Mac for Special > Shut Down");
		appdrop_request_shutdown();
	} else if (input_verb(&c) || ui_verb(&c)) {
		;
	} else {
		int need = hc_mac_verb(c.verb);
		if (need < 0)
			reply_id(c.id, "ERR unknown unknown verb");
		else if (c.argc < need)
			reply_id(c.id, "ERR args missing arguments");
		else {
			char path[300];
			sprintf(path, "%.270s.%lu", reply_base, (unsigned long)c.id);
			const char *e = forward(&c, path, 30);
			if (e)
				reply(path, e);
		}
	}
}

static void take_commands(void)
{
	static char buf[4096];
	char run[300];
	sprintf(run, "%.280s.run", cmd_path);
	// Renaming first: a line appended meanwhile goes into a new file and is not lost
	DeleteFile((STRPTR)run);
	if (!Rename((STRPTR)cmd_path, (STRPTR)run))
		return;
	BPTR f = Open((STRPTR)run, MODE_OLDFILE);
	if (!f)
		return;
	LONG n = Read(f, buf, sizeof(buf) - 1);
	Close(f);
	DeleteFile((STRPTR)run);
	if (n <= 0)
		return;
	buf[n] = 0;
	for (char *p = buf; *p && !stop_request; ) {
		char *e = p;
		while (*e && *e != '\n')
			e++;
		char *next = *e ? e + 1 : e;
		if (e > p && e[-1] == '\r')
			e--;
		*e = 0;
		if (*p)
			run_line(p);
		p = next;
	}
}

static __saveds void hostctl_process(void)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	me->pr_WindowPtr = (APTR)-1;		// never a requester: nobody may be looking
	while (!stop_request) {
		take_commands();
		finish_slots();
		Delay(5);
	}
	Forbid();
	proc = NULL;
}

void hostctl_init(const char *shared_dir, const char *maclog)
{
	const char *p = PrefsFindString("hostcmd");
	if (p && *p)
		cmd_path = p;
	p = PrefsFindString("hostreply");
	if (p && *p)
		reply_base = p;
	maclog_path = maclog;
	remote_pref = PrefsFindBool("remote");
	if (shared_dir[0]) {
		sprintf(off_path, "%.280s", shared_dir);
		AddPart((STRPTR)off_path, (STRPTR)"Amitosh Agent Off", sizeof(off_path));
		BPTR l = Lock((STRPTR)off_path, ACCESS_READ);
		switch_on = l == 0;
		if (l)
			UnLock(l);
	}
	for (int i = 0; i < SLOTS; i++)
		slots[i].data = (char *)AllocVec(DATA_MAX, MEMF_ANY);
	DeleteFile((STRPTR)cmd_path);		// commands left from an earlier run are not for this one
	stop_request = 0;
	proc = CreateNewProcTags(
		NP_Entry, (ULONG)hostctl_process,
		NP_Name, (ULONG)"Amitosh remote control",
		NP_Priority, 1,
		NP_StackSize, 32768,
		TAG_END);
}

void hostctl_exit(void)
{
	hostctl_ui_wanted = 0;
	stop_request = 1;
	while (proc)		// all its loops look at stop_request; its code must not be unloaded under it
		Delay(1);
	for (int i = 0; i < SLOTS; i++) {
		slots[i].state = S_FREE;
		if (slots[i].data)
			FreeVec(slots[i].data);
		slots[i].data = NULL;
	}
}

// ===========================================================================
//  Host channel functions 14..19 (emulation task)
// ===========================================================================

static slot_t *taken(uint32 id)
{
	for (int i = 0; i < SLOTS; i++)
		if (slots[i].state == S_TAKEN && slots[i].id == id) {
			slots[i].deadline = now_ticks() + slots[i].timeout;
			return &slots[i];
		}
	return NULL;
}

// The file of one fork of a transfer (the layout of the shared drawer, extfs_amiga.cpp)
static bool fork_path(const char *path, int fork, char *out, bool create_dir)
{
	if (fork == 0) {
		strcpy(out, path);
		return true;
	}
	const char *name = (const char *)FilePart((STRPTR)path);
	int dirlen = name - path;
	memcpy(out, path, dirlen);
	out[dirlen] = 0;
	AddPart((STRPTR)out, (STRPTR)(fork == 1 ? ".rsrc" : ".finf"), 300);
	if (create_dir) {
		BPTR l = CreateDir((STRPTR)out);
		if (l)
			UnLock(l);
	}
	return AddPart((STRPTR)out, (STRPTR)name, 300) != 0;
}

// d1 = length, d2 = request id, d3 = fork (0 data, 1 resource, 2 Finder info), d4 = offset
static int32 xfer(M68kRegisters *r, bool writing)
{
	slot_t *s = taken(r->d[2]);
	uint32 len = r->d[1], fork = r->d[3], off = r->d[4];
	uint32 buf = writing ? r->a[0] : r->a[1];
	if (!s || s->xfer != (writing ? 1 : 2) || fork > 2 || len > 65536 || off > 0x7fffffffUL || !mvalid(NULL, buf, len))
		return -1;
	char path[320];
	if (!fork_path(s->path, fork, path, writing && fork))
		return -1;
	BPTR f = Open((STRPTR)path, !writing ? MODE_OLDFILE : off == 0 ? MODE_NEWFILE : MODE_OLDFILE);
	if (!f)
		return (!writing && fork) ? 0 : -2;		// a file without resource fork or Finder info
	if (writing && off == 0 && fork == 0) {			// no stale forks of an older file
		char other[320];
		for (int k = 1; k <= 2; k++)
			if (fork_path(s->path, k, other, false))
				DeleteFile((STRPTR)other);
	}
	int32 n = -3;
	if (Seek(f, off, OFFSET_BEGINNING) >= 0)
		n = writing ? Write(f, (APTR)buf, len) : Read(f, (APTR)buf, len);
	if (!Close(f) || n < 0 || (writing && (uint32)n != len))
		return -3;
	return n;
}

static void emulop_function(M68kRegisters *r)
{
	switch (r->d[0]) {
		case AGENT_FN_REQ_POLL: {		// a0 = buffer, d1 = size -> d0 = length, 0 none, -2 switched off
			agent_seen = now_ticks();
			if (!switch_on) {		// the only requests with remote off are DIAG's read-only ones
				r->d[0] = (uint32)-2;
				break;
			}
			r->d[0] = 0;
			for (int i = 0; i < SLOTS; i++) {
				slot_t *s = &slots[i];
				uint32 n;
				if (s->state != S_QUEUED || (n = strlen(s->line)) + 1 > r->d[1] || !mvalid(NULL, r->a[0], n + 1))
					continue;
				memcpy(Mac2HostAddr(r->a[0]), s->line, n + 1);
				s->state = S_TAKEN;
				s->deadline = now_ticks() + s->timeout;
				r->d[0] = n;
				break;
			}
			break;
		}
		case AGENT_FN_REQ_DATA: {		// a0 = bytes, d1 = length, d2 = id -> d0 = 0 or -1
			agent_seen = now_ticks();
			slot_t *s = taken(r->d[2]);
			uint32 n = r->d[1];
			if (!s || n > DATA_MAX || !mvalid(NULL, r->a[0], n)) {
				r->d[0] = (uint32)-1;
				break;
			}
			if (n > DATA_MAX - s->len) {
				n = DATA_MAX - s->len;
				s->truncated = 1;
			}
			memcpy(s->data + s->len, Mac2HostAddr(r->a[0]), n);
			s->len += n;
			r->d[0] = 0;
			break;
		}
		case AGENT_FN_REQ_DONE: {		// a0 = status C string, d2 = id -> d0 = 0 or -1
			agent_seen = now_ticks();
			slot_t *s = taken(r->d[2]);
			if (!s) {
				r->d[0] = (uint32)-1;
				break;
			}
			uint32 n = 0, c;
			while (n < sizeof(s->status) - 1 && mvalid(NULL, r->a[0] + n, 1) && (c = ReadMacInt8(r->a[0] + n)) != 0)
				s->status[n++] = c < 32 ? ' ' : c;
			s->status[n] = 0;
			s->state = S_DONE;
			r->d[0] = 0;
			break;
		}
		case AGENT_FN_XFER_READ:
			agent_seen = now_ticks();
			r->d[0] = remote_pref && switch_on ? xfer(r, false) : -1;
			break;
		case AGENT_FN_XFER_WRITE:
			agent_seen = now_ticks();
			r->d[0] = remote_pref && switch_on ? xfer(r, true) : -1;
			break;
		case AGENT_FN_SWITCH:			// d1 = 0 off, 1 on, 2 ask -> d0 = state, -2 = pref remote off
			if (!remote_pref) {		// the Mac can never turn on what the Amiga side left off
				r->d[0] = (uint32)-2;
				break;
			}
			if (r->d[1] < 2) {
				switch_on = r->d[1];
				if (off_path[0]) {
					if (switch_on)
						DeleteFile((STRPTR)off_path);
					else {
						BPTR f = Open((STRPTR)off_path, MODE_NEWFILE);
						if (f)
							Close(f);
					}
				}
			}
			r->d[0] = switch_on;
			break;
		default:
			r->d[0] = AGENT_UNKNOWN;
			break;
	}
}

void hostctl_emulop(M68kRegisters *r)
{
	// never a "please insert volume" requester: it would stop the Mac behind its own screen
	struct Process *me = (struct Process *)FindTask(NULL);
	APTR old = me->pr_WindowPtr;
	me->pr_WindowPtr = (APTR)-1;
	emulop_function(r);
	me->pr_WindowPtr = old;
}
