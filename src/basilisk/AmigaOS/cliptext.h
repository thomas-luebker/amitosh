/*
 *  cliptext.h - clipboard text between the Mac and the Amiga: the pure parts
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Character set (Mac Roman <-> ISO-8859-1), line ends (CR <-> LF) and the IFF
 *  FTXT form the Amiga clipboard holds. No OS calls; valid C and C++, all
 *  functions static. tests/clip_test.c runs it on the Mac. Used by
 *  clip_amiga.cpp.
 *
 *  Mac Roman is the table of Mac OS 8.1 and earlier: $DB is the currency sign,
 *  not the euro (that came with 8.5). Characters one side does not have become
 *  a close ASCII spelling ("TM", "...", "1/2"), so a conversion can grow:
 *  at most CLIP_GROWTH output bytes per input byte.
 */
#ifndef CLIPTEXT_H
#define CLIPTEXT_H

#define CLIP_GROWTH 3			/* longest replacement ("...", "1/4") */
#define CLIP_NOCHARSET 1		/* flag: line ends only, characters unchanged (pref noclipconversion) */

/* Mac Roman $80..$FF in ISO-8859-1 (generated with Python's mac_roman codec, $DB = currency sign) */
static const char *const clip_mac2lat[128] = {
	"\304", "\305", "\307", "\311", "\321", "\326", "\334", "\341",	/* 80 */
	"\340", "\342", "\344", "\343", "\345", "\347", "\351", "\350",	/* 88 */
	"\352", "\353", "\355", "\354", "\356", "\357", "\361", "\363",	/* 90 */
	"\362", "\364", "\366", "\365", "\372", "\371", "\373", "\374",	/* 98 */
	"+", "\260", "\242", "\243", "\247", "\267", "\266", "\337",	/* A0 */
	"\256", "\251", "TM", "\264", "\250", "!=", "\306", "\330",	/* A8 */
	"oo", "\261", "<=", ">=", "\245", "\265", "d", "S",	/* B0 */
	"P", "pi", "S", "\252", "\272", "O", "\346", "\370",	/* B8 */
	"\277", "\241", "\254", "V", "f", "~", "D", "\253",	/* C0 */
	"\273", "...", "\240", "\300", "\303", "\325", "OE", "oe",	/* C8 */
	"-", "-", "\"", "\"", "'", "'", "\367", "?",	/* D0 */
	"\377", "Y", "/", "\244", "<", ">", "fi", "fl",	/* D8 */
	"+", "\267", ",", "\"", "%", "\302", "\312", "\301",	/* E0 */
	"\313", "\310", "\315", "\316", "\317", "\314", "\323", "\324",	/* E8 */
	"?", "\322", "\332", "\333", "\331", "i", "^", "~",	/* F0 */
	"\257", "?", ".", "\260", "\270", "\"", ",", "?",	/* F8 */
};

/* ISO-8859-1 $A0..$FF in Mac Roman ($80..$9F are C1 controls) */
static const char *const clip_lat2mac[96] = {
	"\312", "\301", "\242", "\243", "\333", "\264", "|", "\244",	/* A0 */
	"\254", "\251", "\273", "\307", "\302", "-", "\250", "\370",	/* A8 */
	"\241", "\261", "2", "3", "\253", "\265", "\246", "\341",	/* B0 */
	"\374", "1", "\274", "\310", "1/4", "1/2", "3/4", "\300",	/* B8 */
	"\313", "\347", "\345", "\314", "\200", "\201", "\256", "\202",	/* C0 */
	"\351", "\203", "\346", "\350", "\355", "\352", "\353", "\354",	/* C8 */
	"D", "\204", "\361", "\356", "\357", "\315", "\205", "x",	/* D0 */
	"\257", "\364", "\362", "\363", "\206", "Y", "Th", "\247",	/* D8 */
	"\210", "\207", "\211", "\213", "\212", "\214", "\276", "\215",	/* E0 */
	"\217", "\216", "\220", "\221", "\223", "\222", "\224", "\225",	/* E8 */
	"d", "\226", "\230", "\227", "\231", "\233", "\232", "\326",	/* F0 */
	"\277", "\235", "\234", "\236", "\237", "y", "th", "\330",	/* F8 */
};

static unsigned long clip_put(unsigned char *out, unsigned long o, unsigned long outmax, const char *s)
{
	while (*s && o < outmax)
		out[o++] = (unsigned char)*s++;
	return o;
}

/* Mac TEXT -> Amiga text: ISO-8859-1, LF line ends. CR and CR LF become LF; NUL and the other
   control characters except TAB and FF are left out. Returns the bytes written (at most outmax;
   outmax = CLIP_GROWTH * len is always enough). */
static unsigned long clip_mac_to_amiga(const unsigned char *in, unsigned long len, unsigned char *out,
				       unsigned long outmax, int flags)
{
	unsigned long i, o = 0;
	for (i = 0; i < len && o < outmax; i++) {
		unsigned char c = in[i];
		if (c == 13) {
			out[o++] = 10;
			if (i + 1 < len && in[i + 1] == 10)
				i++;
		} else if (c < 32 || c == 127) {
			if (c == 9 || c == 10 || c == 12)
				out[o++] = c;
		} else if (c < 128 || (flags & CLIP_NOCHARSET))
			out[o++] = c;
		else
			o = clip_put(out, o, outmax, clip_mac2lat[c - 128]);
	}
	return o;
}

