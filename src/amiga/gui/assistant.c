/*
 *  assistant.c - first-boot assistant logic shared by the MUI and GadTools windows
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  No toolkit code in here, see assistant.h.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

#include "assistant.h"

static const char *const titles[AS_PAGES] = {
	"Welcome", "Mac ROM", "Mac OS disk", "Display", "Memory, sound and network", "All set"
};

const char *const disk_mode_labels[3] = {
	"Use an existing disk image or device",
	"Create a new empty disk and install from a CD or image",
	NULL
};

const char *assistant_title(int page)
{
	return page >= 0 && page < AS_PAGES ? titles[page] : "";
}

const char *assistant_prepare_help(void)
{
	return "Amitosh needs the lowest Chip RAM for the Mac.\n"
		"The icon \"Prepare Amitosh\" (in the Amitosh drawer)\n"
		"frees it. It is a small program that comes with\n"
		"Amitosh. Double-click it once; it asks, then\n"
		"restarts the Amiga.\n"
		"After the restart, open Amitosh again.\n\n"
		"Do this again after every cold start unless you put\n"
		"Prepare Amitosh in your startup. The assistant never\n"
		"runs it for you.";
}

static int tcp_stack_present(void)
{
	struct Node *n;
	Forbid();
	n = FindName(&SysBase->LibList, (STRPTR)"bsdsocket.library");
	Permit();
	return n != NULL;
}

void display_recommend(struct display *d)
{
	/* A window of the size the Mac starts with, in thousands of colours: it works on every
	   machine. An own screen on a graphics card is faster; the hint says so. */
	display_parse(d, "win/640/480/16");
}

const char *display_hint(const struct display *d)
{
	if (d->kind == DISP_SCREEN)
		return "A full screen on your graphics card. The fastest way.";
	if (d->kind == DISP_OTHER)
		return "A display setting you made earlier. It is kept.";
	if (d->colours == COL_BW)
		return "A window on Workbench, black and white. Plain but safe.";
	return "A window on Workbench. Handy, a little slower than an own screen.";
}

void assistant_display_summary(const struct assistant *a, char *out, int outlen)
{
	char info[160], line[260];
	const struct display *d = &a->display;

	if (d->kind == DISP_OTHER)
		sprintf(line, "%.200s", d->raw);
	else if (d->kind == DISP_SCREEN) {
		display_info(d, info, sizeof(info));
		sprintf(line, "Own screen, %.120s, %s", info, display_colour_labels[d->colours]);
	} else {
		int w, h;
		display_size(d, &w, &h);
		sprintf(line, "Window on Workbench, %ld x %ld, %s", (long)w, (long)h, display_colour_labels[d->colours]);
	}
	strncpy(out, line, outlen - 1);
	out[outlen - 1] = 0;
}

void assistant_display_kind(struct assistant *a, int kind)
{
	display_set_kind(&a->display, kind, display_default_mode());
}

const char *ether_hint(int index)
{
	char value[PATHLEN];
	value[0] = 0;
	ether_value(index, value);
	if (!value[0])
		return "No network: the Mac cannot go online.";
	if (strcmp(value, "nat") == 0)
		return "The Mac shares your Amiga's TCP/IP stack. Easiest.";
	return "The Mac uses this network card directly.";
}

void assistant_memory_hint(const struct assistant *a, char *out, int outlen)
{
	if (a->fast_free)
		sprintf(out, "Suggested: %s (a quarter of %lu MB free Fast RAM)",
			memory_labels[a->memory_suggested], a->fast_free / (1024UL * 1024UL));
	else
		sprintf(out, "Suggested: %s (no free Fast RAM found)", memory_labels[a->memory_suggested]);
	out[outlen - 1] = 0;
}

/* ---- ROM list ---- */

/* Last part of a long path, so it fits a line */
static const char *tail(const char *path, char *buf)
{
	int len = strlen(path);
	if (len <= 44)
		return path;
	sprintf(buf, "...%s", path + len - 41);
	return buf;
}


static void rom_make_line(struct assistant *a, int i)
{
	char verdict[100], shown[PATHLEN];
	int ok = rom_verdict(a->rom_path[i], verdict, sizeof(verdict));
	sprintf(a->rom_line[i], "%s%s", tail(a->rom_path[i], shown), ok ? "" : "  (not usable)");
}

void assistant_rom_select(struct assistant *a, int index)
{
	a->rom_sel = index >= 0 && index < a->rom_count ? index : -1;
}

