/*
 *  imagefmt.cpp - disk and CD image formats, pure logic (no OS calls)
 *
 *  Keep this file valid C (the host test includes it with cc) and valid C++.
 */

#include <string.h>
#include "imagefmt.h"

#define CD_SECTOR	2048
#define BE16(p)	(((uint32_t)(p)[0] << 8) | (p)[1])
#define BE32(p)	(((uint32_t)(p)[0] << 24) | ((uint32_t)(p)[1] << 16) | ((uint32_t)(p)[2] << 8) | (p)[3])
#define BE64(p)	(((uint64_t)BE32(p) << 32) | BE32((p) + 4))

static int lower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static int has_ext(const char *name, const char *ext)
{
	size_t n, e;
	if (!name)
		return 0;
	n = strlen(name);
	e = strlen(ext);
	if (n < e)
		return 0;
	for (name += n - e; *ext; name++, ext++)
		if (lower((unsigned char)*name) != *ext)
			return 0;
	return 1;
}

static int pow2_block(uint32_t b)
{
	return b == 512 || b == 1024 || b == 2048 || b == 4096;
}

uint32_t imgfmt_er_block_size(const uint8_t *blk0)
{
	uint32_t b;
	if (blk0[0] != 'E' || blk0[1] != 'R')
		return 0;
	b = BE16(blk0 + 2);
	return pow2_block(b) ? b : 0;
}

/* Block size of an Apple partition map at the start of the buffer, 0 = none */
static uint32_t apm_block(const uint8_t *hdr, uint32_t len)
{
	uint32_t b = imgfmt_er_block_size(hdr);
	if (len < 512)
		return 0;
	if (b) {
		if (len >= b + 2 && hdr[b] == 'P' && hdr[b + 1] == 'M')
			return b;
		return 0;
	}
	if (hdr[512] == 'P' && hdr[513] == 'M' && len >= 514)
		return 512;
	if (len >= 2050 && hdr[2048] == 'P' && hdr[2049] == 'M')
		return 2048;
	return 0;
}

static int is_dc42(const uint8_t *h, uint32_t len, uint64_t size)
{
	uint32_t data, tag;
	if (len < 84 || size < 84 + 512)
		return 0;
	if (h[0] > 63 || BE16(h + 82) != 0x0100)
		return 0;
	data = BE32(h + 64);
	tag = BE32(h + 68);
	if (data == 0 || (data & 0x1ff))
		return 0;
	/* the file may carry trailing data, but never be shorter */
	return 84 + (uint64_t)data + tag <= size;
}

int imgfmt_detect(const uint8_t *hdr, uint32_t hdr_len, uint64_t size,
		  const char *name, imgfmt_layout *o)
{
	static const uint8_t sync[12] = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};

	memset(o, 0, sizeof(*o));
	o->kind = IMG_RAW;
	o->sector_size = o->data_size = 512;

	if (has_ext(name, ".cue")) {
		o->kind = IMG_CUE;
		return IMG_CUE;
	}

	if (is_dc42(hdr, hdr_len, size)) {
		o->kind = IMG_DC42;
		o->start = 84;
		o->length = BE32(hdr + 64);
		o->read_only = 1;	/* we do not maintain the DC42 checksums */
		return IMG_DC42;
	}

	if (hdr_len >= 16 && memcmp(hdr, sync, 12) == 0 && size >= 2352 && (size % 2352) == 0
	    && (hdr[15] == 1 || hdr[15] == 2)) {
		o->kind = IMG_BIN2352;
		o->sector_size = 2352;
		o->data_size = CD_SECTOR;
		o->data_off = (hdr[15] == 1) ? 16 : 24;	/* Mode 2 Form 1: 8 byte subheader */
		o->length = (size / 2352) * CD_SECTOR;
		o->is_cd = 1;
		o->read_only = 1;
		o->apm_block = 0;
		return IMG_BIN2352;
	}

	if (size >= 2048 && (size % 2048) == 0) {
		/* Flat copy of 2048 byte blocks: identical for .iso, Toast, .cdr and
		   for hard disk images whose size happens to divide by 2048. */
		o->apm_block = apm_block(hdr, hdr_len);
		o->sector_size = o->data_size = CD_SECTOR;
		o->length = size;
		o->is_cd = has_ext(name, ".iso") || has_ext(name, ".cdr") ||
			   has_ext(name, ".toast") || o->apm_block == 2048;
		o->kind = o->is_cd ? IMG_ISO : IMG_RAW;
		o->sector_size = o->is_cd ? CD_SECTOR : 512;
		o->data_size = o->sector_size;
		return o->kind;
	}

	if (size >= 2336 && (size % 2336) == 0 && (size % 512) != 0 && (size % 2352) != 0) {
		o->kind = IMG_MODE2_2336;
		o->sector_size = 2336;
		o->data_size = CD_SECTOR;
		o->data_off = 8;
		o->length = (size / 2336) * CD_SECTOR;
		o->is_cd = 1;
		o->read_only = 1;
		return IMG_MODE2_2336;
	}

	/* Plain disk image. Old rules: DiskCopy 400K/800K without a valid magic
	   still has 84 bytes of header, anything else may have a 0..511 byte header. */
	if (size == 419284 || size == 838484) {
		o->start = 84;
		o->length = (size == 419284) ? 409600 : 819200;	/* the rest is tag data */
	} else {
		o->start = size & 0x1ff;
		o->length = size - o->start;
	}
	o->apm_block = apm_block(hdr, hdr_len);
	return IMG_RAW;
}

