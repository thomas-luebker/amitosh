/*
 *  gui_assistant_mui.c - the first-boot assistant, MUI version
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  One window with six pages (a page group), Back / Next / Cancel below, and
 *  Save and finish / Start Amitosh now on the last page. Normal groups, cycle
 *  and popasl gadgets, no fixed sizes. The same pages as gui_assistant_gadtools.c;
 *  all decisions are in assistant.c.
 */
#include <exec/types.h>
#include <libraries/asl.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include <stdio.h>
#include <string.h>

#include "assistant.h"
#include "textwrap.h"
#include "picklist.h"

extern struct Library *MUIMasterBase;		/* gui_mui.c */

#ifndef MAKE_ID
#define MAKE_ID(a,b,c,d) ((ULONG)(a)<<24 | (ULONG)(b)<<16 | (ULONG)(c)<<8 | (ULONG)(d))
#endif

enum { ID_BACK = 1, ID_NEXT, ID_FINISH, ID_START, ID_PREPARE, ID_ROMSEL, ID_ROMSTR,
	ID_MODE, ID_DISPLAY, ID_DCOL, ID_DPICK, ID_MEMORY, ID_ETHER };

static struct assistant as;
static Object *app, *win;
static char verdict[120], hint[160], hint2[160], memhint[100], dmode[160];
static Object *c_dkind, *c_dsize, *c_dcol, *b_dpick, *t_dmode, *t_hint;

static Object *path_field(Object **string, const char *value, const char *help, int drawers, int save)
{
	*string = MUI_NewObject(MUIC_String,
		StringFrame,
		MUIA_String_Contents, (ULONG)value,
		MUIA_String_MaxLen, PATHLEN,
		MUIA_CycleChain, 1,
		TAG_END);
	return MUI_NewObject(MUIC_Popasl,
		MUIA_Popstring_String, (ULONG)*string,
		MUIA_Popstring_Button, (ULONG)PopButton(drawers ? MUII_PopDrawer : MUII_PopFile),
		MUIA_Popasl_Type, ASL_FileRequest,
		ASLFR_DrawersOnly, (ULONG)drawers,
		ASLFR_DoSaveMode, (ULONG)save,
		MUIA_ShortHelp, (ULONG)help,
		TAG_END);
}

static Object *cycle(const char **entries, int active, const char *help)
{
	return MUI_NewObject(MUIC_Cycle,
		MUIA_Cycle_Entries, (ULONG)entries,
		MUIA_Cycle_Active, active,
		MUIA_CycleChain, 1,
		MUIA_ShortHelp, (ULONG)help,
		TAG_END);
}

/* The network card choice with more than PICK_CYCLE_MAX entries: a button that shows the current
   choice and opens the list requester (picklist.h), as in the settings window */
static char ether_text[100];
static void ether_button_text(void)
{
	pick_button_text(ether_text, sizeof(ether_text), ether_labels[pick_clamp(as.ether, ether_count())],
		ether_count(), 60);
}

static Object *ether_button(const char *help)
{
	ether_button_text();
	return MUI_NewObject(MUIC_Text,
		ButtonFrame,
		MUIA_Background, MUII_ButtonBack,
		MUIA_Font, MUIV_Font_Button,
		MUIA_Text_Contents, (ULONG)ether_text,
		MUIA_Text_PreParse, (ULONG)"\33c",
		MUIA_InputMode, MUIV_InputMode_RelVerify,
		MUIA_CycleChain, 1,
		MUIA_ShortHelp, (ULONG)help,
		TAG_END);
}

static Object *button(const char *label, int key, const char *help)
{
	Object *o = MUI_MakeObject(MUIO_Button, (ULONG)label);
	if (o)
		SetAttrs(o, MUIA_CycleChain, 1, MUIA_ControlChar, key, MUIA_ShortHelp, (ULONG)help, TAG_END);
	return o;
}

