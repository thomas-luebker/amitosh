/*
 *  extfs_amiga.cpp - MacOS file system for access native file system access, AmigaOS specific stuff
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

#include <exec/types.h>
#define __USE_SYSBASE
#include <proto/dos.h>
#include <inline/dos.h>

#include <sys/types.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>

#include <time.h>
#include <proto/exec.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>

#include "sysdeps.h"
#include "curop.h"
#include "prefs.h"
#include "extfs.h"
#include "extfs_defs.h"
#define XFS_NO_MACROS
#include "extfs_amiga.h"
#include "vroot.h"
#include "extfsname.h"

#define DEBUG 0
#include "debug.h"

extern "C" void hlog(const char *, ...);		// kprintf.c


// Default Finder flags
const uint16 DEFAULT_FINDER_FLAGS = kHasBeenInited;


/*
 *  Initialization
 */

/*
 *  "All Amiga drives" (pref extfs "*"): the virtual root, see vroot.h
 *
 *  The root lists every mounted Amiga volume (the DOS list, volumes whose handler runs: an
 *  empty floppy or CD drive has none, so nothing waits for a disk) and the entries of the
 *  Shared drawer next to Amitosh (Amitosh Control). Everything else written to the root,
 *  and the root's .finf/.rsrc helpers, goes to the Shared drawer.
 *
 *  A CD drive mounted from DEVS:DOSDrivers may have no handler running yet (nothing has
 *  touched CD0: since the boot), and then no volume either, though a disc is in it. At
 *  the start the handlers of such CD file systems are started once, as Info or opening
 *  the drive would; the CD then shows up like any volume (read-only: the Mac sees its
 *  items locked). Other idle handlers are left alone: one for a network share could wait
 *  for a server. The log names the volumes, and the idle devices, when the list changes.
 */

static bool vmode = false;				// pref extfs is "*"
static char shared_dir[256];			// the Shared drawer, absolute ("" = none)
static bool shared_looked = false;

struct vvol {
	char mac[VROOT_NAME_MAX + 1];		// the folder name on the Mac (unique, case-insensitive)
	char real[112];						// "Work:", or "DF1:" when two volumes have the same name
};
#define MAX_VVOLS 48
static vvol vols[MAX_VVOLS];
static int nvols = 0;
static ULONG snap_ticks = 0;			// when the list was taken (50 Hz), 0 = never
static ULONG snap_sig = 0;				// checksum of the list, to see changes
static time_t vols_mtime = 0;			// modification date of the root: bumped when the list changes
static ULONG vols_gen = 0;				// counts those bumps

static ULONG ticks_now(void)
{
	struct DateStamp ds;
	DateStamp(&ds);
	return (ULONG)ds.ds_Days * 4320000UL + (ULONG)ds.ds_Minute * 3000UL + (ULONG)ds.ds_Tick;
}

// No "insert volume" requester while we touch paths on volumes that may just have gone away
struct QuietDos {
	struct Process *me;
	APTR old;
	QuietDos() { me = (struct Process *)FindTask(NULL); old = me->pr_WindowPtr; me->pr_WindowPtr = (APTR)-1; }
	~QuietDos() { me->pr_WindowPtr = old; }
};

static void find_shared(void)
{
	if (shared_looked)
		return;
	shared_looked = true;
	shared_dir[0] = 0;
	static const char *const spec[] = { "PROGDIR:Shared", "PROGDIR:/Shared", NULL };
	QuietDos q;
	for (int i = 0; spec[i] && !shared_dir[0]; i++) {
		BPTR l = Lock((STRPTR)spec[i], ACCESS_READ);
		if (!l)
			continue;
		struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
		if (fib) {
			if (Examine(l, fib) && fib->fib_DirEntryType > 0 &&
			    !NameFromLock(l, (STRPTR)shared_dir, sizeof(shared_dir)))
				shared_dir[0] = 0;
			FreeDosObject(DOS_FIB, fib);
		}
		UnLock(l);
	}
}

const char *extfs_host_dir(const char *pref)
{
	if (!vroot_pref_is_all(pref))
		return pref ? pref : "";
	find_shared();
	return shared_dir;
}

// names in the Shared drawer, so that a volume never hides one of them
#define MAX_SHARED_NAMES 32
static char shared_names[MAX_SHARED_NAMES][VROOT_NAME_MAX + 1];
static int nshared = 0;

static int name_taken(void *ctx, const char *cand)
{
	int upto = *(int *)ctx;
	for (int i = 0; i < nshared; i++)
		if (vroot_same(shared_names[i], cand))
			return 1;
	for (int i = 0; i < upto; i++)
		if (vroot_same(vols[i].mac, cand))
			return 1;
	return 0;
}

