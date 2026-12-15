/*
 *  settings.c - logic shared by the MUI and GadTools preference windows
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <graphics/displayinfo.h>
#include <cybergraphx/cybergraphics.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/cybergraphics.h>
#include <libraries/asl.h>
#include <proto/asl.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <libraries/gadtools.h>
#include <intuition/intuition.h>
#include <clib/alib_protos.h>
#include <stdio.h>
#include <string.h>

#include <utility/hooks.h>
#include "settings.h"
#include "picklist.h"
#include "textwrap.h"

extern struct Library *CyberGfxBase;

const int memory_sizes[MEM_CHOICES] = { 8, 16, 32, 64, 128, 256 };
const char *sound_labels[4] = { "Off", "Paula (Amiga hardware)", "AHI (sound card)", NULL };
const char *memory_labels[MEM_CHOICES + 1] = { "8 MB", "16 MB", "32 MB", "64 MB", "128 MB", "256 MB", NULL };
const int disk_sizes[SIZE_CHOICES] = { 100, 250, 500, 1000, 2000 };
const char *disk_size_labels[SIZE_CHOICES + 1] = { "100 MB", "250 MB", "500 MB", "1 GB", "2 GB", NULL };

/* Bits per pixel of the Workbench screen, 0 if unknown. A colour window shows
   the Mac's thousands or millions of colours only when this is 15 or more (a
   16 or 32 bit RTG Workbench); on a palette Workbench CyberGraphX approximates
   every pixel with the screen's pens. Same rule as vl_screen_true_colour() in
   src/basilisk/include/video_logic.h. */
static int workbench_bits(void)
{
	struct Screen *scr = LockPubScreen(NULL);
	ULONG id;
	int bits = 0;
	if (scr == NULL)
		return 0;
	id = GetVPModeID(&scr->ViewPort);
	if (CyberGfxBase && id != INVALID_ID && IsCyberModeID(id))
		bits = (int)GetCyberIDAttr(CYBRIDATTR_DEPTH, id);
	else
		bits = (int)GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH);
	UnlockPubScreen(NULL, scr);
	return bits;
}

/* ---- Display: window or own screen (see displaypref.h) ---- */

int display_rtg_available(void)
{
	return CyberGfxBase != NULL;
}

/* The mode the screen choice starts with: an RTG mode of 640 x 480, else the smallest
   RTG mode of at least that size; DISP_NO_MODE without a graphics card */
unsigned long display_default_mode(void)
{
	ULONG id = INVALID_ID, best = INVALID_ID, bw = 0, bh = 0;

	if (!CyberGfxBase)
		return DISP_NO_MODE;
	while ((id = NextDisplayInfo(id)) != INVALID_ID) {
		ULONG w, h, dep;
		if (!IsCyberModeID(id))
			continue;
		w = GetCyberIDAttr(CYBRIDATTR_WIDTH, id);
		h = GetCyberIDAttr(CYBRIDATTR_HEIGHT, id);
		dep = GetCyberIDAttr(CYBRIDATTR_DEPTH, id);
		if (w < 640 || h < 480 || dep < 15)
			continue;
		if (best == INVALID_ID || w * h < bw * bh) {
			best = id; bw = w; bh = h;
		}
	}
	return best == INVALID_ID ? DISP_NO_MODE : (unsigned long)best;
}

/* The line under the display choice: the chosen screen mode, or what a window does */
void display_info(const struct display *d, char *out, int outlen)
{
	char text[160];

	text[0] = 0;
	if (d->kind == DISP_SCREEN) {
		if (!CyberGfxBase)
			strcpy(text, "No graphics card driver (CyberGraphX or Picasso96) found");
		else if (d->mode_id == DISP_NO_MODE)
			strcpy(text, "No screen mode chosen yet: use Choose screen mode...");
		else if (!IsCyberModeID((ULONG)d->mode_id))
			sprintf(text, "Mode %08lx is not a graphics card mode here", d->mode_id);
		else {
			struct NameInfo ni;
			ULONG w = GetCyberIDAttr(CYBRIDATTR_WIDTH, (ULONG)d->mode_id);
			ULONG h = GetCyberIDAttr(CYBRIDATTR_HEIGHT, (ULONG)d->mode_id);
			ULONG dep = GetCyberIDAttr(CYBRIDATTR_DEPTH, (ULONG)d->mode_id);
			ni.Name[0] = 0;
			GetDisplayInfoData(NULL, (UBYTE *)&ni, sizeof(ni), DTAG_NAME, (ULONG)d->mode_id);
			sprintf(text, "%ld x %ld, %ld bit  %.60s", (long)w, (long)h, (long)dep, (char *)ni.Name);
		}
	} else if (d->kind == DISP_WINDOW) {
		int wb = workbench_bits();
		if (d->colours > COL_BW && wb > 0 && wb < 15)
			sprintf(text, "Workbench is %ld bit, so the colours are approximated", (long)wb);
		else
			strcpy(text, "A window on the Workbench screen");
	} else
		strcpy(text, "A display setting Amitosh keeps as it is");
	strncpy(out, text, outlen - 1);
	out[outlen - 1] = 0;
}

