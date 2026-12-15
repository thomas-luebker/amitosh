/*
 *  main.cpp - Startup/shutdown code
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

#include "sysdeps.h"
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
extern "C" void kvlog(const char *, ...);
#endif
#ifdef AMITOSH_VIDLOG
extern "C" void vlog(const char *, ...);
#endif

#include "cpu_emulation.h"
#include "xpram.h"
#include "timer.h"
#include "sony.h"
#include "disk.h"
#include "cdrom.h"
#include "scsi.h"
#include "extfs.h"
#include "audio.h"
#include "video.h"
#include "serial.h"
#include "ether.h"
#include "clip.h"
#include "adb.h"
#include "rom_patches.h"
#include "boot_wait.h"
#include "user_strings.h"
#include "prefs.h"
#include "main.h"

#define DEBUG 0
#include "debug.h"

#if ENABLE_MON
#include "mon.h"

static uint32 mon_read_byte_b2(uintptr adr)
{
	return ReadMacInt8(adr);
}

static void mon_write_byte_b2(uintptr adr, uint32 b)
{
	WriteMacInt8(adr, b);
}
#endif


#if defined(AMIGA) || defined(__amigaos__)
extern "C" void hlog(const char *, ...);	// kprintf.c: tester log, one line per init step
void BootStep(const char *what);	// profile_amiga.cpp: BOOT step line, ms since main()
#define HL(x) do { BootStep(x); hlog(x); } while (0)
#else
#define HL(x) do {} while (0)
#endif

/*
 *  Log the XPRAM bytes that decide the ROM's wait for a SCSI startup disk
 *  (boot_wait.h): $01 wait flags and timeout, $02-$03 SCSI IDs, $78-$7B the
 *  default startup device (Startup Disk control panel, prefs bootdrive/bootdriver).
 *  f is $01 as loaded, before Amitosh sets bit 7 (INIT), or at the quit (QUIT).
 */

static void log_xpram_startup(const char *when, uint8 f)
{
#if defined(AMIGA) || defined(__amigaos__)
	int drive = (int16)((XPRAM[0x78] << 8) | XPRAM[0x79]);
	int refnum = (int16)((XPRAM[0x7a] << 8) | XPRAM[0x7b]);
	int id = bw_refnum_scsi_id(refnum);
	char dev[16];
	if (id >= 0) {
		strcpy(dev, "SCSI ID 0");
		dev[8] = '0' + id;
	} else
		strcpy(dev, refnum ? "not SCSI" : "none");
	hlog("%s XPRAM startup: $01 %02lx (wait for a SCSI startup disk %s, timeout %ld s), $02-03 SCSI IDs %02lx%02lx, "
		"$78-7B default device drive %ld refnum %ld (%s); ROM wait patch %s %lx; signature %s; EDisk protect patch %s %lx",
		when, (unsigned long)f, bw_wait_enabled(f) ? "on" : "off", (long)bw_timeout_secs(f),
		(unsigned long)XPRAM[2], (unsigned long)XPRAM[3], (long)drive, (long)refnum,
		dev, BootWaitPatch ? "at" : "not found", (unsigned long)BootWaitPatch,
		memcmp(XPRAM + 0x0c, "NuMc", 4) ? "missing (the ROM resets PRAM)" : "NuMc",
		HWPrivEDiskPatch ? "at" : "not found", (unsigned long)HWPrivEDiskPatch);
#endif
}


/*
 *  Initialize everything, returns false on error
 */

