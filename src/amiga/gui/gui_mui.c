/*
 *  gui_mui.c - the MUI preference window
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Layout: a title header, a register (Macintosh, Disks, Network & Sound,
 *  About), a live status line and a button row. Follows the MUI Style Guide:
 *  font-sensitive layout, every gadget in the cycle chain with a help bubble,
 *  keyboard shortcuts, a window ID so size and position are remembered, a
 *  Project menu with About, About MUI and Quit, and MUI's own settings in the
 *  Settings menu. Same settings as gui_gadtools.c (parity rule).
 */
#include <exec/types.h>
#include <libraries/asl.h>
#include <libraries/gadtools.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include <string.h>

#include "settings.h"
#include "../report.h"
#include "textwrap.h"
#include "precheck.h"
#include "picklist.h"

struct Library *MUIMasterBase;

#ifndef MAKE_ID
#define MAKE_ID(a,b,c,d) ((ULONG)(a)<<24 | (ULONG)(b)<<16 | (ULONG)(c)<<8 | (ULONG)(d))
#endif

static const char version[] __attribute__((used)) = "$VER: Amitosh 0.2.4 (16.12.2026)";

enum { ID_START = 1, ID_SAVE, ID_ABOUT, ID_ABOUTMUI, ID_MUIPREFS, ID_NEWDISK, ID_ROM, ID_ADD, ID_REMOVE, ID_UP, ID_SEL, ID_ASSIST,
	ID_CFGSEL, ID_CFGNEW, ID_CFGDUP, ID_CFGDEL, ID_USESHARED, ID_ALLDRIVES, ID_SOUND, ID_AHIPICK, ID_DKIND, ID_DCOL, ID_DPICK, ID_ETHERSEL, ID_REPORT };

static Object *app, *win;

/* Fields that a configuration switch has to reload */
static Object *k_modesw, *k_idle, *k_remote, *k_agent, *k_clip, *k_drop, *k_wheel, *k_scale, *s_rom, *s_floppy, *s_shared, *c_memory, *c_sound, *b_ahi, *t_ahi, *t_rom, *l_disks, *b_remove, *b_up, *b_cfgdel, *b_useshared, *b_alldrives;
static char verdict[120];
static char shared_path[PATHLEN];
static struct cfglist cfgs;
static char ahi_text[100];
static int ahi_present;
static struct display disp;		/* the Display setting; its cycles are read into it every round */
static char disp_text[160];
static Object *c_dcol, *b_dpick, *t_disp;

/* The AHI mode line and button follow the sound choice */
static void ahi_sync(const struct settings *s)
{
	if (!ahi_present)
		strcpy(ahi_text, AHI_MISSING_TEXT);
	else if (s->sound == SOUND_AHI)
		ahi_mode_label(s->ahi_id, ahi_text, sizeof(ahi_text));
	else
		ahi_text[0] = 0;
	SetAttrs(t_ahi, MUIA_Text_Contents, (ULONG)"", TAG_END);	/* MUI keeps the pointer: change it to make it redraw */
	SetAttrs(t_ahi, MUIA_Text_Contents, (ULONG)ahi_text, TAG_END);
	SetAttrs(b_ahi, MUIA_Disabled, !(ahi_present && s->sound == SOUND_AHI), TAG_END);
}

/* A file or drawer field with MUI's requester button */
static Object *path_field(Object **string, const char *value, const char *help, int drawers, int key)
{
	*string = MUI_NewObject(MUIC_String,
		StringFrame,
		MUIA_String_Contents, (ULONG)value,
		MUIA_String_MaxLen, PATHLEN,
		MUIA_CycleChain, 1,
		MUIA_ControlChar, key,
		MUIA_ShortHelp, (ULONG)help,
		TAG_END);
	return MUI_NewObject(MUIC_Popasl,
		MUIA_Popstring_String, (ULONG)*string,
		MUIA_Popstring_Button, (ULONG)PopButton(drawers ? MUII_PopDrawer : MUII_PopFile),
		MUIA_Popasl_Type, ASL_FileRequest,
		ASLFR_DrawersOnly, (ULONG)drawers,
		MUIA_ShortHelp, (ULONG)help,
		TAG_END);
}

static Object *cycle(const char **entries, int active, const char *help, int key)
{
	return MUI_NewObject(MUIC_Cycle,
		MUIA_Cycle_Entries, (ULONG)entries,
		MUIA_Cycle_Active, active,
		MUIA_CycleChain, 1,
		MUIA_ControlChar, key,
		MUIA_ShortHelp, (ULONG)help,
		TAG_END);
}

/* A cycle gadget that can get new entries: MUI fixes them when the cycle is made, so
   the cycle sits in a group of its own and is replaced. id != 0: report changes.
   With more than PICK_CYCLE_MAX entries (picklist.h) the cycle popup does not open on a small
   screen, so a button that shows the current choice is made instead, and pressing it opens
   the list requester (ask_choice): the same choice, the same index, the same pref value. */
struct swap {
	Object *grp, *cyc;
	int id, key;
	const char *help;
	const char *title;		/* of the list requester */
	const char **entries;
	int count, active, islist;	/* islist: cyc is the button, active is kept here */
	char text[100];
	int maxchars;
};
static struct swap sw_display = { NULL, NULL, ID_DKIND, 'd', "Where Mac OS appears: in a window on Workbench, or on a screen of its own on your graphics card", "Display" };
static struct swap sw_dsize = { NULL, NULL, 0, 'x', "The size of the window, in Mac pixels", "Window size" };
static struct swap sw_ether = { NULL, NULL, ID_ETHERSEL, 'e', "Choose the network card the Mac should use", "Network card" };
static struct swap sw_cfg = { NULL, NULL, ID_CFGSEL, 'c',
	"The saved configuration shown. Each one is its own set of settings; Save writes to this one", "Configuration" };

