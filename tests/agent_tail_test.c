/*
 *  Host test for the log tail (host function 12) and file path (function 13) logic in
 *  src/basilisk/AmigaOS/mountcmd.cpp, fed with the real RESULT line formats (mnt_fmt_*).
 *  Build and run on the Mac:
 *      cc -Wall -o /tmp/agent_tail_test tests/agent_tail_test.c && /tmp/agent_tail_test
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/imagefmt.cpp"
#include "../src/basilisk/AmigaOS/mountcmd.cpp"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define STREQ(a, b) do { checks++; if (strcmp((a), (b))) { fails++; printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

/* the host stamps "[ssss.mmm] " in front of the text, exactly like log_text() */
static void logit(lt_ring *r, unsigned long us, const char *text)
{
	char line[1100];
	sprintf(line, "[%5lu.%03lu] %s\n", us / 1000000UL, (us / 1000UL) % 1000UL, text);
	lt_push(r, line);
}

static const char *rec(const uint8_t *buf, int i) { return (const char *)buf + i * LT_REC; }

int main(void)
{
	lt_ring r;
	uint8_t buf[LT_MAXREQ * LT_REC + 40];
	uint32_t total = 99;
	char t[700];
	int n, i;

	lt_init(&r);
	CHECK(lt_fetch(&r, 10, buf, sizeof(buf), &total) == 0);
	CHECK(total == 0);

	/* the real formats */
	mnt_fmt_mount_ok(t, sizeof(t), 3, MNT_CD, 1, 9, "Share:Mac/Disc 4.iso");
	logit(&r, 12345000UL, t);
	mnt_fmt_mounted(t, sizeof(t), 3, "Mac Software", -5, 9);
	logit(&r, 13500000UL, t);
	mnt_fmt_media_head(t, sizeof(t), 1);
	logit(&r, 14000000UL, t);
	mnt_fmt_error(t, sizeof(t), "MOUNT", MNT_E_BUSY, "the Mac says the volume is in use", "Work:a.iso");
	logit(&r, 15000000UL, t);
	mnt_fmt_eject_ok(t, sizeof(t), 3, 1);
	logit(&r, 16000000UL, t);

	n = lt_fetch(&r, 10, buf, sizeof(buf), &total);
	CHECK(n == 5); CHECK(total == 5);
	STREQ(rec(buf, 0), "[   12.345] RESULT MOUNT ok handle=3 kind=cd ro=1 mac=drive 9 path=Share:Mac/Di");
	STREQ(rec(buf, 1), "[   13.500] RESULT MOUNTED handle=3 vol=\"Mac Software\" vref=-5 drive=9");
	STREQ(rec(buf, 2), "[   14.000] RESULT MEDIA count=1");
	STREQ(rec(buf, 4), "[   16.000] RESULT EJECT ok handle=3 forced=1");	/* newest last */
	CHECK(strlen(rec(buf, 0)) == 79);	/* cut at 79 */
	CHECK(strncmp(rec(buf, 3), "[   15.000] RESULT MOUNT error busy (the Mac says the volume is in use) path=Work:a.iso", 79) == 0);
	CHECK(strlen(rec(buf, 3)) == 79);
	/* every record is NUL padded to 80 bytes */
	for (i = 0; i < 5; i++) {
		int k = (int)strlen(rec(buf, i));
		int ok = 1, j;
		for (j = k; j < LT_REC; j++)
			if (rec(buf, i)[j]) ok = 0;
		CHECK(ok);
	}

	/* max lines and the size of the buffer */
	n = lt_fetch(&r, 2, buf, sizeof(buf), &total);
	CHECK(n == 2); STREQ(rec(buf, 1), "[   16.000] RESULT EJECT ok handle=3 forced=1");
	STREQ(rec(buf, 0), "[   15.000] RESULT MOUNT error busy (the Mac says the volume is in use) path=Wo");
	CHECK(lt_fetch(&r, 10, buf, 3 * LT_REC + 79, &total) == 3);
	CHECK(lt_fetch(&r, 10, buf, LT_REC - 1, &total) == 0);
	CHECK(lt_fetch(&r, 0, buf, sizeof(buf), &total) == 0);
	CHECK(lt_fetch(&r, -4, buf, sizeof(buf), &total) == 0);

	/* wrap: 40 lines, only the last 10 come back, in order, total counts all */
	for (i = 0; i < 40; i++) {
		sprintf(t, "RESULT MEDIA count=%d", i);
		logit(&r, 20000000UL + i * 1000UL, t);
	}
	n = lt_fetch(&r, 99, buf, sizeof(buf), &total);
	CHECK(n == LT_MAXREQ); CHECK(total == 45);
	for (i = 0; i < n; i++) {
		sprintf(t, "[%5lu.%03lu] RESULT MEDIA count=%d", 20UL, (unsigned long)(30 + i), 30 + i);
		STREQ(rec(buf, i), t);
	}

	/* control characters and line ends */
	lt_init(&r);
	lt_push(&r, "a\tb\001c\r\nignored");
	lt_push(&r, "");
	n = lt_fetch(&r, 10, buf, sizeof(buf), &total);
	CHECK(n == 2); STREQ(rec(buf, 0), "a b c"); STREQ(rec(buf, 1), "");

	/* a very long line is cut without overrunning the next record */
	{
		char big[1100];
		memset(big, 'x', sizeof(big) - 1);
		big[sizeof(big) - 1] = 0;
		lt_push(&r, big);
		lt_push(&r, "next");
		n = lt_fetch(&r, 2, buf, sizeof(buf), &total);
		CHECK(n == 2); CHECK(strlen(rec(buf, 0)) == 79); STREQ(rec(buf, 1), "next");
	}

	/* paths (function 13) */
	{
		char out[40];
		CHECK(lt_text_tail("RAM:Amitosh-Mac.log", out, sizeof(out)) == 19); STREQ(out, "RAM:Amitosh-Mac.log");
		CHECK(lt_text_tail("Work:some/long/folder/Amitosh-Mac-Long-Name.log", out, 20) == 47);
		STREQ(out, "h-Mac-Long-Name.log");
		CHECK(lt_text_tail("abc", out, 4) == 3); STREQ(out, "abc");
		CHECK(lt_text_tail("abcd", out, 4) == 4); STREQ(out, "bcd");
		CHECK(lt_text_tail("", out, 4) == 0); STREQ(out, "");
	}
	printf("%d checks, %d failed\n", checks, fails);
	return fails ? 1 : 0;
}