struct rawvol {
	char name[108];
	struct MsgPort *task;
};

// A device whose handler is not running yet: its name and DOS type (0 = not a file system)
struct idledev {
	char name[32];
	ULONG dostype;
};
#define MAX_IDLE 16

// The DOS type of a file system device from its FileSysStartupMsg, 0 if it has none (a
// handler like CON:, or a number as startup). Runs with the DOS list locked: exec only.
static ULONG dev_dostype(struct DosList *dl)
{
	ULONG b = dl->dol_misc.dol_handler.dol_Startup;
	if (b <= 64)
		return 0;
	struct FileSysStartupMsg *fssm = (struct FileSysStartupMsg *)BADDR(b);
	if (!TypeOfMem(fssm) || !fssm->fssm_Environ || !fssm->fssm_Device)
		return 0;
	// A startup string (AUDIO:, ...) is no FileSysStartupMsg: its exec device name ends in ".device"
	const UBYTE *dn = (const UBYTE *)BADDR(fssm->fssm_Device);
	if (!TypeOfMem((APTR)dn) || dn[0] < 8 || dn[0] > 60 || memcmp(dn + 1 + dn[0] - 7, ".device", 7) != 0)
		return 0;
	struct DosEnvec *de = (struct DosEnvec *)BADDR(fssm->fssm_Environ);
	if (!TypeOfMem(de) || de->de_TableSize < DE_DOSTYPE)
		return 0;
	return de->de_DosType;
}

// "CD01" (CDFileSystem), "CD00", "CDFS" (AsimCDFS), ...: a CD file system
static bool is_cd_dostype(ULONG t)
{
	return (t >> 16) == 0x4344;
}

static int rawvol_cmp(const void *pa, const void *pb)
{
	const rawvol *a = (const rawvol *)pa, *b = (const rawvol *)pb;
	const char *x = a->name, *y = b->name;
	while (*x && *y && vroot_lower((unsigned char)*x) == vroot_lower((unsigned char)*y))
		x++, y++;
	int d = vroot_lower((unsigned char)*x) - vroot_lower((unsigned char)*y);
	if (d)
		return d;
	return (ULONG)a->task < (ULONG)b->task ? -1 : (ULONG)a->task > (ULONG)b->task;
}

static void bstr_copy(BSTR b, char *out, int size)
{
	const UBYTE *p = (const UBYTE *)BADDR(b);
	int n = p ? p[0] : 0;
	if (n > size - 1)
		n = size - 1;
	if (n > 0)
		memcpy(out, p + 1, n);
	out[n] = 0;
}

static void read_shared_names(void)
{
	nshared = 0;
	if (!shared_dir[0])
		return;
	BPTR l = Lock((STRPTR)shared_dir, ACCESS_READ);
	if (!l)
		return;
	struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
	if (fib) {
		if (Examine(l, fib))
			while (nshared < MAX_SHARED_NAMES && ExNext(l, fib)) {
				strncpy(shared_names[nshared], (const char *)fib->fib_FileName, VROOT_NAME_MAX);
				shared_names[nshared][VROOT_NAME_MAX] = 0;
				nshared++;
			}
		FreeDosObject(DOS_FIB, fib);
	}
	UnLock(l);
}

static void dostype_text(ULONG t, char *out)
{
	for (int i = 0; i < 4; i++) {
		UBYTE c = (UBYTE)(t >> (24 - 8 * i));
		out[i] = c >= 32 && c < 127 ? (char)c : (char)('0' + (c & 7));
	}
	out[4] = 0;
}

