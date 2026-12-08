/*
 *  seek64probe - what does this file system say to 64-bit file access?
 *
 *  Creates nothing and writes nothing. Opens an existing file read-only-ish (MODE_OLDFILE),
 *  and reports: dos.library version and the size of its jump table, whether dos64.library is
 *  there, the 32-bit size (ExamineFH), whether the handler answers ACTION_SEEK64 (MorphOS),
 *  ACTION_CHANGE_FILE_POSITION64 and ACTION_GET_FILE_SIZE64 (AmigaOS 4 / AROS packets), the
 *  64-bit size, and reads 512 bytes at a given 64-bit offset.
 *
 *  Build:  ~/opt/amiga/bin/m68k-amigaos-gcc -m68020 -noixemul -O1 -o seek64probe tools/seek64probe.c
 *  Usage:  seek64probe FILE [OFFSET]      OFFSET decimal or 0x hex, default 0
 *          (use an offset beyond 2 GB, e.g. 0x90000000, on a file that large)
 *
 *  The packet layouts are in src/basilisk/AmigaOS/imagefmt.h; the pure helpers are compiled in
 *  from imagefmt.cpp (it is written as a C subset).
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/basilisk/AmigaOS/imagefmt.cpp"

extern struct DosLibrary *DOSBase;

static void *x_mem;

static const char *errname(LONG e)
{
	switch (e) {
		case 0: return "none";
		case 209: return "ERROR_ACTION_NOT_KNOWN";
		case 232: return "ERROR_NO_MORE_ENTRIES";
		case 212: return "ERROR_OBJECT_NOT_AT_ROOT";
		case 303: return "ERROR_OBJECT_TOO_LARGE";
		case 120: return "ERROR_NOT_IMPLEMENTED";
		case 221: return "ERROR_DISK_FULL";
		case 222: return "ERROR_DELETE_PROTECTED";
		case 205: return "ERROR_OBJECT_NOT_FOUND";
		case 219: return "ERROR_SEEK_ERROR";
		default: return "?";
	}
}

static void p64(const char *what, uint64_t v)
{
	printf("%s %lu:%lu (0x%08lx%08lx)\n", what, (unsigned long)(v >> 32), (unsigned long)v,
	       (unsigned long)(v >> 32), (unsigned long)v);
}

/* AmigaOS 4 / AROS overlay packet */
static int os4(struct FileHandle *fh, int32_t action, uint64_t a64, uint32_t a3, uint64_t *r1, uint32_t *r2, int *form64)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	struct Message *msg = (struct Message *)x_mem;
	uint8_t *dp = (uint8_t *)x_mem + sizeof(struct Message);

	fio64_os4_build(dp, action, (uint32_t)fh->fh_Arg1, a64, a3);
	*(struct Message **)dp = msg;
	msg->mn_Node.ln_Type = NT_MESSAGE;
	msg->mn_Node.ln_Name = (char *)dp;
	msg->mn_Length = FIO_OS4_PKT_BYTES;
	SendPkt((struct DosPacket *)dp, fh->fh_Type, &me->pr_MsgPort);
	WaitPkt();
	*form64 = fio64_os4_reply(dp, r1, r2);
	return 1;
}

