/*
 *  gui_gadtools.c - the GadTools preference window, for systems without MUI
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Laid out from the screen font, with menus and underlined shortcuts as the
 *  Amiga style guide asks.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <libraries/asl.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/graphics.h>
#include <proto/asl.h>
#include <proto/dos.h>
#include <clib/alib_protos.h>
#include <string.h>

#include "settings.h"
#include "textwrap.h"
#include "precheck.h"
#include "picklist.h"
#include "../report.h"

enum {
	G_ROM, G_FLOPPY, G_SHARED,									/* string fields */
	G_PICK,														/* + string field */
	G_VERDICT = G_PICK + 3, G_ETHER, G_MEMORY, G_DISPLAY, G_SIZE, G_SOUND,
	G_DISKS, G_ADD, G_NEW, G_REMOVE, G_UP,
	G_ASSIST, G_START, G_SAVE, G_QUIT,
	G_CFG, G_CFGNEW, G_CFGDUP, G_CFGDEL, G_AGENT, G_USESHARED, G_ALLDRIVES, G_AHI, G_AHITEXT, G_DSIZE, G_DCOL, G_DPICK, G_DTEXT, G_PAGE, G_MODESW, G_IDLE, G_REMOTE, G_CLIP, G_DROP, G_WHEEL, G_SCALE, G_REPORT, G_COUNT
};
#define FIELDS 3
#define DISK_ROWS 5
enum { M_ABOUT = 1, M_QUIT, M_SAVE, M_REPORT };

static struct NewMenu menus[] = {
	{ NM_TITLE, (STRPTR)"Project", 0, 0, 0, 0 },
	{ NM_ITEM, (STRPTR)"About...", (STRPTR)"?", 0, 0, (APTR)M_ABOUT },
	{ NM_ITEM, NM_BARLABEL, 0, 0, 0, 0 },
	{ NM_ITEM, (STRPTR)"Send report...", (STRPTR)"R", 0, 0, (APTR)M_REPORT },
	{ NM_ITEM, NM_BARLABEL, 0, 0, 0, 0 },
	{ NM_ITEM, (STRPTR)"Quit", (STRPTR)"Q", 0, 0, (APTR)M_QUIT },
	{ NM_TITLE, (STRPTR)"Settings", 0, 0, 0, 0 },
	{ NM_ITEM, (STRPTR)"Save settings", (STRPTR)"S", 0, 0, (APTR)M_SAVE },
	{ NM_END, 0, 0, 0, 0, 0 }
};

static struct Gadget *gad[G_COUNT];
static struct Window *win;
static char verdict[120];
static char ahi_text[100];
static char disp_text[160];
static struct display disp;
static int ahi_present;

/* A screen too short for one tall window (a 640 x 256 PAL Workbench): the settings are cut into
   three pages behind a "Page" cycle gadget. Each page has its own gadget list (own context); the
   header and the bottom buttons live in the window's own list. On a tall screen paged = 0 and
   there is just the one list. */
enum { PAGE_MAC, PAGE_DISKS, PAGE_SOUND, PAGE_COUNT };
static const char *const page_labels[PAGE_COUNT + 1] = { "Macintosh", "Disks", "Sound and network", NULL };
static struct Gadget *glist, *pglist[PAGE_COUNT];
static int paged, curpage;

/* Is the gadget on show? A gadget on a page that is not shown must not be refreshed into the
   window (GT_SetGadgetAttrs with a window redraws it): it is updated without a window instead. */
static int visible(struct Gadget *g)
{
	struct Gadget *p;
	if (!g)
		return 0;
	if (!paged)
		return 1;
	for (p = glist; p; p = p->NextGadget)
		if (p == g)
			return 1;
	for (p = pglist[curpage]; p; p = p->NextGadget)
		if (p == g)
			return 1;
	return 0;
}
#define GTSET(g, ...) GT_SetGadgetAttrs((g), visible(g) ? win : NULL, NULL, __VA_ARGS__)

/* Show page n: take the old page's gadgets out, wipe their area, put the new ones in */
static void show_page(int n, int top)
{
	if (!paged || n == curpage || n < 0 || n >= PAGE_COUNT)
		return;
	RemoveGList(win, pglist[curpage], -1);
	curpage = n;
	SetAPen(win->RPort, 0);
	RectFill(win->RPort, win->BorderLeft, top, win->Width - win->BorderRight - 1,
		win->Height - win->BorderBottom - 1);
	AddGList(win, pglist[curpage], ~0, -1, NULL);
	RefreshGList(pglist[curpage], win, NULL, -1);
	GT_RefreshWindow(win, NULL);
}

