/*
 *  Host test for src/basilisk/AmigaOS/cdimage.cpp (CD images with audio tracks).
 *  Build and run on the Mac:
 *      cc -Wall -o /tmp/cdimage_test tests/cdimage_test.c && /tmp/cdimage_test
 *  The .cpp is included as C on purpose: the file is kept a C subset.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/cdimage.cpp"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static cdimg img;

static int parse(const char *s)
{
	return cdimg_parse(s, (uint32_t)strlen(s), &img);
}

static uint32_t toc_lba(const uint8_t *e)
{
	return (e[5] * 60 + e[6]) * 75 + e[7] - 150;
}

int main(void)
{
	{
		/* one bin: data track 1, audio 2 and 3 (INDEX 00 pregaps), 5 data sectors... */
		static const char cue[] =
			"FILE \"game.bin\" BINARY\r\n"
			"  TRACK 01 MODE1/2352\r\n"
			"    INDEX 01 00:00:00\r\n"
			"  TRACK 02 AUDIO\r\n"
			"    INDEX 00 00:10:00\r\n"
			"    INDEX 01 00:12:00\r\n"
			"  TRACK 03 AUDIO\r\n"
			"    INDEX 00 00:30:00\r\n"
			"    INDEX 01 00:32:00\r\n";
		uint8_t toc[CDIMG_TOC_BYTES];
		CHECK(parse(cue) == 3);
		CHECK(img.nfiles == 1 && img.tracks[0].is_audio == 0 && img.tracks[1].is_audio == 1);
		CHECK(img.tracks[0].sector_size == 2352 && img.tracks[1].idx00 == 750 && img.tracks[1].idx01 == 900);
		/* file: 40 s = 3000 sectors */
		img.files[0].bytes = 3000ull * 2352;
		CHECK(cdimg_layout(&img) == 3);
		CHECK(img.tracks[0].lba == 0 && img.tracks[0].end == 750);
		CHECK(img.tracks[1].start == 750 && img.tracks[1].lba == 900 && img.tracks[1].end == 2250);
		CHECK(img.tracks[2].lba == 2400 && img.leadout == 3000 && img.naudio == 2);
		cdimg_make_toc(&img, toc);
		CHECK(toc[0] == 0 && toc[1] == 2 + 4 * 8 && toc[2] == 1 && toc[3] == 3);
		CHECK(toc[4 + 1] == 0x14 && toc[4 + 2] == 1 && toc_lba(toc + 4) == 0);
		CHECK(toc[12 + 1] == 0x10 && toc[12 + 2] == 2 && toc_lba(toc + 12) == 900);
		/* 900 + 150 = 1050 frames = 0:14:00 */
		CHECK(toc[12 + 5] == 0 && toc[12 + 6] == 14 && toc[12 + 7] == 0);
		CHECK(toc[20 + 2] == 3 && toc_lba(toc + 20) == 2400);
		CHECK(toc[28 + 2] == 0xaa && toc[28 + 1] == 0x10 && toc_lba(toc + 28) == 3000);
		CHECK(toc[804 - 1] == 0);

		{
			cdimg_run r;
			cdimg_plan(&img, 900, 10, &r);
			CHECK(r.kind == CDRUN_AUDIO && r.sectors == 10 && r.offset == 900ull * 2352 && !r.big_endian);
			cdimg_plan(&img, 100, 10, &r);
			CHECK(r.kind == CDRUN_DATA);
			cdimg_plan(&img, 2249, 10, &r);	/* runs stop where a track's region ends */
			CHECK(r.kind == CDRUN_AUDIO && r.sectors == 1);
			cdimg_plan(&img, 2250, 10, &r);
			CHECK(r.kind == CDRUN_AUDIO && r.sectors == 10 && r.offset == 2250ull * 2352);
			cdimg_plan(&img, 2995, 10, &r);
			CHECK(r.kind == CDRUN_AUDIO && r.sectors == 5);
			cdimg_plan(&img, 3000, 10, &r);
			CHECK(r.kind == CDRUN_END);
		}

		/* sub-Q: in track 2 at its 3rd sector, in its pregap, in the lead-out */
		{
			uint8_t q[16];
			cdimg_subq(&img, 902, 0x11, q);
			CHECK(q[1] == 0x11 && q[5] == 0x10 && q[6] == 2 && q[7] == 1);
			CHECK(q[9] == 0 && q[10] == 14 && q[11] == 2);		/* abs 1052 frames */
			CHECK(q[13] == 0 && q[14] == 0 && q[15] == 2);
			cdimg_subq(&img, 800, 0x11, q);
			CHECK(q[6] == 2 && q[7] == 0 && q[15] == 25 && q[14] == 1);	/* 100 before: 1.33 s */
			cdimg_subq(&img, 100, 0x15, q);
			CHECK(q[5] == 0x14 && q[6] == 1);
			cdimg_subq(&img, 3000, 0x13, q);
			CHECK(q[6] == 0xaa);
			CHECK(cdimg_track_at(&img, 2399) == 2 && cdimg_track_at(&img, 3000) == -1);
		}
	}

	/* separate files per track, WAVE names, track 2 with a PREGAP command */
	{
		static const char cue[] =
			"REM GENRE rock\n"
			"FILE \"data.bin\" BINARY\n"
			"  TRACK 01 MODE2/2352\n"
			"    INDEX 01 00:00:00\n"
			"FILE \"t02.wav\" WAVE\n"
			"  TRACK 02 AUDIO\n"
			"    PREGAP 00:02:00\n"
			"    INDEX 01 00:00:00\n"
			"FILE \"t03.wav\" WAVE\n"
			"  TRACK 03 AUDIO\n"
			"    INDEX 00 00:00:00\n"
			"    INDEX 01 00:01:30\n"
			"FILE \"t04.mp3\" MP3\n"
			"  TRACK 04 AUDIO\n"
			"    INDEX 01 00:00:00\n";
		cdimg_run r;
		CHECK(parse(cue) == 4);
		CHECK(img.nfiles == 4 && img.files[1].kind == CDF_WAVE && img.files[3].kind == CDF_UNSUPPORTED);
		img.files[0].bytes = 100ull * 2352;
		img.files[1].base = 44; img.files[1].bytes = 500ull * 2352;
		img.files[2].base = 44; img.files[2].bytes = 300ull * 2352;
		img.files[3].bytes = 999999;
		cdimg_layout(&img);
		CHECK(img.tracks[0].end == 100);
		CHECK(img.tracks[1].start == 100 && img.tracks[1].lba == 100 + 150);	/* 2 s of silence first */
		CHECK(img.tracks[1].end == 100 + 150 + 500);
		CHECK(img.tracks[2].lba == 750 + 105 && img.tracks[2].end == 750 + 300);
		CHECK(img.tracks[3].lba == 1050 && img.leadout == 1050);	/* unsupported: zero length */
		cdimg_plan(&img, 120, 1000, &r);
		CHECK(r.kind == CDRUN_SILENCE && r.sectors == 130);
		cdimg_plan(&img, 250, 3, &r);
		CHECK(r.kind == CDRUN_AUDIO && r.file == 1 && r.offset == 44);
		cdimg_plan(&img, 750 + 10, 3, &r);
		CHECK(r.kind == CDRUN_AUDIO && r.file == 2 && r.offset == 44 + 10ull * 2352);
	}

	/* Mac-visible rules: MSF <-> LBA */
	{
		uint8_t m, s, f;
		CHECK(cdimg_msf_to_lba(0, 2, 0) == 0 && cdimg_msf_to_lba(0, 0, 0) == 0);
		CHECK(cdimg_msf_to_lba(74, 59, 74) == 74 * 60 * 75 + 59 * 75 + 74 - 150);
		cdimg_lba_to_msf(0, &m, &s, &f);
		CHECK(m == 0 && s == 2 && f == 0);
		cdimg_lba_to_msf(333000 - 150, &m, &s, &f);
		CHECK(m == 74 && s == 0 && f == 0);
		{
			uint32_t l;
			for (l = 0; l < 400000; l += 777) {
				cdimg_lba_to_msf(l, &m, &s, &f);
				CHECK(cdimg_msf_to_lba(m, s, f) == l);
			}
		}
	}

	/* odd cues: no tracks, track before FILE, garbage */
	CHECK(parse("") == 0);
	CHECK(parse("TRACK 01 AUDIO\nINDEX 01 00:00:00\n") == 0);
	CHECK(parse("FILE x BINARY\nTRACK 01 AUDIO\nINDEX 01 00:99:00\n") == 1 && img.tracks[0].idx01 == -1);
	{
		/* INDEX 01 missing: the track starts at the region start, no crash */
		img.files[0].bytes = 10 * 2352;
		CHECK(cdimg_layout(&img) == 1 && img.tracks[0].lba == 0 && img.leadout == 10);
	}
	/* 99 tracks fit the 804 byte TOC */
	{
		char *big = (char *)malloc(200000), *w = big;
		uint8_t toc[CDIMG_TOC_BYTES];
		int i;
		w += sprintf(w, "FILE \"a.bin\" BINARY\n");
		for (i = 1; i <= 120; i++)
			w += sprintf(w, "TRACK %02d AUDIO\nINDEX 01 %02d:%02d:00\n", i, i / 60, i % 60);
		CHECK(cdimg_parse(big, (uint32_t)(w - big), &img) == 99);
		img.files[0].bytes = 130ull * 75 * 2352;
		cdimg_layout(&img);
		cdimg_make_toc(&img, toc);
		CHECK(toc[3] == 99 && toc[4 + 99 * 8 + 2] == 0xaa && ((toc[0] << 8) | toc[1]) == 2 + 100 * 8);
		free(big);
	}

	/* WAVE header */
	{
		uint8_t h[64];
		uint64_t off, size;
		memset(h, 0, sizeof(h));
		memcpy(h, "RIFF", 4); memcpy(h + 8, "WAVEfmt ", 8);
		h[16] = 16; h[20] = 1; h[22] = 2; h[24] = 0x44; h[25] = 0xac; h[34] = 16;
		memcpy(h + 36, "data", 4); h[40] = 0x00; h[41] = 0x10;		/* 4096 bytes */
		CHECK(cdimg_wav_data(h, 64, 44 + 4096, &off, &size) == 1 && off == 44 && size == 4096);
		CHECK(cdimg_wav_data(h, 64, 44 + 1000, &off, &size) == 1 && size == 1000);	/* truncated file */
		h[22] = 1;					/* mono: refuse */
		CHECK(cdimg_wav_data(h, 64, 5000, &off, &size) == 0);
		h[22] = 2; h[24] = 0x22;			/* 22050 Hz */
		CHECK(cdimg_wav_data(h, 64, 5000, &off, &size) == 0);
		CHECK(cdimg_wav_data((const uint8_t *)"RIFX", 4, 4, &off, &size) == 0);
	}

	/* conversions */
	{
		uint8_t raw[16] = {0x34, 0x12, 0xff, 0xff, 0x00, 0x80, 0xff, 0x7f, 1, 0, 2, 0, 3, 0, 4, 0};
		int16_t pcm[8];
		cdimg_sector_to_s16(raw, pcm, 4, 0);
		CHECK(pcm[0] == 0x1234 && pcm[1] == -1 && pcm[2] == -32768 && pcm[3] == 32767 && pcm[7] == 4);
		cdimg_sector_to_s16(raw, pcm, 1, 1);
		CHECK(pcm[0] == 0x3412 && pcm[1] == (int16_t)0xffff);

		int16_t v[8] = {1000, -1000, 32767, -32768, 100, 100, 0, 0};
		cdimg_scale_s16(v, 4, 255, 255);
		CHECK(v[0] == 1000 && v[3] == -32768);
		cdimg_scale_s16(v, 4, 128, 0);
		CHECK(v[0] == 503 && v[1] == 0 && v[2] == 16511 && v[4] == 50 && v[5] == 0);
	}
	{
		int16_t s[8] = {32767, -32768, 32767, -32768, -32768, -32768, -32768, -32768};
		int8_t l[2], r[2];
		cdimg_to_paula(s, l, r, 2);
		CHECK(l[0] == 127 && r[0] == -128 && l[1] == -128 && r[1] == -128);
		s[0] = 0; s[2] = 256; s[1] = 1000; s[3] = 1000;
		cdimg_to_paula(s, l, r, 1);
		CHECK(l[0] == 0 && r[0] == (2000 >> 9));
	}
	/* Paula period: PAL colour clock 3546895 Hz, 22050 Hz */
	CHECK(cdimg_paula_period(3546895, 22050) == 161);
	CHECK(cdimg_paula_period(3546895, 44100) == 124);	/* clamped: Paula cannot do it */
	CHECK(cdimg_paula_period(3579545, 22050) == 162);
	CHECK(cdimg_paula_period(3546895, 0) == 65535);

	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}
