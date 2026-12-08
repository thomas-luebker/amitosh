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

/* The pref value for a mode: "ahi" for the default, else "ahi/<8 hex digits>" */
static inline void ahi_pref_value(unsigned long id, char *out, int outlen)
{
	if (id == 0)
		snprintf(out, outlen, "ahi");
	else
		snprintf(out, outlen, "ahi/%08lx", id);
}

#endif
