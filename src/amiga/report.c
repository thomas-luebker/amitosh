/*
 *  report.c - "Send report": logs, prefs and machine info in one archive
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  report_make() fills the drawer SYS:Amitosh-Report with copies of the logs,
 *  the prefs, a machine description and a README.txt that lists every file
 *  and says where to send it. If an LhA is installed (C:LhA, C:lha, ...) the
 *  drawer is packed into SYS:Amitosh-Report.lha and removed; without one the
 *  drawer stays. Never in it: the ROM, disk images, the PRAM (XPRAM) file.
 *
 *  It runs where DOS is allowed: the settings window (main task), the remote
 *  control process (REPORT verb), or the worker process below (the hotkey in
 *  the Mac window, the button in Amitosh Control in the Mac). The worker also
 *  writes the freeze report, so the presenter process never waits for a disk.
 *
 *  sprintf here is amiga.lib's (RawDoFmt): l formats, and strlen() for the length.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/libraries.h>
#include <exec/resident.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/datetime.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <stdarg.h>
#include <string.h>
#include <stdio.h>

#include "report.h"
#include "report_logic.h"
#include "gui/config.h"

#ifndef AMITOSH_CPU
#define AMITOSH_CPU "?"
#endif

extern struct ExecBase *SysBase;
extern const char amitosh_version[];		/* main_amiga.cpp */
extern void hlog(const char *, ...);		/* kprintf.c */
extern const char *hlog_disk_name(int old);

report_state_fn report_state_hook = NULL;

static const UWORD put_char[] = { 0x16c0, 0x4e75 };	/* move.b d0,(a3)+ ; rts */

/* ---------------------------------------------------------------------------
 *  machine.txt is built in memory
 * ------------------------------------------------------------------------- */
#define MT_SIZE 24000
static char mt[MT_SIZE];
static int mt_n;

/* One formatted piece (RawDoFmt: %ld %lx %lu %s; every %s capped with %.Ns) */
static void rap(const char *fmt, ...)
{
	char line[700];
	va_list a;
	int n;
	va_start(a, fmt);
	RawDoFmt((CONST_STRPTR)fmt, (APTR)a, (void (*)())put_char, line);
	va_end(a);
	line[sizeof(line) - 1] = 0;
	n = strlen(line);
	if (mt_n + n >= MT_SIZE - 1)
		n = MT_SIZE - 1 - mt_n;
	if (n > 0) {
		memcpy(mt + mt_n, line, n);
		mt_n += n;
		mt[mt_n] = 0;
	}
}

#define MAX_NODES 80
struct node_copy { char name[36]; UWORD ver, rev; };
static struct node_copy nodes[MAX_NODES];

/* Names (and versions) of an exec list of libraries, devices or resources */
static int copy_list(struct List *list, int libs)
{
	struct Node *n;
	int k = 0;
	Forbid();
	for (n = list->lh_Head; n->ln_Succ && k < MAX_NODES; n = n->ln_Succ) {
		const char *s = n->ln_Name ? n->ln_Name : "?";
		strncpy(nodes[k].name, s, sizeof(nodes[k].name) - 1);
		nodes[k].name[sizeof(nodes[k].name) - 1] = 0;
		nodes[k].ver = libs ? ((struct Library *)n)->lib_Version : 0;
		nodes[k].rev = libs ? ((struct Library *)n)->lib_Revision : 0;
		k++;
	}
	Permit();
	return k;
}

static void list_section(const char *title, struct List *list, int libs, char *hints, int hmax)
{
	int k = copy_list(list, libs), i;
	rap("\n%.40s (%ld):\n", title, (long)k);
	for (i = 0; i < k; i++) {
		const char *h = report_hw_hint(nodes[i].name);
		if (libs)
			rap("  %.35s %ld.%ld\n", nodes[i].name, (long)nodes[i].ver, (long)nodes[i].rev);
		else
			rap("  %.35s\n", nodes[i].name);
		if (h && (int)(strlen(hints) + strlen(h) + strlen(nodes[i].name) + 8) < hmax) {
			if (!strstr(hints, h)) {
				if (hints[0])
					strcat(hints, "\n  ");
				strcat(hints, h);
				strcat(hints, ":");
			}
			/* the names go behind their hint: insert at the end of that hint's line */
			{
				char *at = strstr(hints, h) + strlen(h) + 1, *end = strchr(at, '\n');
				int len = strlen(nodes[i].name) + 1;
				if (!end)
					end = hints + strlen(hints);
				memmove(end + len, end, strlen(end) + 1);
				*end = ' ';
				memcpy(end + 1, nodes[i].name, len - 1);
			}
		}
	}
}

