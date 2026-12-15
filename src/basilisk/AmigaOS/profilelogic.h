/*
 *  profilelogic.h - the arithmetic of the sampling profiler (pref profile)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  No system calls: used by profile_amiga.cpp and tests/profile_test.c. All
 *  times are 32 bit E clock values or differences of them.
 */
#ifndef PROFILELOGIC_H
#define PROFILELOGIC_H

#define PL_TASKS 32
#define PL_NAME 32
#define PL_OPS 96
#define PL_HOT 48
#define PL_BUCKETS 9

/* Where a running emulation task was, from the exception frame */
enum { PW_ROM, PW_RAM, PW_AMITOSH, PW_KICK, PW_OTHER, PW_TRAP_PRIV, PW_TRAP_ALINE, PW_TRAP_ILL, PW_TRAP_OTHER, PW_UNKNOWN, PW_COUNT };

/* Latencies: signal to exception handler, handler to EMUL_OP_IRQ, signal to EMUL_OP_IRQ */
enum { PL_SIG_ENTER, PL_ENTER_RUN, PL_SIG_RUN, PL_LATS };

/* Why a further interrupt found the previous one still unserved */
enum { PR_NOT_SCHEDULED, PR_NOT_TAKEN, PR_MASK_EMULOP, PR_MASK_SR, PR_IN_HANDLER, PR_REASONS };

struct pl_task { const void *task; int pri; unsigned int n; char name[PL_NAME]; };
struct pl_hot { unsigned int addr, n; };

struct pl_stats {
	unsigned int samples, idle, cost, eclocks;	/* eclocks: length of the window */
	unsigned int disp, idlecnt;					/* ExecBase DispCount / IdleCount deltas */
	struct pl_task tasks[PL_TASKS];
	unsigned int tasks_lost;
	/* the emulation task, every sample */
	unsigned int run, ready, wait;
	unsigned int ready_inop, wait_inop, wait_marked;
	/* the emulation task while it was the running task */
	unsigned int where[PW_COUNT];
	unsigned int inop_mac, inop_host;			/* in an EmulOp: running Mac code / anything else */
	unsigned int ops[PL_OPS];
	unsigned int sr0, sr1, srhi;				/* Mac interrupt mask outside EmulOps */
	unsigned int inirq;							/* inside the emulated interrupt handler */
	struct pl_hot hot[PL_HOT];
	/* emulated interrupts */
	unsigned int signals, in_handler_sigs, enters, masked_op, masked_sr, delivered, runs, runs60;
	unsigned int lost[PR_REASONS];
	unsigned int hist[PL_LATS][PL_BUCKETS], latmax[PL_LATS];
	unsigned int handler_n, handler_total, handler_max;
	/* presenter */
	unsigned int frames, painted, bands, v_total, v_copy, v_convert, v_blit, v_max, v_busy;
	/* presenter schedule (present_sched.h): bands of the frame at each tick, bands looked at,
	   due but left for later, ticks with the busy budget, cursor areas that had changed */
	unsigned int vs_all, vs_looked, vs_deferred, vs_busy, vs_cursor;
	/* disk */
	unsigned int reads, writes, d_kb, d_total, d_max;
};

/* Upper limits of the latency buckets in microseconds; the last bucket is open */
static const unsigned int pl_limit_us[PL_BUCKETS - 1] = { 100, 500, 1000, 2000, 5000, 10000, 20000, 50000 };

static inline void pl_limits(unsigned int freq, unsigned int *lim)
{
	int i;
	for (i = 0; i < PL_BUCKETS - 1; i++)
		lim[i] = (unsigned int)((unsigned long long)pl_limit_us[i] * freq / 1000000u);
}

static inline int pl_bucket(const unsigned int *lim, unsigned int t)
{
	int i = 0;
	while (i < PL_BUCKETS - 1 && t >= lim[i])
		i++;
	return i;
}

/*
 *  The exception frame at the top of the supervisor stack (format $0, 68020+):
 *  sr = status register, fmt = format/vector word. Only a frame that came from
 *  user mode tells where the task was. Returns a PW_ value; PW_OTHER means "an
 *  interrupt, classify the PC".
 */
