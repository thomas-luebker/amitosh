/*
 *  Host test for src/basilisk/include/present_sched.h: which bands the chunky
 *  presenter looks at, at what CPU cost, and how soon a change is seen.
 *      cc -Wall -o /tmp/ps tests/present_sched_test.c && /tmp/ps
 *
 *  The numbers model the A4000 that found the problem (68060 at 50 MHz,
 *  800x600x16 in a window, frameskip 2): 38 bands, 1.5 ms to compare one
 *  unchanged band, a tick of 33.3 ms.
 */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/include/present_sched.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define NB 38
#define PERIOD 33333
#define BAND_US 1500

/* What the frame does: band b changed at tick t? */
typedef int (*change_fn)(unsigned b, unsigned t);
static int never(unsigned b, unsigned t) { (void)b; (void)t; return 0; }
static int anim(unsigned b, unsigned t) { (void)t; return b >= 10 && b < 20; }	/* a game area moving at every tick */

/* A change waits in the frame until the band is looked at */
static unsigned char pending[PS_MAX_BANDS];
static unsigned pending_since[PS_MAX_BANDS];
static unsigned last_look[PS_MAX_BANDS], max_wait[PS_MAX_BANDS], worst_latency;

/* Showing a changed band costs this many compares (1: free; A4000 window: ~4) */
static unsigned long show_x = 1;

static unsigned long tick(struct ps_sched *s, change_fn f, unsigned long cost)
{
	unsigned long spent = 0;
	unsigned b;
	int k;
	ps_begin(s, 0);
	for (b = 0; b < s->nb; b++)
		if (f(b, s->now) && !pending[b]) {
			pending[b] = 1;
			pending_since[b] = s->now;
		}
	while ((k = ps_next(s)) >= 0) {
		const unsigned w = s->now - last_look[k];
		if (w > max_wait[k])
			max_wait[k] = w;
		last_look[k] = s->now;
		if (pending[k] && s->now - pending_since[k] > worst_latency)
			worst_latency = s->now - pending_since[k];
		{
			const unsigned long c = pending[k] ? cost * show_x : cost;
			ps_done(s, k, pending[k], c);
			ps_refund(s, pending[k], c);
			spent += c;
		}
		pending[k] = 0;
	}
	ps_end(s);
	return spent;
}

static void reset_track(void)
{
	memset(pending, 0, sizeof(pending));
	memset(last_look, 0, sizeof(last_look));
	memset(max_wait, 0, sizeof(max_wait));
	worst_latency = 0;
}

/* Nothing happens: a few percent, and still every band is looked at again */
static void test_idle(void)
{
	struct ps_sched s;
	unsigned long spent = 0;
	unsigned t, b, worst = 0;
	ps_init(&s, NB, PERIOD, 4, 50);
	reset_track();
	for (t = 0; t < 60; t++)		/* the first (busy) seconds */
		tick(&s, never, BAND_US);
	CHECK(!ps_busy(&s));
	memset(max_wait, 0, sizeof(max_wait));
	for (t = 0; t < 900; t++)		/* 30 s */
		spent += tick(&s, never, BAND_US);
	/* 4 % of 30 s = 1.2 s, give or take one band */
	CHECK(spent <= 900UL * PERIOD * 4 / 100 + 2 * BAND_US);
	CHECK(spent >= 900UL * PERIOD * 3 / 100);
	for (b = 0; b < NB; b++)
		if (max_wait[b] > worst)
			worst = max_wait[b];
	/* a full round: 38 bands x 1.5 ms at 1.33 ms a tick = 43 ticks; never starved */
	CHECK(worst > 0 && worst <= 60);
	printf("idle: %lu.%lu%% CPU, every band looked at again after %u ticks at most\n",
		spent * 100 / (900UL * PERIOD), (spent * 1000 / (900UL * PERIOD)) % 10, worst);
}

/* A fast machine: an unchanged band is looked at only every gap_max ticks */
static void test_fast(void)
{
	struct ps_sched s;
	unsigned t, b;
	ps_init(&s, NB, PERIOD, 4, 50);
	reset_track();
	for (t = 0; t < 60; t++)
		tick(&s, never, 20);
	memset(max_wait, 0, sizeof(max_wait));
	s.st_looked = 0;
	for (t = 0; t < 240; t++)
		tick(&s, never, 20);
	CHECK(s.gap_max == 7);		/* 250 ms at 33.3 ms */
	CHECK(s.st_looked <= 240 * NB / s.gap_max + NB);
	CHECK(s.st_looked >= 240 * NB / s.gap_max - NB);
	for (b = 0; b < NB; b++)
		CHECK(max_wait[b] <= s.gap_max);
}

