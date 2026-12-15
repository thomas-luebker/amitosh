/*
 *  agent_amiga.cpp - host channel for the Mac applications (Amitosh Control, AmitoshAgent)
 *
 *  Amitosh original. See include/agent.h and docs/MACAGENT.md.
 */

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <inline/timer.h>

#include <string.h>
#include <stdio.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "agent.h"
#include "macos_util.h"
#include "sys.h"
#include "sony.h"
#include "cdrom.h"
#include "disk.h"
#include "mountcmd.h"
#define XFS_NO_MACROS
#include "extfs_amiga.h"
#include "appdrop_amiga.h"

extern uint16 EmulatedSR;		// main_amiga.cpp: the Mac's SR (interrupt mask)
extern uint32 InterruptFlags;
extern ULONG IRQSigMask;
extern struct Task *MainTask;

extern volatile int amiga_quit_request;			// main_amiga.cpp
#ifdef AMITOSH_VIDLOG
extern "C" void kvlog(const char *, ...);
#endif

volatile uint32 agent_frames = 0;
volatile uint32 agent_idle_calls = 0;
volatile uint32 agent_irqs = 0;

static bool enabled = false;
static BPTR log_fh = 0;
static bool log_tried = false;
static struct EClockVal start_ev;
static const char *log_path = "RAM:Amitosh-Mac.log";
static const char *cmd_path = "RAM:Amitosh-Mac.cmd";
static lt_ring tail;				// the last log lines, for function 12 (no file reading)
static uint32 repeats = 0, written = 0;	// folded repeats / bytes written to the log file

#define LINE_MAX_LEN 400
#define CMD_BUF_SIZE 4096


// The "host present" marker is a file in the shared drawer, next to Amitosh
// Control. (A long in Mac low memory corrupted the Mac OS 8 boot.)
static char marker_path[300];

static void marker_set(bool on)
{
	if (!marker_path[0])
		return;
	if (on) {
		BPTR f = Open((STRPTR)marker_path, MODE_NEWFILE);
		if (f) {
			Write(f, (APTR)"AMIT", 4);
			Close(f);
		}
	} else
		DeleteFile((STRPTR)marker_path);
}

void agent_init(void)
{
	lt_init(&tail);
	enabled = PrefsFindBool("agent");
	const char *p = PrefsFindString("maclog");
	if (p && *p)
		log_path = p;
	p = PrefsFindString("maccmd");
	if (p && *p)
		cmd_path = p;
	if (enabled && TimerBase)
		ReadEClock(&start_ev);
	const char *x = extfs_host_dir(PrefsFindString("extfs"));	// "*": the Shared drawer
	if (x && *x && strlen(x) < 270) {
		strcpy(marker_path, x);
		if (!strchr(":/", marker_path[strlen(marker_path) - 1]))
			strcat(marker_path, "/");
		strcat(marker_path, "Amitosh Host Agent");
		marker_set(enabled);
	}
	if (enabled)
		hostctl_init(x && strlen(x) < 270 ? x : "", log_path);
}

void agent_tick(void)
{
}

void agent_exit(void)
{
	if (enabled)
		hostctl_exit();
	marker_set(false);
	if (log_fh) {
		Close(log_fh);
		log_fh = 0;
	}
}

// Microseconds since the agent started, from the E-clock
static uint64 host_micros(void)
{
	struct EClockVal ev;
	ULONG freq = ReadEClock(&ev);
	if (freq == 0)
		return 0;
	uint64 ticks = ((uint64)ev.ev_hi << 32) | ev.ev_lo;
	uint64 base = ((uint64)start_ev.ev_hi << 32) | start_ev.ev_lo;
	ticks -= base;
	uint64 secs = ticks / freq;
	uint64 rem = ticks - secs * freq;
	return secs * 1000000ULL + (rem * 1000000ULL) / freq;
}

