/*
 *  prefs_amiga.cpp - Preferences handling, AmigaOS specifix stuff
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

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <exec/types.h>
#include <dos/dos.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>

#include "sysdeps.h"
#include "prefs.h"
#include "../../amiga/gui/config.h"


// Platform-specific preferences items
prefs_desc platform_prefs_items[] = {
	{"sound", TYPE_STRING, false, "sound output mode description (ahi/<hex id> or paula)"},
	{"soundlatency", TYPE_INT32, false, "sound output latency in ms (default 100)"},
	{"scsimemtype", TYPE_INT32, false, "SCSI buffer memory type"},
	{"config", TYPE_STRING, false, "name of the active configuration (default \"Default\")"},
	{NULL, TYPE_END, false, NULL} // End of list
};


// Prefs file name
const char PREFS_FILE_NAME[] = "ENV:Amitosh_prefs";
const char PREFS_FILE_NAME_ARC[] = "ENVARC:Amitosh_prefs";


static bool first_run = false;
static char requested_config[CONFIG_NAME];		// CONFIG=<name> from the command line or the icon

// True when neither prefs file existed at start-up (the first-boot assistant runs)
bool PrefsIsFirstRun(void)
{
	return first_run;
}

// Remove every item that may occur more than once (disk, floppy, ...), so that
// loading another configuration does not pile its disks on top of the old ones
static void reset_multiples(void)
{
	prefs_desc *lists[2] = { common_prefs_items, platform_prefs_items };
	for (int l = 0; l < 2; l++)
		for (const prefs_desc *d = lists[l]; d->type != TYPE_END; d++)
			if (d->type == TYPE_STRING && d->multiple)
				while (PrefsFindString(d->name))
					PrefsRemoveItem(d->name);
}

// The active configuration's name, always a clean one
static void active_name(char *out)
{
	const char *c = PrefsFindString("config");
	if (!c || !config_sanitize(c, out))
		strcpy(out, CONFIG_DEFAULT);
}

// Rewrite the "config" line of the Default prefs files: it says which
// configuration was used last, and is what a start without CONFIG= loads
static void write_pointer(const char *name)
{
	static const char *const files[2] = { PREFS_FILE_NAME, PREFS_FILE_NAME_ARC };
	for (int k = 0; k < 2; k++) {
		FILE *f = fopen(files[k], "r");
		if (!f)
			continue;
		char *buf = (char *)malloc(16384);
		size_t used = 0;
		if (buf) {
			char line[300];
			while (fgets(line, sizeof(line), f)) {
				size_t len = strlen(line);
				if (strncmp(line, "config ", 7) == 0 || used + len + 1 >= 16384)
					continue;
				memcpy(buf + used, line, len);
				used += len;
			}
		}
		fclose(f);
		if (!buf)
			continue;
		if ((f = fopen(files[k], "w")) != NULL) {
			fwrite(buf, 1, used, f);
			fprintf(f, "config %s\n", name);
			fclose(f);
		}
		free(buf);
	}
}

// Name of the configuration used last (for the Default files)
void PrefsRememberConfig(const char *name)
{
	write_pointer(name);
}

// Load a configuration into the prefs. Returns false if its file does not exist.
bool PrefsLoadConfig(const char *name)
{
	char path[64];
	FILE *f = NULL;
	if (config_is_default(name)) {
		f = fopen(PREFS_FILE_NAME, "r");
		if (!f)
			f = fopen(PREFS_FILE_NAME_ARC, "r");
		name = CONFIG_DEFAULT;
	} else {
		config_path(name, path, sizeof(path));
		f = fopen(path, "r");
	}
	if (!f)
		return false;
	reset_multiples();
	LoadPrefsFromStream(f);
	fclose(f);
	PrefsReplaceString("config", name);
	return true;
}


/*
 *  Load preferences from settings file
 *  The Default configuration is the file ENV:Amitosh_prefs (ENVARC: copy as
 *  fallback). It names the configuration used last in its "config" line; CONFIG=
 *  overrides that. Other configurations are ENVARC:Amitosh/<name>.prefs and are
 *  loaded over the Default ones.
 */

