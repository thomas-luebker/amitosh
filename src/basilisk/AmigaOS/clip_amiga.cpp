/*
 *  clip_amiga.cpp - Clipboard handling, AmigaOS implementation
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *  Rewritten for Amitosh 0.2.1: text both ways, in a process of its own.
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

/*
 *  Text between the Mac scrap ('TEXT', Mac Roman, CR) and the Amiga clipboard (clipboard.device
 *  unit 0, IFF FTXT, ISO-8859-1, LF). Pref "clipboard" (default on), "noclipconversion" keeps the
 *  characters as they are (line ends are still converted). Pure parts: cliptext.h.
 *
 *  The emulation task never talks to clipboard.device: a write can wait for another program that
 *  holds the clipboard, and the emulation task must not wait. The process "Amitosh clipboard" does
 *  all device I/O:
 *    Mac -> Amiga   PutScrap patch (emulation task): the Mac text is copied into a message and
 *                   posted to the process, which converts it and writes a FORM FTXT.
 *    Amiga -> Mac   clipboard.device calls our change hook when any program writes the clipboard;
 *                   the process reads the clip, converts it and leaves it as an "offer". At the next
 *                   GetScrap (a Mac program pastes or looks at the scrap) the emulation task takes
 *                   the offer and puts it into the Mac scrap (ZeroScrap + PutScrap, ScrapPutProc in
 *                   rom_patches.cpp). An offer is given once: after that the Mac scrap has it.
 *  Our own writes are recognised by their clip ID and do not come back to the Mac.
 *  Limits: CLIP_MAX bytes of text either way; bigger clips are left alone (host log).
 *  Pictures (PICT <-> ILBM) are not done yet (docs/BACKLOG.md).
 */

#include "sysdeps.h"

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <utility/hooks.h>
#include <devices/clipboard.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/dos.h>
#include <inline/exec.h>
#include <inline/dos.h>

#include <string.h>

#include "cpu_emulation.h"
#include "main.h"
#include "clip.h"
#include "curop.h"
#include "prefs.h"
#include "rom_patches.h"
#include "macos_util.h"
#include "cliptext.h"

#define DEBUG 0
#include "debug.h"

extern "C" void hlog(const char *, ...);		// kprintf.c: processes only (not the emulation task)
extern void KeepCodeResident(const char *why);	// main_amiga.cpp

#define CLIP_MAX (256 * 1024)		// text bytes, either way
#define FORM_MAX (CLIP_MAX + 64 * 1024)	// an FTXT we read at all (FONS and other chunks besides the text)

#define BARRIER() __asm__ __volatile__("" : : : "memory")

// Mac -> Amiga: the Mac text as it was (converted by the process). len 0 = too big, see skipped.
struct clip_msg {
	struct Message msg;
	ULONG len;
	ULONG skipped;
	UBYTE data[4];
};

// Amiga -> Mac: Mac Roman text with CR line ends, ready for the scrap
struct clip_offer {
	ULONG len;
	UBYTE data[4];
};

static bool clip_on = false;
static int conv_flags = 0;
static struct Process *volatile helper = NULL;
static struct MsgPort *volatile helper_port = NULL;
static volatile int helper_ready = 0, helper_ended = 0, helper_quit = 0;
static struct clip_offer *volatile offer = NULL;
static volatile bool injecting = false;		// our own ZeroScrap/PutScrap: not for the Amiga
static ULONG hook_mask = 0;

// Counters of the emulation task side, logged by the process
static volatile ULONG n_given = 0, n_nomem = 0, n_lost = 0;


/*
 *  The clipboard process
 */

// clipboard.device calls this in the context of the program that wrote the clip
static __saveds ULONG clip_hook_entry(register struct Hook *h __asm("a0"), register APTR obj __asm("a2"),
				      register struct ClipHookMsg *m __asm("a1"))
{
	Signal((struct Task *)h->h_Data, hook_mask);
	return 0;
}

static struct IOClipReq *ior = NULL;
static LONG last_id = -1;			// the clip ID last read or written by us

// Tell the device we are through with reading: read past the end (RKM: until io_Actual is 0)
static void read_done(ULONG end)
{
	UBYTE junk[64];
	ior->io_Offset = end;
	for (int guard = 0; guard < 100000; guard++) {
		ior->io_Command = CMD_READ;
		ior->io_Data = (STRPTR)junk;
		ior->io_Length = sizeof(junk);
		if (DoIO((struct IORequest *)ior) || ior->io_Actual == 0)
			break;
	}
}