/* A read-only block of text that scrolls if it does not fit */
static Object *text_block(Object **float_text, const char *contents)
{
	Object *list;
	*float_text = MUI_NewObject(MUIC_Floattext, MUIA_Floattext_Text, (ULONG)contents, TAG_END);
	list = MUI_NewObject(MUIC_Listview,
		MUIA_Listview_List, (ULONG)*float_text,
		MUIA_Listview_Input, FALSE,
		MUIA_FixWidthTxt, (ULONG)"0123456789012345678901234567890123456789012345678901234567890123456789",
		TAG_END);
	/* an invisible, zero-width spacer gives the page a comfortable height */
	return MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Spacing, 0,
		MUIA_Group_Child, (ULONG)list,
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Rectangle, MUIA_FixWidth, 0, MUIA_FixHeight, 200, TAG_END),
		TAG_END);
}

static Object *line(const char *contents)
{
	return MUI_NewObject(MUIC_Text, TextFrame, MUIA_Text_Contents, (ULONG)contents,
		MUIA_Text_SetMin, FALSE, TAG_END);
}

/* The display page: what is usable follows the kind; the text shows the screen mode */
static void disp_sync(void)
{
	display_info(&as.display, dmode, sizeof(dmode));
	strcpy(hint, display_hint(&as.display));
	SetAttrs(c_dsize, MUIA_Disabled, as.display.kind != DISP_WINDOW, TAG_END);
	SetAttrs(c_dcol, MUIA_Cycle_Active, as.display.colours, MUIA_Disabled, as.display.kind == DISP_OTHER, TAG_END);
	SetAttrs(b_dpick, MUIA_Disabled, as.display.kind != DISP_SCREEN, TAG_END);
	SetAttrs(t_dmode, MUIA_Text_Contents, (ULONG)"", TAG_END);	/* MUI keeps the pointer: change it to make it redraw */
	SetAttrs(t_dmode, MUIA_Text_Contents, (ULONG)dmode, TAG_END);
	SetAttrs(t_hint, MUIA_Text_Contents, (ULONG)"", TAG_END);
	SetAttrs(t_hint, MUIA_Text_Contents, (ULONG)hint, TAG_END);
}

static void *intui_window(void)
{
	ULONG w = 0;
	GetAttr(MUIA_Window_Window, win, &w);
	return (void *)w;
}

static void say(const char *message)
{
	char w[1200];
	text_wrap(message, w, sizeof(w), 64);
	MUI_Request(app, win, 0, "Amitosh", "*_OK", "%s", (ULONG)w);
}

static void get_string(Object *o, char *out)
{
	char *p = NULL;
	GetAttr(MUIA_String_Contents, o, (ULONG *)&p);
	strncpy(out, p ? p : "", PATHLEN - 1);
	out[PATHLEN - 1] = 0;
}

static void get_name(Object *o, char *out)
{
	char *p = NULL;
	GetAttr(MUIA_String_Contents, o, (ULONG *)&p);
	strncpy(out, p ? p : "", CONFIG_NAME - 1);
	out[CONFIG_NAME - 1] = 0;
}

static ULONG get_active(Object *o, ULONG attr)
{
	ULONG v = 0;
	GetAttr(attr, o, &v);
	return v;
}

static void fill_roms(Object *list)
{
	int i;
	SetAttrs(list, MUIA_List_Quiet, TRUE, TAG_END);
	DoMethod(list, MUIM_List_Clear);
	for (i = 0; i < as.rom_count; i++)
		DoMethod(list, MUIM_List_InsertSingle, (ULONG)as.rom_line[i], MUIV_List_Insert_Bottom);
	SetAttrs(list, MUIA_List_Quiet, FALSE,
		MUIA_List_Active, as.rom_sel >= 0 ? as.rom_sel : MUIV_List_Active_Off, TAG_END);
}

