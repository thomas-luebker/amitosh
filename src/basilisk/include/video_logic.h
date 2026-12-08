/*
 *  video_logic.h - pure video logic, no AmigaOS and no Mac memory access
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Kept a C subset (static inline, no C++ features) so tests/video_test.c can
 *  include it with the host C compiler. Depth codes are the same numbers as
 *  enum video_depth in video.h: 0 = 1 bit ... 5 = 32 bit.
 */
#ifndef VIDEO_LOGIC_H
#define VIDEO_LOGIC_H

#define VL_DEPTHS 6			/* 1, 2, 4, 8, 16, 32 bit */
#define VL_ALL_DEPTHS 0x3f		/* mask, bit n = depth code n */
#define VL_FIRST_APPLE_MODE 0x80

static inline unsigned vl_bits(unsigned depth)	/* bits per pixel of a depth code */
{
	return depth < VL_DEPTHS ? 1u << depth : 0;
}

/* Mac row bytes for a width and depth code, rounded up to a multiple of four:
   the presenter compares the frame buffer in longwords. Equal to the plain
   width * bits / 8 whenever that is already a multiple of four. */
static inline unsigned vl_bytes_per_row(unsigned width, unsigned depth)
{
	unsigned long bits = (unsigned long)width * vl_bits(depth);
	return (unsigned)(((bits + 31) / 32) * 4);
}

/* Bytes the Mac frame buffer needs for one depth ("height + 2" for safety,
   as the inherited drivers do) */
static inline unsigned long vl_frame_bytes(unsigned width, unsigned height, unsigned depth)
{
	return (unsigned long)vl_bytes_per_row(width, depth) * (height + 2);
}

/* The one buffer that serves every offered depth (its base address cannot
   change after boot, see docs/DESIGN.md "Colour depth switching") */
static inline unsigned long vl_fixed_buffer_bytes(unsigned width, unsigned height, unsigned depth_mask)
{
	unsigned long best = 0, n;
	unsigned d;
	for (d = 0; d < VL_DEPTHS; d++)
		if ((depth_mask & (1u << d)) && (n = vl_frame_bytes(width, height, d)) > best)
			best = n;
	return best;
}

/* The row bytes field of the slot ROM and of GetVideoParameters is 16 bit */
static inline int vl_rowbytes_fit(unsigned width, unsigned depth)
{
	return vl_bytes_per_row(width, depth) <= 0x3fff;
}

/* Which depths the Mac is offered.
   depthswitch off: exactly the boot depth (what ShapeShifter 3.11 and earlier
   did, and what Amitosh did until now). On: every depth whose row bytes fit
   the 14 bit rowBytes field of a PixMap. */
static inline unsigned vl_depth_mask(int depthswitch, unsigned boot_depth, unsigned width)
{
	unsigned mask = 0, d;
	if (boot_depth >= VL_DEPTHS)
		boot_depth = 0;
	if (!depthswitch)
		return 1u << boot_depth;
	for (d = 0; d < VL_DEPTHS; d++)
		if (vl_rowbytes_fit(width, d))
			mask |= 1u << d;
	return mask | (1u << boot_depth);
}

/* Assign Apple mode numbers ($80, $81, ...) to the depths in the mask.
   The boot depth gets $80: on a fresh PRAM Mac OS asks for the default mode
   $80 (documented in docs/shapeshifter/video.md section 3.5), so that is the
   depth it must find there. The others follow in ascending depth order.
   out[depth] = Apple mode or 0 if not offered. Returns the number of modes. */
static inline int vl_assign_apple_modes(unsigned depth_mask, unsigned boot_depth, unsigned out[VL_DEPTHS])
{
	unsigned d, next = VL_FIRST_APPLE_MODE;
	int n = 0;
	for (d = 0; d < VL_DEPTHS; d++)
		out[d] = 0;
	if (boot_depth < VL_DEPTHS && (depth_mask & (1u << boot_depth))) {
		out[boot_depth] = next++;
		n++;
	}
	for (d = 0; d < VL_DEPTHS; d++)
		if ((depth_mask & (1u << d)) && out[d] == 0) {
			out[d] = next++;
			n++;
		}
	return n;
}

/* Depth code for an Apple mode, or -1 */
static inline int vl_apple_mode_depth(const unsigned modes[VL_DEPTHS], unsigned apple_mode)
{
	unsigned d;
	for (d = 0; d < VL_DEPTHS; d++)
		if (modes[d] && modes[d] == apple_mode)
			return (int)d;
	return -1;
}

/* Unpack one row of a 1, 2 or 4 bit Mac pixel row (leftmost pixel in the high
   bits) into one colour index per byte. Returns 0 for any other depth. */
static inline int vl_unpack_row(const unsigned char *src, unsigned char *dst, unsigned width, unsigned depth)
{
	unsigned x, bits, mask;
	if (depth > 2)
		return 0;
	bits = 1u << depth;
	mask = (1u << bits) - 1;
	for (x = 0; x < width; x++) {
		unsigned bitpos = x * bits;
		unsigned byte = src[bitpos >> 3];
		unsigned shift = 8 - bits - (bitpos & 7);
		dst[x] = (unsigned char)((byte >> shift) & mask);
	}
	return 1;
}

