/*
 *  notes.h - notes that are shown only once
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  A hint that is true but needs no answer (the 68060 copyback note, "the AHI
 *  mode of these settings cannot be used, Paula plays") is shown the first
 *  time only. The keys of notes already shown are kept one per line in
 *  ENVARC:Amitosh_notes, apart from the settings: the settings windows rewrite
 *  the prefs files from their own fields, and the emulator never writes them
 *  while the Mac runs. Deleting the file shows every note again.
 *
 *  notes_has() is plain C so tests/notes_test.c can use it.
 */
#ifndef AMITOSH_NOTES_H
#define AMITOSH_NOTES_H

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NOTES_FILE "ENVARC:Amitosh_notes"
#define NOTE_KEY_MAX 40

/* 1 = key is a whole line of text (lines end in LF; CR and trailing blanks ignored) */
static inline int notes_has(const char *text, const char *key)
{
	size_t klen = strlen(key);
	const char *p = text;

	if (!klen)
		return 0;
	while (*p) {
		const char *e = strchr(p, '\n');
		size_t len = e ? (size_t)(e - p) : strlen(p);
		size_t n = len;
		while (n && (p[n - 1] == '\r' || p[n - 1] == ' ' || p[n - 1] == '\t'))
			n--;
		if (n == klen && memcmp(p, key, klen) == 0)
			return 1;
		if (!e)
			break;
		p = e + 1;
	}
	return 0;
}

/* notes.c (AmigaOS). note_seen: 1 = the note was shown before. note_mark: remember it */
int  note_seen(const char *key);
void note_mark(const char *key);

#ifdef __cplusplus
}
#endif
#endif