/* The AHI mode line and button follow the sound choice */
static void ahi_show(const struct settings *s, int sound)
{
	if (!ahi_present)
		strcpy(ahi_text, AHI_MISSING_TEXT);
	else if (sound == SOUND_AHI)
		ahi_mode_label(s->ahi_id, ahi_text, sizeof(ahi_text));
	else
		ahi_text[0] = 0;
	GTSET(gad[G_AHITEXT], GTTX_Text, (ULONG)ahi_text, TAG_END);
	GTSET(gad[G_AHI], GA_Disabled, !(ahi_present && sound == SOUND_AHI), TAG_END);
}

/* Bring the four display gadgets in line with disp: labels, active entries, which are usable, the text */
static void disp_show(void)
{
	display_info(&disp, disp_text, sizeof(disp_text));
	GTSET(gad[G_DISPLAY], GTCY_Labels, (ULONG)display_kind_labels,
		GTCY_Active, disp.kind, TAG_END);
	GTSET(gad[G_DSIZE], GTCY_Labels, (ULONG)display_size_labels,
		GTCY_Active, disp.size, GA_Disabled, disp.kind != DISP_WINDOW, TAG_END);
	GTSET(gad[G_DCOL], GTCY_Active, disp.colours,
		GA_Disabled, disp.kind == DISP_OTHER, TAG_END);
	GTSET(gad[G_DPICK], GA_Disabled, disp.kind != DISP_SCREEN, TAG_END);
	GTSET(gad[G_DTEXT], GTTX_Text, (ULONG)disp_text, TAG_END);
}

static void say(const char *text)
{
	struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"Amitosh", (UBYTE *)"%s", (UBYTE *)"OK" };
	APTR args[1];
	static char w[2400];
	text_wrap(text, w, sizeof(w), 64);
	args[0] = (APTR)w;
	EasyRequestArgs(win, &es, NULL, args);
}

static const char *text_of(int g)
{
	return (const char *)((struct StringInfo *)gad[g]->SpecialInfo)->Buffer;
}

static char shared_path[PATHLEN];
static struct List disk_list;
static struct Node disk_node[MAX_DISKS];
static char disk_text[MAX_DISKS][PATHLEN + 40];

/* Rebuild the listview from the settings */
static void refill(const struct settings *s, int active)
{
	int i;
	GTSET(gad[G_DISKS], GTLV_Labels, (ULONG)~0, TAG_END);
	NewList(&disk_list);
	for (i = 0; i < s->disk_count; i++) {
		disk_label(s->disks[i], disk_text[i], sizeof(disk_text[i]));
		disk_node[i].ln_Name = disk_text[i];
		AddTail(&disk_list, &disk_node[i]);
	}
	GTSET(gad[G_DISKS], GTLV_Labels, (ULONG)&disk_list,
		GTLV_Selected, (ULONG)(s->disk_count ? active : ~0), TAG_END);
}

static void collect(struct settings *s, int memory, int sound, int ether)
{
	char *field[FIELDS];
	int i;
	field[0] = s->rom; field[1] = s->floppy; field[2] = s->shared;
	for (i = 0; i < FIELDS; i++) {
		strncpy(field[i], text_of(G_ROM + i), PATHLEN - 1);
		field[i][PATHLEN - 1] = 0;
	}
	display_format(&disp, s->screen);
	ether_value(ether, s->ether);
	s->memory_mb = memory_sizes[memory];
	s->sound = sound;
}

static void show_verdict(const char *rom)
{
	rom_verdict(rom, verdict, sizeof(verdict));
	GTSET(gad[G_VERDICT], GTTX_Text, (ULONG)verdict, TAG_END);
}

static struct cfglist cfgs;

/* A cycle gadget whose list is too long (picklist.h) shows the current choice as its only entry,
   and a click opens the list requester instead */
struct pickgad {
	const char *one[2];
	char text[100];
	int maxchars;
};
static struct pickgad pg_cfg = { { NULL, NULL }, "", 18 };
static struct pickgad pg_ether = { { NULL, NULL }, "", 54 };

static const char **pick_labels(struct pickgad *p, const char **labels, int count, int active)
{
	if (!pick_is_list(count))
		return labels;
	pick_button_text(p->text, sizeof(p->text), labels[pick_clamp(active, count)], count, p->maxchars);
	p->one[0] = p->text;
	p->one[1] = NULL;
	return p->one;
}

/* The index of the active configuration in the list (it may have changed since the gadget was made) */
static int cfg_current(const struct settings *s)
{
	int i;
	for (i = 0; i < cfgs.count; i++)
		if (stricmp(cfgs.names[i], s->config) == 0)
			return i;
	return 0;
}

static int pick_active(int count, int active)
{
	return pick_is_list(count) ? 0 : active;
}

static void ether_gadget(int active)
{
	GTSET(gad[G_ETHER],
		GTCY_Labels, (ULONG)pick_labels(&pg_ether, ether_labels, ether_count(), active),
		GTCY_Active, pick_active(ether_count(), active), TAG_END);
}

