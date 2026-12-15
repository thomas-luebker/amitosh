/*
 *  settings.h - the settings both preference windows edit
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  PARITY RULE: gui_mui.c and gui_gadtools.c offer the same settings. A new
 *  setting goes into this structure and into both windows in one change.
 */
#ifndef AMITOSH_SETTINGS_H
#define AMITOSH_SETTINGS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "config.h"
#include "soundpref.h"
#include "displaypref.h"

#define PATHLEN 256
#define MEM_CHOICES 6
#define SIZE_CHOICES 5
#define MAX_DISKS 8
#define MAX_ETHERS 24

/* The sound choice. Paula (the Amiga's own audio hardware) is the default; AHI drives
   real sound cards (Toccata, Prelude, Sound Blaster, ZZ9000, AmiGUS, SAGA, ...) */
enum { SOUND_OFF = 0, SOUND_PAULA, SOUND_AHI };

struct settings {
	char rom[PATHLEN];
	char disks[MAX_DISKS][PATHLEN];	/* disks[0] is the startup disk */
	int  disk_count;
	char floppy[PATHLEN];
	char shared[PATHLEN];
	char ether[PATHLEN];		/* SANA-II "device/unit", empty = no network */
	char screen[32];			/* "win/640/480", "win/800/600/16" or "scr/50051000/16"; see displaypref.h */
	int  memory_mb;
	int  sound;			/* SOUND_OFF, SOUND_PAULA or SOUND_AHI (prefs: nosound, and sound = "ahi[/<hex id>]") */
	unsigned long ahi_id;		/* with SOUND_AHI: the AHI audio mode ID, 0 = the default mode of the AHI preferences */
	int  agent;			/* host channel for the Mac-side Amitosh Control application (pref "agent") */
	int  modeswitch;		/* the Mac may change colour depth and window size (pref "modeswitch") */
	int  idlewait;			/* sleep while the Mac is idle (pref "idlesleep", on by default; was "idlewait") */
	int  remote;			/* remote control from the Amiga side (pref "remote", needs agent) */
	int  clipboard;			/* text clipboard shared with the Amiga (pref "clipboard") */
	int  appdrop;			/* files and images dropped on the Mac window (pref "appdrop") */
	int  scale2x;			/* a window shows a small Mac size twice as large (pref "scale2x") */
	int  wheel;			/* the mouse wheel scrolls Mac windows (pref "wheel") */
	char config[CONFIG_NAME];	/* the active configuration, "Default" = ENVARC:Amitosh_prefs */
	int  fresh;			/* nothing was saved before: the ROM in rom[] was only found, not chosen (first-boot assistant uses its recommended defaults) */
};

/* What a window returns */
enum { GUI_QUIT = 0, GUI_START, GUI_UNAVAILABLE, GUI_ASSISTANT };	/* GUI_ASSISTANT: the user asked for the first-boot assistant */
typedef void (*save_func)(const struct settings *);

int gui_mui(struct settings *s, save_func save);
int gui_gadtools(struct settings *s, save_func save);

/* Choices shared by both windows */
extern const int memory_sizes[MEM_CHOICES];
extern const char *memory_labels[MEM_CHOICES + 1];
extern const int disk_sizes[SIZE_CHOICES];
extern const char *disk_size_labels[SIZE_CHOICES + 1];
/* Off, Paula (Amiga hardware), AHI (sound card): indexes are SOUND_OFF, SOUND_PAULA, SOUND_AHI */
extern const char *sound_labels[4];
/* The words under the sound choice, and the AHI mode line: what the windows show.
   Text for the AHI mode line when AHI is not installed is AHI_MISSING_TEXT */
#define AHI_MISSING_TEXT "AHI is not installed (ahi.device not found). Paula will play the sound."


/* Network card choices: "None", the SANA-II drivers in DEVS:Networks,
   uaenet.device, and a current setting we do not list. The pref value is
   what ether_amiga.cpp expects: "Networks/X.device/0" or "uaenet.device/0" */
extern const char *ether_labels[MAX_ETHERS + 1];
void ether_init(const char *current);
int  ether_count(void);		/* entries in ether_labels */
int  ether_index(const char *ether);
void ether_value(int index, char *out);

/* The Display setting (displaypref.h is the pure part: display_parse, display_format).
   display_rtg_available: a graphics card driver is installed. display_default_mode: a
   graphics card mode to start "Own screen" with (DISP_NO_MODE if none). display_info:
   the text line under the display choice. display_pick_mode: the system's screen mode
   requester, graphics card modes only, on the given window (may be NULL), starting at
   *mode_id; 1 = a mode was chosen and *mode_id holds it */
int  display_rtg_available(void);
unsigned long display_default_mode(void);
void display_info(const struct display *d, char *out, int outlen);
int  display_pick_mode(void *window, unsigned long *mode_id);
int  memory_index(int mb);

