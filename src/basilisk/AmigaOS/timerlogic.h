/*
 *  timerlogic.h - E clock arithmetic for pref exacttimer (host-testable)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */

#ifndef TIMERLOGIC_H
#define TIMERLOGIC_H

#define EXACT_MIN_US 500		/* a task priming itself for microseconds must not take all the CPU */
#define EXACT_MAX_US 20000		/* every request is back after this long */

static inline void timerlogic_from_eclock(unsigned long long t, unsigned int freq,
	unsigned int *secs, unsigned int *micro)
{
	*secs = (unsigned int)(t / freq);
	*micro = (unsigned int)((t % freq) * 1000000 / freq);
}

/* rounds up, so that the converted time is never before the real one */
static inline unsigned long long timerlogic_to_eclock(unsigned int secs, unsigned int micro, unsigned int freq)
{
	return (unsigned long long)secs * freq + ((unsigned long long)micro * freq + 999999) / 1000000;
}

static inline unsigned int timerlogic_delay_us(unsigned long long now, unsigned long long target, unsigned int freq)
{
	if (target <= now)
		return EXACT_MIN_US;
	if (target - now >= (unsigned long long)freq * EXACT_MAX_US / 1000000)
		return EXACT_MAX_US;
	const unsigned int us = (unsigned int)(((target - now) * 1000000 + freq - 1) / freq);
	return us < EXACT_MIN_US ? EXACT_MIN_US : us;
}

#endif
