/*
 *  precheck.c - checks before Mac OS is started
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <graphics/displayinfo.h>
#include <cybergraphx/cybergraphics.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/cybergraphics.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "precheck.h"
#include "notes.h"

extern struct Library *CyberGfxBase;

static int add(struct problem *out, int *n, int max, int hard, const char *fmt, const char *a, const char *b)
{
	if (*n >= max)
		return 0;
	out[*n].hard = hard;
	out[*n].note[0] = 0;
	snprintf(out[*n].text, PROBLEM_LEN, fmt, a ? a : "", b ? b : "");
	(*n)++;
	return 1;
}

static int path_exists(const char *path)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	APTR oldwin = me->pr_WindowPtr;
	BPTR l;
	me->pr_WindowPtr = (APTR)-1;		/* no "insert volume" requesters */
	l = Lock((STRPTR)path, ACCESS_READ);
	me->pr_WindowPtr = oldwin;
	if (l)
		UnLock(l);
	return l != 0;
}

/* Does a jump into the image take long? The Fast File System walks a chain of
 * blocks to find a position in a file, so a big image on a slow drive makes the
 * Mac start seem hung. One read at 8 MB, 10 ticks or more counts as slow
 * (the test of the ShapeShifter continuation, MacEmulCheck.asm SlowSeek,
 * Laine Jones, ISC). Remembered per path: precheck() runs often. */
static int slow_seek(const char *path)
{
	static char last[256];
	static int last_slow;
	struct DateStamp a, b;
	char buf[512];
	BPTR f;

	if (strncmp(path, "/dev/", 5) == 0)
		return 0;
	if (strcmp(path, last) == 0)
		return last_slow;
	if (!(f = Open((STRPTR)path, MODE_OLDFILE)))
		return 0;
	snprintf(last, sizeof(last), "%s", path);
	last_slow = 0;
	DateStamp(&a);
	if (Seek(f, 8L * 1024 * 1024, OFFSET_BEGINNING) >= 0 && Read(f, buf, sizeof(buf)) == sizeof(buf)) {
		DateStamp(&b);
		last_slow = (b.ds_Minute - a.ds_Minute) * 60 * 50 + b.ds_Tick - a.ds_Tick >= 10;
	}
	Close(f);
	return last_slow;
}

/* What is wrong with a file, if anything (rom_problem, disk_problem) */
enum { FS_FINE = 0, FS_MISSING, FS_NOVOLUME, FS_DRAWER, FS_INUSE, FS_PROTECTED, FS_UNREADABLE };

/* Can the file be opened? Its size and first bytes in *size and head[] when it
   can; *err = the AmigaDOS error when it cannot. exclusive: also refuse a
   file some other program has open (a writable disk image) */
static int file_state(const char *path, int exclusive, long *size, unsigned char *head, int headlen, long *err)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	APTR oldwin = me->pr_WindowPtr;
	int state = FS_FINE;
	BPTR l, f;

	*size = 0;
	*err = 0;
	me->pr_WindowPtr = (APTR)-1;		/* no "insert volume" requesters */
	l = Lock((STRPTR)path, ACCESS_READ);
	if (!l) {
		*err = IoErr();
		state = *err == ERROR_DEVICE_NOT_MOUNTED ? FS_NOVOLUME : FS_MISSING;
	} else {
		UnLock(l);
		if (!(f = Open((STRPTR)path, MODE_OLDFILE))) {
			*err = IoErr();
			state = *err == ERROR_OBJECT_WRONG_TYPE ? FS_DRAWER : *err == ERROR_OBJECT_IN_USE ? FS_INUSE :
				*err == ERROR_READ_PROTECTED ? FS_PROTECTED : FS_UNREADABLE;
		} else {
			Seek(f, 0, OFFSET_END);
			*size = Seek(f, 0, OFFSET_BEGINNING);
			if (headlen && Read(f, head, headlen) != headlen)
				memset(head, 0, headlen);
			Close(f);
			if (*size < 0) {
				*err = IoErr();
				state = FS_UNREADABLE;
			} else if (exclusive) {
				/* A shared Open works while another program has the file open;
				   an exclusive lock does not */
				if ((l = Lock((STRPTR)path, EXCLUSIVE_LOCK)) != 0)
					UnLock(l);
				else if ((*err = IoErr()) == ERROR_OBJECT_IN_USE)
					state = FS_INUSE;
			}
		}
	}
	me->pr_WindowPtr = oldwin;
	return state;
}

