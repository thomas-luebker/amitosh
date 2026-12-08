/* Host test of src/basilisk/include/chipcheck.h */
#include <stdio.h>
#include "../src/basilisk/include/chipcheck.h"

static int checks, fails;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int main(void)
{
	static unsigned long long mem[64];
	char *lo = (char *)mem, *up = (char *)(mem + 64);
	struct cc_chunk *a = (struct cc_chunk *)&mem[2], *b = (struct cc_chunk *)&mem[10];

	a->next = b; a->bytes = 32;
	b->next = 0; b->bytes = 64;
	CHECK(cc_check(a, lo, up, 96) == 0);
	CHECK(cc_check(0, lo, up, 0) == 0);
	CHECK(cc_check(a, lo, up, 88) == 3);
	a->bytes = 4096;
	CHECK(cc_check(a, lo, up, 96) == 2);
	a->bytes = 32;
	b->next = a;			/* a loop: not ascending */
	CHECK(cc_check(a, lo, up, 96) == 1);
	b->next = (struct cc_chunk *)(up + 64);
	CHECK(cc_check(a, lo, up, 96) == 1);

	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}