/* Only graphics card (CyberGraphX / Picasso96) modes of at least 640 x 480 */
static ULONG mode_filter(struct Hook *hook, APTR obj, ULONG id)
{
	/* asl.library passes the ModeID itself in A1 (not a pointer to it): dereferencing it read
	   unmapped memory, so no mode passed and the requester closed at once (found on the guest) */
	ULONG m = id;
	(void)hook; (void)obj;
	return IsCyberModeID(m) && GetCyberIDAttr(CYBRIDATTR_WIDTH, m) >= 640 &&
		GetCyberIDAttr(CYBRIDATTR_HEIGHT, m) >= 480;
}

static void pick_notice(void *window, const char *text)
{
	struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"Amitosh",
		(UBYTE *)"%s", (UBYTE *)"OK" };
	APTR args[1];
	char w[1200];
	text_wrap(text, w, sizeof(w), 64);
	args[0] = (APTR)w;
	EasyRequestArgs((struct Window *)window, &es, NULL, args);
}

int display_pick_mode(void *window, unsigned long *mode_id)
{
	struct ScreenModeRequester *req;
	struct Hook hook;
	int ok = 0;

	if (!CyberGfxBase) {
		pick_notice(window, "No graphics card driver found: cybergraphics.library (CyberGraphX or\nPicasso96) could not be opened. Choose a window on Workbench instead.");
		return 0;
	}
	hook.h_Entry = (HOOKFUNC)HookEntry;
	hook.h_SubEntry = (HOOKFUNC)mode_filter;
	hook.h_Data = NULL;
	req = (struct ScreenModeRequester *)AllocAslRequestTags(ASL_ScreenModeRequest,
		ASLSM_Window, (ULONG)window,
		ASLSM_SleepWindow, window != NULL,
		ASLSM_TitleText, (ULONG)"Screen mode for the Mac",
		ASLSM_InitialDisplayID, *mode_id == DISP_NO_MODE ? INVALID_ID : (ULONG)*mode_id,
		ASLSM_DoWidth, FALSE, ASLSM_DoHeight, FALSE, ASLSM_DoDepth, FALSE,
		ASLSM_DoOverscanType, FALSE, ASLSM_DoAutoScroll, FALSE,
		ASLSM_FilterFunc, (ULONG)&hook,
		TAG_END);
	if (!req) {
		pick_notice(window, "The screen mode requester could not be opened (asl.library).");
		return 0;
	}
	if (AslRequestTags(req, TAG_END) && req->sm_DisplayID != INVALID_ID &&
	    IsCyberModeID(req->sm_DisplayID)) {
		*mode_id = (unsigned long)req->sm_DisplayID;
		ok = 1;
	}
	FreeAslRequest(req);
	return ok;
}

int memory_index(int mb)
{
	int i;
	for (i = 0; i < MEM_CHOICES - 1; i++)
		if (memory_sizes[i] >= mb)
			break;
	return i;
}

int rom_verdict(const char *path, char *out, int outlen)
{
	unsigned char head[10];
	char text[140];
	long size = 0;
	int ok = 0;
	BPTR f;

	if (!path[0])
		strcpy(text, "Choose your 1 MB Quadra or Centris ROM file");
	else if (!(f = Open((STRPTR)path, MODE_OLDFILE)))
		strcpy(text, "This file cannot be opened (missing, or in use)");
	else {
		struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
		long got = Read(f, head, sizeof(head));
		if (fib && ExamineFH(f, fib))
			size = fib->fib_Size;
		if (fib)
			FreeDosObject(DOS_FIB, fib);
		Close(f);
		if (got == sizeof(head) && size == 2048 * 1024)
			strcpy(text, "A 2 MB ROM is not supported; use a 1 MB Quadra or Centris ROM");
		else if (got != sizeof(head) || (size != 512 * 1024 && size != 1024 * 1024))
			strcpy(text, "Not a usable ROM: it must be 1 MB (Quadra or Centris)");
		else if (head[8] == 0x06 && head[9] == 0x7c) {
			sprintf(text, "Good: 32-bit clean ROM, %ld KB", size / 1024);
			ok = 1;
		} else {
			sprintf(text, "ROM version %02lx%02lx, %ld KB: not usable; needs version 067C (Quadra 650/700/800/900/950)",
				(unsigned long)head[8], (unsigned long)head[9], size / 1024);
		}
	}
	strncpy(out, text, outlen - 1);
	out[outlen - 1] = 0;
	return ok;
}

