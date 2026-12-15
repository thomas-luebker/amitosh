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

#define EXCLUSIVE_LOCK (-1)
#define ERROR_OBJECT_IN_USE 202
#define ERROR_OBJECT_NOT_FOUND 205
#define ERROR_OBJECT_WRONG_TYPE 212
#define ERROR_DEVICE_NOT_MOUNTED 218
#define ERROR_READ_PROTECTED 224
extern const char *shim_inuse;			/* the one file "another program" has open */
extern int shim_inuse_err;				/* what opening it fails with: 0 = shared open works */
extern const char *shim_noread;			/* the one file that is read-protected */
static long shim_ioerr;
static inline long IoErr(void) { return shim_ioerr; }
static inline APTR FindTask(const char *n) { static struct Process p; (void)n; return &p; }
static inline BPTR Lock(STRPTR path, int mode)
{
	struct stat st;
	if (stat((const char *)path, &st) != 0) {
		shim_ioerr = strchr((const char *)path, ':') ? ERROR_DEVICE_NOT_MOUNTED : ERROR_OBJECT_NOT_FOUND;
		return 0;
	}
	if (mode == EXCLUSIVE_LOCK && shim_inuse && strcmp(shim_inuse, (const char *)path) == 0) {
		shim_ioerr = ERROR_OBJECT_IN_USE;
		return 0;
	}
	return 1;
}
static inline void UnLock(BPTR l) { (void)l; }
#define MODE_OLDFILE 1005
#define OFFSET_BEGINNING (-1)
#define OFFSET_CURRENT 0
#define OFFSET_END 1
struct DateStamp { long ds_Days, ds_Minute, ds_Tick; };
extern long shim_seek_ticks;			/* how long a read after a seek "takes" */
static long shim_now;
static inline BPTR Open(STRPTR p, long m)
{
	struct stat st;
	(void)m;
	if (stat((const char *)p, &st) == 0 && S_ISDIR(st.st_mode)) { shim_ioerr = ERROR_OBJECT_WRONG_TYPE; return 0; }
	if (shim_inuse && shim_inuse_err && strcmp(shim_inuse, (const char *)p) == 0) { shim_ioerr = shim_inuse_err; return 0; }
	if (shim_noread && strcmp(shim_noread, (const char *)p) == 0) { shim_ioerr = ERROR_READ_PROTECTED; return 0; }
	return (BPTR)fopen((const char *)p, "rb");
}
/* AmigaDOS Seek: returns the position before the move */
static inline long Seek(BPTR f, long pos, long m)
{
	long old = ftell((FILE *)f);
	if (fseek((FILE *)f, pos, m == OFFSET_END ? SEEK_END : m == OFFSET_CURRENT ? SEEK_CUR : SEEK_SET))
		return -1;
	return old;
}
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