void LoadPrefs(const char *vmdir)
{
	{
		// Look before SavePrefs() below creates the files
		FILE *probe;
		if ((probe = fopen(PREFS_FILE_NAME_ARC, "r")) != NULL)
			fclose(probe);
		else if ((probe = fopen(PREFS_FILE_NAME, "r")) != NULL)
			fclose(probe);
		else
			first_run = true;
	}

	// Read preferences from settings file
	FILE *f = fopen(PREFS_FILE_NAME, "r");
	if (!f)
		f = fopen(PREFS_FILE_NAME_ARC, "r");
	if (f != NULL) {

		// Prefs file found, load settings
		LoadPrefsFromStream(f);
		fclose(f);

	} else {

		// No prefs file, save defaults
		PrefsReplaceString("config", CONFIG_DEFAULT);
		SavePrefs();
	}

	// Which configuration? CONFIG= first, else the one used last
	char name[CONFIG_NAME];
	if (requested_config[0])
		strcpy(name, requested_config);
	else
		active_name(name);
	if (!config_is_default(name)) {
		if (config_exists(name)) {
			PrefsLoadConfig(name);
		} else if (requested_config[0]) {
			// A new name: start from the Default settings; the file appears when saved
			printf("Configuration '%s' does not exist yet; starting from Default.\n", name);
			PrefsReplaceString("config", name);
		} else
			PrefsReplaceString("config", CONFIG_DEFAULT);	// last used one was deleted
	} else
		PrefsReplaceString("config", CONFIG_DEFAULT);

	// Up to 0.1.13 the default was 6 (10 pictures a second) and every saved
	// configuration got it written out, though no settings window offers it. So a
	// saved 6 is the old default, not a choice. (To really want it, use 5 or 7.)
	if (PrefsFindInt32("frameskip") == 6)
		PrefsReplaceInt32("frameskip", 2);
}


/*
 *  Save preferences to settings file
 *  Default: ENV: and ENVARC:Amitosh_prefs. Others: ENVARC:Amitosh/<name>.prefs, and the
 *  Default files learn the name so the next start uses it.
 */

void SavePrefs(void)
{
	char name[CONFIG_NAME], path[64];
	FILE *f;

	active_name(name);
	if (config_is_default(name)) {
		PrefsReplaceString("config", CONFIG_DEFAULT);
		if ((f = fopen(PREFS_FILE_NAME, "w")) != NULL) {
			SavePrefsToStream(f);
			fclose(f);
		}
		if ((f = fopen(PREFS_FILE_NAME_ARC, "w")) != NULL) {
			SavePrefsToStream(f);
			fclose(f);
		}
		return;
	}
	PrefsReplaceString("config", name);
	if (!config_ensure_dir())
		return;
	config_path(name, path, sizeof(path));
	if ((f = fopen(path, "w")) != NULL) {
		SavePrefsToStream(f);
		fclose(f);
	}
	write_pointer(name);
}


/*
 *  Add defaults of platform-specific prefs items
 *  You may also override the defaults set in PrefsInit()
 */

void AddPlatformPrefsDefaults(void)
{
	PrefsReplaceString("extfs", "*");		// all Amiga drives in the Mac volume "Amiga" (0.2.0; was WORK:)
	PrefsAddInt32("scsimemtype", 0);
	PrefsAddString("config", CONFIG_DEFAULT);
}


/*
 *  Plain keywords, from the Shell or as tool types:
 *    ASSISTANT       run the first-boot assistant (sets "assistant")
 *    GADTOOLS        use the GadTools windows even if MUI is installed (sets "gadtools")
 *    CONFIG=<name>   use the named configuration (ENVARC:Amitosh/<name>.prefs)
 *    BOOT=<image>    start this Mac disk image first (for this run only), or hand it to the
 *                    running Amitosh to mount. From Workbench: the project icon that was
 *                    double-clicked (its default tool is Amitosh), see PrefsAmigaBootImage.
 *  Tool types accept ASSISTANT=NO to switch it off again. From a Shell, CONFIG=Mac8
 *  and CONFIG Mac8 both work; use quotes for a name with spaces: CONFIG="My Mac".
 *  PrefsAmigaPreScan must run before PrefsInit (the configuration is chosen while the
 *  prefs load); PrefsAmigaKeywords after it.
 */

static char boot_image[300];		// BOOT=<path>, or the double-clicked project; "" = none

const char *PrefsAmigaBootImage(void)
{
	return boot_image[0] ? boot_image : NULL;
}

static void keyword_set(const char *word, bool on)
{
	if (stricmp(word, "ASSISTANT") == 0)
		PrefsReplaceBool("assistant", on);
	else if (stricmp(word, "GADTOOLS") == 0)
		PrefsReplaceBool("gadtools", on);
	else if (stricmp(word, "LOG") == 0)
		PrefsReplaceBool("log", on);		// tester log RAM:Amitosh-Host.log
}

