/*
 *  Host test for src/basilisk/include/qdaccel.h: which QuickDraw BitBlt calls
 *  the card does, where, and why the others go back to the Mac.
 *      cc -Wall -o /tmp/qd tests/qdaccel_test.c && /tmp/qd
 */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/include/qdaccel.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define BASE 0x40000000ul

static struct qd_rect R(int t, int l, int b, int r)
{
	struct qd_rect x;
	x.top = (short)t; x.left = (short)l; x.bottom = (short)b; x.right = (short)r;
	return x;
}

static unsigned char pat[256];

static void solid(int depth, unsigned long v)
{
	int i;
	for (i = 0; i < 256; i += depth / 8) {
		if (depth == 8) pat[i] = (unsigned char)v;
		else if (depth == 16) { pat[i] = (unsigned char)(v >> 8); pat[i + 1] = (unsigned char)v; }
		else { pat[i] = (unsigned char)(v >> 24); pat[i + 1] = (unsigned char)(v >> 16); pat[i + 2] = (unsigned char)(v >> 8); pat[i + 3] = (unsigned char)v; }
	}
}

static struct qd_screen screen(int depth)
{
	struct qd_screen s;
	s.base = BASE;
	s.depth = depth;
	s.w = 800;
	s.h = 600;
	s.rb = 800u * (unsigned)depth / 8;
	s.min_bytes = 256;
	return s;
}

/* A window whose port origin is (0,0) at global (100,50): bounds (-50,-100) */
static struct qd_in fill_in(const struct qd_screen *s, int mode)
{
	struct qd_in in;
	memset(&in, 0, sizeof(in));
	in.mode = mode;
	in.pat = pat;
	in.dst = R(10, 20, 110, 220);
	in.src = in.dst;
	in.clip = R(0, 0, 300, 400);
	in.dstbase = in.srcbase = s->base;
	in.dst_rb = in.src_rb = s->rb;
	in.dstb = in.srcb = R(-50, -100, 550, 700);
	in.port_ok = 1;
	in.fg = qd_black(s->depth);
	in.bk = qd_white(s->depth);
	return in;
}

static void test_fill(void)
{
	struct qd_screen s = screen(8);
	struct qd_in in = fill_in(&s, QD_PATCOPY);
	struct qd_op o;
	solid(8, 0x23);
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_FILL);
	CHECK(o.x == 120 && o.y == 60 && o.w == 200 && o.h == 100);
	CHECK(o.color == 0x23);

	/* clipped by the clip rectangle */
	in.clip = R(50, 0, 80, 150);
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_FILL && o.x == 120 && o.y == 100 && o.w == 130 && o.h == 30);

	/* clipped away */
	in.clip = R(200, 0, 300, 400);
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_EMPTY);

	/* a gray pattern (two colours) */
	in = fill_in(&s, QD_PATCOPY);
	pat[9] = 0x24;
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_FALLBACK && o.reason == QDR_PATTERN);
	/* the last byte of the 8x8 pattern counts too */
	solid(8, 0x23);
	pat[63] = 0;
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_FALLBACK && o.reason == QDR_PATTERN);
	solid(8, 0x23);

	/* the frame's flag */
	in.patflag = 1;
	CHECK(qd_plan(&in, &s).reason == QDR_PATFLAG);
	in.patflag = 0;

	/* small: 10x10 bytes < 256 */
	in.dst = R(10, 20, 20, 30);
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_FALLBACK && o.reason == QDR_SMALL);
	s.min_bytes = 0;
	CHECK(qd_plan(&in, &s).kind == QD_FILL);
	s.min_bytes = 256;

	/* not the screen */
	in = fill_in(&s, QD_PATCOPY);
	in.dstbase = 0x1000;
	CHECK(qd_plan(&in, &s).reason == QDR_NOTSCREEN);
	in.dstbase = BASE;
	in.dst_rb = 1024;
	CHECK(qd_plan(&in, &s).reason == QDR_NOTSCREEN);

	/* reaching outside the screen: never handed to the card */
	in = fill_in(&s, QD_PATCOPY);
	in.dst = R(-60, 0, 10, 100);
	in.clip = R(-100, -200, 600, 900);
	CHECK(qd_plan(&in, &s).reason == QDR_OUTSIDE);
	in.dst = R(0, 600, 10, 701);
	CHECK(qd_plan(&in, &s).reason == QDR_OUTSIDE);
	in.dst = R(0, 600, 10, 700);		/* up to the right edge exactly */
	CHECK(qd_plan(&in, &s).kind == QD_FILL);

	/* other modes */
	in = fill_in(&s, 1);
	CHECK(qd_plan(&in, &s).reason == QDR_MODE);
	in.mode = 9;
	CHECK(qd_plan(&in, &s).reason == QDR_MODE);
	s.base = 0;
	in.mode = QD_PATCOPY;
	CHECK(qd_plan(&in, &s).reason == QDR_NOTSCREEN);
}