// Append one line to the Mac log (text is a host C string without line ends)
static void log_text(const char *text)
{
	if (!log_fh && !log_tried) {
		log_tried = true;
		// MODE_READWRITE takes a shared lock, so an Amiga-side script (amiagent)
		// can read the log while Amitosh is still writing it
		DeleteFile((STRPTR)log_path);
		log_fh = Open((STRPTR)log_path, MODE_READWRITE);
		if (log_fh)
			Seek(log_fh, 0, OFFSET_END);
	}
	// Never let a runaway Mac program fill RAM: (the default log is in RAM:)
	// identical consecutive lines are folded, and the file stops at 256 KB.
	static char last_text[LINE_MAX_LEN + 8];
	if (strncmp(last_text, text, sizeof(last_text) - 1) == 0) {
		repeats++;
		return;
	}
	strncpy(last_text, text, sizeof(last_text) - 1);
	last_text[sizeof(last_text) - 1] = 0;
	// The file stops at 256 KB; the in-memory tail (function 12) keeps going
	bool room = log_fh && written <= 262144;
	if (repeats) {
		char rep[64];
		sprintf(rep, "    (previous line repeated %lu times)\n", (unsigned long)repeats);
		long rl = strlen(rep);
		lt_push(&tail, rep);
		if (room) {
			Write(log_fh, rep, rl);
			written += rl;
		}
		repeats = 0;
	}
	{
		char line[1024 + 32];
		uint64 us = host_micros();
		// Build the line by hand: this runtime's sprintf return value and
		// %.1000s are not reliable (a bad length once wrote 450 MB into RAM:)
		sprintf(line, "[%5lu.%03lu] ", (unsigned long)(us / 1000000ULL), (unsigned long)((us / 1000ULL) % 1000UL));
		long len = strlen(line);
		long tl = strlen(text);
		if (tl > 1000)
			tl = 1000;
		memcpy(line + len, text, tl);
		len += tl;
		line[len++] = '\n';
		line[len] = 0;
		lt_push(&tail, line);
		if (room) {
			Write(log_fh, line, len);
			Flush(log_fh);
			written += len;
			if (written > 262144) {
				static const char full[] = "[log full: 256 KB limit reached, later lines dropped]\n";
				Write(log_fh, (APTR)full, sizeof(full) - 1);
				lt_push(&tail, full);
			}
		}
	}
#ifdef AMITOSH_VIDLOG
	kvlog("MAC: %s\n", text);
#endif
}

static void log_line(uint32 mac_str)
{
	char text[LINE_MAX_LEN];
	int n = 0;
	while (n < LINE_MAX_LEN - 1) {
		uint8 c = ReadMacInt8(mac_str + n);
		if (c == 0)
			break;
		// Mac line ends and control characters become spaces (no embedded newlines)
		text[n++] = (c < 32) ? ' ' : c;
	}
	text[n] = 0;
	log_text(text);
}

// ===========================================================================
//  Browsing the Amiga and mounting disk images while the Mac runs (functions 6..11,
//  command file verbs MOUNT / EJECT / MEDIA). Pure parts: mountcmd.cpp.
//  Everything here runs in the emulation task, called from the EmulOp.
// ===========================================================================

static char last_error[160] = "";

static void set_error(const char *text)
{
	strncpy(last_error, text, sizeof(last_error) - 1);
	last_error[sizeof(last_error) - 1] = 0;
}

static void read_mac_cstr(uint32 addr, char *out, int max)
{
	int n = 0;
	while (n < max - 1) {
		uint8 c = ReadMacInt8(addr + n);
		if (c == 0)
			break;
		out[n++] = c;
	}
	out[n] = 0;
}

static bool same_path(const char *a, const char *b)
{
	while (*a && *b) {
		char x = *a++, y = *b++;
		if (x >= 'A' && x <= 'Z') x += 32;
		if (y >= 'A' && y <= 'Z') y += 32;
		if (x != y)
			return false;
	}
	return *a == 0 && *b == 0;
}

// No "Please insert volume" requester while we look at a path: it would stop the emulator
// behind a window nobody sees
struct NoRequesters {
	struct Process *proc;
	APTR old;
	NoRequesters() : proc(NULL), old(NULL) {
		struct Task *t = FindTask(NULL);
		if (t && t->tc_Node.ln_Type == NT_PROCESS) {
			proc = (struct Process *)t;
			old = proc->pr_WindowPtr;
			proc->pr_WindowPtr = (APTR)-1;
		}
	}
	~NoRequesters() {
		if (proc)
			proc->pr_WindowPtr = old;
	}
};

// ---- directory listing ----

#define MAX_ENTS 1024
static mnt_ent ents[MAX_ENTS];

static bool skip_device(const char *n)
{
	static const char *const skip[] = {"CON", "RAW", "PIPE", "NIL", "AUX", "PRT", "PAR", "SER", "SPEAK", NULL};
	for (int i = 0; skip[i]; i++)
		if (same_path(n, skip[i]))
			return true;
	return false;
}

// The volumes and devices that are online. Returns the number of entries.
static int scan_volumes(void)
{
	int n = 0;
	const ULONG flags = LDF_VOLUMES | LDF_DEVICES;
	struct DosList *dl = LockDosList(flags | LDF_READ);
	while (n < MAX_ENTS && (dl = NextDosEntry(dl, flags)) != NULL) {
		if (!dl->dol_Task)
			continue;			// remembered volume of an ejected disk, or a handler that is not running
		const UBYTE *bn = (const UBYTE *)BADDR(dl->dol_Name);
		if (!bn)
			continue;
		int len = bn[0];
		if (len <= 0 || len > 100)
			continue;
		mnt_ent *e = &ents[n];
		memcpy(e->name, bn + 1, len);
		e->name[len] = ':';
		e->name[len + 1] = 0;
		if (skip_device(e->name))
			continue;
		bool dup = false;
		for (int i = 0; i < n; i++)
			if (same_path(ents[i].name, e->name)) {
				dup = true;
				break;
			}
		if (dup)
			continue;
		e->type = MNT_T_VOL;
		e->size = 0;
		n++;
	}
	UnLockDosList(flags | LDF_READ);
	return n;
}

