/*
 *  mountcmd.cpp - run-time mounting of disk images: the pure parts
 *
 *  Keep this file valid C (the host test includes it with cc) and valid C++.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "imagefmt.h"
#include "mountcmd.h"

static int mlower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static int mspace(int c)
{
	return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int meq_nocase(const char *a, const char *b)
{
	while (*a && *b) {
		if (mlower((unsigned char)*a) != mlower((unsigned char)*b))
			return 0;
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

static int mext(const char *name, const char *ext)
{
	size_t n, e;
	if (!name)
		return 0;
	n = strlen(name);
	e = strlen(ext);
	if (n < e)
		return 0;
	for (name += n - e; *ext; name++, ext++)
		if (mlower((unsigned char)*name) != *ext)
			return 0;
	return 1;
}

static void mcopy(char *dst, int size, const char *src)
{
	int n = (int)strlen(src);
	if (size <= 0)
		return;
	if (n > size - 1)
		n = size - 1;
	memcpy(dst, src, n);
	dst[n] = 0;
}

const char *mnt_err_name(int code)
{
	switch (code) {
		case MNT_OK: return "ok";
		case MNT_E_PATH: return "notfound";
		case MNT_E_KIND: return "kind";
		case MNT_E_BUSY: return "busy";
		case MNT_E_ALREADY: return "already";
		case MNT_E_FULL: return "full";
		case MNT_E_NOMEM: return "nomem";
		case MNT_E_MAC: return "macerror";
		case MNT_E_ARG: return "arg";
		case MNT_E_HANDLE: return "nohandle";
		case MNT_E_DRIVER: return "driver";
	}
	return "unknown";
}

const char *mnt_kind_name(int kind)
{
	switch (kind) {
		case MNT_FLOPPY: return "floppy";
		case MNT_CD: return "cd";
		case MNT_HD: return "hd";
	}
	return "auto";
}

int mnt_kind_from_name(const char *s)
{
	if (meq_nocase(s, "auto")) return MNT_AUTO;
	if (meq_nocase(s, "floppy") || meq_nocase(s, "fd")) return MNT_FLOPPY;
	if (meq_nocase(s, "cd") || meq_nocase(s, "cdrom")) return MNT_CD;
	if (meq_nocase(s, "hd") || meq_nocase(s, "hdd") || meq_nocase(s, "disk")) return MNT_HD;
	return -1;
}

/* ---- verbs ---- */

/* Words of `s` (not inside quotes). Returns the start of the last word and its length;
   *end is moved before the whitespace that precedes it. */
static const char *last_word(const char *s, const char **end, int *len)
{
	const char *e = *end, *b;
	while (e > s && mspace((unsigned char)e[-1]))
		e--;
	b = e;
	while (b > s && !mspace((unsigned char)b[-1]))
		b--;
	*len = (int)(e - b);
	*end = b;
	return b;
}

static void set_bad(mnt_cmd *c, const char *why)
{
	c->verb = MV_BAD;
	mcopy(c->err, sizeof(c->err), why);
}

/* Take a path out of rest: "quoted" or the remainder with trailing option words removed.
   `opts` is called for each trailing word; returns 1 when the word was an option. */
static int is_mount_opt(const char *w, int n, mnt_cmd *c)
{
	char t[16];
	int k;
	if (n <= 0 || n >= (int)sizeof(t))
		return 0;
	memcpy(t, w, n);
	t[n] = 0;
	if (meq_nocase(t, "ro")) { c->flags &= ~MNT_F_WRITE; c->flags |= MNT_F_RO; return 1; }
	if (meq_nocase(t, "rw")) { c->flags &= ~MNT_F_RO; c->flags |= MNT_F_WRITE; return 1; }
	k = mnt_kind_from_name(t);
	if (k >= 0) { c->kind = k; return 1; }
	return 0;
}

static int is_eject_opt(const char *w, int n, mnt_cmd *c)
{
	char t[16];
	if (n <= 0 || n >= (int)sizeof(t))
		return 0;
	memcpy(t, w, n);
	t[n] = 0;
	if (meq_nocase(t, "force")) { c->flags |= MNT_F_FORCE; return 1; }
	return 0;
}

