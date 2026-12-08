/*
 *  config.h - named configurations (ENVARC:Amitosh/<name>.prefs)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  "Default" is the file ENVARC:Amitosh_prefs, exactly as before named
 *  configurations existed. Every other name is a file in the drawer
 *  ENVARC:Amitosh. The pref "config" names the active one.
 */
#ifndef AMITOSH_CONFIG_H
#define AMITOSH_CONFIG_H

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CONFIG_MAX_NAME 30
#define CONFIG_NAME (CONFIG_MAX_NAME + 1)		/* buffer size */
#define MAX_CONFIGS 32
#define CONFIG_DEFAULT "Default"

/* Make a plain name: keeps letters, digits, space, - and _, drops everything
   else, no leading or trailing spaces, at most 30 characters. "default" in any
   case becomes "Default". Returns the length (0 = nothing usable). Pure. */
static inline int config_sanitize(const char *in, char *out)
{
	int n = 0, i;
	for (i = 0; in[i] && n < CONFIG_MAX_NAME; i++) {
		char c = in[i];
		int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
			c == '-' || c == '_' || (c == ' ' && n > 0);
		if (ok)
			out[n++] = c;
	}
	while (n > 0 && out[n - 1] == ' ')
		n--;
	out[n] = 0;
	if (n == 7 && strlen(CONFIG_DEFAULT) == 7) {
		static const char d[] = "default";
		int k;
		for (k = 0; k < 7; k++)
			if ((out[k] | 0x20) != d[k])
				break;
		if (k == 7)
			strcpy(out, CONFIG_DEFAULT);
	}
	return n;
}

static inline int config_is_default(const char *name)
{
	return !name[0] || strcmp(name, CONFIG_DEFAULT) == 0;
}

/* Where the prefs of a configuration live (Default: ENVARC:Amitosh_prefs) */
void config_path(const char *name, char *out, int outlen);
/* Create ENVARC:Amitosh if needed. 1 = the drawer is there */
int  config_ensure_dir(void);
/* "Default" first, then the files in ENVARC:Amitosh, sorted. Returns how many */
int  config_list(char names[][CONFIG_NAME], int max);
int  config_exists(const char *name);
/* Delete a configuration file (never Default). 1 = done */
int  config_delete(const char *name);
/* The "rom" line of a configuration's file; 1 = there is one */
int  config_rom(const char *name, char *out, int outlen);

#ifdef __cplusplus
}
#endif
#endif