// Take the volume list again when it is older than half a second. start_cds: start the
// handlers of CD drives nobody has touched yet (extfs_init only: it may wait for the drive)
static void vols_refresh(bool force = false, bool start_cds = false)
{
	ULONG now = ticks_now();
	if (!force && snap_ticks && now - snap_ticks < 25)
		return;
	snap_ticks = now ? now : 1;

	static rawvol raw[MAX_VVOLS], dev[MAX_VVOLS];
	static idledev idle[MAX_IDLE];
	int nraw = 0, ndev = 0, nidle = 0;
	const ULONG flags = LDF_VOLUMES | LDF_DEVICES;
	struct DosList *dl = LockDosList(flags | LDF_READ);
	while ((dl = NextDosEntry(dl, flags)) != NULL) {
		if (!dl->dol_Task) {
			// a remembered volume of an ejected disk, or a handler that is not running
			if (dl->dol_Type == DLT_DEVICE && nidle < MAX_IDLE) {
				bstr_copy(dl->dol_Name, idle[nidle].name, sizeof(idle[nidle].name));
				idle[nidle].dostype = dev_dostype(dl);
				if (idle[nidle].name[0])
					nidle++;
			}
			continue;
		}
		if (dl->dol_Type == DLT_VOLUME && nraw < MAX_VVOLS) {
			bstr_copy(dl->dol_Name, raw[nraw].name, sizeof(raw[nraw].name));
			raw[nraw].task = dl->dol_Task;
			if (raw[nraw].name[0])
				nraw++;
		} else if (dl->dol_Type == DLT_DEVICE && ndev < MAX_VVOLS) {
			bstr_copy(dl->dol_Name, dev[ndev].name, sizeof(dev[ndev].name));
			dev[ndev].task = dl->dol_Task;
			ndev++;
		}
	}
	UnLockDosList(flags | LDF_READ);

	if (start_cds) {
		int started = 0;
		for (int i = 0; i < nidle; i++) {
			if (!is_cd_dostype(idle[i].dostype))
				continue;
			char path[40], dt[5];
			snprintf(path, sizeof(path), "%s:", idle[i].name);
			dostype_text(idle[i].dostype, dt);
			ULONG t0 = ticks_now();
			BPTR l;
			{
				QuietDos q;		// no "insert a disc" requester for an empty drive
				l = Lock((STRPTR)path, ACCESS_READ);
				if (l)
					UnLock(l);
			}
			hlog("EXTFS started the CD handler of %s (%s): %s, %ld ms", path, dt,
				l ? "disc found" : "no disc", (long)(ticks_now() - t0) * 20);
			started++;
		}
		if (started) {
			vols_refresh(true, false);		// the CDs found are volumes now
			return;
		}
	}

	qsort(raw, nraw, sizeof(rawvol), rawvol_cmp);
	{
		QuietDos q;
		read_shared_names();
	}
	ULONG sig = 5381;
	nvols = 0;
	for (int i = 0; i < nraw; i++) {
		vvol *v = &vols[nvols];
		vroot_mac_name(raw[i].name, v->mac);
		int upto = nvols;
		if (!vroot_unique(v->mac, name_taken, &upto))
			continue;
		// a name two volumes share does not say which one: use the device then
		int same = 0;
		for (int k = 0; k < nraw; k++)
			if (vroot_same(raw[k].name, raw[i].name))
				same++;
		const char *real = raw[i].name;
		if (same > 1)
			for (int k = 0; k < ndev; k++)
				if (dev[k].task == raw[i].task && dev[k].name[0]) {
					real = dev[k].name;
					break;
				}
		snprintf(v->real, sizeof(v->real), "%.100s:", real);
		for (const char *c = v->mac; *c; c++)
			sig = sig * 33 + (UBYTE)*c;
		for (const char *c = v->real; *c; c++)
			sig = sig * 33 + (UBYTE)*c;
		nvols++;
	}
	if (sig != snap_sig || vols_mtime == 0) {
		time_t t = time(NULL);
		vols_mtime = t > vols_mtime ? t : vols_mtime + 1;
		vols_gen++;
		snap_sig = sig;
		// What the Mac sees, and the file system devices without a running handler (a CD
		// or network drive missing from the list shows up here)
		char line[400];
		int k = snprintf(line, sizeof(line), "EXTFS volumes:");
		for (int i = 0; i < nvols && k < (int)sizeof(line) - 40; i++)
			k += snprintf(line + k, sizeof(line) - k, " %s", vols[i].real);
		int shown = 0;
		for (int i = 0; i < nidle && k < (int)sizeof(line) - 48; i++) {
			if (!idle[i].dostype)
				continue;
			char dt[5];
			dostype_text(idle[i].dostype, dt);
			k += snprintf(line + k, sizeof(line) - k, "%s %s:(%s)", shown++ ? "" : "; idle:", idle[i].name, dt);
		}
		hlog("%s", line);
	}
}

static const vvol *find_vol(const char *mac)
{
	for (int i = 0; i < nvols; i++)
		if (vroot_same(vols[i].mac, mac))
			return &vols[i];
	return NULL;
}

enum { XP_REAL, XP_ROOT, XP_VOLUME, XP_NONE };

