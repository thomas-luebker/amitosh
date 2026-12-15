/*
 *  report.h - "Send report" (SYS:Amitosh-Report.lha) and the freeze report
 *  (SYS:Amitosh-Freeze.txt). See report.c.
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#ifndef AMITOSH_REPORT_H
#define AMITOSH_REPORT_H

#ifdef __cplusplus
extern "C" {
#endif

#define REPORT_ARCHIVE "SYS:Amitosh-Report.lha"
#define REPORT_DRAWER "SYS:Amitosh-Report"
#define FREEZE_FILE "SYS:Amitosh-Freeze.txt"
#define REPORT_ISSUES "https://github.com/thomas-luebker/amitosh/issues"

/* Make the report now, in the calling process (DOS context: never from Mac
   context or an interrupt). why: who asked ("settings window", "hotkey", ...).
   msg gets a few sentences for the user: where the report is, what is in it.
   Returns 1 when a report was written, 0 if not (msg says why). */
int report_make(const char *why, char *msg, int max);

/* The emulator fills this in while the Mac runs: a few lines about its state
   for machine.txt (called in the process that makes the report). */
typedef int (*report_state_fn)(char *out, int max);
extern report_state_fn report_state_hook;

/* Background worker (one normal process at a time). report_start: make the
   report in the worker; 0 = a worker is still busy. report_result: 1 when a
   finished report's message is waiting (taken by this call). */
int report_start(const char *why);
int report_result(char *msg, int max);
/* Write text to SYS:Amitosh-Freeze.txt and flush the volume, in the worker.
   The text is copied. 0 = busy (try again later). */
int freeze_write_start(const char *text, int len);
int report_busy(void);
/* At the quit: wait (up to secs) for a running worker. 1 = none running */
int report_wait(int secs);

#ifdef __cplusplus
}
#endif
#endif
