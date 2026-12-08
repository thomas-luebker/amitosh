/*
 *  cdimage.cpp - CD images with audio tracks, pure logic (no OS calls)
 *
 *  Keep this file valid C (the host test includes it with cc) and valid C++.
 */

#include <string.h>
#include "cdimage.h"

#define NO_IDX	(-1)

static int cd_lower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static int cd_ieq(const char *a, const char *b)
{
	while (*a && *b) {
		if (cd_lower((unsigned char)*a) != cd_lower((unsigned char)*b))
			return 0;
		a++, b++;
	}
	return *a == *b;
}

static int cd_space(int c)
{
	return c == ' ' || c == '\t' || c == '\r';
}

/* Next token of a line, quotes respected. Returns the pointer past it, 0 = none. */
static const char *cd_token(const char *p, const char *end, char *out, int outlen)
{
	int n = 0;
	while (p < end && cd_space((unsigned char)*p))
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
		while (p < end && !cd_space((unsigned char)*p)) {
			if (n < outlen - 1)
				out[n++] = *p;
			p++;
		}
	}
	out[n] = 0;
	return p;
}

/* mm:ss:ff -> frames, -1 on error */
static long cd_msf_frames(const char *s)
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

/* Track type -> sector size, 1 = audio */
static int cd_track_type(const char *m, uint32_t *ss)
{
	if (cd_ieq(m, "AUDIO")) {
		*ss = CDIMG_SECTOR_BYTES;
		return 1;
	}
	if (cd_ieq(m, "MODE1/2048") || cd_ieq(m, "MODE2/2048"))
		*ss = 2048;
	else if (cd_ieq(m, "MODE2/2336"))
		*ss = 2336;
	else
		*ss = CDIMG_SECTOR_BYTES;	/* MODE1/2352, MODE2/2352, CDI/2352 ... */
	return 0;
}

int cdimg_parse(const char *text, uint32_t len, cdimg *img)
{
	const char *p = text, *end = text + len;
	char tok[CDIMG_NAME], a[CDIMG_NAME], b[CDIMG_NAME];

	memset(img, 0, sizeof(*img));
	while (p < end) {
		const char *eol = p, *q;
		cdimg_track *t = img->ntracks ? &img->tracks[img->ntracks - 1] : 0;
		while (eol < end && *eol != '\n')
			eol++;
		q = cd_token(p, eol, tok, sizeof(tok));
		if (q && cd_ieq(tok, "FILE")) {
			if (cd_token(q, eol, a, sizeof(a)) && img->nfiles < CDIMG_MAX_FILES) {
				cdimg_file *f = &img->files[img->nfiles++];
				const char *r = cd_token(q, eol, f->name, sizeof(f->name));
				f->kind = CDF_BINARY;
				if (r && cd_token(r, eol, b, sizeof(b))) {
					if (cd_ieq(b, "WAVE"))
						f->kind = CDF_WAVE;
					else if (cd_ieq(b, "MOTOROLA"))
						f->kind = CDF_MOTOROLA;
					else if (!cd_ieq(b, "BINARY"))
						f->kind = CDF_UNSUPPORTED;
				}
			}
		} else if (q && cd_ieq(tok, "TRACK") && img->nfiles > 0 && img->ntracks < CDIMG_MAX_TRACKS) {
			q = cd_token(q, eol, a, sizeof(a));
			if (q)
				q = cd_token(q, eol, b, sizeof(b));
			if (q) {
				const char *d = a;
				t = &img->tracks[img->ntracks++];
				memset(t, 0, sizeof(*t));
				t->idx00 = t->idx01 = NO_IDX;
				t->file = img->nfiles - 1;
				while (*d >= '0' && *d <= '9')
					t->number = t->number * 10 + (*d++ - '0');
				t->is_audio = cd_track_type(b, &t->sector_size);
			}
		} else if (q && cd_ieq(tok, "INDEX") && t) {
			q = cd_token(q, eol, a, sizeof(a));
			if (q)
				q = cd_token(q, eol, b, sizeof(b));
			if (q) {
				long fr = cd_msf_frames(b);
				if (fr >= 0 && a[0] == '0' && a[1] == '0' && !a[2])
					t->idx00 = (int32_t)fr;
				else if (fr >= 0 && a[0] == '0' && a[1] == '1' && !a[2])
					t->idx01 = (int32_t)fr;
			}
		} else if (q && (cd_ieq(tok, "PREGAP") || cd_ieq(tok, "POSTGAP")) && t) {
			if (cd_token(q, eol, a, sizeof(a))) {
				long fr = cd_msf_frames(a);
				if (fr >= 0) {
					if (cd_ieq(tok, "PREGAP"))
						t->pregap = (uint32_t)fr;
					else
						t->postgap = (uint32_t)fr;
				}
			}
		}
		p = (eol < end) ? eol + 1 : end;
	}
	return img->ntracks;
}