// The entries of a directory. Returns the number of entries, or -1 with the DOS error in *err.
static int scan_dir(const char *path, LONG *err)
{
	NoRequesters nr;
	*err = 0;
	BPTR lock = Lock((STRPTR)path, ACCESS_READ);
	if (!lock) {
		*err = IoErr();
		return -1;
	}
	struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
	if (!fib) {
		UnLock(lock);
		*err = ERROR_NO_FREE_STORE;
		return -1;
	}
	int n = -1;
	if (!Examine(lock, fib)) {
		*err = IoErr();
	} else if (fib->fib_DirEntryType < 0) {
		*err = ERROR_OBJECT_WRONG_TYPE;
	} else {
		n = 0;
		while (n < MAX_ENTS && ExNext(lock, fib)) {
			mnt_ent *e = &ents[n++];
			LONG t = fib->fib_DirEntryType;
			e->type = (t == ST_ROOT || t == ST_USERDIR || t == ST_LINKDIR) ? MNT_T_DIR : MNT_T_FILE;
			e->size = (e->type == MNT_T_DIR) ? 0 : (uint32)fib->fib_Size;
			strncpy(e->name, (const char *)fib->fib_FileName, sizeof(e->name) - 1);
			e->name[sizeof(e->name) - 1] = 0;
			if (e->type == MNT_T_FILE && mnt_is_image(e->name, e->size))
				e->type |= MNT_T_IMAGE;
		}
	}
	FreeDosObject(DOS_FIB, fib);
	UnLock(lock);
	return n;
}

// Fill ents[] (sorted) for a path; the empty path is the list of volumes. -1 = error (text set)
static int scan_sorted(const char *path)
{
	int n;
	if (path[0] == 0) {
		n = scan_volumes();
	} else {
		LONG err;
		n = scan_dir(path, &err);
		if (n < 0) {
			char t[160];
			sprintf(t, "cannot read %.100s (DOS error %ld)", path, (long)err);
			set_error(t);
			return -1;
		}
	}
	mnt_sort(ents, n);
	return n;
}

// 6: a0 = path, a1 = buffer, d1 = size, d2 = first entry -> d0 = records written, d1 = entries in all
static int32 fn_dir_list(M68kRegisters *r)
{
	char path[256];
	read_mac_cstr(r->a[0], path, sizeof(path));
	uint32 buf = r->a[1], size = r->d[1], first = r->d[2];
	int n = scan_sorted(path);
	if (n < 0)
		return MNT_E_PATH;
	uint32 cap = size / MNT_DIR_REC, count = 0;
	uint8 rec[MNT_DIR_REC];
	for (uint32 i = first; i < (uint32)n && count < cap; i++, count++) {
		mnt_pack_dirent(rec, ents[i].type, ents[i].size, ents[i].name);
		for (int k = 0; k < MNT_DIR_REC; k++)
			WriteMacInt8(buf + count * MNT_DIR_REC + k, rec[k]);
	}
	r->d[1] = n;
	return (int32)count;
}

// 11: a0 = directory path, a1 = buffer, d1 = size, d2 = entry index of the sorted listing
//     (0xFFFFFFFF = the parent directory) -> d0 = length of the C string written
static int32 fn_dir_path(M68kRegisters *r)
{
	char dir[256], out[300];
	read_mac_cstr(r->a[0], dir, sizeof(dir));
	uint32 buf = r->a[1], size = r->d[1], index = r->d[2];
	if (index == 0xffffffffUL) {
		mnt_path_parent(dir, out, sizeof(out));
	} else {
		int n = scan_sorted(dir);
		if (n < 0)
			return MNT_E_PATH;
		if (index >= (uint32)n) {
			set_error("no such entry");
			return MNT_E_ARG;
		}
		if (mnt_path_join(dir, ents[index].name, out, sizeof(out)) < 0) {
			set_error("path too long");
			return MNT_E_ARG;
		}
	}
	uint32 len = strlen(out);
	if (len + 1 > size) {
		set_error("buffer too small for the path");
		return MNT_E_ARG;
	}
	for (uint32 i = 0; i <= len; i++)
		WriteMacInt8(buf + i, out[i]);
	return (int32)len;
}

// 10: a0 = buffer, d1 = size -> d0 = length of the last error text (C string written)
static int32 fn_error_text(M68kRegisters *r)
{
	uint32 size = r->d[1];
	if (size == 0)
		return 0;
	uint32 len = strlen(last_error);
	if (len > size - 1)
		len = size - 1;
	for (uint32 i = 0; i < len; i++)
		WriteMacInt8(r->a[0] + i, last_error[i]);
	WriteMacInt8(r->a[0] + len, 0);
	return (int32)len;
}