/* The standard Mac colour table for 1, 2 and 4 bit, as a real video card has
   after a depth change (Mac index 0 is white, the last one black). rgb gets
   three bytes. Returns 0 for an index beyond the depth or for 8 bit and up. */
static inline int vl_default_clut(unsigned depth, unsigned index, unsigned char rgb[3])
{
	static const unsigned long std16[16] = {
		0xffffff, 0xfcf305, 0xff6403, 0xdd0806, 0xf20884, 0x4600a5, 0x0000d4, 0x02abea,
		0x1fb714, 0x006412, 0x562c05, 0x90713a, 0xc0c0c0, 0x808080, 0x404040, 0x000000
	};
	unsigned long c;
	if (depth > 2 || index >= (1u << vl_bits(depth)))
		return 0;
	if (depth == 2)
		c = std16[index];
	else {
		/* 1 and 2 bit: a plain white to black ramp */
		unsigned n = (1u << vl_bits(depth)) - 1;
		unsigned v = 255 - (255 * index) / n;
		c = ((unsigned long)v << 16) | (v << 8) | v;
	}
	rgb[0] = (unsigned char)(c >> 16);
	rgb[1] = (unsigned char)(c >> 8);
	rgb[2] = (unsigned char)c;
	return 1;
}

/* Resolution switching: the sizes the Mac is offered. The list is kept sorted
   by area (then width) without duplicates; sizes outside what the Mac and the
   presenter handle are ignored. Returns the new count. */
#define VL_MAX_SIZES 24
#define VL_MIN_WIDTH 512
#define VL_MIN_HEIGHT 384

struct vl_size { unsigned short w, h; };

static inline int vl_add_size(struct vl_size *list, int n, unsigned w, unsigned h)
{
	int i, k;
	unsigned long area = (unsigned long)w * h, a;
	if (w < VL_MIN_WIDTH || h < VL_MIN_HEIGHT || w > 1920 || h > 1200 || n >= VL_MAX_SIZES)
		return n;
	for (i = 0; i < n; i++) {
		if (list[i].w == w && list[i].h == h)
			return n;
		a = (unsigned long)list[i].w * list[i].h;
		if (a > area || (a == area && list[i].w > w))
			break;
	}
	for (k = n; k > i; k--)
		list[k] = list[k - 1];
	list[i].w = (unsigned short)w;
	list[i].h = (unsigned short)h;
	return n + 1;
}

/* The common Mac and RTG sizes, offered in a window when they fit */
static const struct vl_size vl_std_sizes[] = {
	{512, 384}, {640, 480}, {800, 600}, {832, 624}, {1024, 768}, {1152, 870},
	{1280, 720}, {1280, 1024}, {1600, 1200}, {1920, 1080}
};
#define VL_STD_SIZES ((int)(sizeof(vl_std_sizes) / sizeof(vl_std_sizes[0])))

/* A window larger than the room on the Workbench screen is replaced by the
   largest standard size that fits. Returns 0 (size untouched) if it fits
   already or if nothing fits. */
static inline int vl_clamp_window(unsigned *w, unsigned *h, unsigned room_w, unsigned room_h)
{
	int i, best = -1;
	if (*w <= room_w && *h <= room_h)
		return 0;
	for (i = 0; i < VL_STD_SIZES; i++)
		if (vl_std_sizes[i].w <= room_w && vl_std_sizes[i].h <= room_h)
			best = i;
	if (best < 0)
		return 0;
	*w = vl_std_sizes[best].w;
	*h = vl_std_sizes[best].h;
	return 1;
}

/* Is this cybergraphics.library the one from PrismRTG? Like ShapeShifter 3.24
   it looks for "Prism" anywhere in the library's IdString. */
static inline int vl_is_prism(const char *idstring)
{
	const char *p;
	if (!idstring)
		return 0;
	for (p = idstring; *p; p++)
		if (p[0] == 'P' && p[1] == 'r' && p[2] == 'i' && p[3] == 's' && p[4] == 'm')
			return 1;
	return 0;
}

/* Store num RGB triples as 0x00RRGGBB. Returns 1 if any entry changed. */
static inline int vl_set_palette(unsigned long *table, const unsigned char *rgb, int num)
{
	int i, changed = 0;
	for (i = 0; i < num && i < 256; i++) {
		unsigned long c = ((unsigned long)rgb[i*3] << 16) | ((unsigned long)rgb[i*3+1] << 8) | rgb[i*3+2];
		if (table[i] != c) {
			table[i] = c;
			changed = 1;
		}
	}
	return changed;
}

/* Does a colour window show the Mac's true colour? Only when the screen the
   window sits on (the Workbench screen in window mode) is itself 15, 16, 24 or
   32 bit. On a palette screen CyberGraphX approximates every pixel with the
   screen's pens. depth = bits per pixel of the screen bitmap. */
static inline int vl_screen_true_colour(unsigned screen_bits)
{
	return screen_bits >= 15;
}

#endif