int main(int argc, char **argv)
{
	BPTR f;
	struct FileHandle *fh;
	struct FileInfoBlock *fib;
	uint64_t off = 0, r1, size64 = 0, cur;
	uint32_t r2;
	int form64, mode = FIO_32, size_ok = 0;
	LONG r, e;
	uint8_t np[8] __attribute__((aligned(4))), prev[8] __attribute__((aligned(4)));
	struct Library *d64;
	unsigned char *buf;

	if (argc < 2) {
		printf("usage: seek64probe FILE [OFFSET]\n");
		return 5;
	}
	if (argc > 2)
		off = strtoull(argv[2], NULL, 0);

	printf("dos.library %ld.%ld, jump table %ld vectors\n", (long)DOSBase->dl_lib.lib_Version,
	       (long)DOSBase->dl_lib.lib_Revision, (long)(DOSBase->dl_lib.lib_NegSize / 6));
	d64 = OpenLibrary((CONST_STRPTR)"dos64.library", 0);
	if (d64) {
		printf("dos64.library %ld.%ld present (not called: its 68k register layout is unverified)\n",
		       (long)d64->lib_Version, (long)d64->lib_Revision);
		CloseLibrary(d64);
	} else
		printf("dos64.library: not present\n");
	printf("dos.library Seek64(): no documented 68k vector, not called\n");

	x_mem = AllocVec(sizeof(struct Message) + FIO_OS4_PKT_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
	fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
	buf = (unsigned char *)AllocVec(512, MEMF_PUBLIC | MEMF_CLEAR);
	if (!x_mem || !fib || !buf) {
		printf("no memory\n");
		return 20;
	}
	f = Open((STRPTR)argv[1], MODE_OLDFILE);
	if (!f) {
		printf("cannot open %s (error %ld)\n", argv[1], (long)IoErr());
		return 10;
	}
	fh = (struct FileHandle *)BADDR(f);
	if (ExamineFH(f, fib))
		printf("ExamineFH: fib_Size %lu (32 bit)\n", (unsigned long)fib->fib_Size);
	if (!fh->fh_Type) {
		printf("handle has no file system port (NIL: or console), nothing to probe\n");
		Close(f);
		return 10;
	}

	/* MorphOS style ACTION_SEEK64 */
	fio64_put64(np, 0);
	memset(prev, 0, 8);
	r = DoPkt(fh->fh_Type, FIO_ACTION_SEEK64, fh->fh_Arg1, (LONG)np, OFFSET_BEGINNING, (LONG)prev, 0);
	e = IoErr();
	printf("ACTION_SEEK64 (26400):                  res1 %ld, IoErr %ld (%s) -> %s\n", (long)r, (long)e, errname(e),
	       (r != 0 && e == 0) ? "ANSWERS" : "no");
	if (r != 0 && e == 0)
		mode = FIO_SEEK64;

	/* AmigaOS 4 style position change */
	os4(fh, FIO_ACTION_CHANGE_POSITION64, 0, (uint32_t)OFFSET_BEGINNING, &r1, &r2, &form64);
	printf("ACTION_CHANGE_FILE_POSITION64 (8001):   res1 %ld, res2 %ld (%s), %s form -> %s\n", (long)r1, (long)r2,
	       errname(r2), form64 ? "64-bit" : "standard", (r1 != 0 && !fio64_unsupported(r1, r2)) ? "ANSWERS" : "no");
	if (mode == FIO_32 && r1 != 0 && !fio64_unsupported(r1, r2))
		mode = FIO_POS64;

	os4(fh, FIO_ACTION_GET_SIZE64, 0, 0, &r1, &r2, &form64);
	if (!fio64_unsupported(r1, r2) && r1 != ~(uint64_t)0) {
		size64 = r1;
		size_ok = 1;
	}
	printf("ACTION_GET_FILE_SIZE64 (8004):          res2 %ld (%s), %s form -> %s\n", (long)r2, errname(r2),
	       form64 ? "64-bit" : "standard", size_ok ? "ANSWERS" : "no");
	if (size_ok)
		p64("  64-bit size:", size64);
	else if (mode == FIO_SEEK64) {
		/* seek to the end and back: ACTION_SEEK64 returns the old position */
		fio64_put64(np, 0);
		DoPkt(fh->fh_Type, FIO_ACTION_SEEK64, fh->fh_Arg1, (LONG)np, OFFSET_END, (LONG)prev, 0);
		DoPkt(fh->fh_Type, FIO_ACTION_SEEK64, fh->fh_Arg1, (LONG)np, OFFSET_BEGINNING, (LONG)prev, 0);
		size64 = fio64_get64(prev);
		size_ok = 1;
		p64("  64-bit size (seek to end):", size64);
	}
	if (size_ok)
		p64("  size used by Amitosh:", fio64_pick_size((uint32_t)fib->fib_Size, 1, size64));

	printf("=> Amitosh would use: %s\n", mode == FIO_SEEK64 ? "ACTION_SEEK64" : mode == FIO_POS64 ? "ACTION_CHANGE_FILE_POSITION64" : "32-bit Seek (files >= 2 GB refused)");

	/* read 512 bytes at the offset */
	p64("reading 512 bytes at", off);
	if (fio64_needs64(off, 512) && mode == FIO_32) {
		printf("  offset needs 64-bit access and none works: not read\n");
	} else {
		int ok;
		if (mode == FIO_SEEK64) {
			fio64_put64(np, off);
			r = DoPkt(fh->fh_Type, FIO_ACTION_SEEK64, fh->fh_Arg1, (LONG)np, OFFSET_BEGINNING, (LONG)prev, 0);
			ok = r != 0;
		} else if (mode == FIO_POS64) {
			os4(fh, FIO_ACTION_CHANGE_POSITION64, off, (uint32_t)OFFSET_BEGINNING, &r1, &r2, &form64);
			ok = r1 != 0;
		} else
			ok = Seek(f, (LONG)off, OFFSET_BEGINNING) != -1;
		if (!ok)
			printf("  seek failed, IoErr %ld\n", (long)IoErr());
		else {
			LONG got = Read(f, buf, 512);
			unsigned long sum = 0;
			int i;
			printf("  read returned %ld (IoErr %ld)\n", (long)got, (long)IoErr());
			for (i = 0; i < got; i++)
				sum += buf[i];
			if (got > 0) {
				printf("  first bytes:");
				for (i = 0; i < 32 && i < got; i++)
					printf(" %02x", buf[i]);
				printf("\n  byte sum %lu\n", sum);
			}
		}
	}
	cur = 0;
	(void)cur;
	Close(f);
	FreeDosObject(DOS_FIB, fib);
	FreeVec(buf);
	FreeVec(x_mem);
	return 0;
}