/* refreshbusy 0: every band at every tick (the old way) */
static void test_unlimited(void)
{
	struct ps_sched s;
	unsigned t;
	ps_init(&s, NB, PERIOD, 4, 0);
	reset_track();
	for (t = 0; t < 100; t++)
		tick(&s, never, BAND_US);
	CHECK(s.st_looked == 100 * NB);
	CHECK(s.st_deferred == 0);
}

/* A moving area: busy budget, the area at every tick, the rest still swept */
static void test_animation(void)
{
	struct ps_sched s;
	unsigned t, b;
	unsigned long spent = 0;
	ps_init(&s, NB, PERIOD, 4, 50);
	reset_track();
	for (t = 0; t < 60; t++)
		tick(&s, never, BAND_US);
	CHECK(!ps_busy(&s));
	/* the start of the animation is found by the idle sweep */
	for (t = 0; t < 60; t++)
		tick(&s, anim, BAND_US);
	CHECK(worst_latency <= 45);
	memset(max_wait, 0, sizeof(max_wait));
	worst_latency = 0;
	for (t = 0; t < 300; t++)
		spent += tick(&s, anim, BAND_US);
	CHECK(ps_busy(&s));
	CHECK(spent <= 300UL * PERIOD / 2 + 2 * BAND_US);
	for (b = 10; b < 20; b++)
		CHECK(max_wait[b] <= 2);		/* the game area keeps being shown */
	for (b = 0; b < NB; b++)
		CHECK(max_wait[b] <= 60);		/* and the rest of the screen is not forgotten */
	CHECK(worst_latency <= 1);
	CHECK(s.st_late_max >= 1);
	printf("animation: %lu.%lu%% CPU\n", spent * 100 / (300UL * PERIOD), (spent * 1000 / (300UL * PERIOD)) % 10);
}

/* A caret blinking twice a second: seen within a quarter second, and not busy */
static unsigned blink_band = 20;
static int blink(unsigned b, unsigned t) { return b == blink_band && t % 15 == 0; }
static void test_caret(void)
{
	struct ps_sched s;
	unsigned t;
	ps_init(&s, NB, PERIOD, 4, 50);
	reset_track();
	for (t = 0; t < 60; t++)
		tick(&s, never, BAND_US);
	for (t = 0; t < 60; t++)		/* the first blink is found by the sweep */
		tick(&s, blink, BAND_US);
	s.st_busy_ticks = 0;
	worst_latency = 0;
	for (t = 0; t < 600; t++)
		tick(&s, blink, BAND_US);
	CHECK(s.st_busy_ticks == 0);
	CHECK(worst_latency <= s.gap_max + 2);	/* the gap, plus a tick for the budget */
	printf("caret: seen after %u ticks at most, %u busy ticks\n", worst_latency, s.st_busy_ticks);
}

/* A click: the band of the mouse at once, the whole screen within a few ticks */
static void test_click(void)
{
	struct ps_sched s;
	unsigned t, b, first;
	int k;
	ps_init(&s, NB, PERIOD, 4, 50);
	reset_track();
	for (t = 0; t < 200; t++)
		tick(&s, never, BAND_US);
	ps_click(&s, 25);
	ps_begin(&s, 0);
	CHECK(ps_busy(&s));
	k = ps_next(&s);
	CHECK(k == 25);
	ps_done(&s, k, 0, BAND_US);
	k = ps_next(&s);
	CHECK(k == 24 || k == 26);		/* outward from the click */
	ps_done(&s, k, 0, BAND_US);
	k = ps_next(&s);
	CHECK(k == 24 || k == 26);
	k = 26;
	ps_done(&s, k, 1, BAND_US);
	CHECK(s.st_click_n == 1 && s.st_click_max == 0);
	while ((k = ps_next(&s)) >= 0)
		ps_done(&s, k, 0, BAND_US);
	ps_end(&s);
	first = s.now;
	for (b = 0; b < NB; b++)
		last_look[b] = s.done[b] ? s.now : 0;
	tick(&s, never, BAND_US);
	CHECK(s.gap[26] == 2);		/* the changed band was looked at again at once */
	for (t = 0; t < 4; t++)
		tick(&s, never, BAND_US);
	/* 38 x 1.5 ms at 16.7 ms a tick: 4 ticks */
	for (b = 0; b < NB; b++)
		CHECK(last_look[b] >= first);
}

/* A QuickDraw hint (qdaccel, buffered): the band is looked at in this tick,
   first, even with the idle budget and a long quiet before */