// An extfs path -> the Amiga path. XP_ROOT: the virtual root (no Amiga path); XP_VOLUME: the
// root directory of a volume (real path in buf); XP_NONE: nothing there (errno set).
static int xlate(const char *path, char *buf, int size, const char **out)
{
	*out = path;
	if (!vmode)
		return XP_REAL;
	char first[VROOT_NAME_MAX + 1];
	const char *rest = "";
	int k = vroot_split(path, first, sizeof(first), &rest);
	if (k < 0)
		return XP_REAL;
	if (k == 0)
		return XP_ROOT;
	vols_refresh();
	const vvol *v = find_vol(first);
	if (v) {
		strncpy(buf, v->real, size - 1);
		buf[size - 1] = 0;
		if (*rest)
			AddPart((STRPTR)buf, (STRPTR)rest, size);
		*out = buf;
		return *rest ? XP_REAL : XP_VOLUME;
	}
	if (!shared_dir[0]) {
		errno = ENOENT;
		return XP_NONE;
	}
	strncpy(buf, shared_dir, size - 1);
	buf[size - 1] = 0;
	AddPart((STRPTR)buf, (STRPTR)first, size);
	if (*rest)
		AddPart((STRPTR)buf, (STRPTR)rest, size);
	*out = buf;
	return XP_REAL;
}

static void root_stat(struct stat *st)
{
	memset(st, 0, sizeof(*st));
	st->st_mode = S_IFDIR | 0755;
	st->st_nlink = 1;
	vols_refresh();
	time_t t = vols_mtime;
	struct stat s2;
	if (shared_dir[0] && ::stat(shared_dir, &s2) == 0 && s2.st_mtime > t)
		t = s2.st_mtime;
	// The date must move on whenever the volume list changes, or the Finder does not
	// look again. time() and the drawer's date need not agree (seen: the Shared
	// drawer an hour ahead of time(), which hid every bump), so step past the last
	// date reported, and never report an earlier one.
	static time_t last_t = 0;
	static ULONG seen_gen = 0;
	if (vols_gen != seen_gen) {
		seen_gen = vols_gen;
		if (t <= last_t)
			t = last_t + 1;
	} else if (t < last_t)
		t = last_t;
	last_t = t;
	st->st_mtime = st->st_atime = st->st_ctime = t;
}

int xfs_stat(const char *path, struct stat *st)
{
	if (!vmode)
		return ::stat(path, st);
	char buf[MAX_PATH_LENGTH];
	const char *p;
	QuietDos q;
	switch (xlate(path, buf, sizeof(buf), &p)) {
		case XP_ROOT: root_stat(st); return 0;
		case XP_NONE: return -1;
	}
	return ::stat(p, st);
}

int xfs_access(const char *path, int mode)
{
	if (!vmode)
		return ::access(path, mode);
	char buf[MAX_PATH_LENGTH];
	const char *p;
	QuietDos q;
	switch (xlate(path, buf, sizeof(buf), &p)) {
		case XP_ROOT:
			if ((mode & W_OK) && !shared_dir[0]) {
				errno = EACCES;
				return -1;
			}
			return 0;
		case XP_NONE: return -1;
	}
	return ::access(p, mode);
}

int xfs_open(const char *path, int flags, int mode)
{
	if (!vmode)
		return ::open(path, flags, mode);
	char buf[MAX_PATH_LENGTH];
	const char *p;
	QuietDos q;
	switch (xlate(path, buf, sizeof(buf), &p)) {
		case XP_ROOT:
		case XP_VOLUME: errno = EISDIR; return -1;
		case XP_NONE: return -1;
	}
	return ::open(p, flags, mode);
}

int xfs_creat(const char *path, int mode)
{
	return xfs_open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
}

int xfs_mkdir(const char *path, int mode)
{
	if (!vmode)
		return ::mkdir(path, mode);
	char buf[MAX_PATH_LENGTH];
	const char *p;
	QuietDos q;
	switch (xlate(path, buf, sizeof(buf), &p)) {
		case XP_ROOT:
		case XP_VOLUME: errno = EEXIST; return -1;
		case XP_NONE: return -1;
	}
	return ::mkdir(p, mode);
}

struct xfs_dir_s {
	DIR *real;				// a real directory, or the Shared drawer after the volumes
	int root;				// 1: the virtual root
	int pos;				// next volume to return
	int nv;
	char names[MAX_VVOLS][VROOT_NAME_MAX + 1];
	struct dirent ent;
};

xfs_dir *xfs_opendir(const char *path)
{
	char buf[MAX_PATH_LENGTH];
	const char *p = path;
	int k = XP_REAL;
	QuietDos q;
	if (vmode) {
		k = xlate(path, buf, sizeof(buf), &p);
		if (k == XP_NONE)
			return NULL;
	}
	xfs_dir *d = (xfs_dir *)malloc(sizeof(xfs_dir));
	if (!d) {
		errno = ENOMEM;
		return NULL;
	}
	d->root = k == XP_ROOT;
	d->pos = d->nv = 0;
	d->real = NULL;
	if (d->root) {
		vols_refresh();
		for (int i = 0; i < nvols; i++)
			strcpy(d->names[d->nv++], vols[i].mac);
		if (shared_dir[0])
			d->real = ::opendir(shared_dir);
		return d;
	}
	d->real = ::opendir(p);
	if (!d->real) {
		free(d);
		return NULL;
	}
	return d;
}