// Read the current clip and, if it is text, make it the offer for the Mac
static void amiga_to_mac(bool first)
{
	UBYTE hdr[12];
	ior->io_Command = CMD_READ;
	ior->io_Offset = 0;
	ior->io_ClipID = 0;
	ior->io_Error = 0;
	ior->io_Data = (STRPTR)hdr;
	ior->io_Length = sizeof(hdr);
	if (DoIO((struct IORequest *)ior)) {
		hlog("CLIP clipboard.device read error %ld", (long)ior->io_Error);
		return;
	}
	const LONG id = ior->io_ClipID;
	const ULONG got = ior->io_Actual;
	if (id == last_id) {			// ours, or seen already
		read_done(got);
		return;
	}
	last_id = id;
	const ULONG size = ftxt_form_size(hdr, got);
	if (size == 0) {
		read_done(got);
		if (got && !first)
			hlog("CLIP the Amiga clipboard holds no text (pictures are not shared yet)");
		return;
	}
	if (size > FORM_MAX) {
		read_done(size);
		hlog("CLIP Amiga text of %lu bytes is more than the %ld KB limit: not given to the Mac",
			(unsigned long)size, (long)(CLIP_MAX / 1024));
		return;
	}
	UBYTE *form = (UBYTE *)AllocVec(size, MEMF_ANY);
	if (!form) {
		read_done(got);
		hlog("CLIP no memory for a clip of %lu bytes", (unsigned long)size);
		return;
	}
	memcpy(form, hdr, sizeof(hdr));
	ULONG have = sizeof(hdr);
	ior->io_Command = CMD_READ;
	ior->io_Data = (STRPTR)(form + have);
	ior->io_Length = size - have;
	ior->io_Offset = have;
	if (!DoIO((struct IORequest *)ior))
		have += ior->io_Actual;
	read_done(have);

	int cut = 0;
	UBYTE *text = (UBYTE *)AllocVec(have, MEMF_ANY);
	long n = text ? ftxt_extract(form, have, text, have, &cut) : -1;
	FreeVec(form);
	if (n <= 0) {
		if (text)
			FreeVec(text);
		return;				// empty text: nothing to give
	}
	struct clip_offer *o = (struct clip_offer *)AllocVec(sizeof(struct clip_offer) + CLIP_GROWTH * n, MEMF_ANY);
	if (!o) {
		FreeVec(text);
		return;
	}
	o->len = clip_amiga_to_mac(text, n, o->data, CLIP_GROWTH * n, conv_flags);
	FreeVec(text);
	if (o->len == 0 || o->len > CLIP_MAX) {
		if (o->len)
			hlog("CLIP Amiga text of %lu bytes is more than the %ld KB limit: not given to the Mac",
				(unsigned long)o->len, (long)(CLIP_MAX / 1024));
		FreeVec(o);
		return;
	}
	Forbid();
	struct clip_offer *old = offer;
	offer = o;
	Permit();
	if (old)
		FreeVec(old);
	hlog("CLIP Amiga -> Mac: %lu bytes of text, given to the Mac at its next paste%s", (unsigned long)o->len,
		first ? " (the clipboard as it was at the start)" : "");
}

// Write Mac text (as the Mac had it) to the Amiga clipboard
static void mac_to_amiga(const UBYTE *mac, ULONG len)
{
	UBYTE *text = (UBYTE *)AllocVec(CLIP_GROWTH * len + 1, MEMF_ANY);
	if (!text)
		return;
	ULONG n = clip_mac_to_amiga(mac, len, text, CLIP_GROWTH * len, conv_flags);
	ULONG fs = ftxt_size(n);
	UBYTE *form = (UBYTE *)AllocVec(fs, MEMF_ANY);
	if (!form) {
		FreeVec(text);
		return;
	}
	ftxt_build(text, n, form);
	FreeVec(text);
	ior->io_Command = CMD_WRITE;
	ior->io_Offset = 0;
	ior->io_ClipID = 0;
	ior->io_Error = 0;
	ior->io_Data = (STRPTR)form;
	ior->io_Length = fs;
	BYTE err = DoIO((struct IORequest *)ior);
	ior->io_Command = CMD_UPDATE;		// always: it ends the write and frees the clipboard
	DoIO((struct IORequest *)ior);
	FreeVec(form);
	if (err) {
		hlog("CLIP writing the Amiga clipboard failed (error %ld)", (long)err);
		return;
	}
	last_id = ior->io_ClipID;		// our own clip: the change hook will tell us about it
	hlog("CLIP Mac -> Amiga: %lu bytes of text", (unsigned long)n);
}

