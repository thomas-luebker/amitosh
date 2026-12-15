/* Host test: settings <-> prefs round trip, using the real load()/apply() of
   src/amiga/prefs_editor.cpp against an in-memory prefs list.
   Built and run by "make test". */
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include "prefs.h"
#include <exec/types.h>
#include <dos/dosextens.h>

struct item { std::string name, str; int32_t num; int kind; };	/* kind 0 string, 1 int, 2 bool */
static std::vector<item> items;
static int saves;

static int find(const char *name, int index)
{
	for (size_t i = 0; i < items.size(); i++)
		if (items[i].name == name && index-- == 0) return (int)i;
	return -1;
}
const char *PrefsFindString(const char *name, int index) { int i = find(name, index); return i < 0 ? NULL : items[i].str.c_str(); }
int32_t PrefsFindInt32(const char *name) { int i = find(name, 0); return i < 0 ? 0 : items[i].num; }
bool PrefsFindBool(const char *name) { int i = find(name, 0); return i >= 0 && items[i].num != 0; }
void PrefsAddString(const char *name, const char *s) { items.push_back({name, s, 0, 0}); }
void PrefsRemoveItem(const char *name, int index) { int i = find(name, index); if (i >= 0) items.erase(items.begin() + i); }
void PrefsReplaceString(const char *name, const char *s, int index) { int i = find(name, index); if (i < 0) PrefsAddString(name, s); else items[i].str = s; }
void PrefsReplaceInt32(const char *name, int32_t v) { int i = find(name, 0); if (i < 0) items.push_back({name, "", v, 1}); else items[i].num = v; }
void PrefsReplaceBool(const char *name, bool b) { int i = find(name, 0); if (i < 0) items.push_back({name, "", b, 2}); else items[i].num = b; }
void SavePrefs(void) { saves++; }
void ErrorAlert(const char *) {}
void WarningAlert(const char *) {}

/* DOS pieces: a Lock that remembers whether "insert volume" requesters were off while it ran */
static struct Process the_process;
static int lock_calls, lock_saw_no_requesters, volume_present;
struct Process *shim_process(void) { return &the_process; }
BPTR Lock(STRPTR, long) { lock_calls++; lock_saw_no_requesters = the_process.pr_WindowPtr == (APTR)-1; return volume_present; }
void UnLock(BPTR) {}

/* Amiga-side pieces prefs_editor.cpp references but this test does not exercise */
extern "C" {
#include "gui/settings.h"
#include "gui/assistant.h"
#include "gui/precheck.h"
#include "../src/amiga/gui/displaypref.c"
int config_exists(const char *) { return 1; }	/* every file "exists": the write check passes */
int config_delete(const char *) { return 0; }
int gui_mui(struct settings *, save_func) { return GUI_UNAVAILABLE; }
int gui_gadtools(struct settings *, save_func) { return GUI_UNAVAILABLE; }
int find_rom(char *, int) { return 0; }
int rom_verdict(const char *, char *, int) { return 0; }
int assistant_mui(struct settings *, save_func) { return AS_UNAVAILABLE; }
int assistant_gadtools(struct settings *, save_func) { return AS_UNAVAILABLE; }
int precheck(const struct settings *, struct problem *, int) { return 0; }
int precheck_hard_count(const struct problem *, int) { return 0; }
void precheck_text(const struct problem *, int, int, char *out, int) { out[0] = 0; }
void precheck_confirmed(const struct problem *, int) {}
}
bool PrefsIsFirstRun(void) { return false; }
bool PrefsLoadConfig(const char *) { return true; }
void PrefsRememberConfig(const char *) {}

#include "../src/amiga/prefs_editor.cpp"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

