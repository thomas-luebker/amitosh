/*
 *  file64_amiga.h - files of 2 GB and more on AmigaOS 3.x
 *
 *  dos.library 3.x Seek() takes and returns a signed 32 bit position. Filesystems that can
 *  hold larger files (AmigaOS 3.2 FFS2, PFS3, SFS and some others) accept 64-bit packets;
 *  see imagefmt.h (FIO_*) for the packet layouts. Every afile is used from one Process only
 *  (DoPkt/WaitPkt use that process' message port).
 *
 *  Not verified on hardware: tools/seek64probe.c tells what a given file answers.
 */

#ifndef FILE64_AMIGA_H
#define FILE64_AMIGA_H

#include <exec/types.h>
#include <dos/dos.h>
#include <stdint.h>

struct afile {
	BPTR f;
	int mode;			// FIO_32, FIO_SEEK64 or FIO_POS64 (imagefmt.h)
	uint64_t size;			// 64-bit size when the handler told, else fib_Size
	uint64_t pos;			// current position, ~0 = unknown
	bool write_protected;
	uint8_t *pkt;			// scratch for the DosPacket64 overlay (Message + packet)
};

// Open an existing file (MODE_OLDFILE), find its size and probe the 64-bit access.
bool afile_open(const char *name, afile *a);
void afile_close(afile *a);

// True when a transfer of n bytes at `pos` can be addressed (always for the first 2 GB,
// beyond only when the 64-bit packets work)
bool afile_can_reach(const afile *a, uint64_t pos, uint64_t n);

// Position the file, unless it already is there
bool afile_seek(afile *a, uint64_t pos, uint64_t n);

// Read/write at the current position (afile_seek first); keep the position up to date.
LONG afile_read(afile *a, void *buf, ULONG n);
LONG afile_write(afile *a, const void *buf, ULONG n);

#endif
