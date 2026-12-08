/*
 *  gui_assistant_gadtools.c - the first-boot assistant, GadTools version
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  One window; each page builds its own gadget list, with Back / Next / Cancel
 *  in the bottom row (Back / Cancel / Save and finish / Start on the last page).
 *  Laid out from the screen font. The same pages as gui_assistant_mui.c; all
 *  decisions are in assistant.c.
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
#include <proto/dos.h>
#include <clib/alib_protos.h>
#include <stdio.h>
#include <string.h>

#include "assistant.h"
#include "textwrap.h"
#include "picklist.h"

enum {
	A_BACK = 1, A_NEXT, A_CANCEL, A_FINISH, A_START, A_PREPARE,
	A_ROMLIST, A_ROMBROWSE, A_VERDICT,
	A_MODE, A_EXIST_S, A_EXIST_P, A_NEW_S, A_NEW_P, A_SIZE, A_INST_S, A_INST_P,
	A_DISPLAY, A_DSIZE, A_DCOL, A_DPICK, A_DTEXT, A_HINT, A_MEMORY, A_MEMHINT, A_SOUND, A_ETHER, A_ETHHINT, A_NAME, A_COUNT
};

#define TEXT_LINES 20
#define LINE_LEN 100
#define MAX_TEXT_ROWS 15

static struct assistant as;
static struct Screen *scr;
static struct Window *win;
static APTR vi;
static struct Gadget *gad[A_COUNT];
static struct Gadget *glist, *last;
static struct NewGadget ng;
static int fw, fh, margin, labw, fieldw, pickw, y, page, textn, max_rows = MAX_TEXT_ROWS;

static char text_buf[TEXT_LINES][LINE_LEN];
static char body[2048];
static char verdict[120], hint_display[100], hint_ether[100], dmode[160], memhint[100];
static char title[80];
static struct List rom_list;
static struct Node rom_node[MAX_ROMS];

static void say(const char *message)
{
	struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"Amitosh", (UBYTE *)"%s", (UBYTE *)"OK" };
	APTR args[1];
	char w[1200];
	text_wrap(message, w, sizeof(w), 64);
	args[0] = (APTR)w;
	EasyRequestArgs(win, &es, NULL, args);
}

static const char *string_of(int g)
{
	return (const char *)((struct StringInfo *)gad[g]->SpecialInfo)->Buffer;
}

/* Take over what is in the string fields of the page on show */
static void collect(void)
{
	if (gad[A_EXIST_S]) {
		strncpy(as.disk_existing, string_of(A_EXIST_S), PATHLEN - 1);
		strncpy(as.disk_new, string_of(A_NEW_S), PATHLEN - 1);
		strncpy(as.installer, string_of(A_INST_S), PATHLEN - 1);
	}
	if (gad[A_NAME]) {
		strncpy(as.config, string_of(A_NAME), CONFIG_NAME - 1);
		as.config[CONFIG_NAME - 1] = 0;
	}
}

static void set_text(int g, const char *s)
{
	if (gad[g])
		GT_SetGadgetAttrs(gad[g], win, NULL, GTTX_Text, (ULONG)s, TAG_END);
}

/* ---- building a page ---- */

#define PLACE(id, x, w, h, label, flags) \
	(ng.ng_LeftEdge = win->BorderLeft + (x), ng.ng_TopEdge = win->BorderTop + y, ng.ng_Width = (w), \
	 ng.ng_Height = (h), ng.ng_GadgetText = (UBYTE *)(label), ng.ng_GadgetID = (id), ng.ng_Flags = (flags))

static int row(void)
{
	return fh + 6;
}

/* Plain lines of text, one gadget each */
static void text_lines(const char *text)
{
	const char *p = text;
	while (*p && textn < TEXT_LINES) {
		int n = 0;
		while (p[n] && p[n] != '\n')
			n++;
		if (n >= LINE_LEN)
			n = LINE_LEN - 1;
		memcpy(text_buf[textn], p, n);
		text_buf[textn][n] = 0;
		PLACE(0, margin, labw + fieldw, fh + 2, NULL, 0);
		last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)text_buf[textn], TAG_END);
		textn++;
		y += fh + 2;
		p += n;
		if (*p == '\n')
			p++;
	}
	y += 4;
}