static void lib_version(const char *name, char *out)
{
	struct Library *l;
	Forbid();
	l = (struct Library *)FindName(&SysBase->LibList, (CONST_STRPTR)name);
	if (l)
		sprintf(out, "%ld.%ld", (long)l->lib_Version, (long)l->lib_Revision);
	else
		strcpy(out, "not loaded");
	Permit();
}

static void date_now(char *out)
{
	struct DateTime dt;
	char day[16], date[16], time[16];
	memset(&dt, 0, sizeof(dt));
	DateStamp(&dt.dat_Stamp);
	dt.dat_Format = FORMAT_DOS;
	dt.dat_StrDay = (STRPTR)day;
	dt.dat_StrDate = (STRPTR)date;
	dt.dat_StrTime = (STRPTR)time;
	day[0] = date[0] = time[0] = 0;
	DateToStr(&dt);
	sprintf(out, "%.15s %.15s", date, time);
}

#define MAX_MEM 16
struct mem_copy { char name[32]; UWORD attr; ULONG lower, upper, free; };
static struct mem_copy mems[MAX_MEM];

static void build_machine(const char *why)
{
	struct ExecBase *eb = SysBase;
	const ULONG attn = eb->AttnFlags;
	struct Library *vl;
	struct MemHeader *mh;
	struct Screen *scr;
	char v[24], hints[400];
	int k = 0, i;

	mt_n = 0;
	mt[0] = 0;
	date_now(v);
	rap("Amitosh %.20s, built for the %.10s (%.20s)\n", amitosh_version, AMITOSH_CPU, __DATE__);
	rap("Report made %.40s, asked for by: %.60s\n\n", v, why);

	rap("CPU: %.30s, FPU: %.20s (AttnFlags $%04lx)\n", report_cpu_name(attn), report_fpu_name(attn), (ULONG)attn);
	{
		char id[64];
		int n;
		strncpy(id, eb->LibNode.lib_IdString ? (const char *)eb->LibNode.lib_IdString : "-", sizeof(id) - 1);
		id[sizeof(id) - 1] = 0;
		for (n = strlen(id); n > 0 && (id[n - 1] == '\n' || id[n - 1] == '\r'); )
			id[--n] = 0;
		rap("Kickstart: exec %ld.%ld, SoftVer %ld, \"%.60s\"\n", (long)eb->LibNode.lib_Version,
			(long)eb->LibNode.lib_Revision, (long)eb->SoftVer, id);
	}
	vl = OpenLibrary((CONST_STRPTR)"version.library", 0);
	if (vl) {
		rap("Workbench: version.library %ld.%ld\n", (long)vl->lib_Version, (long)vl->lib_Revision);
		CloseLibrary(vl);
	} else
		rap("Workbench: version.library not found\n");
	rap("Clocks: VBlank %ld Hz, power supply %ld Hz, E clock %ld Hz\n", (long)eb->VBlankFrequency,
		(long)eb->PowerSupplyFrequency, (long)eb->ex_EClockFrequency);
	{
		static const char *const libs[] = { "graphics.library", "intuition.library", "dos.library",
			"cybergraphics.library", "Picasso96API.library", "rtg.library", "muimaster.library",
			"ahi.device", NULL };
		rap("Versions:");
		for (i = 0; libs[i]; i++) {
			if (i == 7) {	/* a device */
				struct Library *d;
				Forbid();
				d = (struct Library *)FindName(&eb->DeviceList, (CONST_STRPTR)libs[i]);
				if (d)
					sprintf(v, "%ld.%ld", (long)d->lib_Version, (long)d->lib_Revision);
				else
					strcpy(v, "not loaded");
				Permit();
			} else
				lib_version(libs[i], v);
			rap(" %.30s %.20s%.2s", libs[i], v, libs[i + 1] ? "," : "\n");
		}
	}
	if ((scr = LockPubScreen(NULL)) != NULL) {
		rap("Default public screen: %ldx%ld, depth %ld, mode ID $%08lx\n", (long)scr->Width, (long)scr->Height,
			(long)scr->RastPort.BitMap->Depth, (ULONG)GetVPModeID(&scr->ViewPort));
		UnlockPubScreen(NULL, scr);
	}

	rap("\nMemory: chip %ld KB free (largest %ld KB), fast %ld KB free (largest %ld KB)\n",
		(long)(AvailMem(MEMF_CHIP) >> 10), (long)(AvailMem(MEMF_CHIP | MEMF_LARGEST) >> 10),
		(long)(AvailMem(MEMF_FAST) >> 10), (long)(AvailMem(MEMF_FAST | MEMF_LARGEST) >> 10));
	Forbid();
	for (mh = (struct MemHeader *)eb->MemList.lh_Head; mh->mh_Node.ln_Succ && k < MAX_MEM;
			mh = (struct MemHeader *)mh->mh_Node.ln_Succ) {
		strncpy(mems[k].name, mh->mh_Node.ln_Name ? mh->mh_Node.ln_Name : "?", sizeof(mems[k].name) - 1);
		mems[k].name[sizeof(mems[k].name) - 1] = 0;
		mems[k].attr = mh->mh_Attributes;
		mems[k].lower = (ULONG)mh->mh_Lower;
		mems[k].upper = (ULONG)mh->mh_Upper;
		mems[k].free = mh->mh_Free;
		k++;
	}
	Permit();
	rap("Memory list (name, attributes, from - to, size, free):\n");
	for (i = 0; i < k; i++)
		rap("  %-24.31s $%04lx  %08lx - %08lx  %ld KB  %ld KB free\n", mems[i].name, (ULONG)mems[i].attr,
			mems[i].lower, mems[i].upper, (long)((mems[i].upper - mems[i].lower) >> 10), (long)(mems[i].free >> 10));

	hints[0] = 0;
	list_section("Libraries in memory", &eb->LibList, 1, hints, sizeof(hints));
	list_section("Devices in memory", &eb->DeviceList, 1, hints, sizeof(hints));
	list_section("Resources", &eb->ResourceList, 0, hints, sizeof(hints));
	rap("\nHardware hints (from the names above):\n  %.390s\n", hints[0] ? hints : "none (no PiStorm/Emu68, Vampire or UAE names found)");

	rap("\nEmulation:\n");
	if (report_state_hook) {
		static char st[3000];
		int n = report_state_hook(st, sizeof(st));
		if (n > 0 && mt_n + n < MT_SIZE - 1) {
			memcpy(mt + mt_n, st, n);
			mt_n += n;
			mt[mt_n] = 0;
		}
	} else
		rap("  the Mac is not running (this report was made before the Mac started)\n");
}