struct dirent *xfs_readdir(xfs_dir *d)
{
	if (d->root && d->pos < d->nv) {
		memset(&d->ent, 0, sizeof(d->ent));
		strcpy(d->ent.d_name, d->names[d->pos++]);
		d->ent.d_namlen = strlen(d->ent.d_name);
		d->ent.d_type = DT_DIR;
		return &d->ent;
	}
	if (!d->real)
		return NULL;
	QuietDos q;
	for (;;) {
		struct dirent *de = ::readdir(d->real);
		if (!de || !d->root)
			return de;
		bool hidden = false;		// a Shared entry with the name of a volume is not reachable
		for (int i = 0; i < d->nv && !hidden; i++)
			hidden = vroot_same(d->names[i], de->d_name);
		if (!hidden)
			return de;
	}
}

int xfs_closedir(xfs_dir *d)
{
	if (!d)
		return -1;
	if (d->real)
		::closedir(d->real);
	free(d);
	return 0;
}

void extfs_init(void)
{
	vmode = vroot_pref_is_all(PrefsFindString("extfs"));
	if (vmode) {
		find_shared();
		vols_refresh(true, true);
	}
}


/*
 *  Deinitialization
 */

void extfs_exit(void)
{
}


/*
 *  Add component to path name
 */

void add_path_component(char *path, const char *component)
{
	AddPart(path, (char *)component, MAX_PATH_LENGTH);
}


/*
 *  Finder info and resource forks are kept in helper files
 *
 *  Finder info:
 *    /path/.finf/file
 *  Resource fork:
 *    /path/.rsrc/file
 *
 *  The .finf files store a FInfo/DInfo, followed by a FXInfo/DXInfo
 *  (16+16 bytes)
 */

static void make_helper_path(const char *src, char *dest, const char *add, bool only_dir = false)
{
	dest[0] = 0;

	// Get pointer to last component of path
	const char *last_part = FilePart((char *)src);

	// Copy everything before
	strncpy(dest, src, last_part-src);
	dest[last_part-src] = 0;

	// Add additional component
	AddPart(dest, (char *)add, MAX_PATH_LENGTH);

	// Add last component
	if (!only_dir)
		AddPart(dest, (char *)last_part, MAX_PATH_LENGTH);
}

static int create_helper_dir(const char *path, const char *add)
{
	char helper_dir[MAX_PATH_LENGTH];
	make_helper_path(path, helper_dir, add, true);
	if (helper_dir[strlen(helper_dir) - 1] == '/')	// Remove trailing "/"
		helper_dir[strlen(helper_dir) - 1] = 0;
	return xfs_mkdir(helper_dir, 0777);
}

static int open_helper(const char *path, const char *add, int flag)
{
	char helper_path[MAX_PATH_LENGTH];
	make_helper_path(path, helper_path, add);

	if ((flag & O_ACCMODE) == O_RDWR || (flag & O_ACCMODE) == O_WRONLY)
		flag |= O_CREAT;
	int fd = xfs_open(helper_path, flag, 0666);
	if (fd < 0) {
		if (errno == ENOENT && (flag & O_CREAT)) {
			// One path component was missing, probably the helper
			// directory. Try to create it and re-open the file.
			int ret = create_helper_dir(path, add);
			if (ret < 0)
				return ret;
			fd = xfs_open(helper_path, flag, 0666);
		}
	}
	return fd;
}

static int open_finf(const char *path, int flag)
{
	return open_helper(path, ".finf/", flag);
}

static int open_rsrc(const char *path, int flag)
{
	return open_helper(path, ".rsrc/", flag);
}


/*
 *  Get/set finder type/creator for file specified by full path
 */

struct ext2type {
	const char *ext;
	uint32 type;
	uint32 creator;
};

