/*
 *  extfsname.h - file names in the shared volume "Amiga": Mac Roman <-> ISO-8859-1
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  The Mac sees an Amiga name in Mac Roman, the Amiga stores a Mac name in
 *  ISO-8859-1. Both directions must give back the name they started from, or
 *  a file the Finder just created would show up under another name (or not
 *  be found again). So, unlike the clipboard (cliptext.h), a character is
 *  converted only when it has an exact twin on the other side; every other
 *  character is written as %XX (two upper-case hex digits of its own byte):
 *
 *    Mac -> Amiga  '/' (an Amiga path separator) and the Mac Roman characters
 *                  ISO-8859-1 does not have (TM, the dagger, the Apple, ...);
 *    Amiga -> Mac  $80..$9F and the ISO-8859-1 characters Mac Roman 8.1 does
 *                  not have (1/2, superscripts, Eth, Thorn, ...).
 *
 *  The other side reads %XX back into that byte. A '%' that would otherwise be
 *  read as such an escape is itself written as %25 (only then, so "100%" and
 *  "50%25off" keep their spelling). With that every name converts back to
 *  itself, both ways (tests/extfsname_test.c checks all one- and two-character
 *  names and the tricky '%' runs). Control characters ("Icon\r") pass through.
 *
 *  HFS names have at most 31 characters: Amiga -> Mac stops before the first
 *  character that would not fit, never inside an escape. Such a long name does
 *  not convert back (it did not before either); extfs.cpp keeps both names of
 *  every item it has listed, so the Mac still finds it.
 *
 *  No OS calls; valid C and C++, all functions static.
 */
#ifndef EXTFSNAME_H
#define EXTFSNAME_H

/* only the tables of cliptext.h are used here */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "cliptext.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define EXTFSNAME_MACMAX 31		/* HFS name length */

/* The ISO-8859-1 twin of Mac Roman byte m, or 0 when it has none (a single character both ways) */
static unsigned char fsname_lat_of_mac(unsigned char m)
{
	const char *s, *b;
	unsigned char l;
	if (m < 0x80)
		return m;
	s = clip_mac2lat[m - 0x80];
	l = (unsigned char)s[0];
	if (s[1] || l < 0xa0)
		return 0;
	b = clip_lat2mac[l - 0xa0];
	return (!b[1] && (unsigned char)b[0] == m) ? l : 0;
}

/* The Mac Roman twin of ISO-8859-1 byte l, or 0 when it has none */
static unsigned char fsname_mac_of_lat(unsigned char l)
{
	const char *s;
	unsigned char m;
	if (l < 0x80)
		return l;
	if (l < 0xa0)
		return 0;
	s = clip_lat2mac[l - 0xa0];
	m = (unsigned char)s[0];
	if (s[1] || m < 0x80)
		return 0;
	return fsname_lat_of_mac(m) == l ? m : 0;
}

/* Bytes written as %XX on the Amiga side: Mac bytes the Amiga cannot hold */
static int fsname_esc_on_amiga(int v)
{
	return v == '/' || (v >= 0x80 && !fsname_lat_of_mac((unsigned char)v));
}

/* Bytes written as %XX on the Mac side: Amiga bytes Mac Roman does not have */
static int fsname_esc_on_mac(int v)
{
	return v >= 0x80 && !fsname_mac_of_lat((unsigned char)v);
}

static int fsname_hex(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* Value of the two hex digits at p, or -1 */
static int fsname_hexpair(const unsigned char *p)
{
	int h, l;
	if ((h = fsname_hex(p[0])) < 0 || (l = fsname_hex(p[1])) < 0)
		return -1;
	return h * 16 + l;
}

/* Would a '%' in front of t start an escape on the side whose escapes esc() names?
   "%XX" with esc(XX), or "%25" followed by such a run ("%2525...XX"). */
static int fsname_escape_follows(const unsigned char *t, int (*esc)(int))
{
	for (;;) {
		int v = fsname_hexpair(t);
		if (v < 0)
			return 0;
		if (esc(v))
			return 1;
		if (v != 0x25)
			return 0;
		t += 2;
	}
}

/* in (NUL-terminated, one side) -> out (the other side). to_mac: in is an Amiga name.
   Writes at most outmax - 1 bytes and a NUL, whole characters only; returns the length. */
static int fsname_convert(const char *in_, char *out, int outmax, int to_mac)
{
	const unsigned char *in = (const unsigned char *)in_;
	int (*esc_in)(int) = to_mac ? fsname_esc_on_amiga : fsname_esc_on_mac;	/* escapes found in in */
	int (*esc_out)(int) = to_mac ? fsname_esc_on_mac : fsname_esc_on_amiga;	/* escapes to write */
	static const char hexd[] = "0123456789ABCDEF";
	int o = 0;
	while (*in) {
		unsigned char tok[3];
		int n = 1, v;
		if (*in == '%') {
			v = fsname_hexpair(in + 1);
			if (v >= 0 && esc_in(v)) {		/* an escape: the other side's own byte */
				tok[0] = (unsigned char)v;
				in += 3;
			} else {
				if (v == 0x25 && fsname_escape_follows(in + 3, esc_in))
					in += 3;		/* an escaped '%' */
				else
					in++;
				if (fsname_escape_follows(in, esc_out)) {
					tok[0] = '%';
					tok[1] = '2';
					tok[2] = '5';
					n = 3;
				} else
					tok[0] = '%';
			}
		} else if (esc_out(*in)) {			/* no twin on the other side */
			tok[0] = '%';
			tok[1] = (unsigned char)hexd[*in >> 4];
			tok[2] = (unsigned char)hexd[*in & 15];
			n = 3;
			in++;
		} else {
			tok[0] = to_mac ? fsname_mac_of_lat(*in) : fsname_lat_of_mac(*in);
			in++;
		}
		if (o + n > outmax - 1)
			break;
		for (v = 0; v < n; v++)
			out[o++] = (char)tok[v];
	}
	if (outmax > 0)
		out[o] = 0;
	return o;
}

/* Amiga (ISO-8859-1) name -> Mac name, at most 31 characters; out holds 32 bytes */
static int fsname_amiga_to_mac(const char *in, char out[EXTFSNAME_MACMAX + 1])
{
	return fsname_convert(in, out, EXTFSNAME_MACMAX + 1, 1);
}

/* Mac name (at most 31 characters) -> Amiga name; out holds outmax bytes (3 * 31 + 1 is always enough) */
static int fsname_mac_to_amiga(const char *in, char *out, int outmax)
{
	return fsname_convert(in, out, outmax, 0);
}

#endif