static void test_hint(void)
{
	struct ps_sched s;
	unsigned t;
	int k;
	ps_init(&s, NB, PERIOD, 4, 50);
	reset_track();
	for (t = 0; t < 400; t++)
		tick(&s, never, BAND_US);
	CHECK(!ps_busy(&s));
	ps_begin(&s, 0);
	ps_hint(&s, 30);
	ps_hint(&s, NB + 5);		/* outside the frame: ignored */
	CHECK(s.st_hints == 1);
	CHECK(ps_busy(&s));
	k = ps_next(&s);
	CHECK(k == 30);
	ps_done(&s, k, 1, BAND_US);
	while ((k = ps_next(&s)) >= 0)
		ps_done(&s, k, 0, BAND_US);
	ps_end(&s);
	/* a hint for a band that did not change: back to its normal gap */
	ps_begin(&s, 0);
	ps_hint(&s, 3);
	k = ps_next(&s);
	if (k != 3) {			/* the hot band 30 may take its turn first */
		CHECK(k == 30);
		ps_done(&s, k, 0, BAND_US);
		k = ps_next(&s);
	}
	CHECK(k == 3);
	ps_done(&s, k, 0, BAND_US);
	CHECK(s.gap[3] == 2);
	ps_end(&s);
}

/* Keys: a sweep, but at most every 0.4 s */
static void test_keys(void)
{
	struct ps_sched s;
	unsigned t, sweeps;
	ps_init(&s, NB, PERIOD, 4, 50);
	reset_track();
	for (t = 0; t < 100; t++)
		tick(&s, never, BAND_US);
	sweeps = s.st_sweeps;
	for (t = 0; t < 90; t++) {		/* 3 s, a key at every second tick (15 keys a second) */
		if (t % 2 == 0)
			ps_key(&s);
		tick(&s, never, BAND_US);
	}
	CHECK(ps_busy(&s));
	CHECK(s.st_sweeps - sweeps >= 6 && s.st_sweeps - sweeps <= 9);
}

/* Holding the button keeps the budget up; a new geometry starts afresh */
static void test_misc(void)
{
	struct ps_sched s;
	unsigned t;
	ps_init(&s, NB, PERIOD, 4, 50);
	for (t = 0; t < 100; t++) {
		ps_held(&s);
		tick(&s, never, BAND_US);
	}
	CHECK(ps_busy(&s));
	ps_init(&s, 1000, PERIOD, 4, 50);
	CHECK(s.nb == PS_MAX_BANDS);
	ps_init(&s, 0, PERIOD, 4, 50);
	ps_begin(&s, 0);
	CHECK(ps_next(&s) < 0);
	ps_end(&s);
	CHECK(ps_ticks(16667, 1000) == 59);
	CHECK(ps_ticks(0, 5) == 1);
	CHECK(ps_ticks(100000, 10) == 1);
}

/* Slower ticks get the same share of the time; a long gap counts at most 4 periods */
static void test_elapsed(void)
{
	struct ps_sched s;
	unsigned t;
	unsigned long spent = 0;
	ps_init(&s, NB, PERIOD, 4, 50);
	for (t = 0; t < 60; t++)
		tick(&s, never, BAND_US);
	for (t = 0; t < 450; t++) {		/* 30 s at half the rate */
		int k;
		ps_begin(&s, 2 * PERIOD);
		while ((k = ps_next(&s)) >= 0) {
			ps_done(&s, k, 0, BAND_US);
			spent += BAND_US;
		}
		ps_end(&s);
	}
	CHECK(spent <= 900UL * PERIOD * 4 / 100 + 2 * BAND_US);
	CHECK(spent >= 900UL * PERIOD * 3 / 100);
	ps_begin(&s, 1000000);
	CHECK(s.credit <= 2L * 4 * PERIOD * 4 / 100);
}

/* A window the Mac draws with no input just before (it opens at the end of a
   copy, an alert pops up): 12 bands change at one tick while the screen was
   quiet. On the A4000 (2026-12-14) such a window came up band by band over
   up to 2.5 s. Its neighbours are looked at at once and two changed bands make
   the budget busy, so the whole window is shown in a few ticks. */
static unsigned win_at;
static int window(unsigned b, unsigned t) { return t == win_at && b >= 8 && b < 20; }
static void test_window(void)
{
	struct ps_sched s;
	unsigned t, b, all = 0;
	ps_init(&s, NB, PERIOD, 4, 50);
	reset_track();
	show_x = 4;
	for (t = 0; t < 120; t++)
		tick(&s, never, BAND_US);
	win_at = s.now + 1;
	for (t = 0; t < 60; t++) {
		int left = 0;
		tick(&s, window, BAND_US);
		for (b = 8; b < 20; b++)
			if (pending[b])
				left = 1;
		if (!left && !all)
			all = s.now - win_at + 1;
	}
	show_x = 1;
	CHECK(all > 0 && all <= 10);		/* a third of a second */
	printf("window: 12 bands shown after %u ticks\n", all);
}

int main(void)
{
	test_idle();
	test_fast();
	test_unlimited();
	test_animation();
	test_caret();
	test_click();
	test_hint();
	test_keys();
	test_misc();
	test_elapsed();
	test_window();
	printf("present_sched_test: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
