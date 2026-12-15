/*
 *  kprintf.c - debug output to the serial port
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  The toolchain ships no libdebug. This formats with exec's RawDoFmt and
 *  writes through RawPutChar, so it is safe where stdio is not (use %ld).
 */

#include <exec/types.h>
#include <proto/exec.h>
#include <stdarg.h>

/* RawDoFmt output hook: character in d0, RawPutChar is exec LVO -516 */
static const UWORD put_serial[] = {
	0x2f0e,                 /* move.l  a6,-(sp)   */
	0x2c78, 0x0004,         /* movea.l 4.w,a6     */
	0x4a00,                 /* tst.b   d0         */
	0x6704,                 /* beq.s   skip       */
	0x4eae, 0xfdfc,         /* jsr     -516(a6)   */
	0x2c5f,                 /* movea.l (sp)+,a6   */
	0x4e75                  /* rts                */
};

void kprintf(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	RawDoFmt((CONST_STRPTR)format, (APTR)args, (void (*)())put_serial, NULL);
	va_end(args);
}

/*
 *  Host log for testers (pref "log", Shell word/tool type LOG, or ENV:Amitosh-Log).
 *  A line is written by opening the file, appending and closing it again, so
 *  everything up to the last line survives a freeze or a crash. Lines logged
 *  before the decision is made (the prefs are not read yet) are kept in a small
 *  buffer and written when logging is switched on. Call from DOS-safe context
 *  only: the main task before the stack swap, or another process. Never from
 *  Mac context (an interrupt handler, emul_op). Uses RawDoFmt: use %ld.
 */
#include <proto/dos.h>
#include <proto/exec.h>
#include <exec/semaphores.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/var.h>
#include <string.h>

#define HLOG_FILE "RAM:Amitosh-Host.log"
/* Tester builds: some of the lines also go to the boot disk, so they survive a crash and reset.
   Only a few: FFS does not like to be written all the time when the machine may be reset.
   The path can be changed with ENV:Amitosh-LogFile. */
#define HLOG_DISK "SYS:Amitosh-Host.log"
#define HLOG_DISK_OLD "SYS:Amitosh-Host.old"
static char hl_disk[112] = HLOG_DISK;
static char hl_disk_old[120] = HLOG_DISK_OLD;
static volatile int hl_force_disk = 0;	/* set around a heartbeat block that goes to disk */
static volatile int hl_sync = 0;		/* quit: flush the disk's buffers after every disk line */
static int hl_state = 0;			/* 0 undecided, 1 on, -1 off */
static char hl_pend[1500];
static int hl_pend_n = 0;
static const UWORD hl_put[] = { 0x16c0, 0x4e75 };	/* move.b d0,(a3)+ ; rts */

/* Several processes log (main task, presenter, ...). Open/Seek/Write/Close is not atomic: without
   this semaphore two lines overwrote each other (a HEARTBEAT line lost its beginning). */
static struct SignalSemaphore hl_sem;
static int hl_sem_ready = 0;

static void hl_append(const char *name, const char *text, int n)
{
	BPTR f = Open((STRPTR)name, MODE_READWRITE);
	if (f) {
		Seek(f, 0, OFFSET_END);
		Write(f, (APTR)text, n);
		Close(f);
	}
}

/* The last lines in memory, for the freeze report (SYS:Amitosh-Freeze.txt): it is put together
   without reading a file. Copied under Forbid: any process may log. */
#define HL_TAIL 20
#define HL_TAIL_LEN 320
static char hl_tail[HL_TAIL][HL_TAIL_LEN];
static ULONG hl_tail_n = 0;

static void hl_remember(const char *text, int n)
{
	char *d;
	if (n > HL_TAIL_LEN - 1)
		n = HL_TAIL_LEN - 1;
	Forbid();
	d = hl_tail[hl_tail_n % HL_TAIL];
	memcpy(d, text, n);
	d[n] = 0;
	if (n > 0 && d[n - 1] != '\n' && n < HL_TAIL_LEN - 1) {	/* cut: still one line */
		d[n] = '\n';
		d[n + 1] = 0;
	}
	hl_tail_n++;
	Permit();
}

/* The last (up to 20) logged lines, oldest first, as text. No DOS call. Returns the length. */
int hlog_tail_copy(char *dst, int max)
{
	int n = 0;
	ULONG i, first;
	if (max <= 0)
		return 0;
	Forbid();
	first = hl_tail_n > HL_TAIL ? hl_tail_n - HL_TAIL : 0;
	for (i = first; i < hl_tail_n; i++) {
		const char *s = hl_tail[i % HL_TAIL];
		while (*s && n < max - 1)
			dst[n++] = *s++;
	}
	Permit();
	dst[n] = 0;
	return n;
}

