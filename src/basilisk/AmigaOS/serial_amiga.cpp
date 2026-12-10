/*
 *  serial_amiga.cpp - Serial device driver, AmigaOS specific stuff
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
#include <exec/errors.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <devices/serial.h>
#include <devices/parallel.h>
#include <devices/timer.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/timer.h>
#include <clib/alib_protos.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "macos_util.h"
#include "prefs.h"
#include "serial.h"
#include "serial_defs.h"
#include "serial_logic.h"

#define DEBUG 0
#include "debug.h"

#define MONITOR 0

extern "C" void hlog(const char *, ...);	// kprintf.c: DOS context (the serial process)
extern "C" void mlog(const char *, ...);	// kprintf.c: no DOS, for the emulation task in an EmulOp


// These messages are sent to the serial process
const uint32 MSG_QUERY = 'qery';			// Query port status, return status in control_io
const uint32 MSG_SET_PARAMS = 'setp';		// Set serial parameters (parameters in control_io)
const uint32 MSG_SET_PAR_PARAMS = 'pstp';	// Set parallel parameters (parameters in control_io)
const uint32 MSG_KILL_IO = 'kill';			// Kill pending I/O requests
const uint32 MSG_BREAK = 'brek';			// Send break
const uint32 MSG_RESET = 'rset';			// Reset channel
const uint32 MSG_PRIME_IN = 'prin';			// Data input
const uint32 MSG_PRIME_OUT = 'pout';		// Data output

struct SerMessage : public Message {
	uint32 what;
	uint32 pb;
};

class ASERDPort;

// State of the serial process, as the emulation task sees it
enum {
	SER_STARTING,		// opening the device
	SER_RUNNING,		// device open, main loop
	SER_FAILED			// could not open; ends by itself
};

// Shared by the emulation task and one serial process (AllocVec, MEMF_CLEAR).
// Whoever finishes last frees it (ser_handoff, under Forbid). Once the emulation
// task has given up on the process, obj is NULL and reply_port ignores replies:
// the process then touches nothing outside this block and its own resources.
struct SerCtx {
	ASERDPort *volatile obj;		// port object, NULL once abandoned
	struct Task *parent;			// emulation task
	ULONG sigmask;					// its serial signal
	char dev_name[256];
	ULONG dev_unit;
	bool is_parallel;
	struct MsgPort reply_port;		// commands are replied here (signal: sigmask)
	SerMessage msg;					// the one command in flight
	struct MsgPort *proc_port;		// set by the process
	struct IOExtSer *control_io;	// set by the process
	volatile UBYTE state;			// SER_*
	volatile BYTE open_error;		// OpenDevice() result when SER_FAILED
	struct ser_handoff handoff;
};


// Driver private variables
class ASERDPort : public SERDPort {
public:
	ASERDPort(const char *dev)
	{
		device_name = dev;
		if (dev && dev[0] == '*') {
			is_parallel = true;
			device_name++;
		} else
			is_parallel = false;
		control_io = NULL;
		serial_proc = NULL;
		ctx = NULL;
		wedged = false;
	}

	virtual ~ASERDPort()
	{
	}

	virtual int16 open(uint16 config);
	virtual int16 prime_in(uint32 pb, uint32 dce);
	virtual int16 prime_out(uint32 pb, uint32 dce);
	virtual int16 control(uint32 pb, uint32 dce, uint16 code);
	virtual int16 status(uint32 pb, uint32 dce, uint16 code);
	virtual int16 close(void);

private:
	bool configure(uint16 config);
	void set_handshake(uint32 s, bool with_dtr);
	bool send_to_proc(uint32 what, uint32 pb = 0);
	bool query(void);
	bool set_params(void);
	bool set_par_params(void);
	void conv_error(struct IOExtSer *io, uint32 dt);
	bool abandon(SerCtx *c, const char *why);
	static void serial_func(void);

	const char *device_name;			// Device name
	bool is_parallel;					// Flag: Port is parallel
	IOExtSer *control_io;				// IORequest for setting serial port characteristics etc. (owned by the process)

	struct Process *serial_proc;		// Serial device handler process
	SerCtx *ctx;						// Shared with it; NULL = no process
	bool wedged;						// Process stopped answering: no more commands until close

	uint8 err_mask;						// shkErrs
};


// Global variables
static SerCtx *proc_arg;					// Argument to process (read by it before anything else)
extern struct Task *MainTask;				// Pointer to main task (from main_amiga.cpp)
extern struct Device *TimerBase;			// main_amiga.cpp, for ReadEClock()

static BYTE ser_sig = -1;					// Signal of the emulation task for everything here (not SIGF_SINGLE)
static ULONG ser_mask = 0;
static struct MsgPort timer_port;			// Bounded waits; signals ser_sig
static struct timerequest timer_req;
static bool timer_ok = false;
static volatile int ser_abandoned = 0;		// Processes we stopped waiting for that still run (changed under Forbid)
extern void KeepCodeResident(const char *why);	// main_amiga.cpp
extern "C" void hlog(const char *, ...);	// kprintf.c: DOS-safe context only


/*
 *  Bounded waits of the emulation task (it must never sleep for ever in an EmulOp)
 */

