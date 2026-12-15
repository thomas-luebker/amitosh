/*
 *  agent.h - host channel for the "Amitosh Agent" Mac application
 *
 *  One extended opcode (M68K_EMUL_OP_AGENT = 0x7139, executed by the Mac as
 *  the illegal instruction $7139) with a function code in d0. Protocol table
 *  and file formats: docs/MACAGENT.md.
 */

#ifndef AGENT_H
#define AGENT_H

// Function codes (d0 on entry)
enum {
	AGENT_FN_HELLO    = 0,	// -> d0 'AMIT', d1 version, d2 host CPU (20/30/40/60), d3 free Fast KB, d4 free Chip KB
	AGENT_FN_LOG      = 1,	// a0 = C string in Mac memory -> d0 = 0 ok
	AGENT_FN_TIME     = 2,	// -> d0 = microseconds high, d1 = low (host E-clock)
	AGENT_FN_COUNTERS = 3,	// -> d0 presenter frames, d1 idle_wait calls, d2 interrupts delivered
	AGENT_FN_POLL     = 4,	// a0 = buffer, d1 = size -> d0 = line length (0 = none)
	AGENT_FN_QUIT     = 5,	// leave the emulator cleanly
	// Browsing the Amiga and mounting images while the Mac runs (docs/MACAGENT.md):
	AGENT_FN_DIR_LIST   = 6,	// a0 = Amiga path (C string, "" = volumes), a1 = buffer, d1 = size, d2 = first entry
							// -> d0 = records written (36 bytes: type, size, name[31]) or negative, d1 = entries in all
	AGENT_FN_MOUNT      = 7,	// a0 = path, d1 = kind (0 auto, 1 floppy, 2 CD, 3 hard disk), d2 = flags (1 ro, 2 write)
							// -> d0 = handle (> 0) or negative error
	AGENT_FN_UNMOUNT    = 8,	// d1 = handle, d2 = flags (4 = force) -> d0 = 0 or negative error
	AGENT_FN_MEDIA      = 9,	// a0 = buffer, d1 = size -> d0 = records written (168 bytes), d1 = media in all
	AGENT_FN_ERROR_TEXT = 10,	// a0 = buffer, d1 = size -> d0 = length of the last error text
	AGENT_FN_DIR_PATH   = 11,	// a0 = directory path, a1 = buffer, d1 = size, d2 = entry index (-1 = parent)
							// -> d0 = length of the full path written
	AGENT_FN_LOG_TAIL   = 12,	// a0 = buffer, d1 = size, d2 = max lines (clamped to 10 and to size / 80)
							// -> d0 = lines written (n), d1 = bytes written to the log file so far,
							//    d2 = lines logged since the start (changes when a line arrives).
							// n records of 80 bytes at a0, oldest first (newest last): a C string of at most 79
							// characters ("[ssss.mmm] text" as in the file, control characters as spaces), NUL padded
	AGENT_FN_PATHS      = 13,	// a0 = buffer, d1 = size (<= 256), d2 = which (0 log file = pref maclog, 1 command file
							// = pref maccmd) -> d0 = full length; C string written, the LAST size-1 characters
							// when longer. d2 > 1: d0 = $FFFFFFFF
	// Remote control (hostctl_amiga.cpp), used by AmitoshAgent and the Agent tab's switch:
	AGENT_FN_REQ_POLL   = 14,	// a0 = buffer, d1 = size -> d0 = length of the next request, 0 none, -2 switched off
	AGENT_FN_REQ_DATA   = 15,	// a0 = reply bytes, d1 = length, d2 = request id -> d0 = 0 or -1
	AGENT_FN_REQ_DONE   = 16,	// a0 = "OK ..." / "ERR code text", d2 = request id -> d0 = 0 or -1
	AGENT_FN_XFER_READ  = 17,	// a1 = buffer, d1 = length, d2 = id (a PUT), d3 = fork, d4 = offset -> d0 = bytes
	AGENT_FN_XFER_WRITE = 18,	// a0 = bytes, d1 = length, d2 = id (a GET), d3 = fork, d4 = offset -> d0 = bytes
	AGENT_FN_SWITCH     = 19,	// d1 = 0 off, 1 on, 2 ask -> d0 = switch state, -2 = pref remote is off
	// Not for applications: the host's own Notification Manager response procedure (rom_patches.cpp)
	// calls it at task time, also with the pref agent off (drag and drop, appdrop_amiga.cpp)
	AGENT_FN_TASKTIME   = 20,	// -> d0 = 0
	AGENT_FN_REPORT     = 21	// Send report: SYS:Amitosh-Report.lha is made in the background -> d0 = 0
};

#define AGENT_MAGIC   0x414d4954UL	// 'AMIT'
#define AGENT_VERSION 0x0002
#define AGENT_UNKNOWN 0xffffffffUL

// Mac low memory marker ('AMIT'): written by the host, read by the Mac app
// before it dares to execute the illegal opcode. See docs/MACAGENT.md.
// Host presence marker: the file "Amitosh Host Agent" in the shared drawer (no low-memory marker)

struct M68kRegisters;

extern volatile uint32 agent_frames;		// video presenter frames shown
extern volatile uint32 agent_idle_calls;	// idle_wait() calls
extern volatile uint32 agent_irqs;			// TriggerInterrupt() calls

extern void agent_init(void);				// read prefs (after prefs are loaded)
extern void agent_tick(void);				// once a second: keep the marker in place
extern void agent_exit(void);				// close the log
extern void agent_emulop(M68kRegisters *r);	// EmulOp handler

// Remote control (hostctl_amiga.cpp). Only started when the pref "agent" is on.
extern volatile int hostctl_ui_wanted;
extern void hostctl_init(const char *shared_dir, const char *maclog);
extern void hostctl_exit(void);
extern void hostctl_emulop(M68kRegisters *r);
extern void hostctl_sample(void);			// only when hostctl_ui_wanted

#endif