int assistant_rom_add(struct assistant *a, const char *path)
{
	int i, n;
	if (!path[0])
		return a->rom_sel;
	for (i = 0; i < a->rom_count; i++)
		if (stricmp(a->rom_path[i], path) == 0) {
			a->rom_sel = i;
			return i;
		}
	n = a->rom_count < MAX_ROMS ? a->rom_count : MAX_ROMS - 1;
	for (i = n; i > 0; i--) {			/* shift down, the new one goes on top */
		strcpy(a->rom_path[i], a->rom_path[i - 1]);
		strcpy(a->rom_line[i], a->rom_line[i - 1]);
	}
	strncpy(a->rom_path[0], path, PATHLEN - 1);
	a->rom_path[0][PATHLEN - 1] = 0;
	rom_make_line(a, 0);
	a->rom_count = n + 1;
	a->rom_sel = 0;
	return 0;
}

void assistant_rom_verdict(const struct assistant *a, char *out, int outlen)
{
	if (a->rom_sel < 0)
		rom_verdict("", out, outlen);
	else
		rom_verdict(a->rom_path[a->rom_sel], out, outlen);
}

static int rom_ok(const struct assistant *a)
{
	char text[100];
	return a->rom_sel >= 0 && rom_verdict(a->rom_path[a->rom_sel], text, sizeof(text));
}

static void rom_scan_all(struct assistant *a)
{
	static char found[MAX_ROMS][PATHLEN];
	char text[100];
	int n = rom_scan(found, MAX_ROMS), i, pass, k = 0;

	a->rom_count = 0;
	a->rom_sel = -1;
	/* usable ones first, then the ones with a problem */
	for (pass = 0; pass < 2; pass++)
		for (i = 0; i < n; i++)
			if ((rom_verdict(found[i], text, sizeof(text)) != 0) == (pass == 0)) {
				strcpy(a->rom_path[k], found[i]);
				rom_make_line(a, k);
				k++;
			}
	a->rom_count = k;
	/* the ROM in the settings leads if it is usable, else the first usable one */
	if (a->orig.rom[0])
		assistant_rom_add(a, a->orig.rom);
	if (!rom_ok(a))
		for (i = 0; i < a->rom_count; i++)
			if (rom_verdict(a->rom_path[i], text, sizeof(text))) {
				a->rom_sel = i;
				break;
			}
}

/* ---- set up ---- */

void assistant_init(struct assistant *a, const struct settings *s)
{
	char text[100];

	memset(a, 0, sizeof(*a));
	a->orig = *s;
	a->fresh = s->fresh || !rom_verdict(s->rom, text, sizeof(text));
	a->low_memory = low_memory_ready();

	rom_scan_all(a);

	/* disk: an existing disk if the settings have one, else offer a new one */
	a->disk_mode = s->disk_count > 0 ? DISK_EXISTING : DISK_NEW;
	if (s->disk_count > 0)
		strcpy(a->disk_existing, s->disks[0]);
	a->new_size = 2;				/* 500 MB */
	assistant_disk_new_name(a);

	display_parse(&a->display, s->screen);
	if (a->fresh)
		display_recommend(&a->display);

	{
		char rom[PATHLEN];
		a->ask_name = config_rom(CONFIG_DEFAULT, rom, sizeof(rom)) && rom_verdict(rom, text, sizeof(text));
		strcpy(a->config, s->config[0] ? s->config : CONFIG_DEFAULT);
	}

	/* the shared folder: what is set stays; otherwise all Amiga drives (Amitosh Control is in its root) */
	strcpy(a->shared, s->shared);
	if (!a->shared[0] || (a->fresh && assistant_shared_is_builtin(a->shared)))
		strcpy(a->shared, "*");

	a->fast_free = AvailMem(MEMF_FAST);
	a->memory_suggested = memory_suggest(a->fast_free, memory_sizes, MEM_CHOICES);
	a->memory = a->fresh ? a->memory_suggested : memory_index(s->memory_mb);
	a->sound = a->fresh ? 1 : s->sound != SOUND_OFF;	/* the checkbox: on/off; Paula or AHI is kept from orig */

	ether_init(s->ether);
	a->ether = ether_index(s->ether);
	if (a->fresh || a->ether < 0)
		a->ether = (!s->ether[0] && tcp_stack_present() && ether_index("nat") >= 0) ?
			ether_index("nat") : (a->ether < 0 ? 0 : a->ether);
}

void assistant_disk_new_name(struct assistant *a)
{
	if (a->disk_new[0])
		return;
	/* next to the ROM if there is one, else in Work: */
	if (a->rom_sel >= 0) {
		strcpy(a->disk_new, a->rom_path[a->rom_sel]);
		*PathPart((STRPTR)a->disk_new) = 0;
		if (AddPart((STRPTR)a->disk_new, (STRPTR)"MacDisk.hdf", PATHLEN))
			return;
	}
	strcpy(a->disk_new, "Work:MacDisk.hdf");
}

/* ---- checks and results ---- */

