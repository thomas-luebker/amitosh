/*
 *  vroot.h - "All Amiga drives" (pref extfs "*"): the pure logic of the virtual root
 *
 *  The Mac volume "Amiga" then has a root that is not an Amiga directory: it lists every
 *  mounted Amiga volume as a folder, plus the entries of the Shared drawer (Amitosh Control).
 *  extfs.cpp builds paths below the root with AddPart(), so they look like "*" + "/Work/a/b".
 *  This header names the volumes for the Mac and splits such paths; extfs_amiga.cpp does the
 *  DOS work. Kept a C subset without Amiga headers so that tests/vroot_test.c can include it.
 */

#ifndef VROOT_H
#define VROOT_H

#include <string.h>

#define VROOT_PREF		"*"		/* the value of pref "extfs" that selects this mode */
#define VROOT_NAME_MAX	31		/* HFS name length */

/* 1 when the pref value (or an extfs path) is the virtual root itself */
static int vroot_pref_is_all(const char *pref)
{
	return pref && pref[0] == '*' && pref[1] == 0;
}

static int vroot_lower(int c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7) ? c + 32 : c;
}

/* case-insensitive comparison, as HFS and AmigaDOS compare names */
static int vroot_same(const char *a, const char *b)
{
	while (*a && *b) {
		if (vroot_lower((unsigned char)*a) != vroot_lower((unsigned char)*b))
			return 0;
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

/* The name the Mac sees for an Amiga volume name: at most 31 characters, no control
   characters, no ':' (the Mac path separator), and no leading '.' (extfs hides such names). */
static void vroot_mac_name(const char *vol, char *out)
{
	int n = 0;
	while (vol[n] && n < VROOT_NAME_MAX) {
		unsigned char c = (unsigned char)vol[n];
		if (c < 32 || c == 127 || c == ':' || c == '/')
			c = '_';
		out[n] = (char)c;
		n++;
	}
	out[n] = 0;
	if (n == 0)
		strcpy(out, "Unnamed");
	else if (out[0] == '.')
		out[0] = '_';
}

/* Make name (a Mac name, <= 31 characters, buffer of 32) unique against taken(ctx, candidate):
   "Empty", "Empty 2", "Empty 3" ... with the base shortened so that the result stays <= 31.
   Returns 0 when it gave up (more than 99 equal names). */
static int vroot_unique(char *name, int (*taken)(void *ctx, const char *candidate), void *ctx)
{
	char base[VROOT_NAME_MAX + 1], cand[VROOT_NAME_MAX + 1];
	int i;
	if (!taken(ctx, name))
		return 1;
	strcpy(base, name);
	for (i = 2; i < 100; i++) {
		char suffix[8];
		int sl, bl;
		suffix[0] = ' ';
		if (i < 10) {
			suffix[1] = (char)('0' + i);
			suffix[2] = 0;
		} else {
			suffix[1] = (char)('0' + i / 10);
			suffix[2] = (char)('0' + i % 10);
			suffix[3] = 0;
		}
		sl = (int)strlen(suffix);
		bl = (int)strlen(base);
		if (bl + sl > VROOT_NAME_MAX)
			bl = VROOT_NAME_MAX - sl;
		memcpy(cand, base, bl);
		strcpy(cand + bl, suffix);
		if (!taken(ctx, cand)) {
			strcpy(name, cand);
			return 1;
		}
	}
	return 0;
}

/* Split an extfs path below the virtual root: "*" -> 0 (the root itself);
   "*" "/" first ["/" rest] -> 1 with first (<= firstsize-1 characters) and *rest ("" when none);
   anything else -> -1 (not a virtual path). */
static int vroot_split(const char *path, char *first, int firstsize, const char **rest)
{
	const char *p;
	int n;
	if (!path || path[0] != '*')
		return -1;
	if (path[1] == 0)
		return 0;
	if (path[1] != '/')
		return -1;
	p = path + 2;
	n = 0;
	while (p[n] && p[n] != '/')
		n++;
	if (n == 0)
		return 0;			/* "*" "/" : still the root */
	if (n > firstsize - 1)
		n = firstsize - 1;
	memcpy(first, p, n);
	first[n] = 0;
	while (*p && *p != '/')
		p++;
	if (*p == '/')
		p++;
	*rest = p;
	return 1;
}

#endif
