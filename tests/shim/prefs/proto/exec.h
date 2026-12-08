#ifndef SHIM_PROTO_EXEC_H
#define SHIM_PROTO_EXEC_H
#include <exec/types.h>
#include <dos/dosextens.h>
struct Process *shim_process(void);			/* tests/prefs_test.cpp */
#define FindTask(x) ((void)(x), shim_process())
#endif
