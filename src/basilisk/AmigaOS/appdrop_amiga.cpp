/*
 *  appdrop_amiga.cpp - drag and drop from Workbench onto the Amitosh window (pref "appdrop")
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *  Design: appdrop_amiga.h. Pure parts (mount or copy, names, limits): mountcmd.cpp.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <workbench/workbench.h>
#include <workbench/startup.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/wb.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <inline/wb.h>

#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "macos_util.h"
#include "rom_patches.h"
#include "imagefmt.h"
#include "mountcmd.h"
#define XFS_NO_MACROS
#include "extfs_amiga.h"
#include "appdrop_amiga.h"

extern "C" void hlog(const char *, ...);		// kprintf.c: processes only (not the emulation task)
extern "C" void mlog(const char *, ...);		// kprintf.c: queued, any context
extern void KeepCodeResident(const char *why);	// main_amiga.cpp

struct Library *WorkbenchBase = NULL;			// presenter process only

#define BARRIER() __asm__ __volatile__("" : : : "memory")
#define PATH_MAX_LEN 256
#define COPY_BUF (32 * 1024)

static bool drop_on = false;
static char drop_dir[300];			// where copies go, "" = nowhere
static char drop_where[80];			// the same for people: "Amiga/Dropped"

// ---- the drop process ----

struct drop_job {
	struct Message msg;			// mn_ReplyPort NULL: the drop process frees the job; else it replies
	int count;
	int left_out;				// icons beyond DROP_MAX_ITEMS
	int mount_only;				// a second Amitosh hands over an image: mount it, never copy
	int result;				// mount_only: R_MOUNTING, R_REFUSED or R_FAILED of the first path
	char path[DROP_MAX_ITEMS][PATH_MAX_LEN];
};

static struct Process *volatile worker = NULL;
static struct MsgPort *volatile worker_port = NULL;
static volatile int worker_ready = 0, worker_ended = 0, worker_quit = 0;
static UBYTE *copy_buf = NULL;

// ---- worker -> emulation task (single writer, single reader) ----

enum { EV_LOG = 1, EV_MOUNT = 2 };
struct drop_event {
	int type;
	char text[300];			// EV_LOG: the line; EV_MOUNT: the image path
};
#define EVQ 16
static drop_event evq[EVQ];
static volatile ULONG ev_head = 0, ev_tail = 0;	// head: written by the worker; tail: by the emulation task
volatile int appdrop_pending = 0;
static volatile int nm_queued = 0;			// our notification record is in the Mac's queue
static uint32 irq_wait = 0;
static volatile int shutdown_wanted = 0;	// the Amiga asked the Mac to shut down (quit requester)

// Any process: the Mac is to do Special > Shut Down at its next task time (rom_patches.cpp:
// the response procedure of the task time notification calls ShutDwnPower)
void appdrop_request_shutdown(void)
{
	shutdown_wanted = 1;
	BARRIER();
	appdrop_pending = 1;
}

// Any process: the user went back to the Mac before it took the request
int appdrop_cancel_shutdown(void)
{
	const int was = shutdown_wanted;
	shutdown_wanted = 0;
	return was;
}

// Emulation task, at Mac task time: 1 once after appdrop_request_shutdown()
int appdrop_take_shutdown(void)
{
	if (!shutdown_wanted)
		return 0;
	shutdown_wanted = 0;
	mlog("QUIT step: Amiga asked for a Mac Shut Down: the Finder is brought to the front and asked to Shut Down");
	return 1;
}

// ---- status for the window title (written by the worker and the emulation task) ----

static char status_text[120];
static volatile ULONG status_seq = 0;
static volatile int status_busy = 0;			// 1 = stays until replaced, 0 = disappears after a while

static void set_status(int busy, const char *fmt, ...)
{
	char t[120];
	va_list ap;
	va_start(ap, fmt);
	vsprintf(t, fmt, ap);			// callers bound every %s
	va_end(ap);
	t[sizeof(t) - 1] = 0;
	Forbid();
	strcpy(status_text, t);
	status_busy = busy;
	status_seq++;
	Permit();
}

// Queue an event for Mac task time. Worker only; waits while the queue is full.
static void post_event(int type, const char *text)
{
	for (int guard = 0; ev_head - ev_tail >= EVQ && guard < 250 && !worker_quit; guard++) {
		appdrop_pending = 1;
		Delay(2);
	}
	if (ev_head - ev_tail >= EVQ) {		// the Mac takes nothing (hung, or still starting)
		hlog("DROP event queue full, dropped: %s", text);
		return;
	}
	drop_event *e = &evq[ev_head % EVQ];
	e->type = type;
	strncpy(e->text, text, sizeof(e->text) - 1);
	e->text[sizeof(e->text) - 1] = 0;
	BARRIER();
	ev_head++;
	appdrop_pending = 1;
}

// One line into the host log and into the Mac log (Amitosh Control, Agent tab)
static void say(const char *fmt, ...)
{
	char t[400];
	va_list ap;
	va_start(ap, fmt);
	vsprintf(t, fmt, ap);
	va_end(ap);
	t[sizeof(t) - 1] = 0;
	hlog("DROP %s", t);
	char m[310];
	sprintf(m, "DROP: %.290s", t);
	post_event(EV_LOG, m);
}

// The last part of a path, for short messages
static const char *leaf(const char *path)
{
	const char *b = path;
	for (const char *p = path; *p; p++)
		if ((*p == ':' || *p == '/') && p[1])
			b = p + 1;
	return b;
}

// ===========================================================================
//  The drop process
// ===========================================================================

// Is "inner" the same as "outer" or inside it?
static bool lock_inside(BPTR inner, BPTR outer)
{
	BPTR l = DupLock(inner);
	for (int guard = 0; l && guard < 64; guard++) {
		if (SameLock(l, outer) == LOCK_SAME) {
			UnLock(l);
			return true;
		}
		BPTR p = ParentDir(l);
		UnLock(l);
		l = p;
	}
	if (l)
		UnLock(l);
	return false;
}

// The drop folder, created on first use. 0 = not there (text said).
static BPTR open_drop_dir(void)
{
	BPTR l = Lock((STRPTR)drop_dir, ACCESS_READ);
	if (!l) {
		l = CreateDir((STRPTR)drop_dir);
		if (l) {
			UnLock(l);
			l = Lock((STRPTR)drop_dir, ACCESS_READ);
			hlog("DROP created the drop folder %s", drop_dir);
		}
	}
	if (!l)
		say("cannot open or create the drop folder %.200s (DOS error %ld)", drop_dir, (long)IoErr());
	return l;
}

// dir + name -> out (PATH_MAX_LEN)
static bool join(const char *dir, const char *name, char *out)
{
	if (strlen(dir) >= PATH_MAX_LEN)
		return false;
	strcpy(out, dir);
	return AddPart((STRPTR)out, (STRPTR)name, PATH_MAX_LEN) != 0;
}

// A name in dir that is not taken yet, made from src. false = none found.
static bool free_name(const char *dir, const char *src, char *name, char *full)
{
	for (int n = 1; n < 100; n++) {
		drop_name(src, n, name, DROP_NAME_MAX + 1);
		if (!join(dir, name, full))
			return false;
		BPTR l = Lock((STRPTR)full, ACCESS_READ);
		if (!l)
			return IoErr() == ERROR_OBJECT_NOT_FOUND;
		UnLock(l);
	}
	return false;
}

// Copy one file. false = failed (said, partial copy deleted)
static bool copy_file(const char *src, const char *dst, uint32 size, const struct DateStamp *date,
		      const char *label)
{
	BPTR in = Open((STRPTR)src, MODE_OLDFILE);
	if (!in) {
		say("cannot open %.200s (DOS error %ld)", src, (long)IoErr());
		return false;
	}
	BPTR out = Open((STRPTR)dst, MODE_NEWFILE);
	if (!out) {
		say("cannot create %.200s (DOS error %ld)", dst, (long)IoErr());
		Close(in);
		return false;
	}
	uint32 done = 0, shown = 0;
	bool ok = true;
	LONG err = 0;
	for (;;) {
		if (worker_quit) {
			ok = false;
			err = ERROR_BREAK;
			break;
		}
		LONG n = Read(in, copy_buf, COPY_BUF);
		if (n < 0) {
			ok = false;
			err = IoErr();
			break;
		}
		if (n == 0)
			break;
		if (Write(out, copy_buf, n) != n) {
			ok = false;
			err = IoErr();
			break;
		}
		done += n;
		if (label && size > 1024 * 1024 && done - shown >= 512 * 1024) {
			shown = done;
			set_status(1, "Amitosh - copying %.60s, %ld%%", label, (long)(done / (size / 100 + 1)));
		}
	}
	Close(in);
	if (!Close(out) && ok) {
		ok = false;
		err = IoErr();
	}
	if (!ok) {
		DeleteFile((STRPTR)dst);
		say("copying %.120s failed (DOS error %ld%s), nothing left behind", src, (long)err,
			err == ERROR_DISK_FULL ? ", disk full" : "");
		return false;
	}
	if (date)
		SetFileDate((STRPTR)dst, (struct DateStamp *)date);
	return true;
}

static bool is_icon(const char *name)
{
	static const char ext[] = ".info";
	int n = strlen(name);
	if (n <= 5)
		return false;
	for (int i = 0; i < 5; i++) {
		char c = name[n - 5 + i];
		if (c >= 'A' && c <= 'Z')
			c += 32;
		if (c != ext[i])
			return false;
	}
	return true;
}

// Size of a drawer: files and drawers in it, bytes, nesting. Stops early once a limit is passed.
static void measure(BPTR dir, int depth, uint32 *files, uint64 *bytes, int *maxdepth, bool *bad)
{
	if (depth > *maxdepth)
		*maxdepth = depth;
	if (drop_tree_verdict(*files, *bytes, *maxdepth) != DROP_OK || *bad || worker_quit)
		return;
	struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
	if (!fib || !Examine(dir, fib)) {
		*bad = true;
		if (fib)
			FreeDosObject(DOS_FIB, fib);
		return;
	}
	while (ExNext(dir, fib)) {
		if (fib->fib_DirEntryType > 0) {
			(*files)++;
			BPTR old = CurrentDir(dir);
			BPTR sub = Lock((STRPTR)fib->fib_FileName, ACCESS_READ);
			CurrentDir(old);
			if (!sub) {
				*bad = true;
				break;
			}
			measure(sub, depth + 1, files, bytes, maxdepth, bad);
			UnLock(sub);
		} else if (!is_icon(fib->fib_FileName)) {
			(*files)++;
			*bytes += (uint32)fib->fib_Size;
		}
		if (drop_tree_verdict(*files, *bytes, *maxdepth) != DROP_OK || *bad)
			break;
	}
	FreeDosObject(DOS_FIB, fib);
}

// Copy the contents of drawer src (locked) into the existing drawer dst. Icons (.info) are left
// out: the Mac would show them as files. Counts what was copied.
static bool copy_tree(BPTR dir, const char *src, const char *dst, uint32 *files)
{
	struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
	char *s = (char *)AllocVec(2 * PATH_MAX_LEN, MEMF_ANY);
	if (!fib || !s || !Examine(dir, fib)) {
		if (fib)
			FreeDosObject(DOS_FIB, fib);
		if (s)
			FreeVec(s);
		say("cannot read the drawer %.200s", src);
		return false;
	}
	char *d = s + PATH_MAX_LEN;
	bool ok = true;
	while (ok && !worker_quit && ExNext(dir, fib)) {
		if (fib->fib_DirEntryType < 0 && is_icon(fib->fib_FileName))
			continue;
		char name[DROP_NAME_MAX + 1];
		// names are cut to 31 characters for the Mac: two long ones may become the same
		if (!join(src, fib->fib_FileName, s) || !free_name(dst, fib->fib_FileName, name, d)) {
			say("path too long, or no free name, in %.200s", src);
			ok = false;
			break;
		}
		if (fib->fib_DirEntryType > 0) {
			BPTR sub = Lock((STRPTR)s, ACCESS_READ);
			BPTR made = sub ? CreateDir((STRPTR)d) : 0;
			if (!made) {
				say("cannot create the folder %.200s (DOS error %ld)", d, (long)IoErr());
				ok = false;
			} else {
				UnLock(made);
				ok = copy_tree(sub, s, d, files);
			}
			if (sub)
				UnLock(sub);
		} else {
			ok = copy_file(s, d, fib->fib_Size, &fib->fib_Date, NULL);
			if (ok)
				(*files)++;
		}
	}
	FreeDosObject(DOS_FIB, fib);
	FreeVec(s);
	return ok;
}

enum { R_COPIED, R_MOUNTING, R_REFUSED, R_FAILED };

static int drop_one(const char *path, int index, int count, bool mount_only)
{
	char name[DROP_NAME_MAX + 1], full[PATH_MAX_LEN];
	set_status(1, "Amitosh - %.60s (%ld of %ld)", leaf(path), (long)index, (long)count);

	BPTR lock = Lock((STRPTR)path, ACCESS_READ);
	if (!lock) {
		say("cannot find %.200s (DOS error %ld)", path, (long)IoErr());
		return R_FAILED;
	}
	struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
	if (!fib || !Examine(lock, fib)) {
		if (fib)
			FreeDosObject(DOS_FIB, fib);
		UnLock(lock);
		say("cannot examine %.200s", path);
		return R_FAILED;
	}
	int result = R_FAILED;
	const bool is_dir = fib->fib_DirEntryType > 0;

	if (!is_dir) {
		// A Mac disk or CD image is mounted where it is, read-only
		static uint8 hdr[IMGFMT_HDR_BYTES];
		uint32 hn = 0;
		BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
		if (fh) {
			LONG n = Read(fh, hdr, sizeof(hdr));
			if (n > 0)
				hn = n;
			Close(fh);
		}
		if (drop_classify(path, (uint32)fib->fib_Size, hdr, hn) == DROP_MOUNT) {
			say("%.200s is a disk image: mounting it read-only", path);
			post_event(EV_MOUNT, path);
			FreeDosObject(DOS_FIB, fib);
			UnLock(lock);
			return R_MOUNTING;
		}
	}
	if (mount_only) {
		say("%.200s is not a Mac disk image: not mounted", path);
		FreeDosObject(DOS_FIB, fib);
		UnLock(lock);
		return R_REFUSED;
	}

	if (!drop_dir[0]) {
		say("%.120s not copied: no folder the Mac can see (switch on \"Amiga drives on the Mac\" "
			"or set the pref dropdir)", leaf(path));
		FreeDosObject(DOS_FIB, fib);
		UnLock(lock);
		return R_REFUSED;
	}
	BPTR dest = open_drop_dir();
	if (!dest) {
		FreeDosObject(DOS_FIB, fib);
		UnLock(lock);
		return R_FAILED;
	}

	if (!is_dir) {
		BPTR parent = ParentDir(lock);
		bool there = parent && SameLock(parent, dest) == LOCK_SAME;
		if (parent)
			UnLock(parent);
		if (there) {
			say("%.200s is in the drop folder already", path);
			result = R_REFUSED;
		} else if (!free_name(drop_dir, path, name, full)) {
			say("no free name for %.120s in %.120s", leaf(path), drop_dir);
		} else if (copy_file(path, full, fib->fib_Size, &fib->fib_Date, name)) {
			say("copied %.140s to %.60s/%.31s (%lu bytes)", path, drop_where, name, (unsigned long)fib->fib_Size);
			result = R_COPIED;
		}
	} else {
		uint32 files = 0;
		uint64 bytes = 0;
		int depth = 0;
		bool bad = false;
		const int plen = strlen(path);
		if (plen && path[plen - 1] == ':') {
			say("%.120s is a whole disk: not copied (drop a drawer or files)", path);
			result = R_REFUSED;
		} else if (lock_inside(dest, lock)) {
			say("%.120s holds the drop folder itself: not copied", path);
			result = R_REFUSED;
		} else {
			set_status(1, "Amitosh - measuring %.60s", leaf(path));
			measure(lock, 1, &files, &bytes, &depth, &bad);
			int v = drop_tree_verdict(files, bytes, depth);
			if (bad)
				say("cannot read all of the drawer %.200s: not copied", path);
			else if (v != DROP_OK) {
				say("the drawer %.150s is not copied: %s (the limit for drawers; copy it on the Amiga "
					"or drop the files)", path, drop_verdict_text(v));
				result = R_REFUSED;
			} else if (!free_name(drop_dir, path, name, full)) {
				say("no free name for %.120s in %.120s", leaf(path), drop_dir);
			} else {
				BPTR made = CreateDir((STRPTR)full);
				if (!made)
					say("cannot create the folder %.200s (DOS error %ld)", full, (long)IoErr());
				else {
					UnLock(made);
					set_status(1, "Amitosh - copying the drawer %.60s", leaf(path));
					uint32 copied = 0;
					if (copy_tree(lock, path, full, &copied)) {
						say("copied the drawer %.140s to %.60s/%.31s (%lu files, %lu KB)", path,
							drop_where, name, (unsigned long)copied, (unsigned long)(bytes / 1024));
						result = R_COPIED;
					} else
						say("the drawer %.150s was copied only in part (into %.31s)", path, name);
				}
			}
		}
	}
	UnLock(dest);
	FreeDosObject(DOS_FIB, fib);
	UnLock(lock);
	return result;
}

static void run_job(drop_job *job)
{
	int copied = 0, mounting = 0, refused = 0, failed = 0;
	if (job->mount_only)
		hlog("DROP an image handed over by a second Amitosh start: %.200s", job->path[0]);
	else
		hlog("DROP %ld icon(s) dropped on the Mac window", (long)job->count);
	job->result = R_FAILED;
	for (int i = 0; i < job->count && !worker_quit; i++) {
		const int r = drop_one(job->path[i], i + 1, job->count, job->mount_only != 0);
		if (i == 0)
			job->result = r;
		switch (r) {
			case R_COPIED: copied++; break;
			case R_MOUNTING: mounting++; break;
			case R_REFUSED: refused++; break;
			default: failed++; break;
		}
	}
	if (job->left_out)
		say("%ld more icons were left out (at most %ld per drop)", (long)job->left_out, (long)DROP_MAX_ITEMS);
	char t[100];
	t[0] = 0;
	if (copied)
		sprintf(t + strlen(t), "%ld copied to %.40s", (long)copied, drop_where);
	if (mounting)
		sprintf(t + strlen(t), "%s%ld image%s mounting", t[0] ? ", " : "", (long)mounting, mounting > 1 ? "s" : "");
	if (refused + failed)
		sprintf(t + strlen(t), "%s%ld not done (see the Mac log)", t[0] ? ", " : "", (long)(refused + failed));
	if (!t[0])
		strcpy(t, "nothing to do");
	set_status(0, "Amitosh - %s", t);
}

static __saveds void worker_func(void)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	me->pr_WindowPtr = (APTR)-1;		// no "insert volume" requester behind the Mac window
	struct MsgPort *port = CreateMsgPort();
	copy_buf = (UBYTE *)AllocVec(COPY_BUF, MEMF_ANY);
	if (!port || !copy_buf) {
		if (port)
			DeleteMsgPort(port);
		if (copy_buf)
			FreeVec(copy_buf);
		copy_buf = NULL;
		Forbid();
		worker_ready = 1;
		worker_ended = 1;
		return;
	}
	worker_port = port;
	BARRIER();
	worker_ready = 1;
	// started at 0 so that a slow, busy machine still gets here before AppDropInit()
	// gives up (68020 guest: at -1 it never ran within the wait); copies run at -1
	SetTaskPri(&me->pr_Task, -1);

	while (!worker_quit) {
		Wait((1UL << port->mp_SigBit) | SIGBREAKF_CTRL_C);
		drop_job *job;
		while (!worker_quit && (job = (drop_job *)GetMsg(port)) != NULL) {
			run_job(job);
			if (job->msg.mn_ReplyPort)
				ReplyMsg(&job->msg);		// a second Amitosh waits for it and frees it
			else
				FreeVec(job);
		}
	}

	Forbid();
	worker_port = NULL;
	Permit();
	drop_job *job;
	while ((job = (drop_job *)GetMsg(port)) != NULL) {
		if (job->msg.mn_ReplyPort) {
			job->result = R_FAILED;
			ReplyMsg(&job->msg);
		} else
			FreeVec(job);
	}
	DeleteMsgPort(port);
	FreeVec(copy_buf);
	copy_buf = NULL;
	Forbid();			// nothing may run between the flag and our end
	worker_ended = 1;
}

void AppDropInit(void)
{
	drop_on = PrefsFindBool("appdrop");
	if (!drop_on) {
		hlog("INIT appdrop: off (pref appdrop false)");
		return;
	}
	const char *pref = PrefsFindString("dropdir");
	drop_dir[0] = 0;
	if (pref && *pref && strlen(pref) < 250) {
		strcpy(drop_dir, pref);
		sprintf(drop_where, "%.70s", pref);
	} else {
		const char *x = extfs_host_dir(PrefsFindString("extfs"));	// "*": the Shared drawer
		if (x && *x && strlen(x) < 250) {
			strcpy(drop_dir, x);
			AddPart((STRPTR)drop_dir, (STRPTR)"Dropped", sizeof(drop_dir));
			strcpy(drop_where, "Amiga/Dropped");
		}
	}
	worker_ready = worker_ended = worker_quit = 0;
	worker = CreateNewProcTags(
		NP_Entry, (ULONG)worker_func,
		NP_Name, (ULONG)"Amitosh drop",
		NP_Priority, 0,			// lowers itself to -1 (the emulation task's) once ready
		NP_StackSize, 16384,
		TAG_END
	);
	for (int i = 0; worker && !worker_ready && i < 250; i++)
		Delay(1);
	if (!worker_port) {
		hlog("INIT appdrop: the drop process did NOT start, drag and drop is off");
		drop_on = false;
		return;
	}
	hlog("INIT appdrop: on, copies go to %s", drop_dir[0] ? drop_dir : "(nowhere: no shared folder; images still mount)");
}

void AppDropExit(void)
{
	if (!worker)
		return;
	worker_quit = 1;
	Forbid();
	if (!worker_ended)
		Signal(&worker->pr_Task, SIGBREAKF_CTRL_C);
	Permit();
	for (int i = 0; !worker_ended && i < 150; i++)
		Delay(2);
	if (!worker_ended)
		KeepCodeResident("the drop process is still busy (a copy stuck in DOS)");
	else
		hlog("QUIT drop process ended");
	worker = NULL;
}

// ===========================================================================
//  Double-clicked images (main_amiga.cpp, BOOT=)
// ===========================================================================

int AppDropImageKind(const char *path)
{
	static uint8 hdr[IMGFMT_HDR_BYTES];
	BPTR lock = Lock((STRPTR)path, ACCESS_READ);
	if (!lock)
		return -1;
	struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
	int kind = 0;
	if (fib && Examine(lock, fib) && fib->fib_DirEntryType < 0) {
		uint32 hn = 0;
		BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
		if (fh) {
			LONG n = Read(fh, hdr, sizeof(hdr));
			if (n > 0)
				hn = n;
			Close(fh);
		}
		if (drop_classify(path, (uint32)fib->fib_Size, hdr, hn) == DROP_MOUNT)
			kind = mnt_pick_kind(path, (uint32)fib->fib_Size, hdr, hn);
	}
	if (fib)
		FreeDosObject(DOS_FIB, fib);
	UnLock(lock);
	return kind;
}

struct MsgPort *volatile *AppDropPortVar(void)
{
	return &worker_port;
}

unsigned long AppDropJobSize(void)
{
	return sizeof(drop_job);
}

int AppDropHandOver(struct MsgPort *volatile *port_var, const char *path)
{
	if (strlen(path) >= PATH_MAX_LEN)
		return APPDROP_HO_FAILED;
	struct MsgPort *reply = CreateMsgPort();
	drop_job *job = (drop_job *)AllocVec(sizeof(drop_job), MEMF_PUBLIC | MEMF_CLEAR);
	if (!reply || !job) {
		if (reply)
			DeleteMsgPort(reply);
		if (job)
			FreeVec(job);
		return APPDROP_HO_FAILED;
	}
	job->msg.mn_Node.ln_Type = NT_MESSAGE;
	job->msg.mn_Length = sizeof(*job);
	job->msg.mn_ReplyPort = reply;
	job->count = 1;
	job->mount_only = 1;
	strcpy(job->path[0], path);
	bool sent = false;
	Forbid();
	if (*port_var) {
		PutMsg(*port_var, &job->msg);
		sent = true;
	}
	Permit();
	if (!sent) {
		DeleteMsgPort(reply);
		FreeVec(job);
		return APPDROP_HO_NO_DROP;
	}
	// The drop process examines the file and posts the mount: a second or so. If it
	// never answers (the first Amitosh hangs), the job and the port stay allocated:
	// the drop process may still reply into them.
	for (int i = 0; i < 30 * 50; i += 5) {
		if (GetMsg(reply)) {
			const int r = job->result;
			DeleteMsgPort(reply);
			FreeVec(job);
			return r == R_MOUNTING ? APPDROP_HO_MOUNTING : r == R_REFUSED ? APPDROP_HO_NOT_IMAGE : APPDROP_HO_FAILED;
		}
		Delay(5);
	}
	return APPDROP_HO_NO_ANSWER;
}


// ===========================================================================
//  Presenter process: the AppWindow and the title bar
// ===========================================================================

static struct MsgPort *app_port = NULL;
static struct AppWindow *app_win = NULL;
static struct Window *app_for = NULL;		// the window app_win belongs to (or was refused for)
static bool told_screen = false;

unsigned long appdrop_open(void)
{
	// The presenter starts in VideoInit, before AppDropInit() has run: read the pref itself.
	// Drops that come before the drop process is ready are logged and ignored.
	if (!PrefsFindBool("appdrop"))
		return 0;
	WorkbenchBase = OpenLibrary((CONST_STRPTR)"workbench.library", 37);
	if (!WorkbenchBase) {
		hlog("PRESENTER appdrop: no workbench.library V37, no drag and drop");
		return 0;
	}
	app_port = CreateMsgPort();
	if (!app_port) {
		CloseLibrary(WorkbenchBase);
		WorkbenchBase = NULL;
		return 0;
	}
	app_for = NULL;
	return 1UL << app_port->mp_SigBit;
}

void appdrop_forget(struct Window *w)
{
	if (app_win && app_for == w) {
		RemoveAppWindow(app_win);
		app_win = NULL;
	}
	if (app_for == w)
		app_for = NULL;
}

void appdrop_sync(struct Window *w)
{
	if (!app_port || w == app_for)
		return;
	if (app_win) {
		RemoveAppWindow(app_win);
		app_win = NULL;
	}
	app_for = w;
	if (!w)
		return;
	// Workbench takes drops only on its own screen: not on an own (RTG) screen
	if (!w->WScreen || (w->WScreen->Flags & SCREENTYPE) != WBENCHSCREEN) {
		if (!told_screen)
			hlog("PRESENTER appdrop: the Mac is on its own screen, no drag and drop there (window mode only)");
		told_screen = true;
		return;
	}
	app_win = AddAppWindowA(1, 0, w, app_port, NULL);
	hlog("PRESENTER appdrop: %s (window %lx)", app_win ? "the Mac window takes icons from Workbench"
		: "AddAppWindow failed (Workbench not running?)", (ULONG)w);
}

void appdrop_messages(void)
{
	struct AppMessage *am;
	if (!app_port)
		return;
	while ((am = (struct AppMessage *)GetMsg(app_port)) != NULL) {
		drop_job *job = NULL;
		if (am->am_Type == AMTYPE_APPWINDOW && am->am_NumArgs > 0)
			job = (drop_job *)AllocVec(sizeof(drop_job), MEMF_PUBLIC | MEMF_CLEAR);
		if (job) {
			for (LONG i = 0; i < am->am_NumArgs; i++) {
				struct WBArg *a = &am->am_ArgList[i];
				if (job->count >= DROP_MAX_ITEMS) {
					job->left_out++;
					continue;
				}
				char *p = job->path[job->count];
				if (!a->wa_Lock || !NameFromLock(a->wa_Lock, (STRPTR)p, PATH_MAX_LEN))
					continue;
				if (a->wa_Name && a->wa_Name[0] && !AddPart((STRPTR)p, a->wa_Name, PATH_MAX_LEN))
					continue;
				job->count++;
			}
		}
		ReplyMsg((struct Message *)am);
		if (!job)
			continue;
		if (!job->count) {
			FreeVec(job);
			continue;
		}
		bool sent = false;
		job->msg.mn_Node.ln_Type = NT_MESSAGE;
		job->msg.mn_Length = sizeof(*job);
		job->msg.mn_ReplyPort = NULL;		// freed by the drop process
		Forbid();
		if (worker_port) {
			PutMsg(worker_port, &job->msg);
			sent = true;
		}
		Permit();
		if (!sent) {
			hlog("PRESENTER appdrop: no drop process, %ld icon(s) ignored", (long)job->count);
			FreeVec(job);
		} else
			set_status(1, "Amitosh - %ld icon%s dropped", (long)job->count, job->count > 1 ? "s" : "");
	}
}

// The title bar: the status while something happens, for 8 s after it is done, then the old title
static struct Window *t_win = NULL;
static STRPTR t_orig = NULL;
static char t_buf[120];
static ULONG t_shown = 0, t_until = 0;
static bool t_active = false;

void appdrop_title(struct Window *w)
{
	if (!drop_on || !w)
		return;
	if (w != t_win) {			// a new window (mode switch): it has the old title again
		t_win = w;
		t_orig = w->Title;
		if (t_active)
			t_shown = status_seq - 1;
		else
			t_shown = status_seq;
	}
	ULONG secs, micros;
	CurrentTime(&secs, &micros);
	if (status_seq != t_shown) {
		int busy;
		Forbid();
		strcpy(t_buf, status_text);
		busy = status_busy;
		t_shown = status_seq;
		Permit();
		SetWindowTitles(w, (CONST_STRPTR)t_buf, (CONST_STRPTR)~0);
		t_until = busy ? 0 : secs + 8;
		t_active = true;
	} else if (t_active && t_until && secs >= t_until) {
		SetWindowTitles(w, t_orig, (CONST_STRPTR)~0);
		t_active = false;
	}
}

void appdrop_close(void)
{
	if (app_win) {
		RemoveAppWindow(app_win);
		app_win = NULL;
	}
	app_for = NULL;
	t_win = NULL;
	t_active = false;
	if (app_port) {
		struct Message *m;
		Forbid();
		while ((m = GetMsg(app_port)) != NULL)
			ReplyMsg(m);
		Permit();
		DeleteMsgPort(app_port);
		app_port = NULL;
	}
	if (WorkbenchBase) {
		CloseLibrary(WorkbenchBase);
		WorkbenchBase = NULL;
	}
}

// ===========================================================================
//  Emulation task
// ===========================================================================

// 60 Hz interrupt: mounting needs the Memory Manager, which an interrupt must not use. Ask the
// Mac for task time: our notification record asks for nothing visible, so its response
// procedure runs at once, at task time, and calls appdrop_tasktime() (rom_patches.cpp).
void appdrop_irq(void)
{
	if (nm_queued || !TaskTimeNM || !HasMacStarted())
		return;
	if (ReadMacInt8(0x910) == 0)		// CurApName: no application launched yet (still booting)
		return;
	if (irq_wait) {				// after a refusal: about once a second
		irq_wait--;
		return;
	}
	WriteMacInt32(TaskTimeNM + 0, 0);	// qLink
	WriteMacInt16(TaskTimeNM + 4, 8);	// qType = nmType
	WriteMacInt16(TaskTimeNM + 6, 0);	// nmFlags
	WriteMacInt32(TaskTimeNM + 8, 0);	// nmPrivate
	WriteMacInt16(TaskTimeNM + 12, 0);	// nmReserved
	WriteMacInt16(TaskTimeNM + 14, 0);	// nmMark
	WriteMacInt32(TaskTimeNM + 16, 0);	// nmIcon
	WriteMacInt32(TaskTimeNM + 20, 0);	// nmSound: none
	WriteMacInt32(TaskTimeNM + 24, 0);	// nmStr: no alert
	WriteMacInt32(TaskTimeNM + 32, 0);	// nmRefCon
	M68kRegisters r;
	memset(&r, 0, sizeof(r));
	r.a[0] = TaskTimeNM;
	Execute68kTrap(0xa05e, &r);		// NMInstall()
	if ((int16)(r.d[0] & 0xffff) == 0)
		nm_queued = 1;
	else
		irq_wait = 60;
}

// Mac task time (the response procedure of our notification): mount and log
void appdrop_tasktime(void)
{
	static bool inside = false;
	nm_queued = 0;
	if (inside)
		return;
	inside = true;
	appdrop_pending = 0;
	BARRIER();
	while (ev_tail != ev_head) {
		drop_event e = evq[ev_tail % EVQ];
		BARRIER();
		ev_tail++;
		if (e.type == EV_LOG)
			agent_log(e.text);
		else if (e.type == EV_MOUNT) {
			char err[120], line[300];
			int h = agent_mount(e.text, MNT_F_RO, err, sizeof(err));	// logs its RESULT line
			if (h > 0)
				set_status(0, "Amitosh - %.60s mounted (read-only)", leaf(e.text));
			else {
				set_status(0, "Amitosh - %.50s not mounted: %.50s", leaf(e.text), err);
				sprintf(line, "DROP: %.120s not mounted: %.120s", e.text, err);
				agent_log(line);
			}
		}
	}
	inside = false;
}
