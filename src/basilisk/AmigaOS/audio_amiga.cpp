/*
 *  audio_amiga.cpp - Audio support, AmigaOS implementation (AHI, Paula fallback)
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

/*
 *  Design
 *  ------
 *  Three contexts are involved:
 *
 *   - the emulation task (MainTask, running on the swapped Mac stack): the
 *     Sound Manager component calls (open/close, rate, volume) and
 *     AudioInterrupt().  Only this context touches Mac memory and calls
 *     Execute68k().  All AHI/audio.device control calls (AllocAudio,
 *     ControlAudio, SetVol, SetFreq, ...) are made from here as well.
 *
 *   - the AHI sound hook (AHI task/interrupt) or the audio.device reply
 *     software interrupt (Paula).  These never touch Mac memory and never
 *     call AmigaDOS.  They only take a finished block from the ring buffer
 *     below, hand it to the hardware and ask the emulation task for the next
 *     block with SetInterruptFlag(INTFLAG_AUDIO) + TriggerInterrupt().
 *
 *   - the ring buffer between the two: NUM_SLOTS blocks of signed 16 bit
 *     stereo frames in host memory.  AudioInterrupt() is the only producer
 *     (it converts whatever the Mac delivered: 8/16 bit, mono/stereo, volume,
 *     mute), the hook/softint the only consumer.  Single producer, single
 *     consumer, so two free-running counters are enough.
 *
 *  Latency: playing block + queued block + READY_TARGET blocks in the ring,
 *  so the block size is soundlatency / 4 (default 100 ms -> about 25 ms).
 */

#include "sysdeps.h"
#include "curop.h"
#ifdef AMITOSH_VIDLOG
extern "C" void vlog(const char *, ...);
#define ALOG(...) vlog(__VA_ARGS__)
#else
#define ALOG(...) do {} while (0)
#endif

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/ports.h>
#include <devices/ahi.h>
#include <devices/audio.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/ahi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <proto/dos.h>
#include <inline/exec.h>
#include <inline/ahi.h>
#include <clib/alib_protos.h>

#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "user_strings.h"
#include "audio.h"
#include "audio_defs.h"
#include "../../amiga/gui/notes.h"

// ahipick.c: NULL = the AHI mode can be used, else why not (needs no AHI_AllocAudio)
extern "C" const char *ahi_mode_problem(unsigned long id);

#define DEBUG 0
#include "debug.h"

// One visible line when a sound choice cannot be honoured (the Shell, if any)
#define SLOG(...) do { printf("Amitosh sound: " __VA_ARGS__); } while (0)

#define D1(x) ;


// Tunables
#define NUM_SLOTS		4		// Blocks in the ring buffer
#define READY_TARGET	2		// Blocks AudioInterrupt() keeps ready in the ring
#define DEFAULT_LATENCY	100		// Default "soundlatency" in ms
#define MIN_LATENCY		40
#define MAX_LATENCY		1000
#define PAULA_MAX_RATE	28000	// Highest sample rate Paula can play per channel

// AHI mixing frequency (the AHI driver picks the closest it supports).
// Slower CPUs mix at a lower rate.
#if defined(__mc68040) || defined(__mc68060)
#define AHI_MIX_FREQ	44100
#else
#define AHI_MIX_FREQ	22050
#endif


// Output back-end
enum {
	BACKEND_NONE = 0,
	BACKEND_AHI,
	BACKEND_PAULA
};
static int backend = BACKEND_NONE;
static bool streaming = false;					// Between audio_enter_stream() and audio_exit_stream()

// Ring buffer (signed 16 bit stereo, audio_frames_per_block frames per slot)
static int16 *ring[NUM_SLOTS];
static long ring_bytes;							// Size of one slot in bytes
static volatile ULONG ring_wr = 0;				// Blocks produced (free running)
static volatile ULONG ring_rd = 0;				// Blocks consumed (free running)
static volatile ULONG underruns = 0;			// Statistics
static volatile ULONG paula_errors = 0, paula_last_err = 0, paula_replies = 0;

// Volume and mute
static bool main_mute = false;
static bool speaker_mute = false;
static ULONG main_volume = 0x100;				// 8.8 fixed point, mean of left and right
static ULONG speaker_volume = 0x100;
static ULONG supports_volume_changes = false;	// AHI mode has hardware volume control

// AHI back-end
struct Library *AHIBase = NULL;					// ahi.device base; NULL unless AHI is open (all AHI calls are guarded by it)
static struct MsgPort *ahi_port = NULL;			// Port of the request that keeps ahi.device open
static struct AHIRequest *ahi_io = NULL;
static ULONG ahi_id = AHI_DEFAULT_ID;			// AHI audio ID
static struct AHIAudioCtrl *ahi_ctrl = NULL;
static bool sample_loaded[2];
static struct AHISampleInfo sample[2];			// Two sample infos for double-buffering
static struct Hook sf_hook;
static int play_buf = 0;						// Number of currently played buffer

// Paula back-end (audio.device, Chip RAM, double buffered, per-channel requests)
static struct MsgPort *paula_ctl_port = NULL;	// Reply port of the control request
static struct IOAudio *paula_ctl = NULL;		// Control request (owns the channel allocation)
static bool paula_dev_open = false;
static struct MsgPort paula_port;				// Reply port with software interrupt
static struct Interrupt paula_int;
static struct IOAudio *paula_io[2][2];			// [channel 0 = left, 1 = right][buffer]
static BYTE *paula_buf[2][2];					// Chip RAM buffers
static long paula_buf_size;						// Size of each buffer in bytes
static volatile bool paula_active = false;		// Softint may resubmit requests
static volatile int paula_outstanding = 0;		// Requests currently owned by audio.device
static bool paula_done[2][2];					// [buffer][channel] completed, waiting for its partner
static volatile bool paula_inflight[2][2];		// [channel][buffer] owned by audio.device (sent, not yet replied)
static bool audio_quitting = false;				// AudioExit runs: log to the disk log (DOS is safe there)
static UWORD paula_period = 200;
static int paula_decimate = 1;					// Mac frames per Paula frame
static int paula_volume = 256;

// Software volume (0..256), used when the back-end has no hardware volume
static volatile int soft_volume = 256;


