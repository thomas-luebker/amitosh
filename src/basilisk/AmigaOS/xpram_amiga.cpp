/*
 *  xpram_amiga.cpp - XPRAM handling, AmigaOS specific stuff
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
#include <proto/exec.h>
#include <proto/dos.h>
#include <inline/dos.h>
#include <libraries/locale.h>
#include <proto/locale.h>

#include "sysdeps.h"
#include "xpram.h"
#include "clocklogic.h"

extern "C" void hlog(const char *, ...);		// kprintf.c


// XPRAM file name
#if POWERPC_ROM
static char XPRAM_FILE_NAME[] = "ENV:SheepShaver_NVRAM";
static char XPRAM_FILE_NAME_ARC[] = "ENVARC:SheepShaver_NVRAM";
#else
static char XPRAM_FILE_NAME[] = "ENV:Amitosh_XPRAM";
static char XPRAM_FILE_NAME_ARC[] = "ENVARC:Amitosh_XPRAM";
#endif


/*
 *  Load XPRAM from settings file
 */

void LoadXPRAM(const char *vmdir)
{
	BPTR fh;
	if ((fh = Open(XPRAM_FILE_NAME, MODE_OLDFILE)) != NULL) {
		Read(fh, XPRAM, XPRAM_SIZE);
		Close(fh);
	}
}


/*
 *  Save XPRAM to settings file
 */

void SaveXPRAM(void)
{
	BPTR fh;
	if ((fh = Open(XPRAM_FILE_NAME, MODE_NEWFILE)) != NULL) {
		Write(fh, XPRAM, XPRAM_SIZE);
		Close(fh);
	}
	if ((fh = Open(XPRAM_FILE_NAME_ARC, MODE_NEWFILE)) != NULL) {
		Write(fh, XPRAM, XPRAM_SIZE);
		Close(fh);
	}
}


/*
 *  Delete PRAM file
 */

void ZapPRAM(void)
{
	DeleteFile(XPRAM_FILE_NAME);
	DeleteFile(XPRAM_FILE_NAME_ARC);
}


/*
 *  Time zone from the Amiga (clocklogic.h). The clock itself is the Amiga's
 *  already (TimerDateTime); this tells the Mac how far that is from GMT, as the
 *  Map / Date & Time control panel would.
 */

static void zone_from_amiga(void)
{
	struct Library *LocaleBase = OpenLibrary((STRPTR)"locale.library", 38);
	long gmt_min = 0;
	int have_locale = 0;
	if (LocaleBase) {
		struct Locale *loc = OpenLocale(NULL);
		if (loc) {
			gmt_min = loc->loc_GMTOffset;
			have_locale = 1;
			CloseLocale(loc);
		}
		CloseLibrary(LocaleBase);
	}

	char tz[64];
	if (GetVar((STRPTR)"TZ", (STRPTR)tz, sizeof(tz), GVF_GLOBAL_ONLY) < 0)
		tz[0] = 0;
	struct DateStamp ds;
	DateStamp(&ds);
	struct clk_date now;
	clk_days_to_date(ds.ds_Days, ds.ds_Minute * 60L + ds.ds_Tick / TICKS_PER_SECOND, &now);
	long std_east = 0, dst_east = 0;
	int dst = clk_tz_dst(tz, &now, &std_east, &dst_east);
	if (!have_locale && dst == -2) {
		hlog("INIT time zone: no locale.library and no TZ, the Mac's setting is kept");
		return;
	}

	const int r = CLK_XPRAM_GMTDELTA;
	unsigned long old = ((unsigned long)XPRAM[r] << 24) | ((unsigned long)XPRAM[r + 1] << 16) |
		((unsigned long)XPRAM[r + 2] << 8) | XPRAM[r + 3];
	unsigned long v = clk_gmt_delta(gmt_min, dst, std_east, dst_east, old);
	XPRAM[r] = v >> 24;
	XPRAM[r + 1] = v >> 16;
	XPRAM[r + 2] = v >> 8;
	XPRAM[r + 3] = v;
	long east = (long)(v << 8) >> 8;		// 24 bit signed
	hlog("INIT time zone: locale GMT offset %ld min, TZ \"%s\" (daylight saving %s): "
		"Mac %ld min east of GMT, daylight saving %s (was %08lx)", gmt_min, tz,
		dst == 1 ? "on" : dst == 0 ? "off" : "unknown", east / 60, (v >> 31) ? "on" : "off", old);
}

void XPRAMFromHost(void)
{
	zone_from_amiga();
}