/* ---------------------------------------------------------------------------
 *  Files
 * ------------------------------------------------------------------------- */
#define MAX_ITEMS 16
struct item { char name[40]; char from[120]; char note[80]; };
static struct item items[MAX_ITEMS];
static int n_items;
static char missing[600];
static UBYTE io[8192];

static void add_item(const char *name, const char *from, const char *note)
{
	if (n_items >= MAX_ITEMS)
		return;
	strncpy(items[n_items].name, name, sizeof(items[n_items].name) - 1);
	strncpy(items[n_items].from, from, sizeof(items[n_items].from) - 1);
	strncpy(items[n_items].note, note, sizeof(items[n_items].note) - 1);
	n_items++;
}

static int write_file(const char *dir, const char *name, const char *data, long len)
{
	char path[200];
	BPTR f;
	LONG w;
	strcpy(path, dir);
	AddPart((STRPTR)path, (STRPTR)name, sizeof(path));
	f = Open((STRPTR)path, MODE_NEWFILE);
	if (!f)
		return 0;
	w = Write(f, (APTR)data, len);
	Close(f);
	return w == len;
}

/* Copy the end of a file (at most REPORT_LOG_MAX) into the drawer under name */
static void copy_in(const char *dir, const char *from, const char *name)
{
	char path[200], note[80];
	BPTR in, out;
	LONG size, start, got, total = 0;
	int ok = 1;
	in = Open((STRPTR)from, MODE_OLDFILE);
	if (!in) {
		if (strlen(missing) + strlen(from) + 4 < sizeof(missing)) {
			strcat(missing, "  ");
			strcat(missing, from);
			strcat(missing, "\n");
		}
		return;
	}
	Seek(in, 0, OFFSET_END);
	size = Seek(in, 0, OFFSET_BEGINNING);
	if (size < 0)
		size = 0;
	start = (LONG)report_copy_start((unsigned long)size, REPORT_LOG_MAX);
	if (start)
		Seek(in, start, OFFSET_BEGINNING);
	strcpy(path, dir);
	AddPart((STRPTR)path, (STRPTR)name, sizeof(path));
	out = Open((STRPTR)path, MODE_NEWFILE);
	if (!out) {
		Close(in);
		add_item(name, from, "could not be written");
		return;
	}
	while ((got = Read(in, io, sizeof(io))) > 0) {
		if (Write(out, io, got) != got) {
			ok = 0;
			break;
		}
		total += got;
	}
	Close(out);
	Close(in);
	if (!ok)
		sprintf(note, "write failed after %ld KB", (long)(total >> 10));
	else if (start)
		sprintf(note, "the last %ld KB of %ld KB", (long)(total >> 10), (long)(size >> 10));
	else
		sprintf(note, "%ld KB", (long)((total + 1023) >> 10));
	add_item(name, from, note);
}

