/*
 *  present_sched.h - which bands of the Mac frame the chunky presenter looks
 *  at in one tick, and how much CPU time it may spend on that
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Without an MMU the presenter cannot know where the Mac drew: it compares
 *  the frame with a copy. A whole 800x600x16 frame is two times 960 KB of
 *  reading; on a 50 MHz 68060 that took 58 ms, more than a 30 Hz tick, and the
 *  Mac (one priority lower) lost half of its 60 Hz interrupts (A4000,
 *  2026-12-13). So the frame is looked at in bands of 16 rows, each band when
 *  it is due:
 *
 *  - a band that changed is due again at the next tick; one that did not
 *    waits twice as long as the last time, up to gap_max ticks (a quarter of
 *    a second): a blinking caret is found at once, a still desktop costs
 *    little;
 *  - a click or a key makes every band due (one quick sweep, starting at the
 *    band of the mouse for a click): menus, windows and dialogs show at once;
 *  - the work of one tick is paid from a budget (token bucket, microseconds):
 *    idle_pct of the CPU when nothing happens, busy_pct after input or while
 *    something keeps changing. Most overdue bands first, so an unchanged band
 *    is never starved: every band is looked at again, only later.
 *
 *  The mouse cursor is not handled here: the caller compares the small area
 *  around it at every tick, outside of the budget.
 *
 *  A C subset for tests/present_sched_test.c.
 */
#ifndef PRESENT_SCHED_H
#define PRESENT_SCHED_H

#define PS_MAX_BANDS 160		/* bands of 16 rows: 2560 rows */

struct ps_sched {
	unsigned nb;			/* bands in the frame */
	unsigned now;			/* ticks */
	unsigned sweep;			/* among equally due bands, the first one looked at */
	unsigned due[PS_MAX_BANDS];	/* tick from which the band is due */
	unsigned char gap[PS_MAX_BANDS];	/* ticks to the next look while it stays unchanged */
	unsigned char done[PS_MAX_BANDS];	/* looked at in this tick */
	unsigned changed_at[PS_MAX_BANDS];	/* tick of the last change seen */
	unsigned looked_at[PS_MAX_BANDS];	/* tick of the last look */
	unsigned hot_ticks;		/* a band that changed this recently is "hot" */
	long credit;			/* microseconds of work this tick may still do */
	unsigned cmp_us;		/* an unchanged band (running average) */
	unsigned refund;		/* given back in this tick (ps_refund) */
	unsigned period_us;		/* one tick */
	unsigned idle_pct, busy_pct;	/* budget, percent of the CPU; busy_pct 0 = no limit */
	unsigned gap_max;		/* ticks */
	unsigned busy_until;		/* the busy budget applies up to this tick */
	unsigned busy_input, busy_change;	/* ticks of busy budget after input, after changes */
	unsigned key_sweep_gap;		/* ticks between two sweeps caused by keys */
	unsigned last_key_sweep;
	unsigned changed_ticks;		/* bit i: a band changed i ticks ago */
	int changed_now;		/* bands that changed in this tick */
	int turn;			/* ps_next: 1 = a hot band first */
	unsigned click_at;		/* tick of the last click */
	int click_wait;			/* no change found since that click yet */
	/* statistics: the caller reads and clears them */
	unsigned st_looked, st_changed, st_deferred, st_ticks, st_busy_ticks, st_sweeps, st_hints;
	/* how late a change can have been shown: ticks since the band's last look */
	unsigned st_late_sum, st_late_max;
	/* ticks from a click to the first change found after it (the Mac's own drawing time included) */
	unsigned st_click_n, st_click_sum, st_click_max;
};

/* Ticks for a duration in ms at this tick length, at least 1 */
static inline unsigned ps_ticks(unsigned period_us, unsigned ms)
{
	unsigned t = period_us ? (unsigned)((unsigned long)ms * 1000u / period_us) : 1;
	return t ? t : 1;
}

/* A new frame geometry (or a new display): every band due at once */
static inline void ps_init(struct ps_sched *s, unsigned nb, unsigned period_us, unsigned idle_pct, unsigned busy_pct)
{
	unsigned i;
	if (nb > PS_MAX_BANDS)
		nb = PS_MAX_BANDS;
	s->nb = nb;
	s->now = 0;
	s->sweep = 0;
	for (i = 0; i < PS_MAX_BANDS; i++) {
		s->due[i] = 0;
		s->gap[i] = 1;
		s->done[i] = 0;
		s->looked_at[i] = 0;
	}
	s->period_us = period_us ? period_us : 16667;
	s->idle_pct = idle_pct;
	s->busy_pct = busy_pct;
	s->gap_max = ps_ticks(s->period_us, 250);
	if (s->gap_max > 128)
		s->gap_max = 128;
	s->hot_ticks = ps_ticks(s->period_us, 2000);
	for (i = 0; i < PS_MAX_BANDS; i++)
		s->changed_at[i] = 0u - s->hot_ticks;	/* not hot */
	s->busy_input = ps_ticks(s->period_us, 1000);
	s->busy_change = ps_ticks(s->period_us, 500);
	s->key_sweep_gap = ps_ticks(s->period_us, 400);
	s->busy_until = s->busy_input;		/* the first second: busy */
	s->last_key_sweep = 0;
	s->credit = 0;
	s->cmp_us = 0;
	s->refund = 0;
	s->changed_ticks = 0;
	s->changed_now = 0;
	s->turn = 0;
	s->st_looked = s->st_changed = s->st_deferred = s->st_ticks = s->st_busy_ticks = s->st_sweeps = s->st_hints = 0;
	s->st_late_sum = s->st_late_max = 0;
	s->st_click_n = s->st_click_sum = s->st_click_max = 0;
	s->click_at = 0;
	s->click_wait = 0;
}

