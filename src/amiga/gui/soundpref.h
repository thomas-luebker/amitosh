/*
 *  soundpref.h - the "sound" preference: "ahi" or "ahi/<hex id>" (Paula = no item)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Plain C, no Amiga calls, so the host tests can use it. The emulator core
 *  (audio_amiga.cpp) reads the same format with its own copy of the parser;
 *  keep the two in step (tests/prefs_test.cpp checks this one).
 */
#ifndef AMITOSH_SOUNDPREF_H
#define AMITOSH_SOUNDPREF_H

#include <stdio.h>
#include <stdlib.h>

/* "ahi" = AHI's default mode (ID 0), "ahi/0abc0002" = that mode; also 0x... and $... .
   Returns 1 if str asks for AHI, with the mode in *id */
static inline int ahi_pref_parse(const char *str, unsigned long *id)
{
	*id = 0;
	if (!str || (str[0] | 0x20) != 'a' || (str[1] | 0x20) != 'h' || (str[2] | 0x20) != 'i')
		return 0;
	str += 3;
	if (*str == '/') {
		char *end;
		unsigned long v;
		str++;
		if (*str == '$')
			str++;
		else if (str[0] == '0' && (str[1] | 0x20) == 'x')
			str += 2;
		v = strtoul(str, &end, 16);
		if (end != str)
			*id = v;
	}
	return 1;
}

/* AHI drivers whose hardware Amitosh checks itself before AHI_AllocAudio. AHI has no
   "hardware present" attribute: a driver whose LibInit succeeds keeps its modes in the
   database even when its card is missing, and some then stop the whole machine at
   AHI_AllocAudio. Seen: zz9000ax.audio on a ZZ9000 without the AX module raises a
   recovery alert ("ZZ9000AX not detected") that blocks the Amiga until it is clicked
   away. AHI_HW_ANY = nothing known to check. `driver` is AHIDB_Driver (the AUDN name
   of the mode file, e.g. "zz9000ax"); case does not matter */
enum { AHI_HW_ANY = 0, AHI_HW_ZZ9000AX };

static inline int ahi_driver_hardware(const char *driver)
{
	const char *want = "zz9000ax";
	if (!driver)
		return AHI_HW_ANY;
	while (*want && (*driver | 0x20) == *want)
		driver++, want++;
	return *want == 0 && *driver == 0 ? AHI_HW_ZZ9000AX : AHI_HW_ANY;
}

/* The pref value for a mode: "ahi" for the default, else "ahi/<8 hex digits>" */
static inline void ahi_pref_value(unsigned long id, char *out, int outlen)
{
	if (id == 0)
		snprintf(out, outlen, "ahi");
	else
		snprintf(out, outlen, "ahi/%08lx", id);
}

#endif
