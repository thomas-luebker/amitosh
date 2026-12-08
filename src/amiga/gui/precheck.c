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

extern struct Library *CyberGfxBase;

static int add(struct problem *out, int *n, int max, int hard, const char *fmt, const char *a, const char *b)
{
	if (*n >= max)
		return 0;
	out[*n].hard = hard;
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
	char verdict[100];
	int n = 0, i, k;
	struct problem soft[MAX_PROBLEMS];
	int ns = 0;
	const char *why;

	/* ---- hard problems ---- */
	if (!rom_verdict(s->rom, verdict, sizeof(verdict)))
		add(out, &n, max, 1, "%s. Choose a working Mac ROM in the Macintosh tab or run the "
			"first-boot assistant.", verdict, NULL);

	if (s->disk_count < 1 && !s->floppy[0])
		add(out, &n, max, 1, "There is no disk at all. Add a Mac OS disk image in the Disks tab, "
			"create a new disk, or set a floppy image.", NULL, NULL);
	for (i = 0; i < s->disk_count; i++)
		if (s->disks[i][0] && !target_exists(s->disks[i])) {
			if (strncmp(s->disks[i], "/dev/", 5) == 0)
				add(out, &n, max, 1, "The disk device was not found: %.100s. Check the name, or "
					"remove it from the Disks list.", s->disks[i], NULL);
			else
				add(out, &n, max, 1, i == 0 ?
					"The startup disk image was not found: %.100s. Choose it again with Add disk, "
					"or remove it from the Disks list." :
					"A disk image was not found: %.100s. Choose it again with Add disk, "
					"or remove it from the Disks list.", s->disks[i], NULL);
		}
	if (s->floppy[0] && !target_exists(s->floppy))
		add(out, &n, max, 1, "The floppy image was not found: %.100s. Choose it again, or clear "
			"the Floppy image field.", s->floppy, NULL);

	if ((why = screen_problem(s->screen)) != NULL)
		add(out, &n, max, 1, "%s", why, NULL);

	if (!low_memory_ready())
		add(out, &n, max, 1, "Low memory is not reserved yet: run \"Prepare Amitosh\" (the icon in the Amitosh drawer) once, then start "
			"Amitosh again.", NULL, NULL);

	/* ---- warnings ---- */
	{
		char text[PROBLEM_LEN];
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

	if (SysBase->AttnFlags & AFF_68060) {
		/* CacheControl(0, 0) changes nothing and returns the cache state */
		if (CacheControl(0, 0) & CACRF_CopyBack) {
			int uae = OpenResource((STRPTR)"uae.resource") != NULL;
			add(soft, &ns, MAX_PROBLEMS, 0, "The 68060 data cache is in copyback mode%s. Emulators "
				"based on UAE and some 68060 setups then run the Mac unreliably. Switch copyback "
				"off before starting Amitosh: type CPU NOCOPYBACK in a Shell (or put it in your "
				"Startup-Sequence), or turn copyback off in your 68060 setup.",
				uae ? " on a UAE-based emulator" : "", NULL);
		}
	}

	for (k = 0; k < ns && n < max; k++)
		out[n++] = soft[k];
	return n;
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