static int rom_name_known(const char *name)
{
	static const char *known[] = { "ROM", "Mac.ROM", "MacROM", "Mac ROM", "Macintosh.ROM",
		"Macintosh ROM", "Quadra.ROM", "BasiliskII.ROM", "Basilisk.ROM", "Basilisk II ROM",
		"ShapeShifter.ROM", "SS.ROM", "Mac-ROM", NULL };
	int i;
	for (i = 0; known[i]; i++)
		if (stricmp(name, known[i]) == 0)
			return 1;
	return 0;
}

#define SCAN_SUBDIRS 120

/* Look for ROM-like files in one drawer. When subdirs is not NULL the names of
   its drawers are collected there (up to SCAN_SUBDIRS), to be searched next. */
static int rom_scan_dir(const char *spec, char paths[][PATHLEN], int count, int max,
	struct FileInfoBlock *fib, char (*subdirs)[32], int *nsub)
{
	char dirname[PATHLEN], path[PATHLEN];
	BPTR dir;
	int k;

	if (!(dir = Lock((STRPTR)spec, ACCESS_READ)))
		return count;
	/* the real name of the drawer, so PROGDIR: and Work: do not list a file twice */
	if (!NameFromLock(dir, (STRPTR)dirname, sizeof(dirname)))
		strcpy(dirname, spec);
	if (Examine(dir, fib))
		while (count < max && ExNext(dir, fib)) {
			if (fib->fib_DirEntryType > 0) {
				if (subdirs && *nsub < SCAN_SUBDIRS && strlen(fib->fib_FileName) < 32)
					strcpy(subdirs[(*nsub)++], fib->fib_FileName);
				continue;
			}
			if (fib->fib_Size != 512 * 1024 && fib->fib_Size != 1024 * 1024 &&
			    fib->fib_Size != 2048 * 1024 && !rom_name_known(fib->fib_FileName))
				continue;
			strcpy(path, dirname);
			if (!AddPart((STRPTR)path, (STRPTR)fib->fib_FileName, sizeof(path)))
				continue;
			for (k = 0; k < count; k++)
				if (stricmp(paths[k], path) == 0)
					break;
			if (k == count) {
				strcpy(paths[count], path);
				count++;
			}
		}
	UnLock(dir);
	return count;
}

/* The program drawer, Data:, Work: and SYS:, each with its ROMs and Mac
   drawers, and one level of drawers below the top (Data:amitosh, ...) */
int rom_scan(char paths[][PATHLEN], int max)
{
	/* PROGDIR: is the CPU drawer when Amitosh runs; the ROM is usually put next to the icon, one up */
	static const char *roots[] = { "PROGDIR:", "PROGDIR:/", "Data:", "Work:", "SYS:", NULL };
	static const char *subs[] = { "ROMs", "Mac", NULL };
	static char subdirs[SCAN_SUBDIRS][32];
	char spec[PATHLEN];
	struct FileInfoBlock *fib;
	struct Process *me = (struct Process *)FindTask(NULL);
	APTR oldwin = me->pr_WindowPtr;
	int r, s, i, nsub, count = 0;

	if (!(fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL)))
		return 0;
	me->pr_WindowPtr = (APTR)-1;		/* no "insert volume" requesters while looking around */
	for (r = 0; roots[r]; r++) {
		nsub = 0;
		count = rom_scan_dir(roots[r], paths, count, max, fib, subdirs, &nsub);
		for (s = 0; subs[s]; s++) {
			strcpy(spec, roots[r]);
			if (AddPart((STRPTR)spec, (STRPTR)subs[s], sizeof(spec)))
				count = rom_scan_dir(spec, paths, count, max, fib, NULL, NULL);
		}
		for (i = 0; i < nsub && count < max; i++) {
			strcpy(spec, roots[r]);
			if (AddPart((STRPTR)spec, (STRPTR)subdirs[i], sizeof(spec)))
				count = rom_scan_dir(spec, paths, count, max, fib, NULL, NULL);
		}
	}
	me->pr_WindowPtr = oldwin;
	FreeDosObject(DOS_FIB, fib);
	return count;
}

