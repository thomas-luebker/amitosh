/*
 *  video_direct.h - pure logic of the "directvideo" paths: change detection,
 *  conversion into card pixel formats, row byte rules
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *  The idea (compare with a copy, convert only what changed, straight into
 *  card memory) is ShapeShifter's (MacEmulVideo.asm, (C) Christian Bauer);
 *  no code is copied.
 *
 *  A C subset for tests/video_direct_test.c. Pixel values are meant as the
 *  68k reads and writes them (big endian words and longs); the code works on
 *  values, so the host test gives the same numbers.
 */
#ifndef VIDEO_DIRECT_H
#define VIDEO_DIRECT_H

typedef unsigned char vd_u8;
typedef unsigned short vd_u16;
typedef unsigned int vd_u32;	/* 32 bit on the host and with amiga-gcc */

/* Card pixel formats we can write. All 16 bit formats come first. "PC" =
   the two bytes swapped. */
enum {
	VD_NONE = 0,
	VD_RGB15, VD_BGR15, VD_RGB15PC, VD_BGR15PC,
	VD_RGB16, VD_BGR16, VD_RGB16PC, VD_BGR16PC,
	VD_ARGB32, VD_BGRA32, VD_RGBA32,
	VD_FORMATS
};

static inline unsigned vd_bytes(int fmt)
{
	return fmt <= VD_NONE || fmt >= VD_FORMATS ? 0 : fmt < VD_ARGB32 ? 2 : 4;
}

/* May the Mac be told the card's row bytes? QuickDraw wants them even and
   below $4000. */
static inline int vd_pitch_ok(unsigned long pitch, unsigned width, unsigned bytes_per_pixel)
{
	return pitch >= (unsigned long)width * bytes_per_pixel && pitch <= 0x3ffe && !(pitch & 1);
}


/*
 *  Change detection
 */

/* Compare one row with its copy. If it differs, update the copy and widen
   the byte range [*lo, *hi) by the differing part (in steps of four bytes,
   never past n). Start with *lo = n, *hi = 0. Returns 1 if it differed. */
static inline int vd_row_diff(const vd_u8 *cur, vd_u8 *old, unsigned n, unsigned *lo, unsigned *hi)
{
	const vd_u32 *a = (const vd_u32 *)cur;
	vd_u32 *b = (vd_u32 *)old;
	unsigned longs = n >> 2, first = 0, end, i;
	int tail = 0;

	for (i = longs << 2; i < n; i++)
		if (cur[i] != old[i]) {
			old[i] = cur[i];
			tail = 1;
		}
	while (first < longs && a[first] == b[first])
		first++;
	if (first == longs) {
		if (!tail)
			return 0;
		end = n;
	} else {
		end = longs;
		/* the bound matters: the Mac may be writing while we look */
		while (end > first + 1 && a[end - 1] == b[end - 1])
			end--;
		for (i = first; i < end; i++)
			b[i] = a[i];
		end = tail ? n : end << 2;
	}
	if ((first << 2) < *lo)
		*lo = first << 2;
	if (end > *hi)
		*hi = end;
	return 1;
}

/* Are n longs the same? Eight at a time with post-increment: amiga-gcc makes
   "cmpm.l (a0)+,(a1)+; bne" of each, two instructions a long. */
static inline int vd_same(const vd_u32 *a, const vd_u32 *b, unsigned n)
{
	while (n >= 8) {
		if (*a++ != *b++) return 0;
		if (*a++ != *b++) return 0;
		if (*a++ != *b++) return 0;
		if (*a++ != *b++) return 0;
		if (*a++ != *b++) return 0;
		if (*a++ != *b++) return 0;
		if (*a++ != *b++) return 0;
		if (*a++ != *b++) return 0;
		n -= 8;
	}
	while (n) {
		if (*a++ != *b++) return 0;
		n--;
	}
	return 1;
}

/* Are n bytes the same? Longs first (both pointers equally aligned), then the rest */
static inline int vd_same_bytes(const vd_u8 *a, const vd_u8 *b, unsigned n)
{
	unsigned i;
	if (!vd_same((const vd_u32 *)a, (const vd_u32 *)b, n >> 2))
		return 0;
	for (i = n & ~3u; i < n; i++)
		if (a[i] != b[i])
			return 0;
	return 1;
}

/* Bytes [*b0, *b1) of a row that hold pixels [x0, x1) at 1 << depth_log2 bits
   a pixel, widened to whole longs and clipped to "limit" (a multiple of 4) */
static inline void vd_byte_span(unsigned x0, unsigned x1, unsigned depth_log2, unsigned limit,
	unsigned *b0, unsigned *b1)
{
	const unsigned bits = 1u << depth_log2;
	unsigned lo = (unsigned)(((unsigned long)x0 * bits) >> 3) & ~3u;
	unsigned hi = (unsigned)((((unsigned long)x1 * bits + 7) >> 3) + 3) & ~3u;
	if (hi > limit)
		hi = limit;
	if (lo > hi)
		lo = hi;
	*b0 = lo;
	*b1 = hi;
}

/* Cheap look at a band of rows: only every fourth row, starting at row
   "phase" (0..3). Over four frames every row is looked at once. */
#define VD_PHASES 4
static inline int vd_band_probe(const vd_u8 *cur, const vd_u8 *old, unsigned rb, unsigned bytes,
	unsigned rows, unsigned phase)
{
	unsigned r, i;
	for (r = phase; r < rows; r += VD_PHASES) {
		const vd_u32 *a = (const vd_u32 *)(cur + (unsigned long)r * rb);
		const vd_u32 *b = (const vd_u32 *)(old + (unsigned long)r * rb);
		for (i = 0; i < bytes >> 2; i++)
			if (a[i] != b[i])
				return 1;
		for (i = bytes & ~3u; i < bytes; i++)
			if (((const vd_u8 *)a)[i] != ((const vd_u8 *)b)[i])
				return 1;
	}
	return 0;
}