static inline int pl_frame(unsigned int sr, unsigned int fmt)
{
	unsigned int vec = fmt & 0x0fff;
	if ((sr & 0x2000) || (fmt >> 12) != 0)
		return PW_UNKNOWN;
	if (vec >= 0x64 && vec <= 0x7c)
		return PW_OTHER;
	if (vec == 0x20)
		return PW_TRAP_PRIV;
	if (vec == 0x28)
		return PW_TRAP_ALINE;
	if (vec == 0x10)
		return PW_TRAP_ILL;
	return PW_TRAP_OTHER;
}

static inline void pl_count_task(struct pl_task *t, unsigned int *lost, const void *task, int pri, const char *name, const char *cmd, int cmdlen, unsigned int n)
{
	int i, k = 0;
	for (i = 0; i < PL_TASKS && t[i].task; i++)
		if (t[i].task == task) {
			t[i].n += n;
			t[i].pri = pri;
			return;
		}
	if (i == PL_TASKS) {
		*lost += n;
		return;
	}
	t[i].task = task;
	t[i].pri = pri;
	t[i].n = n;
	while (name && *name && k < PL_NAME - 1)
		t[i].name[k++] = *name++;
	if (cmd && cmdlen > 0 && k < PL_NAME - 2) {
		t[i].name[k++] = ':';
		/* the file part of the command name */
		int from = 0, j;
		for (j = 0; j < cmdlen; j++)
			if (cmd[j] == '/' || cmd[j] == ':')
				from = j + 1;
		for (j = from; j < cmdlen && k < PL_NAME - 1; j++)
			t[i].name[k++] = cmd[j];
	}
	t[i].name[k] = 0;
}

/* A small table of frequent addresses; a full one drops the rarest entry's count by one */
static inline void pl_count_hot(struct pl_hot *h, unsigned int addr, unsigned int n)
{
	int i, low = 0;
	for (i = 0; i < PL_HOT; i++) {
		if (h[i].n && h[i].addr == addr) {
			h[i].n += n;
			return;
		}
		if (h[i].n < h[low].n)
			low = i;
	}
	if (h[low].n <= n) {
		h[low].addr = addr;
		h[low].n = n;
	} else
		h[low].n -= n;
}

/* Index of the largest count not yet taken ("done" is a flag array), -1 when none is left */
static inline int pl_next_max(const unsigned int *n, int stride, int count, unsigned char *done)
{
	int i, best = -1;
	unsigned int bv = 0;
	for (i = 0; i < count; i++) {
		unsigned int v = n[i * stride];
		if (!done[i] && v > bv) {
			bv = v;
			best = i;
		}
	}
	if (best >= 0)
		done[best] = 1;
	return best;
}

/* part of total in tenths of a percent */
static inline unsigned int pl_permille(unsigned int part, unsigned int total)
{
	return total ? (unsigned int)(((unsigned long long)part * 1000 + total / 2) / total) : 0;
}

static inline void pl_add(struct pl_stats *to, const struct pl_stats *from)
{
	int i, j;
#define PL_ADD(f) to->f += from->f
#define PL_MAX(f) do { if (from->f > to->f) to->f = from->f; } while (0)
	PL_ADD(samples); PL_ADD(idle); PL_ADD(cost); PL_ADD(eclocks); PL_ADD(disp); PL_ADD(idlecnt);
	for (i = 0; i < PL_TASKS && from->tasks[i].task; i++)
		pl_count_task(to->tasks, &to->tasks_lost, from->tasks[i].task, from->tasks[i].pri, from->tasks[i].name, 0, 0, from->tasks[i].n);
	PL_ADD(tasks_lost);
	PL_ADD(run); PL_ADD(ready); PL_ADD(wait); PL_ADD(ready_inop); PL_ADD(wait_inop); PL_ADD(wait_marked);
	for (i = 0; i < PW_COUNT; i++) PL_ADD(where[i]);
	PL_ADD(inop_mac); PL_ADD(inop_host);
	for (i = 0; i < PL_OPS; i++) PL_ADD(ops[i]);
	PL_ADD(sr0); PL_ADD(sr1); PL_ADD(srhi); PL_ADD(inirq);
	for (i = 0; i < PL_HOT; i++)
		if (from->hot[i].n)
			pl_count_hot(to->hot, from->hot[i].addr, from->hot[i].n);
	PL_ADD(signals); PL_ADD(in_handler_sigs); PL_ADD(enters); PL_ADD(masked_op); PL_ADD(masked_sr);
	PL_ADD(delivered); PL_ADD(runs); PL_ADD(runs60);
	for (i = 0; i < PR_REASONS; i++) PL_ADD(lost[i]);
	for (i = 0; i < PL_LATS; i++) {
		for (j = 0; j < PL_BUCKETS; j++) PL_ADD(hist[i][j]);
		PL_MAX(latmax[i]);
	}
	PL_ADD(handler_n); PL_ADD(handler_total); PL_MAX(handler_max);
	PL_ADD(frames); PL_ADD(painted); PL_ADD(bands); PL_ADD(v_total); PL_ADD(v_copy); PL_ADD(v_convert);
	PL_ADD(v_blit); PL_MAX(v_max); PL_ADD(v_busy);
	PL_ADD(vs_all); PL_ADD(vs_looked); PL_ADD(vs_deferred); PL_ADD(vs_busy); PL_ADD(vs_cursor);
	PL_ADD(reads); PL_ADD(writes); PL_ADD(d_kb); PL_ADD(d_total); PL_MAX(d_max);
#undef PL_ADD
#undef PL_MAX
}