int find_rom(char *out, int outlen)
{
	static char found[16][PATHLEN];
	char verdict[100];
	int i, n = rom_scan(found, 16);

	for (i = 0; i < n; i++)
		if (rom_verdict(found[i], verdict, sizeof(verdict))) {
			strncpy(out, found[i], outlen - 1);
			out[outlen - 1] = 0;
			return 1;
		}
	return 0;
}

int create_disk(const char *path, int mb, char *err, int errlen)
{
	const long chunk = 65536;
	long left = (long)mb * 16;		/* 64 KB blocks */
	void *buf;
	BPTR f, lock;
	const char *why = NULL;

	if (!path[0])
		why = "Enter a file name for the new disk first";
	else if ((lock = Lock((STRPTR)path, ACCESS_READ)) != 0) {
		UnLock(lock);
		why = "That file already exists. It was left alone";
	} else if (!(buf = AllocMem(chunk, MEMF_PUBLIC | MEMF_CLEAR)))
		why = "Not enough memory";
	else {
		if (!(f = Open((STRPTR)path, MODE_NEWFILE)))
			why = "The file cannot be created";
		else {
			while (left-- > 0)
				if (Write(f, buf, chunk) != chunk) {
					why = "Writing failed; is the volume full?";
					break;
				}
			Close(f);
			if (why)
				DeleteFile((STRPTR)path);
		}
		FreeMem(buf, chunk);
	}
	if (why) {
		strncpy(err, why, errlen - 1);
		err[errlen - 1] = 0;
		return 0;
	}
	return 1;
}

int shared_default(char *out, int outlen)
{
	static const char *const spec[] = { "PROGDIR:Shared", "PROGDIR:/Shared", NULL };
	int i, found = 0;
	for (i = 0; spec[i] && !found; i++) {
		BPTR l = Lock((STRPTR)spec[i], ACCESS_READ);
		struct FileInfoBlock *fib;
		if (!l)
			continue;
		if ((fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL))) {
			if (Examine(l, fib) && fib->fib_DirEntryType > 0) {
				if (!NameFromLock(l, (STRPTR)out, outlen))
					strncpy(out, spec[i], outlen - 1), out[outlen - 1] = 0;
				found = 1;
			}
			FreeDosObject(DOS_FIB, fib);
		}
		UnLock(l);
	}
	return found;
}

/* The Mac gets $0000-$1fff: the Chip memory header must be above it, and so
 * must everything exec and expansion.library may have put there before the
 * memory was reserved. */
int low_memory_ready(void)
{
	ULONG header, expansion, exec_bottom, stack;
	Forbid();
	header = (ULONG)FindName(&SysBase->MemList, (STRPTR)"chip memory");
	expansion = (ULONG)FindName(&SysBase->LibList, (STRPTR)"expansion.library");
	if (expansion)
		expansion -= ((struct Library *)expansion)->lib_NegSize;
	exec_bottom = (ULONG)SysBase - SysBase->LibNode.lib_NegSize;
	stack = (ULONG)SysBase->SysStkLower;
	Permit();
	return header >= 0x2000 && exec_bottom >= 0x2000 && stack >= 0x2000
		&& (!expansion || expansion >= 0x2000);
}

void disk_label(const char *path, char *out, int outlen)
{
	char text[PATHLEN + 40];
	BPTR f = Open((STRPTR)path, MODE_OLDFILE);

	if (!f)
		sprintf(text, "%s  (not found)", path);
	else {
		struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
		if (fib && ExamineFH(f, fib)) {
			unsigned long kb = fib->fib_Size / 1024;
			if (kb >= 1024 * 1024)
				sprintf(text, "%s  (%lu.%lu GB)", path, kb / (1024 * 1024), (kb / 1024 % 1024) * 10 / 1024);
			else if (kb >= 1024)
				sprintf(text, "%s  (%lu MB)", path, kb / 1024);
			else
				sprintf(text, "%s  (%lu KB)", path, kb);
		} else
			sprintf(text, "%s  (size unknown)", path);
		if (fib)
			FreeDosObject(DOS_FIB, fib);
		Close(f);
	}
	strncpy(out, text, outlen - 1);
	out[outlen - 1] = 0;
}