static void test_depths(void)
{
	struct qd_screen s = screen(16);
	struct qd_in in = fill_in(&s, QD_PATCOPY);
	struct qd_op o;
	solid(16, 0x7c00);			/* red */
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_FILL && o.color == 0xff0000);
	solid(16, 0x7fff);
	CHECK(qd_plan(&in, &s).color == 0xffffff);
	solid(16, 0x0421);
	CHECK(qd_plan(&in, &s).color == 0x080808);
	/* a pattern that differs only in its last row (the 16-long check ShapeShifter did would miss it) */
	solid(16, 0x1234);
	pat[126] = 0;
	CHECK(qd_plan(&in, &s).reason == QDR_PATTERN);

	s = screen(32);
	in = fill_in(&s, QD_PATCOPY);
	solid(32, 0x00123456);
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_FILL && o.color == 0x123456);
	pat[255] = 0;
	CHECK(qd_plan(&in, &s).reason == QDR_PATTERN);
	/* the unused top byte does not make it a colour */
	solid(32, 0xff123456);
	CHECK(qd_plan(&in, &s).color == 0x123456);
}

static void test_invert(void)
{
	static const int depths[3] = {8, 16, 32};
	int k;
	for (k = 0; k < 3; k++) {
		struct qd_screen s = screen(depths[k]);
		struct qd_in in = fill_in(&s, QD_PATXOR);
		struct qd_op o;
		solid(s.depth, qd_invert_value(s.depth));
		o = qd_plan(&in, &s);
		CHECK(o.kind == QD_INVERT && o.w == 200 && o.h == 100);
		solid(s.depth, 0x01);		/* patXor with a colour: not an invert */
		CHECK(qd_plan(&in, &s).reason == QDR_PATTERN);
		/* a selection 2 bytes wide is cheaper for the CPU only below half the limit */
		solid(s.depth, qd_invert_value(s.depth));
		in.dst = R(10, 20, 10 + 128 * 8 / s.depth, 21);
		CHECK(qd_plan(&in, &s).kind == QD_INVERT);
		in.dst = R(10, 20, 10 + 120 * 8 / s.depth, 21);
		CHECK(qd_plan(&in, &s).reason == QDR_SMALL);
	}
}

static void test_copy(void)
{
	struct qd_screen s = screen(8);
	struct qd_in in = fill_in(&s, QD_SRCCOPY);
	struct qd_op o;
	/* ScrollRect up by 3 rows inside a window: overlapping */
	in.src = R(13, 20, 113, 220);
	in.dst = R(10, 20, 110, 220);
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_COPY && o.x == 120 && o.y == 60 && o.sx == 120 && o.sy == 63 && o.w == 200 && o.h == 100);

	/* clipped at the top: the source moves along */
	in.clip = R(30, 50, 300, 400);
	o = qd_plan(&in, &s);
	CHECK(o.kind == QD_COPY && o.x == 150 && o.y == 80 && o.sx == 150 && o.sy == 83 && o.w == 170 && o.h == 80);

	/* source from off-screen memory, or another bounds, or a stretch */
	in = fill_in(&s, QD_SRCCOPY);
	in.srcbase = 0x2000;
	CHECK(qd_plan(&in, &s).reason == QDR_SRC);
	in = fill_in(&s, QD_SRCCOPY);
	in.srcb = R(0, 0, 600, 800);
	CHECK(qd_plan(&in, &s).reason == QDR_SRC);
	in = fill_in(&s, QD_SRCCOPY);
	in.src = R(10, 20, 60, 220);
	CHECK(qd_plan(&in, &s).reason == QDR_SRC);

	/* colorize: other colours than black on white, or no port */
	in = fill_in(&s, QD_SRCCOPY);
	in.fg = 5;
	CHECK(qd_plan(&in, &s).reason == QDR_COLORS);
	in = fill_in(&s, QD_SRCCOPY);
	in.port_ok = 0;
	CHECK(qd_plan(&in, &s).reason == QDR_COLORS);
	/* a black and white GrafPort: the colour constants */
	in = fill_in(&s, QD_SRCCOPY);
	in.old_port = 1;
	in.fg = QD_BLACKCOLOR;
	in.bk = QD_WHITECOLOR;
	CHECK(qd_plan(&in, &s).kind == QD_COPY);
	in.fg = 205;			/* redColor */
	CHECK(qd_plan(&in, &s).reason == QDR_COLORS);
	in.fg = qd_black(8);		/* a pixel value means nothing there */
	in.bk = qd_white(8);
	CHECK(qd_plan(&in, &s).reason == QDR_COLORS);
	s = screen(16);
	in = fill_in(&s, QD_SRCCOPY);
	CHECK(qd_plan(&in, &s).kind == QD_COPY);
	in.bk = 0xffff;
	CHECK(qd_plan(&in, &s).reason == QDR_COLORS);

	/* a source above the screen */
	s = screen(8);
	in = fill_in(&s, QD_SRCCOPY);
	in.src = R(-60, 20, 40, 220);
	CHECK(qd_plan(&in, &s).reason == QDR_OUTSIDE);
}

static void test_bands(void)
{
	int b0 = -1, b1 = -1;
	CHECK(qd_band_range(0, 16, 600, &b0, &b1) && b0 == 0 && b1 == 0);
	CHECK(qd_band_range(15, 17, 600, &b0, &b1) && b0 == 0 && b1 == 1);
	CHECK(qd_band_range(-20, 5, 600, &b0, &b1) && b0 == 0 && b1 == 0);
	CHECK(qd_band_range(590, 900, 600, &b0, &b1) && b0 == 36 && b1 == 37);
	CHECK(!qd_band_range(600, 700, 600, &b0, &b1));
	CHECK(!qd_band_range(10, 10, 600, &b0, &b1));
}

int main(void)
{
	test_fill();
	test_depths();
	test_invert();
	test_copy();
	test_bands();
	printf("qdaccel_test: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