int main()
{
	struct settings a, b;

	/* empty prefs: defaults */
	load(&a);
	CHECK(a.disk_count == 0 && a.rom[0] == 0);
	CHECK(strcmp(a.screen, "win/640/480") == 0);
	CHECK(a.agent == 0);					/* the prefs core supplies the default (true) */
	CHECK(strcmp(a.config, "Default") == 0);

	/* idlewait -> idlesleep: an old file's "idlewait false" is not read, and Save drops it */
	items.clear();
	PrefsReplaceBool("idlesleep", true);		/* the default from prefs_items.cpp */
	PrefsReplaceBool("idlewait", false);		/* what every saved 0.2.1 file holds */
	load(&a);
	CHECK(a.idlewait == 1);
	save(&a);
	CHECK(find("idlewait", 0) < 0 && PrefsFindBool("idlesleep"));
	a.idlewait = 0;					/* unticked by the user: kept */
	save(&a);
	load(&b);
	CHECK(b.idlewait == 0 && !PrefsFindBool("idlesleep") && find("idlesleep", 0) >= 0);
	items.clear();
	saves = 0;

	/* a full settings value survives apply -> save -> load */
	memset(&a, 0, sizeof a);
	strcpy(a.rom, "Work:ROMs/Quadra.ROM");
	strcpy(a.disks[0], "Work:Mac/System.hdf");
	strcpy(a.disks[1], "Work:Mac/Data.hdf");
	strcpy(a.disks[2], "/dev/scsi.device/2");
	a.disk_count = 3;
	strcpy(a.floppy, "Work:Mac/Boot.img");
	strcpy(a.shared, "Work:Shared");
	strcpy(a.ether, "Networks/X.device/0");
	strcpy(a.screen, "scr/50051000");
	a.memory_mb = 64; a.sound = SOUND_PAULA; a.agent = 1;
	a.modeswitch = a.idlewait = a.remote = 1;
	a.clipboard = a.appdrop = a.wheel = a.scale2x = 1;
	strcpy(a.config, "Mac8");
	save(&a);
	CHECK(saves == 1);
	load(&b);
	CHECK(strcmp(a.rom, b.rom) == 0 && b.disk_count == 3);
	for (int i = 0; i < 3; i++) CHECK(strcmp(a.disks[i], b.disks[i]) == 0);
	CHECK(strcmp(a.floppy, b.floppy) == 0 && strcmp(a.shared, b.shared) == 0);
	CHECK(strcmp(a.ether, b.ether) == 0 && strcmp(a.screen, b.screen) == 0);
	CHECK(b.memory_mb == 64 && b.sound == SOUND_PAULA && b.agent == 1);
	CHECK(PrefsFindString("sound") == NULL);		/* Paula = no item */
	CHECK(b.modeswitch == 1 && b.idlewait == 1 && b.remote == 1);
	CHECK(b.clipboard == 1 && b.appdrop == 1 && b.wheel == 1 && b.scale2x == 1);
	CHECK(strcmp(b.config, "Mac8") == 0);
	CHECK(!PrefsFindBool("assistant"));

	/* Display: window and own screen settings survive the Display model, the prefs and back,
	   and old saved strings stay as they were */
	{
		static const char *shown[] = { "win/640/480", "win/800/600/16", "win/1152/870/32", "scr/50051000/16",
			"scr/50051000", "pip/640/480" };
		for (int i = 0; i < 6; i++) {
			struct display d;
			char out[40];
			display_parse(&d, shown[i]);
			display_format(&d, a.screen);
			save(&a);
			load(&b);
			display_parse(&d, b.screen);
			display_format(&d, out);
			CHECK(strcmp(b.screen, out) == 0);
			if (strcmp(shown[i], "scr/50051000") != 0)
				CHECK(strcmp(b.screen, shown[i]) == 0);
			else
				CHECK(strcmp(b.screen, "scr/50051000/8") == 0);	/* the depth the emulator assumed */
		}
		strcpy(a.screen, "win/640/480");
	}

	/* switches off and fields cleared are really cleared; disk order follows the list */
	a.sound = SOUND_OFF; a.agent = 0; a.modeswitch = a.idlewait = a.remote = 0; a.clipboard = a.appdrop = a.wheel = a.scale2x = 0; a.floppy[0] = 0; a.shared[0] = 0; a.ether[0] = 0;
	strcpy(a.disks[0], "Work:Mac/Data.hdf"); strcpy(a.disks[1], "Work:Mac/System.hdf");
	a.disk_count = 2;
	apply(&a);
	load(&b);
	CHECK(b.sound == SOUND_OFF && b.agent == 0);
	CHECK(b.modeswitch == 0 && b.idlewait == 0 && b.remote == 0);
	CHECK(b.clipboard == 0 && b.appdrop == 0 && !PrefsFindBool("clipboard") && !PrefsFindBool("appdrop"));
	CHECK(b.wheel == 0 && !PrefsFindBool("wheel"));
	CHECK(b.scale2x == 0 && !PrefsFindBool("scale2x"));
	CHECK(b.floppy[0] == 0 && b.shared[0] == 0 && b.ether[0] == 0);
	CHECK(b.disk_count == 2 && strcmp(b.disks[0], "Work:Mac/Data.hdf") == 0);
	CHECK(PrefsFindString("disk", 2) == NULL);		/* the third disk item is gone */

	/* sound: AHI default mode, a chosen mode, Off keeps the mode, Paula drops it */
	a.sound = SOUND_AHI; a.ahi_id = 0;
	apply(&a); load(&b);
	CHECK(b.sound == SOUND_AHI && b.ahi_id == 0);
	CHECK(strcmp(PrefsFindString("sound"), "ahi") == 0);
	a.ahi_id = 0x0abc0002UL;
	apply(&a); load(&b);
	CHECK(b.sound == SOUND_AHI && b.ahi_id == 0x0abc0002UL);
	CHECK(strcmp(PrefsFindString("sound"), "ahi/0abc0002") == 0);
	CHECK(!PrefsFindBool("nosound"));
	a.ahi_id = 0xFFFFFFFEUL;				/* high bit set survives */
	apply(&a); load(&b);
	CHECK(b.ahi_id == 0xFFFFFFFEUL);
	a.ahi_id = 0x0abc0002UL;
	apply(&a);
	a.sound = SOUND_OFF; apply(&a); load(&b);
	CHECK(b.sound == SOUND_OFF && PrefsFindBool("nosound") && b.ahi_id == 0x0abc0002UL);
	a.sound = SOUND_AHI; apply(&a); load(&b);
	CHECK(b.sound == SOUND_AHI && b.ahi_id == 0x0abc0002UL && !PrefsFindBool("nosound"));
	a.sound = SOUND_PAULA; apply(&a); load(&b);
	CHECK(b.sound == SOUND_PAULA && PrefsFindString("sound") == NULL);
	{	/* the parser: old and hand-written forms */
		unsigned long id = 7;
		CHECK(ahi_pref_parse("ahi", &id) && id == 0);
		CHECK(ahi_pref_parse("AHI/0abc0002", &id) && id == 0x0abc0002UL);
		CHECK(ahi_pref_parse("ahi/0x10002", &id) && id == 0x10002UL);
		CHECK(ahi_pref_parse("ahi/$10002", &id) && id == 0x10002UL);
		CHECK(ahi_pref_parse("ahi/zzz", &id) && id == 0);
		/* the drivers whose hardware is checked before AHI_AllocAudio */
		CHECK(ahi_driver_hardware("zz9000ax") == AHI_HW_ZZ9000AX);
		CHECK(ahi_driver_hardware("ZZ9000AX") == AHI_HW_ZZ9000AX);
		CHECK(ahi_driver_hardware("zz9000ax2") == AHI_HW_ANY);
		CHECK(ahi_driver_hardware("zz9000") == AHI_HW_ANY);
		CHECK(ahi_driver_hardware("amigus") == AHI_HW_ANY);
		CHECK(ahi_driver_hardware("") == AHI_HW_ANY);
		CHECK(ahi_driver_hardware(NULL) == AHI_HW_ANY);
		CHECK(!ahi_pref_parse("paula", &id) && !ahi_pref_parse("", &id) && !ahi_pref_parse(NULL, &id));
	}
	a.sound = SOUND_PAULA;

	/* no duplicate items pile up on repeated applies */
	apply(&a); apply(&a);
	int n = 0;
	for (size_t i = 0; i < items.size(); i++) if (items[i].name == "ramsize") n++;
	CHECK(n == 1);

	/* config switch: Duplicate copies, New drops the disks */
	CHECK(config_apply(&a, CFG_DUPLICATE, "Copy") == NULL);
	CHECK(strcmp(a.config, "Copy") == 0 && a.disk_count == 2);
	CHECK(config_apply(&a, CFG_DUPLICATE, "!!!") != NULL);	/* unusable name */

	/* a prefs file from before 0.1.4 says model 5 (IIci); the Quadra ROMs need 14. Other models stay. */
	PrefsReplaceInt32("modelid", 5);
	apply(&a);
	CHECK(PrefsFindInt32("modelid") == 14);
	PrefsReplaceInt32("modelid", 5);
	CHECK(PrefsPreStartCheck());
	CHECK(PrefsFindInt32("modelid") == 14);
	PrefsReplaceInt32("modelid", 8);
	apply(&a);
	CHECK(PrefsFindInt32("modelid") == 8);
	PrefsReplaceInt32("modelid", 14);

	/* a shared folder on a volume that is not there is dropped before the Mac starts, without a
	   DOS requester; one that is there stays */
	{
		void *before = (APTR)0x1234;
		the_process.pr_WindowPtr = before;
		PrefsReplaceString("extfs", "WORK:");
		volume_present = 0; lock_calls = 0;
		CHECK(PrefsPreStartCheck());
		CHECK(lock_calls == 1 && lock_saw_no_requesters);
		CHECK(PrefsFindString("extfs") == NULL);
		CHECK(the_process.pr_WindowPtr == before);		/* put back */
		PrefsReplaceString("extfs", "WORK:");
		volume_present = 1;
		CHECK(PrefsPreStartCheck());
		CHECK(PrefsFindString("extfs") != NULL && strcmp(PrefsFindString("extfs"), "WORK:") == 0);
		CHECK(the_process.pr_WindowPtr == before);
		/* the settings editor itself runs with the requesters off and puts them back on every way out */
		lock_calls = 0;
		CHECK(PrefsEditor() == true);			/* the stubs have no windows: "starting with the saved settings" */
		CHECK(the_process.pr_WindowPtr == before);
	}

	puts(failed ? "prefs_test: FAILED" : "prefs_test: ok");
	return failed;
}