// 12: a0 = buffer, d1 = size, d2 = max lines -> d0 = lines written (80-byte records, oldest first),
//     d1 = bytes written to the log file so far, d2 = lines logged since the start
static void fn_log_tail(M68kRegisters *r)
{
	static uint8 rec[LT_MAXREQ * LT_REC];
	uint32_t total = 0;
	int n = lt_fetch(&tail, (int)r->d[2], rec, (int)(r->d[1] > sizeof(rec) ? sizeof(rec) : r->d[1]), &total);
	for (int i = 0; i < n * LT_REC; i++)
		WriteMacInt8(r->a[0] + i, rec[i]);
	r->d[0] = n;
	r->d[1] = written;
	r->d[2] = total;
}

// 13: a0 = buffer, d1 = size, d2 = which (0 log file, 1 command file) -> d0 = full length of the path
//     (C string written; the last size-1 characters when it does not fit), or $FFFFFFFF for another d2
static int32 fn_paths(M68kRegisters *r)
{
	const char *p = r->d[2] == 0 ? log_path : r->d[2] == 1 ? cmd_path : NULL;
	uint32 size = r->d[1];
	if (!p)
		return -1;
	if (size == 0 || size > 256)
		size = size ? 256 : 0;
	if (size == 0)
		return (int32)strlen(p);
	char out[256];
	int len = lt_text_tail(p, out, (int)size);
	for (uint32 i = 0; out[i]; i++)
		WriteMacInt8(r->a[0] + i, out[i]);
	WriteMacInt8(r->a[0] + strlen(out), 0);
	return len;
}

// ---- the media table ----

#define MAX_MEDIA 16
#define UNCONFIRMED_AFTER_US 20000000ULL

struct media_t {
	int handle;			// 0 = free
	int kind;			// MNT_FLOPPY / MNT_CD / MNT_HD
	int ro;
	void *fh;
	int drive;			// Mac drive number, 0 until known
	int state;			// MNT_S_*
	int vref;			// volume reference number once mounted
	char vol[34];
	char path[256];
	uint64 t0;			// host_micros() at attach time
};
static media_t media[MAX_MEDIA];
static int next_handle = 1;

static int drv_attach(int kind, void *fh)
{
	switch (kind) {
		case MNT_FLOPPY: return SonyAttach(fh);
		case MNT_CD: return CDROMAttach(fh);
		case MNT_HD: return DiskAttach(fh);
	}
	return 0;
}

static int drv_drive(int kind, void *fh)
{
	switch (kind) {
		case MNT_FLOPPY: return SonyDrive(fh);
		case MNT_CD: return CDROMDrive(fh);
		case MNT_HD: return DiskDrive(fh);
	}
	return 0;
}

static int drv_state(int kind, void *fh)
{
	switch (kind) {
		case MNT_FLOPPY: return SonyState(fh);
		case MNT_CD: return CDROMState(fh);
		case MNT_HD: return DiskState(fh);
	}
	return -1;
}

static void drv_detach(int kind, void *fh, bool force)
{
	switch (kind) {
		case MNT_FLOPPY: SonyDetach(fh, force); break;
		case MNT_CD: CDROMDetach(fh, force); break;
		case MNT_HD: DiskDetach(fh, force); break;
	}
}

// The Mac's volume control block for a drive number: reference number and name
static bool find_vcb(int drive, int *vref, char *vol)
{
	uint32 e = ReadMacInt32(0x356 + qHead);		// VCBQHdr
	for (int guard = 0; e && guard < 64; guard++) {
		if ((int)(int16)ReadMacInt16(e + 72) == drive) {	// vcbDrvNum
			*vref = (int16)ReadMacInt16(e + 78);		// vcbVRefNum
			int len = ReadMacInt8(e + 44);			// vcbVN, Pascal string
			if (len > 27)
				len = 27;
			for (int i = 0; i < len; i++) {
				uint8 c = ReadMacInt8(e + 45 + i);
				vol[i] = (c < 32) ? '?' : c;
			}
			vol[len] = 0;
			return true;
		}
		e = ReadMacInt32(e + qLink);
	}
	return false;
}

static void free_entry(media_t *m)
{
	m->handle = 0;
	m->fh = NULL;
}

