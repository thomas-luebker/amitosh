/*
 *  ahipick.c - AHI audio mode choice for the preference windows
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  AHI is not a library file: its functions live in ahi.device. The settings
 *  windows open it only for the moment they need it (AHI_NO_UNIT: no unit, no
 *  hardware is touched, but AHI scans its drivers when the requester lists the
 *  modes). If the emulator itself has it open already (AHIBase is set), that
 *  base is used and left alone.
 *
 *  ahi_mode_problem says whether a mode can be used before anything allocates
 *  it: the emulator asks before AHI_AllocAudio, and the mode requester hides
 *  the modes it rejects.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <devices/ahi.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/ahi.h>
#include <intuition/intuition.h>
#include <libraries/configvars.h>
#include <utility/hooks.h>
#include <proto/intuition.h>
#include <proto/expansion.h>
#include <clib/alib_protos.h>
#include <stdio.h>
#include <string.h>

#include "settings.h"

int ahi_installed(void)
{
	BPTR lock = Lock((STRPTR)"DEVS:ahi.device", ACCESS_READ);
	int found = lock != 0;

	if (lock)
		UnLock(lock);
	if (!found) {		/* resident, or loaded from somewhere else */
		Forbid();
		found = FindName(&SysBase->DeviceList, (STRPTR)AHINAME) != NULL;
		Permit();
	}
	return found;
}

/* Make AHIBase valid. Returns 0 if ahi.device cannot be opened. close_ahi undoes it */
struct ahiopen {
	struct MsgPort *port;
	struct AHIRequest *io;
	struct Library *saved;
	int opened;
};

static int open_ahi(struct ahiopen *o)
{
	memset(o, 0, sizeof(*o));
	o->saved = AHIBase;
	if (AHIBase)
		return 1;
	o->port = CreateMsgPort();
	if (o->port)
		o->io = (struct AHIRequest *)CreateIORequest(o->port, sizeof(struct AHIRequest));
	if (o->io) {
		o->io->ahir_Version = 4;
		if (OpenDevice((STRPTR)AHINAME, AHI_NO_UNIT, (struct IORequest *)o->io, 0) == 0) {
			o->opened = 1;
			AHIBase = (struct Library *)o->io->ahir_Std.io_Device;
		}
	}
	if (!o->opened) {
		if (o->io)
			DeleteIORequest((struct IORequest *)o->io);
		if (o->port)
			DeleteMsgPort(o->port);
		return 0;
	}
	return 1;
}

static void close_ahi(struct ahiopen *o)
{
	if (o->opened) {
		AHIBase = o->saved;
		CloseDevice((struct IORequest *)o->io);
		DeleteIORequest((struct IORequest *)o->io);
		DeleteMsgPort(o->port);
	}
}

/* The MNT ZZ9000 (Zorro III, Zorro II) and its register with the "AX present" strap in
   bit 0 (ZZ_REG_AUDIO_CONFIG, as ZZDiag shows it and zz9000ax.audio tests it) */
#define ZZ9000_MANUFACTURER 0x6d6e
#define ZZ9000_PRODUCT_Z2   3
#define ZZ9000_PRODUCT_Z3   4
#define ZZ_REG_AUDIO_CONFIG 0xF4

/* 1 = a ZZ9000 with the ZZ9000AX sound module. Asked once: cards do not come and go */
static int zz9000ax_present(void)
{
	static int known = -1;
	struct ExpansionBase *ExpansionBase;
	struct ConfigDev *cd;

	if (known >= 0)
		return known;
	known = 0;
	if (!(ExpansionBase = (struct ExpansionBase *)OpenLibrary((STRPTR)"expansion.library", 0)))
		return known;
	cd = FindConfigDev(NULL, ZZ9000_MANUFACTURER, ZZ9000_PRODUCT_Z3);
	if (!cd)
		cd = FindConfigDev(NULL, ZZ9000_MANUFACTURER, ZZ9000_PRODUCT_Z2);
	if (cd && cd->cd_BoardAddr)
		known = (*(volatile UWORD *)((UBYTE *)cd->cd_BoardAddr + ZZ_REG_AUDIO_CONFIG) & 1) != 0;
	CloseLibrary((struct Library *)ExpansionBase);
	return known;
}