// The next word of the command line tail; double quotes group and are removed.
// Returns false at the end.
static bool next_word(const char **tail, char *word, int size)
{
	const char *p = *tail;
	int n = 0;
	bool quoted = false;
	while (*p == ' ' || *p == '\t' || *p == '\n')
		p++;
	if (!*p) {
		*tail = p;
		return false;
	}
	while (*p && (quoted || (*p != ' ' && *p != '\t' && *p != '\n'))) {
		if (*p == '"')
			quoted = !quoted;
		else if (n < size - 1)
			word[n++] = *p;
		p++;
	}
	word[n] = 0;
	*tail = p;
	return true;
}

// A word "CONFIG=name" or "CONFIG name": the name, else NULL. May take the next word.
static const char *config_word(const char *word, const char **tail, char *next, int size)
{
	if (strnicmp(word, "CONFIG=", 7) == 0)
		return word + 7;
	if (stricmp(word, "CONFIG") == 0 && next_word(tail, next, size))
		return next;
	return NULL;
}

static void set_requested(const char *name)
{
	char clean[CONFIG_NAME];
	if (name && config_sanitize(name, clean))
		strcpy(requested_config, clean);
}

// The icon the program was started from, its tool types read; NULL from a Shell
static struct DiskObject *start_icon(char **argv)
{
	struct WBStartup *wb = (struct WBStartup *)argv;
	if (!wb || wb->sm_NumArgs < 1)
		return NULL;
	BPTR old = CurrentDir(wb->sm_ArgList[0].wa_Lock);
	struct DiskObject *icon = GetDiskObject((STRPTR)wb->sm_ArgList[0].wa_Name);
	CurrentDir(old);
	return icon;
}

void PrefsAmigaPreScan(int argc, char **argv)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	requested_config[0] = 0;
	if (me->pr_CLI) {
		const char *tail = (const char *)GetArgStr();
		char word[64], next[64];
		while (tail && next_word(&tail, word, sizeof(word)))
			set_requested(config_word(word, &tail, next, sizeof(next)));
		return;
	}
	struct Library *IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 36);
	if (!IconBase)
		return;
	struct DiskObject *icon = start_icon(argv);
	if (icon) {
		if (icon->do_ToolTypes) {
			char *value = (char *)FindToolType((CONST_STRPTR *)icon->do_ToolTypes, (STRPTR)"CONFIG");
			if (value)
				set_requested(value);
		}
		FreeDiskObject(icon);
	}
	CloseLibrary(IconBase);
}

void PrefsAmigaKeywords(int argc, char **argv)
{
	static const char *words[] = { "ASSISTANT", "GADTOOLS", "LOG", NULL };

	struct Process *me = (struct Process *)FindTask(NULL);
	boot_image[0] = 0;
	if (me->pr_CLI) {
		// Started from a Shell. The start-up code hands main() no argc/argv
		// here, so read the command line tail ourselves: bare words only
		const char *tail = (const char *)GetArgStr();
		static char word[300], next[300];
		while (tail && next_word(&tail, word, sizeof(word))) {
			if (config_word(word, &tail, next, sizeof(next)))
				continue;
			if (strnicmp(word, "BOOT=", 5) == 0)
				strcpy(boot_image, word + 5);
			else if (stricmp(word, "BOOT") == 0 && next_word(&tail, next, sizeof(next)))
				strcpy(boot_image, next);
			else
				keyword_set(word, true);
		}
		return;
	}

	// Started from Workbench with a project (an image whose default tool is this program)
	struct WBStartup *wb = (struct WBStartup *)argv;
	if (wb && wb->sm_NumArgs >= 2 && wb->sm_ArgList[1].wa_Lock) {
		if (NameFromLock(wb->sm_ArgList[1].wa_Lock, (STRPTR)boot_image, sizeof(boot_image)) &&
		    (!wb->sm_ArgList[1].wa_Name || !wb->sm_ArgList[1].wa_Name[0] ||
		     AddPart((STRPTR)boot_image, wb->sm_ArgList[1].wa_Name, sizeof(boot_image))))
			;
		else
			boot_image[0] = 0;
	}

	// Started from Workbench: argv is really the WBStartup message
	struct Library *IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 36);
	if (!IconBase)
		return;
	struct DiskObject *icon = start_icon(argv);
	if (icon) {
		if (icon->do_ToolTypes)
			for (int i = 0; words[i]; i++) {
				char *value = (char *)FindToolType((CONST_STRPTR *)icon->do_ToolTypes, (STRPTR)words[i]);
				if (value)
					keyword_set(words[i], !MatchToolValue((STRPTR)value, (STRPTR)"NO") &&
						!MatchToolValue((STRPTR)value, (STRPTR)"OFF") &&
						!MatchToolValue((STRPTR)value, (STRPTR)"FALSE"));
			}
		FreeDiskObject(icon);
	}
	CloseLibrary(IconBase);
}