// Look at what the Mac did with the media: volumes that appeared, discs the guest ejected itself.
// Called from every command poll and before every list.
static void media_refresh(void)
{
	char line[400];
	for (int i = 0; i < MAX_MEDIA; i++) {
		media_t *m = &media[i];
		if (!m->handle)
			continue;
		int st = drv_state(m->kind, m->fh);
		if (st <= 0) {
			// Ejected from inside the Mac (Finder, Special > Eject Disk): the image is released
			sprintf(line, "RESULT EJECTED handle=%ld by=guest path=%.300s", (long)m->handle, m->path);
			log_text(line);
			drv_detach(m->kind, m->fh, true);
			free_entry(m);
			continue;
		}
		if (m->drive == 0)
			m->drive = drv_drive(m->kind, m->fh);
		int vref;
		char vol[34];
		if (m->drive > 0 && find_vcb(m->drive, &vref, vol)) {
			if (m->state != MNT_S_MOUNTED) {
				m->state = MNT_S_MOUNTED;
				m->vref = vref;
				strcpy(m->vol, vol);
				mnt_fmt_mounted(line, sizeof(line), m->handle, vol, vref, m->drive);
				log_text(line);
			}
		} else if (m->state == MNT_S_PENDING && host_micros() - m->t0 > UNCONFIRMED_AFTER_US) {
			m->state = MNT_S_UNCONFIRMED;
			sprintf(line, "RESULT MOUNT unconfirmed handle=%ld mac=drive %ld (no volume appeared after 20 s: "
				"not an HFS volume, or this Mac OS does not mount it without a restart)", (long)m->handle, (long)m->drive);
			log_text(line);
		}
	}
}

static media_t *find_handle(int handle)
{
	for (int i = 0; i < MAX_MEDIA; i++)
		if (media[i].handle && media[i].handle == handle)
			return &media[i];
	return NULL;
}

static media_t *find_media_path(const char *path)
{
	for (int i = 0; i < MAX_MEDIA; i++)
		if (media[i].handle && same_path(media[i].path, path))
			return &media[i];
	return NULL;
}

// Size and first bytes of an image file. false: text set
static bool probe_file(const char *path, uint64 *size, uint8 *hdr, uint32 *hdr_len)
{
	NoRequesters nr;
	char t[160];
	*hdr_len = 0;
	BPTR lock = Lock((STRPTR)path, ACCESS_READ);
	if (!lock) {
		sprintf(t, "cannot find %.100s (DOS error %ld)", path, (long)IoErr());
		set_error(t);
		return false;
	}
	struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
	bool ok = false;
	if (fib && Examine(lock, fib)) {
		if (fib->fib_DirEntryType >= 0) {
			sprintf(t, "%.100s is a directory, not an image file", path);
			set_error(t);
		} else {
			*size = (uint32)fib->fib_Size;
			ok = true;
		}
	}
	if (fib)
		FreeDosObject(DOS_FIB, fib);
	UnLock(lock);
	if (ok) {
		BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
		if (fh) {
			LONG n = Read(fh, hdr, 512);
			if (n > 0)
				*hdr_len = n;
			Close(fh);
		}
	}
	return ok;
}

// Mount an image. Returns the handle (> 0) or a negative MNT_E_* code (text set). Logs the RESULT line.
static int do_mount(const char *path, int kind, int flags)
{
	char line[700];
	int code = MNT_OK, handle = 0;
	media_t *slot = NULL;
	void *fh = NULL;

	media_refresh();
	if (path[0] == 0 || kind < MNT_AUTO || kind > MNT_HD) {
		set_error(path[0] ? "unknown media kind" : "no path");
		code = MNT_E_ARG;
	} else if (media_t *old = find_media_path(path)) {
		sprintf(line, "already mounted as handle %ld", (long)old->handle);
		set_error(line);
		code = MNT_E_ALREADY;
	} else {
		for (int i = 0; i < MAX_MEDIA && !slot; i++)
			if (!media[i].handle)
				slot = &media[i];
		if (!slot) {
			set_error("too many images mounted (16)");
			code = MNT_E_FULL;
		}
	}
	uint64 size = 0;
	uint8 hdr[512];
	uint32 hn = 0;
	if (code == MNT_OK && !probe_file(path, &size, hdr, &hn))
		code = MNT_E_PATH;
	if (code == MNT_OK && kind == MNT_AUTO)
		kind = mnt_pick_kind(path, size, hdr, hn);
	if (code == MNT_OK) {
		int ro = mnt_effective_ro(kind, flags);
		NoRequesters nr;
		fh = Sys_open(path, ro != 0);
		if (!fh) {
			set_error("cannot open the image (not readable, or a bad cue sheet)");
			code = MNT_E_PATH;
		} else if (!drv_attach(kind, fh)) {
			Sys_close(fh);
			fh = NULL;
			set_error("the Mac disk drivers cannot take the image now (still starting, or out of memory)");
			code = MNT_E_DRIVER;
		}
	}
	if (code == MNT_OK) {
		memset(slot, 0, sizeof(*slot));
		while (find_handle(next_handle) || next_handle > 250)
			next_handle = (next_handle > 250) ? 1 : next_handle + 1;
		handle = slot->handle = next_handle++;
		slot->kind = kind;
		slot->ro = SysIsReadOnly(fh) ? 1 : 0;
		slot->fh = fh;
		slot->state = MNT_S_PENDING;
		slot->drive = drv_drive(kind, fh);
		slot->t0 = host_micros();
		strncpy(slot->path, path, sizeof(slot->path) - 1);
		mnt_fmt_mount_ok(line, sizeof(line), handle, kind, slot->ro, slot->drive, path);
		log_text(line);
		return handle;
	}
	mnt_fmt_error(line, sizeof(line), "MOUNT", code, last_error, path);
	log_text(line);
	return code;
}