/* Amiga text (FTXT CHRS) -> Mac TEXT: Mac Roman, CR line ends. LF and CR LF become CR. ANSI
   control sequences (ESC [ ... final, CSI ... final; FTXT may carry them for styles) and other
   control characters except TAB and FF are left out, as are the C1 controls $80..$9F.
   Returns the bytes written (outmax = CLIP_GROWTH * len is always enough). */
static unsigned long clip_amiga_to_mac(const unsigned char *in, unsigned long len, unsigned char *out,
				       unsigned long outmax, int flags)
{
	unsigned long i, o = 0;
	for (i = 0; i < len && o < outmax; i++) {
		unsigned char c = in[i];
		if (c == 0x1b || c == 0x9b) {		/* ESC [ params final / CSI params final / ESC x */
			if (c == 0x1b) {
				if (i + 1 >= len)
					break;
				if (in[i + 1] != '[') {
					i++;		/* a two-character escape */
					continue;
				}
				i++;
			}
			while (i + 1 < len && !(in[i + 1] >= 0x40 && in[i + 1] <= 0x7e))
				i++;
			i++;				/* the final character */
			continue;
		}
		if (c == 10) {
			out[o++] = 13;
		} else if (c == 13) {
			out[o++] = 13;
			if (i + 1 < len && in[i + 1] == 10)
				i++;
		} else if (c < 32 || c == 127) {
			if (c == 9 || c == 12)
				out[o++] = c;
		} else if (c < 128)
			out[o++] = c;
		else if (flags & CLIP_NOCHARSET)
			out[o++] = c;
		else if (c >= 0xa0)
			o = clip_put(out, o, outmax, clip_lat2mac[c - 0xa0]);
		/* $80..$9F: C1 controls, left out */
	}
	return o;
}

/* ---- IFF FTXT ---- */

static unsigned long clip_get32(const unsigned char *p)
{
	return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3];
}

static void clip_put32(unsigned char *p, unsigned long v)
{
	p[0] = (unsigned char)(v >> 24);
	p[1] = (unsigned char)(v >> 16);
	p[2] = (unsigned char)(v >> 8);
	p[3] = (unsigned char)v;
}

/* Bytes of a FORM FTXT with one CHRS chunk of len bytes */
static unsigned long ftxt_size(unsigned long len)
{
	return 12 + 8 + len + (len & 1);
}

/* Build "FORM <size> FTXT CHRS <len> text [pad]" into out (ftxt_size(len) bytes). Returns its size. */
static unsigned long ftxt_build(const unsigned char *text, unsigned long len, unsigned char *out)
{
	unsigned long n = ftxt_size(len), i;
	clip_put32(out, 0x464f524dUL);		/* FORM */
	clip_put32(out + 4, n - 8);
	clip_put32(out + 8, 0x46545854UL);	/* FTXT */
	clip_put32(out + 12, 0x43485253UL);	/* CHRS */
	clip_put32(out + 16, len);
	for (i = 0; i < len; i++)
		out[20 + i] = text[i];
	if (len & 1)
		out[20 + len] = 0;
	return n;
}

/* The first 12 bytes of a clip: the whole size of a FORM FTXT (header included), 0 = not FTXT */
static unsigned long ftxt_form_size(const unsigned char *hdr, unsigned long hdrlen)
{
	unsigned long n;
	if (hdrlen < 12 || clip_get32(hdr) != 0x464f524dUL || clip_get32(hdr + 8) != 0x46545854UL)
		return 0;
	n = clip_get32(hdr + 4);
	if (n < 4 || n > 0x7ffffff0UL)
		return 0;
	return n + 8;
}

/* The text of a FORM FTXT: every CHRS chunk, in order, into out (at most outmax bytes; *cut = 1
   when there was more). Other chunks (FONS, ...) are skipped; a chunk that runs past the end is
   taken as far as it goes. Returns the bytes written, or -1 when this is not a FORM FTXT. */
static long ftxt_extract(const unsigned char *form, unsigned long formlen, unsigned char *out,
			 unsigned long outmax, int *cut)
{
	unsigned long end, p, o = 0;
	*cut = 0;
	end = ftxt_form_size(form, formlen);
	if (end == 0)
		return -1;
	if (end > formlen)
		end = formlen;
	p = 12;
	while (p + 8 <= end) {
		unsigned long id = clip_get32(form + p), n = clip_get32(form + p + 4), avail, i;
		p += 8;
		avail = end - p;
		if (n > avail)
			n = avail;
		if (id == 0x43485253UL) {		/* CHRS */
			for (i = 0; i < n; i++) {
				if (o >= outmax) {
					*cut = 1;
					break;
				}
				out[o++] = form[p + i];
			}
		}
		p += n + (n & 1);
	}
	return (long)o;
}

#endif