static Object *swap_object(struct swap *w)
{
	if (!w->islist)
		return cycle(w->entries, w->active, w->help, w->key);
	pick_button_text(w->text, sizeof(w->text), w->entries[pick_clamp(w->active, w->count)], w->count, 60);
	return MUI_NewObject(MUIC_Text,
		ButtonFrame,
		MUIA_Background, MUII_ButtonBack,
		MUIA_Font, MUIV_Font_Button,
		MUIA_Text_Contents, (ULONG)w->text,
		MUIA_Text_PreParse, (ULONG)"\33c",
		MUIA_InputMode, MUIV_InputMode_RelVerify,
		MUIA_CycleChain, 1,
		MUIA_ControlChar, w->key,
		MUIA_ShortHelp, (ULONG)w->help,
		TAG_END);
}

static void swap_setup(struct swap *w, const char **entries, int active)
{
	int n = 0;
	while (entries[n])
		n++;
	w->entries = entries;
	w->count = n;
	w->active = pick_clamp(active, n);
	w->islist = pick_is_list(n);
}

/* The index chosen in the swap: the cycle's, or the one kept for the list button */
static int swap_active(struct swap *w)
{
	ULONG active = 0;
	if (w->islist)
		return w->active;
	GetAttr(MUIA_Cycle_Active, w->cyc, &active);
	return (int)active;
}

static void swap_notify(struct swap *w)
{
	if (!w->id || !app || !w->cyc)
		return;
	if (w->islist)
		DoMethod(w->cyc, MUIM_Notify, MUIA_Pressed, FALSE,
			(ULONG)app, 2, MUIM_Application_ReturnID, w->id);
	else
		DoMethod(w->cyc, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
			(ULONG)app, 2, MUIM_Application_ReturnID, w->id);
}

static Object *swap_make(struct swap *w, const char **entries, int active)
{
	swap_setup(w, entries, active);
	w->cyc = swap_object(w);
	w->grp = MUI_NewObject(MUIC_Group, MUIA_Group_Child, (ULONG)w->cyc, TAG_END);
	return w->grp;
}

static void swap_rebuild(struct swap *w, const char **entries, int active)
{
	Object *c;
	swap_setup(w, entries, active);
	c = swap_object(w);
	if (!c)
		return;
	DoMethod(w->grp, MUIM_Group_InitChange);
	DoMethod(w->grp, OM_REMMEMBER, (ULONG)w->cyc);
	MUI_DisposeObject(w->cyc);
	w->cyc = c;
	DoMethod(w->grp, OM_ADDMEMBER, (ULONG)c);
	DoMethod(w->grp, MUIM_Group_ExitChange);
	swap_notify(w);
}

/* Bring the display controls in line with disp: what is usable, the colours, the text line */
static void disp_sync(void)
{
	display_info(&disp, disp_text, sizeof(disp_text));
	SetAttrs(sw_dsize.cyc, MUIA_Disabled, disp.kind != DISP_WINDOW, TAG_END);
	SetAttrs(c_dcol, MUIA_Cycle_Active, disp.colours, MUIA_Disabled, disp.kind == DISP_OTHER, TAG_END);
	SetAttrs(b_dpick, MUIA_Disabled, disp.kind != DISP_SCREEN, TAG_END);
	SetAttrs(t_disp, MUIA_Text_Contents, (ULONG)"", TAG_END);	/* MUI keeps the pointer: change it to make it redraw */
	SetAttrs(t_disp, MUIA_Text_Contents, (ULONG)disp_text, TAG_END);
}

static Object *button(const char *label, int key, const char *help)
{
	Object *o = MUI_MakeObject(MUIO_Button, (ULONG)label);
	if (o)
		SetAttrs(o, MUIA_CycleChain, 1, MUIA_ControlChar, key, MUIA_ShortHelp, (ULONG)help, TAG_END);
	return o;
}

static Object *check(const char *label, int on, const char *help)
{
	Object *o = MUI_MakeObject(MUIO_Checkmark, (ULONG)label);
	if (o)
		SetAttrs(o, MUIA_Selected, on != 0, MUIA_CycleChain, 1, MUIA_ShortHelp, (ULONG)help, TAG_END);
	return o;
}

/* a checkmark must not stretch over its column */
static Object *left_aligned(Object *o)
{
	return MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Child, (ULONG)o,
		MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_HSpace, 0), TAG_END);
}

static Object *item(const char *title, const char *key, int id)
{
	return MUI_NewObject(MUIC_Menuitem,
		MUIA_Menuitem_Title, (ULONG)title,
		MUIA_Menuitem_Shortcut, (ULONG)key,
		MUIA_UserData, id,
		TAG_END);
}

static Object *bar(void)
{
	return MUI_NewObject(MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG)NM_BARLABEL, TAG_END);
}

static void get_string(Object *o, char *out)
{
	char *p = NULL;
	GetAttr(MUIA_String_Contents, o, (ULONG *)&p);
	strncpy(out, p ? p : "", PATHLEN - 1);
	out[PATHLEN - 1] = 0;
}

static void *intui_window(void)
{
	ULONG w = 0;
	GetAttr(MUIA_Window_Window, win, &w);
	return (void *)w;
}

/* Fill the list from the settings and keep the selection */
static void fill_list(Object *list, const struct settings *s, int active)
{
	char line[PATHLEN + 40];
	int i;
	SetAttrs(list, MUIA_List_Quiet, TRUE, TAG_END);
	DoMethod(list, MUIM_List_Clear);
	for (i = 0; i < s->disk_count; i++) {
		disk_label(s->disks[i], line, sizeof(line));
		DoMethod(list, MUIM_List_InsertSingle, (ULONG)line, MUIV_List_Insert_Bottom);
	}
	SetAttrs(list, MUIA_List_Quiet, FALSE,
		MUIA_List_Active, s->disk_count ? active : MUIV_List_Active_Off, TAG_END);
}