/*
 *  One emulated interrupt on its way: signal sent -> task exception handler
 *  entered -> (masked, or) Mac handler called -> EMUL_OP_IRQ reached.
 */
enum { PI_IDLE, PI_SIGNALLED, PI_MASKED, PI_DELIVERED };

struct pl_irq {
	int state, entered, in_handler;
	unsigned int t_sig, t_enter, t_deliver;
};

static inline void pl_lat(struct pl_stats *s, const unsigned int *lim, int which, unsigned int t)
{
	s->hist[which][pl_bucket(lim, t)]++;
	if (t > s->latmax[which])
		s->latmax[which] = t;
}

/* "ready": the task waits for the CPU; "pair": signals closer than this are one */
static inline void pl_irq_signal(struct pl_irq *q, struct pl_stats *s, unsigned int now, int ready, int in_emulop, unsigned int pair)
{
	if (q->state != PI_IDLE && now - q->t_sig < pair)
		return;
	s->signals++;
	if (q->in_handler > 0)
		s->in_handler_sigs++;
	if (q->state == PI_IDLE) {
		q->state = PI_SIGNALLED;
		q->entered = 0;
		q->t_sig = now;
		return;
	}
	int r;
	if (q->in_handler > 0)
		r = PR_IN_HANDLER;
	else if (q->state == PI_MASKED)
		r = in_emulop ? PR_MASK_EMULOP : PR_MASK_SR;
	else
		r = ready ? PR_NOT_SCHEDULED : PR_NOT_TAKEN;
	s->lost[r]++;
}

static inline void pl_irq_enter(struct pl_irq *q, struct pl_stats *s, const unsigned int *lim, unsigned int now, int nest)
{
	s->enters++;
	if (!nest)
		q->in_handler = 0;		/* without nestirq a new exception proves the last handler is gone */
	if (q->state != PI_IDLE && !q->entered) {
		q->entered = 1;
		q->t_enter = now;
		pl_lat(s, lim, PL_SIG_ENTER, now - q->t_sig);
	}
}

static inline void pl_irq_masked(struct pl_irq *q, struct pl_stats *s, int in_emulop)
{
	if (in_emulop)
		s->masked_op++;
	else
		s->masked_sr++;
	if (q->state != PI_IDLE)
		q->state = PI_MASKED;
}

static inline void pl_irq_deliver(struct pl_irq *q, struct pl_stats *s, unsigned int now)
{
	s->delivered++;
	q->in_handler++;
	q->t_deliver = now;
	if (q->state != PI_IDLE)
		q->state = PI_DELIVERED;
}

static inline void pl_irq_run(struct pl_irq *q, struct pl_stats *s, const unsigned int *lim, unsigned int now, int had60)
{
	s->runs++;
	if (had60)
		s->runs60++;
	if (q->state == PI_IDLE)
		return;
	pl_lat(s, lim, PL_SIG_RUN, now - q->t_sig);
	if (q->entered)
		pl_lat(s, lim, PL_ENTER_RUN, now - q->t_enter);
	q->state = PI_IDLE;
}

static inline void pl_irq_return(struct pl_irq *q, struct pl_stats *s, unsigned int now)
{
	if (q->in_handler <= 0)
		return;
	q->in_handler--;
	unsigned int t = now - q->t_deliver;
	s->handler_n++;
	s->handler_total += t;
	if (t > s->handler_max)
		s->handler_max = t;
}

#endif