/* The active named configuration, from the "config" line of ENV:Amitosh_prefs */
static int active_config(char *out)
{
	BPTR f = Open((STRPTR)"ENV:Amitosh_prefs", MODE_OLDFILE);
	char line[120];
	int found = 0;
	out[0] = 0;
	if (!f)
		return 0;
	while (FGets(f, (STRPTR)line, sizeof(line))) {
		if (!strncmp(line, "config ", 7)) {
			found = config_sanitize(line + 7, out) > 0 && !config_is_default(out);
			break;
		}
	}
	Close(f);
	return found;
}

/* Delete the plain files of our drawer, then the drawer */
static void clear_drawer(const char *dir)
{
	BPTR l = Lock((STRPTR)dir, ACCESS_READ);
	static struct FileInfoBlock fib __attribute__((aligned(4)));
	char names[24][40], path[200];
	int n = 0, i;
	if (!l)
		return;
	if (Examine(l, &fib) && fib.fib_DirEntryType > 0)
		while (n < 24 && ExNext(l, &fib))
			if (fib.fib_DirEntryType < 0 && strlen(fib.fib_FileName) < 40)
				strcpy(names[n++], fib.fib_FileName);
	UnLock(l);
	for (i = 0; i < n; i++) {
		strcpy(path, dir);
		AddPart((STRPTR)path, (STRPTR)names[i], sizeof(path));
		DeleteFile((STRPTR)path);
	}
	DeleteFile((STRPTR)dir);
}

static const char *find_lha(void)
{
	static const char *const where[] = { "C:LhA", "C:lha", "SYS:C/LhA", "SYS:Tools/LhA",
		"SYS:Utilities/LhA", "SYS:System/LhA", NULL };
	int i;
	for (i = 0; where[i]; i++) {
		BPTR l = Lock((STRPTR)where[i], ACCESS_READ);
		if (l) {
			UnLock(l);
			return where[i];
		}
	}
	return NULL;
}

static long file_size(const char *path)
{
	static struct FileInfoBlock fib __attribute__((aligned(4)));
	BPTR l = Lock((STRPTR)path, ACCESS_READ);
	long s = -1;
	if (l) {
		if (Examine(l, &fib))
			s = fib.fib_Size;
		UnLock(l);
	}
	return s;
}

/* Pack the drawer's files into the archive. 1 = the archive is there */
static int pack(const char *lha)
{
	static char cmd[900];
	BPTR dir, old, in, out;
	LONG rc;
	int i;
	DeleteFile((STRPTR)REPORT_ARCHIVE);
	dir = Lock((STRPTR)REPORT_DRAWER, ACCESS_READ);
	if (!dir)
		return 0;
	sprintf(cmd, "\"%.60s\" a \"%.60s\"", lha, REPORT_ARCHIVE);
	for (i = 0; i < n_items; i++)
		if (strlen(cmd) + strlen(items[i].name) + 4 < sizeof(cmd)) {
			strcat(cmd, " \"");
			strcat(cmd, items[i].name);
			strcat(cmd, "\"");
		}
	in = Open((STRPTR)"NIL:", MODE_OLDFILE);
	out = Open((STRPTR)"NIL:", MODE_NEWFILE);
	old = CurrentDir(dir);
	rc = (in && out) ? SystemTags((STRPTR)cmd, SYS_Input, (ULONG)in, SYS_Output, (ULONG)out,
		NP_StackSize, 32768, TAG_END) : -1;
	CurrentDir(old);
	UnLock(dir);
	if (in)
		Close(in);
	if (out)
		Close(out);
	hlog("REPORT %s: return code %ld, archive %ld bytes", cmd, (long)rc, file_size(REPORT_ARCHIVE));
	return rc == 0 && file_size(REPORT_ARCHIVE) > 0;
}

