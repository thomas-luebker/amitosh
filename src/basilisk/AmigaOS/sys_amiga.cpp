/*
 *  sys_amiga.cpp - System dependent routines, Amiga implementation
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <devices/newstyle.h>
#include <devices/trackdisk.h>
#include <devices/scsidisk.h>
#include <resources/disk.h>
#define __USE_SYSBASE
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/disk.h>
#include <inline/dos.h>
#include <inline/exec.h>
#include <inline/disk.h>

#include "sysdeps.h"
#include "main.h"
#include "macos_util.h"
#include "prefs.h"
#include "diskcache.h"
#include "user_strings.h"
#include "curop.h"
#include "profile_amiga.h"
#include "sys.h"
#include "imagefmt.h"
#include "cdimage.h"
#include "file64_amiga.h"
#include "cdaudio_amiga.h"
#include "diskthread_amiga.h"

#define DEBUG 0
#include "debug.h"


// CD image with a cue sheet: every track, the files behind them, the audio player
struct cd_context {
	cdimg *img;
	afile *files[CDIMG_MAX_FILES];	// open files of img->files[] (NULL = not available)
	bool owned[CDIMG_MAX_FILES];	// closed with the context (the data file belongs to the file_handle)
	cdaudio *player;		// NULL when the disc has no audio tracks or sound is off
	struct SignalSemaphore lock;	// serialises seek+read on the data file, shared with the player
};

// File handles are pointers to these structures
struct file_handle {
	bool is_file;			// Flag: plain file or /dev/something?
	bool read_only;			// Copy of Sys_open() flag
	loff_t start_byte;		// Size of file header (if any)
	loff_t size;			// Size of file/device (minus header)

	afile *af;			// The open image file (if is_file == true)
	imgfmt_layout lay;		// Image layout in the file (if is_file == true)
	int toc_track;			// CD image without cue sheet: track number for the made-up TOC
	ULONG toc_start;		// CD image without cue sheet: first sector of that track on the disc
	cd_context *cd;			// CD image with cue sheet (TOC and audio), or NULL
	struct SignalSemaphore *lock;	// cd->lock when the audio player shares the data file, else NULL

	struct IOStdReq *io;	// Pointer to IORequest (if is_file == false)
	ULONG block_size;		// Block size of device (must be a power of two)
	bool is_nsd;			// New style device?
	bool does_64bit;		// Supports 64 bit trackdisk commands (NSCMD_TD_READ64/WRITE64)?
	bool does_td64;			// Supports the TD64 commands (TD_READ64/WRITE64)?
	bool is_ejected;		// Volume has been (logically) ejected
	bool is_2060scsi;		// Enable workaround for 2060scsi.device CD-ROM TD_READ bug
};

extern "C" void hlog(const char *, ...);
// Read cache for image files (pref diskcache): see "Read cache" below
extern struct Task *MainTask;			// main_amiga.cpp: the task that runs the Mac
static struct dc_cache dcache;
static UBYTE *dc_mem = NULL;
static ULONG dc_mem_size = 0;
static bool dc_decided = false;


// Message port for device communication
static struct MsgPort *the_port = NULL;

// Temporary buffer in chip memory
const int TMP_BUF_SIZE = 0x10000;
static UBYTE *tmp_buf = NULL;


/*
 *  Initialization
 */

void SysInit(void)
{
	// Create port and temporary buffer
	the_port = CreateMsgPort();
	tmp_buf = (UBYTE *)AllocMem(TMP_BUF_SIZE, MEMF_CHIP | MEMF_PUBLIC);
	if (the_port == NULL || tmp_buf == NULL) {
		ErrorAlert(STR_NO_MEM_ERR);
		QuitEmulator();
	}
}


/*
 *  Deinitialization
 */

void SysExit(void)
{
	// The drivers have closed their handles: end the disk process
	diskthread_stop();

	// The read cache
	dc_forget(&dcache, NULL);
	dcache.n = 0;
	if (dc_mem)
		FreeVec(dc_mem);
	dc_mem = NULL;

	// Delete port and temporary buffer
	if (the_port) {
		DeleteMsgPort(the_port);
		the_port = NULL;
	}
	if (tmp_buf) {
		FreeMem(tmp_buf, TMP_BUF_SIZE);
		tmp_buf = NULL;
	}
}


/*
 *  Pref "diskthread": from here on this task's transfers run in their own
 *  process. Call from the emulation task while it is still on its own stack.
 */

bool SysStartDiskThread(void)
{
	return diskthread_start();
}


/*
 *  This gets called when no "floppy" prefs items are found
 *  It scans for available floppy drives and adds appropriate prefs items
 */

void SysAddFloppyPrefs(void)
{
	for (int i=0; i<4; i++) {
		ULONG id = GetUnitID(i);
		if (id == DRT_150RPM) {	// We need an HD drive
			char str[256];
			sprintf(str, "/dev/mfm.device/%ld/0/0/2880/512", (long)i);
			PrefsAddString("floppy", str);
		}
	}
}


/*
 *  This gets called when no "disk" prefs items are found
 *  It scans for available HFS volumes and adds appropriate prefs items
 */

void SysAddDiskPrefs(void)
{
	// AmigaOS doesn't support MacOS partitioning, so this probably doesn't make much sense...
}


/*
 *  This gets called when no "cdrom" prefs items are found
 *  It scans for available CD-ROM drives and adds appropriate prefs items
 */

void SysAddCDROMPrefs(void)
{
	// Don't scan for drives if nocdrom option given
	if (PrefsFindBool("nocdrom"))
		return;

	//!!
}


/*
 *  Add default serial prefs (must be added, even if no ports present)
 */

void SysAddSerialPrefs(void)
{
	PrefsAddString("seriala", "serial.device/0");
	PrefsAddString("serialb", "*parallel.device/0");
}


/*
 *  Open a disk or CD image file, detect its layout (see imagefmt.h)
 */

static const char *const BIG_FILE_MSG =
	"Disk image files of 2 GB or more need 64-bit file access, which this file system does "
	"not offer (dos.library 3.x can only seek within 2 GB). AmigaOS 3.2 FFS2, PFS3 and SFS "
	"can do it; otherwise use a device or partition for large disks (NSD/TD64 devices work "
	"beyond 4 GB). The image was not opened";

// Open `name`. NULL on failure; *refused is set when the file exists but is too big for
// the file system (the user has been told).
static afile *open_afile(const char *name, bool &refused)
{
	refused = false;
	afile *a = new afile;
	if (!afile_open(name, a)) {
		delete a;
		return NULL;
	}
	if (a->size >= 0x80000000ULL && a->mode == FIO_32) {
		afile_close(a);
		delete a;
		refused = true;
		WarningAlert(BIG_FILE_MSG);
		return NULL;
	}
	D(bug("image %s: %ld bytes, 64-bit access mode %ld\n", name, (long)a->size, a->mode));
	return a;
}

