/*
 *  cdaudio_amiga.cpp - play the audio tracks of a CD image (see cdaudio_amiga.h)
 *
 *  Contexts
 *  --------
 *   - the emulation task calls the cdaudio_* functions. They only change `status`, `pos`,
 *     `end` and push a command into a small queue (all under `sem`), then Signal() the
 *     player process. Nothing here waits for the hardware.
 *   - the player Process owns everything else: the audio.device/ahi.device requests, the
 *     buffers, the reads from the image files. It sleeps in Wait() until a command or a
 *     finished request arrives.
 *
 *  Streaming: two buffers of BLOCK_SECTORS sectors each (~106 ms). While one plays, the next
 *  one is already queued with the device; when a buffer is returned it is refilled and
 *  queued again (audio.device plays queued requests back to back, AHI via ahir_Link).
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/ports.h>
#include <exec/semaphores.h>
#include <devices/audio.h>
#include <devices/ahi.h>
#include <dos/dostags.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/dos.h>
#include <clib/alib_protos.h>
#include <string.h>

#include "cdaudio_amiga.h"

#define BLOCK_SECTORS	8
#define BLOCK_FRAMES	(BLOCK_SECTORS * CDIMG_SECTOR_FRAMES)	// 4704 stereo frames at 44.1 kHz
#define PAULA_RATE	22050
#define MAXQ		16

enum { C_PLAY, C_PAUSE, C_RESUME, C_STOP, C_END, C_QUIT };

struct cdaudio {
	const cdimg *img;
	afile *const *files;
	struct SignalSemaphore *file_lock;
	bool use_ahi;

	struct SignalSemaphore sem;		// guards everything below up to `proc`
	int status;				// Sub-Q audio status byte: 0x11 playing, 0x12 paused, 0x13 completed, 0x14 error, 0x15 none
	uint32_t pos;				// sector being played (start of the playing block)
	uint32_t end;				// exclusive end of the play
	uint32_t vol_l, vol_r;			// 0..255
	struct { int cmd; uint32_t a; } q[MAXQ];
	int qn;

	struct Process *proc;
	volatile bool started, finished;
};

static struct cdaudio *g_startup;		// handed to the new process

/* ---------------------------------------------------------------- output */

struct engine {
	cdaudio *c;
	bool use_ahi, open;
	struct MsgPort *port;

	// stream state
	uint32_t next;				// next sector to read
	uint32_t end;
	uint32_t blk_lba[2], blk_n[2];		// what each buffer holds
	bool outstanding[2];			// the buffer is queued with the device
	int play_b;				// the buffer that is playing (oldest outstanding)

	// buffers
	uint8_t *raw;				// BLOCK_SECTORS * 2352 bytes read from the file
	int16_t *pcm[2];			// 16 bit stereo 44.1 kHz (AHI buffers, Paula uses pcm[0] as scratch)

	// Paula
	struct MsgPort *ctl_port;
	struct IOAudio *ctl;
	bool dev_open;
	struct IOAudio *pio[2][2];		// [channel][buffer]
	int8_t *chip[2][2];
	bool pdone[2][2];			// [buffer][channel] returned by the device (AHI: [buffer][0])
	uint32_t period;

	// AHI
	struct AHIRequest *ahi_ctl;
	struct AHIRequest *areq[2];
	struct AHIRequest *last_req;
};

static void set_status_if(cdaudio *c, int from, int to)
{
	ObtainSemaphore(&c->sem);
	if (c->status == from)
		c->status = to;
	ReleaseSemaphore(&c->sem);
}

/* ---- Paula ---- */

