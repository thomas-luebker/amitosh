/* Host test: the disk list (first disk = startup disk; add, remove, move up).
   Links the real src/amiga/gui/disklist.c. Built and run by "make test". */
#include <stdio.h>
#include <string.h>
#include "settings.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

static int order(const struct settings *s, const char *want)	/* "ABC" = disks "A","B","C" */
{
	int i;
	if (s->disk_count != (int)strlen(want)) return 0;
	for (i = 0; i < s->disk_count; i++)
		if (s->disks[i][0] != want[i] || s->disks[i][1]) return 0;
	return 1;
}

int main(void)
{
	static struct settings s;
	char big[PATHLEN + 50];
	int i;

	memset(&s, 0, sizeof s);
	CHECK(!disk_add(&s, ""));				/* empty path refused */
	CHECK(disk_add(&s, "A") && disk_add(&s, "B") && disk_add(&s, "C"));
	CHECK(order(&s, "ABC"));				/* first added = startup disk */

	CHECK(disk_move_up(&s, 2) == 1 && order(&s, "ACB"));
	CHECK(disk_move_up(&s, 1) == 0 && order(&s, "CAB"));	/* C is now the startup disk */
	CHECK(disk_move_up(&s, 0) == 0 && order(&s, "CAB"));	/* already first */
	CHECK(disk_move_up(&s, 3) == 3 && order(&s, "CAB"));	/* out of range: unchanged */
	CHECK(disk_move_up(&s, -1) == -1 && order(&s, "CAB"));

	disk_remove(&s, 0);					/* removing the startup disk promotes the next */
	CHECK(order(&s, "AB"));
	disk_remove(&s, 5); disk_remove(&s, -1);		/* out of range: no-op */
	CHECK(order(&s, "AB"));
	CHECK(s.disks[2][0] == 0);				/* the vacated slot is cleared */
	disk_remove(&s, 1); disk_remove(&s, 0);
	CHECK(s.disk_count == 0);
	disk_remove(&s, 0);
	CHECK(s.disk_count == 0);

	for (i = 0; i < MAX_DISKS; i++) CHECK(disk_add(&s, "X"));
	CHECK(!disk_add(&s, "Y") && s.disk_count == MAX_DISKS);	/* list is full */

	memset(big, 'p', sizeof big - 1); big[sizeof big - 1] = 0;
	disk_remove(&s, 0);
	CHECK(disk_add(&s, big));				/* over-long path is cut, terminated */
	CHECK(strlen(s.disks[s.disk_count - 1]) == PATHLEN - 1);

	puts(failed ? "disklist_test: FAILED" : "disklist_test: ok");
	return failed;
}