bool InitAll(const char *vmdir)
{
	HL("INIT InitAll: checking the ROM");
	// Check ROM version
	if (!CheckROM()) {
		ErrorAlert(STR_UNSUPPORTED_ROM_TYPE_ERR);
		return false;
	}

#if EMULATED_68K
	// Set CPU and FPU type (UAE emulation)
	switch (ROMVersion) {
		case ROM_VERSION_64K:
		case ROM_VERSION_PLUS:
		case ROM_VERSION_CLASSIC:
			CPUType = 0;
			FPUType = 0;
			TwentyFourBitAddressing = true;
			break;
		case ROM_VERSION_II:
			CPUType = PrefsFindInt32("cpu");
			if (CPUType < 2) CPUType = 2;
			if (CPUType > 4) CPUType = 4;
			FPUType = PrefsFindBool("fpu") ? 1 : 0;
			if (CPUType == 4) FPUType = 1;	// 68040 always with FPU
			TwentyFourBitAddressing = true;
			break;
		case ROM_VERSION_32:
			CPUType = PrefsFindInt32("cpu");
			if (CPUType < 2) CPUType = 2;
			if (CPUType > 4) CPUType = 4;
			FPUType = PrefsFindBool("fpu") ? 1 : 0;
			if (CPUType == 4) FPUType = 1;	// 68040 always with FPU
			TwentyFourBitAddressing = false;
			break;
	}
	CPUIs68060 = false;
#endif

	// Load XPRAM
	HL("INIT XPRAM");
	XPRAMInit(vmdir);

	// Load XPRAM default values if signature not found
	if (XPRAM[0x0c] != 0x4e || XPRAM[0x0d] != 0x75
	 || XPRAM[0x0e] != 0x4d || XPRAM[0x0f] != 0x63) {
		D(bug("Loading XPRAM default values\n"));
		memset(XPRAM, 0, 0x100);
		XPRAM[0x0c] = 0x4e;	// "NuMc" signature
		XPRAM[0x0d] = 0x75;
		XPRAM[0x0e] = 0x4d;
		XPRAM[0x0f] = 0x63;
		XPRAM[0x01] = 0x80;	// InternalWaitFlags = DynWait (don't wait for SCSI devices upon bootup)
		XPRAM[0x10] = 0xa8;	// Standard PRAM values
		XPRAM[0x11] = 0x00;
		XPRAM[0x12] = 0x00;
		XPRAM[0x13] = 0x22;
		XPRAM[0x14] = 0xcc;
		XPRAM[0x15] = 0x0a;
		XPRAM[0x16] = 0xcc;
		XPRAM[0x17] = 0x0a;
		XPRAM[0x1c] = 0x00;
		XPRAM[0x1d] = 0x02;
		XPRAM[0x1e] = 0x63;
		XPRAM[0x1f] = 0x00;
		XPRAM[0x08] = 0x13;
		XPRAM[0x09] = 0x88;
		XPRAM[0x0a] = 0x00;
		XPRAM[0x0b] = 0xcc;
		XPRAM[0x76] = 0x00;	// OSDefault = MacOS
		XPRAM[0x77] = 0x01;
	}

	// Set boot volume
	int16 i16 = PrefsFindInt32("bootdrive");
	XPRAM[0x78] = i16 >> 8;
	XPRAM[0x79] = i16 & 0xff;
	i16 = PrefsFindInt32("bootdriver");
	XPRAM[0x7a] = i16 >> 8;
	XPRAM[0x7b] = i16 & 0xff;

#if defined(AMIGA) || defined(__amigaos__)
	// Time zone from the Amiga's settings (xpram_amiga.cpp)
	XPRAMFromHost();
#endif

	// Turn off the ROM's wait for a SCSI startup disk (boot_wait.h; the ROM
	// patch does the same). The loaded value is logged after PatchROM().
	uint8 loaded_wait_flags = XPRAM[BW_XPRAM_FLAGS];
	XPRAM[BW_XPRAM_FLAGS] |= BW_DYNWAIT_OFF;

	// Init drivers
	HL("INIT SonyInit");
	SonyInit();
	HL("INIT DiskInit");
	DiskInit();
	HL("INIT CDROMInit");
	CDROMInit();
	HL("INIT SCSIInit");
	SCSIInit();

#if SUPPORTS_EXTFS
	// Init external file system
	HL("INIT ExtFSInit");
	ExtFSInit();
#endif

#ifdef AMITOSH_VIDLOG
	vlog("INIT drivers done\n");
#endif
	// Init serial ports
	HL("INIT SerialInit");
	SerialInit();

	// Init network
	HL("INIT EtherInit");
	EtherInit();

	// Init Time Manager
	HL("INIT TimerInit");
	TimerInit();

	// Init clipboard
	HL("INIT ClipInit");
	ClipInit();

	// Init ADB
	HL("INIT ADBInit");
	ADBInit();

#ifdef AMITOSH_VIDLOG
	vlog("INIT before audio\n");
#endif
	// Init audio
	HL("INIT AudioInit");
	AudioInit();
#ifdef AMITOSH_VIDLOG
	vlog("INIT after audio\n");
#endif

	// Init video
	HL("INIT VideoInit (opens the window)");
	if (!VideoInit(ROMVersion == ROM_VERSION_64K || ROMVersion == ROM_VERSION_PLUS || ROMVersion == ROM_VERSION_CLASSIC))
		return false;

	// Set default video mode in XPRAM
	XPRAM[0x56] = 0x42;	// 'B'
	XPRAM[0x57] = 0x32;	// '2'
	const monitor_desc &main_monitor = *VideoMonitors[0];
	XPRAM[0x58] = uint8(main_monitor.depth_to_apple_mode(main_monitor.get_current_mode().depth));
	XPRAM[0x59] = 0;

#if EMULATED_68K
	// Init 680x0 emulation (this also activates the memory system which is needed for PatchROM())
	HL("INIT Init680x0");
	if (!Init680x0())
		return false;
#endif

	// Install ROM patches
	HL("INIT PatchROM");
	if (!PatchROM()) {
		ErrorAlert(STR_UNSUPPORTED_ROM_TYPE_ERR);
		return false;
	}
	log_xpram_startup("INIT", loaded_wait_flags);

#if ENABLE_MON
	// Initialize mon
	mon_init();
	mon_read_byte = mon_read_byte_b2;
	mon_write_byte = mon_write_byte_b2;
#endif

	return true;
}


