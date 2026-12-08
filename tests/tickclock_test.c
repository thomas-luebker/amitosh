/* Host test of src/basilisk/AmigaOS/tickclock.h */
#include <stdio.h>
#include <stdlib.h>
#include "../src/basilisk/AmigaOS/tickclock.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* Run "seconds" of timer wake-ups with a given lateness; returns periods counted */
static unsigned int run(unsigned int freq, unsigned int start, unsigned int seconds, unsigned int late_us, unsigned int *runs)
{
	struct tickclock c;
	unsigned int now = start, total = 0, us = TICK_MICROS;
	unsigned long long elapsed = 0, end = (unsigned long long)freq * seconds;
	tickclock_init(&c, freq, now);
	*runs = 0;
	while (elapsed < end) {
		unsigned int step = (unsigned int)((unsigned long long)(us + late_us) * freq / 1000000);
		now += step;
		elapsed += step;
		total += tickclock_advance(&c, now);
		us = tickclock_delay_us(&c, now);
		CHECK(us > TICK_MICROS / 5 && us < TICK_MICROS * 13 / 10);
		(*runs)++;
	}
	return total;
}

int main(void)
{
	static const unsigned int freqs[] = {709379, 715909};		/* PAL, NTSC */
	int f;
	for (f = 0; f < 2; f++) {
		unsigned int runs, n;
		/* on time: one period per run, 60.15 per second */
		n = run(freqs[f], 1000, 100, 0, &runs);
		CHECK(n >= 6005 && n <= 6025 && runs >= 6000);
		/* 39 ms late each time (about 18 runs/s): no time lost */
		n = run(freqs[f], 1000, 100, 39000, &runs);
		CHECK(n >= 6005 && n <= 6025 && runs < 2100);
		/* across the 32 bit wrap */
		n = run(freqs[f], 0xffffff00u, 100, 3000, &runs);
		CHECK(n >= 6005 && n <= 6025);
	}
	{
		struct tickclock c;
		tickclock_init(&c, 709379, 0);
		CHECK(tickclock_advance(&c, c.period / 2) == 0);		/* far too early */
		CHECK(tickclock_advance(&c, c.period - 100) == 1);		/* slightly early */
		CHECK(tickclock_advance(&c, c.period * 301) == 300);	/* a long stop */
	}
	printf("tickclock_test OK\n");
	return 0;
}