static const ext2type e2t_translation[] = {
	{".z", FOURCC('Z','I','V','M'), FOURCC('L','Z','I','V')},
	{".gz", FOURCC('G','z','i','p'), FOURCC('G','z','i','p')},
	{".hqx", FOURCC('T','E','X','T'), FOURCC('S','I','T','x')},
	{".bin", FOURCC('T','E','X','T'), FOURCC('S','I','T','x')},
	{".pdf", FOURCC('P','D','F',' '), FOURCC('C','A','R','O')},
	{".ps", FOURCC('T','E','X','T'), FOURCC('t','t','x','t')},
	{".sit", FOURCC('S','I','T','!'), FOURCC('S','I','T','x')},
	{".tar", FOURCC('T','A','R','F'), FOURCC('T','A','R',' ')},
	{".uu", FOURCC('T','E','X','T'), FOURCC('S','I','T','x')},
	{".uue", FOURCC('T','E','X','T'), FOURCC('S','I','T','x')},
	{".zip", FOURCC('Z','I','P',' '), FOURCC('Z','I','P',' ')},
	{".8svx", FOURCC('8','S','V','X'), FOURCC('S','N','D','M')},
	{".aifc", FOURCC('A','I','F','C'), FOURCC('T','V','O','D')},
	{".aiff", FOURCC('A','I','F','F'), FOURCC('T','V','O','D')},
	{".au", FOURCC('U','L','A','W'), FOURCC('T','V','O','D')},
	{".mid", FOURCC('M','I','D','I'), FOURCC('T','V','O','D')},
	{".midi", FOURCC('M','I','D','I'), FOURCC('T','V','O','D')},
	{".mp2", FOURCC('M','P','G',' '), FOURCC('T','V','O','D')},
	{".mp3", FOURCC('M','P','G',' '), FOURCC('T','V','O','D')},
	{".wav", FOURCC('W','A','V','E'), FOURCC('T','V','O','D')},
	{".bmp", FOURCC('B','M','P','f'), FOURCC('o','g','l','e')},
	{".gif", FOURCC('G','I','F','f'), FOURCC('o','g','l','e')},
	{".lbm", FOURCC('I','L','B','M'), FOURCC('G','K','O','N')},
	{".ilbm", FOURCC('I','L','B','M'), FOURCC('G','K','O','N')},
	{".jpg", FOURCC('J','P','E','G'), FOURCC('o','g','l','e')},
	{".jpeg", FOURCC('J','P','E','G'), FOURCC('o','g','l','e')},
	{".pict", FOURCC('P','I','C','T'), FOURCC('o','g','l','e')},
	{".png", FOURCC('P','N','G','f'), FOURCC('o','g','l','e')},
	{".sgi", FOURCC('.','S','G','I'), FOURCC('o','g','l','e')},
	{".tga", FOURCC('T','P','I','C'), FOURCC('o','g','l','e')},
	{".tif", FOURCC('T','I','F','F'), FOURCC('o','g','l','e')},
	{".tiff", FOURCC('T','I','F','F'), FOURCC('o','g','l','e')},
	{".htm", FOURCC('T','E','X','T'), FOURCC('M','O','S','S')},
	{".html", FOURCC('T','E','X','T'), FOURCC('M','O','S','S')},
	{".txt", FOURCC('T','E','X','T'), FOURCC('t','t','x','t')},
	{".rtf", FOURCC('T','E','X','T'), FOURCC('M','S','W','D')},
	{".c", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".cc", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".cpp", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".cxx", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".h", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".hh", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".hpp", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".hxx", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".s", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".i", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".mpg", FOURCC('M','P','E','G'), FOURCC('T','V','O','D')},
	{".mpeg", FOURCC('M','P','E','G'), FOURCC('T','V','O','D')},
	{".mov", FOURCC('M','o','o','V'), FOURCC('T','V','O','D')},
	{".fli", FOURCC('F','L','I',' '), FOURCC('T','V','O','D')},
	{".avi", FOURCC('V','f','W',' '), FOURCC('T','V','O','D')},
	{".qxd", FOURCC('X','D','O','C'), FOURCC('X','P','R','3')},
	{".hfv", FOURCC('D','D','i','m'), FOURCC('d','d','s','k')},
	{".dsk", FOURCC('D','D','i','m'), FOURCC('d','d','s','k')},
	{".img", FOURCC('r','o','h','d'), FOURCC('d','d','s','k')},
	{NULL, 0, 0}	// End marker
};

void get_finfo(const char *path, uint32 finfo, uint32 fxinfo, bool is_dir)
{
	// Set default finder info
	Mac_memset(finfo, 0, SIZEOF_FInfo);
	if (fxinfo)
		Mac_memset(fxinfo, 0, SIZEOF_FXInfo);
	WriteMacInt16(finfo + fdFlags, DEFAULT_FINDER_FLAGS);
	WriteMacInt32(finfo + fdLocation, (uint32)-1);

	// Read Finder info file
	int fd = open_finf(path, O_RDONLY);
	if (fd >= 0) {
		ssize_t actual = read(fd, Mac2HostAddr(finfo), SIZEOF_FInfo);
		if (fxinfo)
			actual += read(fd, Mac2HostAddr(fxinfo), SIZEOF_FXInfo);
		close(fd);
		if (actual >= SIZEOF_FInfo)
			return;
	}

	// No Finder info file, translate file name extension to MacOS type/creator
	if (!is_dir) {
		int path_len = strlen(path);
		for (int i=0; e2t_translation[i].ext; i++) {
			int ext_len = strlen(e2t_translation[i].ext);
			if (path_len < ext_len)
				continue;
			if (!strcasecmp(path + path_len - ext_len, e2t_translation[i].ext)) {
				WriteMacInt32(finfo + fdType, e2t_translation[i].type);
				WriteMacInt32(finfo + fdCreator, e2t_translation[i].creator);
				break;
			}
		}
	}
}