static void close_afile(afile *a)
{
	if (a) {
		afile_close(a);
		delete a;
	}
}

// A file named in a cue sheet is relative to the sheet; drop any Windows or Unix directories.
static bool cue_sibling(const char *cue_path, const char *file, char *out, size_t outlen)
{
	const char *base = file, *c;
	for (c = file; *c; c++)
		if (*c == '\\' || *c == '/' || *c == ':')
			base = c + 1;
	size_t dir = 0;
	for (size_t i = 0; cue_path[i]; i++)
		if (cue_path[i] == '/' || cue_path[i] == ':')
			dir = i + 1;
	if (dir + strlen(base) >= outlen)
		return false;
	memcpy(out, cue_path, dir);
	strcpy(out + dir, base);
	return true;
}

static bool same_name(const char *a, const char *b)
{
	// AmigaDOS names are not case sensitive
	for (; *a && *b; a++, b++) {
		int x = *a, y = *b;
		if (x >= 'A' && x <= 'Z') x += 32;
		if (y >= 'A' && y <= 'Z') y += 32;
		if (x != y)
			return false;
	}
	return *a == *b;
}

static void free_cd_context(cd_context *cd)
{
	if (!cd)
		return;
	cdaudio_destroy(cd->player);
	for (int i = 0; i < CDIMG_MAX_FILES; i++)
		if (cd->files[i] && cd->owned[i])
			close_afile(cd->files[i]);
	if (cd->img)
		FreeVec(cd->img);
	delete cd;
}

static void *open_image_file(const char *name, bool read_only)
{
	bool refused;
	afile *af = open_afile(name, refused);
	if (!af)
		return NULL;
	uint64 fsize = af->size;
	if (af->write_protected)
		read_only = true;

	// Read the header and detect the layout
	LONG n = 0;
	afile_seek(af, 0, 0);
	if (fsize > 0)
		n = afile_read(af, tmp_buf, fsize < IMGFMT_HDR_BYTES ? (LONG)fsize : IMGFMT_HDR_BYTES);
	if (n < 0)
		n = 0;

	imgfmt_layout lay;
	int toc_track = 1;
	ULONG toc_start = 0;
	cd_context *cd = NULL;
	if (imgfmt_detect(tmp_buf, n, fsize, name, &lay) == IMG_CUE) {

		// Cue sheet: find the data track and the audio tracks and open the files they name
		static imgfmt_cue cue;
		static char bin_name[512];
		LONG len = 0;
		if (fsize > 0 && fsize <= (uint64)TMP_BUF_SIZE) {
			afile_seek(af, 0, 0);
			len = afile_read(af, tmp_buf, fsize);
		}
		close_afile(af);
		af = NULL;
		if (len <= 0) {
			WarningAlert("The cue sheet cannot be read");
			return NULL;
		}
		bool has_data = imgfmt_cue_parse((const char *)tmp_buf, len, &cue) != 0;
		cdimg *img = (cdimg *)AllocVec(sizeof(cdimg), MEMF_PUBLIC | MEMF_CLEAR);
		if (!img)
			return NULL;
		if (cdimg_parse((const char *)tmp_buf, len, img) == 0)
			img->nfiles = img->ntracks = 0;
		bool any_audio = false;
		for (int i = 0; i < img->ntracks; i++)
			any_audio = any_audio || img->tracks[i].is_audio;
		if (!has_data && !any_audio) {
			FreeVec(img);
			WarningAlert("The cue sheet has no data track and no audio track (or is unreadable)");
			return NULL;
		}

		cd = new cd_context;
		memset(cd, 0, sizeof(*cd));
		cd->img = img;
		InitSemaphore(&cd->lock);

		// The data track's file is the one the Mac reads
		if (has_data) {
			if (!cue_sibling(name, cue.file, bin_name, sizeof(bin_name))) {
				WarningAlert("The cue sheet's file name is too long");
				free_cd_context(cd);
				return NULL;
			}
			af = open_afile(bin_name, refused);
			if (!af) {
				if (!refused)	// big files have already been reported
					WarningAlert("The image file named in the cue sheet cannot be opened (it must be in the same drawer)");
				free_cd_context(cd);
				return NULL;
			}
			fsize = af->size;
			if (af->write_protected)
				read_only = true;
			imgfmt_cue_layout(&cue, fsize, &lay);
			toc_track = cue.track;
			toc_start = cue.start_sector;
			if (lay.length == 0) {
				close_afile(af);
				free_cd_context(cd);
				WarningAlert("The data track of the cue sheet lies outside its image file");
				return NULL;
			}
		} else {
			// Audio-only disc: the Mac sees a disc without a file system, only the drive's audio calls work
			memset(&lay, 0, sizeof(lay));
			lay.kind = IMG_CUE;
			lay.sector_size = lay.data_size = 2048;
			lay.is_cd = 1;
			lay.read_only = 1;
			fsize = 0;
		}

		// Every file of the cue sheet: size (and WAVE header) for the disc layout
		int missing = 0;
		for (int i = 0; i < img->nfiles; i++) {
			cdimg_file *cf = &img->files[i];
			char path[512];
			if (!cue_sibling(name, cf->name, path, sizeof(path))) {
				cf->kind = CDF_UNSUPPORTED;
				continue;
			}
			strncpy(cf->name, path, CDIMG_NAME - 1);
			if (cf->kind == CDF_UNSUPPORTED)
				continue;
			if (has_data && af && same_name(path, bin_name)) {
				cd->files[i] = af;			// shared with the Mac's reads
				cd->owned[i] = false;
			} else {
				bool r;
				cd->files[i] = open_afile(path, r);
				cd->owned[i] = true;
				if (!cd->files[i]) {
					missing++;
					cf->kind = CDF_UNSUPPORTED;
					continue;
				}
			}
			cf->base = 0;
			cf->bytes = cd->files[i]->size;
			if (cf->kind == CDF_WAVE) {
				uint64 off = 0, sz = 0;
				LONG hn = 0;
				if (afile_seek(cd->files[i], 0, 0))
					hn = afile_read(cd->files[i], tmp_buf, IMGFMT_HDR_BYTES);
				if (hn > 0 && cdimg_wav_data(tmp_buf, hn, cd->files[i]->size, &off, &sz)) {
					cf->base = off;
					cf->bytes = sz;
				} else {
					cf->kind = CDF_UNSUPPORTED;
					missing++;
				}
			}
		}
		cdimg_layout(img);
		if (missing)
			WarningAlert("Some audio files named in the cue sheet are missing or not 16 bit 44.1 kHz stereo (BINARY or WAVE); those tracks play silence");

		if (img->naudio > 0 && !PrefsFindBool("nosound")) {
			const char *snd = PrefsFindString("sound");
			bool use_ahi = snd && strncmp(snd, "ahi", 3) == 0;
			cd->player = cdaudio_create(img, cd->files, &cd->lock, use_ahi);
		}
	}

	file_handle *fh = new file_handle;
	memset(fh, 0, sizeof(*fh));
	fh->af = af;
	fh->is_file = true;
	fh->read_only = read_only || lay.read_only;	// raw CD and DiskCopy images are never written back
	fh->lay = lay;
	fh->toc_track = toc_track;
	fh->toc_start = toc_start;
	fh->cd = cd;
	fh->start_byte = lay.start;
	fh->size = lay.length;
	if (cd && cd->player)
		fh->lock = &cd->lock;		// the audio player reads from the same open file as the Mac: take turns
	return fh;
}