static void add_extent(cdimg *img, uint32_t at, uint32_t n, int file, uint32_t fsec, uint32_t ss, int track, int audio)
{
	cdimg_extent *e;
	if (n == 0 || img->nextents >= (int)(sizeof(img->extents) / sizeof(img->extents[0])))
		return;
	e = &img->extents[img->nextents++];
	e->disc_start = at;
	e->sectors = n;
	e->file = file;
	e->file_sector = fsec;
	e->sector_size = ss;
	e->track = track;
	e->is_audio = audio;
}

int cdimg_layout(cdimg *img)
{
	uint32_t cursor = 0;
	int i, j;

	img->nextents = 0;
	img->naudio = 0;
	for (i = 0; i < img->ntracks; i++) {
		cdimg_track *t = &img->tracks[i];
		const cdimg_file *f = &img->files[t->file];
		uint32_t fsect = (f->kind == CDF_UNSUPPORTED || t->sector_size == 0)
				 ? 0 : (uint32_t)(f->bytes / t->sector_size);
		int first_in_file = 1;
		uint32_t rb, re, i01;

		for (j = 0; j < i; j++)
			if (img->tracks[j].file == t->file)
				first_in_file = 0;

		/* the region this track owns in its file starts at INDEX 00, or at the file start for the
		   first track of a file, otherwise at INDEX 01 */
		if (t->idx00 >= 0)
			rb = (uint32_t)t->idx00;
		else if (first_in_file)
			rb = 0;
		else
			rb = t->idx01 >= 0 ? (uint32_t)t->idx01 : 0;
		if (rb > fsect)
			rb = fsect;
		/* ... and ends where the next track of the same file begins */
		re = fsect;
		if (i + 1 < img->ntracks && img->tracks[i + 1].file == t->file) {
			const cdimg_track *n = &img->tracks[i + 1];
			if (n->idx00 >= 0)
				re = (uint32_t)n->idx00;
			else if (n->idx01 >= 0)
				re = (uint32_t)n->idx01;
			if (re > fsect)
				re = fsect;
		}
		if (re < rb)
			re = rb;
		i01 = t->idx01 >= 0 ? (uint32_t)t->idx01 : rb;
		if (i01 < rb)
			i01 = rb;
		if (i01 > re)
			i01 = re;

		t->start = cursor;
		add_extent(img, cursor, t->pregap, -1, 0, 0, i, t->is_audio);
		cursor += t->pregap;
		t->lba = cursor + (i01 - rb);
		add_extent(img, cursor, re - rb,
			   f->kind == CDF_UNSUPPORTED ? -1 : t->file, rb, t->sector_size, i, t->is_audio);
		cursor += re - rb;
		add_extent(img, cursor, t->postgap, -1, 0, 0, i, t->is_audio);
		cursor += t->postgap;
		t->end = cursor;
		if (t->is_audio)
			img->naudio++;
	}
	img->leadout = cursor;
	return img->ntracks;
}

uint32_t cdimg_msf_to_lba(uint32_t m, uint32_t s, uint32_t f)
{
	uint32_t v = (m * 60 + s) * 75 + f;
	return v < 150 ? 0 : v - 150;
}

void cdimg_lba_to_msf(uint32_t lba, uint8_t *m, uint8_t *s, uint8_t *f)
{
	uint32_t v = lba + 150;
	*m = (uint8_t)(v / (60 * 75));
	*s = (uint8_t)((v / 75) % 60);
	*f = (uint8_t)(v % 75);
}

static void put_entry(uint8_t *e, int control, int number, uint32_t lba)
{
	e[0] = 0;
	e[1] = (uint8_t)(0x10 | control);	/* ADR 1 */
	e[2] = (uint8_t)number;
	e[3] = 0;
	e[4] = 0;
	cdimg_lba_to_msf(lba, e + 5, e + 6, e + 7);
}

void cdimg_make_toc(const cdimg *img, uint8_t *toc)
{
	int i, n = img->ntracks;
	uint32_t len;

	memset(toc, 0, CDIMG_TOC_BYTES);
	if (n > CDIMG_MAX_TRACKS)
		n = CDIMG_MAX_TRACKS;
	len = 2 + (uint32_t)(n + 1) * 8;
	toc[0] = (uint8_t)(len >> 8);
	toc[1] = (uint8_t)len;
	toc[2] = n ? (uint8_t)img->tracks[0].number : 1;
	toc[3] = n ? (uint8_t)img->tracks[n - 1].number : 1;
	for (i = 0; i < n; i++)
		put_entry(toc + 4 + i * 8, img->tracks[i].is_audio ? 0 : 4, img->tracks[i].number, img->tracks[i].lba);
	put_entry(toc + 4 + n * 8, n && !img->tracks[n - 1].is_audio ? 4 : 0, 0xaa, img->leadout);
}

int cdimg_track_at(const cdimg *img, uint32_t lba)
{
	int i;
	for (i = 0; i < img->ntracks; i++)
		if (lba >= img->tracks[i].start && lba < img->tracks[i].end)
			return i;
	return -1;
}