/* A centred or left-aligned line of plain text without a frame */
static Object *line(const char *text, const char *preparse)
{
	return MUI_NewObject(MUIC_Text,
		MUIA_Text_PreParse, (ULONG)preparse,
		MUIA_Text_Contents, (ULONG)text,
		MUIA_Text_SetMin, FALSE,
		TAG_END);
}

/* A row of equally wide buttons */
static Object *button_row(Object *a, Object *b, Object *c, Object *d)
{
	return MUI_NewObject(MUIC_Group,
		MUIA_Group_Horiz, TRUE, MUIA_Group_SameWidth, TRUE,
		MUIA_Group_Child, (ULONG)a,
		MUIA_Group_Child, (ULONG)b,
		MUIA_Group_Child, (ULONG)c,
		MUIA_Group_Child, (ULONG)d,
		TAG_END);
}

/* Fill the status line from the pre-start checks: the first problem in one
   sentence (the tool tip and the Start button have everything), or ready */
static void status_text(const struct settings *s, char *out, int len, char *full, int fulllen)
{
	static struct problem list[MAX_PROBLEMS];
	int n = precheck(s, list, MAX_PROBLEMS), hard = precheck_hard_count(list, n), k;
	char more[40];

	out[0] = 0;
	full[0] = 0;
	if (n == 0) {
		strncat(out, "Ready to start. ROM, disks, memory and display checked.", len - 1);
		strncat(full, "Whether Mac OS can be started with these settings", fulllen - 1);
		return;
	}
	strncat(out, hard ? "Not ready: " : "Warning: ", len - 1);
	{
		const char *stop = strstr(list[0].text, ". ");	/* a name like MacDisk.hdf has no space after its dot */
		k = stop ? (int)(stop - list[0].text) : (int)strlen(list[0].text);
		if (k > len - 1 - (int)strlen(out))
			k = len - 1 - (int)strlen(out);
		strncat(out, list[0].text, k);
		if (!stop)
			k = -1;
		if (k >= 0)
			strncat(out, ".", len - 1 - strlen(out));
	}
	if (n > 1) {
		sprintf(more, " (and %ld more)", (long)(n - 1));
		strncat(out, more, len - 1 - strlen(out));
	}
	precheck_text(list, n, 1, full, fulllen);
	if (n > hard) {
		char soft[600];
		precheck_text(list, n, 0, soft, sizeof(soft));
		if (full[0])
			strncat(full, "\n\n", fulllen - 1 - strlen(full));
		strncat(full, soft, fulllen - 1 - strlen(full));
	}
}

/* Remove and Up only make sense with a disk selected (Up: not the first) */
static void sync_buttons(Object *list, Object *b_remove, Object *b_up, int count)
{
	ULONG active = 0;
	GetAttr(MUIA_List_Active, list, &active);
	SetAttrs(b_remove, MUIA_Disabled, !((LONG)active >= 0 && (int)active < count), TAG_END);
	SetAttrs(b_up, MUIA_Disabled, !((LONG)active > 0 && (int)active < count), TAG_END);
}

static void say(const char *text)
{
	static char w[2400];
	text_wrap(text, w, sizeof(w), 64);
	MUI_Request(app, win, 0, "Amitosh", "*_OK", "%s", (ULONG)w);
}

static int confirm(const char *text)
{
	static char w[2400];
	text_wrap(text, w, sizeof(w), 64);
	return MUI_Request(app, win, 0, "Amitosh", "_Start anyway|*_Cancel", "%s", (ULONG)w) == 1;
}

/* Every field from *s again, after another configuration was loaded */
static void reload(const struct settings *s)
{
	SetAttrs(s_rom, MUIA_String_Contents, (ULONG)s->rom, TAG_END);
	SetAttrs(s_floppy, MUIA_String_Contents, (ULONG)s->floppy, TAG_END);
	SetAttrs(s_shared, MUIA_String_Contents, (ULONG)s->shared, TAG_END);
	display_parse(&disp, s->screen);
	swap_rebuild(&sw_display, display_kind_labels, disp.kind);
	swap_rebuild(&sw_dsize, display_size_labels, disp.size);
	disp_sync();
	ether_init(s->ether);
	swap_rebuild(&sw_ether, ether_labels, ether_index(s->ether) < 0 ? 0 : ether_index(s->ether));
	SetAttrs(c_memory, MUIA_Cycle_Active, memory_index(s->memory_mb), TAG_END);
	SetAttrs(c_sound, MUIA_Cycle_Active, s->sound, TAG_END);
	ahi_sync(s);
	SetAttrs(k_agent, MUIA_Selected, s->agent != 0, TAG_END);
	SetAttrs(k_modesw, MUIA_Selected, s->modeswitch != 0, TAG_END);
	SetAttrs(k_idle, MUIA_Selected, s->idlewait != 0, TAG_END);
	SetAttrs(k_remote, MUIA_Selected, s->remote != 0, TAG_END);
	SetAttrs(k_clip, MUIA_Selected, s->clipboard != 0, TAG_END);
	SetAttrs(k_drop, MUIA_Selected, s->appdrop != 0, TAG_END);
	SetAttrs(k_wheel, MUIA_Selected, s->wheel != 0, TAG_END);
	SetAttrs(k_scale, MUIA_Selected, s->scale2x != 0, TAG_END);
	fill_list(l_disks, s, 0);
	rom_verdict(s->rom, verdict, sizeof(verdict));
	SetAttrs(t_rom, MUIA_Text_Contents, (ULONG)verdict, TAG_END);
}

/* The Configuration cycle from the files, with *s's configuration shown */
static void cfg_rebuild(const struct settings *s)
{
	swap_rebuild(&sw_cfg, cfgs.labels, cfglist_init(&cfgs, s->config));
}

