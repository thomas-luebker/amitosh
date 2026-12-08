/* Host test of src/basilisk/AmigaOS/profilelogic.h (pref profile) */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/profilelogic.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static struct pl_stats s, t;

int main(void)
{
	unsigned int lim[PL_BUCKETS - 1];
	int i;

	pl_limits(709379, lim);
	CHECK(pl_bucket(lim, 0) == 0);
	CHECK(pl_bucket(lim, 80) == 1);			/* 113 us */
	CHECK(pl_bucket(lim, 11800) == 6);		/* 16.6 ms */
	CHECK(pl_bucket(lim, 100000) == PL_BUCKETS - 1);

	CHECK(pl_frame(0x0000, 0x0068) == PW_OTHER);		/* level 2 from user mode */
	CHECK(pl_frame(0x0004, 0x0078) == PW_OTHER);
	CHECK(pl_frame(0x2000, 0x0068) == PW_UNKNOWN);		/* from supervisor mode */
	CHECK(pl_frame(0x0000, 0x2068) == PW_UNKNOWN);		/* not a format 0 frame */
	CHECK(pl_frame(0x0000, 0x0020) == PW_TRAP_PRIV);
	CHECK(pl_frame(0x0000, 0x0028) == PW_TRAP_ALINE);
	CHECK(pl_frame(0x0000, 0x0010) == PW_TRAP_ILL);
	CHECK(pl_frame(0x0000, 0x002c) == PW_TRAP_OTHER);

	{
		static int a, b;
		pl_count_task(s.tasks, &s.tasks_lost, &a, -1, "Background CLI", "Work:Amitosh/Amitosh", 20, 1);
		pl_count_task(s.tasks, &s.tasks_lost, &a, -1, "Background CLI", 0, 0, 2);
		pl_count_task(s.tasks, &s.tasks_lost, &b, 5, "a very long task name that does not fit in the table", "x", 1, 1);
		CHECK(s.tasks[0].n == 3 && !strcmp(s.tasks[0].name, "Background CLI:Amitosh"));
		CHECK(strlen(s.tasks[1].name) == PL_NAME - 1);
		for (i = 0; i < PL_TASKS + 3; i++)
			pl_count_task(s.tasks, &s.tasks_lost, (const char *)&s + i, 0, "t", 0, 0, 1);
		CHECK(s.tasks_lost == 5);
	}

	for (i = 0; i < 1000; i++) {
		pl_count_hot(s.hot, 0x1000, 1);
		pl_count_hot(s.hot, 0x2000 + i * 64, 1);	/* noise must not push it out */
	}
	{
		unsigned char done[PL_HOT];
		memset(done, 0, sizeof(done));
		i = pl_next_max(&s.hot[0].n, 2, PL_HOT, done);
		CHECK(i >= 0 && s.hot[i].addr == 0x1000 && s.hot[i].n > 900);
		CHECK(pl_next_max(&s.hot[0].n, 2, PL_HOT, done) != i);
	}

	CHECK(pl_permille(1, 3) == 333);
	CHECK(pl_permille(5, 0) == 0);
	CHECK(pl_permille(20000000u, 21000000u) == 952);

	/* a normal interrupt */
	struct pl_irq q;
	memset(&q, 0, sizeof(q));
	memset(&s, 0, sizeof(s));
	pl_irq_signal(&q, &s, 1000, 1, 0, 1400);
	pl_irq_signal(&q, &s, 1100, 1, 0, 1400);		/* 1 Hz + 60 Hz together: one */
	CHECK(s.signals == 1);
	pl_irq_enter(&q, &s, lim, 1080, 0);
	pl_irq_deliver(&q, &s, 1090);
	pl_irq_run(&q, &s, lim, 1200, 1);
	pl_irq_return(&q, &s, 3090);
	CHECK(s.hist[PL_SIG_ENTER][1] == 1 && s.latmax[PL_SIG_RUN] == 200 && s.runs60 == 1);
	CHECK(s.handler_n == 1 && s.handler_total == 2000 && q.state == PI_IDLE && q.in_handler == 0);

	/* not scheduled, then masked in an EmulOp, then masked by the Mac */
	pl_irq_signal(&q, &s, 10000, 1, 0, 1400);
	pl_irq_signal(&q, &s, 20000, 1, 0, 1400);
	pl_irq_signal(&q, &s, 30000, 0, 0, 1400);
	CHECK(s.lost[PR_NOT_SCHEDULED] == 1 && s.lost[PR_NOT_TAKEN] == 1);
	pl_irq_enter(&q, &s, lim, 31000, 0);
	pl_irq_masked(&q, &s, 1);
	pl_irq_signal(&q, &s, 40000, 0, 1, 1400);
	pl_irq_signal(&q, &s, 50000, 0, 0, 1400);
	CHECK(s.lost[PR_MASK_EMULOP] == 1 && s.lost[PR_MASK_SR] == 1 && s.masked_op == 1);
	pl_irq_enter(&q, &s, lim, 60000, 0);			/* second entry: latency counted once */
	CHECK(s.latmax[PL_SIG_ENTER] == 21000);
	pl_irq_deliver(&q, &s, 60000);
	pl_irq_signal(&q, &s, 70000, 0, 0, 1400);
	CHECK(s.lost[PR_IN_HANDLER] == 1 && s.in_handler_sigs == 1);
	pl_irq_run(&q, &s, lim, 71000, 0);
	CHECK(s.latmax[PL_SIG_RUN] == 61000 && s.latmax[PL_ENTER_RUN] == 40000);
	pl_irq_enter(&q, &s, lim, 72000, 0);			/* handler that never returned */
	CHECK(q.in_handler == 0);
	pl_irq_return(&q, &s, 73000);
	CHECK(s.handler_n == 1);

	s.samples = 10;
	s.v_max = 5;
	t.v_max = 9;
	pl_add(&t, &s);
	pl_add(&t, &s);
	CHECK(t.samples == 20 && t.v_max == 9 && t.lost[PR_IN_HANDLER] == 2);

	printf(fails ? "profile_test: %d FAILED\n" : "profile_test: ok\n", fails);
	return fails != 0;
}
