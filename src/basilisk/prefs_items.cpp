/*
 *  prefs_items.cpp - Common preferences items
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

#include "sys.h"
#include "prefs.h"


// Common preferences items (those which exist on all platforms)
// Except for "disk", "floppy", "cdrom", "scsiX", "screen", "rom" and "ether",
// these are guaranteed to be in the prefs.
prefs_desc common_prefs_items[] = {
	{"displaycolordepth", TYPE_INT32, false, "display color depth"},
	{"disk", TYPE_STRING, true,       "device/file name of Mac volume"},
	{"floppy", TYPE_STRING, true,     "device/file name of Mac floppy drive"},
	{"cdrom", TYPE_STRING, true,      "device/file names of Mac CD-ROM drive"},
	{"extfs", TYPE_STRING, false,     "root path of ExtFS"},
	{"scsi0", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 0"},
	{"scsi1", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 1"},
	{"scsi2", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 2"},
	{"scsi3", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 3"},
	{"scsi4", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 4"},
	{"scsi5", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 5"},
	{"scsi6", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 6"},
	{"screen", TYPE_STRING, false,    "video mode"},
	{"seriala", TYPE_STRING, false,   "device name of Mac serial port A"},
	{"serialb", TYPE_STRING, false,   "device name of Mac serial port B"},
	{"ether", TYPE_STRING, false,     "device name of Mac ethernet adapter"},
	{"etherconfig", TYPE_STRING, false,"path of network config script"},
	{"udptunnel", TYPE_BOOLEAN, false, "tunnel all network packets over UDP"},
	{"udpport", TYPE_INT32, false,    "IP port number for tunneling"},
	{"redir", TYPE_STRING, true,      "port forwarding for slirp"},
	{"rom", TYPE_STRING, false,       "path of ROM file"},
	{"bootdrive", TYPE_INT32, false,  "boot drive number"},
	{"bootdriver", TYPE_INT32, false, "boot driver number"},
	{"ramsize", TYPE_INT32, false,    "size of Mac RAM in bytes"},
	{"frameskip", TYPE_INT32, false,  "number of frames to skip in refreshed video modes"},
	{"log", TYPE_BOOLEAN, false,      "write RAM:Amitosh-Host.log (init steps, heartbeat)"},
	{"modelid", TYPE_INT32, false,    "Mac Model ID (Gestalt Model ID minus 6)"},
	{"cpu", TYPE_INT32, false,        "CPU type (0 = 68000, 1 = 68010 etc.)"},
	{"fpu", TYPE_BOOLEAN, false,      "enable FPU emulation"},
	{"nocdrom", TYPE_BOOLEAN, false,  "don't install CD-ROM driver"},
	{"agent", TYPE_BOOLEAN, false,    "enable the host channel for the Amitosh Agent Mac application"},
	{"maclog", TYPE_STRING, false,    "file the Mac agent logs to (default RAM:Amitosh-Mac.log)"},
	{"maccmd", TYPE_STRING, false,    "command file the Mac agent polls (default RAM:Amitosh-Mac.cmd)"},
	{"remote", TYPE_BOOLEAN, false,   "allow remote control of the Mac from the Amiga side (default false; needs agent)"},
	{"hostcmd", TYPE_STRING, false,   "remote control command file (default RAM:Amitosh-Host.cmd)"},
	{"hostreply", TYPE_STRING, false, "remote control reply files, \".<id>\" is appended (default RAM:Amitosh-Reply)"},
	{"nosound", TYPE_BOOLEAN, false,  "don't enable sound output"},
	{"noclipconversion", TYPE_BOOLEAN, false, "don't convert clipboard contents"},
	{"clipboard", TYPE_BOOLEAN, false, "text clipboard shared between the Mac and the Amiga (clipboard.device unit 0)"},
	{"appdrop", TYPE_BOOLEAN, false,  "files and disk images dropped from Workbench onto the Mac window (window mode)"},
	{"wheel", TYPE_BOOLEAN, false,    "the mouse wheel scrolls Mac windows (clicks on the scroll arrows of the active window)"},
	{"wheellines", TYPE_INT32, false, "lines (arrow clicks) per step of the mouse wheel, 1-10 (default 3)"},
	{"dropdir", TYPE_STRING, false,   "drawer for files dropped on the Mac window (default: Dropped in the shared drawer)"},
	{"nogui", TYPE_BOOLEAN, false,    "disable GUI"},
	{"gadtools", TYPE_BOOLEAN, false, "use the GadTools settings window even if MUI is installed"},
	{"assistant", TYPE_BOOLEAN, false, "run the first-boot assistant"},
	{"fastflush", TYPE_BOOLEAN, false, "Mac cache flushes (BlockMove, _HWPriv, CacheFlush) call exec directly instead of trapping"},
	{"flushlines", TYPE_INT32, false, "with fastflush: flush ranges up to this many bytes line by line instead of the whole cache (0 = off, the default; -1 = 4096 on a 68060, 0 elsewhere; experimental)"},
	{"directaline", TYPE_BOOLEAN, false, "take Mac system calls with our own CPU vector instead of exec's trap handler"},
	{"directtraps", TYPE_INT32, false, "Mac system calls and privileged instructions on our own CPU vectors (0 off, the default; 1 on; -1 = on with a 68060; experimental)"},
	{"oldemulops", TYPE_BOOLEAN, false, "call the host with the old $71xx words (slow on PiStorm/Emu68)"},
	{"supervisor", TYPE_BOOLEAN, false, "experimental: run Mac code in 68k supervisor mode, as ShapeShifter does"},
	{"supervisorstage", TYPE_INT32, false, "debugging: 1 = patches only, 2 = hooks but user mode, 3 = supervisor mode"},
	{"privinline", TYPE_BOOLEAN, false, "replace the Mac's \"save SR, mask interrupts\" instructions by a call without a trap (faster)"},
	{"privlog", TYPE_BOOLEAN, false, "debugging: log the privileged instructions the Mac executes"},
	{"diskcache", TYPE_INT32, false, "KB of read cache for disk image files, 2 KB chunks, e.g. 1024 (experimental); 0 = off"},
	{"disktrace", TYPE_BOOLEAN, false, "debugging: write the boot's disk transfers to RAM:Amitosh-DiskTrace.txt"},
	{"alinetest", TYPE_INT32, false, "debugging: time this many A-line traps both ways at start (host log)"},
	{"tickirq", TYPE_BOOLEAN, false, "60 Hz from a software interrupt, missed periods are added to the Mac's Ticks (experimental)"},
	{"irqhold", TYPE_BOOLEAN, false, "no emulated interrupts in host code after it has run Mac code (experimental)"},
	{"nestirq", TYPE_BOOLEAN, false, "further emulated interrupts while one is being served (experimental)"},
	{"exacttimer", TYPE_BOOLEAN, false, "Time Manager tasks run when due, on the E clock (experimental)"},
	{"profile", TYPE_BOOLEAN, false, "sampling profiler: PROF and CPU lines in the host log (needs log)"},
	{"morepatches", TYPE_BOOLEAN, false, "LocalTalk wait loop and SCSIDispatch patches (experimental)"},
	{"diskthread", TYPE_BOOLEAN, false, "disk image reads and writes run in their own process (experimental)"},
	{"keylayout", TYPE_STRING, false, "Mac keyboard layout: auto (from the Amiga keymap), mac (leave it), or a KCHR number"},
	{"idlesleep", TYPE_BOOLEAN, false, "give the CPU back to AmigaOS while the Mac is idle"},
	{"idlewait", TYPE_BOOLEAN, false, "old name of idlesleep, ignored (saved settings had it false before it became the default)"},
	{"modeswitch", TYPE_BOOLEAN, false, "let the Mac change colour depth (1 to 32 bit) in the Monitors control panel"},
	{"resswitch", TYPE_BOOLEAN, false, "with modeswitch: let the Mac change the resolution too"},
	{"scale2x", TYPE_BOOLEAN, false, "a window shows a small Mac size (512x342, 640x480) twice as large if it fits the Workbench"},
	{"screenswitch", TYPE_BOOLEAN, false, "experimental: switching on an own screen too (can hang the Amiga)"},
	{"directvideo", TYPE_BOOLEAN, false, "draw into card memory in more cases and repaint only what changed"},
	{"nodirect", TYPE_INT32, false, "1 = never draw straight into card memory (use the chunky presenter); 2 = the same, but with directvideo the presenter may"},
	{"qdaccel", TYPE_BOOLEAN, false, "QuickDraw fills, inverts and screen scrolls on the graphics card when the Mac draws straight into it (own RTG screen)"},
	{"qdaccelmin", TYPE_INT32, false, "qdaccel: fills smaller than this many bytes stay with the Mac's CPU (copies and inverts: half)"},
	{"extfstrace", TYPE_INT32, false, "debugging: 1 = keep the last calls to the shared volume; the remote STATUS writes them to RAM:Amitosh-ExtFS.txt"},
	{"soundtrace", TYPE_INT32, false, "debugging: log the first N calls Mac OS makes to the sound output component"},
	{"qdaccellog", TYPE_INT32, false, "debugging: log the first N QuickDraw BitBlt calls the host sees"},
	{"runsecs", TYPE_INT32, false, "debugging: quit cleanly after this many seconds"},
	{"freezetest", TYPE_INT32, false, "debugging: this many seconds after the Mac started, stop it for 45 s (freeze report test)"},
	{"hangtest", TYPE_INT32, false, "debugging: this many seconds after the Mac started, hang it for good with interrupts off (N: privileged-instruction loop, -N: plain loop; forced quit test)"},
	{"tickstalltest", TYPE_INT32, false, "debugging: this many seconds after the start, the 60 Hz process waits an hour for one timer request (forced quit test)"},
	{"timerstalltest", TYPE_INT32, false, "debugging: this many seconds after the display opened, one refresh timer request does not come back (watchdog test)"},
	{"nattest", TYPE_INT32, false, "debugging: 1 = run the NAT self-test (needs a vlog build)"},
	{"chunkytest", TYPE_INT32, false, "debugging: 1 = colour windows and screens never draw"},
	{"refreshidle", TYPE_INT32, false, "colour window/screen refresh: percent of the CPU for finding changes while nothing happens"},
	{"refreshboot", TYPE_INT32, false, "... while the Mac boots (until it idles for the first time)"},
	{"refreshbusy", TYPE_INT32, false, "... after input or while the picture moves; 0 = compare the whole frame at every tick (before 0.2.4)"},
	{"jit", TYPE_BOOLEAN, false,         "enable JIT compiler"},
	{"jitfpu", TYPE_BOOLEAN, false,      "enable JIT compilation of FPU instructions"},
	{"jitdebug", TYPE_BOOLEAN, false,    "enable JIT debugger (requires mon builtin)"},
	{"jitcachesize", TYPE_INT32, false,  "translation cache size in KB"},
	{"jitlazyflush", TYPE_BOOLEAN, false, "enable lazy invalidation of translation cache"},
	{"jitinline", TYPE_BOOLEAN, false,   "enable translation through constant jumps"},
	{"jitblacklist", TYPE_STRING, false, "blacklist opcodes from translation"},
	{"keyboardtype", TYPE_INT32, false, "hardware keyboard type"},
	{NULL, TYPE_END, false, NULL} // End of list
};


/*
 *  Set default values for preferences items
 */