static inline int ps_busy(const struct ps_sched *s)
{
	return (int)(s->busy_until - s->now) > 0;
}

/* No budget at all (busy_pct 0): every band at every tick, as before 0.2.4 */
static inline int ps_unlimited(const struct ps_sched *s)
{
	return s->busy_pct == 0;
}

/* Start of a tick, "us" microseconds after the last one (0: one period): the
   budget grows by the share of that time. Unused budget is kept for one more
   tick at most; a debt (a band that took long) at most one period long, so a
   slow band does not stop the next ones for long. */
static inline void ps_begin(struct ps_sched *s, unsigned long us)
{
	unsigned i;
	const int busy = ps_busy(s);
	long add;
	if (us == 0)
		us = s->period_us;
	if (us > 4ul * s->period_us)
		us = 4ul * s->period_us;
	add = (long)us * (long)(busy ? s->busy_pct : s->idle_pct) / 100;
	s->now++;
	s->st_ticks++;
	if (busy)
		s->st_busy_ticks++;
	s->credit += add;
	if (s->credit > 2 * add)
		s->credit = 2 * add;
	if (s->credit < -(long)s->period_us)
		s->credit = -(long)s->period_us;
	for (i = 0; i < s->nb; i++)
		s->done[i] = 0;
	s->changed_now = 0;
	s->refund = 0;
}

/* A band that changed in the last two seconds (a caret, an animation, a
   window being worked in): it is looked at as often as its gap says, taking
   turns with the rest, never behind a long sweep */
static inline int ps_hot(const struct ps_sched *s, unsigned i)
{
	return s->now - s->changed_at[i] < s->hot_ticks;
}

/* The most overdue band of one class (hot or not) not yet looked at in this
   tick, or -1. Among equals the first one from "sweep" on. */
static inline int ps_pick(const struct ps_sched *s, int hot)
{
	unsigned k, best = 0, best_late = 0;
	int found = 0;
	for (k = 0; k < s->nb; k++) {
		const unsigned i = (s->sweep + k) % s->nb;
		unsigned late;
		if (s->done[i] || ps_hot(s, i) != hot || (int)(s->now - s->due[i]) < 0)
			continue;
		late = s->now - s->due[i] + 1;
		if (!found || late > best_late) {
			best = i;
			best_late = late;
			found = 1;
		}
	}
	return found ? (int)best : -1;
}

/* The next band to look at in this tick, or -1: nothing more is due, or the
   budget is spent. Hot and other bands take turns, so that neither a moving
   area starves the sweep nor a long sweep delays the caret. */
static inline int ps_next(struct ps_sched *s)
{
	unsigned k;
	int b;
	if (ps_unlimited(s)) {
		for (k = 0; k < s->nb; k++) {
			const unsigned i = (s->sweep + k) % s->nb;
			if (!s->done[i])
				return (int)i;
		}
		return -1;
	}
	if (s->credit <= 0)
		return -1;
	s->turn ^= 1;
	b = ps_pick(s, s->turn);
	if (b < 0)
		b = ps_pick(s, !s->turn);
	return b;
}

/* A band next to a change: due now, its backoff restarted */
static inline void ps_wake(struct ps_sched *s, int band)
{
	if (band < 0 || (unsigned)band >= s->nb || s->done[band])
		return;
	if ((int)(s->now - s->due[band]) < 0)
		s->due[band] = s->now;
	s->gap[band] = 1;
}

/* The band was looked at; it took "us" microseconds; it had changed or not */
static inline void ps_done(struct ps_sched *s, int band, int changed, unsigned long us)
{
	unsigned g;
	if (band < 0 || (unsigned)band >= s->nb)
		return;
	s->credit -= (long)us;
	s->done[band] = 1;
	s->st_looked++;
	if (changed && s->click_wait) {
		const unsigned t = s->now - s->click_at;
		s->click_wait = 0;
		s->st_click_n++;
		s->st_click_sum += t;
		if (t > s->st_click_max)
			s->st_click_max = t;
	}
	if (changed) {
		const unsigned late = s->now - s->looked_at[band];
		s->st_changed++;
		s->st_late_sum += late;
		if (late > s->st_late_max)
			s->st_late_max = late;
		s->gap[band] = 1;
		s->due[band] = s->now + 1;
		s->changed_at[band] = s->now;
		s->changed_now++;
		/* What the Mac draws (a window, a menu, a dialog) rarely ends at a
		   band: the neighbours are looked at in this tick too, not when
		   their backoff says (seen on the A4000, 2026-12-14: a window took
		   up to 2.5 s to appear band by band) */
		ps_wake(s, band - 1);
		ps_wake(s, band + 1);
	} else {
		g = s->gap[band];
		s->due[band] = s->now + g;
		g *= 2;
		s->gap[band] = (unsigned char)(g > s->gap_max ? s->gap_max : g);
	}
	s->looked_at[band] = s->now;
	s->sweep = ((unsigned)band + 1) % s->nb;
}

