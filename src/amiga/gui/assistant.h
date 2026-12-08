/*
 *  assistant.h - the first-boot assistant: what both toolkits share
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  PARITY RULE: gui_assistant_mui.c and gui_assistant_gadtools.c show the same
 *  six pages with the same choices. Everything that is not drawing lives here:
 *  the page texts, the ROM list, the recommendations, the checks before Next and
 *  the final settings. No toolkit code in assistant.c.
 */
#ifndef AMITOSH_ASSISTANT_H
#define AMITOSH_ASSISTANT_H

#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { AS_WELCOME = 0, AS_ROM, AS_DISK, AS_DISPLAY, AS_SYSTEM, AS_SUMMARY, AS_PAGES };

/* What an assistant window returns */
enum {
	AS_CANCEL = 0,		/* closed or cancelled; nothing was changed */
	AS_FINISHED,		/* "Save and finish": settings saved, show the settings window */
	AS_STARTED,			/* "Start Amitosh now": settings saved, start the Mac */
	AS_UNAVAILABLE		/* the toolkit could not open a window */
};

#define MAX_ROMS 16
#define AS_LINE (PATHLEN + 40)

/* How the Mac OS disk is chosen on page 3 */
enum { DISK_EXISTING = 0, DISK_NEW };

struct assistant {
	struct settings orig;		/* what the settings were when the assistant opened */
	int  fresh;					/* 1 = the settings were still the defaults (no usable ROM) */
	int  low_memory;			/* low_memory_ready() when opened */

	/* page 2: ROM */
	char rom_path[MAX_ROMS][PATHLEN];
	char rom_line[MAX_ROMS][AS_LINE];	/* list line: shortened path, "(not usable)" */
	int  rom_count;
	int  rom_sel;				/* index into rom_path, -1 = none */

	/* page 3: disk */
	int  disk_mode;
	char disk_existing[PATHLEN];	/* DISK_EXISTING: image or device */
	char disk_new[PATHLEN];			/* DISK_NEW: file to create */
	int  new_size;					/* index into disk_sizes */
	char installer[PATHLEN];		/* optional CD or installer image */
	char created[PATHLEN];			/* disk file this assistant already created */

	/* page 4, 5: display, memory, sound, network */
	struct display display;		/* window or own screen, size, colours, screen mode */
	int  memory, memory_suggested;
	int  sound;
	int  ether;
	char shared[PATHLEN];			/* the Mac's shared folder (pref extfs): kept if set, else "*"
									   (all Amiga drives, with Amitosh Control in the root) */
	unsigned long fast_free;		/* free Fast RAM in bytes, for the hint */

	/* page 6: the name of this setup. Asked for only when the Default configuration
	   already has a usable ROM, so a second setup does not overwrite the first */
	int  ask_name;
	char config[CONFIG_NAME];		/* the name typed; "Default" unless the user changes it */
};

/* The two ways to get a Mac OS disk, as page 3 words them (both toolkits) */
extern const char *const disk_mode_labels[3];

/* Memory suggestion: about a quarter of the free Fast RAM, rounded down to one of
   the choices (ascending, in MB), never below the first one (8 MB). Pure function. */
static inline int memory_suggest(unsigned long free_bytes, const int *sizes_mb, int count)
{
	unsigned long quarter_mb = (free_bytes / 4) / (1024UL * 1024UL);
	int i, pick = 0;
	for (i = 0; i < count; i++)
		if ((unsigned long)sizes_mb[i] <= quarter_mb)
			pick = i;
	return pick;
}

/* The shared folder the core's prefs start with: "*" (all Amiga drives) since 0.2.0, "WORK:" before.
   On a first run it is not a choice anybody made: the assistant offers all Amiga drives */
static inline int assistant_shared_is_builtin(const char *path)
{
	static const char w[] = "work:";
	int i;
	if (path[0] == '*' && path[1] == 0)
		return 1;
	for (i = 0; w[i]; i++) {
		char c = path[i];
		if (c >= 'A' && c <= 'Z')
			c += 'a' - 'A';
		if (c != w[i])
			return 0;
	}
	return path[i] == 0;
}

/* The shared folder as the windows word it: "*" is "all Amiga drives" */
static inline const char *shared_label(const char *path)
{
	return (path[0] == '*' && path[1] == 0) ? "all Amiga drives" : path;
}

/* Set up from the current settings: scans for ROMs, lists displays and network
   cards (displays_init, ether_init) and picks the recommended choices */
void assistant_init(struct assistant *a, const struct settings *s);

/* Page 2 */
void assistant_rom_select(struct assistant *a, int index);
int  assistant_rom_add(struct assistant *a, const char *path);	/* adds on top and selects; index */
void assistant_rom_verdict(const struct assistant *a, char *out, int outlen);

/* Page 3 */
void assistant_disk_new_name(struct assistant *a);	/* default file name if empty */

/* Page 4 and 5: the recommended display (a window, 640 x 480, thousands of colours: works on
   every machine), plain-words hints */
void display_recommend(struct display *d);
const char *display_hint(const struct display *d);
const char *ether_hint(int index);
void assistant_memory_hint(const struct assistant *a, char *out, int outlen);
/* One line for the summary, e.g. "Window on Workbench, 640 x 480, thousands of colours" */
void assistant_display_summary(const struct assistant *a, char *out, int outlen);
/* The kind cycle of page 4 changed (DISP_WINDOW, DISP_SCREEN) */
void assistant_display_kind(struct assistant *a, int kind);

/* Page texts: lines separated by \n, each short enough for a 56 column list */
const char *assistant_title(int page);
void assistant_text(const struct assistant *a, int page, char *out, int outlen);
const char *assistant_prepare_help(void);

/* NULL if the user may leave this page with Next, else what is missing */
const char *assistant_check(const struct assistant *a, int page);

/* The settings these choices make (pure: no files are touched) */
void assistant_build(const struct assistant *a, struct settings *out);
/* Create the new disk if asked for, then put the settings into *out. Returns
   NULL on success or a message (nothing changed in *out then) */
const char *assistant_apply(struct assistant *a, struct settings *out);
/* "Save and finish" (start = 0) or "Start Amitosh now" (start = 1): apply, check, put the
   result into *s and call save(s). NULL = done, else a message to show and stay on the page */
const char *assistant_finish(struct assistant *a, struct settings *s, save_func save, int start);
/* 1 if path names an existing file (not a drawer) */
int  assistant_is_file(const char *path);

/* The two windows. Both return AS_CANCEL, AS_FINISHED, AS_STARTED or AS_UNAVAILABLE.
   *s is changed only on AS_FINISHED and AS_STARTED */
int assistant_mui(struct settings *s, save_func save);
int assistant_gadtools(struct settings *s, save_func save);

#ifdef __cplusplus
}
#endif
#endif
