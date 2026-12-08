/*
 *  tickclock.h - 60 Hz deadlines kept on the E clock (pref tickirq)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  32 bit E clock values (they wrap; only differences are used). No system
 *  calls: used by the software interrupt and by tests/tickclock_test.c.
 */
#ifndef TICKCLOCK_H
#define TICKCLOCK_H

#define TICK_MICROS 16625		/* 60.15 Hz, the Mac's rate */
#define TICK_MAX_CATCHUP 60		/* most Ticks added by one interrupt */

struct tickclock {
	unsigned int period;		/* E clocks per 60 Hz period */
	unsigned int next;			/* E clock of the next period */
	unsigned int us256;			/* microseconds per E clock, times 256 */
};

static inline void tickclock_init(struct tickclock *c, unsigned int freq, unsigned int now)
{
	c->period = freq * 100 / 6015;
	c->next = now + c->period;
	c->us256 = 256000000u / freq;
}

/* Periods that have passed at "now"; a timer up to a quarter period early counts */
static inline unsigned int tickclock_advance(struct tickclock *c, unsigned int now)
{
	int late = (int)(now + c->period / 4 - c->next);
	unsigned int n;
	if (late < 0)
		return 0;
	n = (unsigned int)late / c->period + 1;
	c->next += n * c->period;
	return n;
}

/* Microseconds to sleep, after tickclock_advance(): more than a quarter period */
static inline unsigned int tickclock_delay_us(const struct tickclock *c, unsigned int now)
{
	return ((c->next - now) * c->us256) >> 8;
}

#endif