/*
 *  Deinitialize everything
 */

void ExitAll(void)
{
#if ENABLE_MON
	// Deinitialize mon
	mon_exit();
#endif

	// Save XPRAM
	HL("QUIT step: ExitAll");
	log_xpram_startup("QUIT", XPRAM[BW_XPRAM_FLAGS]);
	HL("QUIT step: XPRAMExit (saves XPRAM)");
	XPRAMExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after XPRAM\n");
#endif

	// Exit video
	HL("QUIT step: VideoExit (window/screen closes)");
	VideoExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after Video\n");
#endif

	// Exit audio
	HL("QUIT step: AudioExit");
	AudioExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after Audio\n");
#endif

	// Exit ADB
	HL("QUIT step: ADBExit");
	ADBExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after ADB\n");
#endif

	// Exit clipboard
	HL("QUIT step: ClipExit (clipboard process)");
	ClipExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after Clip\n");
#endif

	// Exit Time Manager
	HL("QUIT step: TimerExit");
	TimerExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after Timer\n");
#endif

	// Exit serial ports
	HL("QUIT step: SerialExit");
	SerialExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after Serial\n");
#endif

	// Exit network
	HL("QUIT step: EtherExit");
	EtherExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after Ether\n");
#endif

#if SUPPORTS_EXTFS
	// Exit external file system
	HL("QUIT step: ExtFSExit");
	ExtFSExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after ExtFS\n");
#endif
#endif

	// Exit drivers
	HL("QUIT step: SCSIExit");
	SCSIExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after SCSI\n");
#endif
	HL("QUIT step: CDROMExit");
	CDROMExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after CDROM\n");
#endif
	HL("QUIT step: DiskExit");
	DiskExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after Disk\n");
#endif
	HL("QUIT step: SonyExit");
	SonyExit();
#if defined(AMITOSH_VIDLOG) || defined(AMITOSH_QUITLOG)
	kvlog("EXIT after Sony\n");
#endif
}


/*
 *  Display error/warning alert given the message string ID
 */

void ErrorAlert(int string_id)
{
	ErrorAlert(GetString(string_id));
}

void WarningAlert(int string_id)
{
	WarningAlert(GetString(string_id));
}