int ask_file(void *window, const char *initial, int save, int drawers, char *out, int outlen)
{
	struct FileRequester *req;
	char dir[PATHLEN], path[PATHLEN];
	int ok = 0;

	strncpy(dir, initial, sizeof(dir) - 1);
	dir[sizeof(dir) - 1] = 0;
	if (!drawers)
		*PathPart((STRPTR)dir) = 0;
	req = (struct FileRequester *)AllocAslRequestTags(ASL_FileRequest,
		ASLFR_Window, (ULONG)window,
		ASLFR_SleepWindow, window != NULL,
		ASLFR_InitialDrawer, (ULONG)dir,
		ASLFR_InitialFile, (ULONG)(drawers ? "" : (char *)FilePart((STRPTR)initial)),
		ASLFR_DrawersOnly, drawers,
		ASLFR_DoSaveMode, save,
		TAG_END);
	if (!req) {
		pick_notice(window, "The file requester could not be opened (asl.library, or not enough memory).");
		return 0;
	}
	if (AslRequestTags(req, TAG_END)) {
		strncpy(path, (char *)req->fr_Drawer, sizeof(path) - 1);
		path[sizeof(path) - 1] = 0;
		if (!drawers)
			AddPart((STRPTR)path, req->fr_File, sizeof(path));
		strncpy(out, path, outlen - 1);
		out[outlen - 1] = 0;
		ok = 1;
	}
	FreeAslRequest(req);
	return ok;
}

const char *disk_new(void *window, struct settings *s, int mb, int *added)
{
	static char msg[100];
	char path[PATHLEN];

	*added = 0;
	if (s->disk_count >= MAX_DISKS)
		return "The list is full";
	if (!ask_file(window, s->disk_count ? s->disks[s->disk_count - 1] : "", 1, 0, path, sizeof(path)))
		return NULL;
	if (!create_disk(path, mb, msg, sizeof(msg)))
		return msg;
	*added = disk_add(s, path);
	return "The disk was created. Mac OS will offer to initialize it.";
}

const char *ether_labels[MAX_ETHERS + 1];
static char ether_label_text[MAX_ETHERS][64];
static char ether_value_text[MAX_ETHERS][PATHLEN];
static int ethers;

static void add_ether(const char *label, const char *value)
{
	if (ethers >= MAX_ETHERS)
		return;
	strncpy(ether_label_text[ethers], label, sizeof(ether_label_text[0]) - 1);
	strncpy(ether_value_text[ethers], value, PATHLEN - 1);
	ether_labels[ethers] = ether_label_text[ethers];
	ether_labels[++ethers] = NULL;
}

void ether_init(const char *current)
{
	struct FileInfoBlock *fib;
	BPTR dir;
	int uae = 0, len;
	char value[PATHLEN];

	ethers = 0;
	ether_labels[0] = NULL;
	add_ether("None", "");
	add_ether("Built-in (uses your TCP/IP stack)", "nat");
	if ((fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL))) {
		if ((dir = Lock((STRPTR)"DEVS:Networks", ACCESS_READ))) {
			if (Examine(dir, fib))
				while (ExNext(dir, fib)) {
					len = strlen(fib->fib_FileName);
					if (fib->fib_DirEntryType > 0 || len < 8 || len > 50 ||
					    stricmp(fib->fib_FileName + len - 7, ".device") != 0)
						continue;
					if (stricmp(fib->fib_FileName, "uaenet.device") == 0)
						uae = 1;
					sprintf(value, "Networks/%s/0", fib->fib_FileName);
					add_ether(fib->fib_FileName, value);
				}
			UnLock(dir);
		}
		FreeDosObject(DOS_FIB, fib);
	}
	if (!uae)
		add_ether("uaenet.device", "uaenet.device/0");
	if (current && current[0] && ether_index(current) < 0)
		add_ether(current, current);
}

int ether_count(void)
{
	return ethers;
}

int ether_index(const char *ether)
{
	int i;
	for (i = 0; i < ethers; i++)
		if (stricmp(ether_value_text[i], ether) == 0)
			return i;
	return -1;
}

void ether_value(int index, char *out)
{
	if (index >= 0 && index < ethers)
		strcpy(out, ether_value_text[index]);
}