static int timer_sleep(void *)
{
	if (CheckIO((struct IORequest *)&timer_req))	// sent by wait_ms(), so CheckIO() is valid here
		return 0;
	Wait(ser_mask);
	return 1;
}

// true = done(arg) became true, false = ms passed first
static bool wait_ms(int (*done)(void *), void *arg, ULONG ms)
{
	if (done(arg))
		return true;
	if (!timer_ok) {					// no timer.device: as before, unbounded
		while (!done(arg))
			Wait(ser_mask);
		return true;
	}
	timer_req.tr_node.io_Command = TR_ADDREQUEST;
	timer_req.tr_time.tv_secs = ms / 1000;
	timer_req.tr_time.tv_micro = (ms % 1000) * 1000;
	timer_req.tr_node.io_Message.mn_Node.ln_Type = NT_MESSAGE;	// the device sets it too; CheckIO() relies on it
	SendIO((struct IORequest *)&timer_req);
	int ok = ser_wait_bounded(done, arg, timer_sleep, NULL);
	if (!CheckIO((struct IORequest *)&timer_req))
		AbortIO((struct IORequest *)&timer_req);
	WaitIO((struct IORequest *)&timer_req);
	return ok != 0;
}

static int ctx_settled(void *p) { return ((SerCtx *)p)->state != SER_STARTING; }
static int ctx_ended(void *p) { return ((SerCtx *)p)->handoff.ended; }
static int ctx_replied(void *p) { return !IsListEmpty(&((SerCtx *)p)->reply_port.mp_MsgList); }

// Milliseconds on the E clock, for the log
static ULONG now_ms(void)
{
	if (TimerBase == NULL)
		return 0;
	struct EClockVal ev;
	ULONG freq = ReadEClock(&ev);
	if (freq == 0)
		return 0;
	uint64 t = ((uint64)ev.ev_hi << 32) | ev.ev_lo;
	return (ULONG)(t * 1000 / freq);
}


/*
 *  Initialization
 */

void SerialInit(void)
{
	// Signal and timer for the bounded waits (this is the emulation task)
	ser_sig = AllocSignal(-1);
	if (ser_sig >= 0) {
		ser_mask = 1UL << ser_sig;
		memset(&timer_port, 0, sizeof(timer_port));
		timer_port.mp_Node.ln_Type = NT_MSGPORT;
		timer_port.mp_Flags = PA_SIGNAL;
		timer_port.mp_SigBit = ser_sig;
		timer_port.mp_SigTask = FindTask(NULL);
		NewList(&timer_port.mp_MsgList);
		memset(&timer_req, 0, sizeof(timer_req));
		timer_req.tr_node.io_Message.mn_ReplyPort = &timer_port;
		timer_req.tr_node.io_Message.mn_Length = sizeof(timer_req);
		timer_ok = OpenDevice((UBYTE *)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)&timer_req, 0) == 0;
	}
	if (!timer_ok)
		mlog("WARNING serial: no %s for bounded waits (signal %ld)", ser_sig >= 0 ? "timer.device" : "signal", (long)ser_sig);

	// Read serial preferences and create structs for both ports
	the_serd_port[0] = new ASERDPort(PrefsFindString("seriala"));
	the_serd_port[1] = new ASERDPort(PrefsFindString("serialb"));
}


/*
 *  Deinitialization
 */

void SerialExit(void)
{
	// A port the Mac left open still has its process: stop it (bounded) before the object goes
	for (int i = 0; i < 2; i++) {
		ASERDPort *p = (ASERDPort *)the_serd_port[i];
		if (p) {
			p->close();
			delete p;
			the_serd_port[i] = NULL;
		}
	}

	// A process we gave up on still runs our code. Give it a little longer; if it is
	// still there, the code must stay in memory after we return (KeepCodeResident).
	if (ser_abandoned > 0) {
		ULONG waited = 0;
		hlog("QUIT serial: %ld abandoned serial process(es) still running, waiting up to %ld ms",
			(long)ser_abandoned, (long)SER_QUIT_WAIT_MS);
		while (ser_quit_wait_more(ser_abandoned, waited)) {
			Delay(SER_QUIT_POLL_MS / 20);
			waited += SER_QUIT_POLL_MS;
		}
		if (ser_abandoned > 0)
			KeepCodeResident("serial process still running after the quit wait");
		else
			hlog("QUIT serial: abandoned serial process ended after %ld ms", (long)waited);
	}
	if (timer_ok) {
		CloseDevice((struct IORequest *)&timer_req);
		timer_ok = false;
	}
	// ser_sig stays allocated: an abandoned serial process may still signal it
}


/*
 *  Stop waiting for a serial process that does not answer. It finishes on its own
 *  and frees the context then; nothing it still uses is freed here.
 *  Returns true if it had ended after all (context freed here).
 */

bool ASERDPort::abandon(SerCtx *c, const char *why)
{
	bool gone;
	Forbid();
	gone = ser_handoff_give_up(&c->handoff) != 0;
	if (!gone) {
		ser_abandoned++;						// the process counts it down when it ends
		c->obj = NULL;
		c->reply_port.mp_Flags = PA_IGNORE;		// a late reply must not signal us
		Signal(&serial_proc->pr_Task, SIGBREAKF_CTRL_C);
	}
	Permit();
	if (gone)
		FreeVec(c);
	else
		mlog("WARNING serial %s/%ld: %s, process left to finish on its own", c->dev_name, (long)c->dev_unit, why);
	serial_proc = NULL;
	return gone;
}


