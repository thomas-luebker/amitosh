/* Host test: the real src/amiga/gui/precheck.c (missing-file detection, hard
   versus soft problems, texts), compiled against tests/shim/amiga. */
#include <unistd.h>
#include "precheck.c"

int shim_has_fast = 1;
unsigned long shim_fast_free = 128UL << 20, shim_fast_largest = 100UL << 20, shim_copyback;
const char *shim_device;
const char *shim_inuse, *shim_noread;
int shim_inuse_err;
long shim_seek_ticks;
static struct ExecBase eb;
struct ExecBase *SysBase = &eb;
struct Library *CyberGfxBase;

static int low_ok = 1;
int low_memory_ready(void) { return low_ok; }

/* notes.c: ENVARC:Amitosh_notes, here a string */
static char notes[200];
int note_seen(const char *key) { return notes_has(notes, key); }
void note_mark(const char *key) { strcat(notes, key); strcat(notes, "\n"); }

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

static int has(const struct problem *p, int n, const char *needle)
{
	int i;
	for (i = 0; i < n; i++) if (strstr(p[i].text, needle)) return 1;
	return 0;
}

/* a file of size bytes whose bytes 8 and 9 are v8 v9 (a ROM's version) */
static void make_file(const char *path, long size, int v8, int v9)
{
	FILE *f = fopen(path, "wb");
	long i;
	for (i = 0; i < size; i++)
		fputc(i == 8 ? v8 : i == 9 ? v9 : 0, f);
	fclose(f);
}

