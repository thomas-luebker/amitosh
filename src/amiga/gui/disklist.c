/*
 *  disklist.c - the disk list logic of the settings (pure, no AmigaOS calls)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Kept apart from settings.c so the host test (tests/disklist_test.c) can
 *  link it. Index 0 is the startup disk.
 */
#include <string.h>

#include "settings.h"

int disk_add(struct settings *s, const char *path)
{
	if (!path[0] || s->disk_count >= MAX_DISKS)
		return 0;
	strncpy(s->disks[s->disk_count], path, PATHLEN - 1);
	s->disks[s->disk_count][PATHLEN - 1] = 0;
	s->disk_count++;
	return 1;
}

void disk_remove(struct settings *s, int index)
{
	if (index < 0 || index >= s->disk_count)
		return;
	for (; index < s->disk_count - 1; index++)
		strcpy(s->disks[index], s->disks[index + 1]);
	s->disks[--s->disk_count][0] = 0;
}

int disk_move_up(struct settings *s, int index)
{
	char tmp[PATHLEN];
	if (index < 1 || index >= s->disk_count)
		return index;
	strcpy(tmp, s->disks[index]);
	strcpy(s->disks[index], s->disks[index - 1]);
	strcpy(s->disks[index - 1], tmp);
	return index - 1;
}
