/*
 *  emul_op.cpp - 68k opcodes for ROM patches
 *
 *  Basilisk II (C) Christian Bauer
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

#include <string.h>
#include <stdio.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "macos_util.h"
#include "rom_patches.h"
#include "rsrc_patches.h"
#include "xpram.h"
#include "adb.h"
#include "timer.h"
#include "clip.h"
#include "serial.h"
#include "sony.h"
#include "disk.h"
#include "cdrom.h"
#include "scsi.h"
#include "video.h"
#include "audio.h"
#include "clknomem.h"
#include "ether.h"
#include "extfs.h"
#include "emul_op.h"
#include "boot_wait.h"
#ifdef AMIGA
#include "profile_amiga.h"
#endif
#ifdef AMIGA
#include "agent.h"
#include "appdrop_amiga.h"
#include "qdaccel_amiga.h"
#endif

#ifdef ENABLE_MON
#include "mon.h"
#endif

#ifdef AMITOSH_VIDLOG
extern "C" void vlog(const char *, ...);
#endif
#define DEBUG 0
#include "debug.h"

#ifdef __amigaos__
extern "C" volatile uint32 FlushCounts[];	// main_amiga.cpp
#include "curop.h"
#define MARK(a, b, c, d, v) CurOpMark mark(CUROP(a, b, c, d), (v))
#else
#define MARK(a, b, c, d, v)
#endif
extern "C" void mlog(const char *, ...);	// kprintf.c: no DOS, safe in Mac context


uint16 EmulOpQuiet = 0;


/*
 *  The two boot fixes below follow the ShapeShifter continuation
 *  (MacEmulPatches.asm, DisposHandle and FixVector16; Laine Jones, ISC,
 *  Copyright (c) 2001 Christian Bauer, see NOTICE.md)
 */

// A handle disposed twice is a free master pointer; if its link points at the
// start of a master pointer block, the ROM frees that whole block. Refuse
// (memWZErr) a handle that does not lead to a relocatable block. 32-bit mode only.
static void install_dispose_handle_check(void)
{
	static const uint16 code[] = {
		0x4a38, 0x0cb2, 0x6722,			// tst.b MMU32Bit; beq.s old
		0x2008, 0x671e,					// move.l a0,d0; beq.s old
		0x0800, 0x0000, 0x6618,			// btst #0,d0; bne.s old
		0x2010, 0x6714,					// move.l (a0),d0; beq.s old
		0x0800, 0x0000, 0x660e,			// btst #0,d0; bne.s old
		0x2f09, 0x2240,					// move.l a1,-(sp); move.l d0,a1
		0x0829, 0x0007, 0xfff4,			// btst #7,-12(a1)	(relocatable?)
		0x225f, 0x6708,					// move.l (sp)+,a1; beq.s bad
		0x2f3c, 0x0000, 0x0000, 0x4e75,	// old: move.l #DisposeHandle,-(sp); rts
		0x7091, 0x31c0, 0x0220, 0x4e75	// bad: moveq #-111,d0; move.w d0,MemErr; rts
	};
	const int old_ofs = 42;

	M68kRegisters r;
	r.d[0] = sizeof(code);
	Execute68kTrap(0xa51e, &r);			// NewPtrSys()
	const uint32 stub = r.a[0];
	if (stub == 0)
		return;
	for (unsigned i = 0; i < sizeof(code) / 2; i++)
		WriteMacInt16(stub + i * 2, code[i]);
	r.d[0] = 0xa023;
	Execute68kTrap(0xa346, &r);			// GetOSTrapAddress()
	WriteMacInt32(stub + old_ofs, r.a[0]);
	FlushCodeCache(Mac2HostAddr(stub), sizeof(code));
	r.d[0] = 0xa023;
	r.a[0] = stub;
	Execute68kTrap(0xa247, &r);			// SetOSTrapAddress()
}

// MacsBug 6.6 reads the byte at $41 while it loads (FSVarsPtr is still -1). If
// bit 3 is set there, i.e. bit 19 of the vector 16 handler's address, the boot
// stops with "unimplemented trap". The ROM is wherever there was room, so put a
// jump over the reserved vectors 22/23 and point vector 16 at it.
static void fix_vector_16(void)
{
	if (!(ReadMacInt8(0x41) & 0x08))
		return;
	WriteMacInt16(0x58, 0x4ef9);		// jmp
	WriteMacInt32(0x5a, ReadMacInt32(0x40));
	WriteMacInt32(0x40, 0x58);
}