uint64_t imgfmt_contig(const imgfmt_layout *l, uint64_t logical, uint64_t *phys)
{
	if (logical >= l->length)
		return 0;
	if (l->sector_size == l->data_size && l->data_off == 0) {
		*phys = l->start + logical;
		return l->length - logical;
	} else {
		uint64_t sec = logical / l->data_size;
		uint32_t in = (uint32_t)(logical % l->data_size);
		*phys = l->start + sec * l->sector_size + l->data_off + in;
		return l->data_size - in;
	}
}

/* ---------------------------------------------------------------- cue */

static int is_space(int c)
{
	return c == ' ' || c == '\t' || c == '\r';
}

/* Next token of a line, quotes respected. Returns pointer past it, 0 when none. */
static const char *token(const char *p, const char *end, char *out, int outlen)
{
	int n = 0;
	while (p < end && is_space((unsigned char)*p))
		p++;
	if (p >= end)
		return 0;
	if (*p == '"') {
		p++;
		while (p < end && *p != '"') {
			if (n < outlen - 1)
				out[n++] = *p;
			p++;
		}
		if (p < end)
			p++;
	} else {
		while (p < end && !is_space((unsigned char)*p)) {
			if (n < outlen - 1)
				out[n++] = *p;
			p++;
		}
	}
	out[n] = 0;
	return p;
}

static int ieq(const char *a, const char *b)
{
	while (*a && *b) {
		if (lower((unsigned char)*a) != lower((unsigned char)*b))
			return 0;
		a++, b++;
	}
	return *a == *b;
}

/* mm:ss:ff -> frames, -1 on error */
static long msf_frames(const char *s)
{
	long v[3] = {0, 0, 0};
	int i = 0;
	if (!*s)
		return -1;
	for (; *s; s++) {
		if (*s == ':') {
			if (++i > 2)
				return -1;
		} else if (*s >= '0' && *s <= '9') {
			v[i] = v[i] * 10 + (*s - '0');
		} else
			return -1;
	}
	if (i != 2 || v[1] > 59 || v[2] > 74)
		return -1;
	return (v[0] * 60 + v[1]) * 75 + v[2];
}

/* MODE name -> geometry, 0 = audio or unknown */
static int cue_mode(const char *m, uint32_t *ss, uint32_t *off, uint32_t *ds)
{
	*ds = CD_SECTOR;
	if (ieq(m, "MODE1/2048") || ieq(m, "MODE2/2048")) {
		*ss = 2048; *off = 0;
	} else if (ieq(m, "MODE1/2352")) {
		*ss = 2352; *off = 16;
	} else if (ieq(m, "MODE2/2352")) {
		*ss = 2352; *off = 24;
	} else if (ieq(m, "MODE2/2336")) {
		*ss = 2336; *off = 8;
	} else
		return 0;
	return 1;
}

#define CUE_MAX_TRACKS 100