/* ---- a small text requester, for configuration names ---- */

enum { T_STRING = 1, T_OK, T_CANCEL };

int ask_text(void *window, const char *title, const char *prompt, char *inout, int outlen)
{
	struct Window *parent = (struct Window *)window, *w;
	struct Screen *scr;
	struct DrawInfo *dri;
	struct Gadget *glist = NULL, *last, *str;
	struct NewGadget ng;
	APTR vi;
	int fw = 8, fh = 8, width, row, y, pw, ok = 0, done = 0, locked = 0;

	if (parent)
		scr = parent->WScreen;
	else if ((scr = LockPubScreen(NULL)))
		locked = 1;
	if (!scr)
		return 0;
	if (!(vi = GetVisualInfoA(scr, NULL))) {
		if (locked)
			UnlockPubScreen(NULL, scr);
		return 0;
	}
	if ((dri = GetScreenDrawInfo(scr))) {
		fw = dri->dri_Font->tf_XSize;
		fh = dri->dri_Font->tf_YSize;
		FreeScreenDrawInfo(scr, dri);
	}
	row = fh + 8;
	width = 40 * fw;
	pw = (width - fw) / 2;
	y = scr->WBorTop + scr->Font->ta_YSize + 1 + 6;

	last = CreateContext(&glist);
	memset(&ng, 0, sizeof(ng));
	ng.ng_TextAttr = scr->Font;
	ng.ng_VisualInfo = vi;
	ng.ng_LeftEdge = scr->WBorLeft + 8; ng.ng_TopEdge = y; ng.ng_Width = width; ng.ng_Height = fh + 2;
	ng.ng_GadgetID = 0;
	last = CreateGadget(TEXT_KIND, last, &ng, GTTX_Text, (ULONG)prompt, TAG_END);
	y += fh + 6;
	ng.ng_TopEdge = y; ng.ng_Height = fh + 6; ng.ng_GadgetID = T_STRING;
	str = last = CreateGadget(STRING_KIND, last, &ng,
		GTST_String, (ULONG)inout, GTST_MaxChars, outlen - 1, TAG_END);
	y += row + 4;
	ng.ng_TopEdge = y; ng.ng_Width = pw; ng.ng_GadgetID = T_OK; ng.ng_GadgetText = (UBYTE *)"OK";
	ng.ng_Flags = PLACETEXT_IN;
	last = CreateGadget(BUTTON_KIND, last, &ng, TAG_END);
	ng.ng_LeftEdge += pw + fw; ng.ng_GadgetID = T_CANCEL; ng.ng_GadgetText = (UBYTE *)"Cancel";
	last = CreateGadget(BUTTON_KIND, last, &ng, TAG_END);
	y += row;

	w = last ? OpenWindowTags(NULL,
		WA_Title, (ULONG)title,
		WA_CustomScreen, (ULONG)scr,
		WA_Left, parent ? parent->LeftEdge + 20 : 40,
		WA_Top, parent ? parent->TopEdge + 30 : 40,
		WA_InnerWidth, width + 16,
		WA_InnerHeight, y + 4,
		WA_Gadgets, (ULONG)glist,
		WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_Activate, TRUE,
		WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY | BUTTONIDCMP | STRINGIDCMP,
		TAG_END) : NULL;
	if (w) {
		GT_RefreshWindow(w, NULL);
		ActivateGadget(str, w, NULL);
		while (!done) {
			struct IntuiMessage *msg;
			ULONG sig = Wait(1UL << w->UserPort->mp_SigBit);
			(void)sig;
			while ((msg = GT_GetIMsg(w->UserPort))) {
				ULONG cl = msg->Class;
				UWORD code = msg->Code;
				struct Gadget *g = (struct Gadget *)msg->IAddress;
				GT_ReplyIMsg(msg);
				if (cl == IDCMP_CLOSEWINDOW || (cl == IDCMP_VANILLAKEY && code == 27))
					done = 1;
				else if (cl == IDCMP_GADGETUP && (g->GadgetID == T_OK || g->GadgetID == T_STRING)) {
					ok = 1;
					done = 1;
				} else if (cl == IDCMP_GADGETUP && g->GadgetID == T_CANCEL)
					done = 1;
			}
		}
		if (ok) {
			strncpy(inout, (char *)((struct StringInfo *)str->SpecialInfo)->Buffer, outlen - 1);
			inout[outlen - 1] = 0;
		}
		CloseWindow(w);
	}
	FreeGadgets(glist);
	FreeVisualInfo(vi);
	if (locked)
		UnlockPubScreen(NULL, scr);
	return ok;
}

