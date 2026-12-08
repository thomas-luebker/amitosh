/* Host test: the real src/amiga/gui/precheck.c (missing-file detection, hard
   versus soft problems, texts), compiled against tests/shim/amiga. */
#include <unistd.h>
#include "precheck.c"

int shim_has_fast = 1;
unsigned long shim_fast_free = 128UL << 20, shim_fast_largest = 100UL << 20, shim_copyback;
const char *shim_device;
long shim_seek_ticks;
static struct ExecBase eb;
struct ExecBase *SysBase = &eb;
struct Library *CyberGfxBase;

static int rom_ok = 1, low_ok = 1;
int rom_verdict(const char *path, char *out, int outlen)
{
	snprintf(out, outlen, "bad ROM %s", path);
	return rom_ok;
}
int low_memory_ready(void) { return low_ok; }

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

static int has(const struct problem *p, int n, const char *needle)
{
	int i;
	for (i = 0; i < n; i++) if (strstr(p[i].text, needle)) return 1;
	return 0;
}

int main(void)
{
	char dir[] = "/tmp/amitosh_precheck_XXXXXX", img[300], img2[300], gone[300];
	struct settings s;
	struct problem p[MAX_PROBLEMS];
	FILE *f;
	int n;

	CHECK(mkdtemp(dir) != NULL);
	sprintf(img, "%s/sys.hdf", dir); sprintf(img2, "%s/data.hdf", dir); sprintf(gone, "%s/gone.hdf", dir);
	f = fopen(img, "w"); fclose(f); f = fopen(img2, "w"); fclose(f);

	memset(&s, 0, sizeof s);
	strcpy(s.rom, "rom"); strcpy(s.screen, "win/640/480"); s.memory_mb = 64;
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

	rom_ok = 0;						/* hard: ROM */
	n = precheck(&s, p, MAX_PROBLEMS);
	CHECK(n == 1 && p[0].hard && has(p, n, "bad ROM"));
	rom_ok = 1;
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

	/* limit on the output list is honoured */
	s.memory_mb = 64; s.disk_count = 0; strcpy(s.screen, "bogus"); rom_ok = 0; low_ok = 0;
	CHECK(precheck(&s, p, 2) == 2);

	remove(img); remove(img2); rmdir(dir);
	puts(failed ? "precheck_amiga_test: FAILED" : "precheck_amiga_test: ok");
	return failed;
}
