/*
 *  notes.c - notes that are shown only once (see notes.h)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>

#include "notes.h"

#define NOTES_MAX 4096

/* No "insert volume ENVARC:" requester on a system without one */
static APTR quiet(void)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	APTR old = me->pr_WindowPtr;
	me->pr_WindowPtr = (APTR)-1;
	return old;
}

static void loud(APTR old)
{
	((struct Process *)FindTask(NULL))->pr_WindowPtr = old;
}

int note_seen(const char *key)
{
	static char buf[NOTES_MAX + 1];
	APTR old = quiet();
	BPTR f = Open((STRPTR)NOTES_FILE, MODE_OLDFILE);
	LONG n = 0;

	if (f) {
		n = Read(f, buf, NOTES_MAX);
		Close(f);
	}
	loud(old);
	buf[n > 0 ? n : 0] = 0;
	return notes_has(buf, key);
}

void note_mark(const char *key)
{
	APTR old;
	BPTR f;
	size_t len = strlen(key);

	if (!len || len > NOTE_KEY_MAX || note_seen(key))
		return;
	old = quiet();
	/* MODE_READWRITE opens the file, or creates it */
	f = Open((STRPTR)NOTES_FILE, MODE_READWRITE);
	if (f) {
		Seek(f, 0, OFFSET_END);
		Write(f, (APTR)key, (LONG)len);
		Write(f, (APTR)"\n", 1);
		Close(f);
	}
	loud(old);
}