extern volatile ULONG audio_dbg_state;

extern "C" void hlog(const char *, ...);
extern "C" void mlog(const char *, ...);		// the same log, from the Mac's context (queued)

// What the tester log says about a running stream ("AUDIO" lines): without
// them "no sound" cannot be told apart: no stream, silence from the Mac,
// volume 0, mute, or a back-end that does not take the blocks
static ULONG au_blocks, au_data_blocks, au_peak, au_muted, au_log_ticks, au_streams;
static void audio_log_state(const char *what);
static volatile ULONG au_hook_calls, au_int_calls, au_int_skipped, au_total_blocks, au_total_peak;

// Prototypes
static __saveds __attribute__((regparm(3))) ULONG audio_callback(struct Hook *hook /*a0*/, struct AHISoundMessage *msg /*a1*/, struct AHIAudioCtrl *ahi_ctrl /*a2*/);
static void paula_softint(void);
static void paula_stop(void);
static bool paula_init(void);
static void paula_cleanup(void);
static void paula_start(void);


/*
 *  Helpers
 */

static inline ULONG ring_ready(void)
{
	return ring_wr - ring_rd;
}

// Ask the emulation task for more data
static inline void request_block(void)
{
	if (AudioStatus.num_sources && ring_ready() < READY_TARGET) {
		SetInterruptFlag(INTFLAG_AUDIO);
		TriggerInterrupt();
	}
}

static inline int sample_rate_hz(void)
{
	return (AudioStatus.sample_rate + 0x8000) >> 16;
}

// Hardware volume and software volume of the current settings
static void update_volume(void)
{
	// 0x10000 is unity (the AHI Fixed value), main * speaker = 8.8 * 8.8
	ULONG vol = main_volume * speaker_volume;
	if (vol > 0x10000)
		vol = 0x10000;

	if (backend == BACKEND_AHI && supports_volume_changes) {
		soft_volume = 256;
		if (ahi_ctrl)
			AHI_SetVol(0, vol, 0x8000, ahi_ctrl, AHISF_IMM);
	} else
		soft_volume = vol >> 8;
}

// Apply the sample rate in AudioStatus to the back-end
static void apply_sample_rate(void)
{
	int hz = sample_rate_hz();
	if (backend == BACKEND_AHI) {
		if (ahi_ctrl)
			AHI_SetFreq(0, hz, ahi_ctrl, AHISF_IMM);
	} else if (backend == BACKEND_PAULA) {
		// Paula cannot go as fast as the Mac may want: drop to half rate
		int f = 1;
		while (hz / f > PAULA_MAX_RATE)
			f++;
		ULONG clock = SysBase->ex_EClockFrequency * 5;	// colour clock
		ULONG period = (clock + (hz / f) / 2) / (hz / f);
		if (period < 124)
			period = 124;
		if (period > 65535)
			period = 65535;
		paula_decimate = f;
		paula_period = period;
	}
	D(bug(" apply_sample_rate %ld Hz\n", hz));
}


/*
 *  Format tables: what the Mac may choose from
 */