static bool paula_open(engine *e)
{
	static UBYTE channel_map[] = {3, 5, 10, 12};	// one left and one right channel

	e->ctl_port = CreateMsgPort();
	if (!e->ctl_port)
		return false;
	e->ctl = (struct IOAudio *)CreateIORequest(e->ctl_port, sizeof(struct IOAudio));
	if (!e->ctl)
		return false;
	e->ctl->ioa_Request.io_Message.mn_Node.ln_Pri = 0;	// never steal channels from the Mac's own sound
	e->ctl->ioa_AllocKey = 0;
	e->ctl->ioa_Data = channel_map;
	e->ctl->ioa_Length = sizeof(channel_map);
	if (OpenDevice((CONST_STRPTR)AUDIONAME, 0, (struct IORequest *)e->ctl, 0) != 0)
		return false;
	e->dev_open = true;

	ULONG mask = (ULONG)e->ctl->ioa_Request.io_Unit;
	ULONG left = mask & 0x9, right = mask & 0x6;
	if (left == 0 || right == 0)
		return false;

	long bytes = BLOCK_FRAMES / 2;			// 22.05 kHz: one byte per frame
	for (int ch = 0; ch < 2; ch++)
		for (int b = 0; b < 2; b++) {
			e->chip[ch][b] = (int8_t *)AllocMem(bytes, MEMF_CHIP | MEMF_CLEAR);
			e->pio[ch][b] = (struct IOAudio *)AllocMem(sizeof(struct IOAudio), MEMF_PUBLIC | MEMF_CLEAR);
			if (!e->chip[ch][b] || !e->pio[ch][b])
				return false;
			*e->pio[ch][b] = *e->ctl;
			struct IOAudio *io = e->pio[ch][b];
			io->ioa_Request.io_Message.mn_ReplyPort = e->port;
			io->ioa_Request.io_Message.mn_Node.ln_Type = NT_MESSAGE;
			io->ioa_Request.io_Unit = (struct Unit *)(ch == 0 ? (left & -left) : (right & -right));
		}
	ULONG clock = SysBase->ex_EClockFrequency * 5;		// colour clock
	e->period = cdimg_paula_period(clock, PAULA_RATE);
	return true;
}

static void paula_close(engine *e)
{
	for (int ch = 0; ch < 2; ch++)
		for (int b = 0; b < 2; b++) {
			if (e->pio[ch][b])
				FreeMem(e->pio[ch][b], sizeof(struct IOAudio));
			if (e->chip[ch][b])
				FreeMem(e->chip[ch][b], BLOCK_FRAMES / 2);
			e->pio[ch][b] = NULL;
			e->chip[ch][b] = NULL;
		}
	if (e->dev_open)
		CloseDevice((struct IORequest *)e->ctl);	// frees the channels
	e->dev_open = false;
	if (e->ctl)
		DeleteIORequest((struct IORequest *)e->ctl);
	e->ctl = NULL;
	if (e->ctl_port)
		DeleteMsgPort(e->ctl_port);
	e->ctl_port = NULL;
}

static void paula_ctl_cmd(engine *e, UWORD cmd)
{
	e->ctl->ioa_Request.io_Command = cmd;
	DoIO((struct IORequest *)e->ctl);
}

static void paula_submit(engine *e, int b, uint32_t sectors, uint32_t vl, uint32_t vr)
{
	uint32_t frames = sectors * (CDIMG_SECTOR_FRAMES / 2);		// output frames
	cdimg_to_paula(e->pcm[0], e->chip[0][b], e->chip[1][b], frames);
	CacheClearE(e->chip[0][b], frames, CACRF_ClearD);
	CacheClearE(e->chip[1][b], frames, CACRF_ClearD);
	for (int ch = 0; ch < 2; ch++) {
		struct IOAudio *io = e->pio[ch][b];
		io->ioa_Request.io_Command = CMD_WRITE;
		io->ioa_Request.io_Flags = ADIOF_PERVOL;
		io->ioa_Request.io_Error = 0;
		io->ioa_Data = (UBYTE *)e->chip[ch][b];
		io->ioa_Length = frames;
		io->ioa_Period = (UWORD)e->period;
		io->ioa_Volume = (UWORD)(((ch == 0 ? vl : vr) * 64 + 127) / 255);	// hardware volume per side
		io->ioa_Cycles = 1;
		e->pdone[b][ch] = false;
		BeginIO((struct IORequest *)io);
	}
}

/* ---- AHI ---- */

