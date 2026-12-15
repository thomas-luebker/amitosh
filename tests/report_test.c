/*
 *  report_test.c - the pure parts of Send report and of the freeze report
 *  (src/amiga/report_logic.h): the freeze watch, CPU names, hardware hints,
 *  the log tail limit.
 */
#include <stdio.h>
#include <string.h>
#include "../src/amiga/report_logic.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* Feed one look per second (50 DateStamp ticks) from t0 for secs seconds; ticks fixed */
static int run(struct freeze_watch *w, unsigned long *now, int secs, unsigned long ticks, unsigned long ops,
	int running, int *news, int *overs)
{
	int i, r, last = FREEZE_NONE;
	for (i = 0; i < secs; i++) {
		*now += FREEZE_HZ;
		r = freeze_step(w, *now, ticks, ops, running);
		if (r == FREEZE_NEW)
			(*news)++;
		if (r == FREEZE_OVER)
			(*overs)++;
		if (r != FREEZE_NONE)
			last = r;
	}
	return last;
}

static void test_freeze(void)
{
	struct freeze_watch w;
	unsigned long now = 1000, ticks = 100;
	int news = 0, overs = 0, i;

	/* a running Mac: ticks move every second, never a report */
	freeze_init(&w);
	for (i = 0; i < 120; i++) {
		now += FREEZE_HZ;
		ticks += 60;
		CHECK(freeze_step(&w, now, ticks, i, 1) == FREEZE_NONE);
	}

	/* it stops: nothing at 29 s, one report at 30 s, none after */
	run(&w, &now, 29, ticks, 5000, 1, &news, &overs);
	CHECK(news == 0);
	run(&w, &now, 1, ticks, 5000, 1, &news, &overs);
	CHECK(news == 1);
	CHECK(w.count == 1);
	run(&w, &now, 100, ticks, 5000, 1, &news, &overs);
	CHECK(news == 1);
	CHECK(overs == 0);

	/* it runs again: FREEZE_OVER once, with the length of the stall */
	now += FREEZE_HZ;
	ticks++;
	CHECK(freeze_step(&w, now, ticks, 5000, 1) == FREEZE_OVER);
	CHECK(w.stalled_for == 131 * FREEZE_HZ);
	now += FREEZE_HZ;
	ticks++;
	CHECK(freeze_step(&w, now, ticks, 5000, 1) == FREEZE_NONE);

	/* a second stall is reported again */
	news = overs = 0;
	run(&w, &now, 31, ticks, 6000, 1, &news, &overs);
	CHECK(news == 1);
	CHECK(w.count == 2);

	/* the EmulOp count from when Ticks last moved is kept (did Mac code run during the stall?) */
	CHECK(w.ops_since == 5000);
}

static void test_freeze_not_running(void)
{
	struct freeze_watch w;
	unsigned long now = 0;
	int news = 0, overs = 0;

	/* before the Mac's ticks moved once (early boot): never */
	freeze_init(&w);
	run(&w, &now, 100, 0, 0, 1, &news, &overs);
	CHECK(news == 0);

	/* a quit or a shutdown in progress (running = 0) does not count, and restarts the count */
	freeze_init(&w);
	now += FREEZE_HZ;
	freeze_step(&w, now, 1, 0, 1);
	now += FREEZE_HZ;
	freeze_step(&w, now, 2, 0, 1);		/* started */
	run(&w, &now, 25, 2, 0, 1, &news, &overs);
	run(&w, &now, 60, 2, 0, 0, &news, &overs);
	CHECK(news == 0);
	run(&w, &now, 25, 2, 0, 1, &news, &overs);
	CHECK(news == 0);
	run(&w, &now, 5, 2, 0, 1, &news, &overs);
	CHECK(news == 1);
}

static void test_freeze_gap(void)
{
	struct freeze_watch w;
	unsigned long now = 0;
	int news = 0, overs = 0;

	/* the presenter itself did not run for 40 s (whole Amiga busy): not a Mac freeze */
	freeze_init(&w);
	now += FREEZE_HZ;
	freeze_step(&w, now, 1, 0, 1);
	now += FREEZE_HZ;
	freeze_step(&w, now, 2, 0, 1);
	now += 40 * FREEZE_HZ;
	CHECK(freeze_step(&w, now, 2, 0, 1) == FREEZE_NONE);
	/* watched from there: 30 s more are needed */
	run(&w, &now, 29, 2, 0, 1, &news, &overs);
	CHECK(news == 0);
	run(&w, &now, 1, 2, 0, 1, &news, &overs);
	CHECK(news == 1);

	/* too few looks (one every 4 s): needs FREEZE_MIN_SAMPLES */
	freeze_init(&w);
	now = 0;
	news = 0;
	now += FREEZE_HZ;
	freeze_step(&w, now, 1, 0, 1);
	now += FREEZE_HZ;
	freeze_step(&w, now, 2, 0, 1);
	{
		int i, r;
		for (i = 0; i < 10; i++) {		/* 40 s, 10 looks */
			now += 4 * FREEZE_HZ;
			r = freeze_step(&w, now, 2, 0, 1);
			if (r == FREEZE_NEW)
				news++;
		}
	}
	CHECK(news == 0);
}

static void test_cpu(void)
{
	CHECK(!strcmp(report_cpu_name(0), "68000"));
	CHECK(!strcmp(report_cpu_name(RL_AFF_68010 | RL_AFF_68020), "68020"));
	CHECK(!strcmp(report_cpu_name(0x8f), "68060"));
	CHECK(!strcmp(report_cpu_name(0x40f), "68080 (Apollo, Vampire)"));
	CHECK(!strcmp(report_fpu_name(RL_AFF_68040 | RL_AFF_FPU40), "on-chip FPU"));
	CHECK(!strcmp(report_fpu_name(RL_AFF_68040), "none"));		/* 68LC040 */
	CHECK(!strcmp(report_fpu_name(RL_AFF_68030 | RL_AFF_68881 | RL_AFF_68882), "68882"));
}

static void test_hints(void)
{
	CHECK(report_hw_hint("devicetree.resource") && strstr(report_hw_hint("devicetree.resource"), "Emu68"));
	CHECK(report_hw_hint("Emu68-VC4.card") != 0);
	CHECK(report_hw_hint("brcm-sdhc.device") && !strcmp(report_hw_hint("brcm-sdhc.device"), "PiStorm"));
	CHECK(report_hw_hint("SAGA.card") && strstr(report_hw_hint("SAGA.card"), "Vampire"));
	CHECK(report_hw_hint("uaegfx.card") && strstr(report_hw_hint("uaegfx.card"), "UAE"));
	CHECK(report_hw_hint("exec.library") == 0);
	CHECK(report_hw_hint("") == 0);
}

static void test_copy_start(void)
{
	CHECK(report_copy_start(0, REPORT_LOG_MAX) == 0);
	CHECK(report_copy_start(1000, REPORT_LOG_MAX) == 0);
	CHECK(report_copy_start(REPORT_LOG_MAX, REPORT_LOG_MAX) == 0);
	CHECK(report_copy_start(REPORT_LOG_MAX + 7, REPORT_LOG_MAX) == 7);
	CHECK(report_copy_start(2UL << 30, REPORT_LOG_MAX) == (2UL << 30) - REPORT_LOG_MAX);
}

int main(void)
{
	test_freeze();
	test_freeze_not_running();
	test_freeze_gap();
	test_cpu();
	test_hints();
	test_copy_start();
	if (fails) {
		printf("report_test: %d failures\n", fails);
		return 1;
	}
	printf("report_test: all passed\n");
	return 0;
}