int imgfmt_cue_parse(const char *text, uint32_t len, imgfmt_cue *o)
{
	struct trk {
		int num, data, file_id;
		uint32_t ss, off, ds;
		long idx0, idx1;
	} t[CUE_MAX_TRACKS];
	char files[CUE_MAX_TRACKS][256];
	int nfiles = 0, nt = 0, i;
	const char *p = text, *end = text + len;
	char tok[256], a[256], b[256];

	memset(o, 0, sizeof(*o));
	memset(t, 0, sizeof(t));
	memset(files, 0, sizeof(files));

	while (p < end) {
		const char *eol = p, *q;
		while (eol < end && *eol != '\n')
			eol++;
		q = token(p, eol, tok, sizeof(tok));
		if (q && ieq(tok, "FILE")) {
			if (token(q, eol, a, sizeof(a)) && nfiles < CUE_MAX_TRACKS) {
				strncpy(files[nfiles], a, 255);
				nfiles++;
			}
		} else if (q && ieq(tok, "TRACK") && nfiles > 0 && nt < CUE_MAX_TRACKS) {
			q = token(q, eol, a, sizeof(a));
			if (q)
				q = token(q, eol, b, sizeof(b));
			if (q) {
				const char *d = a;
				struct trk *k = &t[nt++];
				k->idx0 = k->idx1 = -1;
				k->file_id = nfiles - 1;
				while (*d >= '0' && *d <= '9')
					k->num = k->num * 10 + (*d++ - '0');
				k->data = cue_mode(b, &k->ss, &k->off, &k->ds);
			}
		} else if (q && ieq(tok, "INDEX") && nt > 0) {
			q = token(q, eol, a, sizeof(a));
			if (q)
				q = token(q, eol, b, sizeof(b));
			if (q) {
				long fr = msf_frames(b);
				if (a[0] == '0' && a[1] == '0' && !a[2])
					t[nt - 1].idx0 = fr;
				else if (a[0] == '0' && a[1] == '1' && !a[2])
					t[nt - 1].idx1 = fr;
			}
		}
		p = (eol < end) ? eol + 1 : end;
	}

	for (i = 0; i < nt; i++) {
		if (t[i].data && t[i].idx1 >= 0) {
			int j;
			o->track = t[i].num;
			o->sector_size = t[i].ss;
			o->data_off = t[i].off;
			o->data_size = t[i].ds;
			o->start_sector = (uint32_t)t[i].idx1;
			strncpy(o->file, files[t[i].file_id], sizeof(o->file) - 1);
			/* ends where the next track in the same file begins */
			if (i + 1 < nt && t[i + 1].file_id == t[i].file_id) {
				j = i + 1;
				if (t[j].idx0 >= 0)
					o->end_sector = (uint32_t)t[j].idx0;
				else if (t[j].idx1 >= 0)
					o->end_sector = (uint32_t)t[j].idx1;
				if (o->end_sector <= o->start_sector)
					o->end_sector = 0;
			}
			return 1;
		}
	}
	return 0;
}

void imgfmt_cue_layout(const imgfmt_cue *c, uint64_t file_size, imgfmt_layout *o)
{
	uint64_t s = (uint64_t)c->start_sector * c->sector_size, e = file_size;
	memset(o, 0, sizeof(*o));
	o->kind = IMG_CUE;
	o->sector_size = c->sector_size;
	o->data_off = c->data_off;
	o->data_size = c->data_size;
	o->is_cd = 1;
	if (c->end_sector && (uint64_t)c->end_sector * c->sector_size < e)
		e = (uint64_t)c->end_sector * c->sector_size;
	if (s > e)
		s = e;
	o->start = s;
	o->length = ((e - s) / c->sector_size) * c->data_size;
	o->read_only = (c->sector_size != c->data_size);
}

/* ------------------------------------------------- Apple partition maps */

int imgfmt_pm_is_hfs(const uint8_t *e, uint32_t block, uint64_t *start, uint64_t *len)
{
	if (e[0] != 'P' || e[1] != 'M')
		return 0;
	if (strncmp((const char *)e + 48, "Apple_HFS", 10) != 0)	/* includes the NUL: not Apple_HFSX */
		return 0;
	*start = (uint64_t)BE32(e + 8) * block;
	*len = (uint64_t)BE32(e + 12) * block;
	return 1;
}

int imgfmt_find_hfs(imgfmt_read_fn rd, void *ctx, uint64_t *start, uint64_t *len)
{
	return imgfmt_find_hfs_n(rd, ctx, 0, start, len);
}

int imgfmt_count_hfs(imgfmt_read_fn rd, void *ctx)
{
	uint64_t s, l;
	int n = 0;
	while (n < IMGFMT_MAX_HFS && imgfmt_find_hfs_n(rd, ctx, n, &s, &l))
		n++;
	return n;
}

int imgfmt_find_hfs_n(imgfmt_read_fn rd, void *ctx, int index, uint64_t *start, uint64_t *len)
{
	uint8_t blk[512];
	uint32_t bs = 0;
	int i;

	if (rd(ctx, blk, 0, 512) != 512)
		return 0;
	bs = imgfmt_er_block_size(blk);

	for (i = 0; i < 64; i++) {
		if (rd(ctx, blk, (uint64_t)i * 512, 512) != 512)
			break;
		if (blk[0] != 'P' || blk[1] != 'M')
			continue;
		if (bs == 0) {
			/* no driver descriptor: the map starts in block 1, so its position gives the block size */
			bs = (uint32_t)i * 512;
			if (!pow2_block(bs))
				bs = 512;
		}
		if (imgfmt_pm_is_hfs(blk, bs, start, len) && index-- == 0)
			return 1;
	}
	return 0;
}

/* ------------------------------------------------------------------ TOC */