static bool ahi_open(engine *e)
{
	e->ctl_port = CreateMsgPort();
	if (!e->ctl_port)
		return false;
	e->ahi_ctl = (struct AHIRequest *)CreateIORequest(e->ctl_port, sizeof(struct AHIRequest));
	if (!e->ahi_ctl)
		return false;
	e->ahi_ctl->ahir_Version = 4;
	if (OpenDevice((CONST_STRPTR)AHINAME, AHI_DEFAULT_UNIT, (struct IORequest *)e->ahi_ctl, 0) != 0) {
		DeleteIORequest((struct IORequest *)e->ahi_ctl);
		e->ahi_ctl = NULL;
		return false;
	}
	e->dev_open = true;
	for (int b = 0; b < 2; b++) {
		e->areq[b] = (struct AHIRequest *)AllocVec(sizeof(struct AHIRequest), MEMF_PUBLIC | MEMF_CLEAR);
		if (!e->areq[b])
			return false;
		*e->areq[b] = *e->ahi_ctl;
		e->areq[b]->ahir_Std.io_Message.mn_ReplyPort = e->port;
		e->areq[b]->ahir_Std.io_Message.mn_Node.ln_Type = NT_MESSAGE;
	}
	e->last_req = NULL;
	return true;
}

static void ahi_close(engine *e)
{
	for (int b = 0; b < 2; b++) {
		if (e->areq[b])
			FreeVec(e->areq[b]);
		e->areq[b] = NULL;
	}
	if (e->dev_open)
		CloseDevice((struct IORequest *)e->ahi_ctl);
	e->dev_open = false;
	if (e->ahi_ctl)
		DeleteIORequest((struct IORequest *)e->ahi_ctl);
	e->ahi_ctl = NULL;
	if (e->ctl_port)
		DeleteMsgPort(e->ctl_port);
	e->ctl_port = NULL;
}

static void ahi_submit(engine *e, int b, uint32_t sectors)
{
	struct AHIRequest *r = e->areq[b];
	r->ahir_Std.io_Command = CMD_WRITE;
	r->ahir_Std.io_Flags = 0;
	r->ahir_Std.io_Error = 0;
	r->ahir_Std.io_Data = e->pcm[b];
	r->ahir_Std.io_Length = sectors * CDIMG_SECTOR_BYTES;		// 4 bytes per frame * 588 frames
	r->ahir_Std.io_Offset = 0;
	r->ahir_Type = AHIST_S16S;
	r->ahir_Frequency = 44100;
	r->ahir_Volume = 0x10000;
	r->ahir_Position = 0x8000;
	r->ahir_Link = e->last_req;		// start right after the previous block
	e->pdone[b][0] = false;
	SendIO((struct IORequest *)r);
	e->last_req = r;
}

/* ---------------------------------------------------------------- engine */

static bool read_run(cdaudio *c, engine *e, const cdimg_run *run)
{
	afile *a = (run->file >= 0 && run->file < c->img->nfiles) ? c->files[run->file] : NULL;
	if (!a)
		return false;
	uint32_t bytes = run->sectors * CDIMG_SECTOR_BYTES;
	LONG got = 0;
	if (c->file_lock)
		ObtainSemaphore(c->file_lock);
	if (afile_seek(a, run->offset, bytes))
		got = afile_read(a, e->raw, bytes);
	if (c->file_lock)
		ReleaseSemaphore(c->file_lock);
	if (got < 0)
		got = 0;
	if ((uint32_t)got < bytes)
		memset(e->raw + got, 0, bytes - got);
	return got > 0;
}

// Prepare the next block into buffer b. Returns the number of sectors (0 = nothing left).
static uint32_t fill_block(engine *e, int b)
{
	cdaudio *c = e->c;
	uint32_t want = e->end > e->next ? e->end - e->next : 0, n = 0;
	int16_t *dst = e->use_ahi ? e->pcm[b] : e->pcm[0];
	if (want > BLOCK_SECTORS)
		want = BLOCK_SECTORS;
	while (n < want) {
		cdimg_run run;
		cdimg_plan(c->img, e->next + n, want - n, &run);
		if (run.kind == CDRUN_END || run.kind == CDRUN_DATA) {
			e->end = e->next + n;		// the audio ends here
			break;
		}
		int16_t *d = dst + (size_t)n * CDIMG_SECTOR_FRAMES * 2;
		if (run.kind == CDRUN_SILENCE || !read_run(c, e, &run))
			memset(d, 0, (size_t)run.sectors * CDIMG_SECTOR_BYTES);
		else
			cdimg_sector_to_s16(e->raw, d, run.sectors * CDIMG_SECTOR_FRAMES, run.big_endian);
		n += run.sectors;
	}
	if (n == 0)
		return 0;
	if (e->use_ahi) {
		ObtainSemaphore(&c->sem);
		uint32_t vl = c->vol_l, vr = c->vol_r;
		ReleaseSemaphore(&c->sem);
		cdimg_scale_s16(dst, n * CDIMG_SECTOR_FRAMES, vl, vr);
	}
	e->blk_lba[b] = e->next;
	e->blk_n[b] = n;
	e->next += n;
	return n;
}