/*
 *  Open serial port
 */

int16 ASERDPort::open(uint16 config)
{
	// Don't open NULL name devices
	if (device_name == NULL)
		return openErr;
	if (ser_sig < 0) {
		mlog("WARNING serial open %s: no free signal", device_name);
		return openErr;
	}

	// Init variables
	err_mask = 0;
	wedged = false;
	ULONG t0 = now_ms();

	SerCtx *c = (SerCtx *)AllocVec(sizeof(SerCtx), MEMF_PUBLIC | MEMF_CLEAR);
	if (c == NULL) {
		mlog("WARNING serial open %s: out of memory", device_name);
		return openErr;
	}
	if (sscanf(device_name, "%255[^/]/%ld", c->dev_name, &c->dev_unit) < 2) {
		mlog("WARNING serial open %s: name is not device/unit", device_name);
		FreeVec(c);
		return openErr;
	}
	c->obj = this;
	c->is_parallel = is_parallel;
	c->parent = FindTask(NULL);
	c->sigmask = ser_mask;
	c->reply_port.mp_Node.ln_Type = NT_MSGPORT;
	c->reply_port.mp_Flags = PA_SIGNAL;
	c->reply_port.mp_SigBit = ser_sig;
	c->reply_port.mp_SigTask = c->parent;
	NewList(&c->reply_port.mp_MsgList);
	c->state = SER_STARTING;

	// Start process
	proc_arg = c;
	serial_proc = CreateNewProcTags(
		NP_Entry, (ULONG)serial_func,
		NP_Name, (ULONG)"Basilisk II Serial Task",
		NP_Priority, 1,
		TAG_END	
	);
	if (serial_proc == NULL) {
		mlog("WARNING serial open %s/%ld: cannot start the process", c->dev_name, (long)c->dev_unit);
		FreeVec(c);
		return openErr;
	}

	// Wait for the process to open the device
	if (!wait_ms(ctx_settled, c, SER_OPEN_TIMEOUT_MS)) {
		abandon(c, "OpenDevice() did not return within 5 s");
		return openErr;
	}

	// Initialization error? Then bail out
	if (c->state == SER_FAILED) {
		long err = c->open_error;
		mlog("SERIAL open %s/%ld: failed, error %ld, %ld ms", c->dev_name, (long)c->dev_unit, err, (long)(now_ms() - t0));
		if (wait_ms(ctx_ended, c, SER_CLOSE_TIMEOUT_MS)) {
			FreeVec(c);
			serial_proc = NULL;
		} else
			abandon(c, "did not end after the failed open");
		return openErr;
	}

	ctx = c;
	control_io = c->control_io;
	mlog("SERIAL open %s/%ld: ok, %ld ms", c->dev_name, (long)c->dev_unit, (long)(now_ms() - t0));

	// Configure port
	configure(config);
	return noErr;
}


/*
 *  Read data from port
 */

int16 ASERDPort::prime_in(uint32 pb, uint32 dce)
{
	// Send input command to serial process
	D(bug("primein\n"));
	if (wedged)
		return readErr;
	read_done = false;
	read_pending = true;
	WriteMacInt32(input_dt + serdtDCE, dce);
	send_to_proc(MSG_PRIME_IN, pb);
	return 1;	// Command in progress
}


/*
 *  Write data to port
 */

int16 ASERDPort::prime_out(uint32 pb, uint32 dce)
{
	// Send output command to serial process
	D(bug("primeout\n"));
	if (wedged)
		return writErr;
	write_done = false;
	write_pending = true;
	WriteMacInt32(output_dt + serdtDCE, dce);
	send_to_proc(MSG_PRIME_OUT, pb);
	return 1;	// Command in progress
}


/*
 *	Control calls
 */

