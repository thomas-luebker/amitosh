<p align="center"><img src="icon/amitosh.png" alt="Amitosh icon" width="96"></p>

# Amitosh

**A Macintosh 68k environment for AmigaOS 3.x.** Amitosh runs Mac OS 7.5 up to
Mac OS 8.1 with the Mac's code executing **natively on the Amiga's own 68k CPU**,
not through an instruction emulator. It is built on the core of
[Basilisk II](https://github.com/cebix/macemu) and takes its Amiga-side
approach (video, patches, memory, idle time) from ShapeShifter, the Mac
emulator many Amiga users ran in the 1990s.

Website: **https://amitosh.amiga-imager.com**

> **Status: 0.2.0, first preview.** This is test software. Expect bugs, and
> expect some of them to take the whole Amiga down. Use it on a machine where a
> crash costs you nothing, and keep backups of your Mac disk images.

## What it does

- Boots Mac OS 7.5.5, 8.0 and 8.1 from a hard disk image, in a window on
  Workbench or on its own screen, at 1, 8, 16 or 32 bit colour through
  CyberGraphX / Picasso96.
- Shows every Amiga drive inside the Mac as one volume called **Amiga**.
- Mounts CD and floppy images while the Mac runs (**Amitosh Control**, a small
  Mac application that ships with it; hard disk images too, but that is untested).
- Gives the Mac internet access through the Amiga's own TCP/IP stack, with no
  network card (`ether nat`).
- Paula sound, a **First Boot Assistant**, and settings windows in both MUI and
  GadTools.
- No MMU needed anywhere, so accelerators without one (PiStorm/Emu68,
  Vampire) are targets from the start.

Mac OS 8.5 and later are PowerPC-only and out of scope.

## Requirements

- **CPU:** 68020 or better. There are builds for 68020, 68040 and 68060, and a
  small launcher picks the right one. 68040/68060 recommended. **No MMU
  needed.** No FPU should be needed either (all builds are soft-float, and the
  Mac only gets an FPU when there is one), but that has never been run.
- **AmigaOS 3.x.** All of our own testing is on AmigaOS 3.2.3.
- **Display:** a window on the Workbench screen, or an own screen. Colour needs a
  graphics card with CyberGraphX or Picasso96.
- **Memory:** Fast RAM for the Mac (8 MB by default, the assistant suggests a
  quarter of your free Fast RAM) plus 1 MB for the ROM, and about 4 MB left over
  for AmigaOS. 16 KB at the bottom of Chip RAM are reserved (see below).
- **Network (optional):** a running TCP/IP stack (Roadshow, AmiTCP, Miami, ...)
  for the built-in NAT mode.
- **A Mac ROM and Mac OS of your own.** You need a ROM image from a Mac you own
  (1 MB, from the Quadra/Centris family, for example Quadra 700, 900 or 950;
  ROM version `067C`) and a copy of Mac OS 7.5 to 8.1. **Neither is included,
  distributed or linked here.** Please do not attach ROMs or Mac OS images to
  issues.

### What has actually been tested

| Machine | What ran there |
|---|---|
| Amigo emulator, 68060, AmigaOS 3.2.3 | most of our testing: Mac OS 7.5.5, 8.0 and 8.1 |
| FS-UAE, 68040 without MMU | Mac OS 8.0, all 0.2.0 features |
| A1200 with PiStorm CM4 / Emu68 (a tester) | Mac OS 8.1 to the desktop since 0.1.13; with 0.1.19 a benchmark at **85 to 107 % of ShapeShifter's speed** on the same machine. 0.2.0 not yet run there |
| MiSTer BigMig | one report: crash with Guru `80000004`, unexplained |
| Classic 68040/68060 boards, Vampire, 68020/68030 | **not tested yet** |

We have not run Amitosh on a real Amiga ourselves. Reports from real hardware
are the most useful thing you can send.

## Install and first start

1. Unpack `Amitosh-0.2.0-preview.lha` and drag the **Amitosh** drawer anywhere. There is
   no installer and nothing else to install.
2. Run **Prepare Amitosh** once. It reserves the bottom of Chip RAM, which the
   Mac's low memory needs, and restarts the Amiga (it asks first). Run it again
   after every power-off; without it Amitosh refuses to start. It uses
   ReserveLow (16 KB), or the older PrepareEmul method (8 KB) when the system
   itself lies in low Chip RAM. Hold the left mouse button while the Amiga
   starts, or turn Caps Lock on, and it does nothing.
   Optional: copy it to `C:PrepareAmitosh` and make `C:PrepareAmitosh QUIET`
   the first line of `S:Startup-Sequence` (back that file up first).
   `PrepareAmitosh CHECK` only reports (return code 5 when not reserved).
3. Put your Mac ROM in the Amitosh drawer, or in `Work:`, `Data:` or `SYS:`
   (top level or one drawer down).
4. Start **Amitosh**. On the first start the **First Boot Assistant** walks
   through ROM, Mac OS disk (an existing image, or a new empty one plus an
   installer CD image), display, memory, sound and network, then starts the
   Mac. Use a window for the first try. Later starts open the settings window.

The drawer contains:

| Icon | Does |
|---|---|
| Amitosh | starts Amitosh (MUI settings if MUI is installed, else GadTools) |
| Amitosh Settings (MUI) / (GadTools) | the settings window in that toolkit |
| First Boot Assistant | runs the assistant again |
| Prepare Amitosh | reserves low Chip RAM, once per power-on |

From a Shell: `Amitosh [ASSISTANT] [GADTOOLS]`. Settings are stored in
`ENVARC:Amitosh_prefs` (and `ENV:Amitosh_prefs`).

**Quit** with Special > Shut Down in the Mac, so the Mac writes its disks. The
window's close gadget and Ctrl + Left Alt + Left Shift + Q also quit, but do not
let the Mac save anything.

### The Amiga's drives on the Mac

With the default setting (`extfs *`, button **All Amiga drives** on the Disks
page) the Mac shows a volume called **Amiga** in which every mounted Amiga
volume (Work, RAM Disk, a CD, a USB stick ...) is a folder. Copy files both
ways in the Finder. Amitosh Control sits in the root of that volume. A drive
inserted while the Mac runs appears after you close and reopen the Finder
window. Settings saved by older versions (a single shared drawer such as
`WORK:`) keep working; press **All Amiga drives** and Save to switch.

### Amitosh Control and the Mount tab

Amitosh Control is a classic Mac application with four tabs: **Info**,
**Benchmark**, **Mount** and **Agent**. The Mount tab browses anything the Amiga
can see (local disks, USB, network shares) and mounts disk images while the Mac
runs: images are marked `[I]` and listed first; double-click one, or select it
and press Return or Mount. **Mount R/W** makes floppy and hard disk images
writable; CDs are always read-only. Details: [docs/MACAGENT.md](docs/MACAGENT.md).

### Network

Choose **Built-in (uses your TCP/IP stack)** as the network card (pref
`ether nat`). On the Mac, open Control Panels > TCP/IP, connect via Ethernet,
configure "Using DHCP Server", and say Yes when Mac OS asks to make TCP/IP
active (it ships inactive). The Mac gets 10.0.2.15, router 10.0.2.2, name
server 10.0.2.3.

Browsers of that era (Netscape Navigator 3.01 comes with Mac OS 8) **cannot
open HTTPS sites**. Use plain-HTTP sites made for old machines, such as
http://frogfind.com/, http://68k.news/ and http://info.cern.ch/. This was seen
working in the Amigo emulator (Mac OS 8.0 and 8.1, about 50 KB/s), not yet on real
hardware. SANA-II network cards are supported in the code but have never been
run.

### Hidden settings

Most experimental options are not in the settings windows. They are listed,
with defaults and what each was tested on, in
[dist-src/TESTGUIDE.txt](dist-src/TESTGUIDE.txt) ("All hidden settings"), and
the full list of pref names is in
[src/basilisk/prefs_items.cpp](src/basilisk/prefs_items.cpp). Leave
`supervisor` off.

## Reporting bugs

Please open an issue at https://github.com/thomas-luebker/amitosh/issues with:

- what you did and what you saw (a photo helps), and how you started Amitosh
  (icon or Shell);
- Amiga model, CPU or accelerator and its software version, RAM, graphics card
  and driver, AmigaOS version;
- ROM file name, Mac OS version, disk image size;
- `ENVARC:Amitosh_prefs`;
- the logs, copied **before** you restart the Amiga:

| File | Contents |
|---|---|
| `SYS:Amitosh-Host.log` | important lines and a status block every 30 s; survives a reset (`SYS:Amitosh-Host.old` is the run before) |
| `RAM:Amitosh-Host.log` | everything; lost at a reset. After a freeze, wait 30 s and copy it |
| `RAM:Amitosh-Mac.log` | the Mac side (Amitosh Control and the host channel) |
| `Amitosh/CPU/Amitosh.crash` | written after a crash, if there is one |

For speed problems, turn the sampling profiler on: add the line `profile true`
to `ENV:Amitosh_prefs` and `ENVARC:Amitosh_prefs` while Amitosh is not running
(it is off by default; settings saved by a 0.1.18 to 0.2.0 test build may still
have it on). It adds `PROF` and `CPU` lines to the log. To turn logging off,
create `ENVARC:Amitosh-NoLog` and restart the Amiga.

## New in 0.2.0

| Change | Verified where |
|---|---|
| Faster calls from the Mac to the Amiga on 68040/68060 (F-line words instead of `$71xx` EmulOps, which Emu68 traced at about 19 ms each). Came in 0.1.19; `oldemulops true` goes back | PiStorm/Emu68 (tester, 0.1.19): 85 to 107 % of ShapeShifter, was 10 to 36 %. Emulators: Amigo 68060, FS-UAE 68040 |
| Fix for a freeze when the Mac closes the serial port (seen in a PiStorm log): every wait is now bounded and logged as `SERIAL` lines | Amigo and FS-UAE: serial open and close through a print job, no hang. The original freeze on PiStorm: **not yet confirmed fixed** |
| All Amiga drives in the Mac volume "Amiga" (`extfs *`, new default) | FS-UAE 68040 and Amigo 68060, Mac OS 8.0: drives listed, copies both ways |
| Mount tab: images marked `[I]`, double-click or Return mounts | FS-UAE 68040 and Amigo 68060: floppy image mount and eject; CD image with Return on FS-UAE |
| Crash report `Amitosh.crash` capped at 2 MB, smaller on a nearly full disk (an FS-UAE crash once left a 1.4 GB file) | host tests only |

## Known problems

- **Mac OS 8.1 can reset the whole Amiga** at boot while the installer's two
  Startup Items (Mac OS Setup Assistant, ConvertAICK) are present. Move them to
  "Disabled Startup Items". Cause unknown.
- **Mac OS 8.1 Special > Restart** gives a Sad Mac (`0000000F` / `0000000A`); Shut Down works.
- Settlers II shows a blank window on Mac OS 8.1 (it reaches its menu on 8.0).
  CD games need "No CD-ROM" off (`nocdrom false`).
- Opening the PPP control panel on Mac OS 8.0 crashed the Mac on FS-UAE (also
  in 0.1.19).
- With the older **PrepareEmul** reservation our emulated test Amiga hung at the quit hotkey;
  quit with Shut Down. The `A1200` switch of Prepare Amitosh hangs that machine at
  its restart: do not use it.
- **Own screen:** size changes from the Monitors control panel
  (`screenswitch`, off) hang; other programs' requesters can hang the Amiga
  while the Mac is on its own screen. Use a window if that happens.
- **Supervisor mode** (`supervisor`, off, experimental): Mac OS 8.0 bombs.
- The Mac uses 100 % CPU when idle unless "Sleep when idle" (experimental) is on.
- Mac OS 8's Shared Library Manager is handled on a 68060; on a 68040 it is
  untested (remove that extension if the Mac freezes).
- A hard disk image with several partitions mounts only the first; mounting a
  hard disk image at run time has not been tested.
- A Workbench screen too small for the window shows only its top left part.
- Never run: AHI sound, SANA-II network cards, the ARexx scripts in
  `Amitosh/Scripts`.

The full working list is [docs/BACKLOG.md](docs/BACKLOG.md).

## Roadmap

- **0.2.1:** drag and drop from Workbench onto the Amitosh window (files copied
  to the Mac, disk images mounted), and the clipboard in both directions for
  text.
- **Quality of life, not scheduled:** a "Send report" button, a clean quit from
  the close gadget, the Mac clock set from the Amiga, window/fullscreen hotkey,
  starting a `.hfv` by double-click, printing, automatic German keymap, mouse
  wheel, clearer error messages.
- **Later:** seamless windows (Mac application windows directly on Workbench),
  QuickDraw acceleration.

## Building from source

### Toolchain

- [bebbo's amiga-gcc](https://github.com/bebbo/amiga-gcc) (GCC 6.5) with its
  NDK, which also installs vasm (`vasmm68k_mot`). The Makefile looks for it in
  `~/opt/amiga`; point it elsewhere with `TOOLCHAIN=/path/to/prefix` (on the
  `make` command line or in the environment).
- For `make test`: a host C/C++ compiler (`cc`, `c++`) and Python 3.

### Third-party headers (not in this repository)

`vendor/` is git-ignored. The build expects these headers there:

| Files | Source |
|---|---|
| `vendor/include/devices/sana2.h`, `sana2specialstats.h` | AmigaOS 3.2 NDK, folder `SANA+RoadshowTCP-IP/include` |
| `vendor/include/devices/ahi.h`, `libraries/ahi_sub.h`, and `ahi*.h` from `clib/`, `proto/`, `inline/`, `defines/` | AHI developer files, Aminet `driver/audio/m68k-amigaos-ahidev.lha` (amiga-gcc: `make sdk=ahi`) |
| `vendor/include/cybergraphx/cybergraphics.h` (also copied to `cybergraphics/`), and `cybergraphics*.h` from `clib/`, `proto/`, `inline/` | CyberGraphX developer kit, Aminet `dev/misc/CGraphX-DevKit.lha` (amiga-gcc: `make sdk=cgx`, which also generates the GCC inlines) |
| `vendor/mui/libraries/mui.h`, `clib/muimaster_protos.h`, `proto/muimaster.h`, `inline/muimaster.h` | MUI 3.8 developer files, Aminet `dev/mui/mui38dev.lha`. Its `inline/muimaster.h` does not compile with GCC 6; a rewritten one is in [amipkg](https://github.com/thomas-luebker/amipkg) under `vendor/mui/include` |

If `vendor/include` is missing, `make` runs `scripts/fetch-headers.sh`, which
copies the files from existing installs. Its default locations are the
maintainer's, so set:

- `SANA_INC`: the NDK folder above;
- `SDK_INC`: an include tree with the AHI and CyberGraphX headers, for example
  `<toolchain>/m68k-amigaos/include` after `make sdk=ahi` and `make sdk=cgx` in
  the amiga-gcc source tree;
- `MUI_INC`: a tree with the MUI `libraries/`, `clib/`, `proto/`, `inline/`.

Or copy the files into `vendor/` by hand.

### Build and test

    make CPU=68020        # or 68040, 68060 (default 68040)
    make test             # host-side tests; every one must pass

The result is `build/<cpu>/Amitosh`, plus `PrepareEmul` (shipped as Prepare
Amitosh) and `Launcher`. `scripts/package.sh 0.2.0` builds all three CPUs and
the release archive (it needs an LhA archiver; see
[docs/RELEASE.md](docs/RELEASE.md)).

Inherited sources are Latin-1; keep that encoding when editing.

### Repository layout

| Path | Contents |
|---|---|
| `src/basilisk/` | Basilisk II core and AmigaOS port, modified for Amitosh |
| `src/amiga/` | new code: settings windows and assistant (`gui/`), launcher, Prepare Amitosh |
| `tools/macagent/` | Amitosh Control, the Mac-side application |
| `tools/amitoshctl/` | scripts that drive Amitosh Control from outside |
| `tests/` | host-side tests |
| `upstream/shapeshifter/` | unmodified ShapeShifter 3.11 source, for reference |
| `docs/` | design, GUI, backlog, release notes, ShapeShifter study notes |

## Licence and credits

GPL v2 or later, as Basilisk II ([COPYING](COPYING)). Provenance of every part
is in [NOTICE.md](NOTICE.md); sources studied are in
[docs/REFERENCES.md](docs/REFERENCES.md).

- **Christian Bauer** for [Basilisk II](https://github.com/cebix/macemu) (the
  core, GPL) and [ShapeShifter](https://aminet.net/package/misc/emu/ShapeShifter_src)
  (ISC; the 3.11 source is kept unmodified in `upstream/shapeshifter/`, and
  several parts are ported from it).
- **Dirk-Michael Brosig**, co-author of ShapeShifter's PrepareEmul.
- **Laine Jones** for the [ShapeShifter continuation](https://github.com/lainejones/ShapeShifter),
  source of ReserveLow and several fixes (ISC).
- The [kanjitalk755 fork of macemu](https://github.com/kanjitalk755/macemu) for
  Time Manager and ADB fixes (GPL).
- Martin Blom (AHI), phase5 (CyberGraphX) and Stefan Stuntz (MUI) for the
  developer headers the build uses.

Mac OS and the Macintosh ROMs are Apple's and are not part of this project.

## Links

- Website: https://amitosh.amiga-imager.com
- Issues: https://github.com/thomas-luebker/amitosh/issues
