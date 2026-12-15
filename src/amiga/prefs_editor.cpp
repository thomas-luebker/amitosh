/*
 *  prefs_editor.cpp - connects the preference windows to the core's settings
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  MUI is used when it is installed, GadTools otherwise. The setting
 *  "gadtools true" forces the GadTools window.
 *
 *  The first-boot assistant runs first when there is no prefs file yet, no
 *  usable ROM, or "assistant true" (Shell word or tool type ASSISTANT). The
 *  settings window has a button that runs it again.
 */
#include <string.h>
#include <stdio.h>
#include <exec/types.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "sysdeps.h"
#include "prefs.h"
#include "prefs_editor.h"
#include "main.h"
#include "gui/settings.h"
#include "gui/assistant.h"
#include "gui/precheck.h"

extern bool PrefsIsFirstRun(void);		// prefs_amiga.cpp: no prefs file existed at start-up
extern bool PrefsLoadConfig(const char *name);		// prefs_amiga.cpp: configuration file -> prefs
extern void PrefsRememberConfig(const char *name);	// prefs_amiga.cpp: the Default files name the last one used

// While it is alive, DOS never opens an "insert volume X:" requester for this process; a path
// that names a volume which is not mounted just fails. A tester who types DH9:Mac.rom, or has
// an old "WORK:" in the prefs, must not be asked to insert a volume in an unknown window.
class NoRequesters {
	struct Process *me;
	APTR old;
public:
	NoRequesters() : me((struct Process *)FindTask(NULL)), old(me->pr_WindowPtr) { me->pr_WindowPtr = (APTR)-1; }
	~NoRequesters() { me->pr_WindowPtr = old; }
};

static bool gui_confirmed = false;		// a settings window ran the pre-start checks and Start was pressed

static void copy(char *out, const char *name, int index = 0)
{
	const char *s = PrefsFindString(name, index);
	strncpy(out, s ? s : "", PATHLEN - 1);
	out[PATHLEN - 1] = 0;
}

static void load(struct settings *s)
{
	memset(s, 0, sizeof(*s));
	copy(s->rom, "rom");
	while (s->disk_count < MAX_DISKS && PrefsFindString("disk", s->disk_count)) {
		copy(s->disks[s->disk_count], "disk", s->disk_count);
		s->disk_count++;
	}
	copy(s->floppy, "floppy");
	copy(s->shared, "extfs");
	copy(s->ether, "ether");
	const char *screen = PrefsFindString("screen");
	strncpy(s->screen, screen ? screen : "win/640/480", sizeof(s->screen) - 1);
	s->memory_mb = PrefsFindInt32("ramsize") >> 20;
	// nosound = Off; "sound ahi[/<id>]" = AHI; anything else (no item, "paula") = Paula
	s->sound = SOUND_PAULA;
	if (ahi_pref_parse(PrefsFindString("sound"), &s->ahi_id))
		s->sound = SOUND_AHI;
	if (PrefsFindBool("nosound"))
		s->sound = SOUND_OFF;
	s->agent = PrefsFindBool("agent");
	s->modeswitch = PrefsFindBool("modeswitch");
	s->idlewait = PrefsFindBool("idlesleep");	// on by default; "idlewait" is the old name (prefs_items.cpp)
	s->remote = PrefsFindBool("remote");
	s->clipboard = PrefsFindBool("clipboard");
	s->appdrop = PrefsFindBool("appdrop");
	s->wheel = PrefsFindBool("wheel");
	s->scale2x = PrefsFindBool("scale2x");
	const char *config = PrefsFindString("config");
	if (!config || !config_sanitize(config, s->config))
		strcpy(s->config, CONFIG_DEFAULT);
}

static void set_string(const char *name, const char *value)
{
	while (PrefsFindString(name))
		PrefsRemoveItem(name);
	if (value[0])
		PrefsAddString(name, value);
}