const char *ahi_mode_problem(unsigned long id)
{
	static char why[200];
	struct ahiopen o;
	char driver[40];
	ULONG known;

	if (!open_ahi(&o))
		return "ahi.device could not be opened (is AHI installed?)";
	/* Only the mode database and the driver's library base: no AHI_AllocAudio, so the
	   driver does not look for its hardware here */
	driver[0] = 0;
	known = AHI_GetAudioAttrs(id, NULL, AHIDB_Driver, (ULONG)driver, AHIDB_BufferLen, sizeof(driver), TAG_END);
	close_ahi(&o);
	if (!known || !driver[0]) {
		if (id == AHI_DEFAULT_ID)
			return "the AHI preferences name no default mode, or one that is not installed";
		snprintf(why, sizeof(why), "AHI has no audio mode %08lx (its driver is not installed, or the "
			"mode was chosen on another Amiga)", id);
		return why;
	}
	switch (ahi_driver_hardware(driver)) {
	case AHI_HW_ZZ9000AX:
		if (!zz9000ax_present()) {
			snprintf(why, sizeof(why), "the mode belongs to the ZZ9000AX sound module (driver %.30s), "
				"and this Amiga has no ZZ9000AX", driver);
			return why;
		}
		break;
	}
	return NULL;
}

void ahi_mode_label(unsigned long id, char *out, int outlen)
{
	struct ahiopen o;
	char name[80];

	if (id == AHI_DEFAULT_ID) {
		snprintf(out, outlen, "Default mode (AHI preferences)");
		return;
	}
	name[0] = 0;
	if (open_ahi(&o)) {
		AHI_GetAudioAttrs(id, NULL, AHIDB_Name, (ULONG)name, AHIDB_BufferLen, sizeof(name), TAG_END);
		close_ahi(&o);
	}
	if (name[0] && ahi_mode_problem(id))		/* in front: the field cuts long names */
		snprintf(out, outlen, "No hardware: %s", name);
	else if (name[0])
		snprintf(out, outlen, "%s", name);
	else
		snprintf(out, outlen, "Mode %08lx (not found)", id);
}

/* A failure the user must hear about: a button that does nothing looks like a bug in Amitosh */
static void notice(void *window, const char *text)
{
	struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"Amitosh", (UBYTE *)"%s", (UBYTE *)"OK" };
	APTR args[1];
	args[0] = (APTR)text;
	EasyRequestArgs((struct Window *)window, &es, NULL, args);
}

/* AHIR_FilterFunc (called through HookEntry): list only the modes that can be used.
   Message = the mode ID */
static ULONG mode_filter(struct Hook *h, APTR req, APTR id)
{
	(void)h;
	(void)req;
	return ahi_mode_problem((unsigned long)id) == NULL;
}

int ahi_pick(void *window, unsigned long *id)
{
	struct ahiopen o;
	struct AHIAudioModeRequester *req;
	struct Hook filter;
	int chosen = 0;

	if (!open_ahi(&o)) {
		notice(window, "ahi.device could not be opened, so no sound mode can be chosen. Is AHI installed? "
			"Sound stays on Paula.");
		return 0;
	}
	memset(&filter, 0, sizeof(filter));
	filter.h_Entry = (HOOKFUNC)HookEntry;
	filter.h_SubEntry = (HOOKFUNC)mode_filter;
	req = AHI_AllocAudioRequest(
		AHIR_Window, (ULONG)window,
		AHIR_FilterFunc, (ULONG)&filter,
		AHIR_SleepWindow, window != NULL,
		AHIR_TitleText, (ULONG)"Sound mode for the Mac",
		AHIR_InitialAudioID, *id == AHI_DEFAULT_ID ? AHI_INVALID_ID : *id,
		TAG_END);
	if (req) {
		if (AHI_AudioRequest(req, TAG_END)) {
			*id = req->ahiam_AudioID;
			chosen = 1;
		}
		AHI_FreeAudioRequest(req);
	} else
		notice(window, "The audio mode requester could not be opened (not enough memory).");
	close_ahi(&o);
	return chosen;
}