// The Mac's own eject: unmounts the volume (the Mac refuses while it is in use) and ejects the drive
static uint32 eject_pb = 0;

#ifdef AMITOSH_QUITLOG
extern "C" void kprintf(const char *, ...);
#define EJLOG(x) kprintf x
#else
#define EJLOG(x)
#endif

static int mac_trap(uint16 trap, uint16 id)
{
	if (!eject_pb) {
		M68kRegisters r;
		r.d[0] = 80;
		Execute68kTrap(0xa71e, &r);		// NewPtrSysClear()
		eject_pb = r.a[0];
		if (!eject_pb)
			return 0x7fff;
	}
	for (int i = 0; i < 80; i += 4)
		WriteMacInt32(eject_pb + i, 0);
	WriteMacInt16(eject_pb + ioVRefNum, id);	// ioNamePtr stays 0: volume or drive number
	M68kRegisters r;
	r.a[0] = eject_pb;
	r.d[0] = 0;
	EJLOG(("EJECT trap %lx id %ld, SR %lx\n", (long)trap, (long)(int16)id, (long)EmulatedSR));
	// An EmulOp runs with the Mac's interrupts masked, but the Mac's eject of a CD volume waits for
	// the tick counter (Time Manager/VBL) and never returns while no interrupt is delivered: the
	// whole Mac froze (ticks stopped) on a CD eject. Run the trap with the interrupts the Mac
	// application had.
	uint16 saved_sr = EmulatedSR;
	EmulatedSR = saved_sr & ~0x0700;
	if (InterruptFlags)
		Signal(MainTask, IRQSigMask);
	Execute68kTrap(trap, &r);
	EmulatedSR = saved_sr;
	EJLOG(("EJECT trap returned %lx\n", (long)r.d[0]));
	return (int16)(r.d[0] & 0xffff);
}

// The Mac's own eject: unmount the volume (PBUnmountVol takes it out of the volume queue, so the
// Finder drops its icon; the Mac refuses while files are open), then eject the drive (PBEject)
static int mac_eject(int vref, int drive)
{
	if (vref) {
		int err = mac_trap(0xa00e, (uint16)vref);	// PBUnmountVol
		if (err != 0 && err != nsvErr)
			return err;
	}
	return mac_trap(0xa017, (uint16)drive);			// PBEject by drive number
}

// Eject one entry. Returns 0 or a negative MNT_E_* code (text set). Logs the RESULT line.
static int do_eject(media_t *m, int flags)
{
	char line[700], path[256];
	int code = MNT_OK;
	bool forced = false;
	strcpy(path, m->path);
	int handle = m->handle;

	media_refresh();
	if (!find_handle(handle))
		return MNT_OK;			// the guest was quicker (EJECTED line already logged)

	int st = drv_state(m->kind, m->fh);
	// a hard disk image with several HFS partitions has a drive (and volume) for each
	int drives[8], ndrives = 0;
	if (st > 0 && m->kind == MNT_HD)
		ndrives = DiskDrives(m->fh, drives, 8);
	else if (st > 0)
		drives[ndrives++] = drv_drive(m->kind, m->fh);
	for (int di = 0; di < ndrives && code == MNT_OK; di++) {
		int drive = drives[di];
		int vref;
		char vol[34];
		bool has_volume = drive > 0 && find_vcb(drive, &vref, vol);
		if (di > 0 && !has_volume)
			continue;		// a further partition the Mac has ejected already (or never mounted)
		if (has_volume || drive > 0) {
			int err = mac_eject(has_volume ? vref : 0, drive);
			if (err == 0 || err == nsvErr) {
				// the driver took the disk offline; nsvErr: no volume was there to unmount
			} else {
				if (err == fBsyErr)
					set_error("the Mac says the volume is in use (files open); close them or use force");
				else if (err == 0x7fff)
					set_error("no memory for the Mac request");
				else {
					sprintf(line, "the Mac refused to eject (error %ld)", (long)err);
					set_error(line);
				}
				if (flags & MNT_F_FORCE)
					forced = true;
				else
					code = (err == fBsyErr) ? MNT_E_BUSY : (err == 0x7fff ? MNT_E_NOMEM : MNT_E_MAC);
			}
		}
	}
	if (code == MNT_OK) {
		EJLOG(("EJECT detach\n"));
		drv_detach(m->kind, m->fh, true);
		EJLOG(("EJECT detach done\n"));
		free_entry(m);
		mnt_fmt_eject_ok(line, sizeof(line), handle, forced);
		log_text(line);
		return MNT_OK;
	}
	mnt_fmt_error(line, sizeof(line), "EJECT", code, last_error, path);
	log_text(line);
	return code;
}

