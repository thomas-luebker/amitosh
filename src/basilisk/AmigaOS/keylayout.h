/*
 *  keylayout.h - the Mac keyboard layout that matches the Amiga keymap
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Keys go to the Mac by position (video_amiga.cpp keycode2mac): the Amiga
 *  raw key of a key cap becomes the ADB code of the key at the same place on
 *  an Apple Extended Keyboard II ISO (pref keyboardtype 5). Which character a
 *  position types is the business of the Mac's keyboard layout ('KCHR'
 *  resource) - U.S. unless chosen otherwise in the Keyboard control panel.
 *
 *  The layout the Mac starts with is the itlbKeys field (offset 16) of the
 *  System's 'itlb' 0 (Roman script); the Keyboard control panel and the
 *  Keyboard menu write it there. Amitosh puts the layout of the Amiga's default
 *  keymap into that field as the resource is loaded (rsrc_patches.cpp), at
 *  every start, so the Mac types what the Amiga types. Mac OS writes the field
 *  back into the System file when it shuts down (seen on 8.0), so the disk
 *  remembers the last layout; harmless, it is set again at the next start.
 *  Pref keylayout: "auto" (default), "mac" (leave the Mac's own choice alone),
 *  or a KCHR number. A keymap without a matching Mac layout leaves it alone.
 *
 *  The ids are those of the Roman 'KCHR' resources in the U.S. System files of
 *  Mac OS 7.5.5, 8.0 and 8.1 (all three have every id below). No system calls:
 *  used by main_amiga.cpp and by tests/keylayout_test.c.
 */
#ifndef KEYLAYOUT_H
#define KEYLAYOUT_H

#include <string.h>

#define KL_ITLB_KEYS 16			/* offset of itlbKeys in 'itlb' */
#define KL_KEEP (-1)			/* do not change the Mac's layout */

struct kl_map {
	const char *keymap;		/* keymap name (DEVS:Keymaps) */
	int kchr;					/* Mac 'KCHR' id */
	const char *mac;			/* its name in the Keyboard control panel */
};

static const struct kl_map kl_maps[] = {
	{"usa", 0, "U.S."}, {"usa0", 0, "U.S."}, {"usa1", 0, "U.S."}, {"us", 0, "U.S."},
	{"d", 3, "German"}, {"deutsch", 3, "German"},
	{"gb", 2, "British"}, {"british", 2, "British"},
	{"f", 1, "French"}, {"francais", 1, "French"},
	{"i", 4, "Italian"}, {"italiano", 4, "Italian"},
	{"e", 8, "Spanish"}, {"espanol", 8, "Spanish"},
	{"s", 7, "Swedish"}, {"svenska", 7, "Swedish"},
	{"sf", 17, "Finnish"}, {"suomi", 17, "Finnish"},
	{"dk", 9, "Danish"}, {"dansk", 9, "Danish"},
	{"n", 12, "Norwegian"}, {"norsk", 12, "Norwegian"},
	{"ch1", 18, "Swiss French"}, {"ch2", 19, "Swiss German"},
	{"cdn", 11, "Canadian French"},
	{"nl", 26, "Dutch"}, {"b", 6, "Flemish"}, {"be", 6, "Flemish"},
	{0, 0, 0}
};

static inline int kl_lower_eq(const char *a, const char *b)
{
	for (; *a && *b; a++, b++) {
		char x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a;
		char y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b;
		if (x != y)
			return 0;
	}
	return *a == *b;
}

/* The entry for an Amiga keymap name, or NULL (no Roman Mac layout for it:
   usa2 = Dvorak, greek, rus*, polska, tr, ...) */
static inline const struct kl_map *kl_find(const char *keymap)
{
	int i;
	if (!keymap)
		return 0;
	for (i = 0; kl_maps[i].keymap; i++)
		if (kl_lower_eq(keymap, kl_maps[i].keymap))
			return &kl_maps[i];
	return 0;
}

/* The KCHR id to start the Mac with, or KL_KEEP. pref: the keylayout pref
   (NULL = "auto"); keymap: the Amiga's default keymap name. */
static inline int kl_choose(const char *pref, const char *keymap)
{
	const struct kl_map *m;
	if (pref && *pref && !kl_lower_eq(pref, "auto")) {
		long v = 0;
		const char *p = pref;
		if (*p < '0' || *p > '9')
			return KL_KEEP;			/* "mac", "off", anything else */
		while (*p >= '0' && *p <= '9' && v < 32768)
			v = v * 10 + (*p++ - '0');
		return *p || v > 32767 ? KL_KEEP : (int)v;
	}
	m = kl_find(keymap);
	return m ? m->kchr : KL_KEEP;
}

/* itlbKeys after the patch */
static inline int kl_itlb_keys(int current, int chosen)
{
	return chosen == KL_KEEP ? current : chosen;
}

/* Is the Mac layout one whose ISO keys are ANSI-like: $0A types the section
   sign and $32 the ` ~ (U.S., British, Australian, Dutch)? */
static inline int kl_ansi_like(int kchr)
{
	return kchr == 0 || kchr == 2 || kchr == 15 || kchr == 26;
}

/* The ADB code for Amiga raw key raw, given keycode2mac's code adb and the
   Mac layout kchr. keycode2mac sends the ISO codes: raw $00 (left of 1) as
   $0A and raw $30 (left of Z, international keyboards only) as $32. With the
   layouts above that types the section sign where an Amiga U.S. or British
   keyboard has ` ~, and ` where a British one has \ |. There, raw $00 goes
   as $32 and raw $30 as $2A (\ |). */
static inline int kl_adb(int kchr, int raw, int adb)
{
	if (!kl_ansi_like(kchr))
		return adb;
	if (raw == 0x00)
		return 0x32;
	if (raw == 0x30)
		return 0x2a;
	return adb;
}

#endif