/* The Configuration cycle from the files, with *s's configuration shown */
static void cfg_rebuild(const struct settings *s)
{
	int idx = cfglist_init(&cfgs, s->config);
	GTSET(gad[G_CFG], GTCY_Labels, (ULONG)pick_labels(&pg_cfg, cfgs.labels, cfgs.count, idx),
		GTCY_Active, pick_active(cfgs.count, idx), TAG_END);
	GTSET(gad[G_CFGDEL], GA_Disabled, config_is_default(s->config), TAG_END);
}

/* Every field from *s again, after another configuration was loaded */
static void reload(const struct settings *s, int *memory, int *ether, int *sound, int *sel)
{
	GTSET(gad[G_ROM], GTST_String, (ULONG)s->rom, TAG_END);
	GTSET(gad[G_FLOPPY], GTST_String, (ULONG)s->floppy, TAG_END);
	GTSET(gad[G_SHARED], GTST_String, (ULONG)s->shared, TAG_END);
	display_parse(&disp, s->screen);
	disp_show();
	ether_init(s->ether);
	*ether = ether_index(s->ether) < 0 ? 0 : ether_index(s->ether);
	ether_gadget(*ether);
	*memory = memory_index(s->memory_mb);
	GTSET(gad[G_MEMORY], GTCY_Active, *memory, TAG_END);
	*sound = s->sound;
	GTSET(gad[G_SOUND], GTCY_Active, *sound, TAG_END);
	ahi_show(s, *sound);
	GTSET(gad[G_AGENT], GTCB_Checked, s->agent != 0, TAG_END);
	GTSET(gad[G_MODESW], GTCB_Checked, s->modeswitch != 0, TAG_END);
	GTSET(gad[G_IDLE], GTCB_Checked, s->idlewait != 0, TAG_END);
	GTSET(gad[G_REMOTE], GTCB_Checked, s->remote != 0, TAG_END);
	GTSET(gad[G_CLIP], GTCB_Checked, s->clipboard != 0, TAG_END);
	GTSET(gad[G_DROP], GTCB_Checked, s->appdrop != 0, TAG_END);
	GTSET(gad[G_WHEEL], GTCB_Checked, s->wheel != 0, TAG_END);
	GTSET(gad[G_SCALE], GTCB_Checked, s->scale2x != 0, TAG_END);
	*sel = 0;
	refill(s, 0);
	show_verdict(s->rom);
}

static void pick_path(int g, int drawers)
{
	char path[PATHLEN];
	if (ask_file(win, text_of(g), 0, drawers, path, sizeof(path)))
		GTSET(gad[g], GTST_String, (ULONG)path, TAG_END);
}

