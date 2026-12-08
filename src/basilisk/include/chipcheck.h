/*
 *  chipcheck.h - is a free list of the Amiga's allocator still sound? (host-testable)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  With the PrepareEmul reservation the Chip memory header sits at $2000, right
 *  behind the Mac's low memory. Used to find out whether something writes over
 *  it or over the free list. The caller holds Forbid().
 */
#ifndef CHIPCHECK_H
#define CHIPCHECK_H

struct cc_chunk {		/* layout of struct MemChunk */
	struct cc_chunk *next;
	unsigned long bytes;
};

/* 0 = sound, 1 = a chunk pointer is outside the region, odd or not ascending,
   2 = a chunk's size is impossible, 3 = the sizes do not add up to free */
static inline int cc_check(const struct cc_chunk *first, const char *lower, const char *upper, unsigned long free)
{
	const struct cc_chunk *c;
	const char *end = lower;
	unsigned long sum = 0;
	for (c = first; c; c = c->next) {
		const char *p = (const char *)c;
		if (p < end || p > upper - sizeof(*c) || ((unsigned long)p & 7))
			return 1;
		if (c->bytes < sizeof(*c) || c->bytes > (unsigned long)(upper - p))
			return 2;
		sum += c->bytes;
		end = p + c->bytes;
	}
	return sum == free ? 0 : 3;
}

#endif
