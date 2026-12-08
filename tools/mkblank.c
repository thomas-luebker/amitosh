/* mkblank - create an empty (zero-filled) disk image file of N megabytes.
   Usage: mkblank <file> <megabytes>.  Mac OS offers to initialize it. */
#include <dos/dos.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdlib.h>
#include <stdio.h>
int main(int argc, char **argv)
{
	if (argc < 3) { printf("usage: mkblank <file> <megabytes>\n"); return 5; }
	long mb = atol(argv[2]);
	BPTR f = Open((STRPTR)argv[1], MODE_NEWFILE);
	void *buf = AllocVec(65536, MEMF_ANY | MEMF_CLEAR);
	if (!f || !buf) { printf("cannot create\n"); return 10; }
	for (long i = 0; i < mb * 16; i++)
		if (Write(f, buf, 65536) != 65536) { printf("disk full at %ld MB\n", i / 16); Close(f); FreeVec(buf); return 10; }
	Close(f); FreeVec(buf);
	return 0;
}