int gui_gadtools(struct settings *s, save_func save)
{
	static const char *labels[FIELDS] = { "ROM file", "Floppy image", "Shared folder" };
	struct Screen *scr;
	struct DrawInfo *dri;
	APTR vi = NULL;
	struct Gadget *last, *clast = NULL;
	int page_y = 0, ymax = 0;
	struct Menu *menu = NULL;
	struct NewGadget ng;
	const char *value[FIELDS];
	int fw, fh, row, y, left, width, pick, i, x, bw;
	int memory, ether, size = 2, sound, sel = 0, result = -1, cfg_index;

	if (!(scr = LockPubScreen(NULL)))
		return GUI_UNAVAILABLE;
	if (!(vi = GetVisualInfoA(scr, NULL))) {
		UnlockPubScreen(NULL, scr);
		return GUI_UNAVAILABLE;
	}
	dri = GetScreenDrawInfo(scr);
	fw = dri ? dri->dri_Font->tf_XSize : 8;
	fh = dri ? dri->dri_Font->tf_YSize : 8;
	if (dri)
		FreeScreenDrawInfo(scr, dri);

	display_parse(&disp, s->screen);
	display_info(&disp, disp_text, sizeof(disp_text));
	memory = memory_index(s->memory_mb);
	sound = s->sound;
	cfg_index = cfglist_init(&cfgs, s->config);
	rom_verdict(s->rom, verdict, sizeof(verdict));
	value[0] = s->rom; value[1] = s->floppy; value[2] = s->shared;
	ether_init(s->ether);
	ether = ether_index(s->ether) < 0 ? 0 : ether_index(s->ether);
	NewList(&disk_list);
	for (i = 0; i < s->disk_count; i++) {
		disk_label(s->disks[i], disk_text[i], sizeof(disk_text[i]));
		disk_node[i].ln_Name = disk_text[i];
		AddTail(&disk_list, &disk_node[i]);
	}

	row = fh + 8;
	left = scr->WBorLeft + 16 * fw;
	width = 58 * fw;
	pick = 4 * fw;
	paged = 0;
	curpage = 0;
	glist = NULL;
	memset(pglist, 0, sizeof(pglist));
rebuild:
	y = scr->WBorTop + scr->Font->ta_YSize + 1 + 6;
	ymax = 0;
	memset(gad, 0, sizeof(gad));
	last = CreateContext(&glist);
	memset(&ng, 0, sizeof(ng));
	ng.ng_TextAttr = scr->Font;
	ng.ng_VisualInfo = vi;

#define PLACE(g, x, w, text, flags) \
	(ng.ng_LeftEdge = (x), ng.ng_TopEdge = y, ng.ng_Width = (w), ng.ng_Height = fh + 6, \
	 ng.ng_GadgetText = (UBYTE *)(text), ng.ng_GadgetID = (g), ng.ng_Flags = (flags))
#define PAGE_BEGIN(p) do { if (paged) { if (y > ymax) ymax = y; y = page_y; \
	last = CreateContext(&pglist[p]); } } while (0)

	/* Configuration: cycle with New, Duplicate, Delete */
	bw = 11 * fw;
	PLACE(G_CFG, left, width - 3 * (bw + fw), "Configuration", PLACETEXT_LEFT);
	gad[G_CFG] = last = CreateGadget(CYCLE_KIND, last, &ng,
		GTCY_Labels, (ULONG)pick_labels(&pg_cfg, cfgs.labels, cfgs.count, cfg_index),
		GTCY_Active, pick_active(cfgs.count, cfg_index), TAG_END);
	PLACE(G_CFGNEW, left + width - 3 * (bw + fw) + fw, bw, "Ne_w...", PLACETEXT_IN);
	gad[G_CFGNEW] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	PLACE(G_CFGDUP, left + width - 2 * (bw + fw) + fw, bw, "Dupl_icate", PLACETEXT_IN);
	gad[G_CFGDUP] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	PLACE(G_CFGDEL, left + width - (bw + fw) + fw, bw, "Dele_te", PLACETEXT_IN);
	gad[G_CFGDEL] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_',
		GA_Disabled, config_is_default(s->config), TAG_END);
	y += row + 6;

	if (paged) {
		/* the page selector; the pages start under it, each in a gadget list of its own */
		PLACE(G_PAGE, left, width, "Page", PLACETEXT_LEFT);
		gad[G_PAGE] = last = CreateGadget(CYCLE_KIND, last, &ng,
			GTCY_Labels, (ULONG)page_labels, GTCY_Active, curpage, TAG_END);
		y += row + 6;
		clast = last;
		page_y = y;
	}
	PAGE_BEGIN(PAGE_MAC);

	/* ROM, memory, display */
	PLACE(G_ROM, left, width - pick, labels[0], PLACETEXT_LEFT);
	gad[G_ROM] = last = CreateGadget(STRING_KIND, last, &ng,
		GTST_String, (ULONG)value[0], GTST_MaxChars, PATHLEN - 1, TAG_END);
	PLACE(G_PICK, left + width - pick, pick, "...", PLACETEXT_IN);
	gad[G_PICK] = last = CreateGadget(BUTTON_KIND, last, &ng, TAG_END);
	y += row;
	PLACE(G_VERDICT, left, width, NULL, 0);
	gad[G_VERDICT] = last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)verdict, TAG_END);
	y += row;
	PLACE(G_MEMORY, left, width, "Memory", PLACETEXT_LEFT);
	gad[G_MEMORY] = last = CreateGadget(CYCLE_KIND, last, &ng,
		GTCY_Labels, (ULONG)memory_labels, GTCY_Active, memory, TAG_END);
	y += row;
	PLACE(G_DISPLAY, left, width, "Display", PLACETEXT_LEFT);
	gad[G_DISPLAY] = last = CreateGadget(CYCLE_KIND, last, &ng,
		GTCY_Labels, (ULONG)display_kind_labels, GTCY_Active, disp.kind, TAG_END);
	y += row;
	PLACE(G_DSIZE, left, width, "Window size", PLACETEXT_LEFT);
	gad[G_DSIZE] = last = CreateGadget(CYCLE_KIND, last, &ng,
		GTCY_Labels, (ULONG)display_size_labels, GTCY_Active, disp.size,
		GA_Disabled, disp.kind != DISP_WINDOW, TAG_END);
	y += row;
	PLACE(G_DCOL, left, width, "Colours", PLACETEXT_LEFT);
	gad[G_DCOL] = last = CreateGadget(CYCLE_KIND, last, &ng,
		GTCY_Labels, (ULONG)display_colour_labels, GTCY_Active, disp.colours,
		GA_Disabled, disp.kind == DISP_OTHER, TAG_END);
	y += row;
	PLACE(G_DPICK, left, 22 * fw, "Choose screen mode...", PLACETEXT_IN);
	gad[G_DPICK] = last = CreateGadget(BUTTON_KIND, last, &ng,
		GA_Disabled, disp.kind != DISP_SCREEN, TAG_END);
	PLACE(G_DTEXT, left + 23 * fw, width - 23 * fw, NULL, 0);
	gad[G_DTEXT] = last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)disp_text, TAG_END);
	y += row;
	/* two on one row: a 256 line screen has no room to spare */
	PLACE(G_MODESW, left, 26, "Mode switching", PLACETEXT_LEFT);
	gad[G_MODESW] = last = CreateGadget(CHECKBOX_KIND, last, &ng, GTCB_Checked, s->modeswitch != 0, TAG_END);
	PLACE(G_IDLE, left + 26 + 2 * fw, 26, "Sleep when idle", PLACETEXT_RIGHT);
	gad[G_IDLE] = last = CreateGadget(CHECKBOX_KIND, last, &ng, GTCB_Checked, s->idlewait != 0, TAG_END);
	y += row + 6;

	PAGE_BEGIN(PAGE_DISKS);

	/* Disks: list, buttons, size of a new disk */
	PLACE(G_DISKS, left, width, "Disks", PLACETEXT_LEFT);
	ng.ng_Height = DISK_ROWS * fh + 4;
	gad[G_DISKS] = last = CreateGadget(LISTVIEW_KIND, last, &ng,
		GTLV_Labels, (ULONG)&disk_list, GTLV_ShowSelected, (ULONG)NULL,
		GTLV_Selected, (ULONG)(s->disk_count ? 0 : ~0), GTLV_ScrollWidth, 16 + fw, TAG_END);
	y += DISK_ROWS * fh + 4 + 4;
	bw = (width - 3 * fw) / 4;
	PLACE(G_ADD, left, bw, "_Add disk...", PLACETEXT_IN);
	gad[G_ADD] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	PLACE(G_NEW, left + bw + fw, bw, "_New disk...", PLACETEXT_IN);
	gad[G_NEW] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	PLACE(G_REMOVE, left + 2 * (bw + fw), bw, "_Remove", PLACETEXT_IN);
	gad[G_REMOVE] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	PLACE(G_UP, left + 3 * (bw + fw), width - 3 * (bw + fw), "Move _up", PLACETEXT_IN);
	gad[G_UP] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	y += row;
	PLACE(G_SIZE, left, width, "New disk size", PLACETEXT_LEFT);
	gad[G_SIZE] = last = CreateGadget(CYCLE_KIND, last, &ng,
		GTCY_Labels, (ULONG)disk_size_labels, GTCY_Active, size, TAG_END);
	y += row + 6;

	/* floppy, shared drawer */
	for (i = 1; i <= 2; i++) {
		PLACE(G_ROM + i, left, width - pick, labels[i], PLACETEXT_LEFT);
		gad[G_ROM + i] = last = CreateGadget(STRING_KIND, last, &ng,
			GTST_String, (ULONG)value[i], GTST_MaxChars, PATHLEN - 1, TAG_END);
		PLACE(G_PICK + i, left + width - pick, pick, "...", PLACETEXT_IN);
		gad[G_PICK + i] = last = CreateGadget(BUTTON_KIND, last, &ng, TAG_END);
		y += row;
	}
	PLACE(G_ALLDRIVES, left, width, "All Ami_ga drives", PLACETEXT_IN);
	ng.ng_Width = 20 * fw;
	gad[G_ALLDRIVES] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	PLACE(G_USESHARED, left + 21 * fw, width, "Us_e Amitosh/Shared", PLACETEXT_IN);
	ng.ng_Width = 22 * fw;
	gad[G_USESHARED] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_',
		GA_Disabled, !shared_default(shared_path, sizeof(shared_path)), TAG_END);
	y += row;
	PLACE(G_USESHARED + 100, left, width, NULL, 0);
	last = CreateGadget(TEXT_KIND, last, &ng,
		GTTX_Text, (ULONG)"Mac volume Amiga: * = all drives, or one drawer. Empty = off", TAG_END);
	y += row;
	PAGE_BEGIN(PAGE_SOUND);
	ahi_present = ahi_installed();
	PLACE(G_SOUND, left, width, "Sound", PLACETEXT_LEFT);
	gad[G_SOUND] = last = CreateGadget(CYCLE_KIND, last, &ng,
		GTCY_Labels, (ULONG)sound_labels, GTCY_Active, sound, TAG_END);
	y += row;
	PLACE(G_AHI, left, 22 * fw, "Choose audio mode...", PLACETEXT_IN);
	gad[G_AHI] = last = CreateGadget(BUTTON_KIND, last, &ng,
		GA_Disabled, !(ahi_present && sound == SOUND_AHI), TAG_END);
	PLACE(G_AHITEXT, left + 23 * fw, width - 23 * fw, NULL, 0);
	gad[G_AHITEXT] = last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)"", TAG_END);
	y += row;
	PLACE(G_ETHER, left, width, "Network card", PLACETEXT_LEFT);
	gad[G_ETHER] = last = CreateGadget(CYCLE_KIND, last, &ng,
		GTCY_Labels, (ULONG)pick_labels(&pg_ether, ether_labels, ether_count(), ether),
		GTCY_Active, pick_active(ether_count(), ether), TAG_END);
	y += row;
	PLACE(G_ETHER + 100, left, width, NULL, 0);
	last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)"Choose the network card the Mac should use", TAG_END);
	y += row;
	y += 8;
	PLACE(G_AGENT, left, 26, "Mac helper", PLACETEXT_LEFT);
	gad[G_AGENT] = last = CreateGadget(CHECKBOX_KIND, last, &ng, GTCB_Checked, s->agent != 0, TAG_END);
	PLACE(G_REMOTE, left + 26 + 2 * fw, 26, "Remote control (needs agent)", PLACETEXT_RIGHT);
	gad[G_REMOTE] = last = CreateGadget(CHECKBOX_KIND, last, &ng, GTCB_Checked, s->remote != 0, TAG_END);
	y += row;
	PLACE(G_AGENT + 100, left, width, NULL, 0);
	last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)"Lets Amitosh Control in the Mac talk to the Amiga. Mac programs run without it.", TAG_END);
	y += row;
	PLACE(G_CLIP, left, 26, "Clipboard", PLACETEXT_LEFT);
	gad[G_CLIP] = last = CreateGadget(CHECKBOX_KIND, last, &ng, GTCB_Checked, s->clipboard != 0, TAG_END);
	PLACE(G_DROP, left + 26 + 2 * fw, 26, "Drop files on the Mac window", PLACETEXT_RIGHT);
	gad[G_DROP] = last = CreateGadget(CHECKBOX_KIND, last, &ng, GTCB_Checked, s->appdrop != 0, TAG_END);
	y += row;
	PLACE(G_WHEEL, left, 26, "Mouse wheel", PLACETEXT_LEFT);
	gad[G_WHEEL] = last = CreateGadget(CHECKBOX_KIND, last, &ng, GTCB_Checked, s->wheel != 0, TAG_END);
	/* on the same row: a 256 line screen has no room to spare */
	PLACE(G_SCALE, left + 26 + 2 * fw, 26, "Small Mac twice as large", PLACETEXT_RIGHT);
	gad[G_SCALE] = last = CreateGadget(CHECKBOX_KIND, last, &ng, GTCB_Checked, s->scale2x != 0, TAG_END);
	y += row;
	y += 8;
	PLACE(G_ASSIST, left, (width - fw) / 2, "_First-boot assistant...", PLACETEXT_IN);
	gad[G_ASSIST] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	PLACE(G_REPORT, left + (width - fw) / 2 + fw, width - (width - fw) / 2 - fw, "Send re_port...", PLACETEXT_IN);
	gad[G_REPORT] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	y += row + 4;
	if (paged) {
		/* back to the window's own list, under the tallest page */
		if (y > ymax)
			ymax = y;
		y = ymax;
		last = clast;
	} else if (last && y + row + 6 > scr->Height - 2) {
		/* one tall window does not fit this screen: build it again, in pages */
		FreeGadgets(glist);
		glist = NULL;
		paged = 1;
		goto rebuild;
	}
	x = scr->WBorLeft + 8;
	bw = (left + width - x - 2 * fw) / 3;
	{
		int w = bw;
		PLACE(G_START, x, w, "_Start Mac", PLACETEXT_IN);
		gad[G_START] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
		PLACE(G_SAVE, x + w + fw, w, "Sa_ve", PLACETEXT_IN);
		gad[G_SAVE] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
		PLACE(G_QUIT, x + 2 * (w + fw), w, "_Quit", PLACETEXT_IN);
		gad[G_QUIT] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
		y += row;
	}

	if (last)
		win = OpenWindowTags(NULL,
			WA_Title, (ULONG)"Amitosh",
			WA_PubScreen, (ULONG)scr,
			WA_Left, (scr->Width - (left + width + 12)) / 2,
			WA_Top, y + 6 < scr->Height ? (scr->Height - y - 6) / 3 : 0,
			WA_Width, left + width + 8 + scr->WBorRight,
			WA_Height, y + 6,
			WA_Gadgets, (ULONG)glist,
			WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
			WA_Activate, TRUE, WA_NewLookMenus, TRUE, WA_AutoAdjust, TRUE,
			WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_MENUPICK | IDCMP_VANILLAKEY |
				BUTTONIDCMP | LISTVIEWIDCMP | STRINGIDCMP | CYCLEIDCMP | CHECKBOXIDCMP,
			TAG_END);
	if (!win) {
		result = GUI_UNAVAILABLE;
		goto done;
	}
	if (paged && pglist[curpage]) {
		AddGList(win, pglist[curpage], ~0, -1, NULL);
		RefreshGList(pglist[curpage], win, NULL, -1);
	}
	GT_RefreshWindow(win, NULL);
	ahi_show(s, sound);
	if ((menu = CreateMenusA(menus, NULL)) && LayoutMenus(menu, vi, GTMN_NewLookMenus, TRUE, TAG_END))
		SetMenuStrip(win, menu);

	while (result < 0) {
		struct IntuiMessage *msg;
		ULONG sig = Wait((1UL << win->UserPort->mp_SigBit) | SIGBREAKF_CTRL_C);
		if (sig & SIGBREAKF_CTRL_C)
			result = GUI_QUIT;
		while (result < 0 && (msg = GT_GetIMsg(win->UserPort))) {
			ULONG cl = msg->Class;
			UWORD code = msg->Code;
			struct Gadget *g = (struct Gadget *)msg->IAddress;
			int action = -1;
			GT_ReplyIMsg(msg);

			if (cl == IDCMP_CLOSEWINDOW)
				action = G_QUIT;
			else if (cl == IDCMP_REFRESHWINDOW) {
				GT_BeginRefresh(win);
				GT_EndRefresh(win, TRUE);
			} else if (cl == IDCMP_VANILLAKEY) {
				switch (code | 0x20) {
					case 's': action = G_START; break;
					case 'v': action = G_SAVE; break;
					case 'q': action = G_QUIT; break;
					case 'f': action = G_ASSIST; break;
					case 'p': action = G_REPORT; break;
					case 'n': action = G_NEW; break;
					case 'a': action = G_ADD; break;
					case 'r': action = G_REMOVE; break;
					case 'u': action = G_UP; break;
					case 'w': action = G_CFGNEW; break;
					case 'i': action = G_CFGDUP; break;
					case 't': action = G_CFGDEL; break;
					case 'g': action = G_ALLDRIVES; break;
					case 'e': action = G_USESHARED; break;
				}
			} else if (cl == IDCMP_GADGETUP) {
				action = g->GadgetID;
				if (action == G_PAGE) {
					show_page(code, page_y);
					action = -1;
				} else if (action == G_MEMORY)
					memory = code;
				else if (action == G_ETHER) {
					if (pick_is_list(ether_count())) {
						int k = ask_choice(win, "Network card", ether_labels, ether_count(), ether);
						if (k >= 0)
							ether = k;
						ether_gadget(ether);
					} else
						ether = code;
				}
				else if (action == G_DISPLAY) {
					display_set_kind(&disp, code, display_default_mode());
					disp_show();
				} else if (action == G_DSIZE)
					disp.size = code;
				else if (action == G_DCOL) {
					disp.colours = code;
					disp_show();
				}
				else if (action == G_SIZE)
					size = code;
				else if (action == G_DISKS)
					sel = code;
				else if (action == G_SOUND) {
					sound = code;
					ahi_show(s, sound);
				}
				else if (action == G_AGENT)
					s->agent = (g->Flags & GFLG_SELECTED) != 0;
				else if (action == G_MODESW)
					s->modeswitch = (g->Flags & GFLG_SELECTED) != 0;
				else if (action == G_IDLE)
					s->idlewait = (g->Flags & GFLG_SELECTED) != 0;
				else if (action == G_REMOTE)
					s->remote = (g->Flags & GFLG_SELECTED) != 0;
				else if (action == G_CLIP)
					s->clipboard = (g->Flags & GFLG_SELECTED) != 0;
				else if (action == G_DROP)
					s->appdrop = (g->Flags & GFLG_SELECTED) != 0;
				else if (action == G_WHEEL)
					s->wheel = (g->Flags & GFLG_SELECTED) != 0;
				else if (action == G_SCALE)
					s->scale2x = (g->Flags & GFLG_SELECTED) != 0;
				else if (action == G_CFG) {
					if (pick_is_list(cfgs.count)) {
						int k = ask_choice(win, "Configuration", cfgs.labels, cfgs.count, cfg_current(s));
						if (k < 0) {
							cfg_rebuild(s);		/* cancelled: the gadget shows the current one */
							action = -1;
						} else
							cfg_index = k;
					} else
						cfg_index = code;
				}
			} else if (cl == IDCMP_MENUPICK) {
				while (code != MENUNULL) {
					struct MenuItem *mi = ItemAddress(menu, code);
					switch ((int)GTMENUITEM_USERDATA(mi)) {
						case M_ABOUT:
							say("Amitosh 0.2.4\nMacintosh 68k for AmigaOS 3.x\n\n"
								"Based on Basilisk II and ShapeShifter\n"
								"by Christian Bauer and others.\nGNU General Public License.");
							break;
						case M_QUIT: action = G_QUIT; break;
						case M_SAVE: action = G_SAVE; break;
						case M_REPORT: action = G_REPORT; break;
					}
					code = mi->NextSelect;
				}
			}

			if (action < 0)
				continue;
			if (cl == IDCMP_VANILLAKEY && action != G_START && action != G_SAVE && action != G_QUIT && action != G_REPORT &&
			    !visible(gad[action]))
				continue;		/* the shortcut of a gadget on another page */
			if (action == G_DISKS)
				continue;
			if (action == G_ALLDRIVES) {
				GTSET(gad[G_SHARED], GTST_String, (ULONG)"*", TAG_END);
				continue;
			}
			if (action == G_USESHARED) {
				if (shared_default(shared_path, sizeof(shared_path)))
					GTSET(gad[G_SHARED], GTST_String, (ULONG)shared_path, TAG_END);
				continue;
			}
			if (action >= G_PICK && action < G_PICK + 3) {
				pick_path(G_ROM + action - G_PICK, action - G_PICK == 2);
				if (action == G_PICK)
					show_verdict(text_of(G_ROM));
				continue;
			}
			collect(s, memory, sound, ether);
			switch (action) {
				case G_DPICK: {
					unsigned long mode = disp.mode_id;
					if (display_pick_mode(win, &mode))
						disp.mode_id = mode;
					else if (!display_rtg_available())
						say("No graphics card driver (CyberGraphX or Picasso96) was found, "
							"so Mac OS cannot have its own screen. Use a window on Workbench.");
					disp_show();
					break;
				}
				case G_AHI: {
					unsigned long mode = s->ahi_id;
					if (ahi_pick(win, &mode))
						s->ahi_id = mode;
					ahi_show(s, sound);
					break;
				}
				case G_ROM:
					show_verdict(s->rom);
					break;
				case G_ADD: {
					char path[PATHLEN];
					if (s->disk_count >= MAX_DISKS)
						say("The list is full");
					else if (ask_file(win, s->disk_count ? s->disks[s->disk_count - 1] : "",
							0, 0, path, sizeof(path)) && disk_add(s, path)) {
						sel = s->disk_count - 1;
						refill(s, sel);
					}
					break;
				}
				case G_NEW: {
					int added;
					const char *msg = disk_new(win, s, disk_sizes[size], &added);
					if (added) {
						sel = s->disk_count - 1;
						refill(s, sel);
					}
					if (msg)
						say(msg);
					break;
				}
				case G_REMOVE:
					if (sel >= 0 && sel < s->disk_count) {
						disk_remove(s, sel);
						if (sel >= s->disk_count)
							sel = s->disk_count - 1;
						refill(s, sel);
					}
					break;
				case G_UP:
					if (sel > 0 && sel < s->disk_count) {
						sel = disk_move_up(s, sel);
						refill(s, sel);
					}
					break;
				case G_START: {
					static struct problem list[MAX_PROBLEMS];
					static char text[2048];	/* up to MAX_PROBLEMS texts of PROBLEM_LEN */
					int n = precheck(s, list, MAX_PROBLEMS);
					if (precheck_hard_count(list, n)) {
						precheck_text(list, n, 1, text, sizeof(text));
						say(text);
					} else if (n) {
						precheck_text(list, n, 0, text, sizeof(text));
						if (ask_confirm(win, text, "Start anyway"))
							result = GUI_START;
						precheck_confirmed(list, n);	/* the notes shown once were seen */
					} else
						result = GUI_START;
					break;
				}
				case G_CFG: {
					int changed = 0;
					const char *msg = cfg_index < cfgs.count ?
						config_ui_switch(s, cfgs.names[cfg_index], &changed) : NULL;
					if (changed)
						reload(s, &memory, &ether, &sound, &sel);
					if (changed || msg)
						cfg_rebuild(s);
					if (msg)
						say(msg);
					break;
				}
				case G_CFGNEW:
				case G_CFGDUP:
				case G_CFGDEL: {
					int changed = 0;
					const char *msg = action == G_CFGDEL ? config_ui_delete(win, s, &changed) :
						config_ui_new(win, s, action == G_CFGDUP, &changed);
					if (changed) {
						reload(s, &memory, &ether, &sound, &sel);
						cfg_rebuild(s);
					}
					if (msg)
						say(msg);
					break;
				}
				case G_SAVE:
					save(s);
					break;
				case G_REPORT: {
					static char msg[1200];
					SetWindowPointer(win, WA_BusyPointer, TRUE, TAG_END);
					report_make("the settings window (GadTools)", msg, sizeof(msg));
					SetWindowPointer(win, TAG_END);
					say(msg);
					break;
				}
				case G_ASSIST:
					result = GUI_ASSISTANT;		/* the caller runs it, then opens this window again */
					break;
				case G_QUIT:
					result = GUI_QUIT;
					break;
			}
		}
	}

	if (menu)
		ClearMenuStrip(win);
	CloseWindow(win);
	win = NULL;
done:
	if (menu)
		FreeMenus(menu);
	FreeGadgets(glist);
	for (i = 0; i < PAGE_COUNT; i++)
		FreeGadgets(pglist[i]);
	FreeVisualInfo(vi);
	UnlockPubScreen(NULL, scr);
	return result;
}
