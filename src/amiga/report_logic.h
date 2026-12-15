/*
 *  report_logic.h - the pure parts of "Send report" and of the freeze report
 *  (src/amiga/report.c, video_amiga.cpp). No Amiga calls: tests/report_test.c
 *  runs them on the Mac.
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#ifndef AMITOSH_REPORT_LOGIC_H
#define AMITOSH_REPORT_LOGIC_H

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 *  Freeze watch. The presenter process feeds it the Mac's Ticks (low memory
 *  $16a) and the EmulOp count about once a second. When Ticks have not moved
 *  for FREEZE_SECS while the Mac should be running, freeze_step says
 *  FREEZE_NEW once; when Ticks move again it says FREEZE_OVER and the next
 *  stall can be reported again. Time is in 1/50 s (DateStamp ticks).
 *
 *  A gap between two calls of more than FREEZE_GAP (the presenter itself did
 *  not run: the whole Amiga was busy) restarts the count, so a stall is only
 *  reported when it was watched all the way, with at least FREEZE_MIN_SAMPLES
 *  looks at the counter.
 * ------------------------------------------------------------------------- */
#define FREEZE_HZ 50
#define FREEZE_SECS 30
#define FREEZE_GAP (5 * FREEZE_HZ)
#define FREEZE_MIN_SAMPLES 20

enum { FREEZE_NONE = 0, FREEZE_NEW, FREEZE_OVER };

struct freeze_watch {
	int init;				/* a first value was seen */
	int started;			/* Ticks moved at least once (the Mac is past its earliest boot) */
	int reported;			/* this stall was reported */
	unsigned long last_ticks;
	unsigned long since;	/* when Ticks last moved (or watching restarted) */
	unsigned long last_now;	/* the previous call */
	unsigned long samples;	/* calls since then */
	unsigned long ops_since;	/* EmulOp count when Ticks last moved */
	unsigned long count;	/* stalls reported in this run */
	unsigned long stalled_for;	/* FREEZE_OVER: how long it lasted (1/50 s) */
};

static inline void freeze_init(struct freeze_watch *w)
{
	memset(w, 0, sizeof(*w));
}

/* running: the Mac has started and nobody asked it to stop (no quit, no shutdown) */
static inline int freeze_step(struct freeze_watch *w, unsigned long now, unsigned long ticks,
	unsigned long ops, int running)
{
	int gap = w->init && (now - w->last_now) > FREEZE_GAP;
	w->last_now = now;
	if (!w->init || !running) {
		w->init = 1;
		w->last_ticks = ticks;
		w->since = now;
		w->samples = 0;
		w->ops_since = ops;
		return FREEZE_NONE;
	}
	if (ticks != w->last_ticks) {
		int was = w->reported;
		w->stalled_for = now - w->since;
		w->started = 1;
		w->last_ticks = ticks;
		w->since = now;
		w->samples = 0;
		w->ops_since = ops;
		w->reported = 0;
		return was ? FREEZE_OVER : FREEZE_NONE;
	}
	if (gap && !w->reported) {
		w->since = now;
		w->samples = 0;
		w->ops_since = ops;
		return FREEZE_NONE;
	}
	w->samples++;
	if (w->started && !w->reported && now - w->since >= (unsigned long)FREEZE_SECS * FREEZE_HZ &&
			w->samples >= FREEZE_MIN_SAMPLES) {
		w->reported = 1;
		w->count++;
		return FREEZE_NEW;
	}
	return FREEZE_NONE;
}

/* ---------------------------------------------------------------------------
 *  Machine description
 * ------------------------------------------------------------------------- */

/* exec AttnFlags bits (exec/execbase.h); 1 << 10 is the Apollo 68080 (Vampire) */
#define RL_AFF_68010 (1u << 0)
#define RL_AFF_68020 (1u << 1)
#define RL_AFF_68030 (1u << 2)
#define RL_AFF_68040 (1u << 3)
#define RL_AFF_68881 (1u << 4)
#define RL_AFF_68882 (1u << 5)
#define RL_AFF_FPU40 (1u << 6)
#define RL_AFF_68060 (1u << 7)
#define RL_AFF_68080 (1u << 10)

static inline const char *report_cpu_name(unsigned long attn)
{
	if (attn & RL_AFF_68080)
		return "68080 (Apollo, Vampire)";
	if (attn & RL_AFF_68060)
		return "68060";
	if (attn & RL_AFF_68040)
		return "68040";
	if (attn & RL_AFF_68030)
		return "68030";
	if (attn & RL_AFF_68020)
		return "68020";
	if (attn & RL_AFF_68010)
		return "68010";
	return "68000";
}

static inline const char *report_fpu_name(unsigned long attn)
{
	if ((attn & (RL_AFF_68040 | RL_AFF_68060)) && (attn & RL_AFF_FPU40))
		return "on-chip FPU";
	if (attn & RL_AFF_68882)
		return "68882";
	if (attn & RL_AFF_68881)
		return "68881";
	return "none";
}

/* Names of loaded libraries, devices and resources that point at the hardware:
   PiStorm/Emu68, Vampire (SAGA), UAE. Returns the hint or NULL. Case-insensitive. */
static inline int rl_has(const char *s, const char *sub)
{
	size_t n = strlen(sub), i, k;
	for (i = 0; s[i]; i++) {
		for (k = 0; k < n && s[i + k]; k++) {
			char a = s[i + k], b = sub[k];
			if (a >= 'A' && a <= 'Z')
				a += 32;
			if (b >= 'A' && b <= 'Z')
				b += 32;
			if (a != b)
				break;
		}
		if (k == n)
			return 1;
	}
	return 0;
}

static inline const char *report_hw_hint(const char *name)
{
	if (rl_has(name, "emu68") || rl_has(name, "devicetree"))
		return "Emu68 (PiStorm)";
	if (rl_has(name, "pistorm") || rl_has(name, "brcm-sdhc") || rl_has(name, "vc4"))
		return "PiStorm";
	if (rl_has(name, "saga") || rl_has(name, "vampire"))
		return "Vampire (SAGA)";
	if (rl_has(name, "uae"))
		return "UAE (emulator)";
	return 0;
}

/* ---------------------------------------------------------------------------
 *  Files: only the end of a log is copied (REPORT_LOG_MAX), so a runaway log
 *  cannot fill the disk. report_copy_start: where copying starts in a file of
 *  size bytes.
 * ------------------------------------------------------------------------- */
#define REPORT_LOG_MAX (512UL * 1024)

static inline unsigned long report_copy_start(unsigned long size, unsigned long max)
{
	return size > max ? size - max : 0;
}

#ifdef __cplusplus
}
#endif
#endif
