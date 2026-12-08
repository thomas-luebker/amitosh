/*
 *  extfs_amiga.h - path calls of extfs.cpp, routed through extfs_amiga.cpp
 *
 *  Included by extfs.cpp on AmigaOS only, after the system headers. With pref extfs "*"
 *  ("All Amiga drives", see vroot.h) the root of the Mac volume is not an Amiga directory:
 *  these wrappers list the volumes there and map "*" "/Work/a" to "Work:a". With any other
 *  value they pass straight through to libnix.
 */

#ifndef EXTFS_AMIGA_H
#define EXTFS_AMIGA_H

#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>

typedef struct xfs_dir_s xfs_dir;

int xfs_stat(const char *path, struct stat *st);
int xfs_access(const char *path, int mode);
int xfs_open(const char *path, int flags, int mode = 0666);
int xfs_creat(const char *path, int mode);
int xfs_mkdir(const char *path, int mode);
xfs_dir *xfs_opendir(const char *path);
struct dirent *xfs_readdir(xfs_dir *d);
int xfs_closedir(xfs_dir *d);

// The real Amiga directory behind a pref "extfs" value: the Shared drawer for "*"
// ("" when there is none), the value itself otherwise. Used for the agent's marker files.
const char *extfs_host_dir(const char *pref);

#ifndef XFS_NO_MACROS
#define stat(p, s)		xfs_stat(p, s)
#define access(p, m)	xfs_access(p, m)
#define open(...)		xfs_open(__VA_ARGS__)
#define creat(p, m)		xfs_creat(p, m)
#define mkdir(p, m)		xfs_mkdir(p, m)
#define opendir(p)		xfs_opendir(p)
#define readdir(d)		xfs_readdir(d)
#define closedir(d)		xfs_closedir(d)
#define DIR				xfs_dir
#endif

#endif