/* ---- a list requester, for choices that are too long for a cycle gadget (picklist.h) ---- */

enum { C_LIST = 1, C_OK, C_CANCEL };

int ask_choice(void *window, const char *title, const char **labels, int count, int active)
{
	static struct Node nodes[PICK_LIST_MAX];
	static struct List list;
	struct Window *parent = (struct Window *)window, *w;
	struct Screen *scr;
	struct DrawInfo *dri;
	struct Gadget *glist = NULL, *last, *lv;
	struct NewGadget ng;
	APTR vi;
	ULONG ls = 0, lm = 0;
	int fw = 8, fh = 8, width, row, y, pw, rows, i, result = -1, done = 0, locked = 0, sel;

	if (count < 1)
		return -1;
	if (count > PICK_LIST_MAX)
		count = PICK_LIST_MAX;
	sel = pick_clamp(active, count);
	if (parent)
		scr = parent->WScreen;
	else if ((scr = LockPubScreen(NULL)))
		locked = 1;
	if (!scr)
		return -1;
	if (!(vi = GetVisualInfoA(scr, NULL))) {
		if (locked)
			UnlockPubScreen(NULL, scr);
		return -1;
	}
	if ((dri = GetScreenDrawInfo(scr))) {
		fw = dri->dri_Font->tf_XSize;
		fh = dri->dri_Font->tf_YSize;
		FreeScreenDrawInfo(scr, dri);
	}
	NewList(&list);
	for (i = 0; i < count; i++) {
		nodes[i].ln_Name = (char *)labels[i];
		AddTail(&list, &nodes[i]);
	}
	rows = pick_rows(count, scr->Height, fh);
	row = fh + 8;
	width = 46 * fw;
	pw = (width - fw) / 2;
	y = scr->WBorTop + scr->Font->ta_YSize + 1 + 6;

	last = CreateContext(&glist);
	memset(&ng, 0, sizeof(ng));
	ng.ng_TextAttr = scr->Font;
	ng.ng_VisualInfo = vi;
	ng.ng_LeftEdge = scr->WBorLeft + 8; ng.ng_TopEdge = y; ng.ng_Width = width;
	ng.ng_Height = rows * fh + 4; ng.ng_GadgetID = C_LIST;
	lv = last = CreateGadget(LISTVIEW_KIND, last, &ng,
		GTLV_Labels, (ULONG)&list, GTLV_ShowSelected, (ULONG)NULL, GTLV_Selected, (ULONG)sel,
		GTLV_Top, (ULONG)(sel >= rows ? sel - rows / 2 : 0), GTLV_ScrollWidth, 16 + fw, TAG_END);
	y += rows * fh + 4 + 6;
	ng.ng_TopEdge = y; ng.ng_Height = fh + 6; ng.ng_Width = pw; ng.ng_GadgetID = C_OK;
	ng.ng_GadgetText = (UBYTE *)"OK"; ng.ng_Flags = PLACETEXT_IN;
	last = CreateGadget(BUTTON_KIND, last, &ng, TAG_END);
	ng.ng_LeftEdge += pw + fw; ng.ng_GadgetID = C_CANCEL; ng.ng_GadgetText = (UBYTE *)"Cancel";
	last = CreateGadget(BUTTON_KIND, last, &ng, TAG_END);
	y += row;

	w = last ? OpenWindowTags(NULL,
		WA_Title, (ULONG)title,
		WA_CustomScreen, (ULONG)scr,
		WA_Left, parent ? parent->LeftEdge + 20 : 40,
		WA_Top, parent ? parent->TopEdge + 20 : 20,
		WA_InnerWidth, width + 16,
		WA_InnerHeight, y + 4,
		WA_Gadgets, (ULONG)glist,
		WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_Activate, TRUE,
		WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY | BUTTONIDCMP | LISTVIEWIDCMP,
		TAG_END) : NULL;
	if (w) {
		GT_RefreshWindow(w, NULL);
		while (!done) {
			struct IntuiMessage *msg;
			Wait(1UL << w->UserPort->mp_SigBit);
			while ((msg = GT_GetIMsg(w->UserPort))) {
				ULONG cl = msg->Class, secs = msg->Seconds, mics = msg->Micros;
				UWORD code = msg->Code;
				struct Gadget *g = (struct Gadget *)msg->IAddress;
				GT_ReplyIMsg(msg);
				if (cl == IDCMP_CLOSEWINDOW || (cl == IDCMP_VANILLAKEY && code == 27))
					done = 1;
				else if (cl == IDCMP_VANILLAKEY && (code == 13 || code == 10)) {
					result = sel;
					done = 1;
				} else if (cl == IDCMP_VANILLAKEY) {		/* type-ahead: the next entry that starts with the key */
					int k = pick_find_char(labels, count, sel, code);
					if (k >= 0) {
						sel = k;
						GT_SetGadgetAttrs(lv, w, NULL, GTLV_Selected, (ULONG)sel,
							GTLV_MakeVisible, (ULONG)sel, TAG_END);
					}
				} else if (cl == IDCMP_GADGETUP && g->GadgetID == C_LIST) {
					if (code == sel && DoubleClick(ls, lm, secs, mics)) {
						result = sel;
						done = 1;
					}
					sel = code;
					ls = secs;
					lm = mics;
				} else if (cl == IDCMP_GADGETUP && g->GadgetID == C_OK) {
					result = sel;
					done = 1;
				} else if (cl == IDCMP_GADGETUP && g->GadgetID == C_CANCEL)
					done = 1;
			}
		}
		CloseWindow(w);
	}
	FreeGadgets(glist);
	FreeVisualInfo(vi);
	if (locked)
		UnlockPubScreen(NULL, scr);
	return result;
}

