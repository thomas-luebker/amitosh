/*
 *  launcher.c - starts the Amitosh build that fits this CPU
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Needs nothing but AmigaOS: it picks CPU/Amitosh.060, .040 or .020, gives
 *  it a big enough stack and passes on the keywords ASSISTANT, GADTOOLS and
 *  CONFIG=<name>. Those come from the Shell line or from the tool types of the
 *  icon that was double-clicked, so one small program serves the main icon, both
 *  settings icons and the first-boot assistant icon. One icon per configuration:
 *  duplicate the Amitosh icon and set the tool type CONFIG=<name>.
 *  A project icon whose default tool is this program (a Mac disk image, def_hfv.info)
 *  becomes BOOT="<path of the image>": started with it, or mounted into the running Amitosh.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <dos/dosextens.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <intuition/intuition.h>
#include <proto/intuition.h>
#include <string.h>

static const char verstag[] __attribute__((used)) = "$VER: Amitosh 0.2.4 (16.12.2026)";	/* also AMITOSH_VERSION in main_amiga.cpp */
extern struct ExecBase *SysBase;
struct Library *IconBase;
struct IntuitionBase *IntuitionBase;

static const char *words[] = { "ASSISTANT", "GADTOOLS", "LOG", NULL };

static void add_word(char *line, int size, const char *word)
{
	int n = strlen(line);
	if (n + 1 + (int)strlen(word) < size) {
		line[n] = ' ';
		strcpy(line + n + 1, word);
	}
}

/*  The new process SystemTags makes has no PROGDIR: of its own, so the command must
 *  not be named "PROGDIR:CPU/...": that made AmigaOS ask for a volume called PROGDIR:.
 *  Resolve our own drawer to a full path (GetProgramDir -> NameFromLock) instead. */
static void build_line(char *line, int size, const char *cpu, const char *args)
{
	char path[260];
	BPTR dir = GetProgramDir();
	char *fn = "CPU/Amitosh.";
	line[0] = 0;
	if (dir && NameFromLock(dir, (STRPTR)path, sizeof(path) - 40)) {
		char leaf[40];
		strcpy(leaf, fn);
		strcat(leaf, cpu);
		if (AddPart((STRPTR)path, (STRPTR)leaf, sizeof(path))) {
			strcpy(line, "\"");
			strncat(line, path, size - 20 - strlen(args));
			strcat(line, "\"");
			strcat(line, args);
			return;
		}
	}
	strcpy(line, "PROGDIR:CPU/Amitosh.");
	strcat(line, cpu);
	strcat(line, args);
}

/* One start of the real program. The handles belong to SystemTags when it runs the command; when it
   cannot (-1) they are still ours to close. */
static LONG run(char *line, int size, const char *cpu, const char *args)
{
	BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)"NIL:", MODE_NEWFILE);
	LONG rc;
	build_line(line, size, cpu, args);
	rc = SystemTags((STRPTR)line,
		SYS_Input, in,
		SYS_Output, out,
		NP_StackSize, 200000,
		TAG_END);
	if (rc == -1) {
		if (in)
			Close(in);
		if (out)
			Close(out);
	}
	return rc;
}

/* From Workbench there is no console: a failure must show up in a requester, not vanish */
static void complain(const char *line)
{
	static char text[400];
	struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"Amitosh", (UBYTE *)"%s", (UBYTE *)"OK" };
	APTR arg[1];
	strcpy(text, "Amitosh could not be started.\n\nThis program looks for its CPU drawer next to itself "
		"(CPU/Amitosh.020, .040, .060). Keep the Amitosh drawer together, and run Prepare Amitosh "
		"once.\n\nTried: ");
	strncat(text, line, sizeof(text) - strlen(text) - 1);
	if ((IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 36))) {
		arg[0] = (APTR)text;
		EasyRequestArgs(NULL, &es, NULL, arg);
		CloseLibrary((struct Library *)IntuitionBase);
	}
}

int main(int argc, char **argv)
{
	char line[900], args[600], *cpu;
	struct Process *me = (struct Process *)FindTask(NULL);
	LONG rc;
	int i;

	/* the best build this CPU can run */
	if (SysBase->AttnFlags & AFF_68060)
		cpu = "060";
	else if (SysBase->AttnFlags & AFF_68040)
		cpu = "040";
	else
		cpu = "020";
	args[0] = 0;

	if (me->pr_CLI) {
		/* from a Shell: pass everything after the command name on as it is (quotes
		   around a CONFIG name with spaces must survive) */
		const char *tail = (const char *)GetArgStr();
		int n;
		while (tail && (*tail == ' ' || *tail == '\t'))
			tail++;
		n = tail ? strlen(tail) : 0;
		while (n > 0 && (tail[n - 1] == '\n' || tail[n - 1] == ' ' || tail[n - 1] == '\t'))
			n--;
		if (n > 0 && n < (int)sizeof(args) - 2) {
			args[0] = ' ';
			memcpy(args + 1, tail, n);
			args[n + 1] = 0;
		}
	} else if (argc == 0 && argv && (IconBase = OpenLibrary((STRPTR)"icon.library", 36))) {
		/* from Workbench: the tool types of the icon that was opened */
		struct WBStartup *wb = (struct WBStartup *)argv;
		if (wb->sm_NumArgs >= 1) {
			BPTR old = CurrentDir(wb->sm_ArgList[0].wa_Lock);
			struct DiskObject *icon = GetDiskObject((STRPTR)wb->sm_ArgList[0].wa_Name);
			CurrentDir(old);
			if (icon) {
				for (i = 0; words[i]; i++) {
					char *v = icon->do_ToolTypes ?
						(char *)FindToolType((CONST_STRPTR *)icon->do_ToolTypes, (STRPTR)words[i]) : NULL;
					if (v && !MatchToolValue((STRPTR)v, (STRPTR)"NO") &&
					    !MatchToolValue((STRPTR)v, (STRPTR)"OFF") &&
					    !MatchToolValue((STRPTR)v, (STRPTR)"FALSE"))
						add_word(args, sizeof(args), words[i]);
				}
				if (icon->do_ToolTypes) {
					char *v = (char *)FindToolType((CONST_STRPTR *)icon->do_ToolTypes, (STRPTR)"CONFIG");
					if (v && v[0] && strlen(v) < 40 && !strchr(v, '"')) {
						add_word(args, sizeof(args), "CONFIG=\"");
						strcat(args, v);
						strcat(args, "\"");
					}
				}
				FreeDiskObject(icon);
			}
		}
		if (wb->sm_NumArgs >= 2 && wb->sm_ArgList[1].wa_Lock) {
			/* a double-clicked project (a disk image): its full path */
			char path[300];
			if (NameFromLock(wb->sm_ArgList[1].wa_Lock, (STRPTR)path, sizeof(path)) &&
			    (!wb->sm_ArgList[1].wa_Name || !wb->sm_ArgList[1].wa_Name[0] ||
			     AddPart((STRPTR)path, wb->sm_ArgList[1].wa_Name, sizeof(path))) &&
			    !strchr(path, '"') && strlen(args) + strlen(path) + 10 < sizeof(args)) {
				add_word(args, sizeof(args), "BOOT=\"");
				strcat(args, path);
				strcat(args, "\"");
			}
		}
		CloseLibrary(IconBase);
	}

	rc = run(line, sizeof(line), cpu, args);
	if (rc == -1 && strcmp(cpu, "020") != 0) {
		/* this CPU's build is missing: fall back to the 68020 one */
		rc = run(line, sizeof(line), "020", args);
	}
	if (rc == -1)
		complain(line);
	return rc == 0 ? 0 : 5;
}
