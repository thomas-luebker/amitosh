/*
 *  qdaccel.h - which QuickDraw BitBlt calls the graphics card can do
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Technique as in ShapeShifter's MacEmulQDAccel.asm (Christian Bauer, ISC,
 *  upstream/shapeshifter): Color QuickDraw calls its BitBlt bottleneck through
 *  the low memory vector $1A00 for a copy or a pattern fill whose clip region
 *  is one rectangle. The caller's frame (A6) holds the transfer mode, the
 *  expanded pattern and the clip rectangle; A2/A3 are the source and
 *  destination rectangles, A4/A5 the source and destination PixMaps.
 *
 *  This file decides from those values, without touching any hardware, what
 *  to do with one call: fill, invert or copy a rectangle of the screen with
 *  the card, do nothing (clipped away), or leave it to the Mac's own routine
 *  (with the reason, for the counters). Plain C, tested on the build host
 *  (tests/qdaccel_test.c).
 */
#ifndef QDACCEL_H
#define QDACCEL_H

/* Offsets in the frame of BitBlt's caller (A6) */
#define QD_F_MODE	(-152)	/* word: transfer mode */
#define QD_F_PATFLAG	(-142)	/* word: not 0 = not a plain pattern (ShapeShifter falls back too) */
#define QD_F_PATPTR	(-136)	/* long: the pattern, expanded to the depth */
#define QD_F_CLIP	(-116)	/* rect (top, left, bottom, right), local: the clip rectangle */

/* GrafPort colour constants (ForeColor/BackColor) */
#define QD_BLACKCOLOR	33
#define QD_WHITECOLOR	30

/* Transfer modes handled */
#define QD_SRCCOPY	0
#define QD_PATCOPY	8
#define QD_PATXOR	10

struct qd_rect { short top, left, bottom, right; };

/* What the Mac passed (all values already read from its memory) */
struct qd_in {
	int mode;
	int patflag;
	const unsigned char *pat;	/* the expanded pattern (NULL: none) */
	struct qd_rect dst, src, clip;	/* A3, A2, the frame's clip rectangle */
	unsigned long dstbase, srcbase;	/* PixMap baseAddr */
	unsigned dst_rb, src_rb;	/* PixMap rowBytes, flag bits masked off */
	struct qd_rect dstb, srcb;	/* PixMap bounds */
	int port_ok;			/* fg, bk read from thePort */
	int old_port;			/* thePort is a (black and white) GrafPort, not a CGrafPort */
	unsigned long fg, bk;		/* thePort's fgColor, bkColor: pixel values (CGrafPort) or
					   the classic colour constants (GrafPort: blackColor 33, whiteColor 30) */
};

/* The screen the card draws into: the Mac's frame buffer */
struct qd_screen {
	unsigned long base;
	unsigned rb;
	int w, h;
	int depth;			/* 8, 16 (the Mac's xRGB 1-5-5-5) or 32 (xRGB) */
	unsigned min_bytes;		/* smaller fills are left to the Mac (copies, inverts: half) */
};

enum { QD_FALLBACK, QD_EMPTY, QD_FILL, QD_INVERT, QD_COPY };

enum {
	QDR_NONE,
	QDR_MODE,		/* transfer mode not handled */
	QDR_NOTSCREEN,		/* destination is not the screen */
	QDR_SRC,		/* copy: source not the screen, or other bounds or size */
	QDR_PATFLAG,		/* pattern with the frame's flag set */
	QDR_PATTERN,		/* not a solid colour (fill) or not all ones (invert) */
	QDR_COLORS,		/* copy with a foreground/background other than black/white (colorize) */
	QDR_SMALL,		/* cheaper for the CPU */
	QDR_OUTSIDE,		/* would reach outside the screen */
	QDR_COUNT
};

static const char *const qd_reason_names[QDR_COUNT] = {
	"-", "mode", "dst", "src", "patflag", "pattern", "colors", "small", "outside"
};

struct qd_op {
	int kind;
	int reason;			/* QD_FALLBACK: why */
	int x, y, w, h;			/* destination on the screen */
	int sx, sy;			/* QD_COPY: source on the screen */
	unsigned long color;		/* QD_FILL: 8 bit index or 0x00RRGGBB */
};

/* Bytes of the expanded pattern: eight rows of eight pixels */
static inline unsigned qd_pat_bytes(int depth)
{
	return 8u * (unsigned)depth;
}

static inline unsigned long qd_be32(const unsigned char *p)
{
	return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3];
}

/* The pattern as one pixel value, if every pixel of it is the same. 1 = solid */
static inline int qd_solid(const unsigned char *pat, int depth, unsigned long *pixel)
{
	const unsigned n = qd_pat_bytes(depth), step = (unsigned)depth / 8;
	unsigned i, k;
	for (i = step; i < n; i += step)
		for (k = 0; k < step; k++)
			if (pat[i + k] != pat[k])
				return 0;
	if (depth == 8)
		*pixel = pat[0];
	else if (depth == 16)
		*pixel = ((unsigned long)pat[0] << 8 | pat[1]) & 0x7fff;
	else
		*pixel = qd_be32(pat) & 0x00ffffff;
	return 1;
}