// Seek to a file offset the handler can address; false = refused or failed
static inline bool file_seek(file_handle *fh, loff_t phys, size_t n)
{
	return afile_seek(fh->af, phys, n);
}

static bool query_device_size(file_handle *fh, loff_t &bytes, ULONG &bsize, bool &removable)
{
	loff_t best = 0;
	ULONG bs = 0;
	removable = false;

	struct DriveGeometry *dg = (struct DriveGeometry *)tmp_buf;
	memset(dg, 0, sizeof(*dg));
	fh->io->io_Command = TD_GETGEOMETRY;
	fh->io->io_Data = dg;
	fh->io->io_Length = sizeof(*dg);
	if (marked_DoIO((struct IORequest *)fh->io) == 0 && dg->dg_SectorSize && dg->dg_TotalSectors) {
		bs = dg->dg_SectorSize;
		best = (loff_t)dg->dg_TotalSectors * bs;
		removable = (dg->dg_Flags & DGF_REMOVABLE) != 0;
	}

	struct SCSICmd scsi;
	UBYTE cmd10[10] = {0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0};
	memset(&scsi, 0, sizeof(scsi));
	memset(tmp_buf, 0, 32);
	scsi.scsi_Data = (UWORD *)tmp_buf;
	scsi.scsi_Length = 8;
	scsi.scsi_Command = cmd10;
	scsi.scsi_CmdLength = 10;
	scsi.scsi_Flags = SCSIF_READ;
	fh->io->io_Data = &scsi;
	fh->io->io_Length = sizeof(scsi);
	fh->io->io_Command = HD_SCSICMD;
	int r = 0;
	uint64_t blocks = 0;
	uint32_t cbs = 0;
	if (marked_DoIO((struct IORequest *)fh->io) == 0 && scsi.scsi_Status == 0)
		r = imgfmt_parse_cap10(tmp_buf, &blocks, &cbs);

	if (r == 2 || (r == 0 && best >= 0xffffffffULL * 512)) {

		// Capped at 2^32 blocks (or geometry looks capped): READ CAPACITY(16)
		UBYTE cmd16[16] = {0x9e, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0};
		memset(&scsi, 0, sizeof(scsi));
		memset(tmp_buf, 0, 32);
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 32;
		scsi.scsi_Command = cmd16;
		scsi.scsi_CmdLength = 16;
		scsi.scsi_Flags = SCSIF_READ;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		r = 0;
		if (marked_DoIO((struct IORequest *)fh->io) == 0 && scsi.scsi_Status == 0)
			r = imgfmt_parse_cap16(tmp_buf, &blocks, &cbs);
	}
	if (r == 1 && (loff_t)blocks * cbs >= best) {
		best = (loff_t)blocks * cbs;
		bs = cbs;
	}

	bytes = best;
	bsize = bs;
	return best != 0 && bs != 0;
}

// Does this device understand TD_READ64 (TD64)? Reads block 0, which is harmless.
static bool probe_td64(file_handle *fh)
{
	fh->io->io_Command = TD_READ64;
	fh->io->io_Actual = 0;		// io_HighOffset
	fh->io->io_Offset = 0;
	fh->io->io_Length = fh->block_size;
	fh->io->io_Data = tmp_buf;
	return marked_DoIO((struct IORequest *)fh->io) == 0;
}


/*
 *  Open file/device, create new file handle (returns NULL on error)
 *
 *  Format for device names: /dev/<name>/<unit>/<open flags>/<start block>/<size (blocks)>/<block size>
 */