int mnt_parse_cmd(const char *line, mnt_cmd *c)
{
	const char *p = line, *w, *end;
	char verb[16];
	int n, quoted = 0;

	memset(c, 0, sizeof(*c));
	c->flags = MNT_F_RO;
	while (mspace((unsigned char)*p))
		p++;
	n = 0;
	while (p[n] && !mspace((unsigned char)p[n]))
		n++;
	if (n == 0 || n >= (int)sizeof(verb)) {
		c->verb = MV_NONE;
		return MV_NONE;
	}
	memcpy(verb, p, n);
	verb[n] = 0;
	p += n;
	while (mspace((unsigned char)*p))
		p++;

	if (meq_nocase(verb, "MEDIA")) {
		c->verb = MV_MEDIA;
		return MV_MEDIA;
	}
	if (!meq_nocase(verb, "MOUNT") && !meq_nocase(verb, "EJECT")) {
		c->verb = MV_NONE;
		return MV_NONE;
	}
	c->verb = meq_nocase(verb, "MOUNT") ? MV_MOUNT : MV_EJECT;

	if (*p == 0) {
		set_bad(c, "missing path");
		return c->verb;
	}

	/* the whole rest of the line, minus trailing blanks */
	end = p + strlen(p);
	while (end > p && mspace((unsigned char)end[-1]))
		end--;

	if (*p == '"') {
		/* "quoted path" then options */
		const char *q = p + 1;
		const char *close = q;
		while (close < end && *close != '"')
			close++;
		if (close >= end) {
			set_bad(c, "unterminated quote");
			return c->verb;
		}
		n = (int)(close - q);
		if (n >= (int)sizeof(c->path)) {
			set_bad(c, "path too long");
			return c->verb;
		}
		memcpy(c->path, q, n);
		c->path[n] = 0;
		quoted = 1;
		/* options after the quote */
		q = close + 1;
		while (q < end) {
			const char *ws;
			while (q < end && mspace((unsigned char)*q))
				q++;
			ws = q;
			while (q < end && !mspace((unsigned char)*q))
				q++;
			if (q > ws && !(c->verb == MV_MOUNT ? is_mount_opt(ws, (int)(q - ws), c)
							    : is_eject_opt(ws, (int)(q - ws), c))) {
				set_bad(c, "unknown option");
				return c->verb;
			}
		}
	} else {
		/* unquoted: peel option words off the right end */
		int len;
		for (;;) {
			const char *e2 = end;
			w = last_word(p, &e2, &len);
			if (w <= p)
				break;		/* keep at least one word for the path */
			if (!(c->verb == MV_MOUNT ? is_mount_opt(w, len, c) : is_eject_opt(w, len, c)))
				break;
			end = e2;
			while (end > p && mspace((unsigned char)end[-1]))
				end--;
		}
		n = (int)(end - p);
		if (n >= (int)sizeof(c->path)) {
			set_bad(c, "path too long");
			return c->verb;
		}
		memcpy(c->path, p, n);
		c->path[n] = 0;
	}
	if (c->path[0] == 0) {
		set_bad(c, "missing path");
		return c->verb;
	}
	if (c->verb == MV_EJECT && !quoted) {
		/* all digits = a handle */
		const char *d = c->path;
		int h = 0;
		while (*d >= '0' && *d <= '9' && h < 100000)
			h = h * 10 + (*d++ - '0');
		if (*d == 0 && h > 0) {
			c->handle = h;
			c->path[0] = 0;
		}
	}
	return c->verb;
}

/* ---- directory records ---- */