static void submit_block(engine *e, int b, uint32_t sectors)
{
	if (e->use_ahi)
		ahi_submit(e, b, sectors);
	else {
		cdaudio *c = e->c;
		ObtainSemaphore(&c->sem);
		uint32_t vl = c->vol_l, vr = c->vol_r;
		ReleaseSemaphore(&c->sem);
		paula_submit(e, b, sectors, vl, vr);
	}
	e->outstanding[b] = true;
}

static void stop_output(engine *e)
{
	if (!e->open)
		return;
	for (int b = 0; b < 2; b++) {
		if (!e->outstanding[b])
			continue;
		if (e->use_ahi) {
			if (!e->pdone[b][0]) {
				AbortIO((struct IORequest *)e->areq[b]);
				WaitIO((struct IORequest *)e->areq[b]);
			}
		} else
			for (int ch = 0; ch < 2; ch++)
				if (!e->pdone[b][ch]) {
					AbortIO((struct IORequest *)e->pio[ch][b]);
					WaitIO((struct IORequest *)e->pio[ch][b]);
				}
		e->outstanding[b] = false;
	}
	if (e->use_ahi)
		ahi_close(e);
	else
		paula_close(e);
	e->open = false;
}

static bool start_output(engine *e, uint32_t from, uint32_t end)
{
	cdaudio *c = e->c;
	if (!e->port)
		return false;
	e->next = from;
	e->end = end;
	e->outstanding[0] = e->outstanding[1] = false;
	e->play_b = 0;
	e->last_req = NULL;
	memset(e->pdone, 0, sizeof(e->pdone));
	if (!(e->use_ahi ? ahi_open(e) : paula_open(e))) {
		if (e->use_ahi)
			ahi_close(e);
		else
			paula_close(e);
		return false;
	}
	e->open = true;

	if (!e->use_ahi)
		paula_ctl_cmd(e, CMD_STOP);		// queue both blocks, then start the channels together
	int queued = 0;
	for (int b = 0; b < 2; b++) {
		uint32_t n = fill_block(e, b);
		if (n == 0)
			break;
		submit_block(e, b, n);
		queued++;
	}
	if (!e->use_ahi)
		paula_ctl_cmd(e, CMD_START);
	ObtainSemaphore(&c->sem);
	c->pos = from;
	ReleaseSemaphore(&c->sem);
	if (queued == 0) {
		stop_output(e);
		return true;			// empty range: nothing to play, caller sees `open` false
	}
	return true;
}

// Called when the player has a message waiting: returns true when playback ran out
static bool service(engine *e)
{
	cdaudio *c = e->c;
	struct Message *m;
	while ((m = GetMsg(e->port)) != NULL) {
		if (e->use_ahi) {
			for (int b = 0; b < 2; b++)
				if ((struct Message *)e->areq[b] == m)
					e->pdone[b][0] = true;
			continue;
		}
		for (int ch = 0; ch < 2; ch++)
			for (int b = 0; b < 2; b++)
				if ((struct Message *)e->pio[ch][b] == m)
					e->pdone[b][ch] = true;
	}
	for (int i = 0; i < 2; i++) {
		int b = e->play_b;
		if (!e->outstanding[b])
			break;
		bool done = e->use_ahi ? e->pdone[b][0] : (e->pdone[b][0] && e->pdone[b][1]);
		if (!done)
			break;
		e->outstanding[b] = false;
		int o = b ^ 1;
		ObtainSemaphore(&c->sem);
		c->pos = e->outstanding[o] ? e->blk_lba[o] : e->blk_lba[b] + e->blk_n[b];
		ReleaseSemaphore(&c->sem);
		uint32_t n = fill_block(e, b);
		if (n)
			submit_block(e, b, n);
		e->play_b = o;
	}
	return !e->outstanding[0] && !e->outstanding[1];
}