static volatile int making = 0;

int report_make(const char *why, char *msg, int max)
{
	static char readme[4000], line[300];
	char cfg[CONFIG_NAME], cfgpath[80];
	const char *lha;
	BPTR l;
	int i, packed = 0;

	Forbid();
	if (making) {
		Permit();
		strncpy(msg, "A report is being made already. Try again in a few seconds.", max - 1);
		msg[max - 1] = 0;
		return 0;
	}
	making = 1;
	Permit();

	hlog("REPORT making a report (asked for by: %s)", why);
	n_items = 0;
	missing[0] = 0;
	clear_drawer(REPORT_DRAWER);
	l = CreateDir((STRPTR)REPORT_DRAWER);
	if (!l) {
		hlog("ERROR REPORT the drawer %s could not be created (error %ld)", REPORT_DRAWER, (long)IoErr());
		sprintf(msg, "The report could not be written: the drawer %.40s could not be created "
			"(the disk may be write-protected or full).", REPORT_DRAWER);
		making = 0;
		return 0;
	}
	UnLock(l);

	add_item("README.txt", "-", "this text");
	build_machine(why);
	add_item("machine.txt", "-", write_file(REPORT_DRAWER, "machine.txt", mt, mt_n) ?
		"CPU, Kickstart, Workbench, libraries, memory, emulation state" : "could not be written");

	copy_in(REPORT_DRAWER, "RAM:Amitosh-Host.log", "Amitosh-Host.log");
	copy_in(REPORT_DRAWER, hlog_disk_name(0), "Amitosh-Host-disk.log");
	copy_in(REPORT_DRAWER, hlog_disk_name(1), "Amitosh-Host-previous.log");
	copy_in(REPORT_DRAWER, "RAM:Amitosh-Mac.log", "Amitosh-Mac.log");
	copy_in(REPORT_DRAWER, "PROGDIR:Amitosh.crash", "Amitosh.crash");
	copy_in(REPORT_DRAWER, FREEZE_FILE, "Amitosh-Freeze.txt");
	copy_in(REPORT_DRAWER, "ENV:Amitosh_prefs", "Amitosh_prefs.txt");
	if (active_config(cfg)) {
		config_path(cfg, cfgpath, sizeof(cfgpath));
		copy_in(REPORT_DRAWER, cfgpath, "Amitosh_config.prefs");
	}

	lha = find_lha();
	/* README.txt last: it lists everything */
	date_now(line);
	readme[0] = 0;
	sprintf(readme,
		"Amitosh report\n"
		"==============\n"
		"Made %.40s by Amitosh %.20s (%.10s build), asked for by: %.60s.\n\n"
		"Please send it with a few lines on what you did and what happened:\n"
		"open a new issue at\n"
		"  " REPORT_ISSUES "\n"
		"and attach %.50s to it.\n"
		"GitHub may refuse an .lha file: then pack the files as .zip, or attach\n"
		"them one by one (they are plain text).\n\n"
		"What is in it (and nothing else):\n",
		line, amitosh_version, AMITOSH_CPU, why, lha ? REPORT_ARCHIVE : "the files of the drawer " REPORT_DRAWER);
	for (i = 0; i < n_items; i++) {
		sprintf(line, "  %-26.39s %-30.119s %.79s\n", items[i].name, items[i].from, items[i].note);
		if (strlen(readme) + strlen(line) < sizeof(readme) - 400)
			strcat(readme, line);
	}
	if (missing[0] && strlen(readme) + strlen(missing) < sizeof(readme) - 400) {
		strcat(readme, "\nLooked for, but not there (so not included):\n");
		strcat(readme, missing);
	}
	strcat(readme,
		"\nNever included: the Mac ROM, disk images, the PRAM file (ENVARC:Amitosh_XPRAM).\n"
		"Nothing was removed from the files. The logs and prefs show file names and\n"
		"paths (ROM, disk images, drawers), volume names, the names of Mac and Amiga\n"
		"programs and the libraries in memory. Look through them before you send\n"
		"the report if any of that matters to you.\n");
	write_file(REPORT_DRAWER, "README.txt", readme, strlen(readme));

	if (lha)
		packed = pack(lha);
	if (packed) {
		clear_drawer(REPORT_DRAWER);
		sprintf(msg, "The report is in %.40s (%ld files).\n\nPlease attach it to a new issue at\n"
			REPORT_ISSUES "\nwith a few lines on what happened. README.txt inside lists what it holds.",
			REPORT_ARCHIVE, (long)n_items);
	} else {
		DeleteFile((STRPTR)REPORT_ARCHIVE);
		sprintf(msg, "The report is in the drawer %.40s (%ld files; %.60s).\n\nPlease attach the files "
			"(or the drawer packed as .zip or .lha) to a new issue at\n" REPORT_ISSUES
			"\nwith a few lines on what happened. README.txt lists what it holds.",
			REPORT_DRAWER, (long)n_items, lha ? "LhA did not pack it" : "no LhA in C: to pack it");
	}
	hlog("REPORT done: %s, %ld files", packed ? REPORT_ARCHIVE : REPORT_DRAWER, (long)n_items);
	making = 0;
	return 1;
}