int main(void)
{
	char dir[] = "/tmp/amitosh_precheck_XXXXXX", img[300], img2[300], gone[300], rom[300], txt[600];
	struct settings s;
	struct problem p[MAX_PROBLEMS];
	FILE *f;
	int n;

	CHECK(mkdtemp(dir) != NULL);
	sprintf(img, "%s/sys.hdf", dir); sprintf(img2, "%s/data.hdf", dir); sprintf(gone, "%s/gone.hdf", dir);
	make_file(img, 1024, 0, 0); make_file(img2, 1024, 0, 0);
	sprintf(rom, "%s/Quadra.ROM", dir); make_file(rom, 1024L * 1024, 0x06, 0x7c);

	memset(&s, 0, sizeof s);
	strcpy(s.rom, rom); strcpy(s.screen, "win/640/480"); s.memory_mb = 64;
	strcpy(s.disks[0], img); s.disk_count = 1;
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 0 && start_problem(&s) == NULL);		/* everything present: ready */

	strcpy(s.disks[0], gone);				/* missing startup disk: hard, says "startup" */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && p[0].hard && has(p, n, "startup disk image was not found"));
	CHECK(start_problem(&s) != NULL);

	strcpy(s.disks[0], img); strcpy(s.disks[1], gone); s.disk_count = 2;	/* missing second disk */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && p[0].hard && has(p, n, "A disk image was not found") && !has(p, n, "startup"));

	strcpy(s.disks[1], "/dev/nosuch.device/0");		/* absent exec device */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "disk device was not found"));
	shim_device = "scsi.device"; strcpy(s.disks[1], "/dev/scsi.device/2");
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 0);						/* present exec device passes */
	s.disk_count = 1;

	strcpy(s.floppy, gone);					/* missing floppy */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "floppy image was not found"));
	s.floppy[0] = 0;

	s.disk_count = 0;					/* no disk and no floppy */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "no disk at all"));
	strcpy(s.floppy, img);					/* a floppy alone is enough */
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 0);
	s.floppy[0] = 0; strcpy(s.disks[0], img); s.disk_count = 1;

	/* ROM problems: each says what is wrong first, names the file and the ROM it must be */
	s.rom[0] = 0;
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && p[0].hard && has(p, n, "No Mac ROM file is chosen") && has(p, n, "Quadra 610, 650, 700"));
	sprintf(s.rom, "%s/nosuch.ROM", dir);
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "Mac ROM file was not found. Amitosh looked for") && has(p, n, "nosuch.ROM") && has(p, n, "your own copy"));
	strcpy(s.rom, "NoDrive:Mac.ROM");
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "that drive is not there"));
	strcpy(s.rom, dir);
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "names a drawer"));
	sprintf(s.rom, "%s/small.ROM", dir); make_file(s.rom, 512L * 1024, 0x06, 0x7c);
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "is 512 KB; Amitosh needs a 1 MB"));
	remove(s.rom);
	sprintf(s.rom, "%s/IIci.ROM", dir); make_file(s.rom, 1024L * 1024, 0x03, 0x7a);
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "has version 037A; Amitosh needs version 067C"));
	remove(s.rom);
	strcpy(s.rom, rom);
	shim_noread = rom;
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "read-protected") && has(p, n, "Protect"));
	shim_noread = NULL;
	shim_inuse = rom; shim_inuse_err = ERROR_OBJECT_IN_USE;
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "in use by another program"));
	shim_inuse_err = 0;				/* the ROM is only read: a shared open is fine */
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 0);
	shim_inuse = NULL;
	/* the first sentence (the settings window's status line) is short and complete */
	sprintf(s.rom, "%s/nosuch.ROM", dir);
	precheck(&s, p, MAX_PROBLEMS);
	strcpy(txt, p[0].text);
	CHECK(strstr(txt, ". ") != NULL && strstr(txt, ". ") - txt < 40);
	strcpy(s.rom, rom);

	/* disk image problems */
	shim_inuse = img; shim_inuse_err = 0;		/* another program has the startup disk open */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && p[0].hard && has(p, n, "startup disk image is already in use by another program. File: /tmp"));
	sprintf(s.disks[0], "*%s", img);		/* read-only: sharing it is fine */
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 0);
	strcpy(s.disks[0], img);
	shim_inuse_err = ERROR_OBJECT_IN_USE;		/* opened exclusively: even reading fails */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "already in use"));
	shim_inuse = NULL; shim_inuse_err = 0;
	shim_noread = img;
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "startup disk image is read-protected"));
	shim_noread = NULL;
	strcpy(s.disks[0], dir);
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "is a drawer, not a disk image file"));
	{
		char empty[300];
		sprintf(empty, "%s/empty.hdf", dir);
		make_file(empty, 0, 0, 0);
		strcpy(s.disks[0], empty);
		n = precheck(&s, p, MAX_PROBLEMS);
		CHECK(n == 1 && has(p, n, "is empty (0 bytes)"));
		remove(empty);
	}
	sprintf(s.disks[0], "*%s", gone);		/* read-only and missing: still "not found", without the star */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && has(p, n, "startup disk image was not found: /tmp") );
	strcpy(s.disks[0], img);
	shim_inuse = img2;				/* a floppy image in use: only read, fine */
	strcpy(s.floppy, img2);
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 0);
	shim_inuse = NULL; s.floppy[0] = 0;
	low_ok = 0;
	CHECK(has(p, precheck(&s, p, MAX_PROBLEMS), "Prepare Amitosh"));
	low_ok = 1;

	strcpy(s.screen, "win/10/10");				/* screen validity */
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 1);
	strcpy(s.screen, "win/800/600");
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 0);
	strcpy(s.screen, "scr/50051000");			/* no CyberGraphX in the shim */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && p[0].hard && has(p, n, "cybergraphics.library"));
	strcpy(s.screen, "bogus");
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 1);
	strcpy(s.screen, "win/640/480");

	{							/* slow seek: a soft warning */
		char big[300];
		sprintf(big, "%s/big.hdf", dir);
		f = fopen(big, "w"); fseek(f, 9L << 20, SEEK_SET); fputc(0, f); fclose(f);
		strcpy(s.disks[0], big);
		shim_seek_ticks = 50;
		n = precheck(&s, p, MAX_PROBLEMS);
		CHECK(n == 1 && !p[0].hard && has(p, n, "is slow") && start_problem(&s) == NULL);
		shim_seek_ticks = 0;
		remove(big);
		strcpy(s.disks[0], img);
	}

	/* ordering: hard first, soft last; soft alone does not block start */
	strcpy(s.disks[0], gone); s.memory_mb = 256;
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 2 && p[0].hard && !p[1].hard);
	CHECK(precheck_hard_count(p, n) == 1);
	s.memory_mb = 256; strcpy(s.disks[0], img);
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && !p[0].hard && start_problem(&s) == NULL);
	{
		char text[600];
		precheck_text(p, n, 0, text, sizeof text); CHECK(strstr(text, "Mac memory"));
		precheck_text(p, n, 1, text, sizeof text); CHECK(text[0] == 0);
	}

	/* 68060 copyback: a note shown once, and only on a 68060 with copyback on */
	s.memory_mb = 16;
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 0);
	eb.AttnFlags = AFF_68060;
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 0);		/* write-through */
	shim_copyback = CACRF_CopyBack;
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && !p[0].hard && has(p, n, "copyback") && strcmp(p[0].note, NOTE_COPYBACK) == 0);
	CHECK(start_problem(&s) == NULL);
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 1);		/* the status line does not use it up */
	precheck_confirmed(p, n);
	CHECK(notes_has(notes, NOTE_COPYBACK));
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 0);		/* shown once */
	/* other warnings carry no note and are not remembered */
	s.memory_mb = 256;
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && p[0].note[0] == 0);
	precheck_confirmed(p, n);
	CHECK(precheck(&s, p, MAX_PROBLEMS) == 1);
	s.memory_mb = 16; eb.AttnFlags = 0; shim_copyback = 0;

	/* limit on the output list is honoured */
	s.memory_mb = 64; s.disk_count = 0; strcpy(s.screen, "bogus"); s.rom[0] = 0; low_ok = 0;
	CHECK(precheck(&s, p, 2) == 2);

	remove(img); remove(img2); remove(rom); rmdir(dir);
	puts(failed ? "precheck_amiga_test: FAILED" : "precheck_amiga_test: ok");
	return failed;
}
