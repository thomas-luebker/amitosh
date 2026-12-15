/*
 *  Host test for src/basilisk/include/video_direct.h (change detection,
 *  conversion into card pixel formats, row byte rules).
 *      cc -Wall -o /tmp/vd tests/video_direct_test.c && /tmp/vd
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/include/video_direct.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static vd_u32 expand(unsigned p)	/* xRGB1555 -> 0x00RRGGBB */
{
	unsigned r = (p >> 10) & 31, g = (p >> 5) & 31, b = p & 31;
	return ((r << 3 | r >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
}

static vd_u32 tab15[32768];

static vd_u32 get(int fmt, const void *d, unsigned i)
{
	return vd_bytes(fmt) == 4 ? ((const vd_u32 *)d)[i] : ((const vd_u16 *)d)[i];
}

static void test_pack(void)
{
	/* pure red, green, blue as stored by each format */
	CHECK(vd_pack888(VD_RGB15, 0xff0000) == 0x7c00);
	CHECK(vd_pack888(VD_BGR15, 0xff0000) == 0x001f);
	CHECK(vd_pack888(VD_RGB15PC, 0xff0000) == 0x007c);
	CHECK(vd_pack888(VD_BGR15PC, 0xff0000) == 0x1f00);
	CHECK(vd_pack888(VD_RGB16, 0xff0000) == 0xf800);
	CHECK(vd_pack888(VD_RGB16, 0x00ff00) == 0x07e0);
	CHECK(vd_pack888(VD_BGR16, 0x0000ff) == 0xf800);
	CHECK(vd_pack888(VD_RGB16PC, 0xff0000) == 0x00f8);
	CHECK(vd_pack888(VD_BGR16PC, 0xff0000) == 0x1f00);
	CHECK(vd_pack888(VD_ARGB32, 0x112233) == 0x00112233);
	CHECK(vd_pack888(VD_BGRA32, 0x112233) == 0x33221100);
	CHECK(vd_pack888(VD_RGBA32, 0x112233) == 0x11223300);
	CHECK(vd_bytes(VD_BGR16PC) == 2 && vd_bytes(VD_ARGB32) == 4 && vd_bytes(VD_NONE) == 0);
}

static void test_rows(void)
{
	static vd_u16 src[32769];
	static vd_u32 src32[512], dst[32770];
	static vd_u8 idx[256];
	vd_u32 lut[256], pal[256];
	unsigned i, n;
	int f;

	for (i = 0; i < 32768; i++) {
		src[i] = (vd_u16)(i | (i & 1 ? 0x8000 : 0));	/* the x bit must not matter */
		tab15[i] = expand(i);
	}
	for (i = 0; i < 256; i++) {
		idx[i] = (vd_u8)(255 - i);
		pal[i] = (vd_u32)rand() & 0xffffff;
	}
	for (i = 0; i < 512; i++)
		src32[i] = (vd_u32)rand() & 0xffffff;

	for (f = VD_RGB15; f < VD_FORMATS; f++) {
		/* every 15 bit colour */
		int bad = 0;
		vd_row_555(f, src, dst, 32768, tab15);
		for (i = 0; i < 32768; i++)
			if (get(f, dst, i) != vd_pack888(f, expand(i)))
				bad++;
		CHECK(bad == 0);
		/* odd lengths: the last pixel is written, nothing after it */
		for (n = 1; n <= 7; n++) {
			unsigned char *d = (unsigned char *)dst;
			memset(dst, 0xa5, 64);
			vd_row_555(f, src + 100, dst, n, tab15);
			CHECK(get(f, dst, n - 1) == vd_pack888(f, expand(100 + n - 1)));
			CHECK(d[n * vd_bytes(f)] == 0xa5);
		}
		bad = 0;
		vd_row_888(f, src32, dst, 512);
		for (i = 0; i < 512; i++)
			if (get(f, dst, i) != vd_pack888(f, src32[i]))
				bad++;
		CHECK(bad == 0);
		for (i = 0; i < 256; i++)
			lut[i] = vd_pack888(f, pal[i]);
		bad = 0;
		vd_row_index(f, idx, dst, 256, lut);
		for (i = 0; i < 256; i++)
			if (get(f, dst, i) != vd_pack888(f, pal[255 - i]))
				bad++;
		CHECK(bad == 0);
	}
}

static void test_diff(void)
{
	static vd_u32 a_[64], b_[64];
	vd_u8 *a = (vd_u8 *)a_, *b = (vd_u8 *)b_;
	unsigned lo, hi, n, i;

	lo = 64; hi = 0;
	CHECK(!vd_row_diff(a, b, 64, &lo, &hi) && lo == 64 && hi == 0);
	a[17] = 1; a[40] = 2;
	CHECK(vd_row_diff(a, b, 64, &lo, &hi) && lo == 16 && hi == 44);
	CHECK(b[17] == 1 && b[40] == 2);
	a[0] = 3;			/* the range only grows */
	CHECK(vd_row_diff(a, b, 64, &lo, &hi) && lo == 0 && hi == 44);

	/* row length not a multiple of four: the tail counts, nothing past it */
	memset(a_, 0, sizeof(a_)); memset(b_, 0, sizeof(b_));
	a[13] = 9; a[14] = 7;
	lo = 14; hi = 0;
	CHECK(vd_row_diff(a, b, 14, &lo, &hi) && lo == 12 && hi == 14);
	CHECK(b[13] == 9 && b[14] == 0);

	/* random: afterwards copy == row, and the range covers every change */
	for (i = 0; i < 2000; i++) {
		unsigned x = rand() % 64, y = rand() % 64, bad = 0, k;
		vd_u8 before[64];
		n = 1 + rand() % 64;
		memset(a_, 0, sizeof(a_)); memset(b_, 0, sizeof(b_));
		a[x] = 1; a[y] = 2;
		memcpy(before, b, 64);
		lo = n; hi = 0;
		vd_row_diff(a, b, n, &lo, &hi);
		for (k = 0; k < n; k++)
			if (a[k] != b[k] || (a[k] != before[k] && (k < lo || k >= hi)))
				bad++;
		for (k = n; k < 64; k++)
			if (b[k] != before[k])
				bad++;
		CHECK(!bad && hi <= n);
	}
}

static void test_probe(void)
{
	static vd_u32 a_[16 * 8], b_[16 * 8];
	vd_u8 *a = (vd_u8 *)a_, *b = (vd_u8 *)b_;
	unsigned rows, r, p, hits;

	/* every changed row, in a band of any height, is seen in exactly one of four frames */
	for (rows = 1; rows <= 16; rows++)
		for (r = 0; r < rows; r++) {
			memset(a_, 0, sizeof(a_));
			a[r * 32 + 29] = 1;	/* in the tail of a 30 byte row */
			for (p = 0, hits = 0; p < VD_PHASES; p++)
				hits += vd_band_probe(a, b, 32, 30, rows, p);
			CHECK(hits == 1);
		}
	/* padding behind the pixels is ignored */
	memset(a_, 0, sizeof(a_));
	a[31] = 1;
	CHECK(!vd_band_probe(a, b, 32, 30, 16, 0));
}

/* vd_same, vd_same_bytes: every position of a difference, every length */
static void test_same(void)
{
	vd_u32 a[40], b[40];
	vd_u8 *ab = (vd_u8 *)a, *bb = (vd_u8 *)b;
	unsigned n, i, bad = 0;
	for (i = 0; i < 40; i++)
		a[i] = b[i] = 0x12345678u + i;
	for (n = 0; n <= 40; n++) {
		if (!vd_same(a, b, n))
			bad++;
		for (i = 0; i < n; i++) {
			b[i] ^= 0x100;
			if (vd_same(a, b, n))
				bad++;
			if (!vd_same(a, b, i))		/* the difference just past the end */
				bad++;
			b[i] ^= 0x100;
		}
	}
	CHECK(bad == 0);
	for (n = 0; n <= 160; n++) {
		if (!vd_same_bytes(ab, bb, n))
			bad++;
		for (i = 0; i < n; i++) {
			bb[i] ^= 1;
			if (vd_same_bytes(ab, bb, n))
				bad++;
			bb[i] ^= 1;
		}
	}
	CHECK(bad == 0);
}

/* vd_byte_span: pixel columns to whole longs of a row */
static void test_span(void)
{
	unsigned b0, b1;
	vd_byte_span(0, 800, 4, 1600, &b0, &b1);		/* 16 bit, the whole row */
	CHECK(b0 == 0 && b1 == 1600);
	vd_byte_span(100, 132, 4, 1600, &b0, &b1);		/* a cursor: 200..264 */
	CHECK(b0 == 200 && b1 == 264);
	vd_byte_span(101, 131, 4, 1600, &b0, &b1);		/* odd: widened to longs */
	CHECK(b0 == 200 && b1 == 264);
	vd_byte_span(790, 830, 4, 1600, &b0, &b1);		/* clipped to the row */
	CHECK(b0 == 1580 && b1 == 1600);
	vd_byte_span(9, 10, 0, 100, &b0, &b1);			/* 1 bit: pixel 9 is in byte 1 */
	CHECK(b0 == 0 && b1 == 4);
	vd_byte_span(40, 41, 0, 100, &b0, &b1);			/* byte 5 */
	CHECK(b0 == 4 && b1 == 8);
	vd_byte_span(3, 5, 5, 3200, &b0, &b1);			/* 32 bit */
	CHECK(b0 == 12 && b1 == 20);
	vd_byte_span(1000, 1100, 3, 640, &b0, &b1);		/* outside: empty */
	CHECK(b0 == b1);
	/* pixel columns back from the bytes are exact for every depth below 8 bits */
	{
		unsigned d, x, bad = 0;
		for (d = 0; d <= 5; d++)
			for (x = 0; x < 300; x++) {
				vd_byte_span(x, x + 7, d, 4096, &b0, &b1);
				if ((b0 * 8) % (1u << d) || b0 * 8 / (1u << d) > x || b1 * 8 / (1u << d) < x + 7)
					bad++;
			}
		CHECK(bad == 0);
	}
}

int main(void)
{
	CHECK(vd_pitch_ok(640, 640, 1));
	CHECK(vd_pitch_ok(2048, 800, 2));
	CHECK(!vd_pitch_ok(1598, 800, 2));	/* shorter than the row */
	CHECK(!vd_pitch_ok(1367, 1366, 1));	/* odd */
	CHECK(vd_pitch_ok(8192, 1600, 4));
	CHECK(!vd_pitch_ok(16384, 1600, 4));	/* above the 14 bit rowBytes */
	test_pack();
	test_rows();
	test_diff();
	test_probe();
	test_same();
	test_span();
	printf("video_direct: %d checks, %d failures\n", checks, fails);
	return fails != 0;
}