static __saveds void helper_func(void)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	me->pr_WindowPtr = (APTR)-1;
	struct MsgPort *port = CreateMsgPort();
	struct MsgPort *cport = CreateMsgPort();
	BYTE sig = AllocSignal(-1);
	struct Hook hook;
	bool dev = false, hooked = false;
	if (cport)
		ior = (struct IOClipReq *)CreateIORequest(cport, sizeof(struct IOClipReq));
	if (ior)
		dev = OpenDevice((CONST_STRPTR)"clipboard.device", PRIMARY_CLIP, (struct IORequest *)ior, 0) == 0;
	if (!port || !dev || sig < 0) {
		if (dev)
			CloseDevice((struct IORequest *)ior);
		if (ior)
			DeleteIORequest((struct IORequest *)ior);
		ior = NULL;
		if (cport)
			DeleteMsgPort(cport);
		if (port)
			DeleteMsgPort(port);
		if (sig >= 0)
			FreeSignal(sig);
		Forbid();
		helper_ready = 1;
		helper_ended = 1;
		return;
	}
	hook_mask = 1UL << sig;
	memset(&hook, 0, sizeof(hook));
	hook.h_Entry = (ULONG (*)())clip_hook_entry;
	hook.h_Data = me;
	ior->io_Command = CBD_CHANGEHOOK;
	ior->io_Data = (STRPTR)&hook;
	ior->io_Length = 1;
	hooked = DoIO((struct IORequest *)ior) == 0;
	helper_port = port;
	BARRIER();
	helper_ready = 1;
	hlog("CLIP process ready (clipboard.device unit 0, change hook %s)", hooked ? "installed" : "NOT installed: "
		"Amiga -> Mac only once, at the start");

	amiga_to_mac(true);

	ULONG given = 0, nomem = 0, lost = 0;
	while (!helper_quit) {
		ULONG s = Wait((1UL << port->mp_SigBit) | hook_mask | SIGBREAKF_CTRL_C);
		if (helper_quit)
			break;
		// Mac -> Amiga: only the newest text matters
		struct clip_msg *m, *last = NULL;
		while ((m = (struct clip_msg *)GetMsg(port)) != NULL) {
			if (m->len == 0)
				hlog("CLIP Mac text of %lu bytes is more than the %ld KB limit: not copied to the Amiga",
					(unsigned long)m->skipped, (long)(CLIP_MAX / 1024));
			if (last)
				FreeVec(last);
			last = m->len ? m : NULL;
			if (!m->len)
				FreeVec(m);
		}
		if (last) {
			mac_to_amiga(last->data, last->len);
			FreeVec(last);
		}
		if (s & hook_mask)
			amiga_to_mac(false);
		if (n_given != given || n_nomem != nomem || n_lost != lost) {
			if (n_given != given)
				hlog("CLIP the Mac took the Amiga text (%lu times so far)", (unsigned long)n_given);
			if (n_nomem != nomem)
				hlog("CLIP no Mac memory for the Amiga text (%lu times)", (unsigned long)n_nomem);
			if (n_lost != lost)
				hlog("CLIP %lu Mac texts were lost (no Amiga memory)", (unsigned long)n_lost);
			given = n_given;
			nomem = n_nomem;
			lost = n_lost;
		}
	}

	Forbid();
	helper_port = NULL;
	Permit();
	struct Message *msg;
	while ((msg = GetMsg(port)) != NULL)
		FreeVec(msg);
	if (hooked) {
		ior->io_Command = CBD_CHANGEHOOK;
		ior->io_Data = (STRPTR)&hook;
		ior->io_Length = 0;
		DoIO((struct IORequest *)ior);
	}
	CloseDevice((struct IORequest *)ior);
	DeleteIORequest((struct IORequest *)ior);
	ior = NULL;
	DeleteMsgPort(cport);
	DeleteMsgPort(port);
	FreeSignal(sig);
	Forbid();			// nothing may run between the flag and our end
	helper_ended = 1;
}


/*
 *  Initialization (main task, from InitAll)
 */

