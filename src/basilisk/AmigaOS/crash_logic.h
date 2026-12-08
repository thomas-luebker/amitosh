/*
 *  crash_logic.h - size rules of the crash report (PROGDIR:Amitosh.crash)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  No system calls: used by main_amiga.cpp (crash_report) and by
 *  tests/crash_test.c.
 *
 *  Why this exists: a crash on FS-UAE left a 1.4 GB Amitosh.crash. Whatever
 *  the reason (the report is written from the trap handler, on the Mac's
 *  stack, with the machine in an unknown state), the file must never grow
 *  past a hard limit, and must not fill the disk the user boots from. Every
 *  byte goes through crash_take(), which hands out at most what is left of a
 *  budget fixed before the file is opened; a short or failed Write() stops
 *  all further writing. Memory is dumped only inside ranges we know are
 *  readable (Mac RAM, Mac ROM, the Mac low memory), and only a bounded window.
 */
#ifndef CRASH_LOGIC_H
#define CRASH_LOGIC_H

#define CRASH_MAX_BYTES (2UL * 1024 * 1024)	/* never more than this, whatever happens */
#define CRASH_UNKNOWN_BYTES (256UL * 1024)	/* budget when the free space cannot be read */
#define CRASH_DISK_RESERVE (512UL * 1024)	/* leave at least this much free on the volume */
#define CRASH_ESSENTIAL_BYTES 2048UL		/* header and registers: written even on a nearly full disk */
#define CRASH_FREE_UNKNOWN (~0ULL)

/* Sections (bytes of memory dumped; the text is about 3.3 times as long) */
#define CRASH_CODE_BEFORE 512UL
#define CRASH_CODE_AFTER 512UL
#define CRASH_STACK_BYTES 2048UL
#define CRASH_AREG_BYTES 64UL
#define CRASH_LOG_TAIL (64UL * 1024)

struct crash_out {
	unsigned long budget;	/* bytes this file may have */
	unsigned long written;	/* bytes written so far */
	int failed;				/* a Write() failed or was short: write nothing more */
	int truncated;			/* the budget ran out */
};

/* Free bytes of a volume from Info(): blocks not used times block size (64 bit: big volumes) */
static inline unsigned long long crash_free_bytes(unsigned long blocks, unsigned long used, unsigned long bytes_per_block)
{
	if (used >= blocks)
		return 0;
	return (unsigned long long)(blocks - used) * bytes_per_block;
}

/* How many bytes the report may have, given the free space of its volume */
static inline unsigned long crash_budget(unsigned long long free_bytes)
{
	if (free_bytes == CRASH_FREE_UNKNOWN)
		return CRASH_UNKNOWN_BYTES;
	if (free_bytes >= CRASH_DISK_RESERVE + CRASH_ESSENTIAL_BYTES) {
		unsigned long long avail = free_bytes - CRASH_DISK_RESERVE;
		return avail < CRASH_MAX_BYTES ? (unsigned long)avail : CRASH_MAX_BYTES;
	}
	/* Nearly full: the header only, and only if it leaves as much again free */
	if (free_bytes >= 2 * CRASH_ESSENTIAL_BYTES)
		return CRASH_ESSENTIAL_BYTES;
	return 0;
}

static inline void crash_out_init(struct crash_out *o, unsigned long budget)
{
	o->budget = budget > CRASH_MAX_BYTES ? CRASH_MAX_BYTES : budget;
	o->written = 0;
	o->failed = 0;
	o->truncated = 0;
}

/* How many of the next `want` bytes may be written (0: stop) */
static inline unsigned long crash_take(struct crash_out *o, unsigned long want)
{
	unsigned long left;
	if (o->failed || o->written >= o->budget)
		return 0;
	left = o->budget - o->written;
	if (want > left) {
		o->truncated = 1;
		return left;
	}
	return want;
}

/* Result of Write(): `asked` bytes were given, `got` came back (-1 on error) */
static inline void crash_wrote(struct crash_out *o, unsigned long asked, long got)
{
	if (got < 0 || (unsigned long)got != asked) {
		o->failed = 1;
		if (got > 0)
			o->written += (unsigned long)got;
		return;
	}
	o->written += asked;
}

/*
 *  Memory window around `center` inside the readable range [lo, lo + size):
 *  `before` bytes below, `after` bytes from it. Start and length are long-word
 *  aligned and stay inside the range. Returns 0 if center is outside it.
 */
static inline int crash_window(unsigned long center, unsigned long before, unsigned long after,
	unsigned long lo, unsigned long size, unsigned long *start, unsigned long *len)
{
	unsigned long hi = lo + size, s, e;
	if (size == 0 || hi < lo || center < lo || center >= hi)
		return 0;
	s = center - lo > before ? center - before : lo;
	e = hi - center > after ? center + after : hi;
	s = (s + 3) & ~3UL;
	e &= ~3UL;
	if (s < lo || e <= s)
		return 0;
	*start = s;
	*len = e - s;
	return 1;
}

/* One dump line: "aaaaaaaa: xxxxxxxx xxxxxxxx xxxxxxxx xxxxxxxx\n" for up to 16 bytes (n a multiple of 4). Returns its length. */
static inline int crash_hexline(char *out, unsigned long addr, const unsigned char *p, int n)
{
	static const char hex[] = "0123456789abcdef";
	int k = 0, i, sh;
	for (sh = 28; sh >= 0; sh -= 4)
		out[k++] = hex[(addr >> sh) & 15];
	out[k++] = ':';
	for (i = 0; i < n; i++) {
		if ((i & 3) == 0)
			out[k++] = ' ';
		out[k++] = hex[p[i] >> 4];
		out[k++] = hex[p[i] & 15];
	}
	out[k++] = '\n';
	return k;
}
#define CRASH_HEXLINE_MAX (8 + 1 + 4 * 9 + 1)

#endif