// Before 0.1.4 the default Mac model was 5 (IIci), and every saved prefs file carries it. The only ROMs
// Amitosh accepts (version 067C) are Quadra ROMs, and Mac OS 8 then refuses the disk ("This startup
// disk will not work on this Macintosh model"). Move such a file to the Quadra 900 default.
static void fix_old_model(void)
{
	if (PrefsFindInt32("modelid") == 5)
		PrefsReplaceInt32("modelid", 14);
}

static void apply(const struct settings *s)
{
	fix_old_model();
	// Rewrite the whole set of "disk" items, in list order (first = startup)
	while (PrefsFindString("disk"))
		PrefsRemoveItem("disk");
	for (int i = 0; i < s->disk_count; i++)
		if (s->disks[i][0])
			PrefsAddString("disk", s->disks[i]);

	set_string("rom", s->rom);
	set_string("floppy", s->floppy);
	set_string("extfs", s->shared);
	set_string("ether", s->ether);
	PrefsReplaceString("screen", s->screen);
	PrefsReplaceInt32("ramsize", s->memory_mb << 20);
	PrefsReplaceBool("nosound", s->sound == SOUND_OFF);
	if (s->sound == SOUND_AHI) {
		char mode[32];
		ahi_pref_value(s->ahi_id, mode, sizeof(mode));
		set_string("sound", mode);
	} else if (s->sound == SOUND_PAULA)
		set_string("sound", "");		// no item = Paula, the default
	// Off leaves the item alone, so the AHI mode is still there when sound is switched back on
	PrefsReplaceBool("agent", s->agent != 0);
	PrefsReplaceBool("modeswitch", s->modeswitch != 0);
	PrefsReplaceBool("idlesleep", s->idlewait != 0);
	PrefsRemoveItem("idlewait");		// the old name, ignored: every saved file had it false
	PrefsReplaceBool("remote", s->remote != 0);
	PrefsReplaceBool("clipboard", s->clipboard != 0);
	PrefsReplaceBool("appdrop", s->appdrop != 0);
	PrefsReplaceBool("wheel", s->wheel != 0);
	PrefsReplaceBool("scale2x", s->scale2x != 0);
	PrefsReplaceString("config", s->config[0] ? s->config : CONFIG_DEFAULT);
	PrefsReplaceBool("assistant", false);		// it has done its job
}

static void save(const struct settings *s)
{
	apply(s);
	SavePrefs();
}

// Move the prefs and *s to another configuration (see settings.h)
const char *config_apply(struct settings *s, int op, const char *name)
{
	char clean[CONFIG_NAME];
	struct settings t;

	if (!config_sanitize(name, clean))
		return "That name has no usable characters.";
	switch (op) {
		case CFG_SWITCH:
			if (!config_exists(clean) || !PrefsLoadConfig(clean))
				return "That configuration could not be read. Its file may have been removed.";
			load(s);
			PrefsRememberConfig(s->config);
			return NULL;
		case CFG_NEW:				// same hardware choices, no disks
		case CFG_DUPLICATE:			// an exact copy of what the window shows
			t = *s;
			if (op == CFG_NEW) {
				for (int i = 0; i < t.disk_count; i++)
					t.disks[i][0] = 0;
				t.disk_count = 0;
				t.floppy[0] = 0;
			}
			strcpy(t.config, clean);
			apply(&t);
			SavePrefs();
			if (!config_exists(clean))
				return "The configuration file could not be written to ENVARC:Amitosh.";
			*s = t;
			return NULL;
		case CFG_DELETE:
			if (config_is_default(clean))
				return "The Default configuration cannot be deleted.";
			if (!config_delete(clean))
				return "The configuration file could not be deleted.";
			PrefsLoadConfig(CONFIG_DEFAULT);
			load(s);
			PrefsRememberConfig(CONFIG_DEFAULT);
			return NULL;
	}
	return "Unknown operation.";
}