void AddPrefsDefaults(void)
{
	SysAddSerialPrefs();
	PrefsAddBool("udptunnel", false);
	PrefsAddInt32("udpport", 6066);
	PrefsAddInt32("bootdriver", 0);
	PrefsAddInt32("bootdrive", 0);
	PrefsAddInt32("ramsize", 8 * 1024 * 1024);
	PrefsAddInt32("frameskip", 2);
	PrefsAddInt32("modelid", 14);	// Quadra 900 (the 32-bit clean 067C ROMs are Quadra ROMs; every guest test ran with 14)
	PrefsAddInt32("cpu", 3);		// 68030
	PrefsAddInt32("displaycolordepth", 0);
	PrefsAddBool("fpu", false);
	PrefsAddBool("log", false);
	PrefsAddBool("nocdrom", false);
	PrefsAddBool("agent", true);
	PrefsAddBool("remote", false);
	PrefsAddBool("nosound", false);
	PrefsAddBool("noclipconversion", false);
	PrefsAddBool("clipboard", true);
	PrefsAddBool("appdrop", true);
	PrefsAddBool("wheel", true);
	PrefsAddInt32("wheellines", 3);
	PrefsAddBool("nogui", false);
	PrefsAddBool("gadtools", false);
	PrefsAddBool("assistant", false);
	PrefsAddBool("fastflush", true);
	PrefsAddInt32("flushlines", 0);
	PrefsAddBool("directaline", false);
	PrefsAddInt32("directtraps", 0);
	PrefsAddInt32("alinetest", 0);
	PrefsAddBool("diskthread", false);		// off until it has run on the hardware concerned
	PrefsAddBool("oldemulops", false);
	PrefsAddBool("supervisor", false);
	PrefsAddBool("tickirq", false);			// off until it has run on a guest
	PrefsAddBool("irqhold", false);
	PrefsAddBool("nestirq", false);
	PrefsAddBool("exacttimer", false);
	PrefsAddBool("morepatches", false);
	PrefsAddBool("profile", false);			// off for releases; testers turn it on with "profile true"
	PrefsAddInt32("supervisorstage", 3);
	PrefsAddBool("privinline", false);	// A4000 68060: no measurable gain (boot, benchmark); untested where traps cost more (Emu68)
	PrefsAddBool("privlog", false);
	PrefsAddBool("disktrace", false);
	PrefsAddInt32("diskcache", 0);		// A4000, 7.5.5, 1024: Finder as fast, settled 0.5 s sooner; off until it has seen more machines and writes
	// Patch SynchIdleTime. On since 0.2.2 (7.5.5, 8.0, 8.1 on FS-UAE). Under the old name
	// "idlewait" it was off and every saved configuration holds "idlewait false", so the
	// new name starts everyone with the new default; the old item is ignored.
	PrefsAddBool("idlesleep", true);
	PrefsAddInt32("chunkytest", 0);
	PrefsAddInt32("refreshidle", 4);
	PrefsAddInt32("refreshbusy", 50);
	PrefsAddInt32("refreshboot", 10);
	PrefsAddInt32("nattest", 0);
	PrefsAddInt32("runsecs", 0);
	PrefsAddInt32("nodirect", 0);
	PrefsAddBool("directvideo", false);
	PrefsAddBool("qdaccel", true);
	PrefsAddInt32("qdaccelmin", 256);
	PrefsAddInt32("qdaccellog", 0);
	PrefsAddInt32("soundtrace", 0);
	PrefsAddInt32("extfstrace", 0);
	PrefsAddBool("modeswitch", true);
	PrefsAddBool("resswitch", true);
	PrefsAddBool("screenswitch", false);
	PrefsAddBool("scale2x", false);
	
#if USE_JIT
	// JIT compiler specific options
	PrefsAddBool("jit", true);
	PrefsAddBool("jitfpu", true);
	PrefsAddBool("jitdebug", false);
	PrefsAddInt32("jitcachesize", 8192);
	PrefsAddBool("jitlazyflush", true);
	PrefsAddBool("jitinline", true);
#else
	PrefsAddBool("jit", false);
#endif

    PrefsAddInt32("keyboardtype", 5);
}