static int exists(const char *path)
{
	BPTR l = Lock((STRPTR)path, ACCESS_READ);
	if (l)
		UnLock(l);
	return l != 0;
}

const char *assistant_check(const struct assistant *a, int page)
{
	switch (page) {
		case AS_ROM:
			if (a->rom_sel < 0)
				return "Choose a Mac ROM from the list, or use Browse to find one.";
			if (!rom_ok(a))
				return "This ROM cannot be used. Choose another one, or use Browse.";
			break;
		case AS_DISK:
			if (a->disk_mode == DISK_EXISTING) {
				if (!a->disk_existing[0])
					return a->orig.floppy[0] ? NULL :
						"Choose a disk image, or choose to create a new empty disk.";
				if (!exists(a->disk_existing))
					return "The disk file was not found. Check the name, or use the button to find it.";
			} else {
				if (!a->disk_new[0])
					return "Enter a name for the new disk file.";
				if (exists(a->disk_new) && strcmp(a->created, a->disk_new) != 0)
					return "That file already exists. Pick another name, or choose to use an existing disk.";
				if (!a->installer[0])
					return "A new disk is empty. Choose the installer CD or disk image to install Mac OS from.";
			}
			if (a->installer[0] && !exists(a->installer))
				return "The installer image was not found. Check the name, or use the button to find it.";
			break;
		case AS_DISPLAY:
			if (a->display.kind == DISP_SCREEN) {
				if (!display_rtg_available())
					return "Mac OS can only have its own screen with a graphics card driver (CyberGraphX "
						"or Picasso96), and none was found. Choose a window on Workbench.";
				if (a->display.mode_id == DISP_NO_MODE)
					return "Choose a screen mode with Choose screen mode..., or use a window on Workbench.";
			}
			break;
		case AS_SUMMARY:
			if (a->ask_name) {
				char clean[CONFIG_NAME];
				if (!config_sanitize(a->config, clean))
					return "Enter a name for this setup. Use letters, digits, spaces, - and _.";
				if (stricmp(clean, a->orig.config) != 0 && config_exists(clean))
					return "A setup with this name already exists. Choose another name, "
						"or use Default or the name you started with to replace it.";
			}
			break;
	}
	return NULL;
}

void assistant_build(const struct assistant *a, struct settings *out)
{
	struct settings s = a->orig;
	const char *boot, *second;
	int i;

	if (a->rom_sel >= 0)
		strcpy(s.rom, a->rom_path[a->rom_sel]);

	/* The disk that boots goes first. A new disk is empty, so the installer boots */
	s.disk_count = 0;
	if (a->disk_mode == DISK_NEW) {
		boot = a->installer;
		second = a->disk_new;
	} else {
		boot = a->disk_existing;
		second = a->installer;
	}
	disk_add(&s, boot);
	disk_add(&s, second);
	for (i = 0; i < a->orig.disk_count; i++) {		/* keep the other disks that were listed */
		int k, dup = 0;
		for (k = 0; k < s.disk_count; k++)
			if (strcmp(s.disks[k], a->orig.disks[i]) == 0)
				dup = 1;
		if (!dup)
			disk_add(&s, a->orig.disks[i]);
	}
	if (!a->ask_name || !config_sanitize(a->config, s.config))
		strcpy(s.config, a->orig.config[0] ? a->orig.config : CONFIG_DEFAULT);
	display_format(&a->display, s.screen);
	s.memory_mb = memory_sizes[a->memory];
	/* on keeps what was chosen before (Paula, or AHI and its mode: set in the settings window) */
	s.sound = !a->sound ? SOUND_OFF : (a->orig.sound == SOUND_AHI ? SOUND_AHI : SOUND_PAULA);
	strcpy(s.shared, a->shared);
	ether_value(a->ether, s.ether);
	*out = s;
}

const char *assistant_apply(struct assistant *a, struct settings *out)
{
	static char msg[100];
	struct settings s;

	if (a->disk_mode == DISK_NEW && strcmp(a->created, a->disk_new) != 0) {
		if (!create_disk(a->disk_new, disk_sizes[a->new_size], msg, sizeof(msg)))
			return msg;
		strcpy(a->created, a->disk_new);
	}
	assistant_build(a, &s);
	*out = s;
	return NULL;
}

const char *assistant_finish(struct assistant *a, struct settings *s, save_func save, int start)
{
	struct settings built;
	const char *msg = assistant_check(a, AS_SUMMARY);
	if (msg)
		return msg;
	if ((msg = assistant_apply(a, &built)) != NULL)
		return msg;
	if (start && (msg = start_problem(&built)))
		return msg;
	*s = built;
	save(s);
	return NULL;
}

