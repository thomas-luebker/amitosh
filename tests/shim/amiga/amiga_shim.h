/* Host shim for src/amiga/gui/precheck.c: the few AmigaOS types and calls it
   uses. Lock() looks at the real host file system, so a test can create or
   leave out files; the memory figures and the CPU flags are variables. */
#ifndef AMIGA_SHIM_H
#define AMIGA_SHIM_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef unsigned int ULONG;
typedef unsigned char UBYTE, *STRPTR;
typedef void *APTR;
typedef long BPTR;
struct Library { int x; };
struct Process { APTR pr_WindowPtr; };
struct List { int x; };
struct ExecBase { unsigned short AttnFlags; struct List DeviceList; };
extern struct ExecBase *SysBase;

#define INVALID_ID 0xFFFFFFFFUL
#define ACCESS_READ (-2)
#define MEMF_FAST 4UL
#define MEMF_PUBLIC 1UL
#define MEMF_TOTAL (1UL << 19)
#define MEMF_LARGEST (1UL << 17)
#define AFF_68060 (1 << 7)
#define CACRF_CopyBack 0x80000000UL

extern int shim_has_fast;
extern unsigned long shim_fast_free, shim_fast_largest, shim_copyback;
extern const char *shim_device;			/* the one exec device that "exists" */

static inline APTR FindTask(const char *n) { static struct Process p; (void)n; return &p; }
static inline BPTR Lock(STRPTR path, int mode)
{
	struct stat st; (void)mode;
	return stat((const char *)path, &st) == 0 ? 1 : 0;
}
static inline void UnLock(BPTR l) { (void)l; }
#define MODE_OLDFILE 1005
#define OFFSET_BEGINNING (-1)
struct DateStamp { long ds_Days, ds_Minute, ds_Tick; };
extern long shim_seek_ticks;			/* how long a read after a seek "takes" */
static long shim_now;
static inline BPTR Open(STRPTR p, long m) { (void)m; return (BPTR)fopen((const char *)p, "rb"); }
static inline long Seek(BPTR f, long pos, long m) { (void)m; return fseek((FILE *)f, pos, SEEK_SET) ? -1 : 0; }
static inline long Read(BPTR f, void *buf, long n) { shim_now += shim_seek_ticks; return (long)fread(buf, 1, n, (FILE *)f); }
static inline void Close(BPTR f) { fclose((FILE *)f); }
static inline void DateStamp(struct DateStamp *d) { d->ds_Days = 0; d->ds_Minute = shim_now / 3000; d->ds_Tick = shim_now % 3000; }
static inline void Forbid(void) {}
static inline void Permit(void) {}
static inline APTR FindName(struct List *l, STRPTR n)
{
	(void)l;
	return shim_device && strcmp(shim_device, (const char *)n) == 0 ? (APTR)1 : NULL;
}
static inline APTR OpenResource(STRPTR n) { (void)n; return NULL; }
static inline ULONG CacheControl(ULONG a, ULONG b) { (void)a; (void)b; return (ULONG)shim_copyback; }
static inline unsigned long AvailMem(unsigned long f)
{
	if (!(f & MEMF_FAST) && !(f & MEMF_PUBLIC)) return 0;
	if (f & MEMF_TOTAL) return shim_has_fast ? shim_fast_free : 0;
	return (f & MEMF_LARGEST) ? shim_fast_largest : shim_fast_free;
}
static inline ULONG NextDisplayInfo(ULONG m) { (void)m; return INVALID_ID; }
static inline int IsCyberModeID(ULONG m) { (void)m; return 0; }
#endif