// 7: a0 = path, d1 = kind (0 auto, 1 floppy, 2 CD, 3 hard disk), d2 = flags -> d0 = handle or error
static int32 fn_mount(M68kRegisters *r)
{
	char path[256];
	read_mac_cstr(r->a[0], path, sizeof(path));
	return do_mount(path, (int)r->d[1], (int)r->d[2]);
}

// 8: d1 = handle, d2 = flags (bit 2 = force) -> d0 = 0 or error
static int32 fn_unmount(M68kRegisters *r)
{
	media_refresh();
	media_t *m = find_handle((int)r->d[1]);
	if (!m) {
		char line[100];
		set_error("no such media handle");
		sprintf(line, "RESULT EJECT error nohandle (handle %ld)", (long)(int)r->d[1]);
		log_text(line);
		return MNT_E_HANDLE;
	}
	return do_eject(m, (int)r->d[2]);
}

// 9: a0 = buffer, d1 = size -> d0 = records written, d1 = media in all
static int32 fn_media(M68kRegisters *r)
{
	media_refresh();
	uint32 buf = r->a[0], cap = r->d[1] / MNT_MEDIA_REC, count = 0, total = 0;
	uint8 rec[MNT_MEDIA_REC];
	for (int i = 0; i < MAX_MEDIA; i++) {
		media_t *m = &media[i];
		if (!m->handle)
			continue;
		total++;
		if (count >= cap)
			continue;
		mnt_pack_media(rec, m->handle, m->kind, m->ro, m->state, m->drive, m->vref, m->path, m->vol);
		for (int k = 0; k < MNT_MEDIA_REC; k++)
			WriteMacInt8(buf + count * MNT_MEDIA_REC + k, rec[k]);
		count++;
	}
	r->d[1] = total;
	return (int32)count;
}

// Command file verbs. true = handled here (not for the Mac application)
static bool host_verb(const char *text)
{
	mnt_cmd c;
	char line[800];
	int v = mnt_parse_cmd(text, &c);
	if (v == MV_NONE)
		return false;
	if (v == MV_BAD) {
		char verb[12];
		int n = 0;
		const char *p = text;
		while (*p == ' ' || *p == '\t')
			p++;
		while (p[n] && p[n] != ' ' && p[n] != '\t' && n < 10) {
			verb[n] = (p[n] >= 'a' && p[n] <= 'z') ? p[n] - 32 : p[n];
			n++;
		}
		verb[n] = 0;
		mnt_fmt_error(line, sizeof(line), verb, MNT_E_ARG, c.err, "");
		log_text(line);
		return true;
	}
	if (v == MV_MOUNT) {
		do_mount(c.path, c.kind, c.flags);
	} else if (v == MV_EJECT) {
		media_refresh();
		media_t *m = c.handle ? find_handle(c.handle) : find_media_path(c.path);
		if (!m) {
			set_error("no such media (see MEDIA)");
			mnt_fmt_error(line, sizeof(line), "EJECT", MNT_E_HANDLE, last_error, c.path);
			log_text(line);
		} else
			do_eject(m, c.flags);
	} else if (v == MV_MEDIA) {
		media_refresh();
		int count = 0;
		for (int i = 0; i < MAX_MEDIA; i++)
			if (media[i].handle)
				count++;
		mnt_fmt_media_head(line, sizeof(line), count);
		log_text(line);
		for (int i = 0; i < MAX_MEDIA; i++) {
			media_t *m = &media[i];
			if (!m->handle)
				continue;
			mnt_fmt_media_row(line, sizeof(line), m->handle, m->kind, m->ro, m->state, m->drive, m->vref,
				m->vol, m->path);
			log_text(line);
		}
	}
	return true;
}

// Take the next non-empty line of the command file out of the file (host string, length or 0)
static uint32 take_line(char *line, uint32 size)
{
	BPTR fh = Open((STRPTR)cmd_path, MODE_OLDFILE);
	if (!fh)
		return 0;
	static char buf[CMD_BUF_SIZE];
	LONG got = Read(fh, buf, CMD_BUF_SIZE - 1);
	Close(fh);
	if (got <= 0) {
		DeleteFile((STRPTR)cmd_path);
		return 0;
	}
	buf[got] = 0;

	// Skip leading blank lines, then find the end of the first real line
	char *s = buf;
	while (*s == '\n' || *s == '\r' || *s == ' ' || *s == '\t')
		s++;
	char *e = s;
	while (*e && *e != '\n' && *e != '\r')
		e++;
	char *rest = e;
	while (*rest == '\n' || *rest == '\r')
		rest++;

	uint32 len = e - s;
	if (len > size - 1)
		len = size - 1;
	memcpy(line, s, len);
	line[len] = 0;

	// Write back what is left (the file is tiny; a command written by the
	// Amiga in the same instant may be lost, see docs/MACAGENT.md)
	if (*rest) {
		BPTR out = Open((STRPTR)cmd_path, MODE_NEWFILE);
		if (out) {
			Write(out, rest, strlen(rest));
			Close(out);
		}
	} else
		DeleteFile((STRPTR)cmd_path);
	return len;
}


