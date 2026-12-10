/*
 *  imagefmt.h - disk and CD image formats, pure logic (no OS calls)
 *
 *  Recognises, from a header buffer plus the file size, how a file maps to the
 *  data a Mac sees. Written as a C subset so tests/imagefmt_test.c can compile
 *  it on the Mac host (cc) and as C++ for the Amiga build.
 */

#ifndef IMAGEFMT_H
#define IMAGEFMT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Number of header bytes imgfmt_detect() wants (more is fine) */
#define IMGFMT_HDR_BYTES 4096

enum {
	IMG_RAW = 0,		/* flat disk image, 0..511 byte header allowed (old rule) */
	IMG_ISO,		/* cooked 2048 bytes/sector: .iso, Toast, .cdr, hybrid */
	IMG_BIN2352,		/* raw 2352 bytes/sector with sync, Mode 1 or Mode 2 */
	IMG_MODE2_2336,		/* 2336 bytes/sector (Mode 2 without sync/header) */
	IMG_DC42,		/* DiskCopy 4.2 floppy image, 84 byte header */
	IMG_CUE			/* .cue sheet: the caller must parse it, see below */
};

typedef struct {
	int kind;
	uint32_t sector_size;	/* bytes per sector in the file */
	uint32_t data_off;	/* where the 2048 (or 512) user bytes sit inside a sector */
	uint32_t data_size;	/* user bytes per sector (= sector_size when cooked) */
	uint64_t start;		/* file offset of the first sector */
	uint64_t length;	/* user bytes the Mac sees */
	int is_cd;		/* image of a CD (a TOC can be made up) */
	int apm_block;		/* block size of an Apple partition map, 0 = none seen */
	int read_only;		/* the layout cannot be written back safely */
} imgfmt_layout;

/* Work out the layout. `name` is only used for its extension (may be NULL).
   Returns the kind. For IMG_CUE only .kind is set. */
int imgfmt_detect(const uint8_t *hdr, uint32_t hdr_len, uint64_t file_size,
		  const char *name, imgfmt_layout *out);

/* Bytes that can be moved in one go starting at logical offset `logical`
   (rest of the sector, or the rest of the image when the layout is flat).
   Sets *phys to the matching file offset. 0 = past the end. */
uint64_t imgfmt_contig(const imgfmt_layout *l, uint64_t logical, uint64_t *phys);

/* ---- .cue sheets ---- */

typedef struct {
	char file[256];		/* FILE name of the data track as written */
	int track;		/* track number of the data track */
	uint32_t sector_size, data_off, data_size;
	uint32_t start_sector;	/* INDEX 01 of the data track, within its file */
	uint32_t end_sector;	/* first sector after the track in the same file, 0 = to end of file */
} imgfmt_cue;

/* Parse a cue sheet, pick the first data track. 1 = found, 0 = no usable data track */
int imgfmt_cue_parse(const char *text, uint32_t len, imgfmt_cue *out);

/* Layout of the data track inside its (already opened) file */
void imgfmt_cue_layout(const imgfmt_cue *c, uint64_t file_size, imgfmt_layout *out);

/* ---- Apple partition maps ---- */

/* Block size from the driver descriptor ("ER" at 0): 512/1024/2048/4096, else 0 */
uint32_t imgfmt_er_block_size(const uint8_t *blk0);

/* Is this 512-byte partition map entry ("PM") an Apple_HFS partition? Gives bytes. */
int imgfmt_pm_is_hfs(const uint8_t *entry, uint32_t block, uint64_t *start, uint64_t *len);

typedef int (*imgfmt_read_fn)(void *ctx, void *buf, uint64_t offset, uint32_t len);

/* Search the first 64 * 512 bytes of the (logical) image for the first Apple_HFS
   partition. start/len in bytes. 1 = found, 0 = none (flat volume or no map). */
int imgfmt_find_hfs(imgfmt_read_fn rd, void *ctx, uint64_t *start, uint64_t *len);

/* The same for the index-th (0 = first) Apple_HFS partition in map order: several HFS
   partitions in one image each become a Mac drive (disk.cpp). */
int imgfmt_find_hfs_n(imgfmt_read_fn rd, void *ctx, int index, uint64_t *start, uint64_t *len);

/* Number of Apple_HFS partitions (0 = flat volume or no map), at most IMGFMT_MAX_HFS */
#define IMGFMT_MAX_HFS 8
int imgfmt_count_hfs(imgfmt_read_fn rd, void *ctx);