int16 ASERDPort::control(uint32 pb, uint32 dce, uint16 code)
{
	D(bug("control(%ld)\n", (uint32)code));
	if (wedged) {						// the process holds control_io and does not answer
		if (code == 1)
			read_pending = write_pending = false;
		return code == 1 ? noErr : controlErr;
	}
	switch (code) {
		case 1:			// KillIO
			send_to_proc(MSG_KILL_IO);
			return noErr;

		case kSERDConfiguration:
			if (configure(ReadMacInt16(pb + csParam)))
				return noErr;
			else
				return paramErr;

		case kSERDInputBuffer: {
			if (is_parallel)
				return noErr;
			int buf = ReadMacInt16(pb + csParam + 4) & 0xffffffc0;
			if (buf < 1024)	// 1k minimum
				buf = 1024;
			D(bug(" buffer size is now %08lx\n", buf));
			control_io->io_RBufLen = buf;
			return set_params() ? noErr : paramErr;
		}

		case kSERDSerHShake:
			set_handshake(pb + csParam, false);
			return noErr;

		case kSERDSetBreak:
			if (!is_parallel)
				send_to_proc(MSG_BREAK);
			return noErr;

		case kSERDClearBreak:
			return noErr;

		case kSERDBaudRate:
			if (is_parallel)
				return noErr;
			control_io->io_Baud = ReadMacInt16(pb + csParam);
			D(bug(" baud rate %ld\n", control_io->io_Baud));
			return set_params() ? noErr : paramErr;

		case kSERDHandshake:
		case kSERDHandshakeRS232:
			set_handshake(pb + csParam, true);
			return noErr;

		case kSERDClockMIDI:
			if (is_parallel)
				return noErr;
			control_io->io_Baud = 31250;
			control_io->io_SerFlags = SERF_XDISABLED | SERF_SHARED;
			control_io->io_StopBits = 1;
			control_io->io_ReadLen = control_io->io_WriteLen = 8;
			return set_params() ? noErr : paramErr;

		case kSERDMiscOptions:
		case kSERDAssertDTR:
		case kSERDNegateDTR:
		case kSERDSetPEChar:
		case kSERDSetPEAltChar:
		case kSERDAssertRTS:
		case kSERDNegateRTS:
			return noErr;	// Not supported under AmigaOS

		case kSERD115KBaud:
			if (is_parallel)
				return noErr;
			control_io->io_Baud = 115200;
			return set_params() ? noErr : paramErr;

		case kSERD230KBaud:
		case kSERDSetHighSpeed:
			if (is_parallel)
				return noErr;
			control_io->io_Baud = 230400;
			return set_params() ? noErr : paramErr;

		case kSERDResetChannel:
			send_to_proc(MSG_RESET);
			return noErr;

		default:
			printf("WARNING: SerialControl(): unimplemented control code %d\n", code);
			return controlErr;
	}
}


/*
 *	Status calls
 */

int16 ASERDPort::status(uint32 pb, uint32 dce, uint16 code)
{
	D(bug("status(%ld)\n", (uint32)code));
	if (wedged && code != kSERDStatus && code != kSERDInputCount)
		return statusErr;
	switch (code) {
		case kSERDInputCount:
			WriteMacInt32(pb + csParam, 0);
			if (!is_parallel && !wedged) {
				if (!query())
					return noErr;
				D(bug("status(2) successful, returning %08lx\n", control_io->IOSer.io_Actual));
				WriteMacInt32(pb + csParam, control_io->IOSer.io_Actual);
			}
			return noErr;

		case kSERDStatus: {
			uint32 p = pb + csParam;
			WriteMacInt8(p + staCumErrs, cum_errors);
			cum_errors = 0;
			WriteMacInt8(p + staRdPend, read_pending);
			WriteMacInt8(p + staWrPend, write_pending);
			if (is_parallel || wedged) {
				WriteMacInt8(p + staXOffSent, 0);
				WriteMacInt8(p + staXOffHold, 0);
				WriteMacInt8(p + staCtsHold, 0);
				WriteMacInt8(p + staDsrHold, 0);
				WriteMacInt8(p + staModemStatus, dsrEvent | dcdEvent | ctsEvent);
			} else {
				query();
				WriteMacInt8(p + staXOffSent,
					(control_io->io_Status & IO_STATF_XOFFREAD ? xOffWasSent : 0)
					| (control_io->io_Status & (1 << 6) ? dtrNegated : 0));		// RTS
				WriteMacInt8(p + staXOffHold, control_io->io_Status & IO_STATF_XOFFWRITE);
				WriteMacInt8(p + staCtsHold, control_io->io_Status & (1 << 4));	// CTS
				WriteMacInt8(p + staDsrHold, control_io->io_Status & (1 << 3));	// DSR
				WriteMacInt8(p + staModemStatus,
					(control_io->io_Status & (1 << 3) ? 0 : dsrEvent)
					| (control_io->io_Status & (1 << 2) ? riEvent : 0)
					| (control_io->io_Status & (1 << 5) ? 0 : dcdEvent)
					| (control_io->io_Status & (1 << 4) ? 0 : ctsEvent)
					| (control_io->io_Status & IO_STATF_READBREAK ? breakEvent : 0));
			}
			return noErr;
		}

		default:
			printf("WARNING: SerialStatus(): unimplemented status code %d\n", code);
			return statusErr;
	}
}


/*
 *	Close serial port
 */

int16 ASERDPort::close()
{
	// Stop process: CTRL_C, then wait at most SER_CLOSE_TIMEOUT_MS for it to end
	SerCtx *c = ctx;
	if (c) {
		ULONG t0 = now_ms();
		ctx = NULL;
		control_io = NULL;
		Signal(&serial_proc->pr_Task, SIGBREAKF_CTRL_C);
		if (wait_ms(ctx_ended, c, SER_CLOSE_TIMEOUT_MS)) {
			mlog("SERIAL close %s/%ld: ok, %ld ms", c->dev_name, (long)c->dev_unit, (long)(now_ms() - t0));
			FreeVec(c);
			serial_proc = NULL;
		} else
			abandon(c, "process did not end within 2 s of the close");
	}
	wedged = false;
	return noErr;
}


/*
 *  Configure serial port with MacOS config word
 */