#define ROM_MODELS "the 1 MB ROM of a Quadra 610, 650, 700, 800, 900 or 950 or a Centris 610 or 650"

/* 1 = the ROM can be used; else a plain-words problem in out. The first
   sentence says what is wrong (the settings window shows only that one) */
static int rom_problem(const char *path, char *out, int outlen)
{
	unsigned char head[10];
	long size, err;
	const char *fix = "Choose it in the Macintosh tab of the settings, or run the First Boot Assistant.";

	if (!path[0]) {
		snprintf(out, outlen, "No Mac ROM file is chosen. Amitosh needs a copy of the ROM of a Mac "
			"you own: " ROM_MODELS ". Put the file into the Amitosh drawer, or choose it in the "
			"Macintosh tab of the settings or in the First Boot Assistant.");
		return 0;
	}
	switch (file_state(path, 0, &size, head, sizeof(head), &err)) {
	case FS_MISSING:
	case FS_NOVOLUME:
		snprintf(out, outlen, "The Mac ROM file was not found. Amitosh looked for %.100s%s. It is your "
			"own copy of " ROM_MODELS ". %s", path,
			err == ERROR_DEVICE_NOT_MOUNTED ? " (that drive is not there)" : "", fix);
		return 0;
	case FS_DRAWER:
		snprintf(out, outlen, "The Mac ROM setting names a drawer, not a file. Drawer: %.100s. %s", path, fix);
		return 0;
	case FS_INUSE:
		snprintf(out, outlen, "The Mac ROM file is in use by another program. File: %.100s. "
			"Quit that program, then start Amitosh again.", path);
		return 0;
	case FS_PROTECTED:
		snprintf(out, outlen, "The Mac ROM file is read-protected. To allow reading it, type in a "
			"Shell: Protect \"%.100s\" +r", path);
		return 0;
	case FS_UNREADABLE:
		snprintf(out, outlen, "The Mac ROM file cannot be read. File: %.100s (AmigaDOS error %ld). %s",
			path, err, fix);
		return 0;
	}
	if (size != 1024L * 1024) {
		snprintf(out, outlen, "The Mac ROM file has the wrong size. %.100s is %ld KB; Amitosh needs "
			"a 1 MB (1024 KB) ROM: your own copy of " ROM_MODELS ". %s",
			path, (size + 1023) / 1024, fix);
		return 0;
	}
	if (head[8] != 0x06 || head[9] != 0x7c) {
		snprintf(out, outlen, "This Mac ROM is from a Mac Amitosh cannot run. %.100s has version "
			"%02X%02X; Amitosh needs version 067C: " ROM_MODELS ". %s",
			path, (unsigned)head[8], (unsigned)head[9], fix);
		return 0;
	}
	out[0] = 0;
	return 1;
}

/* 1 = a problem with a disk image file (not found is checked before), text in out */
static int disk_problem(const char *path, const char *what, int writable, char *out, int outlen)
{
	long size, err;
	switch (file_state(path, writable, &size, NULL, 0, &err)) {
	case FS_DRAWER:
		snprintf(out, outlen, "The %s is a drawer, not a disk image file. Drawer: %.100s. Choose "
			"the image file itself in the Disks tab.", what, path);
		return 1;
	case FS_INUSE:
		snprintf(out, outlen, "The %s is already in use by another program. File: %.100s. It may "
			"be open in ShapeShifter, Fusion, another emulator, or mounted as an Amiga drive. Two "
			"programs writing to one image destroy it: quit that program or unmount the image, then "
			"start Amitosh again.", what, path);
		return 1;
	case FS_PROTECTED:
		snprintf(out, outlen, "The %s is read-protected. To allow reading and writing it, type "
			"in a Shell: Protect \"%.100s\" +rw", what, path);
		return 1;
	case FS_UNREADABLE:
		snprintf(out, outlen, "The %s cannot be opened. File: %.100s (AmigaDOS error %ld). Check "
			"the drive, or choose the image again in the Disks tab.", what, path, err);
		return 1;
	}
	if (size == 0) {
		snprintf(out, outlen, "The %s is empty (0 bytes). File: %.100s. Choose a Mac OS disk "
			"image in the Disks tab, or create a new disk.", what, path);
		return 1;
	}
	return 0;
}