/* ---- CD table of contents for image files ---- */

/* Fill a 804 byte binary-MSF TOC (SCSI READ TOC format 2) with one data track and
   the lead-out. `track` is the track number, `start_sector` its first sector in
   the disc (without the 150 sector lead-in), `sectors` the length. */
void imgfmt_make_toc(uint8_t *toc, int track, uint32_t start_sector, uint32_t sectors);

/* ---- 64-bit file access (dos.library 3.x Seek() is signed 32 bit) ----
 *
 * Three ways to address a file beyond 2 GB, tried in this order by file64_amiga.cpp:
 *  FIO_SEEK64  MorphOS style packet ACTION_SEEK64 (26400): dp_Arg1 = fh_Arg1,
 *              dp_Arg2 = APTR to a QUAD with the position, dp_Arg3 = mode,
 *              dp_Arg4 = APTR to a QUAD for the old position. Res1 = DOSTRUE, Res2 = 0.
 *  FIO_POS64   AmigaOS 4 style ACTION_CHANGE_FILE_POSITION64 (8001) in the
 *              DosPacket64 overlay (dp_Res0 = -3 marks it, 64 bit values at fixed offsets).
 *  FIO_32      plain Seek(), files of 2 GB and more are refused.
 * The size comes from ACTION_GET_FILE_SIZE64 (8004, same overlay) or, with FIO_SEEK64,
 * from seeking to the end.
 * Layout and rules follow AROS rom/dos64 and compiler/include/dos/dos64.h. */
enum { FIO_32 = 0, FIO_SEEK64 = 1, FIO_POS64 = 2 };

#define FIO_ACTION_SEEK64			26400
#define FIO_ACTION_CHANGE_POSITION64	8001
#define FIO_ACTION_GET_POSITION64		8002
#define FIO_ACTION_GET_SIZE64			8004
#define FIO_DP64_INIT				(-3)
#define FIO_OS4_PKT_BYTES			64	/* DosPacket64 overlay, starts after the 20 byte Message */

/* Fill a DosPacket64 overlay (big endian, offsets 8 type, 12 marker, 20 and 32 object,
   40 64-bit argument, 48 32-bit argument). The Message is not part of it. */
void fio64_os4_build(uint8_t *pkt, int32_t action, uint32_t object, uint64_t arg64, uint32_t arg3);

/* Read the answer: 1 = handler answered in the 64-bit form (marker intact), 0 = it answered
   through the standard packet fields (a handler that does not know the action). */
int fio64_os4_reply(const uint8_t *pkt, uint64_t *res1, uint32_t *res2);

/* A value-returning packet that was refused (res1 -1 or 0 together with an error code) */
int fio64_unsupported(uint64_t res1, uint32_t res2);

/* Does [phys, phys+n) need more than a signed 32 bit position? */
int fio64_needs64(uint64_t phys, uint64_t n);

/* Which size to trust: fib_Size (32 bit) or the 64-bit answer. The 64-bit answer must agree
   with the low 32 bits of fib_Size unless that is a sentinel (0, 0x7FFFFFFF, 0xFFFFFFFF). */
uint64_t fio64_pick_size(uint32_t fib32, int ok64, uint64_t size64);

/* Store/load a 64-bit value as two big-endian longs (the QUAD pointers of ACTION_SEEK64) */
void fio64_put64(uint8_t *p, uint64_t v);
uint64_t fio64_get64(const uint8_t *p);

/* ---- Devices ---- */

/* READ CAPACITY(10) reply (8 bytes): 1 = ok, 2 = capped, use READ CAPACITY(16), 0 = bad */
int imgfmt_parse_cap10(const uint8_t *r, uint64_t *blocks, uint32_t *block_size);
/* READ CAPACITY(16) reply (32 bytes) */
int imgfmt_parse_cap16(const uint8_t *r, uint64_t *blocks, uint32_t *block_size);

enum {
	IMG_ACC_OK = 0,
	IMG_ACC_NEED64 = 1	/* addresses above 4 GB but the device offers no 64-bit access */
};
/* May the byte range [start, start+size) be addressed with the device's commands? */
int imgfmt_dev_access(uint64_t start, uint64_t size, int nsd64, int td64);

/* Keep [start, start+size) inside a device of `total` bytes.
   Returns 0 = fits, 1 = size was reduced (in *size), -1 = start is outside. */
int imgfmt_clamp_range(uint64_t start, uint64_t *size, uint64_t total);

#ifdef __cplusplus
}
#endif

#endif
