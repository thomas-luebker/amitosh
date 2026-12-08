/* Host test of src/basilisk/include/emulop_code.h */
#include <assert.h>
#include <stdio.h>
#include "../src/basilisk/include/emulop_code.h"

int main(void)
{
	static const unsigned short priv[] = {0x737a, 0x737b, 0x7327, 0x735f};
	unsigned op;
	for (op = 0x7100; op <= 0x713f; op++) {
		unsigned short w = emulop_encode(op, 1);
		assert(w >= 0xfe40 && w <= 0xfe7f);
		assert(emulop_decode(w) == op);
		assert(emulop_decode(op) == op);		/* old form still accepted */
		assert(emulop_encode(op, 0) == op);
	}
	for (op = 0; op < 4; op++) {
		assert(emulop_encode(priv[op], 1) == 0xfe80 + op);
		assert(emulop_decode(0xfe80 + op) == priv[op]);
	}
	for (op = 0; op <= 0xffff; op++)
		if (op < EMULOP_QUIET_BASE || op > EMULOP_QUIET_LAST)
			assert(emulop_decode(op) == op);
	printf("emulop_test: OK\n");
	return 0;
}