int gui_mui(struct settings *s, save_func save)
{
	static const char *titles[] = { "Macintosh", "Disks", "Network & Sound", "About", NULL };
	Object *c_size, *t_status, *g_cfg, *b_cfgnew, *b_cfgdup;
	Object *v_disks, *b_add, *b_new, *b_start, *b_save, *b_quit, *b_assist;
	Object *p_rom, *p_floppy, *p_shared, *strip, *project, *prefs;
	Object *pg_mac, *pg_disks, *pg_net, *pg_about, *header, *tabs, *b_report;
	static char status[300], shown[300], ver[64], tip[1400], shown_tip[1400];
	ULONG signals = 0, selected = 0;
	LONG id;
	int result = -1;

	if (!(MUIMasterBase = OpenLibrary((STRPTR)MUIMASTER_NAME, 19)))
		return GUI_UNAVAILABLE;

	display_parse(&disp, s->screen);
	rom_verdict(s->rom, verdict, sizeof(verdict));
	status_text(s, status, sizeof(status), tip, sizeof(tip));
	strcpy(shown, status);
	strcpy(shown_tip, tip);
	strcpy(ver, "Version ");
	strncat(ver, &version[14], sizeof(ver) - 9);

	project = MUI_NewObject(MUIC_Menu, MUIA_Menu_Title, (ULONG)"Project",
		MUIA_Family_Child, (ULONG)item("About...", "?", ID_ABOUT),
		MUIA_Family_Child, (ULONG)item("About MUI...", NULL, ID_ABOUTMUI),
		MUIA_Family_Child, (ULONG)bar(),
		MUIA_Family_Child, (ULONG)item("Send report...", "R", ID_REPORT),
		MUIA_Family_Child, (ULONG)bar(),
		MUIA_Family_Child, (ULONG)item("Quit", "Q", MUIV_Application_ReturnID_Quit),
		TAG_END);
	prefs = MUI_NewObject(MUIC_Menu, MUIA_Menu_Title, (ULONG)"Settings",
		MUIA_Family_Child, (ULONG)item("Save settings", "S", ID_SAVE),
		MUIA_Family_Child, (ULONG)bar(),
		MUIA_Family_Child, (ULONG)item("MUI...", NULL, ID_MUIPREFS),
		TAG_END);
	strip = MUI_NewObject(MUIC_Menustrip,
		MUIA_Family_Child, (ULONG)project,
		MUIA_Family_Child, (ULONG)prefs,
		TAG_END);

	p_rom = path_field(&s_rom, s->rom, "The Macintosh ROM file. Use the button to pick it from a list", 0, 'o');
	p_floppy = path_field(&s_floppy, s->floppy, "A floppy disk image, for example an install disk", 0, 'l');
	p_shared = path_field(&s_shared, s->shared, "What the Mac volume \"Amiga\" shows. * = all Amiga drives, with Amitosh Control (the Mac helper) in its root. Or one Amiga drawer. Empty = off", 1, 'h');
	ether_init(s->ether);
	swap_make(&sw_ether, ether_labels, ether_index(s->ether) < 0 ? 0 : ether_index(s->ether));
	swap_make(&sw_display, display_kind_labels, disp.kind);
	swap_make(&sw_dsize, display_size_labels, disp.size);
	c_dcol = cycle(display_colour_labels, disp.colours, "How many colours the Mac shows. A window is only as colourful as the Workbench screen", 'y');
	b_dpick = button("Choose screen mode...", 'j', "Opens the system's screen mode requester, with your graphics card modes only");
	display_info(&disp, disp_text, sizeof(disp_text));
	t_disp = MUI_NewObject(MUIC_Text, TextFrame,
		MUIA_Text_PreParse, (ULONG)"\33l",
		MUIA_Text_Contents, (ULONG)disp_text,
		MUIA_Text_SetMin, FALSE,
		MUIA_ShortHelp, (ULONG)"The screen mode the Mac uses, or what the window does",
		TAG_END);
	swap_make(&sw_cfg, cfgs.labels, cfglist_init(&cfgs, s->config));
	b_cfgnew = button("Ne_w...", 'w', "Make a new configuration with these hardware settings and no disks");
	b_cfgdup = button("Dupl_icate", 'i', "Make a copy of this configuration under a new name");
	b_cfgdel = button("Dele_te", 't', "Delete this configuration. Default cannot be deleted");
	g_cfg = MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE,
		MUIA_Group_Child, (ULONG)KeyLabel1("Configuration", 'c'),
		MUIA_Group_Child, (ULONG)sw_cfg.grp,
		MUIA_Group_Child, (ULONG)b_cfgnew,
		MUIA_Group_Child, (ULONG)b_cfgdup,
		MUIA_Group_Child, (ULONG)b_cfgdel,
		TAG_END);
	c_memory = cycle(memory_labels, memory_index(s->memory_mb), "Memory given to the Macintosh", 'm');
	c_size = cycle(disk_size_labels, 2, "Size of a new disk", 'z');
	ahi_present = ahi_installed();
	c_sound = cycle(sound_labels, s->sound, "Off, Paula (the Amiga's own audio hardware, the default) or AHI (real sound cards: Toccata, Prelude, Sound Blaster, ZZ9000, AmiGUS, Vampire...)", 'p');
	b_ahi = button("Choose audio mode...", 'k', "Opens AHI's own audio mode requester. The mode you choose is what the Mac plays through");
	t_ahi = MUI_NewObject(MUIC_Text, TextFrame,
		MUIA_Text_PreParse, (ULONG)"\33l",
		MUIA_Text_Contents, (ULONG)"",
		MUIA_Text_SetMin, FALSE,
		MUIA_ShortHelp, (ULONG)"The AHI audio mode the Mac plays through",
		TAG_END);
	ahi_sync(s);
	k_agent = MUI_MakeObject(MUIO_Checkmark, (ULONG)"Mac helper");
	SetAttrs(k_agent, MUIA_Selected, s->agent != 0, MUIA_CycleChain, 1, MUIA_ControlChar, 'h',
		MUIA_ShortHelp, (ULONG)"Lets Amitosh Control inside the Mac talk to the Amiga (benchmark, mounting images). The Mac programs still run with it off.", TAG_END);
	k_scale = check("Small Mac twice as large", s->scale2x, "A window shows a small Mac size (512x342, 640x480) twice as large when that fits the Workbench screen");
	k_modesw = check("Mode switching", s->modeswitch, "Lets the Monitors control panel change colours and, in a window, the size");
	k_idle = check("Sleep when idle", s->idlewait, "Gives the CPU back to the Amiga while the Mac has nothing to do. Switch off only to compare speed");
	k_remote = check("Remote control", s->remote, "Lets programs on the Amiga side control the Mac. Needs the Mac helper channel");
	k_clip = check("Clipboard", s->clipboard, "Text copied on the Mac can be pasted on the Amiga, and the other way round");
	k_drop = check("Drop files on the Mac window", s->appdrop, "Icons dropped from Workbench on the Mac window: disk images are mounted, other files are copied to the folder Dropped on the Mac volume Amiga. Window mode only");
	k_wheel = check("Mouse wheel scrolls Mac windows", s->wheel, "Each step of the mouse wheel clicks a scroll arrow of the active Mac window (Mac OS 7.5 to 8.1 have no wheel support of their own)");
	t_rom = MUI_NewObject(MUIC_Text, TextFrame,
		MUIA_Text_Contents, (ULONG)verdict,
		MUIA_Text_SetMin, FALSE, TAG_END);
	t_status = MUI_NewObject(MUIC_Text, TextFrame,
		MUIA_Text_PreParse, (ULONG)"\33l",
		MUIA_Text_Contents, (ULONG)shown,
		MUIA_Text_SetMin, FALSE,
		MUIA_ShortHelp, (ULONG)"Whether Mac OS can be started with these settings",
		TAG_END);
	l_disks = MUI_NewObject(MUIC_List,
		InputListFrame,
		MUIA_List_ConstructHook, (ULONG)MUIV_List_ConstructHook_String,
		MUIA_List_DestructHook, (ULONG)MUIV_List_DestructHook_String,
		TAG_END);
	v_disks = MUI_NewObject(MUIC_Listview,
		MUIA_Listview_List, (ULONG)l_disks,
		MUIA_CycleChain, 1,
		MUIA_ShortHelp, (ULONG)"The disks Mac OS can use. The first one is the startup disk",
		TAG_END);
	b_add = button("_Add disk...", 'a', "Add an existing disk image to the list");
	b_new = button("_New disk...", 'n', "Create an empty disk of the chosen size and add it");
	b_remove = button("_Remove", 'r', "Take the selected disk off the list. The file is kept");
	b_up = button("Move _up", 'u', "Move the selected disk up. The top disk is the startup disk");
	b_alldrives = button("All Ami_ga drives", 'g', "The Mac volume Amiga lists every Amiga drive as a folder, plus Amitosh Control (the default)");
	b_useshared = button("Us_e Amitosh/Shared", 'e', "Share only the Shared drawer of the Amitosh drawer, which holds the Mac helper Amitosh Control");
	if (!shared_default(shared_path, sizeof(shared_path)))
		SetAttrs(b_useshared, MUIA_Disabled, TRUE, TAG_END);
	b_start = button("_Start Mac", 's', "Start Mac OS with these settings");
	b_save = button("Sa_ve", 'v', "Remember these settings");
	b_quit = button("_Quit", 'q', "Leave without starting");
	b_assist = button("_First-boot assistant...", 'f', "Step-by-step help to set up ROM, disk, display and network");
	b_report = button("Send report...", 0, "Puts the logs, the settings and a description of this Amiga into "
		REPORT_ARCHIVE " for a bug report. No ROM, no disk images");

	/* Page 1: Macintosh */
	pg_mac = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group,
			MUIA_Group_Columns, 2,
			MUIA_Group_Child, (ULONG)KeyLabel2("ROM file", 'o'), MUIA_Group_Child, (ULONG)p_rom,
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)t_rom,
			MUIA_Group_Child, (ULONG)KeyLabel1("Memory", 'm'), MUIA_Group_Child, (ULONG)c_memory,
			MUIA_Group_Child, (ULONG)KeyLabel1("Display", 'd'), MUIA_Group_Child, (ULONG)sw_display.grp,
			MUIA_Group_Child, (ULONG)KeyLabel1("Window size", 'x'), MUIA_Group_Child, (ULONG)sw_dsize.grp,
			MUIA_Group_Child, (ULONG)KeyLabel1("Colours", 'y'), MUIA_Group_Child, (ULONG)c_dcol,
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_Group_Child, (ULONG)b_dpick,
				MUIA_Group_Child, (ULONG)t_disp,
				TAG_END),
			MUIA_Group_Child, (ULONG)Label1("Small Mac twice as large"), MUIA_Group_Child, (ULONG)left_aligned(k_scale),
			MUIA_Group_Child, (ULONG)Label1("Mode switching"), MUIA_Group_Child, (ULONG)left_aligned(k_modesw),
			MUIA_Group_Child, (ULONG)Label1("Sleep when idle"), MUIA_Group_Child, (ULONG)left_aligned(k_idle),
			TAG_END),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Rectangle, TAG_END),
		TAG_END);

	/* Page 2: Disks. The toolbar is plain text buttons, no icons */
	pg_disks = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)v_disks,
		MUIA_Group_Child, (ULONG)button_row(b_add, b_new, b_remove, b_up),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group,
			MUIA_Group_Columns, 2,
			MUIA_Group_Child, (ULONG)KeyLabel1("New disk size", 'z'), MUIA_Group_Child, (ULONG)c_size,
			MUIA_Group_Child, (ULONG)KeyLabel2("Floppy image", 'l'), MUIA_Group_Child, (ULONG)p_floppy,
			MUIA_Group_Child, (ULONG)KeyLabel2("Shared folder", 'h'), MUIA_Group_Child, (ULONG)p_shared,
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_Group_Child, (ULONG)b_alldrives,
				MUIA_Group_Child, (ULONG)b_useshared,
				TAG_END),
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Text,
				MUIA_Text_Contents, (ULONG)"Mac volume Amiga: * = all drives, or one drawer. Empty = off",
				TAG_END),
			TAG_END),
		TAG_END);

	/* Page 3: Network & Sound */
	pg_net = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group,
			MUIA_Group_Columns, 2,
			MUIA_Group_Child, (ULONG)KeyLabel1("Sound", 'p'), MUIA_Group_Child, (ULONG)c_sound,
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_Group_Child, (ULONG)b_ahi,
				MUIA_Group_Child, (ULONG)t_ahi,
				TAG_END),
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)line("Paula needs no setup. For a sound card choose AHI, then its mode.", "\33l"),
			MUIA_Group_Child, (ULONG)KeyLabel1("Network device", 'e'), MUIA_Group_Child, (ULONG)sw_ether.grp,
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)line("None means the Mac has no network.", "\33l"),
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)line("Pick a SANA-II card to use your network.", "\33l"),
			MUIA_Group_Child, (ULONG)KeyLabel1("Mac helper channel (agent)", 'h'), MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_Group_Child, (ULONG)k_agent,
				MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_HSpace, 0),
				TAG_END),
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)line("Lets Amitosh Control in the Mac talk to the Amiga. Mac programs run without it.", "\33l"),
			MUIA_Group_Child, (ULONG)Label1("Remote control"), MUIA_Group_Child, (ULONG)left_aligned(k_remote),
			MUIA_Group_Child, (ULONG)Label1("Clipboard"), MUIA_Group_Child, (ULONG)left_aligned(k_clip),
			MUIA_Group_Child, (ULONG)Label1("Drop files on the Mac window"), MUIA_Group_Child, (ULONG)left_aligned(k_drop),
			MUIA_Group_Child, (ULONG)Label1("Mouse wheel scrolls Mac windows"), MUIA_Group_Child, (ULONG)left_aligned(k_wheel),
			TAG_END),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Rectangle, TAG_END),
		TAG_END);

	/* Page 4: About */
	pg_about = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Rectangle, TAG_END),
		MUIA_Group_Child, (ULONG)line("\33b\33cAmitosh", "\33c"),
		MUIA_Group_Child, (ULONG)line(ver, "\33c"),
		MUIA_Group_Child, (ULONG)line("Macintosh 68k for AmigaOS 3.x", "\33c"),
		MUIA_Group_Child, (ULONG)line("GNU General Public License v2 or later", "\33c"),
		MUIA_Group_Child, (ULONG)line("Based on Basilisk II and ShapeShifter", "\33c"),
		MUIA_Group_Child, (ULONG)line("by Christian Bauer and others.", "\33c"),
		MUIA_Group_Child, (ULONG)line(low_memory_ready() ? "Low memory: reserved, ready to run."
			: "Low memory: not reserved. Run Prepare Amitosh first.", "\33c"),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Rectangle, TAG_END),
		MUIA_Group_Child, (ULONG)line("Something went wrong? Send report puts the logs and settings", "\33c"),
		MUIA_Group_Child, (ULONG)line("into " REPORT_ARCHIVE " for an issue on GitHub.", "\33c"),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE,
			MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_HSpace, 0),
			MUIA_Group_Child, (ULONG)b_report,
			MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_HSpace, 0),
			TAG_END),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Rectangle, TAG_END),
		TAG_END);

	tabs = MUI_NewObject(MUIC_Register,
		MUIA_Register_Titles, (ULONG)titles,
		MUIA_CycleChain, 1,
		MUIA_Group_Child, (ULONG)pg_mac,
		MUIA_Group_Child, (ULONG)pg_disks,
		MUIA_Group_Child, (ULONG)pg_net,
		MUIA_Group_Child, (ULONG)pg_about,
		TAG_END);

	header = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Text,
			MUIA_Font, MUIV_Font_Big,
			MUIA_Text_PreParse, (ULONG)"\33c\33b",
			MUIA_Text_Contents, (ULONG)"Amitosh",
			MUIA_Text_SetMin, FALSE,
			TAG_END),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Text,
			MUIA_FixWidthTxt, (ULONG)"Classic Macintosh software on your Amiga, set up in a minute",
			MUIA_Text_PreParse, (ULONG)"\33c",
			MUIA_Text_Contents, (ULONG)"Classic Macintosh software on your Amiga",
			MUIA_Text_SetMin, FALSE,
			TAG_END),
		TAG_END);

	win = MUI_NewObject(MUIC_Window,
		MUIA_Window_Title, (ULONG)"Amitosh",
		MUIA_Window_ID, MAKE_ID('M','A','I','N'),
		MUIA_Window_DefaultObject, (ULONG)b_start,
		MUIA_Window_RootObject, (ULONG)MUI_NewObject(MUIC_Group,
			MUIA_Group_Child, (ULONG)header,
			MUIA_Group_Child, (ULONG)g_cfg,
			MUIA_Group_Child, (ULONG)tabs,
			MUIA_Group_Child, (ULONG)t_status,
			MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_Group_Child, (ULONG)b_assist,
				MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Rectangle, TAG_END),
				MUIA_Group_Child, (ULONG)b_save,
				MUIA_Group_Child, (ULONG)b_quit,
				MUIA_Group_Child, (ULONG)b_start,
				TAG_END),
			TAG_END),
		TAG_END);

	app = MUI_NewObject(MUIC_Application,
		MUIA_Application_Title, (ULONG)"Amitosh",
		MUIA_Application_Version, (ULONG)&version[0],
		MUIA_Application_Author, (ULONG)"Thomas Luebker",
		MUIA_Application_Copyright, (ULONG)"GNU GPL; based on Basilisk II and ShapeShifter by Christian Bauer",
		MUIA_Application_Description, (ULONG)"Macintosh 68k for AmigaOS",
		MUIA_Application_Base, (ULONG)"AMITOSH",
		MUIA_Application_Menustrip, (ULONG)strip,
		MUIA_Application_Window, (ULONG)win,
		TAG_END);
	if (!app) {
		CloseLibrary(MUIMasterBase);
		return GUI_UNAVAILABLE;
	}

	DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
		(ULONG)app, 2, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
	DoMethod(b_quit, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
	DoMethod(b_start, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_START);
	DoMethod(b_save, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_SAVE);
	DoMethod(b_assist, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_ASSIST);
	DoMethod(b_report, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_REPORT);
	DoMethod(b_new, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_NEWDISK);
	DoMethod(b_add, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_ADD);
	DoMethod(b_remove, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_REMOVE);
	DoMethod(b_up, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_UP);
	DoMethod(b_useshared, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_USESHARED);
	DoMethod(b_alldrives, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_ALLDRIVES);
	DoMethod(b_ahi, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_AHIPICK);
	DoMethod(c_sound, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_SOUND);
	DoMethod(b_cfgnew, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_CFGNEW);
	DoMethod(b_cfgdup, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_CFGDUP);
	DoMethod(b_cfgdel, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_CFGDEL);
	swap_notify(&sw_cfg);
	swap_notify(&sw_display);
	swap_notify(&sw_ether);
	DoMethod(c_dcol, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_DCOL);
	DoMethod(b_dpick, MUIM_Notify, MUIA_Pressed, FALSE,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_DPICK);
	disp_sync();
	DoMethod(s_rom, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_ROM);
	DoMethod(l_disks, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime,
		(ULONG)app, 2, MUIM_Application_ReturnID, ID_SEL);

	fill_list(l_disks, s, 0);
	sync_buttons(l_disks, b_remove, b_up, s->disk_count);
	SetAttrs(b_cfgdel, MUIA_Disabled, config_is_default(s->config), TAG_END);
	SetAttrs(t_status, MUIA_ShortHelp, (ULONG)shown_tip, TAG_END);
	SetAttrs(win, MUIA_Window_Open, TRUE, TAG_END);
	{	/* the window did not open (no screen, no memory): without this the loop waits on a window nobody can see */
		ULONG is_open = 0;
		GetAttr(MUIA_Window_Open, win, &is_open);
		if (!is_open) {
			MUI_DisposeObject(app);
			CloseLibrary(MUIMasterBase);
			return GUI_UNAVAILABLE;
		}
	}

	while (result < 0) {
		ULONG active = 0;
		id = DoMethod(app, MUIM_Application_NewInput, (ULONG)&signals);

		get_string(s_rom, s->rom);
		get_string(s_floppy, s->floppy);
		get_string(s_shared, s->shared);
		disp.size = swap_active(&sw_dsize);
		GetAttr(MUIA_Cycle_Active, c_dcol, &active);
		disp.colours = active;
		display_format(&disp, s->screen);
		GetAttr(MUIA_Cycle_Active, c_memory, &active);
		s->memory_mb = memory_sizes[active];
		ether_value(swap_active(&sw_ether), s->ether);
		GetAttr(MUIA_Cycle_Active, c_sound, &active);
		s->sound = active;
		GetAttr(MUIA_Selected, k_agent, &selected);
		s->agent = selected != 0;
		GetAttr(MUIA_Selected, k_modesw, &selected);
		s->modeswitch = selected != 0;
		GetAttr(MUIA_Selected, k_idle, &selected);
		s->idlewait = selected != 0;
		GetAttr(MUIA_Selected, k_remote, &selected);
		s->remote = selected != 0;
		GetAttr(MUIA_Selected, k_clip, &selected);
		s->clipboard = selected != 0;
		GetAttr(MUIA_Selected, k_drop, &selected);
		s->appdrop = selected != 0;
		GetAttr(MUIA_Selected, k_wheel, &selected);
		s->wheel = selected != 0;
		GetAttr(MUIA_Selected, k_scale, &selected);
		s->scale2x = selected != 0;

		/* menu items report their UserData as a return ID */
		switch (id) {
			case MUIV_Application_ReturnID_Quit:
				result = GUI_QUIT;
				break;
			case ID_START: {
				static struct problem list[MAX_PROBLEMS];
				static char text[2048];	/* up to MAX_PROBLEMS texts of PROBLEM_LEN */
				int n = precheck(s, list, MAX_PROBLEMS);
				if (precheck_hard_count(list, n)) {
					precheck_text(list, n, 1, text, sizeof(text));
					say(text);
				} else if (n) {
					precheck_text(list, n, 0, text, sizeof(text));
					if (confirm(text))
						result = GUI_START;
					precheck_confirmed(list, n);	/* the notes shown once were seen */
				} else
					result = GUI_START;
				break;
			}
			case ID_CFGSEL: {
				int changed = 0;
				const char *msg;
				if (sw_cfg.islist) {
					/* the button was pressed: ask which one (the current one is preselected) */
					int k;
					SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);
					k = ask_choice(intui_window(), sw_cfg.title, cfgs.labels, cfgs.count, sw_cfg.active);
					SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
					if (k < 0)
						break;
					active = k;
				} else
					active = swap_active(&sw_cfg);
				if ((int)active >= cfgs.count)
					break;
				msg = config_ui_switch(s, cfgs.names[active], &changed);
				if (changed)
					reload(s);
				if (changed || msg)
					cfg_rebuild(s);
				if (msg)
					say(msg);
				break;
			}
			case ID_CFGNEW:
			case ID_CFGDUP:
			case ID_CFGDEL: {
				int changed = 0;
				const char *msg;
				SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);
				if (id == ID_CFGDEL)
					msg = config_ui_delete(intui_window(), s, &changed);
				else
					msg = config_ui_new(intui_window(), s, id == ID_CFGDUP, &changed);
				SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
				if (changed) {
					reload(s);
					cfg_rebuild(s);
				}
				if (msg)
					say(msg);
				break;
			}
			case ID_ETHERSEL:
				if (sw_ether.islist) {		/* the button: pick from the list requester */
					int k;
					SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);
					k = ask_choice(intui_window(), sw_ether.title, ether_labels, sw_ether.count, sw_ether.active);
					SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
					if (k >= 0)
						swap_rebuild(&sw_ether, ether_labels, k);
				}
				break;
			case ID_DKIND:
				display_set_kind(&disp, swap_active(&sw_display), display_default_mode());
				disp_sync();
				break;
			case ID_DCOL:
				disp_sync();
				break;
			case ID_DPICK: {
				unsigned long mode = disp.mode_id;
				SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);
				if (display_pick_mode(intui_window(), &mode))
					disp.mode_id = mode;
				else if (!display_rtg_available())
					say("No graphics card driver (CyberGraphX or Picasso96) was found, so Mac OS cannot "
						"have its own screen. Use a window on Workbench.");
				SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
				display_format(&disp, s->screen);
				disp_sync();
				break;
			}
			case ID_SOUND:
				ahi_sync(s);
				break;
			case ID_AHIPICK: {
				unsigned long mode = s->ahi_id;
				SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);
				if (ahi_pick(intui_window(), &mode))
					s->ahi_id = mode;
				SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
				ahi_sync(s);
				break;
			}
			case ID_SAVE:
				save(s);
				break;
			case ID_ASSIST:
				result = GUI_ASSISTANT;		/* the caller runs it, then opens this window again */
				break;
			case ID_ALLDRIVES:
				SetAttrs(s_shared, MUIA_String_Contents, (ULONG)"*", TAG_END);
				break;
			case ID_USESHARED:
				if (shared_default(shared_path, sizeof(shared_path)))
					SetAttrs(s_shared, MUIA_String_Contents, (ULONG)shared_path, TAG_END);
				break;
			case ID_ROM:
				rom_verdict(s->rom, verdict, sizeof(verdict));
				SetAttrs(t_rom, MUIA_Text_Contents, (ULONG)verdict, TAG_END);
				break;
			case ID_ADD: {
				char path[PATHLEN];
				if (s->disk_count >= MAX_DISKS)
					say("The list is full");
				else if (ask_file(intui_window(), s->disk_count ? s->disks[s->disk_count - 1] : "",
						0, 0, path, sizeof(path)) && disk_add(s, path))
					fill_list(l_disks, s, s->disk_count - 1);
				break;
			}
			case ID_NEWDISK: {
				int added;
				const char *msg;
				GetAttr(MUIA_Cycle_Active, c_size, &active);
				SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);
				msg = disk_new(intui_window(), s, disk_sizes[active], &added);
				SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
				if (added)
					fill_list(l_disks, s, s->disk_count - 1);
				if (msg)
					say(msg);
				break;
			}
			case ID_REMOVE:
				GetAttr(MUIA_List_Active, l_disks, &active);
				if ((LONG)active >= 0 && (int)active < s->disk_count) {
					disk_remove(s, active);
					fill_list(l_disks, s, (int)active < s->disk_count ? active : s->disk_count - 1);
				}
				break;
			case ID_UP:
				GetAttr(MUIA_List_Active, l_disks, &active);
				if ((LONG)active > 0 && (int)active < s->disk_count)
					fill_list(l_disks, s, disk_move_up(s, active));
				break;
			case ID_ABOUT:
				say("\033cAmitosh 0.2.4\nMacintosh 68k for AmigaOS 3.x\n\n"
					"Based on Basilisk II and ShapeShifter\nby Christian Bauer and others.\n"
					"GNU General Public License.");
				break;
			case ID_ABOUTMUI: {
				Object *about = MUI_NewObject(MUIC_Aboutmui, MUIA_Window_RefWindow, (ULONG)win,
					MUIA_Aboutmui_Application, (ULONG)app, TAG_END);
				if (about)
					SetAttrs(about, MUIA_Window_Open, TRUE, TAG_END);
				break;
			}
			case ID_MUIPREFS:
				DoMethod(app, MUIM_Application_OpenConfigWindow, 0);
				break;
			case ID_REPORT: {
				static char msg[1200];
				SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);
				report_make("the settings window (MUI)", msg, sizeof(msg));
				SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
				say(msg);
				break;
			}
		}
		if (result < 0 && id) {
			/* keep the toolbar and the status line in step with the settings */
			sync_buttons(l_disks, b_remove, b_up, s->disk_count);
			SetAttrs(b_cfgdel, MUIA_Disabled, config_is_default(s->config), TAG_END);
			status_text(s, status, sizeof(status), tip, sizeof(tip));
			if (strcmp(status, shown)) {
				strcpy(shown, status);
				SetAttrs(t_status, MUIA_Text_Contents, (ULONG)shown, TAG_END);
			}
			if (strcmp(tip, shown_tip)) {
				strcpy(shown_tip, tip);
				SetAttrs(t_status, MUIA_ShortHelp, (ULONG)shown_tip, TAG_END);
			}
		}
		if (result < 0 && signals) {
			signals = Wait(signals | SIGBREAKF_CTRL_C);
			if (signals & SIGBREAKF_CTRL_C)
				result = GUI_QUIT;
		}
	}

	SetAttrs(win, MUIA_Window_Open, FALSE, TAG_END);
	MUI_DisposeObject(app);
	CloseLibrary(MUIMasterBase);
	return result;
}
