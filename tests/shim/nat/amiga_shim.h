/* Host shim for tests/nat_test.cpp: just enough exec/dos for the real
   src/basilisk/AmigaOS/ether_nat.cpp. Forced in first (-include), so the
   AmigaOS sysdeps.h next to ether_nat.cpp is skipped by its guard. */
#ifndef NAT_AMIGA_SHIM_H
#define NAT_AMIGA_SHIM_H

#define SYSDEPS_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

typedef uint8_t uint8;
typedef int8_t int8;
typedef uint16_t uint16;
typedef int16_t int16;
typedef uint32_t uint32;
typedef int32_t int32;
typedef uint64_t uint64;
typedef int64_t int64;
typedef uint64_t loff_t;

#define REAL_ADDRESSING 1
#define EMULATED_68K 0

typedef uint32_t ULONG;
typedef int32_t LONG;
typedef uint16_t UWORD;
typedef int16_t WORD;
typedef uint8_t UBYTE;
typedef int8_t BYTE;
typedef void *APTR;
typedef char *STRPTR;
typedef const char *CONST_STRPTR;

struct Task { APTR tc_SPLower, tc_SPUpper; };
struct Process { struct Task pr_Task; };
struct Library { int dummy; };
struct DateStamp { LONG ds_Days, ds_Minute, ds_Tick; };

#define MEMF_PUBLIC 1
#define MEMF_CLEAR 0x10000
#define SIGF_SINGLE 0x10
#define SIGBREAKF_CTRL_C 0x1000
#define TAG_END 0

void *AllocVec(ULONG size, ULONG flags);
void FreeVec(void *p);
BYTE AllocSignal(LONG n);
void FreeSignal(LONG n);
struct Library *OpenLibrary(const char *name, ULONG v);
void CloseLibrary(struct Library *l);
struct Task *FindTask(const char *name);
void Signal(struct Task *t, ULONG sigs);
ULONG Wait(ULONG sigs);
ULONG SetSignal(ULONG a, ULONG b);
void Forbid(void);
void Delay(LONG t);
void DateStamp(struct DateStamp *ds);

/* Never compiled into anything: the arguments cast pointers to 32 bit */
extern struct Process sim_proc;
#define CreateNewProcTags(...) (&sim_proc)
#define SocketBaseTags(...) 0

#endif