void *Sys_open(const char *name, bool read_only)
{
	bool is_file = (strstr(name, "/dev/") != name);

	D(bug("Sys_open(%s, %s)\n", name, read_only ? "read-only" : "read/write"));

	// File or device?
	if (is_file) {

		return open_image_file(name, read_only);

	} else {

		// Device, parse string
		char dev_name[256];
		ULONG dev_unit = 0, dev_flags = 0, dev_start = 0, dev_size = 0, dev_bsize = 512;
		int nfields = sscanf(name, "/dev/%[^/]/%ld/%ld/%ld/%ld/%ld", dev_name, &dev_unit, &dev_flags, &dev_start, &dev_size, &dev_bsize);
		if (nfields < 2)
			return NULL;
		bool bsize_given = (nfields >= 6 && dev_bsize != 0);
		if (!bsize_given)
			dev_bsize = 512;
		if (dev_bsize & (dev_bsize - 1)) {
			WarningAlert("The block size of the device disk must be a power of two");
			return NULL;
		}

		// Create IORequest
		struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(the_port, sizeof(struct IOExtTD));
		if (io == NULL)
			return NULL;

		// Open device
		if (OpenDevice((UBYTE *) dev_name, dev_unit, (struct IORequest *)io, dev_flags)) {
			D(bug(" couldn't open device\n"));
			DeleteIORequest(io);
			return NULL;
		}

		// Check for new style device
		bool is_nsd = false, does_64bit = false, does_write64 = false;
		struct NSDeviceQueryResult nsdqr;
		nsdqr.nsdqr_DevQueryFormat = 0;
		nsdqr.nsdqr_SizeAvailable = 0;
		io->io_Command = NSCMD_DEVICEQUERY;
		io->io_Length = sizeof(nsdqr);
		io->io_Data = (APTR)&nsdqr;
		LONG error = marked_DoIO((struct IORequest *)io);
		D(bug("DEVICEQUERY returned %ld (length %ld, actual %ld)\n", error, io->io_Length, io->io_Actual));
		if ((!error) && (io->io_Actual >= 16) && (io->io_Actual <= sizeof(nsdqr)) && (nsdqr.nsdqr_SizeAvailable == io->io_Actual)) {

			// Looks like an NSD
			is_nsd = true;
			D(bug(" new style device, type %ld\n", nsdqr.nsdqr_DeviceType));

			// We only work with trackdisk-like devices
			if (nsdqr.nsdqr_DeviceType != NSDEVTYPE_TRACKDISK) {
				CloseDevice((struct IORequest *)io);
				DeleteIORequest(io);
				return NULL;
			}

			// Check whether device is 64 bit capable
			UWORD *cmdcheck;
			for (cmdcheck = nsdqr.nsdqr_SupportedCommands; *cmdcheck; cmdcheck++) {
				if (*cmdcheck == NSCMD_TD_READ64) {
					D(bug(" supports 64 bit commands\n"));
					does_64bit = true;
				}
				if (*cmdcheck == NSCMD_TD_WRITE64)
					does_write64 = true;
			}
		}

		// Create file_handle
		file_handle *fh = new file_handle;
		memset(fh, 0, sizeof(*fh));
		fh->io = io;
		fh->is_file = false;
		fh->read_only = read_only;
		fh->block_size = dev_bsize;
		fh->is_nsd = is_nsd;
		fh->does_64bit = does_64bit && (read_only || does_write64);
		fh->does_td64 = false;
		fh->is_ejected = false;
		fh->is_2060scsi = (strcmp(dev_name, "2060scsi.device") == 0);

		// Size of the device as it reports itself: bounds everything we do
		loff_t total = 0;
		ULONG rbs = 0;
		bool removable = false;
		bool known = query_device_size(fh, total, rbs, removable);
		if (known && !bsize_given && (rbs & (rbs - 1)) == 0 && rbs <= (ULONG)TMP_BUF_SIZE) {
			dev_bsize = rbs;
			fh->block_size = rbs;
		}
		loff_t start_byte = (loff_t)dev_start * fh->block_size;
		loff_t size_bytes = (loff_t)dev_size * fh->block_size;
		bool whole = (nfields < 5 || dev_size == 0);
		const char *refuse = NULL;
		if (whole) {
			// No size in the preferences: the whole device (from the start block)
			if (!known)
				refuse = "The size of this device cannot be determined (no TD_GETGEOMETRY or READ CAPACITY). Give the number of blocks in the device name";
			else if (start_byte >= total)
				refuse = "The start block lies beyond the end of the device";
			else
				size_bytes = (total - start_byte) & ~(loff_t)(fh->block_size - 1);
		} else if (known && !removable) {
			int c = imgfmt_clamp_range(start_byte, (uint64 *)&size_bytes, total);
			if (c < 0)
				refuse = "The start block lies beyond the end of the device";
			else if (c > 0) {
				size_bytes &= ~(loff_t)(fh->block_size - 1);
				WarningAlert("The device is smaller than configured; only the part that exists is used");
			}
		}

		// Addresses above 4 GB need NSD or TD64 commands, otherwise 32 bit offsets would wrap
		if (!refuse && imgfmt_dev_access(start_byte, size_bytes, fh->does_64bit, 0) == IMG_ACC_NEED64) {
			fh->does_td64 = probe_td64(fh);
			if (imgfmt_dev_access(start_byte, size_bytes, fh->does_64bit, fh->does_td64) == IMG_ACC_NEED64)
				refuse = "This device reaches beyond 4 GB but its driver supports neither NSD (NSCMD_TD_READ64/WRITE64) nor TD64, so it cannot be addressed safely. It was not opened";
		}
		if (refuse || size_bytes == 0) {
			WarningAlert(refuse ? refuse : "The device has no usable blocks");
			CloseDevice((struct IORequest *)io);
			DeleteIORequest(io);
			delete fh;
			return NULL;
		}
		fh->start_byte = start_byte;
		fh->size = size_bytes;
		return fh;
	}
}


/*
 *  Close file/device, delete file handle
 */

void Sys_close(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	D(bug("Sys_close(%08lx)\n", arg));

	diskthread_drain();		// a quit may have interrupted a transfer
	dc_forget(&dcache, fh);

	// File or device?
	if (fh->is_file) {

		// File: the audio player first (it reads from the files), then the files
		if (fh->cd) {
			free_cd_context(fh->cd);
			fh->cd = NULL;
		}
		close_afile(fh->af);

	} else {

		// Device, close it and delete IORequest
		fh->io->io_Command = CMD_UPDATE;
		marked_DoIO((struct IORequest *)fh->io);

		fh->io->io_Command = TD_MOTOR;
		fh->io->io_Length = 0;
		marked_DoIO((struct IORequest *)fh->io);

		CloseDevice((struct IORequest *)fh->io);
		DeleteIORequest(fh->io);
	}
	delete fh;
}


/*
 *  Send one I/O request, using 64-bit addressing if the device supports it
 */

static loff_t send_io_request(file_handle *fh, bool writing, ULONG length, loff_t offset, APTR data)
{
	if (fh->does_64bit) {
		fh->io->io_Command = writing ? NSCMD_TD_WRITE64 : NSCMD_TD_READ64;
		fh->io->io_Actual = (ULONG)(offset >> 32);			// io_HighOffset
	} else if (fh->does_td64) {
		fh->io->io_Command = writing ? TD_WRITE64 : TD_READ64;
		fh->io->io_Actual = (ULONG)(offset >> 32);			// io_HighOffset
	} else {
		// 32 bit offsets: never let an address above 4 GB wrap around to the start of the drive
		if (offset + length - 1 > 0xffffffffULL)
			return 0;
		fh->io->io_Command = writing ? CMD_WRITE : CMD_READ;
		fh->io->io_Actual = 0;
	}
	fh->io->io_Length = length;
	fh->io->io_Offset = offset;
	fh->io->io_Data = data;

	if (fh->is_2060scsi && fh->block_size == 2048) {

		// 2060scsi.device has serious problems reading CD-ROMs via TD_READ
		static struct SCSICmd scsi;
		const int SENSE_LENGTH = 256;
		static UBYTE sense_buffer[SENSE_LENGTH];		// Buffer for autosense data
		static UBYTE cmd_buffer[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

		D(bug("send_io_request length=%lu  offset=%lu\n", length, (ULONG) offset));

		memset(sense_buffer, 0, sizeof(sense_buffer));

		scsi.scsi_Command = cmd_buffer;
		scsi.scsi_CmdLength = sizeof(cmd_buffer);
		scsi.scsi_SenseData = sense_buffer;
		scsi.scsi_SenseLength = SENSE_LENGTH;
		scsi.scsi_Flags = SCSIF_AUTOSENSE | (writing ? SCSIF_WRITE : SCSIF_READ);
		scsi.scsi_Data = (UWORD  *) data;
		scsi.scsi_Length = length;

		if (offset / fh->block_size > 0xffffffffULL)
			return 0;
		ULONG block_offset = (ULONG)(offset / fh->block_size);
		ULONG block_length = length / fh->block_size;

		cmd_buffer[2] = block_offset >> 24;
		cmd_buffer[3] = block_offset >> 16;
		cmd_buffer[4] = block_offset >> 8;
		cmd_buffer[5] = block_offset & 0xff;

		cmd_buffer[7] = block_length >> 8;
		cmd_buffer[8] = block_length & 0xff;

		fh->io->io_Command = HD_SCSICMD;
		fh->io->io_Actual = 0;
		fh->io->io_Offset = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);

		BYTE result = marked_DoIO((struct IORequest *)fh->io);

		if (result) {
			D(bug("send_io_request SCSI FAIL result=%lu\n", result));

			if (result == HFERR_BadStatus) {
				D(bug("send_io_request SCSI Status=%lu\n", scsi.scsi_Status));
				if (scsi.scsi_Status == 2) {
					D(bug("send_io_request Sense Key=%02lx\n", sense_buffer[2] & 0x0f));
					D(bug("send_io_request ASC=%02lx  ASCQ=%02lx\n", sense_buffer[12], sense_buffer[13]));
				}
			}
			return 0;
		}

		D(bug("send_io_request SCSI Actual=%lu\n", scsi.scsi_Actual));

		if (scsi.scsi_Actual != length)
			return 0;

		return scsi.scsi_Actual;

	} else {

//		if (marked_DoIO((struct IORequest *)fh->io) || fh->io->io_Actual != length)
		if (marked_DoIO((struct IORequest *)fh->io))
			{
			D(bug("send_io_request/%ld: Actual=%lu  length=%lu  Err=%ld\n", __LINE__, fh->io->io_Actual, length, fh->io->io_Error));
			return 0;
			}
		return fh->io->io_Actual;
	}
}


