/*
 *  mountcmd.h - run-time mounting of disk images: the pure parts
 *
 *  Verb parsing, record packing, path helpers and kind detection for the
 *  host channel functions 6..11 (see docs/MACAGENT.md). No OS calls, valid C
 *  and C++; tests/mount_test.c runs it on the Mac.
 */

#ifndef MOUNTCMD_H
#define MOUNTCMD_H

#include <stdint.h>

/* media kinds (also the d1 argument of the mount function) */
enum { MNT_AUTO = 0, MNT_FLOPPY = 1, MNT_CD = 2, MNT_HD = 3 };

/* mount flags (d2 of the mount function), unmount flags */
#define MNT_F_RO	1	/* read-only */
#define MNT_F_WRITE	2	/* explicitly writable (floppy and hard disk images; CDs are never writable) */
#define MNT_F_FORCE	4	/* eject: take the drive offline even when the Mac says the volume is busy */

/* error codes (negative d0 of the functions; names are used in RESULT lines) */
enum {
	MNT_OK = 0,
	MNT_E_PATH = -1,	/* path not found, not a file, or cannot be opened */
	MNT_E_KIND = -2,	/* kind not known / not supported */
	MNT_E_BUSY = -3,	/* the Mac says the volume is in use */
	MNT_E_ALREADY = -4,	/* this image is already mounted */
	MNT_E_FULL = -5,	/* media table full */
	MNT_E_NOMEM = -6,
	MNT_E_MAC = -7,		/* the Mac returned an error (code in the error text) */
	MNT_E_ARG = -8,
	MNT_E_HANDLE = -9,	/* no such handle */
	MNT_E_DRIVER = -10	/* Mac driver not ready (still booting) */
};

const char *mnt_err_name(int code);		/* "busy", "notfound", ... */
const char *mnt_kind_name(int kind);		/* "floppy", "cd", "hd", "auto" */
int mnt_kind_from_name(const char *s);		/* -1 = unknown word */

/* ---- command file verbs ---- */
enum { MV_NONE = 0, MV_MOUNT, MV_EJECT, MV_MEDIA, MV_BAD };

typedef struct {
	int verb;
	char path[256];		/* MOUNT path, EJECT path (empty when a handle is given) */
	int kind;		/* MNT_AUTO .. MNT_HD */
	int flags;		/* MNT_F_* */
	int handle;		/* EJECT <handle>, else 0 */
	char err[48];		/* MV_BAD: what is wrong */
} mnt_cmd;

/* MOUNT <path> [floppy|cd|hd|auto] [ro|rw]    path may be "quoted"
   EJECT <handle|path> [force]
   MEDIA
   MV_NONE: not one of ours (the line goes to the Mac application) */
int mnt_parse_cmd(const char *line, mnt_cmd *c);

/* ---- directory records (function 6) ---- */
#define MNT_DIR_REC	36	/* flags(1) size(4, big endian) name(31, NUL padded) */
#define MNT_T_DIR	1
#define MNT_T_FILE	2
#define MNT_T_VOL	3
#define MNT_T_TRUNC	0x80	/* ORed into flags: the name did not fit, ask function 11 for the full path */
#define MNT_T_IMAGE	0x40	/* ORed into the flags of a file whose name or size says disk image (0.2.0) */

typedef struct {
	int type;
	uint32_t size;
	char name[108];
} mnt_ent;

void mnt_pack_dirent(uint8_t *rec, int type, uint32_t size, const char *name);
int mnt_ent_cmp(const void *a, const void *b);		/* volumes, dirs, image files, other files; case-insensitive */
/* 1 when a file of this name and size looks like a disk image the Mac can mount (extension, or a floppy size) */
int mnt_is_image(const char *name, uint64_t size);
void mnt_sort(mnt_ent *e, int n);

/* ---- media records (function 9) ---- */
#define MNT_MEDIA_REC	168	/* handle(1) kind(1) flags(1) state(1) drive(2) vref(2) path(128) volume(32) */
#define MNT_S_PENDING	0	/* attached, the Mac has not shown a volume yet */
#define MNT_S_MOUNTED	1	/* the Mac has a volume on it */
#define MNT_S_UNCONFIRMED 2	/* no volume appeared (not HFS, or the Mac does not hot-mount this) */

void mnt_pack_media(uint8_t *rec, int handle, int kind, int ro, int state, int drive, int vref,
		    const char *path, const char *volume);