// Checks before the Mac starts (main calls this after the settings window). The window
// has done them already when Start was pressed; this catches a start without a window
// ("nogui true"), a window that could not open, and the assistant's Start button.
// Hard problems stop the start; warnings are shown and the start goes on.
bool PrefsPreStartCheck(void)
{
	static struct settings s;
	static struct problem list[MAX_PROBLEMS];
	static char text[2048];

	fix_old_model();

	// The shared folder ("extfs", "*" = all Amiga drives unless set) names a volume that may not exist on this
	// Amiga. The core would ask for it in a DOS requester when the Mac starts; leave it out instead.
	{
		const char *shared = PrefsFindString("extfs");
		if (shared && shared[0] && strcmp(shared, "*") != 0) {		// "*" = all Amiga drives, always there
			NoRequesters quiet;
			BPTR lock = Lock((STRPTR)shared, ACCESS_READ);
			if (lock)
				UnLock(lock);
			else {
				printf("The shared folder %s was not found; the Mac starts without it.\n", shared);
				while (PrefsFindString("extfs"))
					PrefsRemoveItem("extfs");
			}
		}
	}

	if (gui_confirmed)
		return true;
	load(&s);
	int n = precheck(&s, list, MAX_PROBLEMS);
	if (n == 0)
		return true;
	if (precheck_hard_count(list, n)) {
		precheck_text(list, n, 1, text, sizeof(text));
		printf("%s\n", text);
		ErrorAlert(text);
		return false;
	}
	precheck_text(list, n, 0, text, sizeof(text));
	printf("Warning: %s\n", text);
	WarningAlert(text);
	precheck_confirmed(list, n);		// the notes shown once were seen
	return true;
}

// MUI when installed, else GadTools
static int run_assistant(struct settings *s)
{
	int result = AS_UNAVAILABLE;
	if (!PrefsFindBool("gadtools"))
		result = assistant_mui(s, save);
	if (result == AS_UNAVAILABLE)
		result = assistant_gadtools(s, save);
	return result;
}

bool PrefsEditor(void)
{
	static struct settings s;
	char verdict[100];
	NoRequesters quiet;
	load(&s);
	if (!s.rom[0]) {
		s.fresh = 1;			// a ROM that is only found now does not make the settings "used"
		find_rom(s.rom, PATHLEN);
	}

	bool assistant = PrefsIsFirstRun() || PrefsFindBool("assistant") ||
		!rom_verdict(s.rom, verdict, sizeof(verdict));
	for (;;) {
		if (assistant) {
			assistant = false;
			int done = run_assistant(&s);
			s.fresh = 0;			// the next run starts from what is in *s now
			PrefsReplaceBool("assistant", false);	// asked for once per start
			if (done == AS_STARTED) {
				apply(&s);
				return true;
			}
			if (done == AS_UNAVAILABLE) {
				printf("Cannot open the assistant window; opening the settings.\n");
				WarningAlert("The first-boot assistant could not open its window (is the Workbench "
					"screen too small?). The settings window opens instead.");
			}
			// *s now holds the assistant's choices, or is unchanged after Cancel
		}

		int result = GUI_UNAVAILABLE;
		if (!PrefsFindBool("gadtools"))
			result = gui_mui(&s, save);
		if (result == GUI_UNAVAILABLE)
			result = gui_gadtools(&s, save);
		if (result == GUI_ASSISTANT) {
			assistant = true;			// the window kept its changes in s
			continue;
		}
		if (result == GUI_UNAVAILABLE) {
			printf("Cannot open the settings window; starting with the saved settings.\n");
			// from the icon there is no console, so say it where it can be seen
			WarningAlert("The settings window could not be opened (not enough memory, or the "
				"Workbench screen is too small). Amitosh starts with the saved settings.");
			return true;
		}
		if (result != GUI_START)
			return false;
		apply(&s);
		gui_confirmed = true;			// the window checked and the user confirmed
		return true;
	}
}