static void text_box(int id, const char *s)
{
	PLACE(id, margin + labw, fieldw, fh + 4, NULL, 0);
	gad[id] = last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)s, GTTX_Border, TRUE, TAG_END);
	y += row();
}

static void path_row(int sid, int pid, const char *label, const char *value, int disabled)
{
	PLACE(sid, margin + labw, fieldw - pickw - 4, fh + 4, label, PLACETEXT_LEFT);
	gad[sid] = last = CreateGadget(STRING_KIND, last, &ng,
		GTST_String, (ULONG)value, GTST_MaxChars, PATHLEN - 1, GA_Disabled, disabled, TAG_END);
	PLACE(pid, margin + labw + fieldw - pickw, pickw, fh + 4, "...", PLACETEXT_IN);
	gad[pid] = last = CreateGadget(BUTTON_KIND, last, &ng, GA_Disabled, disabled, TAG_END);
	y += row();
}

static void cycle_row(int id, const char *label, const char **labels, int active)
{
	PLACE(id, margin + labw, fieldw, fh + 4, label, PLACETEXT_LEFT);
	gad[id] = last = CreateGadget(CYCLE_KIND, last, &ng,
		GTCY_Labels, (ULONG)labels, GTCY_Active, active, TAG_END);
	y += row();
}

/* The network card: a cycle gadget up to PICK_CYCLE_MAX entries; with more (picklist.h) a one-entry cycle
   that shows the current choice and opens the list requester when clicked */
static const char *ether_one[2];
static char ether_text[100];

static const char **ether_gadget_labels(void)
{
	if (!pick_is_list(ether_count()))
		return ether_labels;
	pick_button_text(ether_text, sizeof(ether_text), ether_labels[pick_clamp(as.ether, ether_count())],
		ether_count(), (int)(fieldw / (fw ? fw : 8)) - 4);
	ether_one[0] = ether_text;
	ether_one[1] = NULL;
	return ether_one;
}

static void rom_refill(void)
{
	int i;
	if (gad[A_ROMLIST])
		GT_SetGadgetAttrs(gad[A_ROMLIST], win, NULL, GTLV_Labels, (ULONG)~0, TAG_END);
	NewList(&rom_list);
	for (i = 0; i < as.rom_count; i++) {
		rom_node[i].ln_Name = as.rom_line[i];
		AddTail(&rom_list, &rom_node[i]);
	}
	if (gad[A_ROMLIST])
		GT_SetGadgetAttrs(gad[A_ROMLIST], win, NULL, GTLV_Labels, (ULONG)&rom_list,
			GTLV_Selected, (ULONG)(as.rom_sel >= 0 ? as.rom_sel : ~0), TAG_END);
}

static void update_disk_mode(void)
{
	int e = as.disk_mode != DISK_EXISTING, n = as.disk_mode != DISK_NEW;
	if (!gad[A_EXIST_S])
		return;
	GT_SetGadgetAttrs(gad[A_EXIST_S], win, NULL, GA_Disabled, e, TAG_END);
	GT_SetGadgetAttrs(gad[A_EXIST_P], win, NULL, GA_Disabled, e, TAG_END);
	GT_SetGadgetAttrs(gad[A_NEW_S], win, NULL, GA_Disabled, n, TAG_END);
	GT_SetGadgetAttrs(gad[A_NEW_P], win, NULL, GA_Disabled, n, TAG_END);
	GT_SetGadgetAttrs(gad[A_SIZE], win, NULL, GA_Disabled, n, TAG_END);
}