int assistant_mui(struct settings *s, save_func save)
{
	static char title[80], intro[1024], intro_rom[512], intro_disk[128], intro_disp[128],
		intro_sys[128], summary[2048];
	Object *pages, *t_title, *l_roms, *v_roms, *s_other, *p_other, *t_verdict, *b_prepare;
	Object *r_mode, *g_existing, *g_new, *s_existing, *p_existing, *s_new, *p_new, *c_size, *s_inst, *p_inst;
	Object *c_memory, *t_memhint, *k_sound, *c_ether, *t_ethhint;
	Object *f_summary, *f_intro, *v_intro, *v_summary, *v_page2, *v_page3, *v_page4, *v_page5;
	Object *s_name, *g_name;
	Object *b_back, *b_next, *b_cancel, *b_finish, *b_start, *buttons, *g_progress;
	ULONG signals = 0;
	LONG id;
	int result = -1, page = AS_WELCOME, last_mode = -1;
	char last_other[PATHLEN];
	int ether_long = 0;

	if (!(MUIMasterBase = OpenLibrary((STRPTR)MUIMASTER_NAME, 19)))
		return AS_UNAVAILABLE;

	assistant_init(&as, s);
	last_other[0] = 0;

	assistant_text(&as, AS_WELCOME, intro, sizeof(intro));
	assistant_text(&as, AS_ROM, intro_rom, sizeof(intro_rom));
	assistant_text(&as, AS_DISK, intro_disk, sizeof(intro_disk));
	assistant_text(&as, AS_DISPLAY, intro_disp, sizeof(intro_disp));
	assistant_text(&as, AS_SYSTEM, intro_sys, sizeof(intro_sys));
	assistant_rom_verdict(&as, verdict, sizeof(verdict));
	strcpy(hint, display_hint(&as.display));
	display_info(&as.display, dmode, sizeof(dmode));
	strcpy(hint2, ether_hint(as.ether));
	assistant_memory_hint(&as, memhint, sizeof(memhint));
	summary[0] = 0;
	sprintf(title, "Step 1 of %ld: %s", (long)AS_PAGES, assistant_title(AS_WELCOME));

	t_title = MUI_NewObject(MUIC_Text, MUIA_Text_PreParse, (ULONG)"\033c\033b",
		MUIA_Text_Contents, (ULONG)title, TAG_END);

	g_progress = MUI_NewObject(MUIC_Gauge, GaugeFrame, MUIA_Gauge_Horiz, TRUE,
		MUIA_Gauge_Max, AS_PAGES, MUIA_Gauge_Current, 1, MUIA_Gauge_Divide, 1,
		MUIA_FixHeight, 8, TAG_END);

	/* page 1: welcome */
	b_prepare = button("What is _Prepare Amitosh?", 'p', "How to free the lowest Chip RAM that the Mac needs");
	v_intro = text_block(&f_intro, intro);

	/* page 2: ROM */
	l_roms = MUI_NewObject(MUIC_List,
		InputListFrame,
		MUIA_List_ConstructHook, (ULONG)MUIV_List_ConstructHook_String,
		MUIA_List_DestructHook, (ULONG)MUIV_List_DestructHook_String,
		TAG_END);
	v_roms = MUI_NewObject(MUIC_Listview,
		MUIA_Listview_List, (ULONG)l_roms,
		MUIA_CycleChain, 1,
		MUIA_ShortHelp, (ULONG)"Mac ROM files found on your Amiga. Click one to use it",
		TAG_END);
	p_other = path_field(&s_other, "", "Choose a ROM file that is not in the list", 0, 0);
	t_verdict = line(verdict);

	/* page 3: disk */
	r_mode = MUI_NewObject(MUIC_Radio,
		MUIA_Radio_Entries, (ULONG)disk_mode_labels,
		MUIA_Radio_Active, as.disk_mode,
		MUIA_CycleChain, 1,
		TAG_END);
	p_existing = path_field(&s_existing, as.disk_existing, "A disk image file with Mac OS on it", 0, 0);
	p_new = path_field(&s_new, as.disk_new, "Name of the new disk file. It is made when you finish", 0, 1);
	c_size = cycle(disk_size_labels, as.new_size, "Size of the new disk");
	p_inst = path_field(&s_inst, as.installer, "Optional: a Mac OS installer CD or disk image", 0, 0);
	g_existing = MUI_NewObject(MUIC_Group, GroupFrameT("Existing disk"), MUIA_Group_Columns, 2,
		MUIA_Group_Child, (ULONG)Label2("Disk image"), MUIA_Group_Child, (ULONG)p_existing,
		TAG_END);
	g_new = MUI_NewObject(MUIC_Group, GroupFrameT("New disk"), MUIA_Group_Columns, 2,
		MUIA_Group_Child, (ULONG)Label2("File name"), MUIA_Group_Child, (ULONG)p_new,
		MUIA_Group_Child, (ULONG)Label1("Size"), MUIA_Group_Child, (ULONG)c_size,
		TAG_END);

	/* page 4: display */
	c_dkind = cycle(display_kind_labels, as.display.kind, "Where Mac OS appears: in a window on Workbench, or on a screen of its own on your graphics card");
	c_dsize = cycle(display_size_labels, as.display.size, "The size of the window, in Mac pixels");
	c_dcol = cycle(display_colour_labels, as.display.colours, "How many colours the Mac shows");
	b_dpick = button("Choose screen _mode...", 'm', "Opens the system's screen mode requester, with your graphics card modes only");
	t_dmode = line(dmode);
	t_hint = line(hint);

	/* page 5: memory, sound, network */
	c_memory = cycle(memory_labels, as.memory, "Memory given to the Macintosh");
	t_memhint = line(memhint);
	k_sound = MUI_MakeObject(MUIO_Checkmark, (ULONG)"Sound");
	SetAttrs(k_sound, MUIA_Selected, as.sound, MUIA_CycleChain, 1,
		MUIA_ShortHelp, (ULONG)"Play Mac sound through AHI", TAG_END);
	ether_long = pick_is_list(ether_count());
	c_ether = ether_long ? ether_button("Choose the network card the Mac should use (opens a list)") :
		cycle(ether_labels, as.ether, "Choose the network card the Mac should use");
	t_ethhint = line(hint2);

	/* page 6: summary */
	s_name = MUI_NewObject(MUIC_String,
		StringFrame,
		MUIA_String_Contents, (ULONG)as.config,
		MUIA_String_MaxLen, CONFIG_NAME,
		MUIA_CycleChain, 1,
		MUIA_ShortHelp, (ULONG)"A name for this setup. Letters, digits, spaces, - and _. "
			"Keep Default to replace the Default setup",
		TAG_END);
	g_name = MUI_NewObject(MUIC_Group, MUIA_Group_Columns, 2,
		MUIA_Group_Child, (ULONG)Label2("Name this setup"), MUIA_Group_Child, (ULONG)s_name,
		TAG_END);
	v_summary = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)text_block(&f_summary, summary),
		MUIA_Group_Child, (ULONG)g_name,
		TAG_END);

	v_page2 = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)line(intro_rom),
		MUIA_Group_Child, (ULONG)v_roms,
		MUIA_Group_Child, (ULONG)t_verdict,
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group, MUIA_Group_Columns, 2,
			MUIA_Group_Child, (ULONG)Label2("Other ROM file"), MUIA_Group_Child, (ULONG)p_other,
			TAG_END),
		TAG_END);
	v_page3 = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)line(intro_disk),
		MUIA_Group_Child, (ULONG)r_mode,
		MUIA_Group_Child, (ULONG)g_existing,
		MUIA_Group_Child, (ULONG)g_new,
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group, GroupFrameT("Installer (optional)"), MUIA_Group_Columns, 2,
			MUIA_Group_Child, (ULONG)Label2("CD or image"), MUIA_Group_Child, (ULONG)p_inst,
			TAG_END),
		TAG_END);
	v_page4 = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)line(intro_disp),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group, MUIA_Group_Columns, 2,
			MUIA_Group_Child, (ULONG)Label1("Display"), MUIA_Group_Child, (ULONG)c_dkind,
			MUIA_Group_Child, (ULONG)Label1("Window size"), MUIA_Group_Child, (ULONG)c_dsize,
			MUIA_Group_Child, (ULONG)Label1("Colours"), MUIA_Group_Child, (ULONG)c_dcol,
			MUIA_Group_Child, (ULONG)b_dpick, MUIA_Group_Child, (ULONG)t_dmode,
			TAG_END),
		MUIA_Group_Child, (ULONG)t_hint,
		MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_VSpace, 0),
		TAG_END);
	v_page5 = MUI_NewObject(MUIC_Group,
		MUIA_Group_Child, (ULONG)line(intro_sys),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group, GroupFrameT("Memory"), MUIA_Group_Columns, 2,
			MUIA_Group_Child, (ULONG)Label1("Memory"), MUIA_Group_Child, (ULONG)c_memory,
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)t_memhint,
			TAG_END),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group, GroupFrameT("Sound"), MUIA_Group_Horiz, TRUE,
			MUIA_Group_Child, (ULONG)k_sound,
			MUIA_Group_Child, (ULONG)Label1("Play Mac sound"),
			MUIA_Group_Child, (ULONG)MUI_MakeObject(MUIO_HSpace, 0),
			TAG_END),
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group, GroupFrameT("Network"), MUIA_Group_Columns, 2,
			MUIA_Group_Child, (ULONG)Label1("Network"), MUIA_Group_Child, (ULONG)c_ether,
			MUIA_Group_Child, (ULONG)Label2(""), MUIA_Group_Child, (ULONG)t_ethhint,
			TAG_END),
		TAG_END);

	pages = MUI_NewObject(MUIC_Group, MUIA_Group_PageMode, TRUE,
		MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Group,
			MUIA_Group_Child, (ULONG)v_intro,
			MUIA_Group_Child, (ULONG)b_prepare,
			TAG_END),
		MUIA_Group_Child, (ULONG)v_page2,
		MUIA_Group_Child, (ULONG)v_page3,
		MUIA_Group_Child, (ULONG)v_page4,
		MUIA_Group_Child, (ULONG)v_page5,
		MUIA_Group_Child, (ULONG)v_summary,
		TAG_END);

	b_back = button("_Back", 'b', "Go to the previous step");
	b_next = button("_Next", 'n', "Go to the next step");
	b_cancel = button("_Cancel", 'c', "Leave the assistant without changing anything");
	b_finish = button("Save and _finish", 'f', "Save the choices and open the settings window");
	b_start = button("_Start Amitosh now", 's', "Save the choices and start the Mac");
	buttons = MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_SameSize, TRUE,
		MUIA_Group_Child, (ULONG)b_back,
		MUIA_Group_Child, (ULONG)b_cancel,
		MUIA_Group_Child, (ULONG)b_next,
		MUIA_Group_Child, (ULONG)b_finish,
		MUIA_Group_Child, (ULONG)b_start,
		TAG_END);

	win = MUI_NewObject(MUIC_Window,
		MUIA_Window_Title, (ULONG)"Amitosh - first-boot assistant",
		MUIA_Window_ID, MAKE_ID('A','S','S','T'),
		MUIA_Window_Width, MUIV_Window_Width_Screen(45),
		MUIA_Window_Height, MUIV_Window_Height_Screen(50),
		MUIA_Window_RootObject, (ULONG)MUI_NewObject(MUIC_Group,
			MUIA_Group_Child, (ULONG)t_title,
			MUIA_Group_Child, (ULONG)g_progress,
			MUIA_Group_Child, (ULONG)pages,
			MUIA_Group_Child, (ULONG)buttons,
			TAG_END),
		TAG_END);

	app = MUI_NewObject(MUIC_Application,
		MUIA_Application_Title, (ULONG)"Amitosh",
		MUIA_Application_Author, (ULONG)"Thomas Luebker",
		MUIA_Application_Copyright, (ULONG)"GNU GPL; based on Basilisk II and ShapeShifter by Christian Bauer",
		MUIA_Application_Description, (ULONG)"Macintosh 68k for AmigaOS",
		MUIA_Application_Base, (ULONG)"AMITOSH",
		MUIA_Application_Window, (ULONG)win,
		TAG_END);
	if (!app) {
		CloseLibrary(MUIMasterBase);
		return AS_UNAVAILABLE;
	}