/*
 *  Conversion
 */

static inline vd_u32 vd_swap_bytes16(vd_u32 v)	/* both 16 bit halves */
{
	return ((v & 0x00ff00ffu) << 8) | ((v >> 8) & 0x00ff00ffu);
}

static inline vd_u32 vd_swap_rb555(vd_u32 v)
{
	return ((v >> 10) & 0x001f001fu) | (v & 0x03e003e0u) | ((v & 0x001f001fu) << 10);
}

static inline vd_u32 vd_555_to_565(vd_u32 v)
{
	return ((v << 1) & 0xffc0ffc0u) | ((v >> 4) & 0x00200020u) | (v & 0x001f001fu);
}

static inline vd_u32 vd_bswap32(vd_u32 v)
{
#if defined(__mc68000__)
	__asm__("rol.w #8,%0\n\tswap %0\n\trol.w #8,%0" : "=d" (v) : "0" (v));
	return v;
#else
	return (v >> 24) | ((v >> 8) & 0xff00u) | ((v << 8) & 0xff0000u) | (v << 24);
#endif
}

/* One 0x00RRGGBB colour in the card's format (the value of one pixel) */
static inline vd_u32 vd_pack888(int fmt, vd_u32 c)
{
	vd_u32 r = (c >> 16) & 0xff, g = (c >> 8) & 0xff, b = c & 0xff, v;
	switch (fmt) {
		case VD_ARGB32: return c;
		case VD_BGRA32: return vd_bswap32(c);
		case VD_RGBA32: return c << 8;
		case VD_BGR15: case VD_BGR15PC: case VD_BGR16: case VD_BGR16PC:
			v = r; r = b; b = v;
			break;
	}
	if (fmt == VD_RGB16 || fmt == VD_BGR16 || fmt == VD_RGB16PC || fmt == VD_BGR16PC)
		v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
	else
		v = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
	if (fmt == VD_RGB15PC || fmt == VD_BGR15PC || fmt == VD_RGB16PC || fmt == VD_BGR16PC)
		v = vd_swap_bytes16(v);
	return v;
}

/* A row of Mac 16 bit pixels (xRGB1555). tab15 (15 bit -> 0x00RRGGBB) is
   used for the 32 bit formats only. 16 bit formats go two pixels at a time. */
static inline void vd_row_555(int fmt, const vd_u16 *src, void *dst, unsigned n, const vd_u32 *tab15)
{
	unsigned i, pairs = n >> 1;
	const vd_u32 *s = (const vd_u32 *)src;
	vd_u32 *d = (vd_u32 *)dst;

#define VD_PAIRS(expr) do { \
		for (i = 0; i < pairs; i++) { vd_u32 v = s[i]; d[i] = (expr); } \
		if (n & 1) { vd_u32 v = src[n - 1]; ((vd_u16 *)dst)[n - 1] = (vd_u16)(expr); } \
	} while (0)
	switch (fmt) {
		case VD_RGB15:   VD_PAIRS(v & 0x7fff7fffu); break;
		case VD_BGR15:   VD_PAIRS(vd_swap_rb555(v)); break;
		case VD_RGB15PC: VD_PAIRS(vd_swap_bytes16(v & 0x7fff7fffu)); break;
		case VD_BGR15PC: VD_PAIRS(vd_swap_bytes16(vd_swap_rb555(v))); break;
		case VD_RGB16:   VD_PAIRS(vd_555_to_565(v)); break;
		case VD_BGR16:   VD_PAIRS(vd_555_to_565(vd_swap_rb555(v))); break;
		case VD_RGB16PC: VD_PAIRS(vd_swap_bytes16(vd_555_to_565(v))); break;
		case VD_BGR16PC: VD_PAIRS(vd_swap_bytes16(vd_555_to_565(vd_swap_rb555(v)))); break;
		case VD_ARGB32:  for (i = 0; i < n; i++) d[i] = tab15[src[i] & 0x7fff]; break;
		case VD_BGRA32:  for (i = 0; i < n; i++) d[i] = vd_bswap32(tab15[src[i] & 0x7fff]); break;
		case VD_RGBA32:  for (i = 0; i < n; i++) d[i] = tab15[src[i] & 0x7fff] << 8; break;
	}
#undef VD_PAIRS
}

/* A row of Mac 32 bit pixels (xRGB8888) */
static inline void vd_row_888(int fmt, const vd_u32 *src, void *dst, unsigned n)
{
	unsigned i;
	vd_u32 *d = (vd_u32 *)dst;
	switch (fmt) {
		case VD_ARGB32: for (i = 0; i < n; i++) d[i] = src[i]; break;
		case VD_BGRA32: for (i = 0; i < n; i++) d[i] = vd_bswap32(src[i]); break;
		case VD_RGBA32: for (i = 0; i < n; i++) d[i] = src[i] << 8; break;
		default:
			for (i = 0; i < n; i++)
				((vd_u16 *)dst)[i] = (vd_u16)vd_pack888(fmt, src[i]);
			break;
	}
}

/* A row of colour indexes, one per byte. lut[] holds vd_pack888() of the
   palette. */
static inline void vd_row_index(int fmt, const vd_u8 *src, void *dst, unsigned n, const vd_u32 *lut)
{
	unsigned i;
	if (vd_bytes(fmt) == 4)
		for (i = 0; i < n; i++)
			((vd_u32 *)dst)[i] = lut[src[i]];
	else
		for (i = 0; i < n; i++)
			((vd_u16 *)dst)[i] = (vd_u16)lut[src[i]];
}

#endif