static void build_page(void)
{
	int bw, x0, w, nav_y, n;

	memset(gad, 0, sizeof(gad));
	textn = 0;
	y = 4;
	last = CreateContext(&glist);
	memset(&ng, 0, sizeof(ng));
	ng.ng_TextAttr = scr->Font;
	ng.ng_VisualInfo = vi;

	sprintf(title, "Step %ld of %ld: %s", (long)(page + 1), (long)AS_PAGES, assistant_title(page));
	text_lines(title);

	switch (page) {
		case AS_WELCOME:
			assistant_text(&as, page, body, sizeof(body));
			text_lines(body);
			if (!as.low_memory) {
				y += 2;
				PLACE(A_PREPARE, margin + labw, fieldw, fh + 4, "What is _Prepare Amitosh?", PLACETEXT_IN);
				gad[A_PREPARE] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
				y += row();
			}
			break;
		case AS_ROM:
			assistant_text(&as, page, body, sizeof(body));
			text_lines(body);
			rom_refill();
			PLACE(A_ROMLIST, margin, labw + fieldw, 5 * fh + 4, NULL, 0);
			gad[A_ROMLIST] = last = CreateGadget(LISTVIEW_KIND, last, &ng,
				GTLV_Labels, (ULONG)&rom_list, GTLV_ShowSelected, (ULONG)NULL,
				GTLV_Selected, (ULONG)(as.rom_sel >= 0 ? as.rom_sel : ~0),
				GTLV_ScrollWidth, 16 + fw, TAG_END);
			y += 5 * fh + 4 + 4;
			assistant_rom_verdict(&as, verdict, sizeof(verdict));
			text_box(A_VERDICT, verdict);
			PLACE(A_ROMBROWSE, margin + labw, fieldw, fh + 4, "Bro_wse for another ROM...", PLACETEXT_IN);
			gad[A_ROMBROWSE] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
			y += row();
			break;
		case AS_DISK:
			assistant_text(&as, page, body, sizeof(body));
			text_lines(body);
			PLACE(A_MODE, margin + labw, fieldw, fh + 4, "Mac OS", PLACETEXT_LEFT);
			gad[A_MODE] = last = CreateGadget(CYCLE_KIND, last, &ng,
				GTCY_Labels, (ULONG)disk_mode_labels, GTCY_Active, as.disk_mode, TAG_END);
			y += row();
			path_row(A_EXIST_S, A_EXIST_P, "Disk image", as.disk_existing, as.disk_mode != DISK_EXISTING);
			path_row(A_NEW_S, A_NEW_P, "New disk file", as.disk_new, as.disk_mode != DISK_NEW);
			PLACE(A_SIZE, margin + labw, fieldw, fh + 4, "New disk size", PLACETEXT_LEFT);
			gad[A_SIZE] = last = CreateGadget(CYCLE_KIND, last, &ng,
				GTCY_Labels, (ULONG)disk_size_labels, GTCY_Active, as.new_size,
				GA_Disabled, as.disk_mode != DISK_NEW, TAG_END);
			y += row() + 4;
			path_row(A_INST_S, A_INST_P, "Installer (optional)", as.installer, 0);
			break;
		case AS_DISPLAY:
			assistant_text(&as, page, body, sizeof(body));
			text_lines(body);
			cycle_row(A_DISPLAY, "Display", display_kind_labels, as.display.kind);
			PLACE(A_DSIZE, margin + labw, fieldw, fh + 4, "Window size", PLACETEXT_LEFT);
			gad[A_DSIZE] = last = CreateGadget(CYCLE_KIND, last, &ng,
				GTCY_Labels, (ULONG)display_size_labels, GTCY_Active, as.display.size,
				GA_Disabled, as.display.kind != DISP_WINDOW, TAG_END);
			y += row();
			PLACE(A_DCOL, margin + labw, fieldw, fh + 4, "Colours", PLACETEXT_LEFT);
			gad[A_DCOL] = last = CreateGadget(CYCLE_KIND, last, &ng,
				GTCY_Labels, (ULONG)display_colour_labels, GTCY_Active, as.display.colours,
				GA_Disabled, as.display.kind == DISP_OTHER, TAG_END);
			y += row();
			PLACE(A_DPICK, margin + labw, 22 * fw, fh + 4, "Choose screen _mode...", PLACETEXT_IN);
			gad[A_DPICK] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_',
				GA_Disabled, as.display.kind != DISP_SCREEN, TAG_END);
			display_info(&as.display, dmode, sizeof(dmode));
			PLACE(A_DTEXT, margin + labw + 23 * fw, fieldw - 23 * fw, fh + 4, NULL, 0);
			gad[A_DTEXT] = last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)dmode, GTTX_Border, TRUE, TAG_END);
			y += row();
			strcpy(hint_display, display_hint(&as.display));
			text_box(A_HINT, hint_display);
			break;
		case AS_SYSTEM:
			assistant_text(&as, page, body, sizeof(body));
			text_lines(body);
			cycle_row(A_MEMORY, "Memory", memory_labels, as.memory);
			assistant_memory_hint(&as, memhint, sizeof(memhint));
			PLACE(A_MEMHINT, margin + labw, fieldw, fh + 2, NULL, 0);
			gad[A_MEMHINT] = last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)memhint, TAG_END);
			y += row() + 4;
			PLACE(A_SOUND, margin + labw, 26, fh + 4, "Play Mac sound", PLACETEXT_LEFT);
			gad[A_SOUND] = last = CreateGadget(CHECKBOX_KIND, last, &ng, GTCB_Checked, as.sound, TAG_END);
			y += row() + 4;
			cycle_row(A_ETHER, "Network", ether_gadget_labels(), pick_is_list(ether_count()) ? 0 : as.ether);
			strcpy(hint_ether, ether_hint(as.ether));
			text_box(A_ETHHINT, hint_ether);
			break;
		case AS_SUMMARY:
			assistant_text(&as, page, body, sizeof(body));
			text_lines(body);
			if (as.ask_name) {
				PLACE(A_NAME, margin + labw, fieldw, fh + 4, "Name this setup", PLACETEXT_LEFT);
				gad[A_NAME] = last = CreateGadget(STRING_KIND, last, &ng,
					GTST_String, (ULONG)as.config, GTST_MaxChars, CONFIG_MAX_NAME, TAG_END);
				y += row();
			}
			break;
	}

	/* the bottom row */
	nav_y = max_rows * (fh + 2) + 5 * row();
	y = nav_y;
	x0 = margin;
	w = labw + fieldw;
	n = page == AS_SUMMARY ? 4 : 3;
	bw = (w - (n - 1) * fw) / n;
	PLACE(A_BACK, x0, bw, fh + 4, "_Back", PLACETEXT_IN);
	gad[A_BACK] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', GA_Disabled, page == 0, TAG_END);
	PLACE(A_CANCEL, x0 + (bw + fw), bw, fh + 4, "_Cancel", PLACETEXT_IN);
	gad[A_CANCEL] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	if (page == AS_SUMMARY) {
		PLACE(A_FINISH, x0 + 2 * (bw + fw), bw, fh + 4, "Save and _finish", PLACETEXT_IN);
		gad[A_FINISH] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
		PLACE(A_START, x0 + 3 * (bw + fw), w - 3 * (bw + fw), fh + 4, "_Start Amitosh now", PLACETEXT_IN);
		gad[A_START] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	} else {
		PLACE(A_NEXT, x0 + 2 * (bw + fw), w - 2 * (bw + fw), fh + 4, "_Next", PLACETEXT_IN);
		gad[A_NEXT] = last = CreateGadget(BUTTON_KIND, last, &ng, GT_Underscore, '_', TAG_END);
	}
}

