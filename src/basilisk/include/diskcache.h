/*
 *  diskcache.h - a small read cache for disk image files (pref diskcache)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Why: the Mac reads its boot disk in 512 byte pieces (7.5.5 boot: 2381
 *  reads, 1978 of them 512 bytes, 1026 of them right after the previous one).
 *  Every read is a DOS packet to the file system, so the boot spent 1.85 ms
 *  per read on the FS-UAE guest (23-25 % of the boot) and about 3.5 ms per
 *  read on the A4000. Reading whole aligned chunks and keeping the most recent
 *  ones turns those 2381 reads into a few hundred.
 *
 *  Plain C, no OS calls: the caller passes the function that really reads.
 *  Coherence: writes go straight to the file and drop the chunks they touch;
 *  dc_forget() drops a file's chunks (close, eject). Reads larger than two
 *  chunks bypass the cache (they are cheap per byte already).
 */

#ifndef DISKCACHE_H
#define DISKCACHE_H

#include <string.h>

// 2 KB, measured on the A4000 (IDE, 2.4 MB/s, 0.9 ms per call): a boot of 7.5.5 makes
// 2471 reads of 3.8 MB, 2061 of them of 512 bytes, 677 of them repeats. With 16 KB
// chunks the cache fetched 8.5 MB and the boot took a second longer than without;
// replaying the trace, 1 to 2 KB chunks cost the least.
#define DC_CHUNK 2048UL			// bytes per chunk, a power of two
#define DC_WAYS 4				// slots a chunk may sit in (the search is this long)

typedef unsigned long long dc_off;
// Read len bytes at off from the file "owner" into buf; returns the bytes read (0 on error)
typedef unsigned long (*dc_read_fn)(void *owner, void *buf, dc_off off, unsigned long len);

struct dc_slot {
	void *owner;			// NULL = empty
	dc_off chunk;			// chunk number (offset / DC_CHUNK)
	unsigned long valid;	// bytes of the chunk that were read (less at the end of the file)
	unsigned long used;		// LRU clock
	unsigned char *data;	// DC_CHUNK bytes
};

struct dc_cache {
	struct dc_slot *slot;
	int n;
	unsigned long clock;
	unsigned long hits, misses, bypass, fills;	// statistics: chunk hits/misses, bypassed reads, chunk reads
};

// The slots a chunk may sit in: DC_WAYS in a row, chosen by the chunk number
static inline struct dc_slot *dc_set(struct dc_cache *c, void *owner, dc_off chunk, int *ways)
{
	if (c->n < 2 * DC_WAYS) {
		*ways = c->n;
		return &c->slot[0];
	}
	const unsigned long sets = (unsigned long)c->n / DC_WAYS;
	const unsigned long h = (unsigned long)chunk + ((unsigned long)owner >> 4) * 31UL;
	*ways = DC_WAYS;
	return &c->slot[(h % sets) * DC_WAYS];
}

static inline struct dc_slot *dc_find(struct dc_cache *c, void *owner, dc_off chunk)
{
	int ways;
	struct dc_slot *s = dc_set(c, owner, chunk, &ways);
	for (int i = 0; i < ways; i++)
		if (s[i].owner == owner && s[i].chunk == chunk)
			return &s[i];
	return NULL;
}

static inline struct dc_slot *dc_victim(struct dc_cache *c, void *owner, dc_off chunk)
{
	int ways;
	struct dc_slot *s = dc_set(c, owner, chunk, &ways);
	struct dc_slot *best = &s[0];
	for (int i = 0; i < ways; i++) {
		if (!s[i].owner)
			return &s[i];
		if (s[i].used < best->used)
			best = &s[i];
	}
	return best;
}

// size: bytes in the file (the image's logical size). Returns the bytes read,
// as the direct read would have.
static inline unsigned long dc_read(struct dc_cache *c, void *owner, dc_read_fn fn, void *buf, dc_off off,
	unsigned long len, dc_off size)
{
	if (!c->n || len > 4 * DC_CHUNK || off >= size) {
		c->bypass++;
		return fn(owner, buf, off, len);
	}
	if (len > size - off)
		len = (unsigned long)(size - off);
	unsigned long done = 0;
	while (done < len) {
		const dc_off pos = off + done;
		const dc_off chunk = pos / DC_CHUNK;
		const unsigned long in = (unsigned long)(pos % DC_CHUNK);
		struct dc_slot *s = dc_find(c, owner, chunk);
		if (s)
			c->hits++;
		else {
			c->misses++;
			s = dc_victim(c, owner, chunk);
			s->owner = NULL;
			const dc_off start = chunk * DC_CHUNK;
			unsigned long want = DC_CHUNK;
			if (want > size - start)
				want = (unsigned long)(size - start);
			c->fills++;
			const unsigned long got = fn(owner, s->data, start, want);
			if (got <= in)		// error or short: let the direct read decide
				return done + fn(owner, (unsigned char *)buf + done, pos, len - done);
			s->owner = owner;
			s->chunk = chunk;
			s->valid = got;
		}
		s->used = ++c->clock;
		if (s->valid <= in)		// cached short chunk: the file ends here
			break;
		unsigned long n = s->valid - in;
		if (n > len - done)
			n = len - done;
		memcpy((unsigned char *)buf + done, s->data + in, n);
		done += n;
		if (s->valid < DC_CHUNK && done < len)	// end of the file inside this chunk
			break;
	}
	return done;
}

// After a write of len bytes at off: drop the chunks it touched
static inline void dc_written(struct dc_cache *c, void *owner, dc_off off, unsigned long len)
{
	if (!len)
		return;
	const dc_off first = off / DC_CHUNK, last = (off + len - 1) / DC_CHUNK;
	for (int i = 0; i < c->n; i++)
		if (c->slot[i].owner == owner && c->slot[i].chunk >= first && c->slot[i].chunk <= last)
			c->slot[i].owner = NULL;
}

// The file is closed, ejected or replaced (owner NULL: everything)
static inline void dc_forget(struct dc_cache *c, void *owner)
{
	for (int i = 0; i < c->n; i++)
		if (!owner || c->slot[i].owner == owner)
			c->slot[i].owner = NULL;
}

#endif