bool ASERDPort::configure(uint16 config)
{
	D(bug(" configure %04lx\n", (uint32)config));
	if (is_parallel)
		return true;

	// Set number of stop bits
	switch (config & 0xc000) {
		case stop10:
			control_io->io_StopBits = 1;
			break;
		case stop20:
			control_io->io_StopBits = 2;
			break;
		default:
			return false;
	}

	// Set parity mode
	switch (config & 0x3000) {
		case noParity:
			control_io->io_SerFlags &= ~SERF_PARTY_ON;
			break;
		case oddParity:
			control_io->io_SerFlags |= SERF_PARTY_ON | SERF_PARTY_ODD;
			break;
		case evenParity:
			control_io->io_SerFlags |= SERF_PARTY_ON;
			control_io->io_SerFlags &= ~SERF_PARTY_ODD;
			break;
		default:
			return false;
	}

	// Set number of data bits
	switch (config & 0x0c00) {
		case data5:
			control_io->io_ReadLen = control_io->io_WriteLen = 5;
			break;
		case data6:
			control_io->io_ReadLen = control_io->io_WriteLen = 6;
			break;
		case data7:
			control_io->io_ReadLen = control_io->io_WriteLen = 7;
			break;
		case data8:
			control_io->io_ReadLen = control_io->io_WriteLen = 8;
			break;
	}

	// Set baud rate
	control_io->io_Baud = 115200 / ((config & 0x03ff) + 2);
	return set_params();
}


/*
 *  Set serial handshaking
 */

void ASERDPort::set_handshake(uint32 s, bool with_dtr)
{
	D(bug(" set_handshake %02lx %02lx %02lx %02lx %02lx %02lx %02lx %02lx\n",
		(unsigned long)ReadMacInt8(s + 0), (unsigned long)ReadMacInt8(s + 1), (unsigned long)ReadMacInt8(s + 2), (unsigned long)ReadMacInt8(s + 3),
		(unsigned long)ReadMacInt8(s + 4), (unsigned long)ReadMacInt8(s + 5), (unsigned long)ReadMacInt8(s + 6), (unsigned long)ReadMacInt8(s + 7)));

	err_mask = ReadMacInt8(s + shkErrs);

	if (is_parallel) {

		// Parallel handshake
		if (with_dtr) {
			if (ReadMacInt8(s + shkFCTS) || ReadMacInt8(s + shkFDTR))
				((IOExtPar *)control_io)->io_ParFlags |= PARF_ACKMODE;
			else
				((IOExtPar *)control_io)->io_ParFlags &= ~PARF_ACKMODE;
		} else {
			if (ReadMacInt8(s + shkFCTS))
				((IOExtPar *)control_io)->io_ParFlags |= PARF_ACKMODE;
			else
				((IOExtPar *)control_io)->io_ParFlags &= ~PARF_ACKMODE;
		}
		set_par_params();

	} else {

		// Serial handshake
		if (ReadMacInt8(s + shkFXOn) || ReadMacInt8(s + shkFInX))
			control_io->io_SerFlags &= ~SERF_XDISABLED;
		else
			control_io->io_SerFlags |= SERF_XDISABLED;

		if (with_dtr) {
			if (ReadMacInt8(s + shkFCTS) || ReadMacInt8(s + shkFDTR))
				control_io->io_SerFlags |= SERF_7WIRE;
			else
				control_io->io_SerFlags &= ~SERF_7WIRE;
		} else {
			if (ReadMacInt8(s + shkFCTS))
				control_io->io_SerFlags |= SERF_7WIRE;
			else
				control_io->io_SerFlags &= ~SERF_7WIRE;
		}
		control_io->io_CtlChar = ReadMacInt16(s + shkXOn) << 16;
		set_params();
	}
}


/*
 *  Send message to serial process
 */

bool ASERDPort::send_to_proc(uint32 what, uint32 pb)
{
	SerCtx *c = ctx;
	if (c == NULL || wedged)
		return false;
	D(bug("sending %08lx to serial_proc\n", what));
	SerMessage *msg = &c->msg;
	msg->mn_Node.ln_Type = NT_MESSAGE;
	msg->mn_ReplyPort = &c->reply_port;
	msg->mn_Length = sizeof(*msg);
	msg->what = what;
	msg->pb = pb;
	PutMsg(c->proc_port, msg);
	if (!wait_ms(ctx_replied, c, SER_SEND_TIMEOUT_MS)) {
		// The process is stuck in the device. The message stays in c (freed with it, by the process).
		wedged = true;
		mlog("WARNING serial %s/%ld: command %08lx not answered within 5 s, port unusable until closed",
			c->dev_name, (long)c->dev_unit, (long)what);
		return false;
	}
	GetMsg(&c->reply_port);
	D(bug(" sent\n"));
	return true;
}


/*
 *  Query serial port status
 */

bool ASERDPort::query(void)
{
	if (!send_to_proc(MSG_QUERY))
		return false;
	return control_io->IOSer.io_Error == 0;
}


/*
 *  Set serial parameters
 */

bool ASERDPort::set_params(void)
{
	if (wedged || control_io == NULL)
		return false;

	// Set/clear RadBoogie
	UBYTE flags = control_io->io_SerFlags;
	if (!(flags & SERF_PARTY_ON) && (flags & SERF_XDISABLED) && control_io->io_ReadLen == 8)
		control_io->io_SerFlags |= SERF_RAD_BOOGIE;
	else
		control_io->io_SerFlags &= ~SERF_RAD_BOOGIE;

	// Send message to serial process
	if (!send_to_proc(MSG_SET_PARAMS))
		return false;
	return control_io->IOSer.io_Error == 0;
}