static void init_formats(void)
{
	// The two odd ones are the classic Mac "11 kHz" and "22 kHz" rates
	static const uint32 rates[] = {
		0x2B110000,		// 11025
		0x2B7455D4,		// 11127.27
		0x56220000,		// 22050
		0x56EE8BA3,		// 22254.54
		0xAC440000,		// 44100
		0xBB800000		// 48000
	};
	for (unsigned i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
		audio_sample_rates.push_back(rates[i]);
	audio_sample_sizes.push_back(8);
	audio_sample_sizes.push_back(16);
	audio_channel_counts.push_back(1);
	audio_channel_counts.push_back(2);

	// Default: 22050 Hz, 16 bit, stereo
	AudioStatus.sample_rate = 0x56220000;
	AudioStatus.sample_size = 16;
	AudioStatus.channels = 2;
	AudioStatus.mixer = 0;
	AudioStatus.num_sources = 0;

	audio_component_flags = cmpWantsRegisterMessage | kStereoOut | k16BitOut | k8BitRawOut;
}

// Block size from the "soundlatency" preference
static void init_block_size(void)
{
	int32 latency = PrefsFindInt32("soundlatency");
	if (latency <= 0)
		latency = DEFAULT_LATENCY;
	if (latency < MIN_LATENCY)
		latency = MIN_LATENCY;
	if (latency > MAX_LATENCY)
		latency = MAX_LATENCY;

	// Four blocks of latency at 22050 Hz, multiple of 16 frames
	int frames = (22050 * latency / 1000 / 4 + 8) & ~15;
	if (frames < 128)
		frames = 128;
	if (frames > 8192)
		frames = 8192;
	audio_frames_per_block = frames;
	ring_bytes = frames * 4;
	D(bug("AudioInit: latency %ld ms, %ld frames per block\n", latency, frames));
}

static bool alloc_ring(void)
{
	for (int i = 0; i < NUM_SLOTS; i++) {
		ring[i] = (int16 *)AllocVec(ring_bytes, MEMF_PUBLIC | MEMF_CLEAR);
		if (ring[i] == NULL)
			return false;
	}
	return true;
}

static void free_ring(void)
{
	for (int i = 0; i < NUM_SLOTS; i++) {
		if (ring[i])
			FreeVec(ring[i]);
		ring[i] = NULL;
	}
}


/*
 *  AHI back-end
 */

// "sound ahi" = the AHI default mode, "sound ahi/<hex id>" = that mode
// (also written 0x... or $...). Returns true if the pref asks for AHI.
static bool ahi_parse_pref(const char *str, ULONG *id)
{
	*id = AHI_DEFAULT_ID;
	if (str == NULL || (str[0] | 0x20) != 'a' || (str[1] | 0x20) != 'h' || (str[2] | 0x20) != 'i')
		return false;
	str += 3;
	if (*str == '/') {
		str++;
		if (*str == '$')
			str++;
		else if (str[0] == '0' && (str[1] | 0x20) == 'x')
			str += 2;
		char *end;
		unsigned long v = strtoul(str, &end, 16);
		if (end != str)
			*id = (ULONG)v;
	}
	return true;
}

// ahi.device is opened only when AHI is really used (not at program start):
// opening it loads every installed driver, and one for absent hardware can
// raise a requester. AHI_NO_UNIT: we only need the library functions.
static bool ahi_open_device(void)
{
	if (AHIBase != NULL)
		return true;
	ahi_port = CreateMsgPort();
	if (ahi_port == NULL)
		return false;
	ahi_io = (struct AHIRequest *)CreateIORequest(ahi_port, sizeof(struct AHIRequest));
	if (ahi_io == NULL)
		return false;
	ahi_io->ahir_Version = 4;
	if (OpenDevice((CONST_STRPTR)AHINAME, AHI_NO_UNIT, (struct IORequest *)ahi_io, 0) != 0)
		return false;
	AHIBase = (struct Library *)ahi_io->ahir_Std.io_Device;
	return AHIBase != NULL;
}

static void ahi_close_device(void)
{
	if (AHIBase != NULL && ahi_io != NULL)
		CloseDevice((struct IORequest *)ahi_io);
	AHIBase = NULL;
	if (ahi_io != NULL)
		DeleteIORequest((struct IORequest *)ahi_io);
	ahi_io = NULL;
	if (ahi_port != NULL)
		DeleteMsgPort(ahi_port);
	ahi_port = NULL;
}

static void ahi_exit(void)
{
	if (ahi_ctrl != NULL && AHIBase != NULL) {
		AHI_ControlAudio(ahi_ctrl, AHIC_Play, FALSE, TAG_END);
		for (int i = 0; i < 2; i++)
			if (sample_loaded[i])
				AHI_UnloadSound(i, ahi_ctrl);
		AHI_FreeAudio(ahi_ctrl);
	}
	ahi_ctrl = NULL;
	for (int i = 0; i < 2; i++) {
		sample_loaded[i] = false;
		if (sample[i].ahisi_Address)
			FreeVec(sample[i].ahisi_Address);
		sample[i].ahisi_Address = NULL;
	}
	supports_volume_changes = false;
	ahi_close_device();
}

// The configured AHI mode cannot be used: say why in the log every time, and once
// (ENVARC:Amitosh_notes) in a requester, since the settings name a sound card that
// does not play. The caller falls back to Paula.
static void ahi_mode_refused(ULONG id, const char *problem)
{
	static char why[200], text[400];
	char key[NOTE_KEY_MAX];

	strncpy(why, problem, sizeof(why) - 1);
	why[sizeof(why) - 1] = 0;
	SLOG("AHI mode %08lx cannot be used: %s. Paula plays the sound.\n", (unsigned long)id, why);
	hlog("INIT audio: AHI mode %08lx refused (%s), using Paula", (unsigned long)id, why);
	snprintf(key, sizeof(key), "ahi-mode-%08lx", (unsigned long)id);
	if (note_seen(key))
		return;
	note_mark(key);
	if (id == AHI_DEFAULT_ID)
		snprintf(text, sizeof(text), "The sound is set to AHI with the default mode of the AHI "
			"preferences, but %s.\n\nThe Mac plays its sound through Paula instead. Choose a "
			"mode with \"Choose audio mode...\" in the Amitosh settings, or set the AHI "
			"preferences. This note is shown once.", why);
	else
		snprintf(text, sizeof(text), "The sound is set to AHI mode %08lx, but %s.\n\nThe Mac "
			"plays its sound through Paula instead. Choose another mode with \"Choose audio "
			"mode...\" in the Amitosh settings, or Paula. This note is shown once.",
			(unsigned long)id, why);
	WarningAlert(text);
}

static bool ahi_init(ULONG id)
{
	supports_volume_changes = false;
	if (!ahi_open_device()) {
		SLOG("ahi.device could not be opened (is AHI installed?)\n");
		return false;
	}

	// Check the mode before AHI_AllocAudio: allocating a mode whose card is missing
	// loads its driver, and one (zz9000ax.audio without the AX module) stopped the
	// whole Amiga in a recovery alert for minutes (docs/BACKLOG.md, A4000 test).
	const char *problem = ahi_mode_problem(id);
	if (problem && id == AHI_DEFAULT_ID) {
		// No usable default mode: ask AHI for the best 16 bit stereo mode instead
		ULONG best = AHI_BestAudioID(AHIDB_Bits, 16, AHIDB_Stereo, TRUE, AHIDB_Realtime, TRUE, TAG_END);
		if (best != AHI_INVALID_ID && !ahi_mode_problem(best)) {
			SLOG("AHI default mode not usable (%s), using AHI's best mode %08lx\n", problem, (unsigned long)best);
			hlog("INIT audio: AHI default mode not usable, best mode %08lx", (unsigned long)best);
			id = best;
			problem = NULL;
		}
	}
	if (problem) {
		ahi_mode_refused(id, problem);
		return false;
	}

	sf_hook.h_Entry = (HOOKFUNC)audio_callback;

	// Open audio control structure.  The mixing frequency is only a hint,
	// the driver picks the closest it supports; the real sample rate is set
	// per channel with AHI_SetFreq().
	ahi_id = id;
	ahi_ctrl = NULL;
	for (int attempt = 0; attempt < 2 && ahi_ctrl == NULL; attempt++) {
		if (attempt == 1) {
			if (id == AHI_DEFAULT_ID)
				break;
			if (ahi_mode_problem(AHI_DEFAULT_ID))
				break;		// the default mode would not do better (or could stop the machine)
			SLOG("AHI mode %08lx is not available, trying the AHI default mode\n", (long)id);
			ahi_id = AHI_DEFAULT_ID;
		}
		ahi_ctrl = AHI_AllocAudio(
			AHIA_AudioID, ahi_id,
			AHIA_MixFreq, AHI_MIX_FREQ,
			AHIA_Channels, 1,
			AHIA_Sounds, 2,
			AHIA_SoundFunc, (ULONG)&sf_hook,
			TAG_END);
	}
	if (ahi_ctrl == NULL) {
		SLOG("AHI_AllocAudio failed for mode %08lx\n", (long)id);
		return false;
	}

	// Does the mode have hardware volume control? Otherwise we scale in software
	ULONG vol = 0;
	AHI_GetAudioAttrs(AHI_INVALID_ID, ahi_ctrl,
		AHIDB_Volume, (ULONG) &vol,
		TAG_END);
	supports_volume_changes = vol != 0;

	// Two sounds for double buffering (always signed 16 bit stereo)
	for (int i = 0; i < 2; i++) {
		sample[i].ahisi_Type = AHIST_S16S;
		sample[i].ahisi_Length = audio_frames_per_block;
		sample[i].ahisi_Address = AllocVec(ring_bytes, MEMF_PUBLIC | MEMF_CLEAR);
		if (sample[i].ahisi_Address == NULL)
			return false;
	}
	for (int i = 0; i < 2; i++) {
		if (AHI_LoadSound(i, AHIST_DYNAMICSAMPLE, &sample[i], ahi_ctrl) != AHIE_OK) {
			SLOG("AHI_LoadSound failed\n");
			return false;
		}
		sample_loaded[i] = true;
	}

	return true;
}

// Returns false if the hardware refused to play (another program owns it, ...)
static bool ahi_start(void)
{
	if (ahi_ctrl == NULL || AHIBase == NULL)
		return false;

	// Start from a defined state: silent buffers, sound 0 first
	for (int i = 0; i < 2; i++)
		memset(sample[i].ahisi_Address, 0, ring_bytes);
	play_buf = 0;
	update_volume();
	AHI_SetFreq(0, sample_rate_hz(), ahi_ctrl, AHISF_IMM);
	AHI_SetSound(0, play_buf, 0, 0, ahi_ctrl, AHISF_IMM);
	ULONG err = AHI_ControlAudio(ahi_ctrl, AHIC_Play, TRUE, TAG_END);
	if (err != AHIE_OK) {
		SLOG("AHI could not start playing (error %ld)\n", (long)err);
		mlog("WARNING AUDIO AHI could not start playing (error %ld), trying Paula", (long)err);
		return false;
	}
	return true;
}

static void ahi_stop(void)
{
	if (ahi_ctrl && AHIBase)
		AHI_ControlAudio(ahi_ctrl, AHIC_Play, FALSE, TAG_END);
}

// AHI refused at run time: give the stream to Paula instead of staying silent
static void fall_back_to_paula(void)
{
	ahi_exit();
	backend = BACKEND_PAULA;
	if (paula_init()) {
		SLOG("using Paula instead\n");
		audio_dbg_state = 1;
		update_volume();
		paula_start();
	} else {
		SLOG("Paula is not available either; no sound\n");
		paula_cleanup();
		backend = BACKEND_NONE;
		audio_dbg_state = 4;
		audio_open = false;
	}
}


/*
 *  AHI sound hook: the playing sound ended/changed, queue the next block.
 *  Runs in AHI context: host memory only, no Mac memory, no AmigaDOS.
 */

static __saveds __attribute__((regparm(3))) ULONG audio_callback(struct Hook *hook /*a0*/, struct AHISoundMessage *msg /*a1*/, struct AHIAudioCtrl *ahi_ctrl /*a2*/)
{
	au_hook_calls++;
	play_buf ^= 1;

	if (ring_ready() != 0) {
		memcpy(sample[play_buf].ahisi_Address, ring[ring_rd % NUM_SLOTS], ring_bytes);
		ring_rd++;
	} else {
		memset(sample[play_buf].ahisi_Address, 0, ring_bytes);
		if (AudioStatus.num_sources)
			underruns++;
	}

	// Play next buffer
	AHI_SetSound(0, play_buf, 0, 0, ahi_ctrl, 0);

	// Get a new block
	request_block();
	return 0;
}


/*
 *  Paula back-end
 */

// Convert one ring slot into a Paula channel buffer (signed 8 bit, decimated)
static void paula_convert(const int16 *src, BYTE *dstL, BYTE *dstR, int out_frames, int f)
{
	if (f == 1) {
		for (int i = 0; i < out_frames; i++) {
			dstL[i] = (BYTE)(src[0] >> 8);
			dstR[i] = (BYTE)(src[1] >> 8);
			src += 2;
		}
	} else {
		for (int i = 0; i < out_frames; i++) {
			long l = 0, r = 0;
			for (int k = 0; k < f; k++) {
				l += src[0];
				r += src[1];
				src += 2;
			}
			dstL[i] = (BYTE)((l / f) >> 8);
			dstR[i] = (BYTE)((r / f) >> 8);
		}
	}
}

// Fill buffer b of both channels from the ring and give them to audio.device
static void paula_submit(int b)
{
	int f = paula_decimate;
	int out_frames = (audio_frames_per_block / f) & ~1;	// Paula wants even lengths

	if (ring_ready() != 0) {
		paula_convert(ring[ring_rd % NUM_SLOTS], paula_buf[0][b], paula_buf[1][b], out_frames, f);
		ring_rd++;
	} else {
		memset(paula_buf[0][b], 0, out_frames);
		memset(paula_buf[1][b], 0, out_frames);
		if (AudioStatus.num_sources)
			underruns++;
	}

	// Push the data out of the data cache, Paula reads Chip RAM directly
	CacheClearE(paula_buf[0][b], out_frames, CACRF_ClearD);
	CacheClearE(paula_buf[1][b], out_frames, CACRF_ClearD);

	for (int c = 0; c < 2; c++) {
		struct IOAudio *io = paula_io[c][b];
		io->ioa_Request.io_Command = CMD_WRITE;
		io->ioa_Request.io_Flags = ADIOF_PERVOL;
		io->ioa_Request.io_Error = 0;
		io->ioa_Data = (UBYTE *)paula_buf[c][b];
		io->ioa_Length = out_frames;
		io->ioa_Period = paula_period;
		io->ioa_Volume = 64;
		io->ioa_Cycles = 1;
		paula_outstanding++;
		paula_inflight[c][b] = true;
		BeginIO((struct IORequest *)io);
	}
}

// Software interrupt: audio.device replied to a write request
static void paula_softint(void)
{
	struct IOAudio *io;
	bool again = false;

	while ((io = (struct IOAudio *)GetMsg(&paula_port)) != NULL) {
		paula_outstanding--;
		paula_replies++;
		if (io->ioa_Request.io_Error != 0 && io->ioa_Request.io_Error != -2 /* IOERR_ABORTED */) {
			// A failing device would make this loop spin forever at
			// software-interrupt priority: stop streaming instead
			paula_errors++;
			paula_last_err = (ULONG)(LONG)io->ioa_Request.io_Error;
			paula_active = false;
		}
		for (int c = 0; c < 2; c++)
			for (int b = 0; b < 2; b++)
				if (paula_io[c][b] == io) {
					paula_done[b][c] = true;
					paula_inflight[c][b] = false;
				}
	}

	if (!paula_active)
		return;

	// Refill a buffer once both its channels have finished
	for (int b = 0; b < 2; b++) {
		if (paula_done[b][0] && paula_done[b][1]) {
			paula_done[b][0] = paula_done[b][1] = false;
			paula_submit(b);
			again = true;
		}
	}

	if (again)
		request_block();
}

static void paula_cleanup(void)
{
	ALOG("AUDIO paula_cleanup, outstanding %ld\n", (long)paula_outstanding);
	paula_active = false;

	// A request audio.device still owns must not be freed (the device writes
	// into it when it replies, Paula DMA may still read its buffer), and its
	// reply must not reach paula_port, which goes away with the program.
	// Hand those to a port that ignores messages and leave both allocated.
	int stuck = 0;
	struct MsgPort *sink = NULL;
	Disable();
	for (int c = 0; c < 2; c++)
		for (int b = 0; b < 2; b++)
			if (paula_io[c][b] && paula_inflight[c][b])
				stuck++;
	if (stuck) {
		sink = (struct MsgPort *)AllocMem(sizeof(struct MsgPort), MEMF_PUBLIC | MEMF_CLEAR);
		if (sink) {
			sink->mp_Node.ln_Type = NT_MSGPORT;
			sink->mp_Flags = PA_IGNORE;
			NewList(&sink->mp_MsgList);
			for (int c = 0; c < 2; c++)
				for (int b = 0; b < 2; b++)
					if (paula_io[c][b] && paula_inflight[c][b])
						paula_io[c][b]->ioa_Request.io_Message.mn_ReplyPort = sink;
		}
	}
	Enable();
	if (audio_quitting)
		hlog("QUIT audio: Paula cleanup, %ld request(s) still with audio.device%s", (long)stuck,
			stuck ? (sink ? ": kept, replies go to a leaked port" : ": kept, no memory for a port") : "");

	for (int c = 0; c < 2; c++)
		for (int b = 0; b < 2; b++) {
			bool keep = paula_io[c][b] && paula_inflight[c][b];
			if (paula_io[c][b] && !keep)
				FreeMem(paula_io[c][b], sizeof(struct IOAudio));
			paula_io[c][b] = NULL;
			if (paula_buf[c][b] && !keep)
				FreeMem(paula_buf[c][b], paula_buf_size);
			paula_buf[c][b] = NULL;
			paula_inflight[c][b] = false;
		}
	ALOG("AUDIO closing device\n");
	if (audio_quitting)
		hlog("QUIT audio: closing audio.device");
	if (paula_dev_open) {
		CloseDevice((struct IORequest *)paula_ctl);	// also frees the channels
		paula_dev_open = false;
	}
	if (paula_ctl)
		DeleteIORequest((struct IORequest *)paula_ctl);
	paula_ctl = NULL;
	if (paula_ctl_port)
		DeleteMsgPort(paula_ctl_port);
	paula_ctl_port = NULL;
	ALOG("AUDIO cleanup done\n");
	if (audio_quitting)
		hlog("QUIT audio: done");
}

static bool paula_init(void)
{
	ALOG("AUDIO paula_init\n");
	static UBYTE channel_map[] = {3, 5, 10, 12};		// One left and one right channel

	paula_ctl_port = CreateMsgPort();
	if (paula_ctl_port == NULL)
		return false;
	paula_ctl = (struct IOAudio *)CreateIORequest(paula_ctl_port, sizeof(struct IOAudio));
	if (paula_ctl == NULL)
		return false;

	ALOG("AUDIO ctl request ok\n");
	// Allocate a stereo pair; fails quietly if somebody else holds the channels
	paula_ctl->ioa_Request.io_Message.mn_Node.ln_Pri = 0;
	paula_ctl->ioa_AllocKey = 0;
	paula_ctl->ioa_Data = channel_map;
	paula_ctl->ioa_Length = sizeof(channel_map);
	if (OpenDevice((CONST_STRPTR)AUDIONAME, 0, (struct IORequest *)paula_ctl, 0) != 0)
		return false;
	paula_dev_open = true;
	ALOG("AUDIO device open, mask %lx\n", (long)paula_ctl->ioa_Request.io_Unit);

	ULONG mask = (ULONG)paula_ctl->ioa_Request.io_Unit;
	ULONG left = mask & 0x9, right = mask & 0x6;		// Channels 0/3 are left, 1/2 right
	if (left == 0 || right == 0)
		return false;

	// Reply port with software interrupt
	memset(&paula_port, 0, sizeof(paula_port));
	memset(&paula_int, 0, sizeof(paula_int));
	paula_int.is_Node.ln_Type = NT_INTERRUPT;
	paula_int.is_Node.ln_Pri = 0;
	paula_int.is_Node.ln_Name = (char *)"Amitosh audio";
	paula_int.is_Data = NULL;
	paula_int.is_Code = (void (*)())paula_softint;
	paula_port.mp_Node.ln_Type = NT_MSGPORT;
	paula_port.mp_Flags = PA_SOFTINT;
	paula_port.mp_SoftInt = &paula_int;
	NewList(&paula_port.mp_MsgList);

	paula_buf_size = (audio_frames_per_block + 1) & ~1;
	for (int c = 0; c < 2; c++)
		for (int b = 0; b < 2; b++) {
			paula_buf[c][b] = (BYTE *)AllocMem(paula_buf_size, MEMF_CHIP | MEMF_CLEAR);
			paula_io[c][b] = (struct IOAudio *)AllocMem(sizeof(struct IOAudio), MEMF_PUBLIC | MEMF_CLEAR);
			if (paula_buf[c][b] == NULL || paula_io[c][b] == NULL)
				return false;
			*paula_io[c][b] = *paula_ctl;
			struct IOAudio *io = paula_io[c][b];
			io->ioa_Request.io_Message.mn_ReplyPort = &paula_port;
			io->ioa_Request.io_Message.mn_Node.ln_Type = NT_MESSAGE;
			io->ioa_Request.io_Unit = (struct Unit *)(c == 0 ? (left & -left) : (right & -right));
		}

	ALOG("AUDIO buffers ready\n");
	// Hardware volume is fixed at maximum, volume is done in software
	paula_volume = 256;
	return true;
}

static void paula_start(void)
{
	if (backend != BACKEND_PAULA || paula_active)
		return;

	apply_sample_rate();
	update_volume();
	memset(paula_done, 0, sizeof(paula_done));
	memset((void *)paula_inflight, 0, sizeof(paula_inflight));
	paula_outstanding = 0;

	// Start both channels together: queue everything while stopped
	paula_ctl->ioa_Request.io_Command = CMD_STOP;
	marked_DoIO((struct IORequest *)paula_ctl);
	paula_active = true;
	paula_submit(0);
	paula_submit(1);
	paula_ctl->ioa_Request.io_Command = CMD_START;
	marked_DoIO((struct IORequest *)paula_ctl);
}

static int paula_count_inflight(void)
{
	int n = 0;
	for (int c = 0; c < 2; c++)
		for (int b = 0; b < 2; b++)
			n += paula_inflight[c][b] ? 1 : 0;
	return n;
}

static void paula_stop(void)
{
	if (backend != BACKEND_PAULA || !paula_active)
		return;

	ALOG("AUDIO paula_stop outstanding %ld\n", (long)paula_outstanding);
	paula_active = false;			// The softint stops resubmitting
	int before = paula_count_inflight();

	// Abort what audio.device still owns and wait for the replies, which the
	// softint collects (WaitIO() cannot be used on a PA_SOFTINT port). Only
	// requests in flight are aborted: the others were replied already.
	for (int c = 0; c < 2; c++)
		for (int b = 0; b < 2; b++)
			if (paula_inflight[c][b])
				AbortIO((struct IORequest *)paula_io[c][b]);
	int ticks = 0;
	while (ticks < 150 && paula_count_inflight() > 0) {
		Delay(1);
		ticks++;
	}

	ALOG("AUDIO paula_stop done, outstanding %ld\n", (long)paula_outstanding);
	if (audio_quitting)
		hlog("QUIT audio: Paula stopped, %ld of 4 requests were with audio.device, %ld left after %ld ticks (outstanding %ld)",
			(long)before, (long)paula_count_inflight(), (long)ticks, (long)paula_outstanding);
	// Anything left is stuck inside the device: paula_cleanup() keeps it
}


/*
 *  Initialization
 */

// Debug counters for the tick process's log line (vlog builds)
volatile ULONG audio_dbg_state = 0;		// 1 init ok Paula, 2 init ok AHI, 3 sound off, 4 failed
extern "C" void audio_stats(ULONG *state, ULONG *wr, ULONG *rd, ULONG *under)
{
	*state = audio_dbg_state | (paula_errors << 8) | (paula_last_err << 16 & 0xff0000) | ((paula_replies & 0xff) << 24);
	*wr = ring_wr;
	*rd = ring_rd;
	*under = underruns;
}

void AudioInit(void)
{
	ALOG("AUDIO AudioInit entered\n");
	ring_wr = ring_rd = 0;
	init_formats();

	// Sound disabled in prefs? Then do nothing
	if (PrefsFindBool("nosound")) {
		audio_dbg_state = 3;
		return;
	}

	ALOG("AUDIO AudioInit\n");
	init_block_size();
	if (!alloc_ring()) {
		free_ring();
		return;
	}

	// Paula is the default back-end; "sound ahi" or "sound ahi/<hex id>"
	// selects AHI. If AHI cannot be used we log it and fall back to Paula.
	// No requesters: if neither works, Mac OS just has no sound.
	ULONG want_id;
	bool want_ahi = ahi_parse_pref(PrefsFindString("sound"), &want_id);

	if (want_ahi && ahi_init(want_id)) {
		backend = BACKEND_AHI;
		SLOG("AHI, mode %08lx%s\n", (long)ahi_id, supports_volume_changes ? ", hardware volume" : "");
	} else {
		if (want_ahi) {
			SLOG("AHI is not usable, using Paula\n");
			ahi_exit();
		}
		backend = BACKEND_PAULA;
		if (!paula_init()) {
			paula_cleanup();
			backend = BACKEND_NONE;
		}
	}

	if (backend == BACKEND_NONE) {
		audio_dbg_state = 4;
		free_ring();
		return;
	}
	audio_dbg_state = backend == BACKEND_AHI ? 2 : 1;
	if (backend == BACKEND_PAULA)
		hlog("INIT audio: Paula, audio.device channels %lx", (long)(ULONG)paula_ctl->ioa_Request.io_Unit);
	else
		hlog("INIT audio: AHI, mode %08lx", (long)ahi_id);

	D(bug("AudioInit: back-end %s\n", backend == BACKEND_AHI ? "AHI" : "Paula"));
	update_volume();
	audio_open = true;
}


/*
 *  Deinitialization
 */

void AudioExit(void)
{
	ALOG("AUDIO AudioExit\n");
	audio_quitting = true;
	hlog("QUIT audio: back-end %s, stream %s", backend == BACKEND_AHI ? "AHI" : backend == BACKEND_PAULA ? "Paula" : "none",
		streaming ? "running" : "stopped");
	audio_exit_stream();
	audio_open = false;

	if (backend == BACKEND_AHI)
		ahi_exit();			// stops, unloads, frees the audio control, closes ahi.device
	else if (backend == BACKEND_PAULA)
		paula_cleanup();
	backend = BACKEND_NONE;

	free_ring();
}


/*
 *  Called at every Mac 60 Hz interrupt (emulation task). AHI on the A4000
 *  (AmiGUS) stopped calling the sound hook after about 80 minutes of playing,
 *  for a reason not found: no hook, no request for data, silence until the
 *  stream was closed. If the hook stays away for 2 s while the Mac has
 *  sources, playing is started again.
 */

static int audio_in_dispatch = 0;	// Mac code runs for the component dispatcher

void AudioWatchdog(void)
{
	static ULONG last_calls = 0, stale = 0, restarts = 0;
	if (!audio_open || !streaming || backend != BACKEND_AHI || AudioStatus.num_sources == 0 || audio_in_dispatch) {
		stale = 0;
		return;
	}
	const ULONG calls = au_hook_calls;
	if (calls != last_calls) {
		last_calls = calls;
		stale = 0;
		return;
	}
	if (++stale < 120)
		return;
	stale = 0;
	restarts++;
	mlog("WARNING AUDIO AHI has not asked for data for 2 s (hook calls %lu, produced %lu, played %lu): "
		"starting it again (%lu. time)", (ULONG)calls, (ULONG)ring_wr, (ULONG)ring_rd, (ULONG)restarts);
	ahi_stop();
	ring_wr = ring_rd = 0;
	if (!ahi_start())
		fall_back_to_paula();
}


/*
 *  Run Mac code for the component dispatcher (audio.cpp) at the interrupt
 *  level of the Mac code that called the component, not at the level 7 every
 *  EmulOp runs at. While it runs, AudioInterrupt() leaves the mixer alone.
 */

extern uint16 EmulatedSR, EmulOpCallerSR;	// main_amiga.cpp

void AudioExecute68k(uint32 addr, M68kRegisters *r)
{
	const uint16 sr = EmulatedSR;
	EmulatedSR = (sr & ~0x0700) | (EmulOpCallerSR & 0x0700);
	audio_in_dispatch++;
	Execute68k(addr, r);
	audio_in_dispatch--;
	EmulatedSR = sr;
}


/*
 *  First source added, start audio stream
 */

void audio_enter_stream()
{
	// Mac OS opens the sound component even with sound off; nothing may
	// be touched then
	if (!audio_open || streaming)
		return;

	ring_wr = ring_rd = 0;
	streaming = true;
	if (backend == BACKEND_AHI) {
		if (!ahi_start())
			fall_back_to_paula();
	} else if (backend == BACKEND_PAULA)
		paula_start();
	au_blocks = au_data_blocks = au_peak = au_muted = 0;
	au_log_ticks = ReadMacInt32(0x16a);
	au_streams++;
	audio_log_state("stream opened");
}


/*
 *  Last source removed, stop audio stream
 */

void audio_exit_stream()
{
	if (!audio_open || !streaming)
		return;

	if (!audio_quitting)
		audio_log_state("stream closed");
	streaming = false;
	if (backend == BACKEND_AHI)
		ahi_stop();
	else if (backend == BACKEND_PAULA)
		paula_stop();
	ring_wr = ring_rd = 0;
}


/*
 *  Convert a block the Mac mixer delivered into signed 16 bit stereo
 */

static void convert_block(int16 *dst, const uint8 *src, int frames, int channels, int bits)
{
	if (bits == 16) {
		const int16 *s = (const int16 *)src;
		if (channels == 2)
			memcpy(dst, s, frames * 4);
		else
			for (int i = 0; i < frames; i++) {
				int16 v = *s++;
				*dst++ = v;
				*dst++ = v;
			}
	} else {
		// 8 bit is unsigned ('raw ')
		if (channels == 2)
			for (int i = 0; i < frames * 2; i++)
				*dst++ = (int16)(((int)*src++ - 128) << 8);
		else
			for (int i = 0; i < frames; i++) {
				int16 v = (int16)(((int)*src++ - 128) << 8);
				*dst++ = v;
				*dst++ = v;
			}
	}
}


/*
 *  MacOS audio interrupt, read next data block(s).
 *  Emulation task: the only place that reads the Mac's stream info.
 */

void AudioInterrupt(void)
{
	D1(bug("AudioInterrupt\n"));
	au_int_calls++;

	if (!audio_open || !streaming || AudioStatus.mixer == 0 || AudioStatus.num_sources == 0 || audio_in_dispatch) {
		au_int_skipped++;
		return;
	}

	// Fill the ring up to READY_TARGET blocks (at most two per call, so one
	// call does not hold the emulation up for too long)
	for (int n = 0; n < 2 && ring_ready() < READY_TARGET; n++) {

		// Get data from apple mixer
		M68kRegisters r;
		r.a[0] = audio_data + adatStreamInfo;
		r.a[1] = AudioStatus.mixer;
		Execute68k(audio_data + adatGetSourceData, &r);
		D1(bug(" GetSourceData() returns %08lx\n", r.d[0]));

		int16 *dst = ring[ring_wr % NUM_SLOTS];
		int frames = 0;

		bool mute = main_mute || speaker_mute;
		uint32 info = ReadMacInt32(audio_data + adatStreamInfo);
		if (info && !mute) {
			int32 sample_count = ReadMacInt32(info + scd_sampleCount);
			uint32 num_channels = ReadMacInt16(info + scd_numChannels);
			uint32 sample_size = ReadMacInt16(info + scd_sampleSize);
			uint32 sample_rate = ReadMacInt32(info + scd_sampleRate);
			uint32 buffer = ReadMacInt32(info + scd_buffer);

			D(bug("stream: count=%ld ch=%ld size=%ld rate=%ld\n", sample_count, num_channels, sample_size, sample_rate >> 16));

			if (sample_count > 0 && buffer && (num_channels == 1 || num_channels == 2) && (sample_size == 8 || sample_size == 16)) {

				// The Mac may switch format between blocks
				if (sample_rate != AudioStatus.sample_rate && sample_rate != 0) {
					AudioStatus.sample_rate = sample_rate;
					apply_sample_rate();
				}
				AudioStatus.channels = num_channels;
				AudioStatus.sample_size = sample_size;

				frames = sample_count;
				if (frames > audio_frames_per_block)
					frames = audio_frames_per_block;
				convert_block(dst, Mac2HostAddr(buffer), frames, num_channels, sample_size);

				// Software volume
				int vol = soft_volume;
				if (vol != 256) {
					int16 *p = dst;
					for (int i = 0; i < frames * 2; i++, p++)
						*p = (int16)(((long)*p * vol) >> 8);
				}
			}
		}

		if (frames < audio_frames_per_block)
			memset(dst + frames * 2, 0, (audio_frames_per_block - frames) * 4);

		// Statistics for the log: loudest sample of what goes to the back-end
		au_blocks++;
		au_total_blocks++;
		if (mute)
			au_muted++;
		if (frames > 0) {
			au_data_blocks++;
			const int16 *q = dst;
			ULONG pk = au_peak;
			for (int i = 0; i < frames * 2; i += 8) {	// every fourth frame is enough
				LONG v = q[i];
				if (v < 0)
					v = -v;
				if ((ULONG)v > pk)
					pk = v;
			}
			au_peak = pk;
			if (pk > au_total_peak)
				au_total_peak = pk;
		}

		// Publish the block to the consumer
		ring_wr++;
	}

	D1(bug("AudioInterrupt done\n"));

	// Every 10 s while the Mac delivers blocks
	if (ReadMacInt32(0x16a) - au_log_ticks >= 600) {
		au_log_ticks = ReadMacInt32(0x16a);
		audio_log_state("playing");
		au_blocks = au_data_blocks = au_peak = au_muted = 0;
	}
}

// One line for the remote STATUS reply (hostctl_amiga.cpp): readable from
// outside while the Mac runs, also when the Mac's own log lines stop
extern "C" void audio_status_line(char *out)
{
	sprintf(out, "audio=%s stream %ld sources %ld mixer %lx rate %ld produced %lu played %lu underruns %lu "
		"ahi_hook_calls %lu audio_irqs %lu skipped %lu in_dispatch %ld blocks %lu loudest %lu\n",
		backend == BACKEND_AHI ? "AHI" : backend == BACKEND_PAULA ? "Paula" : "none", (long)streaming,
		(long)AudioStatus.num_sources, (ULONG)AudioStatus.mixer, (long)sample_rate_hz(), (ULONG)ring_wr, (ULONG)ring_rd,
		(ULONG)underruns, (ULONG)au_hook_calls, (ULONG)au_int_calls, (ULONG)au_int_skipped, (long)audio_in_dispatch,
		(ULONG)au_total_blocks, (ULONG)au_total_peak);
}

static void audio_log_state(const char *what)
{
	mlog("AUDIO %s (%lu): %s, %ld Hz %ld bit %ld ch, sources %ld; Mac blocks %lu (data %lu, "
		"muted %lu, loudest %lu of 32767), played %lu, underruns %lu; volume main %lu speaker %lu of 256, "
		"mute %ld %ld; %s volume %lu",
		what, (ULONG)au_streams, backend == BACKEND_AHI ? "AHI" : backend == BACKEND_PAULA ? "Paula" : "no back-end",
		(long)sample_rate_hz(), (long)AudioStatus.sample_size, (long)AudioStatus.channels, (long)AudioStatus.num_sources,
		(ULONG)au_blocks, (ULONG)au_data_blocks, (ULONG)au_muted, (ULONG)au_peak, (ULONG)ring_rd, (ULONG)underruns,
		(ULONG)main_volume, (ULONG)speaker_volume, (long)main_mute, (long)speaker_mute,
		(backend == BACKEND_AHI && supports_volume_changes) ? "AHI hardware" : "software", (ULONG)soft_volume);
}


/*
 *  Set sampling parameters
 *  "index" is an index into the audio_sample_rates[] etc. arrays
 *  It is guaranteed that AudioStatus.num_sources == 0
 */

void audio_set_sample_rate_byval(uint32 value)
{
	if (AudioStatus.sample_rate != value) {
		AudioStatus.sample_rate = value;
		if (audio_open)
			apply_sample_rate();
	}
	D(bug(" audio_set_sample_rate_byval rate=%ld Hz\n", AudioStatus.sample_rate >> 16));
}

void audio_set_sample_size_byval(uint32 value)
{
	// Conversion happens per block, so this only needs to be remembered
	if (value == 8 || value == 16)
		AudioStatus.sample_size = value;
	D(bug(" audio_set_sample_size_byval %ld\n", (long)AudioStatus.sample_size));
}

void audio_set_channels_byval(uint32 value)
{
	if (value == 1 || value == 2)
		AudioStatus.channels = value;
	D(bug(" audio_set_channels_byval %ld\n", (long)AudioStatus.channels));
}

bool audio_set_sample_rate(int index)
{
	if (index >= 0 && index < (int)audio_sample_rates.size()) {
		audio_set_sample_rate_byval(audio_sample_rates[index]);
		return true;
	}
	return false;
}

bool audio_set_sample_size(int index)
{
	if (index >= 0 && index < (int)audio_sample_sizes.size()) {
		audio_set_sample_size_byval(audio_sample_sizes[index]);
		return true;
	}
	return false;
}

bool audio_set_channels(int index)
{
	if (index >= 0 && index < (int)audio_channel_counts.size()) {
		audio_set_channels_byval(audio_channel_counts[index]);
		return true;
	}
	return false;
}


/*
 *  Get/set volume controls (volume values received/returned have the left channel
 *  volume in the upper 16 bits and the right channel volume in the lower 16 bits;
 *  both volumes are 8.8 fixed point values with 0x0100 meaning "maximum volume"))
 */

bool audio_get_main_mute(void)
{
	return main_mute;
}

uint32 audio_get_main_volume(void)
{
	return (main_volume << 16) + main_volume;
}

bool audio_get_speaker_mute(void)
{
	return speaker_mute;
}

uint32 audio_get_speaker_volume(void)
{
	return (speaker_volume << 16) + speaker_volume;
}

void audio_set_main_mute(bool mute)
{
	main_mute = mute;
}

void audio_set_main_volume(uint32 vol)
{
	D(bug("audio_set_main_volume: vol=%08lx\n", vol));
	ULONG v = ((vol >> 16) + (vol & 0xffff)) / 2;
	if (v > 0x100)
		v = 0x100;
	main_volume = v;
	update_volume();
}

void audio_set_speaker_mute(bool mute)
{
	speaker_mute = mute;
}

void audio_set_speaker_volume(uint32 vol)
{
	D(bug("audio_set_speaker_volume: vol=%08lx\n", vol));
	ULONG v = ((vol >> 16) + (vol & 0xffff)) / 2;
	if (v > 0x100)
		v = 0x100;
	speaker_volume = v;
	update_volume();
}