/* The band just looked at took "us" microseconds, already paid from the
   budget. The budget pays for finding changes, not for showing them: what a
   changed band took beyond a plain compare is given back, up to a quarter of
   a tick per tick, so that a game in a window still leaves the Mac its time.
   Showing a band in a Zorro III window costs several compares (VRAM writes at
   9 MB/s against a 34 MB/s compare, A4000); charging it let a window the Mac
   drew appear band by band over up to 2.5 s (2026-12-14). */
static inline void ps_refund(struct ps_sched *s, int changed, unsigned long us)
{
	const unsigned max = s->period_us / 4;
	unsigned r;
	if (!changed) {
		s->cmp_us = s->cmp_us ? (s->cmp_us * 7 + (unsigned)us) / 8 : (unsigned)us;
		return;
	}
	if (us <= s->cmp_us || s->refund >= max)
		return;
	r = (unsigned)us - s->cmp_us;
	if (r > max - s->refund)
		r = max - s->refund;
	s->credit += (long)r;
	s->refund += r;
}

/* End of a tick. Changes in two different ticks out of the last eight mean
   something is moving (scrolling, an animation): the busy budget for a while.
   A caret that blinks twice a second does not count. */
static inline void ps_end(struct ps_sched *s)
{
	unsigned i, n = 0;
	for (i = 0; i < s->nb; i++)
		if (!s->done[i] && (ps_unlimited(s) || (int)(s->now - s->due[i]) >= 0))
			s->st_deferred++;
	s->changed_ticks = (s->changed_ticks << 1) | (s->changed_now ? 1u : 0u);
	for (i = 0; i < 8; i++)
		if (s->changed_ticks & (1u << i))
			n++;
	/* ... and so do two bands at once: the Mac is drawing something larger
	   than a caret, and the rest of it follows in the next ticks */
	if (s->changed_now && (n >= 2 || s->changed_now >= 2) && (int)(s->now + s->busy_change - s->busy_until) > 0)
		s->busy_until = s->now + s->busy_change;
}

/* Every band due now; the next look starts at "band" (-1: where it was) */
static inline void ps_sweep_all(struct ps_sched *s, int band)
{
	unsigned i;
	for (i = 0; i < s->nb; i++)
		s->due[i] = s->now;		/* also the overdue ones: the order starts at "band" */
	if (band >= 0 && (unsigned)band < s->nb)
		s->sweep = (unsigned)band;
	s->st_sweeps++;
}

/* A mouse button went down at Mac row "band" (or -1): menus, windows, dialogs.
   Every band due, the nearest to the click first (most overdue = looked at first). */
static inline void ps_click(struct ps_sched *s, int band)
{
	unsigned i;
	ps_sweep_all(s, band);
	if (band >= 0 && (unsigned)band < s->nb)
		for (i = 0; i < s->nb; i++) {
			const unsigned d = i > (unsigned)band ? i - (unsigned)band : (unsigned)band - i;
			s->due[i] = s->now - (s->nb - d);
		}
	s->click_at = s->now + 1;		/* the tick that begins next */
	s->click_wait = 1;
	if ((int)(s->now + s->busy_input - s->busy_until) > 0)
		s->busy_until = s->now + s->busy_input;
}

/* The Mac drew into this band through QuickDraw (the BitBlt hint, qdaccel.h):
   look at it in this tick, before the bands that are merely due. Like a change,
   it keeps the busy budget for a while. Call after ps_begin. */
static inline void ps_hint(struct ps_sched *s, unsigned band)
{
	if (band >= s->nb)
		return;
	s->due[band] = s->now - 0x10000000u;	/* more overdue than any band can get */
	s->gap[band] = 1;
	s->st_hints++;
	if ((int)(s->now + s->busy_change - s->busy_until) > 0)
		s->busy_until = s->now + s->busy_change;
}

/* A key went down. Typing changes little, but a shortcut may open anything:
   a sweep, but not more often than every key_sweep_gap ticks */
static inline void ps_key(struct ps_sched *s)
{
	if (s->now - s->last_key_sweep >= s->key_sweep_gap || s->last_key_sweep == 0) {
		s->last_key_sweep = s->now ? s->now : 1;
		ps_sweep_all(s, -1);
	}
	if ((int)(s->now + s->busy_input - s->busy_until) > 0)
		s->busy_until = s->now + s->busy_input;
}

/* A mouse button is held (dragging, a menu open): stay busy */
static inline void ps_held(struct ps_sched *s)
{
	if ((int)(s->now + 2 - s->busy_until) > 0)
		s->busy_until = s->now + 2;
}

#endif
