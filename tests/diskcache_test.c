/*
 *  Host test for src/basilisk/include/diskcache.h: the read cache returns what
 *  the file holds, after writes too, and saves reads for the boot's pattern.
 *      cc -Wall -o /tmp/dc tests/diskcache_test.c && /tmp/dc
 */
#include <stdio.h>
#include <stdlib.h>
#include "../src/basilisk/include/diskcache.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define FSIZE (3 * 1024 * 1024 + 777)	/* does not end on a chunk */
static unsigned char file[FSIZE];
static unsigned long freads, fail_at = ~0UL;

static unsigned long rd(void *owner, void *buf, dc_off off, unsigned long len)
{
	(void)owner;
	freads++;
	if (freads == fail_at)
		return 0;
	if (off >= FSIZE)
		return 0;
	if (len > FSIZE - off)
		len = FSIZE - off;
	memcpy(buf, file + off, len);
	return len;
}

static void wr(struct dc_cache *c, dc_off off, unsigned long len)
{
	for (unsigned long i = 0; i < len && off + i < FSIZE; i++)
		file[off + i] = (unsigned char)rand();
	dc_written(c, file, off, len);
}

static struct dc_cache make(int n)
{
	struct dc_cache c;
	memset(&c, 0, sizeof(c));
	c.n = n;
	c.slot = calloc(n, sizeof(struct dc_slot));
	for (int i = 0; i < n; i++)
		c.slot[i].data = malloc(DC_CHUNK);
	return c;
}

int main(void)
{
	static unsigned char a[3 * DC_CHUNK], b[3 * DC_CHUNK];
	for (unsigned long i = 0; i < FSIZE; i++)
		file[i] = (unsigned char)(i * 7 + (i >> 9));
	struct dc_cache c = make(16);

	/* random reads and writes: always the file's bytes */
	srand(1);
	for (int k = 0; k < 20000; k++) {
		dc_off off = (dc_off)rand() % (FSIZE + 1000);
		unsigned long len = (rand() % 4) ? 512 * (1 + rand() % 8) : 1 + rand() % (3 * DC_CHUNK);
		if (rand() % 10 == 0) { wr(&c, off, len > 4096 ? 4096 : len); continue; }
		memset(a, 0xAA, sizeof(a));
		memset(b, 0x55, sizeof(b));
		unsigned long got = dc_read(&c, file, rd, a, off, len, FSIZE);
		unsigned long want = rd(file, b, off, len);
		CHECK(got == want);
		if (got == want && memcmp(a, b, got)) { CHECK(!"same bytes"); break; }
	}

	/* the end of the file, inside a chunk */
	unsigned long got = dc_read(&c, file, rd, a, FSIZE - 100, 512, FSIZE);
	CHECK(got == 100 && !memcmp(a, file + FSIZE - 100, 100));
	CHECK(dc_read(&c, file, rd, a, FSIZE + 5, 512, FSIZE) == 0);

	/* a failing chunk read falls back to the direct read */
	dc_forget(&c, NULL);
	freads = 0; fail_at = 1;
	got = dc_read(&c, file, rd, a, 40960, 512, FSIZE);
	CHECK(got == 512 && !memcmp(a, file + 40960, 512));
	fail_at = ~0UL;

	/* 64 sequential 512 byte reads: one read per chunk */
	dc_forget(&c, NULL);
	freads = 0;
	for (int i = 0; i < 64; i++)
		dc_read(&c, file, rd, a, 1048576 + i * 512, 512, FSIZE);
	CHECK(freads == 64 * 512 / DC_CHUNK);

	/* a cache of 0 slots reads directly */
	struct dc_cache z = make(1);
	z.n = 0;
	freads = 0;
	CHECK(dc_read(&z, file, rd, a, 0, 512, FSIZE) == 512 && freads == 1);

	printf("diskcache_test: %d checks, %d failures\n", checks, fails);
	return fails != 0;
}