/*
 *  Read "length" bytes from file/device, starting at "offset", to "buffer",
 *  returns number of bytes read (or 0)
 */

static size_t read_now(void *arg, void *buffer, loff_t offset, size_t length)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		{
		D(bug("Sys_read/%ld return 0\n", __LINE__));
		return 0;
		}

	CurOpMark mark(CUROP('D', 'S', 'K', 'R'), (ULONG)offset, (ULONG)((unsigned long long)offset >> 32));

	D(bug("Sys_read/%ld length=%ld\n", __LINE__, length));

	// File or device?
	if (fh->is_file) {

		// Image file: map to the file layout, one run per sector for raw CD images
		if (offset >= fh->size)
			return 0;
		if (length > fh->size - offset)
			length = fh->size - offset;
		size_t done = 0;
		while (length) {
			loff_t phys;
			size_t n = (size_t)imgfmt_contig(&fh->lay, offset, &phys);
			if (n == 0)
				break;
			if (n > length)
				n = length;
			if (fh->lock)
				{
					CurOpMark sem(CUROP('S', 'E', 'M', 'A'), (ULONG)offset);
					ObtainSemaphore(fh->lock);
				}
			LONG actual = 0;
			if (file_seek(fh, phys, n))
				actual = afile_read(fh->af, buffer, n);
			if (fh->lock)
				ReleaseSemaphore(fh->lock);
			if (actual <= 0)
				break;
			done += actual;
			buffer = (uint8 *)buffer + actual;
			offset += actual;
			length -= actual;
			if ((size_t)actual != n)
				break;
		}
		D(bug("Sys_read/%ld return %ld\n", __LINE__, done));
		return done;

	} else {

		// Device: stay inside the area we were given
		if (offset + length > fh->size)
			return 0;

		// Pre-read (partial read of first block) necessary?
		loff_t pos = offset + fh->start_byte;
		size_t actual = 0;
		uint32 pre_offset = (uint32)(pos & (fh->block_size - 1));
		if (pre_offset) {

			// Yes, read one block
			if (send_io_request(fh, false, fh->block_size, pos - pre_offset, tmp_buf) == 0)
				{
				D(bug("Sys_read/%ld return %ld\n", __LINE__, 0));
				return 0;
				}

			// Copy data to destination buffer
			size_t pre_length = fh->block_size - pre_offset;
			if (pre_length > length)
				pre_length = length;
			memcpy(buffer, tmp_buf + pre_offset, pre_length);

			// Adjust data pointers
			buffer = (uint8 *)buffer + pre_length;
			pos += pre_length;
			length -= pre_length;
			actual += pre_length;
		}

		// Main read (complete reads of middle blocks) possible?
		if (length >= fh->block_size) {

			// Yes, read blocks
			size_t main_length = length & ~(fh->block_size - 1);
			if (send_io_request(fh, false, main_length, pos, buffer) == 0)
				{
				D(bug("Sys_read/%ld return %ld\n", __LINE__, 0));
				return 0;
				}

			// Adjust data pointers
			buffer = (uint8 *)buffer + main_length;
			pos += main_length;
			length -= main_length;
			actual += main_length;
		}

		// Post-read (partial read of last block) necessary?
		if (length) {

			// Yes, read one block
			if (send_io_request(fh, false, fh->block_size, pos, tmp_buf) == 0)
				{
				D(bug("Sys_read/%ld return %ld\n", __LINE__, 0));
				return 0;
				}

			// Copy data to destination buffer
			memcpy(buffer, tmp_buf, length);
			actual += length;
		}

		D(bug("Sys_read/%ld return %ld\n", __LINE__, actual));
		return actual;
	}
}


/*
 *  Write "length" bytes from "buffer" to file/device, starting at "offset",
 *  returns number of bytes written (or 0)
 */

static size_t write_now(void *arg, void *buffer, loff_t offset, size_t length)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		{
		D(bug("Sys_write/%ld return %ld\n", __LINE__, 0));
		return 0;
		}

	CurOpMark mark(CUROP('D', 'S', 'K', 'W'), (ULONG)offset, (ULONG)((unsigned long long)offset >> 32));

	D(bug("Sys_write/%ld length=%ld\n", __LINE__, length));

	// File or device?
	if (fh->is_file) {

		// Image file: only flat layouts are written, never beyond the end
		if (fh->read_only || fh->lay.read_only || offset + length > fh->size)
			return 0;
		size_t done = 0;
		while (length) {
			loff_t phys;
			size_t n = (size_t)imgfmt_contig(&fh->lay, offset, &phys);
			if (n == 0)
				break;
			if (n > length)
				n = length;
			if (fh->lock)
				{
					CurOpMark sem(CUROP('S', 'E', 'M', 'A'), (ULONG)offset);
					ObtainSemaphore(fh->lock);
				}
			LONG actual = 0;
			if (file_seek(fh, phys, n))
				actual = afile_write(fh->af, buffer, n);
			if (fh->lock)
				ReleaseSemaphore(fh->lock);
			if (actual <= 0)
				break;
			done += actual;
			buffer = (uint8 *)buffer + actual;
			offset += actual;
			length -= actual;
			if ((size_t)actual != n)
				break;
		}
		D(bug("Sys_write/%ld return %ld\n", __LINE__, done));
		return done;

	} else {

		// Device: never write outside the area we were given (or what the device reports)
		if (fh->read_only || offset + length > fh->size)
			return 0;

		// Pre-write (partial write of first block) necessary
		loff_t pos = offset + fh->start_byte;
		size_t actual = 0;
		uint32 pre_offset = (uint32)(pos & (fh->block_size - 1));
		if (pre_offset) {

			// Yes, read one block
			if (send_io_request(fh, false, fh->block_size, pos - pre_offset, tmp_buf) == 0)
				{
				D(bug("Sys_write/%ld return %ld\n", __LINE__, 0));
				return 0;
				}

			// Copy data from source buffer
			size_t pre_length = fh->block_size - pre_offset;
			if (pre_length > length)
				pre_length = length;
			memcpy(tmp_buf + pre_offset, buffer, pre_length);

			// Write block back
			if (send_io_request(fh, true, fh->block_size, pos - pre_offset, tmp_buf) == 0)
				{
				D(bug("Sys_write/%ld return %ld\n", __LINE__, 0));
				return 0;
				}

			// Adjust data pointers
			buffer = (uint8 *)buffer + pre_length;
			pos += pre_length;
			length -= pre_length;
			actual += pre_length;
		}

		// Main write (complete writes of middle blocks) possible?
		if (length >= fh->block_size) {

			// Yes, write blocks
			size_t main_length = length & ~(fh->block_size - 1);
			if (send_io_request(fh, true, main_length, pos, buffer) == 0)
				{
				D(bug("Sys_write/%ld return %ld\n", __LINE__, 0));
				return 0;
				}

			// Adjust data pointers
			buffer = (uint8 *)buffer + main_length;
			pos += main_length;
			length -= main_length;
			actual += main_length;
		}

		// Post-write (partial write of last block) necessary?
		if (length) {

			// Yes, read one block
			if (send_io_request(fh, false, fh->block_size, pos, tmp_buf) == 0)
				{
				D(bug("Sys_write/%ld return %ld\n", __LINE__, 0));
				return 0;
				}

			// Copy data from source buffer
			memcpy(tmp_buf, buffer, length);

			// Write block back
			if (send_io_request(fh, true, fh->block_size, pos, tmp_buf) == 0)
				{
				D(bug("Sys_write/%ld return %ld\n", __LINE__, 0));
				return 0;
				}
			actual += length;
		}

		D(bug("Sys_write/%ld return %ld\n", __LINE__, actual));
		return actual;
	}
}


