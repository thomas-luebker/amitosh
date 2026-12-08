/* Host test of src/basilisk/AmigaOS/serial_logic.h (serial process bookkeeping) */
#include <stdio.h>
#include <stdlib.h>
#include "../src/basilisk/AmigaOS/serial_logic.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/*
 *  Model of Kickstart 3.2 exec (disassembled from 47.115): CheckIO() is "done"
 *  only with IOF_QUICK or ln_Type == NT_REPLYMSG; WaitIO() sleeps until
 *  ln_Type == NT_REPLYMSG. OpenDevice() touches neither.
 */
#define NT_MESSAGE 5
#define NT_REPLYMSG 7
struct req { unsigned char ln_type, quick, at_device; };

static int model_checkio_done(const struct req *r)
{
	return r->quick || r->ln_type == NT_REPLYMSG;
}

/* Would WaitIO() ever return? Only if the request is done or the device still has it (it replies after AbortIO) */
static int model_waitio_returns(const struct req *r)
{
	return model_checkio_done(r) || r->at_device;
}

/* Waits */
static int polls, done_after;
static int done_fn(void *p) { (void)p; return polls >= done_after; }
static int sleeps_left;
static int sleep_fn(void *p) { (void)p; if (sleeps_left-- <= 0) return 0; polls++; return 1; }

int main(void)
{
	/* The bug: a write request that was never sent, ln_Type 0 as the old code set it */
	{
		struct req never_sent = {0, 0, 0};
		struct req pending_read = {NT_MESSAGE, 0, 1};
		struct req finished = {NT_REPLYMSG, 0, 0};
		/* old quit path: if (!CheckIO()) { AbortIO(); WaitIO(); } */
		CHECK(!model_checkio_done(&never_sent) && !model_waitio_returns(&never_sent));	/* hangs for ever */
		CHECK(model_waitio_returns(&pending_read));
		CHECK(model_checkio_done(&finished));

		/* new: only what we sent and did not take back */
		struct ser_io_track t = {0, 0};
		CHECK(!ser_io_any(&t));					/* close right after open: nothing to abort */
		ser_io_sent(&t, 0);
		CHECK(t.read_out && !t.write_out && ser_io_any(&t));
		ser_io_sent(&t, 1);
		ser_io_back(&t, 0);
		CHECK(!t.read_out && t.write_out);
		ser_io_back(&t, 1);
		CHECK(!ser_io_any(&t));
		ser_io_back(&t, 1);						/* a stray reply does no harm */
		CHECK(!ser_io_any(&t));
	}

	/* Hand-off: process ends first, emulation task frees */
	{
		struct ser_handoff h = {0, 0};
		CHECK(ser_handoff_proc_end(&h) == 0 && h.ended);
		CHECK(ser_handoff_give_up(&h) == 1);	/* timed out just as it ended: free it here */
	}
	/* Emulation task gives up first, the process frees */
	{
		struct ser_handoff h = {0, 0};
		CHECK(ser_handoff_give_up(&h) == 0 && h.abandoned);
		CHECK(ser_handoff_proc_end(&h) == 1);
		CHECK(!h.ended);						/* nobody is signalled */
	}

	/* Bounded wait */
	polls = 0; done_after = 3; sleeps_left = 100;
	CHECK(ser_wait_bounded(done_fn, NULL, sleep_fn, NULL) == 1 && polls == 3);
	polls = 0; done_after = 0; sleeps_left = 0;
	CHECK(ser_wait_bounded(done_fn, NULL, sleep_fn, NULL) == 1);	/* already done: no sleep */
	polls = 0; done_after = 1000; sleeps_left = 5;
	CHECK(ser_wait_bounded(done_fn, NULL, sleep_fn, NULL) == 0 && polls == 5);	/* never done: times out */
	polls = 0; done_after = 5; sleeps_left = 5;
	CHECK(ser_wait_bounded(done_fn, NULL, sleep_fn, NULL) == 1);	/* done on the last sleep counts */

	/* Timeouts: the process gives up on its aborts before the close does on it */
	CHECK(SER_ABORT_TIMEOUT_MS < SER_CLOSE_TIMEOUT_MS);
	CHECK(SER_ABORT_TIMEOUT_MS < SER_SEND_TIMEOUT_MS);	/* KillIO aborts inside a command */

	/* Quit: wait for abandoned processes, but bounded */
	{
		unsigned long waited = 0;
		int loops = 0;
		CHECK(!ser_quit_wait_more(0, 0));				/* none abandoned: no wait at all */
		while (ser_quit_wait_more(1, waited)) {			/* one that never ends */
			waited += SER_QUIT_POLL_MS;
			loops++;
		}
		CHECK(waited >= SER_QUIT_WAIT_MS && loops == SER_QUIT_WAIT_MS / SER_QUIT_POLL_MS);
		CHECK(SER_QUIT_POLL_MS % 20 == 0);				/* Delay() ticks are 20 ms */
		/* one that ends after 300 ms: the wait stops there */
		waited = 0;
		{
			int alive = 1;
			while (ser_quit_wait_more(alive, waited)) {
				waited += SER_QUIT_POLL_MS;
				if (waited >= 300)
					alive = 0;
			}
			CHECK(waited == 300 && alive == 0);
		}
	}

	printf("serial_test: all passed\n");
	return 0;
}
