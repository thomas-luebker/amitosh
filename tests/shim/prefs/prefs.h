/* Host shim: an in-memory stand-in for the core's prefs.cpp item list */
#ifndef SHIM_PREFS_H
#define SHIM_PREFS_H
#include <stdint.h>
const char *PrefsFindString(const char *name, int index = 0);
int32_t PrefsFindInt32(const char *name);
bool PrefsFindBool(const char *name);
void PrefsAddString(const char *name, const char *s);
void PrefsRemoveItem(const char *name, int index = 0);
void PrefsReplaceString(const char *name, const char *s, int index = 0);
void PrefsReplaceInt32(const char *name, int32_t v);
void PrefsReplaceBool(const char *name, bool b);
void SavePrefs(void);
#endif