/*
 *  The same transfers, run by the disk process (pref "diskthread"). A device's
 *  IORequest replies to a port of the emulation task, so for the transfer it
 *  gets one of the disk process.
 */

static size_t transfer_in_thread(bool writing, void *arg, void *buffer, unsigned long long offset, size_t length, struct MsgPort *devport)
{
	file_handle *fh = (file_handle *)arg;
	struct MsgPort *old = NULL;
	if (!fh->is_file) {
		old = fh->io->io_Message.mn_ReplyPort;
		fh->io->io_Message.mn_ReplyPort = devport;
	}
	size_t actual = writing ? write_now(arg, buffer, offset, length) : read_now(arg, buffer, offset, length);
	if (!fh->is_file)
		fh->io->io_Message.mn_ReplyPort = old;
	return actual;
}

static size_t thread_read(void *arg, void *buffer, unsigned long long offset, size_t length, struct MsgPort *devport)
{
	return transfer_in_thread(false, arg, buffer, offset, length, devport);
}

static size_t thread_write(void *arg, void *buffer, unsigned long long offset, size_t length, struct MsgPort *devport)
{
	return transfer_in_thread(true, arg, buffer, offset, length, devport);
}

// HEARTBEAT: "DTWT" = handed to the disk process; while that works, the usual
// DSKR/DSKW, SEMA and DOIO marks (set by it) replace it
static size_t sys_read(void *arg, void *buffer, loff_t offset, size_t length)
{
	if (!arg || !diskthread_active())
		return read_now(arg, buffer, offset, length);
	CurOpMark mark(CUROP('D', 'T', 'W', 'T'), (ULONG)offset, (ULONG)((unsigned long long)offset >> 32));
	return diskthread_run(thread_read, arg, buffer, offset, length);
}

static size_t sys_write(void *arg, void *buffer, loff_t offset, size_t length)
{
	if (!arg || !diskthread_active())
		return write_now(arg, buffer, offset, length);
	CurOpMark mark(CUROP('D', 'T', 'W', 'T'), (ULONG)offset, (ULONG)((unsigned long long)offset >> 32));
	return diskthread_run(thread_write, arg, buffer, offset, length);
}

/*
 *  Read cache for disk image files (pref diskcache, KB; diskcache.h)
 */


static void dc_setup(void)
{
	if (dc_decided)
		return;
	dc_decided = true;
	int32 kb = PrefsFindInt32("diskcache");
	if (kb < 0)
		kb = 0;
	if (kb > 16384)
		kb = 16384;
	const int n = (int)((ULONG)kb * 1024 / DC_CHUNK);
	if (!n)
		return;
	dc_mem_size = n * (sizeof(dc_slot) + DC_CHUNK);
	dc_mem = (UBYTE *)AllocVec(dc_mem_size, MEMF_PUBLIC | MEMF_CLEAR);
	if (!dc_mem) {
		hlog("INIT disk cache: %ld KB not available, reads go straight to the files", (long)kb);
		return;
	}
	dcache.slot = (dc_slot *)dc_mem;
	for (int i = 0; i < n; i++)
		dcache.slot[i].data = dc_mem + n * sizeof(dc_slot) + (ULONG)i * DC_CHUNK;
	dcache.n = n;
	hlog("INIT disk cache: %ld KB, %ld chunks of %ld bytes", (long)kb, (long)n, (long)DC_CHUNK);
}

static unsigned long dc_fill(void *owner, void *buf, dc_off off, unsigned long len)
{
	return sys_read(owner, buf, (loff_t)off, len);
}

// Statistics for the boot summary (profile_amiga.cpp)
void DiskCacheStats(ULONG *hits, ULONG *misses, ULONG *bypass)
{
	*hits = dcache.hits;
	*misses = dcache.misses;
	*bypass = dcache.bypass;
}

/*
 *  Disk trace (debugging pref disktrace): every transfer of the boot, written
 *  to RAM:Amitosh-DiskTrace.txt when the boot has settled (DiskTraceDump)
 */

#define DT_MAX 16384
struct dt_entry { void *fh; uint32 offset, length, eclocks; uint8 write; };
static dt_entry *dt_buf = NULL;
static uint32 dt_n = 0;
static int dt_state = 0;		// 0 = not decided, 1 = on, -1 = off

static void dt_record(void *arg, int write, loff_t offset, size_t length, ULONG start)
{
	if (dt_state == 0) {
		dt_state = -1;
		if (PrefsFindBool("disktrace")) {
			dt_buf = (dt_entry *)AllocVec(DT_MAX * sizeof(dt_entry), MEMF_PUBLIC);
			if (dt_buf)
				dt_state = 1;
		}
	}
	if (dt_state < 0 || dt_n >= DT_MAX)
		return;
	dt_entry *e = &dt_buf[dt_n++];
	e->fh = arg;
	e->offset = (uint32)offset;
	e->length = (uint32)length;
	e->eclocks = start ? prof_now() - start : 0;
	e->write = write;
}