/* "/dev/<name>/<unit>/..." names an exec device; anything else is a file */
static int device_exists(const char *spec)
{
	char name[64], path[80];
	int n = 0;
	const char *p = spec + 5;
	void *node;

	while (*p && *p != '/' && n < 63)
		name[n++] = *p++;
	name[n] = 0;
	if (!n)
		return 0;
	Forbid();
	node = FindName(&SysBase->DeviceList, (STRPTR)name);
	Permit();
	if (node)
		return 1;
	sprintf(path, "DEVS:%s", name);
	return path_exists(path) || path_exists(name);
}

/* 1 = the file or device is there */
static int target_exists(const char *spec)
{
	if (strncmp(spec, "/dev/", 5) == 0)
		return device_exists(spec);
	return path_exists(spec);
}

/* 0 = fine, else why the screen mode is not usable (plain words, one %s) */
static const char *screen_problem(const char *screen)
{
	static ULONG known_id = INVALID_ID;
	unsigned long id = 0;

	if (strncmp(screen, "win/", 4) == 0) {
		long w = 0, h = 0;
		if (sscanf(screen, "win/%ld/%ld", &w, &h) >= 2 && w >= 64 && h >= 64 && w <= 4096 && h <= 4096)
			return NULL;
		return "The window size is not valid. Set the Display again (a window, or Choose screen mode...).";
	}
	if (strncmp(screen, "scr/", 4) == 0) {
		if (sscanf(screen, "scr/%lx", &id) < 1)
			return "The screen mode is not valid. Set the Display again (a window, or Choose screen mode...).";
		if (!CyberGfxBase)
			return "This display is a graphics-card screen, but no CyberGraphX or Picasso96 "
				"(cybergraphics.library) is installed. Choose a window on Workbench instead.";
		if (known_id == (ULONG)id)
			return NULL;
		{
			ULONG m = INVALID_ID;
			while ((m = NextDisplayInfo(m)) != INVALID_ID)
				if (m == (ULONG)id && IsCyberModeID(m)) {
					known_id = m;
					return NULL;
				}
		}
		return "The screen mode this setup uses is not known to your graphics card (its mode "
			"may have been removed in the CyberGraphX or Picasso96 screen mode preferences). "
			"Set the Display again (a window, or Choose screen mode...).";
	}
	return "The display setting is not one Amitosh knows. Set the Display again (a window, or Choose screen mode...).";
}

