/*
 *  Host test of the disk I/O process: the real diskthread_amiga.cpp on pthreads.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../src/basilisk/AmigaOS/diskthread_amiga.cpp"

static char disk[4096];
static pthread_t worker;
static APTR seen_window;
static volatile int transfers;

static size_t do_read(void *slow, void *buf, unsigned long long off, size_t len, struct MsgPort *devport)
{
	assert(devport != NULL && devport->task == FindTask(NULL));
	assert(!diskthread_active());	// the disk process itself runs inline
	worker = pthread_self();
	seen_window = ((struct Process *)FindTask(NULL))->pr_WindowPtr;
	if (slow)
		usleep(20000);
	memcpy(buf, disk + off, len);
	transfers++;
	return len;
}

// A quit on top of the waiting task: closing a handle drains first
static void quit_hook(void)
{
	diskthread_drain();
	assert(transfers == 1);
}

static void nested_hook(void)
{
	char b[4];
	assert(diskthread_run(do_read, NULL, b, 8, 4) == 4);
	assert(memcmp(b, disk + 8, 4) == 0);
}

static void *other_task(void *)
{
	shim_self = shim_new_process();
	assert(!diskthread_active());
	diskthread_drain();
	diskthread_stop();		// not the owner: nothing happens
	return 0;
}

int main(void)
{
	shim_init();
	for (int i = 0; i < (int)sizeof(disk); i++)
		disk[i] = i * 7;
	char buf[512];

	// Not started, or the process cannot be created: inline, nothing leaks
	assert(!diskthread_active());
	diskthread_drain();
	diskthread_stop();
	shim_fail_proc = 1;
	assert(!diskthread_start() && !diskthread_active() && shim_self->alloc == 0);
	shim_fail_proc = 0;

	for (int round = 0; round < 20; round++) {	// start and quit repeatedly
		assert(diskthread_start());
		assert(diskthread_start() && diskthread_active());
		shim_self->pr_WindowPtr = (APTR)-1;
		for (int i = 0; i < 50; i++) {
			memset(buf, 0, sizeof(buf));
			assert(diskthread_run(do_read, NULL, buf, i * 16, sizeof(buf)) == sizeof(buf));
			assert(memcmp(buf, disk + i * 16, sizeof(buf)) == 0);
		}
		assert(!pthread_equal(worker, pthread_self()));
		assert(seen_window == (APTR)-1);
		diskthread_stop();
		assert(!diskthread_active() && shim_self->alloc == 0);
	}

	assert(diskthread_start());
	pthread_t t;
	pthread_create(&t, 0, other_task, 0);
	pthread_join(t, 0);
	assert(diskthread_active());

	// Drain from inside the wait returns only when the transfer is through
	transfers = 0;
	shim_wait_hook = quit_hook;
	assert(diskthread_run(do_read, disk, buf, 0, 16) == 16);

	// A second request from inside the wait: both complete, each with its own result
	shim_wait_hook = nested_hook;
	assert(diskthread_run(do_read, disk, buf, 100, 32) == 32);
	assert(memcmp(buf, disk + 100, 32) == 0);

	diskthread_stop();
	printf("diskthread_test: OK\n");
	return 0;
}