void DiskTraceDump(void)
{
	if (dt_state <= 0)
		return;
	BPTR f = Open((STRPTR)"RAM:Amitosh-DiskTrace.txt", MODE_NEWFILE);
	if (!f)
		return;
	char line[80];
	for (uint32 i = 0; i < dt_n; i++) {
		const dt_entry *e = &dt_buf[i];
		sprintf(line, "%lx %s %lu %lu %lu\n", (unsigned long)e->fh, e->write ? "W" : "R", (unsigned long)e->offset,
			(unsigned long)e->length, (unsigned long)e->eclocks);
		Write(f, line, strlen(line));
	}
	Close(f);
	hlog("BOOT disk trace: %lu transfers written to RAM:Amitosh-DiskTrace.txt", (unsigned long)dt_n);
}

size_t Sys_read(void *arg, void *buffer, loff_t offset, size_t length)
{
	const ULONG start = prof_now();
	file_handle *fh = (file_handle *)arg;
	size_t actual;
	if (fh && fh->is_file && FindTask(NULL) == MainTask) {	// other tasks only read: they bypass it
		dc_setup();
		actual = dc_read(&dcache, arg, dc_fill, buffer, offset, length, fh->size);
	} else
		actual = sys_read(arg, buffer, offset, length);
	prof_disk(0, actual, start);
	dt_record(arg, 0, offset, length, start);
	return actual;
}

size_t Sys_write(void *arg, void *buffer, loff_t offset, size_t length)
{
	const ULONG start = prof_now();
	const size_t actual = sys_write(arg, buffer, offset, length);
	dc_written(&dcache, arg, offset, length);	// also after a failed write: the file may have changed
	prof_disk(1, actual, start);
	dt_record(arg, 1, offset, length, start);
	return actual;
}


/*
 *  Return size of file/device (minus header)
 */

loff_t SysGetFileSize(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return true;

	return fh->size;
}


/*
 *  Eject volume (if applicable)
 */

void SysEject(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	diskthread_drain();
	dc_forget(&dcache, fh);

	if (!fh->is_file) {

		// Flush buffer, turn off the drive motor and eject volume
		fh->io->io_Command = CMD_UPDATE;
		marked_DoIO((struct IORequest *)fh->io);

		fh->io->io_Command = TD_MOTOR;
		fh->io->io_Length = 0;
		marked_DoIO((struct IORequest *)fh->io);

		fh->io->io_Command = TD_EJECT;
		fh->io->io_Length = 1;
		marked_DoIO((struct IORequest *)fh->io);

		fh->is_ejected = true;
	}
}


/*
 *  Format volume (if applicable)
 */

bool SysFormat(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	//!!
	return true;
}


/*
 *  Check if file/device is read-only (this includes the read-only flag on Sys_open())
 */

bool SysIsReadOnly(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return true;

	if (fh->is_file) {

		// File, return flag given to Sys_open
		return fh->read_only;

	} else {

		// Device, check write protection
		fh->io->io_Command = TD_PROTSTATUS;
		marked_DoIO((struct IORequest *)fh->io);
		if (fh->io->io_Actual)
			return true;
		else
			return fh->read_only;
	}
}


/*
 *  Check if the given file handle refers to a fixed or a removable disk
 */

bool SysIsFixedDisk(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return true;

	return true;
}


/*
 *  Check if a disk is inserted in the drive (always true for files)
 */

bool SysIsDiskInserted(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	if (fh->is_file)
		return true;
	else {

		// Check medium status
		fh->io->io_Command = TD_CHANGESTATE;
		fh->io->io_Actual = 0;
		marked_DoIO((struct IORequest *)fh->io);
		bool inserted = (fh->io->io_Actual == 0);

		if (!inserted) {
			// Disk was ejected and has now been taken out
			fh->is_ejected = false;
		}

		if (fh->is_ejected) {
			// Disk was ejected but has not yet been taken out, report it as
			// no longer in the drive
			return false;
		} else
			return inserted;
	}
}


/*
 *  Prevent medium removal (if applicable)
 */

void SysPreventRemoval(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	if (!fh->is_file) {

		// Send PREVENT ALLOW MEDIUM REMOVAL SCSI command
		struct SCSICmd scsi;
		static const UBYTE the_cmd[6] = {0x1e, 0, 0, 0, 1, 0};
		scsi.scsi_Length = 0;
		scsi.scsi_Command = (UBYTE *)the_cmd;
		scsi.scsi_CmdLength = 6;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		marked_DoIO((struct IORequest *)fh->io);
	}
}


/*
 *  Allow medium removal (if applicable)
 */

void SysAllowRemoval(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	if (!fh->is_file) {

		// Send PREVENT ALLOW MEDIUM REMOVAL SCSI command
		struct SCSICmd scsi;
		static const UBYTE the_cmd[6] = {0x1e, 0, 0, 0, 0, 0};
		scsi.scsi_Length = 0;
		scsi.scsi_Command = (UBYTE *)the_cmd;
		scsi.scsi_CmdLength = 6;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		marked_DoIO((struct IORequest *)fh->io);
	}
}


/*
 *  Read CD-ROM TOC (binary MSF format, 804 bytes max.)
 */

bool SysCDReadTOC(void *arg, uint8 *toc)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	if (fh->is_file) {

		// CD image: all tracks of the cue sheet, or one data track and the lead-out
		if (!fh->lay.is_cd)
			return false;
		if (fh->cd && fh->cd->img && fh->cd->img->ntracks > 0)
			cdimg_make_toc(fh->cd->img, toc);
		else
			imgfmt_make_toc(toc, fh->toc_track, fh->toc_start, (uint32)(fh->lay.length / 2048));
		return true;
	} else {

		// Send READ TOC MSF SCSI command
		struct SCSICmd scsi;
		static const UBYTE read_toc_cmd[10] = {0x43, 0x02, 0, 0, 0, 0, 0, 0x03, 0x24, 0};
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 804;
		scsi.scsi_Command = (UBYTE *)read_toc_cmd;
		scsi.scsi_CmdLength = 10;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		if (marked_DoIO((struct IORequest *)fh->io) || scsi.scsi_Status)
			return false;
		memcpy(toc, tmp_buf, 804);
		return true;
	}
}


/*
 *  Read CD-ROM position data (Sub-Q Channel, 16 bytes, see SCSI standard)
 */

bool SysCDGetPosition(void *arg, uint8 *pos)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	if (fh->is_file) {

		// CD image with audio tracks: the player knows where it is
		if (!fh->cd || !fh->cd->player)
			return false;
		cdaudio_subq(fh->cd->player, pos);
		return true;
	} else {

		// Send READ SUB-CHANNEL SCSI command
		struct SCSICmd scsi;
		static const UBYTE read_subq_cmd[10] = {0x42, 0x02, 0x40, 0x01, 0, 0, 0, 0, 0x10, 0};
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 16;
		scsi.scsi_Command = (UBYTE *)read_subq_cmd;
		scsi.scsi_CmdLength = 10;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		if (marked_DoIO((struct IORequest *)fh->io) || scsi.scsi_Status)
			return false;
		memcpy(pos, tmp_buf, 16);
		return true;
	}
}


/*
 *  Play CD audio
 */