void cdimg_subq(const cdimg *img, uint32_t lba, int status, uint8_t *out)
{
	int i = cdimg_track_at(img, lba);
	uint32_t rel;

	memset(out, 0, 16);
	out[1] = (uint8_t)status;
	out[3] = 12;
	out[4] = 1;
	if (i < 0) {
		out[5] = 0x10;
		out[6] = 0xaa;
		out[7] = 1;
		cdimg_lba_to_msf(lba, out + 9, out + 10, out + 11);
		return;
	}
	out[5] = (uint8_t)(0x10 | (img->tracks[i].is_audio ? 0 : 4));
	out[6] = (uint8_t)img->tracks[i].number;
	out[7] = lba < img->tracks[i].lba ? 0 : 1;		/* index 0 = pregap */
	cdimg_lba_to_msf(lba, out + 9, out + 10, out + 11);
	rel = lba >= img->tracks[i].lba ? lba - img->tracks[i].lba : img->tracks[i].lba - lba;
	out[13] = (uint8_t)(rel / (60 * 75));
	out[14] = (uint8_t)((rel / 75) % 60);
	out[15] = (uint8_t)(rel % 75);
}

void cdimg_plan(const cdimg *img, uint32_t lba, uint32_t max_sectors, cdimg_run *run)
{
	int i;
	memset(run, 0, sizeof(*run));
	for (i = 0; i < img->nextents; i++) {
		const cdimg_extent *e = &img->extents[i];
		if (lba >= e->disc_start && lba - e->disc_start < e->sectors) {
			uint32_t into = lba - e->disc_start, n = e->sectors - into;
			if (n > max_sectors)
				n = max_sectors;
			run->sectors = n;
			run->file = e->file;
			run->sector_size = e->sector_size;
			if (e->file < 0) {
				run->kind = CDRUN_SILENCE;
				return;
			}
			run->kind = e->is_audio ? CDRUN_AUDIO : CDRUN_DATA;
			run->offset = img->files[e->file].base + (uint64_t)(e->file_sector + into) * e->sector_size;
			run->big_endian = img->files[e->file].kind == CDF_MOTOROLA;
			return;
		}
	}
	run->kind = CDRUN_END;
}

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int cdimg_wav_data(const uint8_t *h, uint32_t len, uint64_t file_size, uint64_t *off, uint64_t *size)
{
	uint32_t pos = 12;
	int fmt_ok = 0;
	if (len < 12 || memcmp(h, "RIFF", 4) != 0 || memcmp(h + 8, "WAVE", 4) != 0)
		return 0;
	while (pos + 8 <= len) {
		uint32_t n = le32(h + pos + 4);
		if (memcmp(h + pos, "fmt ", 4) == 0) {
			if (n < 16 || pos + 8 + 16 > len)
				return 0;
			/* PCM (1) or extensible (0xFFFE), stereo, 44100 Hz, 16 bit */
			fmt_ok = (h[pos + 8] == 1 || h[pos + 8] == 0xfe)
				&& h[pos + 10] == 2 && h[pos + 11] == 0
				&& le32(h + pos + 12) == 44100
				&& h[pos + 22] == 16 && h[pos + 23] == 0;
		} else if (memcmp(h + pos, "data", 4) == 0) {
			uint64_t o = pos + 8, sz = n;
			if (!fmt_ok)
				return 0;
			if (sz == 0 || sz == 0xffffffffULL || o + sz > file_size)
				sz = file_size > o ? file_size - o : 0;
			*off = o;
			*size = sz;
			return 1;
		}
		pos += 8 + n + (n & 1);
	}
	return 0;
}

void cdimg_sector_to_s16(const uint8_t *src, int16_t *dst, uint32_t frames, int big_endian)
{
	uint32_t i;
	for (i = 0; i < frames * 2; i++, src += 2) {
		uint16_t v = big_endian ? (uint16_t)((src[0] << 8) | src[1]) : (uint16_t)((src[1] << 8) | src[0]);
		dst[i] = (int16_t)v;
	}
}

void cdimg_scale_s16(int16_t *buf, uint32_t frames, uint32_t left, uint32_t right)
{
	uint32_t i;
	int32_t sl = (int32_t)(left + (left >> 7)), sr = (int32_t)(right + (right >> 7));	/* 255 -> 256 */
	if (sl == 256 && sr == 256)
		return;
	for (i = 0; i < frames; i++) {
		buf[0] = (int16_t)(((int32_t)buf[0] * sl) >> 8);
		buf[1] = (int16_t)(((int32_t)buf[1] * sr) >> 8);
		buf += 2;
	}
}

void cdimg_to_paula(const int16_t *src, int8_t *left, int8_t *right, uint32_t out_frames)
{
	uint32_t i;
	for (i = 0; i < out_frames; i++) {
		/* (a + b) / 2 / 256: the sum is within +-65536, so the result is within -128..127 */
		left[i] = (int8_t)(((int32_t)src[0] + src[2]) >> 9);
		right[i] = (int8_t)(((int32_t)src[1] + src[3]) >> 9);
		src += 4;
	}
}

uint32_t cdimg_paula_period(uint32_t clock, uint32_t rate)
{
	uint32_t p;
	if (rate == 0)
		return 65535;
	p = (clock + rate / 2) / rate;
	if (p < 124)
		p = 124;
	if (p > 65535)
		p = 65535;
	return p;
}