// Command queue -> actions
static void engine_main(void)
{
	cdaudio *c = g_startup;
	engine e;
	memset(&e, 0, sizeof(e));
	e.c = c;
	e.use_ahi = c->use_ahi;
	e.port = CreateMsgPort();
	e.raw = (uint8_t *)AllocVec(BLOCK_SECTORS * CDIMG_SECTOR_BYTES, MEMF_PUBLIC);
	e.pcm[0] = (int16_t *)AllocVec(BLOCK_FRAMES * 4, MEMF_PUBLIC | MEMF_CLEAR);
	e.pcm[1] = (int16_t *)AllocVec(BLOCK_FRAMES * 4, MEMF_PUBLIC | MEMF_CLEAR);
	bool ready = e.port && e.raw && e.pcm[0] && e.pcm[1];
	c->started = true;

	bool quit = !ready, want_out = false;
	uint32_t from = 0, end = 0;
	bool restart = false;
	while (!quit) {
		ULONG mask = SIGBREAKF_CTRL_F | (1UL << e.port->mp_SigBit);
		Wait(mask);

		// Commands, in order
		ObtainSemaphore(&c->sem);
		for (int i = 0; i < c->qn; i++) {
			switch (c->q[i].cmd) {
				case C_PLAY:
					from = c->q[i].a;
					end = c->end;
					want_out = true;
					restart = true;
					break;
				case C_PAUSE:
					want_out = false;
					break;
				case C_RESUME:
					from = c->pos;
					end = c->end;
					want_out = true;
					restart = true;
					break;
				case C_STOP:
					want_out = false;
					break;
				case C_END:
					end = c->end;
					e.end = end;
					break;
				case C_QUIT:
					quit = true;
					want_out = false;
					break;
			}
		}
		c->qn = 0;
		ReleaseSemaphore(&c->sem);

		if (e.open && (restart || !want_out))
			stop_output(&e);
		if (want_out && !e.open && !quit) {
			if (!start_output(&e, from, end)) {
				ObtainSemaphore(&c->sem);
				c->status = 0x14;
				ReleaseSemaphore(&c->sem);
				want_out = false;
			} else if (!e.open) {		// empty: completed at once
				set_status_if(c, 0x11, 0x13);
				want_out = false;
			}
			restart = false;
		}
		restart = false;

		if (e.open && service(&e)) {
			// Everything played
			ObtainSemaphore(&c->sem);
			c->pos = e.end;
			if (c->status == 0x11)
				c->status = 0x13;
			ReleaseSemaphore(&c->sem);
			stop_output(&e);
			want_out = false;
		}
	}

	stop_output(&e);
	if (e.port)
		DeleteMsgPort(e.port);
	if (e.raw)
		FreeVec(e.raw);
	if (e.pcm[0])
		FreeVec(e.pcm[0]);
	if (e.pcm[1])
		FreeVec(e.pcm[1]);
	Forbid();			// the process ends with the flag set; nothing may run in between
	c->finished = true;
}

/* ------------------------------------------------------------------ API */

cdaudio *cdaudio_create(const cdimg *img, afile *const *files, struct SignalSemaphore *file_lock, bool use_ahi)
{
	if (!img || img->naudio == 0)
		return NULL;
	cdaudio *c = (cdaudio *)AllocVec(sizeof(cdaudio), MEMF_PUBLIC | MEMF_CLEAR);
	if (!c)
		return NULL;
	c->img = img;
	c->files = files;
	c->file_lock = file_lock;
	c->use_ahi = use_ahi;
	c->status = 0x15;
	c->vol_l = c->vol_r = 255;
	InitSemaphore(&c->sem);
	return c;
}

