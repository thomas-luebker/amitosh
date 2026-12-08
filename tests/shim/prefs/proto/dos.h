#ifndef SHIM_PROTO_DOS_H
#define SHIM_PROTO_DOS_H
#include <exec/types.h>
BPTR Lock(STRPTR name, long mode);			/* tests/prefs_test.cpp */
void UnLock(BPTR lock);
#endif