/* Where the disk copy of the log goes (SYS:Amitosh-Host.log unless ENV:Amitosh-LogFile says otherwise) */
const char *hlog_disk_name(int old)
{
	return old ? hl_disk_old : hl_disk;
}

static void hl_write(const char *text, int n, int disk)
{
	if (!hl_sem_ready) {
		InitSemaphore(&hl_sem);
		hl_sem_ready = 1;
	}
	hl_remember(text, n);
	ObtainSemaphore(&hl_sem);
	hl_append(HLOG_FILE, text, n);
	if (disk) {
		hl_append(hl_disk, text, n);
		if (hl_sync) {
			/* Close() alone can leave the data in the file system's buffers, and
			   a reset in the next second loses it: the last quit step must be there */
			struct DevProc *dp = GetDeviceProc((STRPTR)hl_disk, NULL);
			if (dp) {
				DoPkt(dp->dvp_Port, ACTION_FLUSH, 0, 0, 0, 0, 0);
				FreeDeviceProc(dp);
			}
		}
	}
	ReleaseSemaphore(&hl_sem);
}

/* The lines the disk file always gets */
static int hl_for_disk(const char *line)
{
	return !strncmp(line, "INIT", 4) || !strncmp(line, "QUIT", 4) || !strncmp(line, "PRESENTER", 9) ||
		!strncmp(line, "WARNING", 7) || !strncmp(line, "ERROR", 5) || !strncmp(line, "CPU", 3);
}

void hlog_disk_block(int on)
{
	hl_force_disk = on;
}

/* on: every line that goes to the disk file is flushed to the disk at once (quit steps) */
void hlog_sync(int on)
{
	hl_sync = on;
}

void hlog(const char *format, ...)
{
	char line[400];		/* RawDoFmt does not bound its output: the HEARTBEAT line is ~250 bytes with 10-digit numbers */
	char out[440];
	va_list args;
	struct DateStamp ds;
	long secs, n;
	if (hl_state < 0)
		return;
	va_start(args, format);
	RawDoFmt((CONST_STRPTR)format, (APTR)args, (void (*)())hl_put, line);
	va_end(args);
	line[sizeof(line) - 1] = 0;
	DateStamp(&ds);
	secs = (ds.ds_Minute % 60) * 60 + ds.ds_Tick / 50;
	{
		static const UWORD put2[] = { 0x16c0, 0x4e75 };
		long a[3];
		a[0] = secs / 60;
		a[1] = secs % 60;
		a[2] = (long)line;
		RawDoFmt((CONST_STRPTR)"[%02ld:%02ld] %s\n", (APTR)a, (void (*)())put2, out);
	}
	out[sizeof(out) - 1] = 0;
	n = strlen(out);
	if (hl_state == 0) {
		if (hl_pend_n + n < (int)sizeof(hl_pend)) {
			memcpy(hl_pend + hl_pend_n, out, n);
			hl_pend_n += n;
		}
		return;
	}
	hl_write(out, n, hl_force_disk || hl_for_disk(line));
}

/*
 *  mlog: like hlog but callable from Mac context (EmulOp, ROM patch code), where
 *  there must be no DOS call. The line is only formatted into a small queue here;
 *  hlog_flush_deferred() (presenter process, or after the quit) writes it.
 */
#define ML_LINES 8
#define ML_LEN 300
static char ml_queue[ML_LINES][ML_LEN];
static volatile ULONG ml_in = 0, ml_out = 0;

void mlog(const char *format, ...)
{
	va_list args;
	if (hl_state < 0)
		return;
	Forbid();
	if (ml_in - ml_out < ML_LINES) {
		va_start(args, format);
		RawDoFmt((CONST_STRPTR)format, (APTR)args, (void (*)())hl_put, ml_queue[ml_in % ML_LINES]);
		va_end(args);
		ml_queue[ml_in % ML_LINES][ML_LEN - 1] = 0;
		ml_in++;
	}
	Permit();
}

/* Called by the presenter process and by the main task at the quit, at the same time
   at times: each line is taken off the queue under Forbid. Before, both could read the
   same ml_out and both increment it; ml_out then passed ml_in and "ml_out != ml_in" held
   for 4 billion lines: the 8 queue slots were written to the logs over and over (seen on
   FS-UAE at a quit, 2026-12-09), the quit stalled and the log files grew without end. */
