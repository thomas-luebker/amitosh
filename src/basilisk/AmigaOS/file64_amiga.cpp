/*
 *  file64_amiga.cpp - files of 2 GB and more on AmigaOS 3.x (see file64_amiga.h)
 *
 *  Order at open: ACTION_SEEK64 (MorphOS), then ACTION_CHANGE_FILE_POSITION64 (AmigaOS 4,
 *  AROS), otherwise plain 32-bit Seek(). The size comes from ACTION_GET_FILE_SIZE64 where
 *  the handler has it. A dos.library/dos64.library Seek64() is deliberately not called: its
 *  library vector and register layout on 68k systems are not documented anywhere that could
 *  be checked here, and a wrong call would crash.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#define __USE_SYSBASE
#include <proto/dos.h>
#include <proto/exec.h>
#include <dos/dosextens.h>
#include <string.h>

#include "imagefmt.h"
#include "file64_amiga.h"

static inline struct FileHandle *fhandle(const afile *a)
{
	return (struct FileHandle *)BADDR(a->f);
}

static bool in_process(void)
{
	return FindTask(NULL)->tc_Node.ln_Type == NT_PROCESS;
}

// One 64-bit packet in the AmigaOS 4 overlay form
static bool os4_call(afile *a, int32_t action, uint64_t arg64, uint32_t arg3, uint64_t *res1, uint32_t *res2)
{
	struct FileHandle *fh = fhandle(a);
	if (!fh || !fh->fh_Type || !in_process())
		return false;
	if (!a->pkt) {
		a->pkt = (uint8_t *)AllocVec(sizeof(struct Message) + FIO_OS4_PKT_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
		if (!a->pkt)
			return false;
	}
	struct Message *msg = (struct Message *)a->pkt;
	uint8_t *dp = a->pkt + sizeof(struct Message);
	fio64_os4_build(dp, action, (uint32_t)fh->fh_Arg1, arg64, arg3);
	*(struct Message **)dp = msg;				// dp_Link
	msg->mn_Node.ln_Type = NT_MESSAGE;
	msg->mn_Node.ln_Name = (char *)dp;
	msg->mn_Length = FIO_OS4_PKT_BYTES;
	struct MsgPort *reply = &((struct Process *)FindTask(NULL))->pr_MsgPort;
	SendPkt((struct DosPacket *)dp, fh->fh_Type, reply);
	WaitPkt();
	fio64_os4_reply(dp, res1, res2);
	return true;
}

// MorphOS style: position and old position travel by pointer
static bool seek_morph(afile *a, uint64_t pos, uint64_t *old, int32_t mode, bool strict)
{
	struct FileHandle *fh = fhandle(a);
	if (!fh || !fh->fh_Type || !in_process())
		return false;
	uint8_t np[8] __attribute__((aligned(4))), prev[8] __attribute__((aligned(4)));
	fio64_put64(np, pos);
	memset(prev, 0, sizeof(prev));
	LONG r = DoPkt(fh->fh_Type, FIO_ACTION_SEEK64, fh->fh_Arg1, (LONG)np, mode, (LONG)prev, 0);
	LONG e = IoErr();
	if (r == 0 || (strict && e != 0))
		return false;
	if (old)
		*old = fio64_get64(prev);
	return true;
}

static bool seek_os4(afile *a, uint64_t pos, int32_t mode)
{
	uint64_t r1 = 0;
	uint32_t r2 = 0;
	if (!os4_call(a, FIO_ACTION_CHANGE_POSITION64, pos, (uint32_t)mode, &r1, &r2))
		return false;
	return r1 != 0 && !fio64_unsupported(r1, r2);
}

static bool size_os4(afile *a, uint64_t *size)
{
	uint64_t r1 = 0;
	uint32_t r2 = 0;
	if (!os4_call(a, FIO_ACTION_GET_SIZE64, 0, 0, &r1, &r2) || fio64_unsupported(r1, r2))
		return false;
	if (r1 == ~(uint64_t)0)
		return false;
	*size = r1;
	return true;
}

// Seek to the end and back: ACTION_SEEK64 returns the old position
static bool size_by_seek(afile *a, uint64_t *size)
{
	uint64_t old = 0, end = 0;
	if (!seek_morph(a, 0, &old, OFFSET_END, true))
		return false;
	if (!seek_morph(a, 0, &end, OFFSET_BEGINNING, true))	// back to the start: returns the end
		return false;
	*size = end;
	return true;
}

bool afile_open(const char *name, afile *a)
{
	memset(a, 0, sizeof(*a));
	a->pos = ~(uint64_t)0;
	BPTR f = Open((STRPTR)name, MODE_OLDFILE);
	if (!f)
		return false;
	struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
	if (!fib) {
		Close(f);
		return false;
	}
	if (!ExamineFH(f, fib)) {
		FreeDosObject(DOS_FIB, fib);
		Close(f);
		return false;
	}
	uint32_t fib32 = (uint32_t)fib->fib_Size;
	a->write_protected = (fib->fib_Protection & FIBF_WRITE) != 0;
	FreeDosObject(DOS_FIB, fib);
	a->f = f;
	a->mode = FIO_32;
	a->size = fib32;
	a->pos = 0;

	// Probe the 64-bit packets. A handler that does not know them answers "action not known".
	uint64_t s = 0;
	bool ok64 = false;
	if (seek_morph(a, 0, NULL, OFFSET_BEGINNING, true))
		a->mode = FIO_SEEK64;
	else if (seek_os4(a, 0, OFFSET_BEGINNING))
		a->mode = FIO_POS64;
	ok64 = size_os4(a, &s);
	if (!ok64 && a->mode == FIO_SEEK64)
		ok64 = size_by_seek(a, &s);
	a->size = fio64_pick_size(fib32, ok64, s);
	a->pos = 0;
	return true;
}

void afile_close(afile *a)
{
	if (a->f)
		Close(a->f);
	a->f = 0;
	if (a->pkt)
		FreeVec(a->pkt);
	a->pkt = NULL;
}

bool afile_can_reach(const afile *a, uint64_t pos, uint64_t n)
{
	return a->mode != FIO_32 || !fio64_needs64(pos, n);
}

bool afile_seek(afile *a, uint64_t pos, uint64_t n)
{
	if (a->pos == pos)
		return true;
	if (fio64_needs64(pos, n)) {
		// Positions past 2 GB go by packet; everything below stays on the classic Seek()
		if (a->mode == FIO_32)
			return false;
		bool ok = (a->mode == FIO_SEEK64) ? seek_morph(a, pos, NULL, OFFSET_BEGINNING, false)
						  : seek_os4(a, pos, OFFSET_BEGINNING);
		a->pos = ok ? pos : ~(uint64_t)0;
		return ok;
	}
	if (Seek(a->f, (LONG)pos, OFFSET_BEGINNING) == -1) {
		a->pos = ~(uint64_t)0;
		return false;
	}
	a->pos = pos;
	return true;
}

LONG afile_read(afile *a, void *buf, ULONG n)
{
	LONG got = Read(a->f, buf, n);
	if (got <= 0)
		a->pos = ~(uint64_t)0;
	else if (a->pos != ~(uint64_t)0)
		a->pos += got;
	return got;
}

LONG afile_write(afile *a, const void *buf, ULONG n)
{
	LONG got = Write(a->f, (APTR)buf, n);
	if (got <= 0)
		a->pos = ~(uint64_t)0;
	else if (a->pos != ~(uint64_t)0)
		a->pos += got;
	return got;
}