/*
 *  Set parallel parameters
 */

bool ASERDPort::set_par_params(void)
{
	if (!send_to_proc(MSG_SET_PAR_PARAMS))
		return false;
	return control_io->IOSer.io_Error == 0;
}


/*
 *  Convert AmigaOS error code to MacOS error code, set serdtResult and cum_errors
 */

void ASERDPort::conv_error(struct IOExtSer *io, uint32 dt)
{
	int16 oserr;
	uint8 cum;

	BYTE err = io->IOSer.io_Error;
	if (err == 0 || err == IOERR_NOCMD) {
		oserr = 0;
		cum = 0;
	} else {
		if (is_parallel) {
			oserr = (err_mask & framingErr) ? rcvrErr : 0;
			cum = framingErr;
		} else {
			switch (io->IOSer.io_Error) {
				case SerErr_DetectedBreak:
					oserr = breakRecd;
					cum = breakErr;
					break;
				case SerErr_ParityErr:
					oserr = (err_mask & parityErr) ? rcvrErr : 0;
					cum = parityErr;
					break;
				case SerErr_BufOverflow:
					oserr = (err_mask & swOverrunErr) ? rcvrErr : 0;
					cum = swOverrunErr;
					break;
				case SerErr_LineErr:
					oserr = (err_mask & hwOverrunErr) ? rcvrErr : 0;
					cum = hwOverrunErr;
					break;
				default:
					oserr = (err_mask & framingErr) ? rcvrErr : 0;
					cum = framingErr;
					break;
			}
		}
	}

	WriteMacInt32(dt + serdtResult, oserr);
	cum_errors |= cum;
}


/*
 *  Process for communication with the serial.device
 */

// Take back requests that came back to io_port; true = none of ours is outstanding
static bool collect_io(struct MsgPort *io_port, struct IOExtSer *read_io, struct IOExtSer *write_io, struct ser_io_track *t)
{
	struct Message *m;
	while ((m = GetMsg(io_port)) != NULL) {
		if (m == (struct Message *)read_io)
			ser_io_back(t, 0);
		else if (m == (struct Message *)write_io)
			ser_io_back(t, 1);
	}
	return !ser_io_any(t);
}

// AbortIO() what is outstanding and wait at most SER_ABORT_TIMEOUT_MS for it.
// Only requests we sent are touched: WaitIO()/CheckIO() on a request that was
// never sent waits for ever on Kickstart 3.x (see serial_logic.h).
static bool abort_io(struct MsgPort *io_port, struct IOExtSer *read_io, struct IOExtSer *write_io, struct ser_io_track *t)
{
	if (t->write_out)
		AbortIO((struct IORequest *)write_io);
	if (t->read_out)
		AbortIO((struct IORequest *)read_io);
	for (ULONG ms = 0; ; ms += SER_ABORT_POLL_MS) {
		if (collect_io(io_port, read_io, write_io, t))
			return true;
		if (ms >= SER_ABORT_TIMEOUT_MS)
			return false;
		Delay(1);
	}
}

