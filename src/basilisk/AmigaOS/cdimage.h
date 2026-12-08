/*
 *  cdimage.h - CD images with audio tracks (.cue/.bin), pure logic (no OS calls)
 *
 *  Cue parsing for every track (data and audio, several FILE entries, INDEX 00/01,
 *  PREGAP), the disc layout in sectors, the table of contents, the Sub-Q block, the
 *  mapping disc sector -> file bytes, and the sample conversions the audio player needs.
 *  Written as a C subset so tests/cdimage_test.c can compile it on the Mac host (cc)
 *  and as C++ for the Amiga build. The OS side is cdaudio_amiga.cpp.
 *
 *  Sector numbers: "LBA" is the logical block address of the disc, 0 = the first
 *  sector after the 2 second lead-in. MSF addresses on the wire are LBA + 150.
 */

#ifndef CDIMAGE_H
#define CDIMAGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CDIMG_MAX_TRACKS	99
#define CDIMG_MAX_FILES		99
#define CDIMG_NAME		256
#define CDIMG_SECTOR_BYTES	2352	/* one audio sector */
#define CDIMG_SECTOR_FRAMES	588	/* stereo frames in an audio sector (44100 / 75) */
#define CDIMG_TOC_BYTES		804

enum {				/* cdimg_file.kind */
	CDF_BINARY = 0,		/* raw 2352 byte sectors, audio little endian (FILE x BINARY) */
	CDF_WAVE,		/* RIFF WAVE, 16 bit stereo 44.1 kHz PCM: base = start of the data chunk */
	CDF_MOTOROLA,		/* raw, audio samples big endian */
	CDF_UNSUPPORTED		/* MP3, AIFF, FLAC ...: the tracks stay in the TOC but play silence */
};

typedef struct {
	char name[CDIMG_NAME];	/* as written in the cue; the caller may replace it by a full path */
	int kind;
	uint64_t base;		/* byte offset of sector 0 in the file (WAVE: data chunk) */
	uint64_t bytes;		/* usable bytes after base, set by the caller */
} cdimg_file;

typedef struct {
	int number;
	int is_audio;
	int file;		/* index into files */
	uint32_t sector_size;	/* bytes per sector in the file */
	int32_t idx00, idx01;	/* sectors inside the file, -1 = absent */
	uint32_t pregap;	/* PREGAP command: silent sectors that are not in the file */
	uint32_t postgap;
	/* set by cdimg_layout() */
	uint32_t lba;		/* disc sector of INDEX 01 (what the TOC shows) */
	uint32_t start, end;	/* disc sectors the track occupies, pregap included */
} cdimg_track;

typedef struct {
	uint32_t disc_start, sectors;
	int file;		/* -1 = silence */
	uint32_t file_sector;	/* first sector inside the file */
	uint32_t sector_size;
	int track;		/* index into tracks[] */
	int is_audio;
} cdimg_extent;

typedef struct {
	int nfiles, ntracks, nextents, naudio;
	uint32_t leadout;	/* first sector after the last track */
	cdimg_file files[CDIMG_MAX_FILES];
	cdimg_track tracks[CDIMG_MAX_TRACKS];
	cdimg_extent extents[CDIMG_MAX_TRACKS * 2 + 2];
} cdimg;

/* Parse a whole cue sheet. Returns the number of tracks (0 = nothing usable).
   The caller then fills files[].bytes (and base for WAVE) and calls cdimg_layout(). */
int cdimg_parse(const char *text, uint32_t len, cdimg *img);

/* Work out where every track sits on the disc. Returns the number of tracks. */
int cdimg_layout(cdimg *img);

/* READ TOC (MSF format) reply, 804 bytes: all tracks and the lead-out */
void cdimg_make_toc(const cdimg *img, uint8_t *toc);

/* Disc sector <-> MSF (LBA + 150). MSF below 00:02:00 gives 0. */
uint32_t cdimg_msf_to_lba(uint32_t m, uint32_t s, uint32_t f);
void cdimg_lba_to_msf(uint32_t lba, uint8_t *m, uint8_t *s, uint8_t *f);

/* Track (index into tracks[]) the sector belongs to, -1 = outside */
int cdimg_track_at(const cdimg *img, uint32_t lba);

/* 16 byte Sub-Q block (SCSI READ SUB-CHANNEL, current position format).
   status: 0x11 playing, 0x12 paused, 0x13 completed, 0x14 error, 0x15 none */
void cdimg_subq(const cdimg *img, uint32_t lba, int status, uint8_t *out);

/* Where do the next sectors come from? */
enum { CDRUN_END = 0, CDRUN_SILENCE, CDRUN_AUDIO, CDRUN_DATA };
typedef struct {
	int kind;
	uint32_t sectors;	/* contiguous sectors (at most max_sectors) */
	int file;
	uint64_t offset;	/* byte offset in the file of the first sector */
	uint32_t sector_size;
	int big_endian;		/* audio samples are big endian */
} cdimg_run;
void cdimg_plan(const cdimg *img, uint32_t lba, uint32_t max_sectors, cdimg_run *run);

/* RIFF WAVE header: 16 bit stereo 44.1 kHz PCM only. 1 = ok, gives the data chunk. */
int cdimg_wav_data(const uint8_t *hdr, uint32_t len, uint64_t file_size, uint64_t *off, uint64_t *size);

/* ---- sample conversion ---- */

/* CD audio (2352 bytes = 588 stereo frames) to host int16 interleaved L/R */
void cdimg_sector_to_s16(const uint8_t *src, int16_t *dst, uint32_t frames, int big_endian);

/* Scale interleaved stereo by 0..255 per channel (255 = unity) */
void cdimg_scale_s16(int16_t *buf, uint32_t frames, uint32_t left, uint32_t right);

/* Half rate for Paula: 44.1 kHz stereo s16 -> two 22.05 kHz signed 8 bit channels.
   Two source frames are averaged (box filter) and cut to 8 bits. out_frames
   output frames use 2 * out_frames source frames. */
void cdimg_to_paula(const int16_t *src, int8_t *left, int8_t *right, uint32_t out_frames);

/* audio.device period for a sample rate, clamped to what Paula can do (124..65535) */
uint32_t cdimg_paula_period(uint32_t clock, uint32_t rate);

#ifdef __cplusplus
}
#endif

#endif
