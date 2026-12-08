/* Host test of src/basilisk/AmigaOS/crash_logic.h (size rules of Amitosh.crash) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/crash_logic.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* Simulated disk: Write() returns what fits, -1 when nothing does */
static unsigned long disk_free;
static long fake_write(unsigned long n)
{
	if (disk_free == 0)
		return -1;
	if (n > disk_free)
		n = disk_free;
	disk_free -= n;
	return (long)n;
}

/* The writer loop of crash_report(), with fake_write() for Write() */
static void put(struct crash_out *o, unsigned long n)
{
	while (n) {
		unsigned long k = crash_take(o, n);
		long w;
		if (!k)
			return;
		w = fake_write(k);
		crash_wrote(o, k, w);
		if (o->failed)
			return;
		n -= k;
	}
}

int main(void)
{
	/* Budget from free space */
	CHECK(crash_budget(CRASH_FREE_UNKNOWN) == CRASH_UNKNOWN_BYTES);
	CHECK(crash_budget(100ULL * 1024 * 1024 * 1024) == CRASH_MAX_BYTES);	/* 100 GB free: the cap */
	CHECK(crash_budget(CRASH_DISK_RESERVE + CRASH_MAX_BYTES) == CRASH_MAX_BYTES);
	CHECK(crash_budget(CRASH_DISK_RESERVE + 100000) == 100000);
	CHECK(crash_budget(CRASH_DISK_RESERVE + CRASH_ESSENTIAL_BYTES) == CRASH_ESSENTIAL_BYTES);
	CHECK(crash_budget(CRASH_DISK_RESERVE) == CRASH_ESSENTIAL_BYTES);	/* nearly full: header only */
	CHECK(crash_budget(2 * CRASH_ESSENTIAL_BYTES) == CRASH_ESSENTIAL_BYTES);
	CHECK(crash_budget(2 * CRASH_ESSENTIAL_BYTES - 1) == 0);			/* full: nothing */
	CHECK(crash_budget(0) == 0);
	for (unsigned long long f = 0; f < 8ULL * 1024 * 1024 * 1024; f = f * 3 + 1) {
		unsigned long b = crash_budget(f);
		CHECK(b <= CRASH_MAX_BYTES);
		CHECK(b == 0 || f >= 2ULL * b || f >= b + CRASH_DISK_RESERVE);	/* always leaves room */
	}

	/* Free bytes from Info() */
	CHECK(crash_free_bytes(1000, 400, 512) == 600ULL * 512);
	CHECK(crash_free_bytes(1000, 1000, 512) == 0);
	CHECK(crash_free_bytes(1000, 1200, 512) == 0);		/* nonsense from a handler */
	CHECK(crash_free_bytes(0xF0000000UL, 0, 4096) == 0xF0000000ULL * 4096);	/* no 32-bit overflow */

	/* The cap holds whatever is asked: the 1.4 GB case */
	{
		struct crash_out o;
		disk_free = ~0UL;
		crash_out_init(&o, crash_budget(100ULL * 1024 * 1024 * 1024));
		for (int i = 0; i < 1000; i++)
			put(&o, 1400UL * 1024);
		CHECK(o.written == CRASH_MAX_BYTES);
		CHECK(o.truncated && !o.failed);
		CHECK(crash_take(&o, 1) == 0);
	}
	/* A budget above the cap is clamped */
	{
		struct crash_out o;
		crash_out_init(&o, 0xFFFFFFFFUL);
		CHECK(o.budget == CRASH_MAX_BYTES);
	}
	/* Disk fills up although Info() said otherwise: the first short write stops everything */
	{
		struct crash_out o;
		crash_out_init(&o, CRASH_MAX_BYTES);
		disk_free = 3000;
		put(&o, 2000);
		CHECK(o.written == 2000 && !o.failed);
		put(&o, 2000);
		CHECK(o.failed && o.written == 3000);
		put(&o, 10);
		CHECK(o.written == 3000);
		CHECK(crash_take(&o, 10) == 0);
	}
	/* Write() error */
	{
		struct crash_out o;
		crash_out_init(&o, 1000);
		crash_wrote(&o, 100, -1);
		CHECK(o.failed && o.written == 0);
	}
	/* Zero budget writes nothing */
	{
		struct crash_out o;
		crash_out_init(&o, 0);
		CHECK(crash_take(&o, 1) == 0);
	}

	/* Memory windows */
	{
		unsigned long s, l;
		CHECK(crash_window(0x10000, 512, 512, 0x8000, 0x100000, &s, &l) && s == 0x10000 - 512 && l == 1024);
		/* clipped at the bottom and the top of the range */
		CHECK(crash_window(0x8010, 512, 512, 0x8000, 0x100000, &s, &l) && s == 0x8000 && l == 0x210);
		CHECK(crash_window(0x107ff0, 512, 512, 0x8000, 0x100000, &s, &l) && s == 0x107ff0 - 512 && s + l == 0x108000);
		/* outside: nothing */
		CHECK(!crash_window(0x7fff, 512, 512, 0x8000, 0x100000, &s, &l));
		CHECK(!crash_window(0x108000, 512, 512, 0x8000, 0x100000, &s, &l));
		CHECK(!crash_window(0x8000, 512, 512, 0x8000, 0, &s, &l));
		/* odd pc: aligned, still inside */
		CHECK(crash_window(0x10001, 16, 16, 0x8000, 0x100000, &s, &l) && (s & 3) == 0 && (l & 3) == 0 && s >= 0x8000);
		/* unaligned range start */
		CHECK(crash_window(0x8002, 512, 512, 0x8001, 0x1000, &s, &l) && s == 0x8004 && s + l <= 0x9001);
		/* stack window: only upwards */
		CHECK(crash_window(0x20000, 0, CRASH_STACK_BYTES, 0x8000, 0x100000, &s, &l) && s == 0x20000 && l == CRASH_STACK_BYTES);
		/* never larger than asked */
		for (unsigned long c = 0x8000; c < 0x108000; c += 0x777) {
			if (crash_window(c, CRASH_CODE_BEFORE, CRASH_CODE_AFTER, 0x8000, 0x100000, &s, &l)) {
				CHECK(l <= CRASH_CODE_BEFORE + CRASH_CODE_AFTER);
				CHECK(s >= 0x8000 && s + l <= 0x108000);
			}
		}
	}

	/* Hex line */
	{
		char out[CRASH_HEXLINE_MAX + 1];
		const unsigned char b[16] = {0x4e, 0x75, 0x00, 0x01, 0xde, 0xad, 0xbe, 0xef, 1, 2, 3, 4, 5, 6, 7, 8};
		int n = crash_hexline(out, 0x00f80010UL, b, 16);
		out[n] = 0;
		CHECK(n == CRASH_HEXLINE_MAX);
		CHECK(!strcmp(out, "00f80010: 4e750001 deadbeef 01020304 05060708\n"));
		n = crash_hexline(out, 0x10, b, 4);
		out[n] = 0;
		CHECK(!strcmp(out, "00000010: 4e750001\n"));
	}

	printf("crash_test: all passed\n");
	return 0;
}
