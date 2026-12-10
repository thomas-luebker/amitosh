/* Host test of src/basilisk/include/abs4_guard.h (AbsExecBase guard stubs) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/include/abs4_guard.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* vasmm68k_mot -m68040 of the source in abs4_guard.h with
   ExecBase $4000089C, last $40112233, count $40445566, old $00F80B86 */
static const unsigned char want[ABS4_STUB_SIZE] = {
	0x40, 0xe7, 0x0c, 0xb8, 0x40, 0x00, 0x08, 0x9c, 0x00, 0x04, 0x67, 0x16,
	0x23, 0xf8, 0x00, 0x04, 0x40, 0x11, 0x22, 0x33, 0x21, 0xfc, 0x40, 0x00,
	0x08, 0x9c, 0x00, 0x04, 0x52, 0xb9, 0x40, 0x44, 0x55, 0x66, 0x46, 0xdf,
	0x4e, 0xf9, 0x00, 0xf8, 0x0b, 0x86, 0x4e, 0x71,
};

int main(void)
{
	unsigned char s[ABS4_STUB_SIZE + 4];
	memset(s, 0xaa, sizeof(s));
	abs4_stub(s, 0x4000089cUL, 0x40112233UL, 0x40445566UL, 0x00f80b86UL);
	CHECK(memcmp(s, want, ABS4_STUB_SIZE) == 0);
	CHECK(s[ABS4_STUB_SIZE] == 0xaa);				/* writes nothing past the stub */
	CHECK(abs4_get32(s + ABS4_STUB_OLD) == 0x00f80b86UL);	/* removal reads the old vector here */
	CHECK(s[10] == 0x67 && 12 + s[11] == 34 && s[34] == 0x46 && s[35] == 0xdf);	/* beq lands on move (sp)+,sr */
	CHECK(ABS4_STUB_SIZE % 4 == 0);
	CHECK(abs4_wrap(0x00f80b86UL) && !abs4_wrap(0) && !abs4_wrap(0x00f80b87UL));
	printf("abs4_test: all passed\n");
	return 0;
}