/* ---- configurations, as the two settings windows use them ---- */

int cfglist_init(struct cfglist *c, const char *active)
{
	int i, found = 0;
	c->count = config_list(c->names, MAX_CONFIGS);
	for (i = 0; i < c->count; i++) {
		c->labels[i] = c->names[i];
		if (stricmp(c->names[i], active) == 0)
			found = i;
	}
	c->labels[c->count] = NULL;
	return found;
}

const char *config_ui_switch(struct settings *s, const char *name, int *changed)
{
	const char *msg;
	*changed = 0;
	if (stricmp(name, s->config) == 0)
		return NULL;
	if ((msg = config_apply(s, CFG_SWITCH, name)) == NULL)
		*changed = 1;
	return msg;
}

const char *config_ui_new(void *window, struct settings *s, int duplicate, int *changed)
{
	char raw[CONFIG_NAME + 8], name[CONFIG_NAME];
	const char *msg;

	*changed = 0;
	if (duplicate)
		sprintf(raw, "%.24s copy", s->config);
	else
		raw[0] = 0;
	if (!ask_text(window, duplicate ? "Duplicate configuration" : "New configuration",
			duplicate ? "Name of the copy (letters, digits, space, - _)" :
			"Name of the new configuration (letters, digits, space, - _)", raw, sizeof(raw)))
		return NULL;
	if (!config_sanitize(raw, name))
		return "That name has no usable characters. Use letters, digits, spaces, - and _.";
	if (config_exists(name))
		return "A configuration with that name already exists. Choose another name.";
	if (!config_ensure_dir())
		return "The drawer ENVARC:Amitosh could not be created.";
	if ((msg = config_apply(s, duplicate ? CFG_DUPLICATE : CFG_NEW, name)) == NULL)
		*changed = 1;
	return msg;
}

const char *config_ui_delete(void *window, struct settings *s, int *changed)
{
	struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"Amitosh",
		(UBYTE *)"Delete the configuration \"%s\"?\nIts settings file is removed.",
		(UBYTE *)"Delete|Cancel" };
	APTR args[1];
	const char *msg;

	*changed = 0;
	if (config_is_default(s->config))
		return "The Default configuration cannot be deleted.";
	args[0] = (APTR)s->config;
	if (EasyRequestArgs((struct Window *)window, &es, NULL, args) != 1)
		return NULL;
	if ((msg = config_apply(s, CFG_DELETE, s->config)) == NULL)
		*changed = 1;
	return msg;
}

int ask_confirm(void *window, const char *text, const char *yes)
{
	struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"Amitosh",
		(UBYTE *)"%s", NULL };
	char gadgets[64];
	APTR args[1];
	char w[1200];
	sprintf(gadgets, "%.40s|Cancel", yes);
	es.es_GadgetFormat = (UBYTE *)gadgets;
	text_wrap(text, w, sizeof(w), 64);
	args[0] = (APTR)w;
	return EasyRequestArgs((struct Window *)window, &es, NULL, args) == 1;
}