int assistant_is_file(const char *path)
{
	struct FileInfoBlock *fib;
	BPTR l;
	int ok = 0;

	if (!path[0] || !(l = Lock((STRPTR)path, ACCESS_READ)))
		return 0;
	if ((fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL))) {
		ok = Examine(l, fib) && fib->fib_DirEntryType < 0;
		FreeDosObject(DOS_FIB, fib);
	}
	UnLock(l);
	return ok;
}

/* ---- page texts ---- */

static void put(char *out, int outlen, const char *line)
{
	int have = strlen(out);
	if (have + (int)strlen(line) + 2 < outlen) {
		strcat(out, line);
		strcat(out, "\n");
	}
}

static void putf(char *out, int outlen, const char *fmt, const char *arg)
{
	char line[PATHLEN + 80];
	sprintf(line, fmt, arg);
	put(out, outlen, line);
}

void assistant_text(const struct assistant *a, int page, char *out, int outlen)
{
	char t[PATHLEN], t2[PATHLEN], line[PATHLEN + 80];
	struct settings s;

	out[0] = 0;
	switch (page) {
		case AS_WELCOME:
			put(out, outlen, "Amitosh runs Mac OS (up to 8.1) on your Amiga.");
			put(out, outlen, "This assistant sets it up in a few steps.");
			put(out, outlen, "");
			put(out, outlen, "You need two things Amitosh does not include:");
			put(out, outlen, "  - The 1 MB ROM of your Quadra or Centris, as a file");
			put(out, outlen, "  - Mac OS, as a disk image or an installer CD image");
			put(out, outlen, "");
			if (a->low_memory)
				put(out, outlen, "Low memory is reserved. Good.");
			else {
				put(out, outlen, "Low memory is NOT reserved yet. Run Prepare Amitosh");
				put(out, outlen, "once before you start the Mac. Press the button");
				put(out, outlen, "below to see how. You can finish this assistant first.");
			}
			break;
		case AS_ROM:
			put(out, outlen, "Amitosh looked for Mac ROM files on your Amiga.");
			put(out, outlen, "Pick one, or use Browse to find your own.");
			if (a->rom_count == 0) {
				put(out, outlen, "");
				put(out, outlen, "None found. You need a ROM from a Mac you own.");
			}
			break;
		case AS_DISK:
			put(out, outlen, "Where should Mac OS live?");
			break;
		case AS_DISPLAY:
			put(out, outlen, "Where should the Mac screen appear? A window on Workbench works");
			put(out, outlen, "everywhere. An own screen on your graphics card is faster.");
			break;
		case AS_SYSTEM:
			put(out, outlen, "How much memory should the Mac get, and what else?");
			break;
		case AS_SUMMARY:
			put(out, outlen, "Here is what will be set up:");
			put(out, outlen, "");
			assistant_build(a, &s);
			putf(out, outlen, "ROM: %s", tail(s.rom, t));
			if (a->disk_mode == DISK_NEW)
				sprintf(line, "Disk: a new empty %s disk,", disk_size_labels[a->new_size]);
			else
				strcpy(line, "Disk: your existing disk,");
			put(out, outlen, line);
			if (a->disk_mode == DISK_NEW)
				putf(out, outlen, "      %s (made when you finish)", tail(a->disk_new, t2));
			else
				putf(out, outlen, "      %s", a->disk_existing[0] ? tail(a->disk_existing, t2) : "none");
			if (a->installer[0])
				putf(out, outlen, "Installer: %s", tail(a->installer, t2));
			if (a->disk_mode == DISK_NEW)
				put(out, outlen, "Mac OS will offer to prepare the new disk.");
			assistant_display_summary(a, t2, sizeof(t2));
			putf(out, outlen, "Display: %s", t2);
			sprintf(line, "Memory: %s", memory_labels[a->memory]);
			put(out, outlen, line);
			put(out, outlen, !a->sound ? "Sound: off" :
				a->orig.sound == SOUND_AHI ? "Sound: on (AHI)" : "Sound: on (Paula)");
			putf(out, outlen, "Network: %s", ether_labels[a->ether]);
			if (a->shared[0])
				putf(out, outlen, "Mac volume Amiga shows: %s", tail(shared_label(a->shared), t2));
			else
				put(out, outlen, "Mac volume Amiga: off");
			put(out, outlen, a->orig.agent ? "Mac helper channel: on" : "Mac helper channel: off");
			put(out, outlen, "");
			put(out, outlen, "Your choices are saved when you press Save and finish");
			put(out, outlen, "or Start Amitosh now.");
			if (a->ask_name)
				put(out, outlen, "Give this setup a name below, so it does not replace Default.");
			if (!a->low_memory)
				put(out, outlen, "Run Prepare Amitosh before starting the Mac.");
			break;
	}
	{
		int len = strlen(out);			/* no newline after the last line */
		if (len > 0 && out[len - 1] == '\n')
			out[len - 1] = 0;
	}
}