void set_finfo(const char *path, uint32 finfo, uint32 fxinfo, bool is_dir)
{
	// Open Finder info file
	int fd = open_finf(path, O_RDWR);
	if (fd < 0)
		return;

	// Write file
	write(fd, Mac2HostAddr(finfo), SIZEOF_FInfo);
	if (fxinfo)
		write(fd, Mac2HostAddr(fxinfo), SIZEOF_FXInfo);
	close(fd);
}


/*
 *  Resource fork emulation functions
 */

uint32 get_rfork_size(const char *path)
{
	// Open resource file
	int fd = open_rsrc(path, O_RDONLY);
	if (fd < 0)
		return 0;

	// Get size
	off_t size = lseek(fd, 0, SEEK_END);
	
	// Close file and return size
	close(fd);
	return size < 0 ? 0 : size;
}

int open_rfork(const char *path, int flag)
{
	return open_rsrc(path, flag);
}

void close_rfork(const char *path, int fd)
{
	close(fd);
}


/*
 *  Read "length" bytes from file to "buffer",
 *  returns number of bytes read (or -1 on error)
 */

ssize_t extfs_read(int fd, void *buffer, size_t length)
{
	CurOpMark mark(CUROP('X', 'F', 'S', 'R'), length);
	return read(fd, buffer, length);
}


/*
 *  Write "length" bytes from "buffer" to file,
 *  returns number of bytes written (or -1 on error)
 */

ssize_t extfs_write(int fd, void *buffer, size_t length)
{
	CurOpMark mark(CUROP('X', 'F', 'S', 'W'), length);
	return write(fd, buffer, length);
}


// remove() / rmdir() / rename() on extfs paths; the root and the volumes cannot go or be renamed
static int x_path(const char *path, char *buf, int size, const char **p)
{
	if (!vmode) {
		*p = path;
		return 0;
	}
	switch (xlate(path, buf, size, p)) {
		case XP_ROOT:
		case XP_VOLUME: errno = EACCES; return -1;
		case XP_NONE: return -1;
	}
	return 0;
}

static int x_remove(const char *path)
{
	char buf[MAX_PATH_LENGTH];
	const char *p;
	QuietDos q;
	if (x_path(path, buf, sizeof(buf), &p) < 0)
		return -1;
	return remove(p);
}

static int x_rmdir(const char *path)
{
	char buf[MAX_PATH_LENGTH];
	const char *p;
	QuietDos q;
	if (x_path(path, buf, sizeof(buf), &p) < 0)
		return -1;
	return rmdir(p);
}

static int x_rename(const char *from, const char *to)
{
	char b1[MAX_PATH_LENGTH], b2[MAX_PATH_LENGTH];
	const char *p1, *p2;
	QuietDos q;
	if (x_path(from, b1, sizeof(b1), &p1) < 0 || x_path(to, b2, sizeof(b2), &p2) < 0)
		return -1;
	return rename(p1, p2);
}


/*
 *  Remove file/directory (and associated helper files),
 *  returns false on error (and sets errno)
 */

bool extfs_remove(const char *path)
{
	// Remove helpers first, don't complain if this fails
	char helper_path[MAX_PATH_LENGTH];
	make_helper_path(path, helper_path, ".finf/", false);
	x_remove(helper_path);
	make_helper_path(path, helper_path, ".rsrc/", false);
	x_remove(helper_path);

	// Now remove file or directory (and helper directories in the directory)
	if (x_remove(path) < 0) {
		if (errno == EISDIR || errno == ENOTEMPTY) {
			helper_path[0] = 0;
			strncpy(helper_path, path, MAX_PATH_LENGTH-1);
			add_path_component(helper_path, ".finf");
			x_rmdir(helper_path);
			helper_path[0] = 0;
			strncpy(helper_path, path, MAX_PATH_LENGTH-1);
			add_path_component(helper_path, ".rsrc");
			x_rmdir(helper_path);
			return x_rmdir(path) == 0;
		} else
			return false;
	}
	return true;
}


/*
 *  Rename/move file/directory (and associated helper files),
 *  returns false on error (and sets errno)
 */