/* ---------------------------------------------------------------------------
 *  Worker process
 * ------------------------------------------------------------------------- */
enum { JOB_REPORT = 1, JOB_FREEZE };
static volatile int worker_busy = 0;
static int job_kind;
static char job_why[64];
static char *job_text = NULL;
static long job_len;
static char result_msg[1200];
static volatile int result_ready = 0;

static void flush_volume(const char *path)
{
	struct DevProc *dp = GetDeviceProc((STRPTR)path, NULL);
	if (dp) {
		DoPkt(dp->dvp_Port, ACTION_FLUSH, 0, 0, 0, 0, 0);
		FreeDeviceProc(dp);
	}
}

static void write_freeze(void)
{
	BPTR f = Open((STRPTR)FREEZE_FILE, MODE_NEWFILE);
	LONG w = -1;
	if (f) {
		w = Write(f, job_text, job_len);
		Close(f);
		flush_volume(FREEZE_FILE);
	}
	hlog(w == job_len ? "WARNING FREEZE report written to %s (%ld bytes, volume flushed)" :
		"ERROR FREEZE report could not be written to %s (%ld)", FREEZE_FILE, (long)w);
}

static void worker(void)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	me->pr_WindowPtr = (APTR)-1;		/* no "insert volume" requester: nobody may be looking */
	if (job_kind == JOB_FREEZE)
		write_freeze();
	else {
		static char m[1200];
		report_make(job_why, m, sizeof(m));
		Forbid();
		strcpy(result_msg, m);
		result_ready = 1;
		Permit();
	}
	Forbid();
	worker_busy = 0;		/* our code is not run again after this (Forbid until the process ends) */
}

/* Take the worker for a job: 0 = busy */
static int claim(void)
{
	int ok;
	Forbid();
	ok = !worker_busy;
	if (ok)
		worker_busy = 1;
	Permit();
	return ok;
}

static int launch(int kind)
{
	struct Process *p;
	job_kind = kind;
	p = CreateNewProcTags(NP_Entry, (ULONG)worker, NP_Name, (ULONG)"Amitosh report",
		NP_Priority, 0, NP_StackSize, 16384, TAG_END);
	if (!p) {
		worker_busy = 0;
		hlog("ERROR REPORT the worker process could not be started");
		return 0;
	}
	return 1;
}

int report_start(const char *why)
{
	if (!claim())
		return 0;
	strncpy(job_why, why, sizeof(job_why) - 1);
	job_why[sizeof(job_why) - 1] = 0;
	return launch(JOB_REPORT);
}

int report_result(char *msg, int max)
{
	int r = 0;
	Forbid();
	if (result_ready) {
		strncpy(msg, result_msg, max - 1);
		msg[max - 1] = 0;
		result_ready = 0;
		r = 1;
	}
	Permit();
	return r;
}

int freeze_write_start(const char *text, int len)
{
	if (!claim())
		return 0;
	if (!job_text)
		job_text = (char *)AllocVec(8192, MEMF_PUBLIC);
	if (!job_text) {
		worker_busy = 0;
		return 0;
	}
	if (len > 8192)
		len = 8192;
	memcpy(job_text, text, len);
	job_len = len;
	return launch(JOB_FREEZE);
}

int report_busy(void)
{
	return worker_busy;
}

int report_wait(int secs)
{
	int i;
	for (i = 0; i < secs * 10 && worker_busy; i++)
		Delay(5);
	if (!worker_busy && job_text) {
		FreeVec(job_text);
		job_text = NULL;
	}
	return !worker_busy;
}
