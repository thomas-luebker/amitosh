/* Host shim for tests/timer_test.cpp: just enough for the real timer.cpp */
#include <stdint.h>
#include <stddef.h>

typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef int16_t int16;
typedef int32_t int32;

typedef long long tm_time_t;		/* microseconds */

struct M68kRegisters {
	uint32 d[8];
	uint32 a[8];
};

extern uint32 ReadMacInt16(uint32 a);
extern uint32 ReadMacInt32(uint32 a);
extern void WriteMacInt16(uint32 a, uint32 v);
extern void WriteMacInt32(uint32 a, uint32 v);
extern void Execute68k(uint32 addr, M68kRegisters *r);
