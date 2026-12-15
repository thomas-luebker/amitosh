/*
 *  precheck.h - checks before Mac OS is started
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  One function, used by both settings windows (status line / Start) and by
 *  the start-up code in main, so a start from the Shell is checked too. Every
 *  problem is a plain-English sentence that says what is wrong and how to fix
 *  it. Hard problems refuse the start; warnings may be confirmed.
 */
#ifndef AMITOSH_PRECHECK_H
#define AMITOSH_PRECHECK_H

#include <stdio.h>
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_PROBLEMS 10
#define PROBLEM_LEN 420

struct problem {
	int  hard;					/* 1 = cannot start, 0 = warning */
	char text[PROBLEM_LEN];
	char note[40];				/* a warning shown once: its key in ENVARC:Amitosh_notes, else "" */
};

/* The key of the 68060 copyback note */
#define NOTE_COPYBACK "copyback-68060"

/* All problems found, hard ones first. Returns how many (0 = ready to start) */
int  precheck(const struct settings *s, struct problem *out, int max);
/* The user saw the warnings and started anyway: remember the ones shown only once */
void precheck_confirmed(const struct problem *p, int n);
/* How many of them are hard */
int  precheck_hard_count(const struct problem *p, int n);
/* The texts of the hard (hard = 1) or the soft ones, one blank line apart */
void precheck_text(const struct problem *p, int n, int hard, char *out, int outlen);

/* Memory check, pure. needed_mb is the Mac memory; largest and free are the
   largest free block and the total free memory of the kind Amitosh allocates
   from (Fast RAM when there is any). Returns 1 and a sentence in out for a
   problem, else 0. */
static inline int precheck_memory(int needed_mb, unsigned long largest, unsigned long free_bytes,
	int has_fast, char *out, int outlen)
{
	const unsigned long mb = 1024UL * 1024UL;
	unsigned long need = ((unsigned long)needed_mb + 1) * mb;	/* Mac RAM plus 1 MB for the ROM */
	const char *kind = has_fast ? "Fast RAM" : "free memory";

	out[0] = 0;
	if (largest < need) {
		snprintf(out, outlen, "The Mac memory is set to %ld MB, but the largest free block of %s "
			"is only %lu MB. Amitosh would start with less memory than you asked for. "
			"Choose a smaller Mac memory, or quit programs and drivers that use RAM.",
			(long)needed_mb, kind, largest / mb);
		return 1;
	}
	if (free_bytes - need < 4 * mb) {
		snprintf(out, outlen, "The Mac memory of %ld MB would leave only %lu MB of %s for AmigaOS. "
			"At least 4 MB must stay free or the Amiga may run out of memory. "
			"Choose a smaller Mac memory.",
			(long)needed_mb, (free_bytes - need) / mb, kind);
		return 1;
	}
	return 0;
}

#ifdef __cplusplus
}
#endif
#endif
