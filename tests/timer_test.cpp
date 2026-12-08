// Host test of the real src/basilisk/timer.cpp (tests/shim/timer), and of
// timerlogic.h, hwpatch.h and buttonq.h.

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../src/basilisk/timer.cpp"
#include "timerlogic.h"
#include "hwpatch.h"
#include "buttonq.h"

static uint8 mem[65536];
static tm_time_t now_us, wake_at;
static int wake_set, fired;

uint32 ReadMacInt16(uint32 a) { return mem[a] << 8 | mem[a + 1]; }
uint32 ReadMacInt32(uint32 a) { return ReadMacInt16(a) << 16 | ReadMacInt16(a + 2); }
void WriteMacInt16(uint32 a, uint32 v) { mem[a] = v >> 8; mem[a + 1] = v; }
void WriteMacInt32(uint32 a, uint32 v) { WriteMacInt16(a, v >> 16); WriteMacInt16(a + 2, v); }
void Execute68k(uint32, M68kRegisters *) { fired++; }
extern "C" void mlog(const char *, ...) {}

void timer_current_time(tm_time_t &t) { t = now_us; }
void timer_add_time(tm_time_t &r, tm_time_t a, tm_time_t b) { r = a + b; }
void timer_sub_time(tm_time_t &r, tm_time_t a, tm_time_t b) { r = a - b; }
int timer_cmp_time(tm_time_t a, tm_time_t b) { return a < b ? -1 : a > b; }
void timer_mac2host_time(tm_time_t &r, int32 t) { r = t > 0 ? (tm_time_t)t * 1000 : -(tm_time_t)t; }
int32 timer_host2mac_time(tm_time_t t) { return -t; }
void TimerHostStart(void) {}
void TimerHostStop(void) {}
int TimerHostExact(void) { return 1; }
void TimerHostWakeup(const tm_time_t *w) { wake_set = w != NULL; if (w) wake_at = *w; }

enum { PLAIN = 0xa058, EXTENDED = 0xa458 };

static void time_manager(void)
{
	TimerInit();
	now_us = 1000000;

	// due exactly now counts as due; the host is told the earliest time
	WriteMacInt32(0x100 + 6, 0x5000);
	InsTime(0x100, PLAIN);
	InsTime(0x200, PLAIN);
	PrimeTime(0x200, 50);
	PrimeTime(0x100, -2000);
	assert(wake_set && wake_at == 1002000);
	now_us = 1001999; TimerInterrupt(); assert(fired == 0);
	now_us = 1002000; TimerInterrupt(); assert(fired == 1);
	assert(wake_set && wake_at == 1050000);
	assert(tm_short == 1);

	// an overdue task that is removed has nothing left
	now_us = 2000000;
	RmvTime(0x200);
	assert(ReadMacInt32(0x200 + 10) == 0 && !wake_set);
	RmvTime(0x100);

	// extended: relative to the last wakeup, PrimeTime(0) after reinstall
	InsTime(0x300, EXTENDED);
	PrimeTime(0x300, 10);
	assert(wake_at == 2010000);
	now_us = 2012000; TimerInterrupt();
	PrimeTime(0x300, 10);
	assert(wake_at == 2020000);			// no drift
	now_us = 2013000;
	RmvTime(0x300);						// 7 ms left
	now_us = 3000000;
	InsTime(0x300, EXTENDED);
	PrimeTime(0x300, 0);
	assert(wake_at == 3007000);
	RmvTime(0x300);
	InsTime(0x300, EXTENDED);
	PrimeTime(0x300, 5);				// reinstalled: from now, not a stale time
	assert(wake_at == 3005000);
	RmvTime(0x300);

	// more than the old 64, and the table filling up
	for (int i = 0; i < 600; i++)
		InsTime(0x1000 + i * 24, PLAIN);
	assert(tm_peak == 512 && tm_full == 88);
	PrimeTime(0x1000 + 100 * 24, 1);
	assert(wake_set);
	TimerReset();
	assert(!wake_set);
}

static void eclock(void)
{
	unsigned int s, us;
	timerlogic_from_eclock(709379ULL * 3600 + 709379 / 2, 709379, &s, &us);
	assert(s == 3600 && us >= 499998 && us <= 500000);
	assert(timerlogic_to_eclock(s, us, 709379) <= 709379ULL * 3600 + 709379 / 2 + 1);
	assert(timerlogic_delay_us(100, 100, 709379) == EXACT_MIN_US);
	assert(timerlogic_delay_us(0, 709379, 709379) == EXACT_MAX_US);
	const unsigned int d = timerlogic_delay_us(0, 3547, 709379);		// 5 ms
	assert(d >= 5000 && d <= 5002);
}

static void ltlk(void)
{
	// the instruction sequence around the wait, two displacements
	static const unsigned char code[20] = {0x48, 0xe7, 0x78, 0xf0, 0x61, 0x20, 0x4c, 0xdf, 0x0f, 0x1e,
		0x4a, 0x2a, 0x06, 0x3e, 0x66, 0xfa, 0x0c, 0x51, 0x80, 0x01};
	unsigned char b[64];
	memset(b, 0, sizeof(b));
	memcpy(b + 2, code, 20);
	memcpy(b + 40, code, 20);
	b[40 + 12] = 0x03; b[40 + 13] = 0xa6;
	assert(hwpatch_ltlk_wait(b, sizeof(b)) == 2);
	assert(b[2 + 14] == 0x4e && b[2 + 15] == 0x71 && b[40 + 14] == 0x4e);
	assert(hwpatch_ltlk_wait(b, sizeof(b)) == 0);
	// a tst/bne without that code around it stays
	memset(b, 0, sizeof(b));
	memcpy(b, code + 10, 6);
	assert(hwpatch_ltlk_wait(b, sizeof(b)) == 0);
	assert(hwpatch_ltlk_wait(b, 10) == 0);
}

static void buttons(void)
{
	struct buttonq q;
	memset(&q, 0, sizeof(q));
	assert(buttonq_get(&q) == -1);
	buttonq_put(&q, 1);
	buttonq_put(&q, 0);
	assert(buttonq_get(&q) == 1 && buttonq_get(&q) == 0 && buttonq_empty(&q));
	for (int i = 0; i < 40; i++)
		buttonq_put(&q, i & 1);
	buttonq_put(&q, 0);
	int n = 0, last = -1, v;
	while ((v = buttonq_get(&q)) >= 0) {
		last = v;
		n++;
	}
	assert(n == BUTTONQ_SIZE - 1 && last == 0);
}

int main(void)
{
	time_manager();
	eclock();
	ltlk();
	buttons();
	printf("timer_test: OK\n");
	return 0;
}