int precheck(const struct settings *s, struct problem *out, int max)
{
	char text[PROBLEM_LEN];
	int n = 0, i, k;
	struct problem soft[MAX_PROBLEMS];
	int ns = 0;
	const char *why;

	/* ---- hard problems ---- */
	if (!rom_problem(s->rom, text, sizeof(text)))
		add(out, &n, max, 1, "%s", text, NULL);

	if (s->disk_count < 1 && !s->floppy[0])
		add(out, &n, max, 1, "There is no disk at all. Add a Mac OS disk image in the Disks tab, "
			"create a new disk, or set a floppy image.", NULL, NULL);
	for (i = 0; i < s->disk_count; i++) {
		/* "*" in front: read-only (disk.cpp) */
		const char *path = s->disks[i][0] == '*' ? s->disks[i] + 1 : s->disks[i];
		if (!path[0])
			continue;
		if (!target_exists(path)) {
			if (strncmp(path, "/dev/", 5) == 0)
				add(out, &n, max, 1, "The disk device was not found: %.100s. Check the name, or "
					"remove it from the Disks list.", path, NULL);
			else
				add(out, &n, max, 1, i == 0 ?
					"The startup disk image was not found: %.100s. This is the Mac OS disk the Mac "
					"starts from. Choose it again with Add disk, or remove it from the Disks list." :
					"A disk image was not found: %.100s. Choose it again with Add disk, "
					"or remove it from the Disks list.", path, NULL);
		} else if (strncmp(path, "/dev/", 5) != 0 &&
				disk_problem(path, i == 0 ? "startup disk image" : "disk image", path == s->disks[i],
					text, sizeof(text)))
			add(out, &n, max, 1, "%s", text, NULL);
	}
	if (s->floppy[0]) {
		const char *path = s->floppy[0] == '*' ? s->floppy + 1 : s->floppy;
		if (!target_exists(path))
			add(out, &n, max, 1, "The floppy image was not found: %.100s. Choose it again, or clear "
				"the Floppy image field.", path, NULL);
		else if (strncmp(path, "/dev/", 5) != 0 && disk_problem(path, "floppy image", 0, text, sizeof(text)))
			add(out, &n, max, 1, "%s", text, NULL);
	}

	if ((why = screen_problem(s->screen)) != NULL)
		add(out, &n, max, 1, "%s", why, NULL);

	if (!low_memory_ready())
		add(out, &n, max, 1, "Low memory is not reserved yet: run \"Prepare Amitosh\" (the icon in the Amitosh drawer) once, then start "
			"Amitosh again.", NULL, NULL);

	/* ---- warnings ---- */
	{
		int has_fast = AvailMem(MEMF_FAST | MEMF_TOTAL) > 0;
		unsigned long largest = AvailMem((has_fast ? MEMF_FAST : MEMF_PUBLIC) | MEMF_LARGEST);
		unsigned long free_bytes = AvailMem(has_fast ? MEMF_FAST : MEMF_PUBLIC);
		if (precheck_memory(s->memory_mb, largest, free_bytes, has_fast, text, sizeof(text)))
			add(soft, &ns, MAX_PROBLEMS, 0, "%s", text, NULL);
	}

	for (i = 0; i < s->disk_count; i++)
		if (s->disks[i][0] && slow_seek(s->disks[i])) {
			add(soft, &ns, MAX_PROBLEMS, 0, "Jumping inside the disk image %.100s is slow, so the Mac "
				"may seem to hang while it starts. The Fast File System is slow with big files; "
				"a partition with PFS3 or SFS is much faster.", s->disks[i], NULL);
			break;
		}

	/* 68060 copyback: ShapeShifter's "68060 under UAE without NOCOPYBACK" warning. No
	   failure is known in Amitosh (an A4000 with a TF4060 ran 7.5.5 and 8.0 with copyback
	   on), so it is a note shown once (ENVARC:Amitosh_notes, see precheck_confirmed);
	   the start-up log names the cache mode every time */
	if ((SysBase->AttnFlags & AFF_68060) && !note_seen(NOTE_COPYBACK)) {
		/* CacheControl(0, 0) changes nothing and returns the cache state */
		if (CacheControl(0, 0) & CACRF_CopyBack) {
			int uae = OpenResource((STRPTR)"uae.resource") != NULL;
			if (add(soft, &ns, MAX_PROBLEMS, 0, "The 68060 data cache is in copyback mode%s. Amitosh "
				"runs with it, but ShapeShifter found UAE-based emulators and some 68060 setups "
				"unreliable then. If the Mac crashes or acts oddly, type CPU NOCOPYBACK in a Shell "
				"(or put it in your Startup-Sequence) before starting Amitosh. This note is shown once.",
				uae ? " on a UAE-based emulator" : "", NULL))
				strcpy(soft[ns - 1].note, NOTE_COPYBACK);
		}
	}

	for (k = 0; k < ns && n < max; k++)
		out[n++] = soft[k];
	return n;
}

void precheck_confirmed(const struct problem *p, int n)
{
	int i;
	for (i = 0; i < n; i++)
		if (!p[i].hard && p[i].note[0])
			note_mark(p[i].note);
}

int precheck_hard_count(const struct problem *p, int n)
{
	int i, c = 0;
	for (i = 0; i < n; i++)
		c += p[i].hard != 0;
	return c;
}

void precheck_text(const struct problem *p, int n, int hard, char *out, int outlen)
{
	int i;
	out[0] = 0;
	for (i = 0; i < n; i++) {
		int have = strlen(out);
		if ((p[i].hard != 0) != (hard != 0))
			continue;
		if (have + (int)strlen(p[i].text) + 3 >= outlen)
			break;
		if (have)
			strcat(out, "\n\n");
		strcat(out, p[i].text);
	}
}

const char *start_problem(const struct settings *s)
{
	static struct problem list[MAX_PROBLEMS];
	int n = precheck(s, list, MAX_PROBLEMS), i;
	for (i = 0; i < n; i++)
		if (list[i].hard)
			return list[i].text;
	return NULL;
}