static bool ensure_started(cdaudio *c)
{
	if (c->proc)
		return !c->finished;
	g_startup = c;
	c->started = c->finished = false;
	c->proc = CreateNewProcTags(NP_Entry, (ULONG)engine_main, NP_Name, (ULONG)"Amitosh CD audio",
				    NP_StackSize, 16384, NP_Priority, 5, TAG_DONE);
	if (!c->proc)
		return false;
	for (int i = 0; i < 100 && !c->started; i++)
		Delay(1);
	return c->started;
}

static void post(cdaudio *c, int cmd, uint32_t a)
{
	// caller holds c->sem
	if (c->qn == MAXQ) {
		memmove(&c->q[0], &c->q[1], sizeof(c->q[0]) * (MAXQ - 1));
		c->qn--;
	}
	c->q[c->qn].cmd = cmd;
	c->q[c->qn].a = a;
	c->qn++;
}

static void wake(cdaudio *c)
{
	if (c->proc && !c->finished)
		Signal(&c->proc->pr_Task, SIGBREAKF_CTRL_F);
}

void cdaudio_destroy(cdaudio *c)
{
	if (!c)
		return;
	if (c->proc) {
		ObtainSemaphore(&c->sem);
		post(c, C_QUIT, 0);
		ReleaseSemaphore(&c->sem);
		wake(c);
		for (int i = 0; i < 500 && !c->finished; i++)
			Delay(1);
		Delay(2);		// the process leaves right after setting the flag
	}
	FreeVec(c);
}

bool cdaudio_play(cdaudio *c, uint32_t start, uint32_t end)
{
	if (!c)
		return false;
	int t = cdimg_track_at(c->img, start);
	if (t < 0 || !c->img->tracks[t].is_audio)
		return false;
	if (end > c->img->leadout)
		end = c->img->leadout;
	if (!ensure_started(c))
		return false;
	ObtainSemaphore(&c->sem);
	c->pos = start;
	c->end = end;
	c->status = end > start ? 0x11 : 0x13;
	post(c, C_PLAY, start);
	ReleaseSemaphore(&c->sem);
	wake(c);
	return true;
}

void cdaudio_set_end(cdaudio *c, uint32_t end)
{
	if (!c)
		return;
	if (end > c->img->leadout)
		end = c->img->leadout;
	ObtainSemaphore(&c->sem);
	c->end = end;
	if (c->proc && c->status == 0x11)
		post(c, C_END, end);
	ReleaseSemaphore(&c->sem);
	wake(c);
}

bool cdaudio_pause(cdaudio *c)
{
	bool ok = false;
	if (!c)
		return false;
	ObtainSemaphore(&c->sem);
	if (c->status == 0x11) {
		c->status = 0x12;
		post(c, C_PAUSE, 0);
		ok = true;
	}
	ReleaseSemaphore(&c->sem);
	if (ok)
		wake(c);
	return ok;
}

bool cdaudio_resume(cdaudio *c)
{
	bool ok = false;
	if (!c)
		return false;
	ObtainSemaphore(&c->sem);
	if (c->status == 0x12) {
		c->status = 0x11;
		post(c, C_RESUME, 0);
		ok = true;
	}
	ReleaseSemaphore(&c->sem);
	if (ok)
		wake(c);
	return ok;
}

void cdaudio_stop(cdaudio *c)
{
	if (!c)
		return;
	ObtainSemaphore(&c->sem);
	if (c->status == 0x11 || c->status == 0x12) {
		c->status = 0x15;
		post(c, C_STOP, 0);
	}
	ReleaseSemaphore(&c->sem);
	wake(c);
}

void cdaudio_set_volume(cdaudio *c, uint8_t left, uint8_t right)
{
	if (!c)
		return;
	ObtainSemaphore(&c->sem);
	c->vol_l = left;
	c->vol_r = right;
	ReleaseSemaphore(&c->sem);
}

void cdaudio_get_volume(const cdaudio *c, uint8_t *left, uint8_t *right)
{
	if (!c)
		return;
	*left = (uint8_t)c->vol_l;
	*right = (uint8_t)c->vol_r;
}

void cdaudio_subq(cdaudio *c, uint8_t *out)
{
	ObtainSemaphore(&c->sem);
	int status = c->status;
	uint32_t pos = status == 0x13 ? c->end : c->pos;
	ReleaseSemaphore(&c->sem);
	cdimg_subq(c->img, pos, status, out);
}