void hlog_flush_deferred(void)
{
	char line[ML_LEN];
	for (;;) {
		Forbid();
		if ((LONG)(ml_in - ml_out) <= 0) {
			ml_out = ml_in;
			Permit();
			break;
		}
		memcpy(line, ml_queue[ml_out % ML_LINES], ML_LEN);
		ml_out++;
		Permit();
		line[ML_LEN - 1] = 0;
		hlog("%s", line);
	}
}

/* Crash report: copy the queued lines that are not written yet (no DOS, nothing taken off the queue) */
int hlog_deferred_copy(char *dst, int max)
{
	int n = 0;
	ULONG i;
	for (i = ml_out; (LONG)(ml_in - i) > 0 && i - ml_out < ML_LINES; i++) {
		const char *s = ml_queue[i % ML_LINES];
		while (*s && n < max - 1)
			dst[n++] = *s++;
		if (n >= max - 1)
			break;
		dst[n++] = '\n';
	}
	return n;
}

int hlog_enabled(void)
{
	return hl_state > 0;
}

/* on: start (or refuse) logging; flushes what was buffered before */
void hlog_decide(int on)
{
	if (hl_state != 0)
		return;
	hl_state = on ? 1 : -1;
	if (on) {
		char var[104];
		long len = GetVar((STRPTR)"Amitosh-LogFile", (STRPTR)var, sizeof(var), GVF_GLOBAL_ONLY);
		while (len > 0 && (var[len - 1] == ' ' || var[len - 1] == '\n'))
			var[--len] = 0;
		if (len > 0) {
			strcpy(hl_disk, var);
			strcpy(hl_disk_old, var);
			strcat(hl_disk_old, ".old");
		}
		/* A second start that is about to be refused must not wipe the running Amitosh's log */
		if (FindPort((STRPTR)"Amitosh Running")) {
			hl_write("--- second Amitosh start (will be refused) ---\n", 47, 1);
		} else {
			DeleteFile((STRPTR)HLOG_FILE);
			/* keep the previous run: after a crash the user starts again before sending it */
			DeleteFile((STRPTR)hl_disk_old);
			Rename((STRPTR)hl_disk, (STRPTR)hl_disk_old);
			hl_write("--- Amitosh host log ---\n", 25, 1);
		}
		if (hl_pend_n)
			hl_write(hl_pend, hl_pend_n, 1);
	}
	hl_pend_n = 0;
}

#if defined(AMITOSH_QUITLOG) && !defined(AMITOSH_VIDLOG)
/*  Exit-path trace: serial only (no DOS), safe from any stack. */
void kvlog(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	RawDoFmt((CONST_STRPTR)format, (APTR)args, (void (*)())put_serial, NULL);
	va_end(args);
}
#endif

#ifdef AMITOSH_VIDLOG
/*  File logger for debug builds: appends to Data:amitosh/vid.log (use %ld) */
#include <proto/dos.h>
#include <dos/dos.h>
static const UWORD put_buffer[] = { 0x16c0, 0x4e75 };	/* move.b d0,(a3)+ ; rts */

void vlog(const char *format, ...);
/*  Both: serial and file */
void kvlog(const char *format, ...)
{
	va_list args, args2;
	va_start(args, format);
	va_copy(args2, args);
	RawDoFmt((CONST_STRPTR)format, (APTR)args, (void (*)())put_serial, NULL);
	va_end(args);
	/* the file half goes through a second formatting inside vlog */
	{
		static char b2[256];
		RawDoFmt((CONST_STRPTR)format, (APTR)args2, (void (*)())put_buffer, b2);
		b2[sizeof(b2) - 1] = 0;
		vlog("%s", b2);
	}
	va_end(args2);
}

void vlog(const char *format, ...)
{
	static char buf[256];
	va_list args;
	BPTR f;
	va_start(args, format);
	RawDoFmt((CONST_STRPTR)format, (APTR)args, (void (*)())put_buffer, buf);
	va_end(args);
	buf[sizeof(buf) - 1] = 0;
	if ((f = Open((STRPTR)"Data:amitosh/vid.log", MODE_READWRITE)) != 0) {
		long n = 0;
		while (buf[n]) n++;
		Seek(f, 0, OFFSET_END);
		Write(f, buf, n);
		Close(f);
	}
}
#endif