static void mput32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static void mput16(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

void mnt_pack_dirent(uint8_t *rec, int type, uint32_t size, const char *name)
{
	int n = (int)strlen(name);
	memset(rec, 0, MNT_DIR_REC);
	if (n > 30) {
		n = 30;
		type |= MNT_T_TRUNC;
	}
	rec[0] = (uint8_t)type;
	mput32(rec + 1, size);
	memcpy(rec + 5, name, n);
}

static int type_rank(int t)
{
	int base = t & 3;
	if (base == MNT_T_VOL)
		return 0;
	if (base == MNT_T_DIR)
		return 1;
	return (t & MNT_T_IMAGE) ? 2 : 3;	/* likely disk images before the other files */
}

int mnt_ent_cmp(const void *pa, const void *pb)
{
	const mnt_ent *a = (const mnt_ent *)pa, *b = (const mnt_ent *)pb;
	const char *x = a->name, *y = b->name;
	int d = type_rank(a->type) - type_rank(b->type);
	if (d)
		return d;
	while (*x && *y) {
		int cx = mlower((unsigned char)*x), cy = mlower((unsigned char)*y);
		if (cx != cy)
			return cx - cy;
		x++;
		y++;
	}
	return mlower((unsigned char)*x) - mlower((unsigned char)*y);
}

void mnt_sort(mnt_ent *e, int n)
{
	qsort(e, n, sizeof(mnt_ent), mnt_ent_cmp);
}

/* ---- media records ---- */

void mnt_pack_media(uint8_t *rec, int handle, int kind, int ro, int state, int drive, int vref,
		    const char *path, const char *volume)
{
	int n = (int)strlen(path);
	memset(rec, 0, MNT_MEDIA_REC);
	rec[0] = (uint8_t)handle;
	rec[1] = (uint8_t)kind;
	rec[2] = (uint8_t)(ro ? 1 : 0);
	rec[3] = (uint8_t)state;
	mput16(rec + 4, (uint32_t)drive);
	mput16(rec + 6, (uint32_t)vref);
	if (n > 127) {			/* keep the tail: it holds the file name */
		path += n - 127;
		n = 127;
	}
	memcpy(rec + 8, path, n);
	n = (int)strlen(volume);
	if (n > 31)
		n = 31;
	memcpy(rec + 8 + 128, volume, n);
}

/* ---- paths ---- */

int mnt_path_join(const char *dir, const char *name, char *out, int outsize)
{
	int d = (int)strlen(dir), n = (int)strlen(name), sep = 0;
	if (d > 0 && dir[d - 1] != ':' && dir[d - 1] != '/')
		sep = 1;
	if (d + sep + n + 1 > outsize) {
		if (outsize > 0)
			out[0] = 0;
		return -1;
	}
	memcpy(out, dir, d);
	if (sep)
		out[d] = '/';
	memcpy(out + d + sep, name, n);
	out[d + sep + n] = 0;
	return d + sep + n;
}

void mnt_path_parent(const char *path, char *out, int outsize)
{
	int n = (int)strlen(path), i;
	while (n > 0 && path[n - 1] == '/')
		n--;
	if (n > 0 && path[n - 1] == ':') {
		out[0] = 0;			/* a volume: back to the volume list */
		return;
	}
	for (i = n - 1; i >= 0; i--)
		if (path[i] == '/' || path[i] == ':')
			break;
	if (i < 0) {
		out[0] = 0;
		return;
	}
	if (path[i] == ':')
		i++;				/* keep the colon: "Work:a" -> "Work:" */
	if (i >= outsize)
		i = outsize - 1;
	memcpy(out, path, i);
	out[i] = 0;
}

/* ---- kind detection ---- */

static int floppy_size(uint64_t s)
{
	return s == 409600 || s == 819200 || s == 1474560 || s == 737280 || s == 419284 || s == 838484;
}

int mnt_is_image(const char *name, uint64_t size)
{
	static const char *const ext[] = {
		".iso", ".toast", ".cdr", ".cue", ".bin", ".img", ".image", ".dsk", ".disk", ".hfv", ".hfs",
		".hda", ".hdf", ".dmg", ".dc42", ".diskcopy", ".smi", NULL
	};
	int i;
	for (i = 0; ext[i]; i++)
		if (mext(name, ext[i]))
			return 1;
	return floppy_size(size);
}

int mnt_pick_kind(const char *name, uint64_t size, const uint8_t *hdr, uint32_t hdr_len)
{
	imgfmt_layout lay;
	int k;
	if (mext(name, ".cue") || mext(name, ".iso") || mext(name, ".toast") || mext(name, ".cdr") ||
	    mext(name, ".bin"))
		return MNT_CD;
	if (mext(name, ".hfv") || mext(name, ".hdf") || mext(name, ".hda") || mext(name, ".dmg"))
		return MNT_HD;
	k = imgfmt_detect(hdr, hdr_len, size, name, &lay);
	switch (k) {
		case IMG_CUE:
		case IMG_ISO:
		case IMG_BIN2352:
		case IMG_MODE2_2336:
			return MNT_CD;
		case IMG_DC42:
			return MNT_FLOPPY;
	}
	if (floppy_size(size))
		return MNT_FLOPPY;
	return MNT_HD;
}

/* ---- drag and drop ---- */

/* A Mac volume or partition map in the header: Apple partition map ("ER" + a block size), HFS "BD",
   MFS $D2D7, HFS+ "H+" / "HX" at 1024, or a DiskCopy 4.2 header */
static int mac_signature(const uint8_t *hdr, uint32_t hdr_len, uint64_t size, const char *name)
{
	imgfmt_layout lay;
	if (hdr_len >= 4 && imgfmt_er_block_size(hdr))
		return 1;
	if (hdr_len >= 1026) {
		const uint8_t a = hdr[1024], b = hdr[1025];
		if ((a == 'B' && b == 'D') || (a == 0xd2 && b == 0xd7) || (a == 'H' && (b == '+' || b == 'X')))
			return 1;
	}
	if (hdr_len >= 84 && imgfmt_detect(hdr, hdr_len, size, name, &lay) == IMG_DC42)
		return 1;
	return 0;
}

int drop_classify(const char *name, uint64_t size, const uint8_t *hdr, uint32_t hdr_len)
{
	static const char *const sure[] = {
		".iso", ".toast", ".cdr", ".cue", ".hfv", ".hfs", ".dc42", ".diskcopy", ".dmg", NULL
	};
	imgfmt_layout lay;
	int i, k;
	for (i = 0; sure[i]; i++)
		if (mext(name, sure[i]))
			return DROP_MOUNT;
	if (mext(name, ".bin")) {
		k = imgfmt_detect(hdr, hdr_len, size, name, &lay);
		return (k == IMG_BIN2352 || k == IMG_MODE2_2336 || (k == IMG_ISO && lay.apm_block == 2048) ||
			mac_signature(hdr, hdr_len, size, name)) ? DROP_MOUNT : DROP_COPY;
	}
	return mac_signature(hdr, hdr_len, size, name) ? DROP_MOUNT : DROP_COPY;
}

int drop_tree_verdict(uint32_t files, uint64_t bytes, int depth)
{
	if (files > DROP_MAX_FILES)
		return DROP_TOO_MANY;
	if (bytes > DROP_MAX_BYTES)
		return DROP_TOO_BIG;
	if (depth > DROP_MAX_DEPTH)
		return DROP_TOO_DEEP;
	return DROP_OK;
}

const char *drop_verdict_text(int verdict)
{
	switch (verdict) {
		case DROP_TOO_MANY: return "more than 2000 files and drawers";
		case DROP_TOO_BIG: return "more than 64 MB";
		case DROP_TOO_DEEP: return "drawers nested more than 16 deep";
	}
	return "";
}

void drop_name(const char *src, int n, char *out, int outsize)
{
	const char *base = src, *p, *dot = NULL;
	char suffix[12] = "";
	int blen, elen, room, i, o = 0;
	for (p = src; *p; p++)
		if ((*p == '/' || *p == ':') && p[1])
			base = p + 1;
	blen = (int)strlen(base);
	while (blen > 0 && (base[blen - 1] == '/' || base[blen - 1] == ':'))
		blen--;
	for (i = blen - 1; i > 0; i--)
		if (base[i] == '.') {
			dot = base + i;
			break;
		}
	elen = dot ? blen - (int)(dot - base) : 0;
	if (elen > 9 || elen == 1) {		/* "x.longextension", "x." : no extension to keep */
		dot = NULL;
		elen = 0;
	}
	if (n > 1)
		sprintf(suffix, " %ld", (long)n);	/* %ld: the Amiga build links amiga.lib's RawDoFmt sprintf (%d = 16 bit) */
	room = DROP_NAME_MAX;
	if (room > outsize - 1)
		room = outsize - 1;
	if (room <= 0) {
		if (outsize > 0)
			out[0] = 0;
		return;
	}
	{
		int stem = (dot ? (int)(dot - base) : blen);
		int keep = room - elen - (int)strlen(suffix);
		if (keep < 1) {			/* tiny out: drop the extension first */
			elen = 0;
			dot = NULL;
			stem = blen;
			keep = room - (int)strlen(suffix);
		}
		if (keep < 1)
			keep = 1;
		if (stem > keep)
			stem = keep;
		for (i = 0; i < stem && o < room; i++)
			out[o++] = base[i];
		for (i = 0; suffix[i] && o < room; i++)
			out[o++] = suffix[i];
		for (i = 0; dot && i < elen && o < room; i++)
			out[o++] = dot[i];
	}
	out[o] = 0;
	if (out[0] == '.')
		out[0] = '_';
}

int mnt_effective_ro(int kind, int flags)
{
	if (kind == MNT_CD)
		return 1;
	if ((flags & MNT_F_WRITE) && !(flags & MNT_F_RO))
		return 0;
	return 1;
}

/* ---- RESULT lines ---- */

static void drive_text(char *buf, int drive)
{
	if (drive > 0)
		sprintf(buf, "drive %ld", (long)drive);
	else
		strcpy(buf, "pending");
}

void mnt_fmt_mount_ok(char *out, int size, int handle, int kind, int ro, int drive, const char *path)
{
	char d[24], t[560];
	drive_text(d, drive);
	sprintf(t, "RESULT MOUNT ok handle=%ld kind=%s ro=%ld mac=%s path=%.300s", (long)handle, mnt_kind_name(kind),
		(long)(ro ? 1 : 0), d, path);
	mcopy(out, size, t);
}

void mnt_fmt_error(char *out, int size, const char *verb, int code, const char *detail, const char *path)
{
	char t[700];
	sprintf(t, "RESULT %s error %s", verb, mnt_err_name(code));
	if (detail && *detail)
		sprintf(t + strlen(t), " (%.120s)", detail);
	if (path && *path)
		sprintf(t + strlen(t), " path=%.300s", path);
	mcopy(out, size, t);
}

void mnt_fmt_eject_ok(char *out, int size, int handle, int forced)
{
	char t[64];
	sprintf(t, "RESULT EJECT ok handle=%ld%s", (long)handle, forced ? " forced=1" : "");
	mcopy(out, size, t);
}

void mnt_fmt_media_head(char *out, int size, int count)
{
	char t[48];
	sprintf(t, "RESULT MEDIA count=%ld", (long)count);
	mcopy(out, size, t);
}

void mnt_fmt_media_row(char *out, int size, int handle, int kind, int ro, int state, int drive,
		       int vref, const char *volume, const char *path)
{
	char d[24], t[700];
	const char *st = state == MNT_S_MOUNTED ? "mounted" : state == MNT_S_UNCONFIRMED ? "unconfirmed" : "pending";
	drive_text(d, drive);
	sprintf(t, "RESULT MEDIA handle=%ld kind=%s ro=%ld state=%s mac=%s", (long)handle, mnt_kind_name(kind),
		(long)(ro ? 1 : 0), st, d);
	if (state == MNT_S_MOUNTED)
		sprintf(t + strlen(t), " vref=%ld vol=\"%.31s\"", (long)vref, volume);
	sprintf(t + strlen(t), " path=%.300s", path);
	mcopy(out, size, t);
}

void mnt_fmt_mounted(char *out, int size, int handle, const char *volume, int vref, int drive)
{
	char t[128];
	sprintf(t, "RESULT MOUNTED handle=%ld vol=\"%.31s\" vref=%ld drive=%ld", (long)handle, volume, (long)vref, (long)drive);
	mcopy(out, size, t);
}

/* ---- log tail (function 12) and file paths (function 13) ---- */

void lt_init(lt_ring *r)
{
	memset(r, 0, sizeof(*r));
}

void lt_push(lt_ring *r, const char *text)
{
	char *d = r->line[r->total % LT_KEEP];
	int n = 0;
	while (n < LT_REC - 1 && text[n] && text[n] != '\n' && text[n] != '\r') {
		unsigned char c = (unsigned char)text[n];
		d[n] = (c < 32) ? ' ' : (char)c;
		n++;
	}
	memset(d + n, 0, LT_REC - n);
	r->total++;
}

int lt_fetch(const lt_ring *r, int max, uint8_t *out, int outsize, uint32_t *total)
{
	int n = max, i;
	if (total)
		*total = r->total;
	if (n > LT_MAXREQ)
		n = LT_MAXREQ;
	if (n > outsize / LT_REC)
		n = outsize / LT_REC;
	if (n < 0)
		n = 0;
	if ((uint32_t)n > r->total)
		n = (int)r->total;
	for (i = 0; i < n; i++) {
		uint32_t seq = r->total - (uint32_t)n + (uint32_t)i;
		memcpy(out + i * LT_REC, r->line[seq % LT_KEEP], LT_REC);
	}
	return n;
}

int lt_text_tail(const char *s, char *out, int size)
{
	int len = (int)strlen(s), skip = 0, n;
	if (size <= 0)
		return len;
	if (len > size - 1)
		skip = len - (size - 1);
	n = len - skip;
	memcpy(out, s + skip, (size_t)n);
	out[n] = 0;
	return len;
}
