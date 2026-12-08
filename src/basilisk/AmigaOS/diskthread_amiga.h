/*
 *  diskthread_amiga.h - disk image I/O in its own process (pref "diskthread")
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Synchronous: the caller sleeps on a private signal until the "Amitosh disk"
 *  process has done the transfer. The idea is ShapeShifter's disk subtask
 *  (upstream/shapeshifter/src/MacEmulADD.asm); no code is taken from it.
 */
#ifndef DISKTHREAD_AMIGA_H
#define DISKTHREAD_AMIGA_H

#include <stddef.h>

struct MsgPort;

// One transfer. "devport" is a reply port of the disk process for device I/O.
typedef size_t (*diskthread_func)(void *handle, void *buffer, unsigned long long offset, size_t length,
				  struct MsgPort *devport);

// Start the process; the calling task becomes the only one whose transfers go
// through it. false = not started (transfers stay in the caller).
bool diskthread_start(void);

// Finish what is queued, end the process. Owner task only; harmless otherwise.
void diskthread_stop(void);

// Wait until no transfer is queued or running (before a handle is closed or
// ejected). Only needed when a quit interrupted diskthread_run(). Owner only.
void diskthread_drain(void);

// true = the calling task has to use diskthread_run()
bool diskthread_active(void);

// Run func in the disk process and wait for its result
size_t diskthread_run(diskthread_func func, void *handle, void *buffer, unsigned long long offset, size_t length);

#endif
