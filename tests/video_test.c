/*
 *  Host test for src/basilisk/include/video_logic.h (pure video logic:
 *  row bytes, depth lists, Apple mode numbering, 1/2/4 bit unpacking, default
 *  colour tables, PrismRTG detection). Build and run on the Mac:
 *      cc -Wall -o /tmp/video_test tests/video_test.c && /tmp/video_test
 */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/include/video_logic.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(void)
{
	unsigned modes[VL_DEPTHS], d, mask;
	unsigned char src[8], dst[16], rgb[3];

	/* row bytes: plain width * bits / 8 for the usual sizes, rounded to 4 */
	CHECK(vl_bytes_per_row(640, 0) == 80);
	CHECK(vl_bytes_per_row(640, 3) == 640);
	CHECK(vl_bytes_per_row(640, 4) == 1280);
	CHECK(vl_bytes_per_row(1024, 5) == 4096);
	CHECK(vl_bytes_per_row(1280, 5) == 5120);
	CHECK(vl_bytes_per_row(1366, 0) == 172);	/* 1366 bits = 170.75 bytes -> 172 */
	CHECK(vl_bytes_per_row(1366, 3) == 1368);	/* 8 bit, not a multiple of 4 */
	CHECK(vl_bytes_per_row(100, 1) == 28);	/* 25 bytes -> 28 */
	for (d = 0; d < VL_DEPTHS; d++)
		CHECK(vl_bytes_per_row(1000, d) % 4 == 0);

	/* buffer sizes */
	CHECK(vl_frame_bytes(640, 480, 3) == 640UL * 482);
	CHECK(vl_fixed_buffer_bytes(640, 480, 1u << 3) == 640UL * 482);
	CHECK(vl_fixed_buffer_bytes(640, 480, VL_ALL_DEPTHS) == 2560UL * 482);	/* 32 bit is the largest */
	CHECK(vl_fixed_buffer_bytes(640, 480, (1u << 0) | (1u << 4)) == 1280UL * 482);
	CHECK(vl_fixed_buffer_bytes(640, 480, 0) == 0);

	/* 14 bit row bytes field: 32 bit wider than 4095 pixels does not fit */
	CHECK(vl_rowbytes_fit(1600, 5));
	CHECK(!vl_rowbytes_fit(4200, 5));
	CHECK(vl_rowbytes_fit(4200, 3));

	/* offered depths */
	CHECK(vl_depth_mask(0, 4, 640) == (1u << 4));
	CHECK(vl_depth_mask(0, 0, 640) == 1u);
	CHECK(vl_depth_mask(1, 4, 640) == VL_ALL_DEPTHS);
	CHECK(vl_depth_mask(1, 5, 4200) == (0x1fu | (1u << 5)));	/* boot depth stays even if it would not fit */
	CHECK(vl_depth_mask(1, 99, 640) == VL_ALL_DEPTHS);		/* bad boot depth -> 1 bit */

	/* Apple modes: the boot depth is $80 */
	CHECK(vl_assign_apple_modes(VL_ALL_DEPTHS, 3, modes) == 6);
	CHECK(modes[3] == 0x80);
	CHECK(modes[0] == 0x81 && modes[1] == 0x82 && modes[2] == 0x83);
	CHECK(modes[4] == 0x84 && modes[5] == 0x85);
	CHECK(vl_apple_mode_depth(modes, 0x80) == 3);
	CHECK(vl_apple_mode_depth(modes, 0x85) == 5);
	CHECK(vl_apple_mode_depth(modes, 0x86) == -1);
	CHECK(vl_apple_mode_depth(modes, 0) == -1);
	CHECK(vl_assign_apple_modes(VL_ALL_DEPTHS, 0, modes) == 6);
	for (d = 0; d < VL_DEPTHS; d++)
		CHECK(modes[d] == 0x80 + d);			/* 1 bit boot: the old ascending order */
	CHECK(vl_assign_apple_modes(1u << 5, 5, modes) == 1);	/* single depth */
	CHECK(modes[5] == 0x80 && modes[0] == 0 && modes[4] == 0);
	mask = (1u << 1) | (1u << 4);
	CHECK(vl_assign_apple_modes(mask, 4, modes) == 2);
	CHECK(modes[4] == 0x80 && modes[1] == 0x81 && modes[0] == 0);
	CHECK(vl_assign_apple_modes(mask, 3, modes) == 2);	/* boot depth not in the mask: ascending */
	CHECK(modes[1] == 0x80 && modes[4] == 0x81);

	/* unpacking */
	src[0] = 0xa5; src[1] = 0x80;			/* 1 0 1 0 0 1 0 1 | 1 */
	CHECK(vl_unpack_row(src, dst, 9, 0));
	CHECK(dst[0] == 1 && dst[1] == 0 && dst[2] == 1 && dst[3] == 0 && dst[4] == 0 && dst[5] == 1 && dst[6] == 0 && dst[7] == 1 && dst[8] == 1);
	src[0] = 0x1b;				/* 00 01 10 11 */
	CHECK(vl_unpack_row(src, dst, 4, 1));
	CHECK(dst[0] == 0 && dst[1] == 1 && dst[2] == 2 && dst[3] == 3);
	src[0] = 0x3c; src[1] = 0xf0;		/* 3 c f 0 */
	CHECK(vl_unpack_row(src, dst, 4, 2));
	CHECK(dst[0] == 3 && dst[1] == 12 && dst[2] == 15 && dst[3] == 0);
	CHECK(!vl_unpack_row(src, dst, 4, 3));	/* 8 bit needs no unpacking */

	/* default colour tables */
	CHECK(vl_default_clut(0, 0, rgb) && rgb[0] == 255 && rgb[1] == 255 && rgb[2] == 255);	/* 1 bit: white */
	CHECK(vl_default_clut(0, 1, rgb) && rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 0);		/* black */
	CHECK(!vl_default_clut(0, 2, rgb));
	CHECK(vl_default_clut(1, 1, rgb) && rgb[0] == 170 && rgb[1] == 170);
	CHECK(vl_default_clut(2, 0, rgb) && rgb[0] == 255);
	CHECK(vl_default_clut(2, 15, rgb) && rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 0);
	CHECK(vl_default_clut(2, 5, rgb) && rgb[0] == 0x46 && rgb[1] == 0x00 && rgb[2] == 0xa5);
	CHECK(!vl_default_clut(2, 16, rgb));
	CHECK(!vl_default_clut(3, 0, rgb));

	/* PrismRTG */
	CHECK(vl_is_prism("cybergraphics.library 1.0 (Prism 1.4)"));
	CHECK(vl_is_prism("Prism"));
	CHECK(!vl_is_prism("cybergraphics.library 41.4 (4.4.2000)"));
	CHECK(!vl_is_prism("Pris"));
	CHECK(!vl_is_prism(""));
	CHECK(!vl_is_prism((const char *)0));

	/* Workbench true colour */
	CHECK(!vl_screen_true_colour(8));
	CHECK(!vl_screen_true_colour(4));
	CHECK(vl_screen_true_colour(15));
	CHECK(vl_screen_true_colour(16));
	CHECK(vl_screen_true_colour(24));
	CHECK(vl_screen_true_colour(32));

	/* palette: only a change counts */
	{
		static unsigned long t[256];
		const unsigned char rgb[6] = {255, 255, 255, 1, 2, 3};
		CHECK(vl_set_palette(t, rgb, 2) == 1 && t[0] == 0xffffff && t[1] == 0x010203);
		CHECK(vl_set_palette(t, rgb, 2) == 0);
		CHECK(vl_set_palette(t, rgb, 0) == 0);
	}

	/* offered sizes: sorted by area, no duplicates, nothing too small */
	{
		struct vl_size l[VL_MAX_SIZES];
		unsigned w = 1280, h = 1024;
		int n = 0;
		n = vl_add_size(l, n, 800, 600);
		n = vl_add_size(l, n, 640, 480);
		n = vl_add_size(l, n, 800, 600);
		n = vl_add_size(l, n, 640, 256);
		CHECK(n == 2 && l[0].w == 640 && l[1].w == 800);
		/* a window larger than the Workbench screen */
		CHECK(vl_clamp_window(&w, &h, 1016, 750) && w == 832 && h == 624);
		CHECK(!vl_clamp_window(&w, &h, 1016, 750));
		w = 640; h = 480;
		CHECK(!vl_clamp_window(&w, &h, 632, 244) && w == 640);	/* nothing fits */
	}

	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}