#define PRESSED(o, ident) DoMethod(o, MUIM_Notify, MUIA_Pressed, FALSE, \
		(ULONG)app, 2, MUIM_Application_ReturnID, ident)
#define CHANGED(o, attr, ident) DoMethod(o, MUIM_Notify, attr, MUIV_EveryTime, \
		(ULONG)app, 2, MUIM_Application_ReturnID, ident)
	DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
		(ULONG)app, 2, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
	PRESSED(b_cancel, MUIV_Application_ReturnID_Quit);
	PRESSED(b_back, ID_BACK);
	PRESSED(b_next, ID_NEXT);
	PRESSED(b_finish, ID_FINISH);
	PRESSED(b_start, ID_START);
	PRESSED(b_prepare, ID_PREPARE);
	CHANGED(l_roms, MUIA_List_Active, ID_ROMSEL);
	CHANGED(s_other, MUIA_String_Contents, ID_ROMSTR);
	CHANGED(r_mode, MUIA_Radio_Active, ID_MODE);
	CHANGED(c_dkind, MUIA_Cycle_Active, ID_DISPLAY);
	CHANGED(c_dcol, MUIA_Cycle_Active, ID_DCOL);
	PRESSED(b_dpick, ID_DPICK);
	CHANGED(c_memory, MUIA_Cycle_Active, ID_MEMORY);
	if (ether_long)
		PRESSED(c_ether, ID_ETHER);
	else
		CHANGED(c_ether, MUIA_Cycle_Active, ID_ETHER);

	SetAttrs(b_prepare, MUIA_ShowMe, !as.low_memory, TAG_END);
	SetAttrs(g_name, MUIA_ShowMe, as.ask_name, TAG_END);
	SetAttrs(b_back, MUIA_Disabled, TRUE, TAG_END);
	SetAttrs(b_finish, MUIA_ShowMe, FALSE, TAG_END);
	SetAttrs(b_start, MUIA_ShowMe, FALSE, TAG_END);
	fill_roms(l_roms);
	disp_sync();
	SetAttrs(win, MUIA_Window_Open, TRUE, TAG_END);
	{	/* the window did not open (no screen, no memory): without this the loop waits on a window nobody can see */
		ULONG is_open = 0;
		GetAttr(MUIA_Window_Open, win, &is_open);
		if (!is_open) {
			MUI_DisposeObject(app);
			CloseLibrary(MUIMasterBase);
			return AS_UNAVAILABLE;
		}
	}

	while (result < 0) {
		int go = page;
		id = DoMethod(app, MUIM_Application_NewInput, (ULONG)&signals);

		/* what the user typed or picked so far */
		get_string(s_existing, as.disk_existing);
		get_string(s_new, as.disk_new);
		get_string(s_inst, as.installer);
		get_name(s_name, as.config);
		as.new_size = get_active(c_size, MUIA_Cycle_Active);
		as.disk_mode = get_active(r_mode, MUIA_Radio_Active);
		as.display.size = get_active(c_dsize, MUIA_Cycle_Active);
		as.display.colours = get_active(c_dcol, MUIA_Cycle_Active);
		as.memory = get_active(c_memory, MUIA_Cycle_Active);
		if (!ether_long)
			as.ether = get_active(c_ether, MUIA_Cycle_Active);
		as.sound = get_active(k_sound, MUIA_Selected) != 0;

		if (as.disk_mode != last_mode) {		/* only the chosen way is usable */
			last_mode = as.disk_mode;
			SetAttrs(g_existing, MUIA_Disabled, as.disk_mode != DISK_EXISTING, TAG_END);
			SetAttrs(g_new, MUIA_Disabled, as.disk_mode != DISK_NEW, TAG_END);
		}

		switch (id) {
			case MUIV_Application_ReturnID_Quit:
				result = AS_CANCEL;
				break;
			case ID_PREPARE:
				say(assistant_prepare_help());
				break;
			case ID_ROMSEL: {
				LONG sel = get_active(l_roms, MUIA_List_Active);
				if (sel >= 0 && sel < as.rom_count) {
					assistant_rom_select(&as, sel);
					assistant_rom_verdict(&as, verdict, sizeof(verdict));
					SetAttrs(t_verdict, MUIA_Text_Contents, (ULONG)verdict, TAG_END);
				}
				break;
			}
			case ID_ROMSTR: {
				char path[PATHLEN];
				get_string(s_other, path);
				if (path[0] && strcmp(path, last_other) != 0 && assistant_is_file(path)) {
					strcpy(last_other, path);
					assistant_rom_add(&as, path);
					fill_roms(l_roms);
					assistant_rom_verdict(&as, verdict, sizeof(verdict));
					SetAttrs(t_verdict, MUIA_Text_Contents, (ULONG)verdict, TAG_END);
				}
				break;
			}
			case ID_DISPLAY:
				assistant_display_kind(&as, get_active(c_dkind, MUIA_Cycle_Active));
				disp_sync();
				break;
			case ID_DCOL:
				disp_sync();
				break;
			case ID_DPICK: {
				unsigned long mode = as.display.mode_id;
				SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);
				if (display_pick_mode(intui_window(), &mode))
					as.display.mode_id = mode;
				SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
				disp_sync();
				break;
			}
			case ID_ETHER:
				if (ether_long) {
					int k;
					SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);
					k = ask_choice(intui_window(), "Network card", ether_labels, ether_count(), as.ether);
					SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
					if (k >= 0)
						as.ether = k;
					ether_button_text();
					SetAttrs(c_ether, MUIA_Text_Contents, (ULONG)"", TAG_END);	/* MUI keeps the pointer */
					SetAttrs(c_ether, MUIA_Text_Contents, (ULONG)ether_text, TAG_END);
				}
				strcpy(hint2, ether_hint(as.ether));
				SetAttrs(t_ethhint, MUIA_Text_Contents, (ULONG)hint2, TAG_END);
				break;
			case ID_BACK:
				if (page > 0)
					go = page - 1;
				break;
			case ID_NEXT: {
				const char *why = assistant_check(&as, page);
				if (why)
					say(why);
				else if (page < AS_PAGES - 1)
					go = page + 1;
				break;
			}
			case ID_FINISH:
			case ID_START: {
				const char *why;
				SetAttrs(app, MUIA_Application_Sleep, TRUE, TAG_END);		/* creating a disk takes a while */
				why = assistant_finish(&as, s, save, id == ID_START);
				SetAttrs(app, MUIA_Application_Sleep, FALSE, TAG_END);
				if (why)
					say(why);
				else
					result = id == ID_START ? AS_STARTED : AS_FINISHED;
				break;
			}
		}

		if (go != page && result < 0) {
			page = go;
			if (page == AS_SUMMARY) {
				assistant_text(&as, AS_SUMMARY, summary, sizeof(summary));
				SetAttrs(f_summary, MUIA_Floattext_Text, (ULONG)summary, TAG_END);
			}
			sprintf(title, "Step %ld of %ld: %s", (long)(page + 1), (long)AS_PAGES, assistant_title(page));
			SetAttrs(t_title, MUIA_Text_Contents, (ULONG)title, TAG_END);
			SetAttrs(g_progress, MUIA_Gauge_Current, page + 1, TAG_END);
			SetAttrs(pages, MUIA_Group_ActivePage, page, TAG_END);
			SetAttrs(b_back, MUIA_Disabled, page == 0, TAG_END);
			SetAttrs(b_next, MUIA_ShowMe, page < AS_PAGES - 1, TAG_END);
			SetAttrs(b_finish, MUIA_ShowMe, page == AS_SUMMARY, TAG_END);
			SetAttrs(b_start, MUIA_ShowMe, page == AS_SUMMARY, TAG_END);
		}
		if (result < 0 && signals) {
			signals = Wait(signals | SIGBREAKF_CTRL_C);
			if (signals & SIGBREAKF_CTRL_C)
				result = AS_CANCEL;
		}
	}

	SetAttrs(win, MUIA_Window_Open, FALSE, TAG_END);
	MUI_DisposeObject(app);
	CloseLibrary(MUIMasterBase);
	return result;
}