__saveds void ASERDPort::serial_func(void)
{
	SerCtx *ctx = proc_arg;
	struct MsgPort *proc_port = NULL, *io_port = NULL, *control_port = NULL;
	struct IOExtSer *read_io = NULL, *write_io = NULL, *control_io = NULL;
	uint8 orig_params[sizeof(struct IOExtSer)];
	bool opened = false, leak_io = false;
	ULONG io_mask = 0, proc_port_mask = 0;
	struct ser_io_track track = {0, 0};
	BYTE open_err = IOERR_OPENFAIL;
	ASERDPort *obj;

	// Create message port for communication with main task
	proc_port = CreateMsgPort();
	if (proc_port == NULL)
		goto quit;
	proc_port_mask = 1 << proc_port->mp_SigBit;

	// Create message ports for serial.device I/O
	io_port = CreateMsgPort();
	if (io_port == NULL)
		goto quit;
	io_mask = 1 << io_port->mp_SigBit;
	control_port = CreateMsgPort();
	if (control_port == NULL)
		goto quit;

	// Create IORequests
	read_io = (struct IOExtSer *)CreateIORequest(io_port, sizeof(struct IOExtSer));
	write_io = (struct IOExtSer *)CreateIORequest(io_port, sizeof(struct IOExtSer));
	control_io = (struct IOExtSer *)CreateIORequest(control_port, sizeof(struct IOExtSer));
	if (read_io == NULL || write_io == NULL || control_io == NULL)
		goto quit;

	// Open device
	if (ctx->is_parallel)
		((IOExtPar *)read_io)->io_ParFlags = PARF_SHARED;
	else
		read_io->io_SerFlags = SERF_SHARED | SERF_7WIRE;
	open_err = OpenDevice((UBYTE *)ctx->dev_name, ctx->dev_unit, (struct IORequest *)read_io, 0);
	if (open_err || read_io->IOSer.io_Device == NULL) {
		if (open_err == 0)
			open_err = IOERR_OPENFAIL;
		goto quit;
	}
	opened = true;

	// Copy IORequests
	memcpy(write_io, read_io, sizeof(struct IOExtSer));
	memcpy(control_io, read_io, sizeof(struct IOExtSer));

	// Attach control_io to control_port and set default values
	control_io->IOSer.io_Message.mn_ReplyPort = control_port;
	if (!ctx->is_parallel) {
		control_io->io_CtlChar = SER_DEFAULT_CTLCHAR;
		control_io->io_RBufLen = 64;
		control_io->io_ExtFlags = 0;
		control_io->io_Baud = 9600;
		control_io->io_BrkTime = 250000;
		control_io->io_ReadLen = control_io->io_WriteLen = 8;
		control_io->io_StopBits = 1;
		control_io->io_SerFlags = SERF_SHARED;
		control_io->IOSer.io_Command = SDCMD_SETPARAMS;
		DoIO((struct IORequest *)control_io);
		memcpy(orig_params, &(control_io->io_CtlChar), (uint8 *)&(control_io->io_Status) - (uint8 *)&(control_io->io_CtlChar));
	}

	// Initialization went well, inform main task
	ctx->proc_port = proc_port;
	ctx->control_io = control_io;
	Forbid();
	ctx->state = SER_RUNNING;
	Signal(ctx->parent, ctx->sigmask);
	Permit();

	// Main loop
	for (;;) {

		// Wait for I/O and messages (CTRL_C is used for quitting the task)
		ULONG sig = Wait(proc_port_mask | io_mask | SIGBREAKF_CTRL_C);

		// Main task wants to quit us
		if (sig & SIGBREAKF_CTRL_C)
			break;

		// Main task sent a command to us
		if (sig & proc_port_mask) {
			struct SerMessage *msg;
			while (msg = (SerMessage *)GetMsg(proc_port)) {
				D(bug("serial_proc received %08lx\n", msg->what));
				obj = ctx->obj;
				switch (msg->what) {
					case MSG_QUERY:
						control_io->IOSer.io_Command = SDCMD_QUERY;
						DoIO((struct IORequest *)control_io);
						D(bug(" query returned %08lx, actual %08lx\n", control_io->IOSer.io_Error, control_io->IOSer.io_Actual));
						break;

					case MSG_SET_PARAMS:
						// Only send SDCMD_SETPARAMS when configuration has changed
						if (memcmp(orig_params, &(control_io->io_CtlChar), (uint8 *)&(control_io->io_Status) - (uint8 *)&(control_io->io_CtlChar))) {
							memcpy(orig_params, &(control_io->io_CtlChar), (uint8 *)&(control_io->io_Status) - (uint8 *)&(control_io->io_CtlChar));
							memcpy(&(read_io->io_CtlChar), &(control_io->io_CtlChar), (uint8 *)&(control_io->io_Status) - (uint8 *)&(control_io->io_CtlChar));
							memcpy(&(write_io->io_CtlChar), &(control_io->io_CtlChar), (uint8 *)&(control_io->io_Status) - (uint8 *)&(control_io->io_CtlChar));
							control_io->IOSer.io_Command = SDCMD_SETPARAMS;
							D(bug(" params %08lx %08lx %08lx %08lx %08lx %08lx\n", control_io->io_CtlChar, control_io->io_RBufLen, control_io->io_ExtFlags, control_io->io_Baud, control_io->io_BrkTime, *(uint32 *)((uint8 *)control_io + 76)));
							DoIO((struct IORequest *)control_io);
							D(bug(" set_parms returned %08lx\n", control_io->IOSer.io_Error));
						}
						break;

					case MSG_SET_PAR_PARAMS:
						control_io->IOSer.io_Command = PDCMD_SETPARAMS;
						DoIO((struct IORequest *)control_io);
						D(bug(" set_par_parms returned %08lx\n", control_io->IOSer.io_Error));
						break;

					case MSG_BREAK:
						control_io->IOSer.io_Command = SDCMD_BREAK;
						DoIO((struct IORequest *)control_io);
						D(bug(" break returned %08lx\n", control_io->IOSer.io_Error));
						break;

					case MSG_RESET:
						control_io->IOSer.io_Command = CMD_RESET;
						DoIO((struct IORequest *)control_io);
						D(bug(" reset returned %08lx\n", control_io->IOSer.io_Error));
						break;

					case MSG_KILL_IO:
						if (!abort_io(io_port, read_io, write_io, &track))
							hlog("WARNING serial %s/%ld: KillIO, an aborted request did not come back within 1 s", ctx->dev_name, (long)ctx->dev_unit);
						if (obj) {
							obj->read_pending = obj->write_pending = false;
							obj->read_done = obj->write_done = false;
						}
						break;

					case MSG_PRIME_IN:
						if (track.read_out || obj == NULL) {		// still at the device after a failed KillIO
							if (obj) {
								WriteMacInt32(msg->pb + ioActCount, 0);
								WriteMacInt32(obj->input_dt + serdtResult, (uint32)(int32)readErr);
								obj->read_done = true;
								SetInterruptFlag(INTFLAG_SERIAL);
								TriggerInterrupt();
							}
							break;
						}
						read_io->IOSer.io_Message.mn_Node.ln_Name = (char *)msg->pb;
						read_io->IOSer.io_Data = Mac2HostAddr(ReadMacInt32(msg->pb + ioBuffer));
						read_io->IOSer.io_Length = ReadMacInt32(msg->pb + ioReqCount);
						read_io->IOSer.io_Actual = 0;
						read_io->IOSer.io_Command = CMD_READ;
						D(bug("serial_proc receiving %ld bytes from %08lx\n", read_io->IOSer.io_Length, read_io->IOSer.io_Data));
						ser_io_sent(&track, 0);
						SendIO((struct IORequest *)read_io);
						break;

					case MSG_PRIME_OUT: {
						if (track.write_out || obj == NULL) {
							if (obj) {
								WriteMacInt32(msg->pb + ioActCount, 0);
								WriteMacInt32(obj->output_dt + serdtResult, (uint32)(int32)writErr);
								obj->write_done = true;
								SetInterruptFlag(INTFLAG_SERIAL);
								TriggerInterrupt();
							}
							break;
						}
						write_io->IOSer.io_Message.mn_Node.ln_Name = (char *)msg->pb;
						write_io->IOSer.io_Data = Mac2HostAddr(ReadMacInt32(msg->pb + ioBuffer));
						write_io->IOSer.io_Length = ReadMacInt32(msg->pb + ioReqCount);
						write_io->IOSer.io_Actual = 0;
						write_io->IOSer.io_Command = CMD_WRITE;
						D(bug("serial_proc transmitting %ld bytes from %08lx\n", write_io->IOSer.io_Length, write_io->IOSer.io_Data));
#if MONITOR
						bug("Sending serial data:\n");
						uint8 *adr = Mac2HostAddr(ReadMacInt32(msg->pb + ioBuffer));
						for (int i=0; i<len; i++) {
							bug("%02lx ", adr[i]);
						}
						bug("\n");
#endif
						ser_io_sent(&track, 1);
						SendIO((struct IORequest *)write_io);
						break;
					}
				}
				D(bug(" serial_proc replying\n"));
				ReplyMsg(msg);
			}
		}

		// I/O operation completed
		if (sig & io_mask) {
			struct IOExtSer *io;
			while (io = (struct IOExtSer *)GetMsg(io_port)) {
				obj = ctx->obj;
				if (io == read_io) {
					ser_io_back(&track, 0);
					if (obj == NULL)
						continue;
					D(bug("read_io complete, %ld bytes received, error %ld\n", read_io->IOSer.io_Actual, read_io->IOSer.io_Error));
					uint32 pb = (uint32)read_io->IOSer.io_Message.mn_Node.ln_Name;
#if MONITOR
					bug("Receiving serial data:\n");
					uint8 *adr = Mac2HostAddr(ReadMacInt32(msg->pb + ioBuffer));
					for (int i=0; i<read_io->IOSer.io_Actual; i++) {
						bug("%02lx ", adr[i]);
					}
					bug("\n");
#endif
					WriteMacInt32(pb + ioActCount, read_io->IOSer.io_Actual);
					obj->conv_error(read_io, obj->input_dt);
					obj->read_done = true;
					SetInterruptFlag(INTFLAG_SERIAL);
					TriggerInterrupt();
				} else if (io == write_io) {
					ser_io_back(&track, 1);
					if (obj == NULL)
						continue;
					D(bug("write_io complete, %ld bytes sent, error %ld\n", write_io->IOSer.io_Actual, write_io->IOSer.io_Error));
					uint32 pb = (uint32)write_io->IOSer.io_Message.mn_Node.ln_Name;
					WriteMacInt32(pb + ioActCount, write_io->IOSer.io_Actual);
					obj->conv_error(write_io, obj->output_dt);
					obj->write_done = true;
					SetInterruptFlag(INTFLAG_SERIAL);
					TriggerInterrupt();
				}
			}
		}
	}
quit:

	// Close everything
	if (opened) {
		if (!abort_io(io_port, read_io, write_io, &track)) {
			// The device still has a request of ours: it must not be closed nor the
			// request freed. Leave them (and io_port, now ignoring replies) behind.
			hlog("WARNING serial %s/%ld: an aborted request did not come back within 1 s; device left open",
				ctx->dev_name, (long)ctx->dev_unit);
			Forbid();
			io_port->mp_Flags = PA_IGNORE;
			Permit();
			leak_io = true;
		} else
			CloseDevice((struct IORequest *)read_io);
	}
	if (control_io)
		DeleteIORequest(control_io);
	if (!leak_io) {
		if (write_io)
			DeleteIORequest(write_io);
		if (read_io)
			DeleteIORequest(read_io);
		if (io_port)
			DeleteMsgPort(io_port);
	}
	if (control_port)
		DeleteMsgPort(control_port);
	if (proc_port)
		DeleteMsgPort(proc_port);	// a command still queued here lives in ctx

	// Tell the emulation task, or free the context if it stopped waiting.
	// Forbid() lasts until this process is gone.
	Forbid();
	if (!opened) {
		ctx->open_error = open_err;
		ctx->state = SER_FAILED;
	}
	if (ser_handoff_proc_end(&ctx->handoff)) {
		FreeVec(ctx);
		ser_abandoned--;		// from here on only the return into DOS, still under Forbid()
	} else
		Signal(ctx->parent, ctx->sigmask);
}
