/*
 *  serial_logic.h - bookkeeping of the serial process (serial_amiga.cpp)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  No system calls: used by serial_amiga.cpp and by tests/serial_test.c.
 *
 *  Why this exists: the quit path of the serial process used CheckIO() to
 *  decide which requests were still at the device, and WaitIO()ed them. On
 *  Kickstart 3.x CheckIO() reports "in progress" for anything whose ln_Type
 *  is not NT_REPLYMSG (and IOF_QUICK is clear), and WaitIO() sleeps until it
 *  is. A request that was never sent (ln_Type 0) therefore looked busy, and
 *  WaitIO() on it never came back: the emulation task waited for the process
 *  for ever (tester log, 0.1.19: frozen in EmulOp 711F SERIAL_CLOSE). We now
 *  count our own requests instead.
 */
#ifndef SERIAL_LOGIC_H
#define SERIAL_LOGIC_H

#define SER_CLOSE_TIMEOUT_MS 2000	/* emulation task waits this long for the process to end */
#define SER_OPEN_TIMEOUT_MS 5000	/* ... to open the device */
#define SER_SEND_TIMEOUT_MS 5000	/* ... to answer a command */
#define SER_ABORT_TIMEOUT_MS 1000	/* process waits this long for aborted requests */
#define SER_ABORT_POLL_MS 20		/* one Delay(1) */
#define SER_QUIT_WAIT_MS 3000		/* at the quit: wait this long for abandoned processes */
#define SER_QUIT_POLL_MS 100		/* one Delay(5) */

/* Requests of the serial process that are at the device (sent, not yet taken back) */
struct ser_io_track {
	unsigned char read_out, write_out;
};

static inline void ser_io_sent(struct ser_io_track *t, int is_write)
{
	if (is_write)
		t->write_out = 1;
	else
		t->read_out = 1;
}

/* The request came back (GetMsg from the reply port, or WaitIO) */
static inline void ser_io_back(struct ser_io_track *t, int is_write)
{
	if (is_write)
		t->write_out = 0;
	else
		t->read_out = 0;
}

static inline int ser_io_any(const struct ser_io_track *t)
{
	return t->read_out || t->write_out;
}

/*
 *  Hand-off of the shared context between the emulation task and the process.
 *  Both functions run under Forbid(). Whoever comes last frees the context.
 */
struct ser_handoff {
	volatile unsigned char ended;		/* process has finished with everything */
	volatile unsigned char abandoned;	/* emulation task stopped waiting for it */
};

/* Process, at its very end: 1 = free the context yourself (nobody waits), 0 = signal the waiter */
static inline int ser_handoff_proc_end(struct ser_handoff *h)
{
	if (h->abandoned)
		return 1;
	h->ended = 1;
	return 0;
}

/* Emulation task, after its wait timed out: 1 = the process is gone after all, free the context; 0 = left to the process */
static inline int ser_handoff_give_up(struct ser_handoff *h)
{
	if (h->ended)
		return 1;
	h->abandoned = 1;
	return 0;
}

/*
 *  Bounded wait: done() is checked before every sleep; sleep() returns 0 once
 *  the time is up. Returns 1 if done, 0 on timeout. A sleep may end early (a
 *  signal for something else); done() decides.
 */
static inline int ser_wait_bounded(int (*done)(void *), void *arg, int (*sleep_fn)(void *), void *sarg)
{
	for (;;) {
		if (done(arg))
			return 1;
		if (!sleep_fn(sarg))
			return done(arg);
	}
}

/* Quit: keep waiting for abandoned processes? (still some alive and time left) */
static inline int ser_quit_wait_more(int alive, unsigned long waited_ms)
{
	return alive > 0 && waited_ms < SER_QUIT_WAIT_MS;
}

#endif