/*
 *  Execute EMUL_OP opcode (called by 68k emulator or Illegal Instruction trap handler)
 */

#ifdef AMIGA
extern "C" volatile unsigned long EmulOpCount[256];	// profile_amiga.cpp: the boot summary
extern "C" volatile unsigned long IdleSynchCalls;	// profile_amiga.cpp: SynchIdleTime calls
extern bool IdleSleepPref;							// timer_amiga.cpp: pref idlesleep
extern "C" volatile unsigned long EmulOpClocks[256];	// profile_amiga.cpp: E clocks spent in each EmulOp
unsigned long prof_now(void);							// profile_amiga.cpp: 0 with the profiler off
struct EmulOpTimer {
	unsigned op;
	unsigned long t0;
	EmulOpTimer(unsigned o) : op(o), t0(prof_now()) {}
	~EmulOpTimer() { if (t0) EmulOpClocks[op] += prof_now() - t0; }
};
#endif

void EmulOp(uint16 opcode, M68kRegisters *r)
{
	D(bug("EmulOp %04lx\n", (unsigned long)opcode));
#ifdef AMIGA
	EmulOpCount[opcode & 0xff]++;
	EmulOpTimer timer(opcode & 0xff);
#endif
	switch (opcode) {
		case M68K_EMUL_BREAK: {				// Breakpoint
			printf("*** Breakpoint\n");
			printf("d0 %08x d1 %08x d2 %08x d3 %08x\n"
				   "d4 %08x d5 %08x d6 %08x d7 %08x\n"
				   "a0 %08x a1 %08x a2 %08x a3 %08x\n"
				   "a4 %08x a5 %08x a6 %08x a7 %08x\n"
				   "sr %04x\n",
				   r->d[0], r->d[1], r->d[2], r->d[3], r->d[4], r->d[5], r->d[6], r->d[7],
				   r->a[0], r->a[1], r->a[2], r->a[3], r->a[4], r->a[5], r->a[6], r->a[7],
				   r->sr);
			VideoQuitFullScreen();
#ifdef ENABLE_MON
			const char *arg[4] = {"mon", "-m", "-r", NULL};
			mon(3, arg);
#endif
			QuitEmulator();
			break;
		}

		case M68K_EMUL_OP_SHUTDOWN:			// Quit emulator
#ifdef AMIGA
			{
				extern const char *volatile QuitReason;
				QuitReason = "the Mac shut down (PowerOff)";
			}
#endif
			QuitEmulator();
			break;

		case M68K_EMUL_OP_RESET: {			// MacOS reset
			D(bug("*** RESET ***\n"));
			TimerReset();
			EtherReset();
			AudioReset();

			// Special > Restart jumps back into the ROM ($0A -> here) with the
			// registers and low memory of the running system (Mac OS 8 leaves
			// d6 = 'rest'; $CFC = 'WLSC' makes it a warm start). The hardware
			// set-up we skip would have set them on a real Mac. Start every boot
			// from the state of the first one: no stale registers, low memory
			// clear. (The Sad Mac after Restart itself came from InitMMU's PRAM
			// reads, see READ_XPRAM2 below.)
			for (int i = 3; i < 8; i++)
				r->d[i] = 0;
			for (int i = 2; i < 6; i++)
				r->a[i] = 0;
			Mac_memset(8, 0, 0x2000 - 8);

			// Create BootGlobs at top of memory
			Mac_memset(RAMBaseMac + RAMSize - 4096, 0, 4096);
			uint32 boot_globs = RAMBaseMac + RAMSize - 0x1c;
			WriteMacInt32(boot_globs + 0x00, RAMBaseMac);	// First RAM bank
			WriteMacInt32(boot_globs + 0x04, RAMSize);
			WriteMacInt32(boot_globs + 0x08, 0xffffffff);	// End of bank table
			WriteMacInt32(boot_globs + 0x0c, 0);

			// Setup registers for boot routine
			r->d[0] = ReadMacInt32(ROMBaseMac + UniversalInfo + 0x18);	// AddrMapFlags
			r->d[1] = ReadMacInt32(ROMBaseMac + UniversalInfo + 0x1c);	// UnivROMFlags
			r->d[2] = ReadMacInt32(ROMBaseMac + UniversalInfo + 0x10);	// HWCfgFlags/IDs
			if (FPUType)
				r->d[2] |= 0x10000000;									// Set FPU flag if FPU present
			else
				r->d[2] &= 0xefffffff;									// Clear FPU flag if no FPU present
			r->a[0] = ROMBaseMac + UniversalInfo + ReadMacInt32(ROMBaseMac + UniversalInfo);// AddrMap
			r->a[1] = ROMBaseMac + UniversalInfo;						// UniversalInfo
			r->a[6] = boot_globs;										// BootGlobs
			r->a[7] = RAMBaseMac + 0x10000;								// Boot stack
			break;
		}

		case M68K_EMUL_OP_CLKNOMEM: {		// Clock/PRAM operations (clknomem.h)
			const clk_cmd c = clk_decode(r->d[1]);
			const bool is_read = c.is_read;
			const uint8 reg = c.reg;
			uint8 v = 0;			// the byte read
			bool got = false;
			if (c.kind == CLK_XPRAM) {
				if (is_read) {
					v = XPRAM[reg];
					got = true;
					bool localtalk = !(XPRAM[0xe0] || XPRAM[0xe1]);	// LocalTalk enabled?
					switch (reg) {
						case 0x08:
							if (ROMVersion != ROM_VERSION_32)
								v &= 0xf8;
							break;
						case 0x8a:
							v |= 0x05;	// 32bit mode is always enabled
							break;
						case 0xe0:				// Disable LocalTalk (use EtherTalk instead)
							if (localtalk)
								v = 0x00;
							break;
						case 0xe1:
							if (localtalk)
								v = 0xf1;
							break;
						case 0xe2:
							if (localtalk)
								v = 0x00;
							break;
						case 0xe3:
							if (localtalk)
								v = 0x0a;
							break;
					}
					D(bug("Read XPRAM %02lx->%02lx\n", (unsigned long)reg, (unsigned long)v));
				} else {
					uint8 w = r->d[2];
					D(bug("Write XPRAM %02lx<-%02lx\n", (unsigned long)reg, (unsigned long)w));
					if (reg == 0x8a && !TwentyFourBitAddressing)
						w |= 0x05;	// 32bit mode is always enabled if possible
					XPRAM[reg] = w;
					if (reg == BW_XPRAM_FLAGS)
						XPRAM[reg] |= BW_DYNWAIT_OFF;	// never wait for a SCSI startup disk (boot_wait.h)
				}
			} else if (c.kind == CLK_PRAM) {
				// classic PRAM bytes $08-$0B and $10-$1F
				if (is_read) {
					v = XPRAM[reg];
					got = true;
					D(bug("Read XPRAM %02lx->%02lx\n", (unsigned long)reg, (unsigned long)XPRAM[reg]));
				} else {
					D(bug("Write PRAM %02lx<-%02lx\n", (unsigned long)reg, (unsigned long)r->d[2]));
					XPRAM[reg] = r->d[2];
				}
			} else if (c.kind == CLK_SECONDS && is_read) {
				uint32 t = TimerDateTime();
				v = t >> (8 * reg);
				got = true;
			} else
				D(bug("RTC %s op %ld, d1 %08lx d2 %08lx\n", is_read ? "read" : "write", (long)reg, (unsigned long)r->d[1], (unsigned long)r->d[2]));
			unsigned long d0 = r->d[0], d1 = r->d[1], d2 = r->d[2];
			clk_result(ROMVersion == ROM_VERSION_32, got, v, &d0, &d1, &d2);
			r->d[0] = d0;
			r->d[1] = d1;
			r->d[2] = d2;
			break;
		}

		case M68K_EMUL_OP_READ_XPRAM:		// Read from XPRAM (ROM10/11)
			D(bug("Read XPRAM %02lx\n", r->d[1]));
			r->d[1] = XPRAM[r->d[1] & 0xff];
			break;

		case M68K_EMUL_OP_READ_XPRAM2: {	// Read from XPRAM (ROM15)
			D(bug("Read XPRAM %02lx\n", r->d[0]));
			// The routine this replaces (1 MB ROMs, e.g. Quadra 700/900 at
			// $84000, called by InitMMU only) takes d3 = count << 16 | address
			// and a buffer in a3, and InitMMU reads its result from that
			// buffer, not from d0. Basilisk II left the buffer alone, so InitMMU
			// read stack garbage for PRAM $AF (RAM disk size) and $8A (memory
			// manager flags): zeros on the first start (Mac RAM is allocated
			// cleared), the old run's stack after Special > Restart (a 25 MB
			// "unreadable disk" from the ROM's RAM disk driver, odd BootGlobs
			// flags). Answer what every first start has seen: 0 in the buffer.
			uint32 n = (r->d[3] >> 16) & 0x7fff;
			if (!(r->d[3] & 0x80000000) && n <= 0x100 && r->a[3] >= RAMBaseMac && r->a[3] + n <= RAMBaseMac + RAMSize)
				Mac_memset(r->a[3], 0, n);
			r->d[0] = XPRAM[r->d[0] & 0xff];
			break;
		}

		case M68K_EMUL_OP_PATCH_BOOT_GLOBS:	// Patch BootGlobs at startup
			D(bug("Patch BootGlobs\n"));
			WriteMacInt32(r->a[4] - 20, RAMBaseMac + RAMSize);			// MemTop
			WriteMacInt8(r->a[4] - 26, 0);								// No MMU
			WriteMacInt8(r->a[4] - 25, ReadMacInt8(r->a[4] - 25) | 1);	// No MMU
			r->a[6] = RAMBaseMac + RAMSize;
			break;

		case M68K_EMUL_OP_FIX_BOOTSTACK:	// Set boot stack to 3/4 of RAM (7.5)
			r->a[1] = RAMBaseMac + RAMSize * 3 / 4;
			D(bug("Fix boot stack %08lx\n", (unsigned long)r->a[1]));
			break;

		case M68K_EMUL_OP_FIX_MEMSIZE: {	// Set correct logical and physical memory size
			D(bug("Fix MemSize\n"));
			uint32 diff = ReadMacInt32(0x1ef8) - ReadMacInt32(0x1ef4);	// Difference between logical and physical size
			WriteMacInt32(0x1ef8, RAMSize);			// Physical RAM size
			WriteMacInt32(0x1ef4, RAMSize - diff);	// Logical RAM size
			break;
		}

		case M68K_EMUL_OP_ADBOP:			// ADBOp() replacement
			ADBOp(r->d[0], Mac2HostAddr(ReadMacInt32(r->a[0])));
			break;

		case M68K_EMUL_OP_INSTIME:			// InsTime() replacement
			r->d[0] = InsTime(r->a[0], r->d[1]);
			break;

		case M68K_EMUL_OP_RMVTIME:			// RmvTime() replacement
			r->d[0] = RmvTime(r->a[0]);
			break;

		case M68K_EMUL_OP_PRIMETIME:		// PrimeTime() replacement
			r->d[0] = PrimeTime(r->a[0], r->d[0]);
			break;

		case M68K_EMUL_OP_MICROSECONDS: 	// Microseconds() replacement
			Microseconds(r->a[0], r->d[0]);
			break;

		case M68K_EMUL_OP_INSTALL_DRIVERS: {// Patch to install our own drivers during startup
			// Install drivers
			D(bug("InstallDrivers\n"));
			InstallDrivers(r->a[0]);

			// Install PutScrap() patch
			M68kRegisters r;
			if (PutScrapPatch) {
				r.d[0] = 0xa9fe;
				r.a[0] = PutScrapPatch;
				Execute68kTrap(0xa647, &r);	// SetToolTrap()
			}

			// Install GetScrap() patch
			if (GetScrapPatch) {
				r.d[0] = 0xa9fd;
				r.a[0] = GetScrapPatch;
				Execute68kTrap(0xa647, &r);	// SetToolTrap()
			}

			if (ROMVersion == ROM_VERSION_32)
				install_dispose_handle_check();
			fix_vector_16();

			// Setup fake ASC registers
			if (ROMVersion == ROM_VERSION_32) {
				r.d[0] = 0x1000;
				Execute68kTrap(0xa71e, &r);		// NewPtrSysClear()
				uint32 asc_regs = r.a[0];
				D(bug("ASC registers at %08lx\n", asc_regs));
				WriteMacInt8(asc_regs + 0x800, 0x0f);	// Set ASC version number
				WriteMacInt32(0xcc0, asc_regs);			// Set ASCBase
			}
			break;
		}

		case M68K_EMUL_OP_SERD:				// Install serial drivers
			D(bug("InstallSERD\n"));
			InstallSERD();
			break;

		case M68K_EMUL_OP_SONY_OPEN:		// Floppy driver functions
			r->d[0] = SonyOpen(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_SONY_PRIME:
			r->d[0] = SonyPrime(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_SONY_CONTROL:
			r->d[0] = SonyControl(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_SONY_STATUS:
			r->d[0] = SonyStatus(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_DISK_OPEN:		// Disk driver functions
			r->d[0] = DiskOpen(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_DISK_PRIME:
			r->d[0] = DiskPrime(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_DISK_CONTROL:
			r->d[0] = DiskControl(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_DISK_STATUS:
			r->d[0] = DiskStatus(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_CDROM_OPEN:		// CD-ROM driver functions
			r->d[0] = CDROMOpen(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_CDROM_PRIME:
			r->d[0] = CDROMPrime(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_CDROM_CONTROL:
			r->d[0] = CDROMControl(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_CDROM_STATUS:
			r->d[0] = CDROMStatus(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_VIDEO_OPEN:		// Video driver functions
			r->d[0] = VideoDriverOpen(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_VIDEO_CONTROL:
			r->d[0] = VideoDriverControl(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_VIDEO_STATUS:
			r->d[0] = VideoDriverStatus(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_SERIAL_OPEN:		// Serial driver functions
			r->d[0] = SerialOpen(r->a[0], r->a[1], r->d[0]);
			break;

		case M68K_EMUL_OP_SERIAL_PRIME:
			r->d[0] = SerialPrime(r->a[0], r->a[1], r->d[0]);
			break;

		case M68K_EMUL_OP_SERIAL_CONTROL:
			r->d[0] = SerialControl(r->a[0], r->a[1], r->d[0]);
			break;

		case M68K_EMUL_OP_SERIAL_STATUS:
			r->d[0] = SerialStatus(r->a[0], r->a[1], r->d[0]);
			break;

		case M68K_EMUL_OP_SERIAL_CLOSE:
			r->d[0] = SerialClose(r->a[0], r->a[1], r->d[0]);
			break;

		case M68K_EMUL_OP_ETHER_OPEN:		// Ethernet driver functions
			r->d[0] = EtherOpen(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_ETHER_CONTROL:
			r->d[0] = EtherControl(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_ETHER_READ_PACKET:
			EtherReadPacket(r->a[0], r->a[3], r->d[3], r->d[1]);
			break;

		case M68K_EMUL_OP_SOUNDIN_OPEN:		// Sound input driver functions
			r->d[0] = SoundInOpen(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_SOUNDIN_PRIME:
			r->d[0] = SoundInPrime(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_SOUNDIN_CONTROL:
			r->d[0] = SoundInControl(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_SOUNDIN_STATUS:
			r->d[0] = SoundInStatus(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_SOUNDIN_CLOSE:
			r->d[0] = SoundInClose(r->a[0], r->a[1]);
			break;

		case M68K_EMUL_OP_SCSI_DISPATCH: {	// SCSIDispatch() replacement
			uint32 ret = ReadMacInt32(r->a[7]);		// Get return address
			uint16 sel = ReadMacInt16(r->a[7] + 4);	// Get selector
			r->a[7] += 6;
			int stack = 0;
			switch (sel) {
				case 0:		// SCSIReset
					WriteMacInt16(r->a[7], SCSIReset());
					stack = 0;
					break;
				case 1:		// SCSIGet
					WriteMacInt16(r->a[7], SCSIGet());
					stack = 0;
					break;
				case 2:		// SCSISelect
				case 11:	// SCSISelAtn
					WriteMacInt16(r->a[7] + 2, SCSISelect(ReadMacInt16(r->a[7]) & 0xff));
					stack = 2;
					break;
				case 3:		// SCSICmd
					WriteMacInt16(r->a[7] + 6, SCSICmd(ReadMacInt16(r->a[7]), Mac2HostAddr(ReadMacInt32(r->a[7] + 2))));
					stack = 6;
					break;
				case 4:		// SCSIComplete
					WriteMacInt16(r->a[7] + 12, SCSIComplete(ReadMacInt32(r->a[7]), ReadMacInt32(r->a[7] + 4), ReadMacInt32(r->a[7] + 8)));
					stack = 12;
					break;
				case 5:		// SCSIRead
				case 8:		// SCSIRBlind
					WriteMacInt16(r->a[7] + 4, SCSIRead(ReadMacInt32(r->a[7])));
					stack = 4;
					break;
				case 6:		// SCSIWrite
				case 9:		// SCSIWBlind
					WriteMacInt16(r->a[7] + 4, SCSIWrite(ReadMacInt32(r->a[7])));
					stack = 4;
					break;
				case 10:	// SCSIStat
					WriteMacInt16(r->a[7], SCSIStat());
					stack = 0;
					break;
				case 12:	// SCSIMsgIn
					WriteMacInt16(r->a[7] + 4, 0);
					stack = 4;
					break;
				case 13:	// SCSIMsgOut
					WriteMacInt16(r->a[7] + 2, 0);
					stack = 2;
					break;
				case 14:	// SCSIMgrBusy
					WriteMacInt16(r->a[7], SCSIMgrBusy());
					stack = 0;
					break;
				default:
					printf("FATAL: SCSIDispatch(%d): illegal selector\n", sel);
					QuitEmulator();
					break;
			}
			r->a[0] = ret;			// "rtd" emulation, a0 = return address, a1 = new stack pointer
			r->a[1] = r->a[7] + stack;
			break;
		}

		case M68K_EMUL_OP_IRQ: {		// Level 1 interrupt
			r->d[0] = 0;

			// With pref nestirq this is entered again while one of the
			// handlers below runs Mac code. That source then stays pending.
			static uint32 irq_busy = 0;
#ifdef AMIGA
			extern uint16 NestIrqPref(void);
			const bool nest = NestIrqPref() != 0;
#else
			const bool nest = false;
#endif
#define IRQ_TAKE(f) ((InterruptFlags & (f)) && !(irq_busy & (f)))
#define IRQ_ENTER(f) do { ClearInterruptFlag(f); if (nest) irq_busy |= (f); } while (0)
#define IRQ_LEAVE(f) (irq_busy &= ~(f))

#ifdef AMIGA
			{
				extern volatile int amiga_quit_request;
				extern const char *volatile QuitReason;
				if (amiga_quit_request) {
					if (!QuitReason)
						QuitReason = "Amiga quit request (hotkey, close gadget, Ctrl-C or remote)";
					QuitEmulator();
				}		// Ctrl-C: leave cleanly, in the emulation task
			}
#endif

#ifdef AMIGA
			{
				// pref freezetest (video_amiga.cpp): the Mac stops here as in a loop with
				// interrupts off, until the presenter lets it go (or a quit is asked for)
				extern volatile int freeze_test_spin;
				extern volatile int amiga_quit_request;
				while (freeze_test_spin && !amiga_quit_request)
					;
			}
#endif

#ifdef AMIGA
			if (hostctl_ui_wanted)		// remote control wants the current app's windows
				hostctl_sample();
#endif

#ifdef AMIGA
			if (appdrop_pending)		// dropped disk images and log lines wait for task time
				appdrop_irq();
#endif

#ifdef AMIGA
			prof_irq_run((InterruptFlags & INTFLAG_60HZ) != 0);
			CalibRunning();
#endif

			if (InterruptFlags & INTFLAG_60HZ) {
				ClearInterruptFlag(INTFLAG_60HZ);

				// Increment Ticks variable
#ifdef AMIGA
				extern uint32 TickAdvance(void);	// pref tickirq: makes up missed periods
				WriteMacInt32(0x16a, ReadMacInt32(0x16a) + TickAdvance());
#else
				WriteMacInt32(0x16a, ReadMacInt32(0x16a) + 1);
#endif

				// A nested one only counts Ticks and runs the Time Manager
				if (HasMacStarted() && (irq_busy & INTFLAG_60HZ))
					TimerInterrupt();
				else if (HasMacStarted()) {
					if (nest)
						irq_busy |= INTFLAG_60HZ;

					// Mac has started, execute all 60Hz interrupt functions
					TimerInterrupt();
					VideoInterrupt();
#ifdef AMIGA
					{
						extern void AudioWatchdog(void);	// audio_amiga.cpp
						AudioWatchdog();
					}
#endif

					// Call DoVBLTask(0)
					if (ROMVersion == ROM_VERSION_32) {
						M68kRegisters r2;
						r2.d[0] = 0;
						Execute68kTrap(0xa072, &r2);
					}

					r->d[0] = 1;			// Flag: 68k interrupt routine executes VBLTasks etc.
					IRQ_LEAVE(INTFLAG_60HZ);
				}
			}

			if (InterruptFlags & INTFLAG_TIMER) {	// pref exacttimer
				ClearInterruptFlag(INTFLAG_TIMER);
				if (HasMacStarted())
					TimerInterrupt();
			}

			if (IRQ_TAKE(INTFLAG_1HZ)) {
				IRQ_ENTER(INTFLAG_1HZ);
				if (HasMacStarted()) {
					SonyInterrupt();
					DiskInterrupt();
					CDROMInterrupt();
					ExtFSInterrupt();
				}
				IRQ_LEAVE(INTFLAG_1HZ);
			}

			if (IRQ_TAKE(INTFLAG_SERIAL)) {
				IRQ_ENTER(INTFLAG_SERIAL);
				SerialInterrupt();
				IRQ_LEAVE(INTFLAG_SERIAL);
			}

			if (IRQ_TAKE(INTFLAG_ETHER)) {
				IRQ_ENTER(INTFLAG_ETHER);
				EtherInterrupt();
				IRQ_LEAVE(INTFLAG_ETHER);
			}

			if (IRQ_TAKE(INTFLAG_AUDIO)) {
				IRQ_ENTER(INTFLAG_AUDIO);
				AudioInterrupt();
				IRQ_LEAVE(INTFLAG_AUDIO);
			}

			if (IRQ_TAKE(INTFLAG_ADB)) {
				IRQ_ENTER(INTFLAG_ADB);
				if (HasMacStarted())
					ADBInterrupt();
				IRQ_LEAVE(INTFLAG_ADB);
			}

			if (InterruptFlags & INTFLAG_NMI) {
				ClearInterruptFlag(INTFLAG_NMI);
				if (HasMacStarted())
					TriggerNMI();
			}
			break;
#undef IRQ_TAKE
#undef IRQ_ENTER
#undef IRQ_LEAVE
		}

		case M68K_EMUL_OP_PUT_SCRAP: {		// PutScrap() patch
			void *scrap = Mac2HostAddr(ReadMacInt32(r->a[7] + 4));
			uint32 type = ReadMacInt32(r->a[7] + 8);
			int32 length = ReadMacInt32(r->a[7] + 12);
			PutScrap(type, scrap, length);
			break;
		}

		case M68K_EMUL_OP_GET_SCRAP: {		// GetScrap() patch
			void **scrap_handle = (void **)Mac2HostAddr(ReadMacInt32(r->a[7] + 4));
			uint32 type = ReadMacInt32(r->a[7] + 8);
			int32 length = ReadMacInt32(r->a[7] + 12);
			GetScrap(scrap_handle, type, length);
			break;
		}

		case M68K_EMUL_OP_CHECKLOAD: {		// vCheckLoad() patch (resource loader)
			uint32 type = r->d[1];
			int16 id = ReadMacInt16(r->a[2]);
			if (r->a[0] == 0)
				break;
			uint32 adr = ReadMacInt32(r->a[0]);
			if (adr == 0)
				break;
			uint8 *p = Mac2HostAddr(adr);
			uint32 size = ReadMacInt32(adr - 8) & 0xffffff;
			CheckLoad(type, id, p, size);
			break;
		}

		case M68K_EMUL_OP_AUDIO:			// Audio component dispatch function
			r->d[0] = AudioDispatch(r->a[3], r->a[4]);
			break;

#if SUPPORTS_EXTFS
		case M68K_EMUL_OP_EXTFS_COMM: {		// External file system routines
			MARK('X', 'F', 'S', 'C', ReadMacInt16(r->a[7] + 12));
			WriteMacInt16(r->a[7] + 14, ExtFSComm(ReadMacInt16(r->a[7] + 12), ReadMacInt32(r->a[7] + 8), ReadMacInt32(r->a[7] + 4)));
			break;
		}

		case M68K_EMUL_OP_EXTFS_HFS: {
			MARK('X', 'F', 'S', 'H', ReadMacInt16(r->a[7] + 14));
			WriteMacInt16(r->a[7] + 20, ExtFSHFS(ReadMacInt32(r->a[7] + 16), ReadMacInt16(r->a[7] + 14), ReadMacInt32(r->a[7] + 10), ReadMacInt32(r->a[7] + 6), ReadMacInt16(r->a[7] + 4)));
			break;
		}
#endif

		case M68K_EMUL_OP_BLOCK_MOVE:		// BlockMove() cache flushing
#ifdef __amigaos__
			FlushCounts[2]++;
#endif
			FlushCodeCache(Mac2HostAddr(r->a[0]), r->a[1]);
			break;

		case M68K_EMUL_OP_DEBUGUTIL:
		//	printf("DebugUtil d0=%08lx  a5=%08lx\n", r->d[0], r->a[5]);
			r->d[0] = DebugUtil(r->d[0]);
			break;

		case M68K_EMUL_OP_DEBUGSTR: {	// DebugStr($ABFF) with no debugger installed: log the string, return
			static int n = 0;
			if (n < 50) {
				n++;
				uint32 sp = ReadMacInt32(r->a[7] + 4);
				char buf[260]; int len = ReadMacInt8(sp);
				for (int i = 0; i < len; i++) { uint8 c = ReadMacInt8(sp + 1 + i); buf[i] = (c >= 32 && c < 127) ? c : '.'; }
				buf[len] = 0;
				mlog("MAC DebugStr: %s", buf);
			}
			break;
		}

		case M68K_EMUL_OP_IDLE_TIME:	// SynchIdleTime() patch
#ifdef AMITOSH_VIDLOG
			{ static long calls = 0; if ((calls++ & 255) == 0) vlog("IDLE_TIME op %ld, 0x14c=%lx\n", calls, (long)ReadMacInt32(0x14c)); }
#endif
			// The Process Manager has nothing to run: sleep until the next
			// interrupt (60 Hz tick, input, network, sound). Do not look at the
			// event queue: an event the foreground application leaves queued
			// would keep the CPU busy forever, and any new event comes with an
			// interrupt that wakes us.
#ifdef AMIGA
			if (hostctl_ui_wanted)
				hostctl_sample();
			IdleSynchCalls++;
			if (IdleSleepPref)
				idle_wait();
#else
			idle_wait();
#endif
			r->a[0] = ReadMacInt32(0x2b6);
			break;

		case M68K_EMUL_OP_SUSPEND: {
			printf("*** Suspend\n");
			printf("d0 %08x d1 %08x d2 %08x d3 %08x\n"
				   "d4 %08x d5 %08x d6 %08x d7 %08x\n"
				   "a0 %08x a1 %08x a2 %08x a3 %08x\n"
				   "a4 %08x a5 %08x a6 %08x a7 %08x\n"
				   "sr %04x\n",
				   r->d[0], r->d[1], r->d[2], r->d[3], r->d[4], r->d[5], r->d[6], r->d[7],
				   r->a[0], r->a[1], r->a[2], r->a[3], r->a[4], r->a[5], r->a[6], r->a[7],
				   r->sr);
#ifdef ENABLE_MON
			const char *arg[4] = {"mon", "-m", "-r", NULL};
			mon(3, arg);
#endif
			break;
		}

		case M68K_EMUL_OP_QDACCEL:		// QuickDraw BitBlt on the card (asm_support.asm _QDBltDirect)
#ifdef AMIGA
			QDAccelOp(r);
#else
			r->d[0] = 0;
#endif
			break;

		case M68K_EMUL_OP_AGENT:		// Amitosh Agent host channel
#ifdef AMIGA
			agent_emulop(r);
#else
			r->d[0] = 0xffffffff;
#endif
			break;

		default:
			printf("FATAL: EMUL_OP called with bogus opcode %08x\n", opcode);
			printf("d0 %08x d1 %08x d2 %08x d3 %08x\n"
				   "d4 %08x d5 %08x d6 %08x d7 %08x\n"
				   "a0 %08x a1 %08x a2 %08x a3 %08x\n"
				   "a4 %08x a5 %08x a6 %08x a7 %08x\n"
				   "sr %04x\n",
				   r->d[0], r->d[1], r->d[2], r->d[3], r->d[4], r->d[5], r->d[6], r->d[7],
				   r->a[0], r->a[1], r->a[2], r->a[3], r->a[4], r->a[5], r->a[6], r->a[7],
				   r->sr);
#ifdef ENABLE_MON
			const char *arg[4] = {"mon", "-m", "-r", NULL};
			mon(3, arg);
#endif
			QuitEmulator();
			break;
	}
}