// Copy one file between extfs paths; false (and nothing left at "to") when it fails
static bool x_copy(const char *from, const char *to)
{
	int in = xfs_open(from, O_RDONLY);
	if (in < 0)
		return false;
	int out = xfs_open(to, O_WRONLY | O_CREAT | O_TRUNC, 0666);
	if (out < 0) {
		close(in);
		return false;
	}
	static char buf[16384];
	bool ok = true;
	for (;;) {
		ssize_t n = read(in, buf, sizeof(buf));
		if (n < 0) {
			ok = false;
			break;
		}
		if (n == 0)
			break;
		if (write(out, buf, n) != n) {
			ok = false;
			break;
		}
	}
	close(in);
	close(out);
	if (!ok)
		x_remove(to);
	return ok;
}

// With "All Amiga drives" the Finder moves a file from one drive's folder to another inside
// one Mac volume, which AmigaDOS cannot rename across: copy the file and its helpers, then
// delete the original. Folders are not moved this way (the Finder reports the error).
static bool move_by_copy(const char *old_path, const char *new_path)
{
	struct stat st;
	if (xfs_stat(old_path, &st) < 0 || !S_ISREG(st.st_mode) || xfs_stat(new_path, &st) == 0)
		return false;
	if (!x_copy(old_path, new_path))
		return false;
	static const char *const helpers[] = { ".finf/", ".rsrc/" };
	for (int i = 0; i < 2; i++) {
		char from[MAX_PATH_LENGTH], to[MAX_PATH_LENGTH];
		make_helper_path(old_path, from, helpers[i], false);
		make_helper_path(new_path, to, helpers[i], false);
		if (xfs_stat(from, &st) == 0) {
			create_helper_dir(new_path, helpers[i]);
			x_copy(from, to);
		}
	}
	extfs_remove(old_path);
	return true;
}

bool extfs_rename(const char *old_path, const char *new_path)
{
	// Rename helpers first, don't complain if this fails
	char old_helper_path[MAX_PATH_LENGTH], new_helper_path[MAX_PATH_LENGTH];
	make_helper_path(old_path, old_helper_path, ".finf/", false);
	make_helper_path(new_path, new_helper_path, ".finf/", false);
	create_helper_dir(new_path, ".finf/");
	x_rename(old_helper_path, new_helper_path);
	make_helper_path(old_path, old_helper_path, ".rsrc/", false);
	make_helper_path(new_path, new_helper_path, ".rsrc/", false);
	create_helper_dir(new_path, ".rsrc/");
	x_rename(old_helper_path, new_helper_path);

	// Now rename file
	if (x_rename(old_path, new_path) == 0)
		return true;
	int err = errno;
	if (vmode && move_by_copy(old_path, new_path))
		return true;
	errno = err;
	return false;
}


/*
 *  ftruncate() is missing from libnix
 */

int ftruncate(int fd, off_t size)
{
	// libnix keeps a pointer to a descriptor per fd, the DOS handle is inside it.
	// (Passing the table entry itself did nothing: SetEOF never changed a file.)
	StdFileDes *d = _lx_fhfromfd(fd);
	if (!d) {
		errno = EBADF;
		return -1;
	}
	if (SetFileSize(d->lx_fh, size, OFFSET_BEGINNING) >= 0)
		return 0;
	// A file system that cannot make a file longer: the next write will
	struct stat st;
	if (fstat(fd, &st) == 0 && size >= st.st_size)
		return 0;
	errno = EIO;
	return -1;
}


/*
 *  File name encoding conversion: Amiga ISO-8859-1 <-> Mac Roman, characters without a twin as
 *  %XX, so every name converts back to itself (extfsname.h, tests/extfsname_test.c). extfs.cpp
 *  keeps a Mac '/' as ':' in its Mac-side names (cstr2pstr/strn2cstr swap them), so ':' here is
 *  the Mac's '/', which becomes %2F on the Amiga. The result lives in a static buffer until the
 *  next call; extfs.cpp copies it at once.
 */

const char *host_encoding_to_macroman(const char *filename)
{
	static char buf[EXTFSNAME_MACMAX + 1];
	fsname_amiga_to_mac(filename, buf);
	for (char *p = buf; *p; p++)
		if (*p == '/')
			*p = ':';
	return buf;
}

const char *macroman_to_host_encoding(const char *filename)
{
	static char buf[3 * EXTFSNAME_MACMAX + 1];
	char mac[EXTFSNAME_MACMAX + 1];
	int i;
	for (i = 0; filename[i] && i < EXTFSNAME_MACMAX; i++)
		mac[i] = filename[i] == ':' ? '/' : filename[i];
	mac[i] = 0;
	fsname_mac_to_amiga(mac, buf, sizeof(buf));
	return buf;
}