static void put_msf(uint8_t *e, uint32_t lba)
{
	uint32_t f = lba + 150;
	e[4] = 0;
	e[5] = (uint8_t)(f / (60 * 75));
	e[6] = (uint8_t)((f / 75) % 60);
	e[7] = (uint8_t)(f % 75);
}

void imgfmt_make_toc(uint8_t *toc, int track, uint32_t start_sector, uint32_t sectors)
{
	memset(toc, 0, 804);
	toc[0] = 0;
	toc[1] = 2 + 16;		/* length after these two bytes: 2 + 2 entries */
	toc[2] = (uint8_t)track;
	toc[3] = (uint8_t)track;
	toc[4 + 1] = 0x14;		/* ADR 1, data track */
	toc[4 + 2] = (uint8_t)track;
	put_msf(toc + 4, start_sector);
	toc[12 + 1] = 0x14;
	toc[12 + 2] = 0xaa;		/* lead-out */
	put_msf(toc + 12, start_sector + sectors);
}

/* ------------------------------------------------------- 64-bit files */

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

void fio64_put64(uint8_t *p, uint64_t v)
{
	put32(p, (uint32_t)(v >> 32));
	put32(p + 4, (uint32_t)v);
}

uint64_t fio64_get64(const uint8_t *p)
{
	return BE64(p);
}

void fio64_os4_build(uint8_t *pkt, int32_t action, uint32_t object, uint64_t arg64, uint32_t arg3)
{
	memset(pkt, 0, FIO_OS4_PKT_BYTES);
	put32(pkt + 8, (uint32_t)action);			/* dp_Type */
	put32(pkt + 12, (uint32_t)FIO_DP64_INIT);		/* dp_Res0: 64-bit capable sender */
	put32(pkt + 20, object);				/* standard dp_Arg1 */
	put32(pkt + 32, object);				/* overlay dp_Arg1 */
	fio64_put64(pkt + 40, arg64);				/* overlay dp_Arg2 */
	put32(pkt + 48, arg3);					/* overlay dp_Arg3 */
	/* dp_Arg4 (52) and dp_Arg5 (56..63) stay zero: zero validates dp_Arg4 */
}

int fio64_os4_reply(const uint8_t *pkt, uint64_t *res1, uint32_t *res2)
{
	if (BE32(pkt + 12) == (uint32_t)FIO_DP64_INIT) {
		*res1 = BE64(pkt + 24);
		*res2 = BE32(pkt + 16);
		return 1;
	}
	*res1 = (uint64_t)(int64_t)(int32_t)BE32(pkt + 12);	/* standard dp_Res1, sign extended */
	*res2 = BE32(pkt + 16);
	return 0;
}

int fio64_unsupported(uint64_t res1, uint32_t res2)
{
	return (res1 == ~(uint64_t)0 || res1 == 0) && res2 != 0;
}

int fio64_needs64(uint64_t phys, uint64_t n)
{
	return phys + n > 0x7fffffffULL;
}

uint64_t fio64_pick_size(uint32_t fib32, int ok64, uint64_t size64)
{
	if (!ok64)
		return fib32;
	if ((uint32_t)size64 == fib32 || fib32 == 0 || fib32 == 0x7fffffffUL || fib32 == 0xffffffffUL)
		return size64;
	return fib32;
}

/* -------------------------------------------------------------- devices */

int imgfmt_parse_cap10(const uint8_t *r, uint64_t *blocks, uint32_t *bsize)
{
	uint32_t last = BE32(r), bs = BE32(r + 4);
	if (!pow2_block(bs) && bs != 8192 && bs != 16384 && bs != 32768)
		return 0;
	if (last == 0xffffffffUL)
		return 2;
	*blocks = (uint64_t)last + 1;
	*bsize = bs;
	return 1;
}

int imgfmt_parse_cap16(const uint8_t *r, uint64_t *blocks, uint32_t *bsize)
{
	uint64_t last = BE64(r);
	uint32_t bs = BE32(r + 8);
	if (!pow2_block(bs) && bs != 8192 && bs != 16384 && bs != 32768)
		return 0;
	if (last == ~(uint64_t)0)
		return 0;
	*blocks = last + 1;
	*bsize = bs;
	return 1;
}

int imgfmt_dev_access(uint64_t start, uint64_t size, int nsd64, int td64)
{
	if (size == 0)
		return IMG_ACC_OK;
	/* io_Offset is 32 bit: the last addressed byte must be <= 0xFFFFFFFF */
	if (start + size - 1 > 0xffffffffULL && !nsd64 && !td64)
		return IMG_ACC_NEED64;
	return IMG_ACC_OK;
}

int imgfmt_clamp_range(uint64_t start, uint64_t *size, uint64_t total)
{
	if (start >= total)
		return -1;
	if (start + *size > total) {
		*size = total - start;
		return 1;
	}
	return 0;
}