/* AHI (ahi.device, ahipick.c). ahi_installed: DEVS:ahi.device is there (nothing is opened).
   ahi_pick shows AHI's own audio mode requester on the given Intuition window (may be NULL),
   starting at *id; 1 = a mode was chosen and *id holds it. ahi_mode_label writes the mode's
   name for a text field; id 0 is "Default mode (AHI preferences)". */
int  ahi_installed(void);
int  ahi_pick(void *window, unsigned long *id);
void ahi_mode_label(unsigned long id, char *out, int outlen);
/* NULL = the AHI mode (0 = AHI's default mode) can be used; else why not, in plain words
   ("AHI has no audio mode ...", "... this Amiga has no ZZ9000AX"). Opens ahi.device for
   the moment unless AHIBase is set; never allocates the hardware (soundpref.h,
   ahi_driver_hardware). The mode requester of ahi_pick lists only modes that pass */
const char *ahi_mode_problem(unsigned long id);
/* One line of plain words about a ROM file; returns 1 if it can be used */
int  rom_verdict(const char *path, char *out, int outlen);
/* Look for a usable ROM (see rom_scan). 1 = found */
int  find_rom(char *out, int outlen);
/* Collect ROM candidates into paths[0..max-1]: files of 512 KB, 1 MB or 2 MB, and files
   with the usual ShapeShifter/Basilisk ROM names, in the program drawer, Data:, Work:
   and SYS: (top level) and their "ROMs" and "Mac" drawers. Returns how many.
   Candidates are not judged: ask rom_verdict */
int  rom_scan(char paths[][PATHLEN], int max);
/* Create an empty disk image; Mac OS offers to initialize it. 1 = done */
int  create_disk(const char *path, int mb, char *err, int errlen);
int  low_memory_ready(void);
/* The drawer the Mac can share out of the box: the "Shared" drawer next to this program
   (PROGDIR:Shared, or PROGDIR:/Shared when the program is the build in CPU/). Writes its
   full path to out; 1 = it exists. It holds the Mac helper "Amitosh Control" (docs/MACAGENT.md) */
int  shared_default(char *out, int outlen);

/* The disk list, shared by both windows. Indexes are 0 based; index 0 boots */
int  disk_add(struct settings *s, const char *path);		/* 1 = added */
void disk_remove(struct settings *s, int index);
int  disk_move_up(struct settings *s, int index);			/* returns the new index */
/* "path (500 MB)" or "path (not found)" for a list line */
void disk_label(const char *path, char *out, int outlen);
/* ASL file requester on the given Intuition window (may be NULL).
   save = ask for a new file name. 1 = a path was chosen */
int  ask_file(void *window, const char *initial, int save, int drawers, char *out, int outlen);
/* Ask for a name, create a disk of the given size, add it. Returns a message
   to show: NULL if the user cancelled. *added = 1 on success */
const char *disk_new(void *window, struct settings *s, int mb, int *added);
/* NULL if Mac OS can be started with these settings, else the first hard problem
   (see precheck.h for the full list of problems and warnings) */
const char *start_problem(const struct settings *s);

/* A small modal window with one text field, on the given window's screen.
   inout holds the initial text and receives the result. 1 = OK was chosen */
int  ask_text(void *window, const char *title, const char *prompt, char *inout, int outlen);
/* A list requester (listview, OK / Cancel, double click, type-ahead) on the given window's screen:
   the replacement for a cycle gadget with more than PICK_CYCLE_MAX entries (picklist.h), which
   does not open on a small screen. labels[0..count-1], active = the entry selected at first.
   Returns the chosen index, or -1 when cancelled */
int  ask_choice(void *window, const char *title, const char **labels, int count, int active);
/* "text" with two buttons, yes and Cancel. 1 = yes */
int  ask_confirm(void *window, const char *text, const char *yes);

/* Configurations. Both windows show a Configuration cycle with New, Duplicate
   and Delete. config_apply is implemented by prefs_editor.cpp: it moves the prefs
   and *s to another configuration and returns NULL, or a message. */
enum { CFG_SWITCH, CFG_NEW, CFG_DUPLICATE, CFG_DELETE };
const char *config_apply(struct settings *s, int op, const char *name);

struct cfglist {
	char names[MAX_CONFIGS][CONFIG_NAME];
	const char *labels[MAX_CONFIGS + 1];
	int count;
};
/* Lists the configurations; returns the index of active (0 if not found) */
int  cfglist_init(struct cfglist *c, const char *active);
/* Each returns a message to show or NULL. *changed = 1: *s was replaced by
   another configuration, so the window must reload every field and rebuild the list */
const char *config_ui_switch(struct settings *s, const char *name, int *changed);
const char *config_ui_new(void *window, struct settings *s, int duplicate, int *changed);
const char *config_ui_delete(void *window, struct settings *s, int *changed);

#ifdef __cplusplus
}
#endif
#endif
