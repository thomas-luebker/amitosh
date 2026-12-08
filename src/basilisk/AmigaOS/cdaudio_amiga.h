/*
 *  cdaudio_amiga.h - play the audio tracks of a CD image (cue/bin) through Paula or AHI
 *
 *  A separate Process reads 2352 byte audio sectors from the image files, converts them and
 *  feeds the second stream of the audio hardware: with Paula the other stereo pair of
 *  audio.device (the Mac's own sound keeps its pair), with AHI a second ahi.device unit-0
 *  client that AHI mixes with the Mac's sound. The Mac side calls only the functions below,
 *  none of them blocks.
 *
 *  Quality trade-off with Paula: it plays 8 bit at no more than ~28 kHz per channel, so the
 *  44.1 kHz source is averaged down to 22.05 kHz (two frames -> one) and cut to 8 bits.
 *  With AHI the full 44.1 kHz 16 bit stereo goes out and AHI does the rest.
 *
 *  Playback precision: the position is known per block of 8 sectors (about 106 ms); pause
 *  and resume restart at the start of the block that was playing.
 */

#ifndef CDAUDIO_AMIGA_H
#define CDAUDIO_AMIGA_H

#include <exec/types.h>
#include <exec/semaphores.h>
#include <stdint.h>
#include "cdimage.h"
#include "file64_amiga.h"

struct cdaudio;

// img and files must outlive the player. files[i] is the open file of img->files[i] (NULL =
// not available, plays silence). `file_lock` serialises seek+read on files that are also used
// by the emulation (may be NULL if none is shared). Returns NULL when there is nothing to play
// (no audio tracks) or no memory. The player process is started on the first play.
cdaudio *cdaudio_create(const cdimg *img, afile *const *files, struct SignalSemaphore *file_lock,
			bool use_ahi);

// Stops everything, waits for the process to end, frees the player (not img or files)
void cdaudio_destroy(cdaudio *c);

// Start playing disc sectors [start, end) (LBA, exclusive end). False: the start is not
// inside an audio track, or the player cannot start.
bool cdaudio_play(cdaudio *c, uint32_t start, uint32_t end);
// Change the end of the running (or next) play
void cdaudio_set_end(cdaudio *c, uint32_t end);
bool cdaudio_pause(cdaudio *c);		// false when not playing
bool cdaudio_resume(cdaudio *c);	// false when not paused
void cdaudio_stop(cdaudio *c);
void cdaudio_set_volume(cdaudio *c, uint8_t left, uint8_t right);
void cdaudio_get_volume(const cdaudio *c, uint8_t *left, uint8_t *right);

// 16 byte Sub-Q block for the current position, including the audio status byte
void cdaudio_subq(cdaudio *c, uint8_t *out);

#endif