/* Pixel value XORed by an invert: all colour bits */
static inline unsigned long qd_invert_value(int depth)
{
	return depth == 8 ? 0xff : depth == 16 ? 0x7fff : 0x00ffffff;
}

/* Black and white as Mac pixel values (8 bit: the standard colour table) */
static inline unsigned long qd_black(int depth) { return depth == 8 ? 0xff : 0; }
static inline unsigned long qd_white(int depth) { return depth == 8 ? 0 : qd_invert_value(depth); }

/* The Mac's 1-5-5-5 pixel as 0x00RRGGBB (5 bits widened, as the Mac's DAC table does) */
static inline unsigned long qd_rgb15_to_rgb(unsigned long p)
{
	unsigned long r = (p >> 10) & 31, g = (p >> 5) & 31, b = p & 31;
	r = (r << 3) | (r >> 2);
	g = (g << 3) | (g >> 2);
	b = (b << 3) | (b >> 2);
	return (r << 16) | (g << 8) | b;
}

static inline int qd_max(int a, int b) { return a > b ? a : b; }
static inline int qd_min(int a, int b) { return a < b ? a : b; }

static inline struct qd_op qd_fallback(int reason)
{
	struct qd_op o;
	o.kind = QD_FALLBACK;
	o.reason = reason;
	o.x = o.y = o.w = o.h = o.sx = o.sy = 0;
	o.color = 0;
	return o;
}

static inline struct qd_op qd_plan(const struct qd_in *in, const struct qd_screen *scr)
{
	struct qd_op o = qd_fallback(QDR_NONE);
	const unsigned bpp = (unsigned)scr->depth / 8;
	unsigned long pixel = 0;
	int l, t, r, b;
	unsigned long bytes;

	if (in->mode != QD_SRCCOPY && in->mode != QD_PATCOPY && in->mode != QD_PATXOR)
		return qd_fallback(QDR_MODE);
	if (!scr->base || in->dstbase != scr->base || in->dst_rb != scr->rb)
		return qd_fallback(QDR_NOTSCREEN);

	if (in->mode == QD_SRCCOPY) {
		if (in->srcbase != scr->base || in->src_rb != scr->rb
				|| in->srcb.top != in->dstb.top || in->srcb.left != in->dstb.left
				|| in->src.right - in->src.left != in->dst.right - in->dst.left
				|| in->src.bottom - in->src.top != in->dst.bottom - in->dst.top)
			return qd_fallback(QDR_SRC);
		if (!in->port_ok)
			return qd_fallback(QDR_COLORS);
		if (in->old_port ? in->fg != QD_BLACKCOLOR || in->bk != QD_WHITECOLOR
				: in->fg != qd_black(scr->depth) || in->bk != qd_white(scr->depth))
			return qd_fallback(QDR_COLORS);
	} else {
		if (in->patflag)
			return qd_fallback(QDR_PATFLAG);
		if (!in->pat || !qd_solid(in->pat, scr->depth, &pixel))
			return qd_fallback(QDR_PATTERN);
		if (in->mode == QD_PATXOR && pixel != qd_invert_value(scr->depth))
			return qd_fallback(QDR_PATTERN);
	}

	/* the destination, clipped, local */
	l = qd_max(in->dst.left, in->clip.left);
	t = qd_max(in->dst.top, in->clip.top);
	r = qd_min(in->dst.right, in->clip.right);
	b = qd_min(in->dst.bottom, in->clip.bottom);
	if (r <= l || b <= t) {
		o.kind = QD_EMPTY;
		return o;
	}
	o.x = l - in->dstb.left;
	o.y = t - in->dstb.top;
	o.w = r - l;
	o.h = b - t;
	if (o.x < 0 || o.y < 0 || o.x + o.w > scr->w || o.y + o.h > scr->h)
		return qd_fallback(QDR_OUTSIDE);

	bytes = (unsigned long)o.w * (unsigned long)o.h * bpp;
	if (in->mode == QD_SRCCOPY) {
		o.sx = in->src.left + (l - in->dst.left) - in->srcb.left;
		o.sy = in->src.top + (t - in->dst.top) - in->srcb.top;
		if (o.sx < 0 || o.sy < 0 || o.sx + o.w > scr->w || o.sy + o.h > scr->h)
			return qd_fallback(QDR_OUTSIDE);
		if (bytes < scr->min_bytes / 2)
			return qd_fallback(QDR_SMALL);
		o.kind = QD_COPY;
	} else if (in->mode == QD_PATXOR) {
		if (bytes < scr->min_bytes / 2)
			return qd_fallback(QDR_SMALL);
		o.kind = QD_INVERT;
	} else {
		if (bytes < scr->min_bytes)
			return qd_fallback(QDR_SMALL);
		o.kind = QD_FILL;
		o.color = scr->depth == 16 ? qd_rgb15_to_rgb(pixel) : pixel;
	}
	return o;
}

/* Rows y0..y1-1 of the frame as 16-row bands b0..b1 (inclusive), clamped to
   the frame height. 0 = no row of the frame */
static inline int qd_band_range(int y0, int y1, int height, int *b0, int *b1)
{
	if (y0 < 0)
		y0 = 0;
	if (y1 > height)
		y1 = height;
	if (y1 <= y0)
		return 0;
	*b0 = y0 >> 4;
	*b1 = (y1 - 1) >> 4;
	return 1;
}

#endif