bool SysCDPlay(void *arg, uint8 start_m, uint8 start_s, uint8 start_f, uint8 end_m, uint8 end_s, uint8 end_f)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	if (fh->is_file) {

		// CD image with audio tracks (a play within the data track is refused, like a drive does)
		if (!fh->cd || !fh->cd->player)
			return false;
		return cdaudio_play(fh->cd->player, cdimg_msf_to_lba(start_m, start_s, start_f),
				    cdimg_msf_to_lba(end_m, end_s, end_f));
	} else {

		// Send PLAY AUDIO MSF SCSI command
		struct SCSICmd scsi;
		UBYTE play_cmd[10] = {0x47, 0, 0, start_m, start_s, start_f, end_m, end_s, end_f, 0};
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 0;
		scsi.scsi_Command = play_cmd;
		scsi.scsi_CmdLength = 10;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		if (marked_DoIO((struct IORequest *)fh->io) || scsi.scsi_Status)
			return false;
		return true;
	}
}


/*
 *  Pause CD audio
 */

bool SysCDPause(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	if (fh->is_file)
		return fh->cd && fh->cd->player && cdaudio_pause(fh->cd->player);
	else {

		// Send PAUSE RESUME SCSI command
		struct SCSICmd scsi;
		static const UBYTE pause_cmd[10] = {0x4b, 0, 0, 0, 0, 0, 0, 0, 0, 0};
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 0;
		scsi.scsi_Command = (UBYTE *)pause_cmd;
		scsi.scsi_CmdLength = 10;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		if (marked_DoIO((struct IORequest *)fh->io) || scsi.scsi_Status)
			return false;
		return true;
	}
}


/*
 *  Resume paused CD audio
 */

bool SysCDResume(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	if (fh->is_file)
		return fh->cd && fh->cd->player && cdaudio_resume(fh->cd->player);
	else {

		// Send PAUSE RESUME SCSI command
		struct SCSICmd scsi;
		static const UBYTE resume_cmd[10] = {0x4b, 0, 0, 0, 0, 0, 0, 0, 1, 0};
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 0;
		scsi.scsi_Command = (UBYTE *)resume_cmd;
		scsi.scsi_CmdLength = 10;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		if (marked_DoIO((struct IORequest *)fh->io) || scsi.scsi_Status)
			return false;
		return true;
	}
}


/*
 *  Stop CD audio
 */

bool SysCDStop(void *arg, uint8 lead_out_m, uint8 lead_out_s, uint8 lead_out_f)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	if (fh->is_file) {
		if (!fh->cd || !fh->cd->player)
			return false;
		cdaudio_stop(fh->cd->player);
		return true;
	} else {

		uint8 end_m = lead_out_m;
		uint8 end_s = lead_out_s;
		uint8 end_f = lead_out_f + 1;
		if (end_f >= 75) {
			end_f = 0;
			end_s++;
			if (end_s >= 60) {
				end_s = 0;
				end_m++;
			}
		}

		// Send PLAY AUDIO MSF SCSI command (play first frame of lead-out area)
		struct SCSICmd scsi;
		UBYTE play_cmd[10] = {0x47, 0, 0, lead_out_m, lead_out_s, lead_out_f, end_m, end_s, end_f, 0};
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 0;
		scsi.scsi_Command = play_cmd;
		scsi.scsi_CmdLength = 10;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		if (marked_DoIO((struct IORequest *)fh->io) || scsi.scsi_Status)
			return false;
		return true;
	}
}


/*
 *  Change the address where the running (or next) audio play stops. A drive takes its stop
 *  address with the next PLAY AUDIO command, so nothing is sent to it; an image player can
 *  honour it at once.
 */

void SysCDSetStop(void *arg, uint8 m, uint8 s, uint8 f)
{
	file_handle *fh = (file_handle *)arg;
	if (fh && fh->is_file && fh->cd && fh->cd->player)
		cdaudio_set_end(fh->cd->player, cdimg_msf_to_lba(m, s, f));
}


/*
 *  Perform CD audio fast-forward/fast-reverse operation starting from specified address
 */

bool SysCDScan(void *arg, uint8 start_m, uint8 start_s, uint8 start_f, bool reverse)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	//!!
	return false;
}


/*
 *  Set CD audio volume (0..255 each channel)
 */

void SysCDSetVolume(void *arg, uint8 left, uint8 right)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	if (fh->is_file) {
		if (fh->cd && fh->cd->player)
			cdaudio_set_volume(fh->cd->player, left, right);
	} else {

		// Send MODE SENSE (CD-ROM Audio Control Parameters Page) SCSI command
		struct SCSICmd scsi;
		static const UBYTE mode_sense_cmd[6] = {0x1a, 0x08, 0x0e, 0, 20, 0};
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 20;
		scsi.scsi_Command = (UBYTE *)mode_sense_cmd;
		scsi.scsi_CmdLength = 6;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		if (marked_DoIO((struct IORequest *)fh->io) || scsi.scsi_Status)
			return;

		tmp_buf[6] = 0x04;		// Immed
		tmp_buf[9] = 0;			// LBA/sec format
		tmp_buf[10] = 0;		// LBA/sec
		tmp_buf[11] = 0;
		tmp_buf[13] = left;		// Port 0 volume
		tmp_buf[15] = right;	// Port 1 volume

		// Send MODE SELECT (CD-ROM Audio Control Parameters Page) SCSI command
		static const UBYTE mode_select_cmd[6] = {0x15, 0x10, 0, 0, 20, 0};
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 20;
		scsi.scsi_Command = (UBYTE *)mode_select_cmd;
		scsi.scsi_CmdLength = 6;
		scsi.scsi_Flags = SCSIF_WRITE;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		marked_DoIO((struct IORequest *)fh->io);
	}
}


/*
 *  Get CD audio volume (0..255 each channel)
 */

void SysCDGetVolume(void *arg, uint8 &left, uint8 &right)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	if (fh->is_file) {
		if (fh->cd && fh->cd->player)
			cdaudio_get_volume(fh->cd->player, &left, &right);
	} else {

		// Send MODE SENSE (CD-ROM Audio Control Parameters Page) SCSI command
		struct SCSICmd scsi;
		static const UBYTE mode_sense_cmd[6] = {0x1a, 0x08, 0x0e, 0, 20, 0};
		scsi.scsi_Data = (UWORD *)tmp_buf;
		scsi.scsi_Length = 20;
		scsi.scsi_Command = (UBYTE *)mode_sense_cmd;
		scsi.scsi_CmdLength = 6;
		scsi.scsi_Flags = SCSIF_READ;
		scsi.scsi_Status = 0;
		fh->io->io_Data = &scsi;
		fh->io->io_Length = sizeof(scsi);
		fh->io->io_Command = HD_SCSICMD;
		if (marked_DoIO((struct IORequest *)fh->io) || scsi.scsi_Status)
			return;
		left = tmp_buf[13];		// Port 0 volume
		right = tmp_buf[15];	// Port 1 volume
	}
}
