/*
 *  config.c - named configurations: file handling
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

#define ARC_DIR "ENVARC:Amitosh"

void config_path(const char *name, char *out, int outlen)
{
	if (config_is_default(name))
		strncpy(out, "ENVARC:Amitosh_prefs", outlen - 1);
	else
		sprintf(out, ARC_DIR "/%.30s.prefs", name);
	out[outlen - 1] = 0;
}

int config_ensure_dir(void)
{
	BPTR l = Lock((STRPTR)ARC_DIR, ACCESS_READ);
	if (!l && (l = CreateDir((STRPTR)ARC_DIR)) != 0) {
		UnLock(l);
		return 1;
	}
	if (l)
		UnLock(l);
	return l != 0;
}

int config_exists(const char *name)
{
	char path[64];
	BPTR l;
	if (config_is_default(name))
		return 1;
	config_path(name, path, sizeof(path));
	if ((l = Lock((STRPTR)path, ACCESS_READ)) != 0)
		UnLock(l);
	return l != 0;
}

int config_list(char names[][CONFIG_NAME], int max)
{
	struct FileInfoBlock *fib;
	BPTR dir;
	int n = 0, i, k;
	struct Process *me = (struct Process *)FindTask(NULL);
	APTR oldwin = me->pr_WindowPtr;

	if (max < 1)
		return 0;
	strcpy(names[n++], CONFIG_DEFAULT);
	me->pr_WindowPtr = (APTR)-1;
	if ((fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL))) {
		if ((dir = Lock((STRPTR)ARC_DIR, ACCESS_READ))) {
			if (Examine(dir, fib))
				while (n < max && ExNext(dir, fib)) {
					char name[CONFIG_NAME], clean[CONFIG_NAME];
					int len = strlen(fib->fib_FileName);
					if (fib->fib_DirEntryType > 0 || len < 7 || len - 6 > CONFIG_MAX_NAME ||
					    stricmp(fib->fib_FileName + len - 6, ".prefs") != 0)
						continue;
					memcpy(name, fib->fib_FileName, len - 6);
					name[len - 6] = 0;
					if (!config_sanitize(name, clean) || strcmp(clean, name) != 0 ||
					    config_is_default(name))
						continue;		/* not a name we would have made */
					for (k = 1; k < n; k++)
						if (stricmp(names[k], name) == 0)
							break;
					if (k == n)
						strcpy(names[n++], name);
				}
			UnLock(dir);
		}
		FreeDosObject(DOS_FIB, fib);
	}
	me->pr_WindowPtr = oldwin;
	/* sort everything after "Default" */
	for (i = 2; i < n; i++) {
		char tmp[CONFIG_NAME];
		strcpy(tmp, names[i]);
		for (k = i - 1; k >= 1 && stricmp(names[k], tmp) > 0; k--)
			strcpy(names[k + 1], names[k]);
		strcpy(names[k + 1], tmp);
	}
	return n;
}

int config_delete(const char *name)
{
	char path[64];
	if (config_is_default(name))
		return 0;
	config_path(name, path, sizeof(path));
	return DeleteFile((STRPTR)path) != 0;
}

int config_rom(const char *name, char *out, int outlen)
{
	char path[64], line[300];
	FILE *f;
	int found = 0;

	config_path(name, path, sizeof(path));
	if (!(f = fopen(path, "r")))
		return 0;
	while (fgets(line, sizeof(line), f))
		if (strncmp(line, "rom ", 4) == 0) {
			int len = strlen(line);
			while (len > 4 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
				line[--len] = 0;
			strncpy(out, line + 4, outlen - 1);
			out[outlen - 1] = 0;
			found = out[0] != 0;
			break;
		}
	fclose(f);
	return found;
}