static void show_page(void)
{
	if (glist) {
		RemoveGList(win, glist, -1);
		FreeGadgets(glist);
		glist = NULL;
	}
	SetAPen(win->RPort, 0);
	RectFill(win->RPort, win->BorderLeft, win->BorderTop,
		win->Width - win->BorderRight - 1, win->Height - win->BorderBottom - 1);
	build_page();
	if (!last)
		return;
	AddGList(win, glist, ~0, -1, NULL);
	RefreshGList(glist, win, NULL, -1);
	GT_RefreshWindow(win, NULL);
}

static void pick_into(int string_id, int save)
{
	char path[PATHLEN];
	if (ask_file(win, string_of(string_id), save, 0, path, sizeof(path))) {
		GT_SetGadgetAttrs(gad[string_id], win, NULL, GTST_String, (ULONG)path, TAG_END);
		collect();
	}
}

int assistant_gadtools(struct settings *s, save_func save)
{
	struct DrawInfo *dri;
	int inner_w, inner_h, result = -1;

	if (!(scr = LockPubScreen(NULL)))
		return AS_UNAVAILABLE;
	if (!(vi = GetVisualInfoA(scr, NULL))) {
		UnlockPubScreen(NULL, scr);
		return AS_UNAVAILABLE;
	}
	dri = GetScreenDrawInfo(scr);
	fw = dri ? dri->dri_Font->tf_XSize : 8;
	fh = dri ? dri->dri_Font->tf_YSize : 8;
	if (dri)
		FreeScreenDrawInfo(scr, dri);

	memset(gad, 0, sizeof(gad));
	assistant_init(&as, s);
	page = AS_WELCOME;
	glist = NULL;
	margin = fw;
	labw = 20 * fw;
	fieldw = 58 * fw;
	pickw = 4 * fw;
	{	/* the window must fit the screen's width too (640 pixels: 8 x 8 font borders leave 618) */
		int avail = scr->Width - scr->WBorLeft - scr->WBorRight - 2;
		if (2 * margin + labw + fieldw > avail)
			fieldw = avail - 2 * margin - labw;
		if (fieldw < 30 * fw)
			fieldw = 30 * fw;
	}
	inner_w = 2 * margin + labw + fieldw;
	/* a short screen (640 x 256 PAL) must still hold the whole window, the buttons included */
	max_rows = MAX_TEXT_ROWS;
	{
		int avail = scr->Height - (scr->WBorTop + scr->Font->ta_YSize + 1) - scr->WBorBottom - 2;
		int rows = (avail - 5 * row() - fh - 4 - 8) / (fh + 2);
		if (rows < max_rows)
			max_rows = rows < 8 ? 8 : rows;
	}
	inner_h = max_rows * (fh + 2) + 5 * row() + fh + 4 + 8;

	win = OpenWindowTags(NULL,
		WA_Title, (ULONG)"Amitosh - first-boot assistant",
		WA_PubScreen, (ULONG)scr,
		WA_InnerWidth, inner_w,
		WA_InnerHeight, inner_h,
		WA_Left, 20, WA_Top, 0, WA_AutoAdjust, TRUE,
		WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
		WA_Activate, TRUE, WA_SimpleRefresh, TRUE,
		WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY |
			BUTTONIDCMP | LISTVIEWIDCMP | STRINGIDCMP | CYCLEIDCMP | CHECKBOXIDCMP | MXIDCMP,
		TAG_END);
	if (!win) {
		FreeVisualInfo(vi);
		UnlockPubScreen(NULL, scr);
		return AS_UNAVAILABLE;
	}
	/* centre it now that its size is known */
	MoveWindow(win, (scr->Width - win->Width) / 2 - win->LeftEdge,
		(scr->Height > win->Height ? (scr->Height - win->Height) / 3 : 0) - win->TopEdge);
	show_page();

	while (result < 0) {
		struct IntuiMessage *msg;
		ULONG sig = Wait((1UL << win->UserPort->mp_SigBit) | SIGBREAKF_CTRL_C);
		if (sig & SIGBREAKF_CTRL_C)
			result = AS_CANCEL;
		while (result < 0 && (msg = GT_GetIMsg(win->UserPort))) {
			ULONG cl = msg->Class;
			UWORD code = msg->Code;
			struct Gadget *g = (struct Gadget *)msg->IAddress;
			int action = 0, go = page;
			GT_ReplyIMsg(msg);

			if (cl == IDCMP_CLOSEWINDOW)
				action = A_CANCEL;
			else if (cl == IDCMP_REFRESHWINDOW) {
				GT_BeginRefresh(win);
				GT_EndRefresh(win, TRUE);
			} else if (cl == IDCMP_VANILLAKEY) {
				if (code == 27)
					action = A_CANCEL;
				else
					switch (code | 0x20) {
						case 'b': action = page > 0 ? A_BACK : 0; break;
						case 'n': action = page < AS_SUMMARY ? A_NEXT : 0; break;
						case 'c': action = A_CANCEL; break;
						case 'f': action = page == AS_SUMMARY ? A_FINISH : 0; break;
						case 's': action = page == AS_SUMMARY ? A_START : 0; break;
						case 'p': action = gad[A_PREPARE] ? A_PREPARE : 0; break;
						case 'w': action = gad[A_ROMBROWSE] ? A_ROMBROWSE : 0; break;
						case 'm': action = gad[A_DPICK] ? A_DPICK : 0; break;
					}
			} else if (cl == IDCMP_GADGETUP || 0) {
				action = g->GadgetID;
			}
			if (!action)
				continue;
			collect();

			switch (action) {
				case A_CANCEL:
					result = AS_CANCEL;
					break;
				case A_PREPARE:
					say(assistant_prepare_help());
					break;
				case A_ROMLIST:
					assistant_rom_select(&as, code);
					assistant_rom_verdict(&as, verdict, sizeof(verdict));
					set_text(A_VERDICT, verdict);
					break;
				case A_ROMBROWSE: {
					char path[PATHLEN];
					if (ask_file(win, as.rom_sel >= 0 ? as.rom_path[as.rom_sel] : "PROGDIR:",
							0, 0, path, sizeof(path))) {
						assistant_rom_add(&as, path);
						rom_refill();
						assistant_rom_verdict(&as, verdict, sizeof(verdict));
						set_text(A_VERDICT, verdict);
					}
					break;
				}
				case A_MODE:
					as.disk_mode = code;
					update_disk_mode();
					break;
				case A_EXIST_P:
					pick_into(A_EXIST_S, 0);
					break;
				case A_NEW_P:
					pick_into(A_NEW_S, 1);
					break;
				case A_INST_P:
					pick_into(A_INST_S, 0);
					break;
				case A_SIZE:
					as.new_size = code;
					break;
				case A_DISPLAY:
					assistant_display_kind(&as, code);
					show_page();			/* the page is rebuilt: what is usable follows the kind */
					break;
				case A_DSIZE:
					as.display.size = code;
					break;
				case A_DCOL:
					as.display.colours = code;
					break;
				case A_DPICK: {
					unsigned long mode = as.display.mode_id;
					if (display_pick_mode(win, &mode))
						as.display.mode_id = mode;
					display_info(&as.display, dmode, sizeof(dmode));
					set_text(A_DTEXT, dmode);
					break;
				}
				case A_MEMORY:
					as.memory = code;
					break;
				case A_SOUND:
					as.sound = (g->Flags & GFLG_SELECTED) != 0;
					break;
				case A_ETHER:
					if (pick_is_list(ether_count())) {
						int k = ask_choice(win, "Network card", ether_labels, ether_count(), as.ether);
						if (k >= 0)
							as.ether = k;
						GT_SetGadgetAttrs(gad[A_ETHER], win, NULL,
							GTCY_Labels, (ULONG)ether_gadget_labels(), GTCY_Active, 0, TAG_END);
					} else
						as.ether = code;
					strcpy(hint_ether, ether_hint(as.ether));
					set_text(A_ETHHINT, hint_ether);
					break;
				case A_BACK:
					if (page > 0)
						go = page - 1;
					break;
				case A_NEXT: {
					const char *why = assistant_check(&as, page);
					if (why)
						say(why);
					else if (page < AS_SUMMARY)
						go = page + 1;
					break;
				}
				case A_FINISH:
				case A_START: {
					const char *why = assistant_finish(&as, s, save, action == A_START);
					if (why)
						say(why);
					else
						result = action == A_START ? AS_STARTED : AS_FINISHED;
					break;
				}
			}
			if (go != page && result < 0) {
				page = go;
				show_page();
			}
		}
	}

	if (glist) {
		RemoveGList(win, glist, -1);
		FreeGadgets(glist);
		glist = NULL;
	}
	CloseWindow(win);
	win = NULL;
	FreeVisualInfo(vi);
	UnlockPubScreen(NULL, scr);
	return result;
}