/* ---- paths ---- */
/* dir + name -> out. "" + "Work:" -> "Work:" ; "Work:" + "x" -> "Work:x" ; "Work:a" + "x" -> "Work:a/x" */
int mnt_path_join(const char *dir, const char *name, char *out, int outsize);
/* "Work:a/b" -> "Work:a" ; "Work:a" -> "Work:" ; "Work:" -> "" (the volume list) */
void mnt_path_parent(const char *path, char *out, int outsize);

/* ---- kind detection ---- */
/* hdr = first bytes of the file (at least 512 when the file has them). */
int mnt_pick_kind(const char *name, uint64_t size, const uint8_t *hdr, uint32_t hdr_len);
/* flags actually used: CDs always read-only; floppy / hard disk read-only unless MNT_F_WRITE and not MNT_F_RO */
int mnt_effective_ro(int kind, int flags);

/* ---- drag and drop from Workbench (appdrop_amiga.cpp, 0.2.1) ---- */
enum { DROP_COPY = 0, DROP_MOUNT = 1 };
/* A dropped file: mount it (a Mac disk or CD image) or copy it to the drop folder. hdr = the first
   bytes of the file (IMGFMT_HDR_BYTES when it has them). Stricter than mnt_is_image: a name like
   .img, .dsk or .hdf (Amiga hard files!) or no extension at all needs a Mac signature (Apple partition
   map, HFS/MFS/HFS+ volume header, DiskCopy 4.2); .bin needs a raw CD sector layout (MacBinary is
   .bin as well); .iso, .toast, .cdr, .cue, .hfv, .hfs, .dc42, .diskcopy, .dmg are always images. */
int drop_classify(const char *name, uint64_t size, const uint8_t *hdr, uint32_t hdr_len);

#define DROP_NAME_MAX	31		/* HFS file names */
#define DROP_MAX_ITEMS	64		/* icons taken from one drop */
#define DROP_MAX_FILES	2000		/* a dropped drawer: files and drawers in it */
#define DROP_MAX_BYTES	(64UL * 1024 * 1024)	/* ... and bytes */
#define DROP_MAX_DEPTH	16		/* ... and nesting */
enum { DROP_OK = 0, DROP_TOO_MANY, DROP_TOO_BIG, DROP_TOO_DEEP };
/* Can a drawer of this size be copied? DROP_OK or the first limit it breaks. */
int drop_tree_verdict(uint32_t files, uint64_t bytes, int depth);
/* The text for a verdict ("more than 2000 files", ...), "" for DROP_OK */
const char *drop_verdict_text(int verdict);
/* Name of the copy in the drop folder: the last part of src (a path or a name), at most
   DROP_NAME_MAX characters with the extension kept, a leading '.' as '_' (the Mac would not show it).
   n > 1 adds " n" before the extension ("Read Me 2.txt"). */
void drop_name(const char *src, int n, char *out, int outsize);

/* ---- RESULT lines (answers to command file verbs) ---- */
void mnt_fmt_mount_ok(char *out, int size, int handle, int kind, int ro, int drive, const char *path);
void mnt_fmt_error(char *out, int size, const char *verb, int code, const char *detail, const char *path);
void mnt_fmt_eject_ok(char *out, int size, int handle, int forced);
void mnt_fmt_media_head(char *out, int size, int count);
void mnt_fmt_media_row(char *out, int size, int handle, int kind, int ro, int state, int drive,
		       int vref, const char *volume, const char *path);
void mnt_fmt_mounted(char *out, int size, int handle, const char *volume, int vref, int drive);

/* ---- log tail (function 12) and file paths (function 13) ---- */
#define LT_REC		80	/* bytes per record handed to the Mac: C string of at most 79 characters, NUL padded */
#define LT_KEEP		16	/* lines kept by the host */
#define LT_MAXREQ	10	/* most lines one call returns */

typedef struct {
	char line[LT_KEEP][LT_REC];
	uint32_t total;		/* lines pushed since the start (the Mac only compares it) */
} lt_ring;

void lt_init(lt_ring *r);
/* One log line as written to the file ("[ssss.mmm] text", with or without the line end): cut at the first CR / LF,
   other control characters become spaces, cut at 79 characters. */
void lt_push(lt_ring *r, const char *text);
/* The last min(max, LT_MAXREQ, outsize / LT_REC, lines held) lines, oldest first, as LT_REC byte records into out.
   Returns the number of records; *total = lines pushed so far. */
int lt_fetch(const lt_ring *r, int max, uint8_t *out, int outsize, uint32_t *total);
/* C string s into out (size bytes with the NUL): all of it, or the LAST size-1 characters when longer.
   Returns the full length of s. */
int lt_text_tail(const char *s, char *out, int size);

#endif