// Return the next command line for the Mac application. MOUNT, EJECT and MEDIA are not for
// the Mac: they are executed here and answered with RESULT lines in the Mac log.
static uint32 poll_command(uint32 mac_buf, uint32 size)
{
	if (size < 2)
		return 0;
	media_refresh();
	static char line[CMD_BUF_SIZE];
	for (int guard = 0; guard < 16; guard++) {
		uint32 len = take_line(line, sizeof(line));
		if (len == 0)
			return 0;
		if (host_verb(line))
			continue;
		if (len > size - 1)
			len = size - 1;
		for (uint32 i = 0; i < len; i++)
			WriteMacInt8(mac_buf + i, line[i]);
		WriteMacInt8(mac_buf + len, 0);
		return len;
	}
	return 0;
}

// For appdrop_amiga.cpp (emulation task, Mac task time)
void agent_log(const char *text)
{
	log_text(text);
}

int agent_mount(const char *path, int flags, char *err, int errsize)
{
	last_error[0] = 0;
	int h = do_mount(path, MNT_AUTO, flags);
	if (err && errsize > 0) {
		strncpy(err, h > 0 ? "" : last_error, errsize - 1);
		err[errsize - 1] = 0;
	}
	return h;
}

void agent_emulop(M68kRegisters *r)
{
	if (r->d[0] == AGENT_FN_TASKTIME) {
		appdrop_tasktime();
		r->d[0] = appdrop_take_shutdown();	// 1: the response procedure calls ShutDwnPower
		return;
	}
	if (!enabled) {
		r->d[0] = AGENT_UNKNOWN;
		return;
	}
	switch (r->d[0]) {
		case AGENT_FN_HELLO: {
			UWORD attn = SysBase->AttnFlags;
			r->d[0] = AGENT_MAGIC;
			r->d[1] = AGENT_VERSION;
			r->d[2] = (attn & AFF_68060) ? 60 : (attn & AFF_68040) ? 40 : (attn & AFF_68030) ? 30 : 20;
			r->d[3] = AvailMem(MEMF_FAST) / 1024;
			r->d[4] = AvailMem(MEMF_CHIP) / 1024;
			break;
		}
		case AGENT_FN_LOG:
			log_line(r->a[0]);
			r->d[0] = 0;
			break;
		case AGENT_FN_TIME: {
			uint64 us = host_micros();
			r->d[0] = (uint32)(us >> 32);
			r->d[1] = (uint32)us;
			break;
		}
		case AGENT_FN_COUNTERS:
			r->d[0] = agent_frames;
			r->d[1] = agent_idle_calls;
			r->d[2] = agent_irqs;
			break;
		case AGENT_FN_POLL:
			r->d[0] = poll_command(r->a[0], r->d[1]);
			break;
		case AGENT_FN_QUIT:
			// Same path as Ctrl-C and the runsecs timeout: acted on in the next 60 Hz interrupt
			amiga_quit_request = 1;
			r->d[0] = 0;
			break;
		case AGENT_FN_DIR_LIST:
			r->d[0] = fn_dir_list(r);
			break;
		case AGENT_FN_MOUNT:
			r->d[0] = fn_mount(r);
			break;
		case AGENT_FN_UNMOUNT:
			r->d[0] = fn_unmount(r);
			break;
		case AGENT_FN_MEDIA:
			r->d[0] = fn_media(r);
			break;
		case AGENT_FN_ERROR_TEXT:
			r->d[0] = fn_error_text(r);
			break;
		case AGENT_FN_DIR_PATH:
			r->d[0] = fn_dir_path(r);
			break;
		case AGENT_FN_LOG_TAIL:
			fn_log_tail(r);
			break;
		case AGENT_FN_PATHS:
			r->d[0] = fn_paths(r);
			break;
		case AGENT_FN_REPORT: {
			// The presenter starts it (report.c's worker): no disk access here
			extern volatile int report_requested;	// video_amiga.cpp
			report_requested = 1;
			r->d[0] = 0;
			break;
		}
		case AGENT_FN_REQ_POLL:
		case AGENT_FN_REQ_DATA:
		case AGENT_FN_REQ_DONE:
		case AGENT_FN_XFER_READ:
		case AGENT_FN_XFER_WRITE:
		case AGENT_FN_SWITCH:
			hostctl_emulop(r);
			break;
		default:
			r->d[0] = AGENT_UNKNOWN;
			break;
	}
}