void ClipInit(void)
{
	clip_on = PrefsFindBool("clipboard");
	conv_flags = PrefsFindBool("noclipconversion") ? CLIP_NOCHARSET : 0;
	if (!clip_on) {
		hlog("INIT clipboard: off (pref clipboard false)");
		return;
	}
	helper_ready = helper_ended = helper_quit = 0;
	helper = CreateNewProcTags(
		NP_Entry, (ULONG)helper_func,
		NP_Name, (ULONG)"Amitosh clipboard",
		NP_Priority, 0,
		NP_StackSize, 8192,
		TAG_END
	);
	for (int i = 0; helper && !helper_ready && i < 250; i++)
		Delay(1);
	if (!helper_port) {
		hlog("INIT clipboard: the clipboard process did NOT start (no clipboard.device?), clipboard off");
		clip_on = false;
		return;
	}
	// (ScrapPutProc, needed for Amiga -> Mac, is made later by PatchROM: 32-bit ROMs only)
	hlog("INIT clipboard: on%s", conv_flags ? " (no character conversion)" : "");
}


/*
 *  Deinitialization (main task, DOS usable)
 */

void ClipExit(void)
{
#ifdef AMITOSH_NOCLIPEXIT
	return;
#endif
	clip_on = false;
	if (!helper)
		return;
	helper_quit = 1;
	Forbid();
	if (!helper_ended)
		Signal(&helper->pr_Task, SIGBREAKF_CTRL_C);
	Permit();
	for (int i = 0; !helper_ended && i < 100; i++)
		Delay(2);
	if (!helper_ended)
		KeepCodeResident("the clipboard process is still waiting for clipboard.device");
	else {
		Forbid();
		struct clip_offer *o = offer;
		offer = NULL;
		Permit();
		if (o)
			FreeVec(o);
	}
	helper = NULL;
}


/*
 * Mac application zeroes clipboard
 */

void ZeroScrap()
{
}


/*
 *  Mac application reads clipboard (emulation task, the GetScrap patch runs before GetScrap):
 *  new Amiga text goes into the Mac scrap first. No waiting here.
 */

void GetScrap(void **handle, uint32 type, int32 offset)
{
	CurOpMark mark(CUROP('C','L','P','G'), type);
	if (!clip_on || injecting || !ScrapPutProc || !offer)
		return;
	Forbid();
	struct clip_offer *o = offer;
	offer = NULL;
	Permit();
	if (!o)
		return;
	M68kRegisters r;
	memset(&r, 0, sizeof(r));
	r.d[0] = o->len;
	Execute68kTrap(0xa51e, &r);		// NewPtrSys()
	uint32 p = r.a[0];
	if (!p) {
		memset(&r, 0, sizeof(r));
		r.d[0] = o->len;
		Execute68kTrap(0xa11e, &r);	// NewPtr(): the current heap
		p = r.a[0];
	}
	if (!p) {
		n_nomem++;
		FreeVec(o);
		return;
	}
	memcpy(Mac2HostAddr(p), o->data, o->len);
	memset(&r, 0, sizeof(r));
	r.d[3] = o->len;
	r.d[4] = FOURCC('T','E','X','T');
	r.a[2] = p;
	r.a[5] = ReadMacInt32(0x904);		// CurrentA5: the application's own A5 world, as the trap had it
	injecting = true;
	Execute68k(ScrapPutProc, &r);		// ZeroScrap(); PutScrap(len, 'TEXT', p)
	injecting = false;
	memset(&r, 0, sizeof(r));
	r.a[0] = p;
	Execute68kTrap(0xa01f, &r);		// DisposePtr()
	FreeVec(o);
	n_given++;
}


/*
 *  Mac application wrote to clipboard (emulation task): hand the text to the clipboard process
 */

void PutScrap(uint32 type, void *scrap, int32 length)
{
	CurOpMark mark(CUROP('C','L','P','P'), type);
	D(bug("PutScrap type %08lx, data %08lx, length %ld\n", type, scrap, length));
	if (!clip_on || injecting || type != FOURCC('T','E','X','T') || length <= 0 || !helper_port)
		return;
	const ULONG n = (length > CLIP_MAX) ? 0 : length;
	struct clip_msg *m = (struct clip_msg *)AllocVec(sizeof(struct clip_msg) + n, MEMF_PUBLIC);
	if (!m) {
		n_lost++;
		return;
	}
	m->msg.mn_Node.ln_Type = NT_MESSAGE;
	m->msg.mn_Length = sizeof(struct clip_msg);
	m->msg.mn_ReplyPort = NULL;		// freed by the process
	m->len = n;
	m->skipped = length;
	if (n)
		memcpy(m->data, scrap, n);
	Forbid();
	if (helper_port)
		PutMsg(helper_port, &m->msg);
	else
		FreeVec(m);
	Permit();
}
