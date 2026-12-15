<p align="center"><img src="icon/amitosh.png" alt="Amitosh icon" width="96"></p>

# Amitosh

**A Macintosh 68k environment for AmigaOS 3.x.** Amitosh runs Mac OS 7.5 up to
Mac OS 8.1 with the Mac's code executing **natively on the Amiga's own 68k CPU**,
not through an instruction emulator. It is built on the core of
[Basilisk II](https://github.com/cebix/macemu) and takes its Amiga-side
approach (video, patches, memory, idle time) from ShapeShifter, the Mac
emulator many Amiga users ran in the 1990s.

Website: **https://amitosh.amiga-imager.com**

> **Status: 0.2.4, preview.** This is test software. Expect bugs, and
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
- Shares the **clipboard** (text) between the Mac and the Amiga, and takes
  **icons dropped from Workbench** onto the Mac window: disk images are
  mounted, other files are copied to the Mac (new in 0.2.1).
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
| FS-UAE, 68040 without MMU | Mac OS 8.0, all 0.2.0 features; 0.2.1 release test on Mac OS 8.0 and 8.1: cold boots, Restart, PRAM, PPP, Netscape over `ether nat` |
| Amigo emulator, 68060 (0.2.1) | clipboard both ways and drag and drop, Mac OS 8.0 and 7.5.5; 0.2.1 release re-check |
| FS-UAE 68040 and Amigo 68060 (0.2.2) | release test: 20 cold boots (8.0, 8.1), every way to quit, repeated start/quit, Restart and PRAM, Setup Assistant, PPP, `ether nat`, drag and drop, clipboard, Send report, freeze report, start-up errors, idle sleep |
| FS-UAE 68040/68030/68020 and Amigo 68060 (0.2.3) | release test: 20 cold boots (8.0, 8.1), 7.5.5 on all three builds, every way to quit, forced quit of a hung Mac, Restart and PRAM, Setup Assistant, PPP, `ether nat`, drag and drop, clipboard, umlaut file names, Mount tab, Send report, freeze report, start-up errors, idle sleep, wheel, full screen hotkey, `.hfv` double-click |
| FS-UAE, 68020 and 68030 without MMU | since 0.2.2 the 68020 build reaches the Finder (Mac OS 7.5.5) |
| **A4000, TF4060 (68060 at 50 MHz), ZZ9000, AmiGUS, AmigaOS 3.2.3, Roadshow** (ours, 0.2.3 and 0.2.4) | Mac OS 7.5.5 and 8.1 in a window and on own 8/15/16/32-bit screens; AHI (AmiGUS) and Paula sound; `ether nat` with Netscape 3; clipboard, drag and drop, umlaut names, German keys; every way to quit; benchmark against ShapeShifter 3.11 |
| **A1200, TF1260 (68060 at 50 MHz), P-Vision** (ours, 0.2.4 work build) | Mac OS 8.0 to the Finder in a 640x480 window and on an own 640x480 8-bit screen, Paula sound, shared volume, clean Shut Down. Not yet: 8.1, AHI, settings windows, a start from the icon |
| A1200 with PiStorm CM4 / Emu68 (a tester) | Mac OS 8.1 to the desktop since 0.1.13; with 0.1.19 a benchmark at **85 to 107 % of ShapeShifter's speed** on the same machine. 0.2.0 not yet run there |
| MiSTer BigMig | one report: crash with Guru `80000004`, unexplained |
| Real 68040 boards, Vampire / Apollo, real 68020/68030 | **not tested yet** |

Since 0.2.4 we run Amitosh on two real 68060 Amigas ourselves. Everything else
in the table is an emulator or one tester's report, so reports from your
hardware are still the most useful thing you can send.

## Install and first start

1. Unpack `Amitosh-0.2.4-preview.lha` and drag the **Amitosh** drawer anywhere. There is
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

From a Shell: `Amitosh [ASSISTANT] [GADTOOLS] [BOOT=<image>]`. Settings are stored in
`ENVARC:Amitosh_prefs` (and `ENV:Amitosh_prefs`).

**Quit** with Special > Shut Down in the Mac, so the Mac writes its disks. The
window's close gadget and Ctrl + Left Alt + Left Shift + Q ask **Shut down Mac |
Quit now | Cancel** (since 0.2.2): Shut down Mac is the same as Special > Shut
Down (programs ask about unsaved documents; after 20 s you are asked again),
Quit now ends at once without letting the Mac save anything. On an own screen
the hotkey once means Shut down Mac, twice Quit now. A Mac that hangs with its
interrupts off cannot take the quit itself: 3 s after Quit now Amitosh stops it
from outside (log line `WARNING QUIT ... forcing the quit`, since 0.2.3).

### The Amiga's drives on the Mac

With the default setting (`extfs *`, button **All Amiga drives** on the Disks
page) the Mac shows a volume called **Amiga** in which every mounted Amiga
volume (Work, RAM Disk, a CD, a USB stick ...) is a folder. Copy files both
ways in the Finder. Amitosh Control sits in the root of that volume. A drive
inserted (or renamed) while the Mac runs appears in the open window by itself
within a few seconds (since 0.2.1). Settings saved by older versions (a single shared drawer such as
`WORK:`) keep working; press **All Amiga drives** and Save to switch.

File names with umlauts and other accented letters read the same on both sides
(since 0.2.3: Mac Roman <-> ISO-8859-1). A character the other side does not
have is written as `%` and its hex code, and read back: a Mac name with `/`,
`™` or the Apple sign is `%2F`, `%AA` ... on the Amiga, an Amiga name with `½`
is `%BD` on the Mac. Files a Mac wrote before 0.2.3 keep their old bytes and
show escapes such as `Gr%9A§e`: rename them once.

### New in 0.2.1: clipboard and drag and drop

**Clipboard.** Text copied on the Mac (Edit > Copy) can be pasted on the
Amiga, and text copied on the Amiga (in a Shell window: mark it, Right Amiga +
C; or in any editor that uses the clipboard) can be pasted on the Mac. Umlauts
and other accented letters and the line ends are converted (Mac Roman <->
ISO-8859-1, CR <-> LF); characters the other side lacks become plain spellings
("1/2", "TM", "..."). Text only, up to 256 KB each way; pictures are not shared
yet. Mac programs built on TextEdit (SimpleText, the Finder's name fields) take
at most 32 KB, and the Finder's Show Clipboard shows less than that. Works in a
window and on an own screen. Setting: **Clipboard** (on by default; page
Network & Sound), pref `clipboard`; `noclipconversion true` keeps the
characters unconverted.

**Drag and drop.** Drag icons from Workbench onto the Mac window:

- a Mac disk or CD image is **mounted read-only** on the Mac desktop, like a
  double-click in the Mount tab: `.iso`, `.toast`, `.cdr`, `.cue`, `.hfv`,
  `.hfs`, `.dc42`, `.dmg` always; `.img`, `.dsk`, `.bin` and other names only
  when the file holds a Mac partition map, an HFS volume or a DiskCopy image
  (an Amiga hardfile or any other file is copied instead);
- any other file is **copied** into the folder **Dropped** of the Mac volume
  **Amiga** (on the Amiga: `Amitosh/Shared/Dropped`). A name that is taken
  gets " 2", " 3" ...;
- a drawer is copied with everything in it (icons left out), if it holds at
  most 2000 files and 64 MB; bigger drawers and whole disks are refused.

The window title says what happens ("copying X, 45%", then a summary for a few
seconds); the log lines start with `DROP`. If the Finder does not show a new
file yet, close and open the Dropped window. Drag and drop needs **a window on
Workbench**: Workbench cannot drop icons on an own screen. Setting: **Drop
files on the Mac window** (on by default), pref `appdrop`; pref `dropdir`
chooses another drawer for the copies.

### New in 0.2.3: mouse wheel

Mac OS 7.5 to 8.1 knows nothing of a mouse wheel. Amitosh scrolls for it: each
step of the wheel clicks a scroll arrow of the **active Mac window** three
times (the window under the pointer if it is the active one), so every program
with standard scroll bars (Finder, SimpleText, most others) scrolls a few lines,
as if you had clicked the arrow yourself. The Mac's pointer does not move.
Up/down use the vertical scroll bar, left/right (tilt wheels) the horizontal
one; a window without scroll bars does not scroll. The wheel works with
whatever sends NewMouse raw keys (`$7A`-`$7D`: Poseidon, FreeWheel, the
MouseWheel commodity, most USB and PS/2 adapters) and with AmigaOS 3.2's own
wheel messages (`IDCMP_EXTENDEDMOUSE`). Setting: **Mouse wheel** (on by
default; page Network & Sound), pref `wheel`; pref `wheellines` (1 to 10,
default 3) sets the lines per step. A source that sends more than 40 steps a
second for three seconds (a stuck driver) is ignored until Amitosh quits.

### New in 0.2.3: full screen hotkey and a twice-as-large window

**Ctrl + Left Alt + Left Shift + F** switches between the window on Workbench and
an own screen while the Mac runs; the Mac notices nothing and keeps running. The
own screen is a true colour (15 bit or more) RTG mode of the Mac's size, or the
smallest larger one with the Mac in the middle (512x342 sits in a 640x360 screen).
Press the keys again for the window, which comes back where it was. It needs a
colour window or an own screen in thousands or millions of colours that is not
drawn directly (`directvideo` off, the default); a 1 bit window, PIP and the direct
screen paths beep and stay as they are. Drag and drop and the wheel's pointer
checks are window-only, as before. Not the same as the old `screenswitch` pref
(size changes from the Monitors control panel on an own screen, still off): the
Mac's size and depth stay the same here.

**Small Mac twice as large** (checkbox on the first page, pref `scale2x`, off): a
window shows each Mac pixel as 2x2 when the doubled size fits the Workbench
screen, e.g. 512x342 as 1024x684 on a 1280x720 or larger Workbench, 640x480 on
1280x1024. It costs CPU: every changed row is converted to 32 bit and written
twice. Otherwise the window keeps the Mac's size.

### New in 0.2.3: double-click a Mac disk image

A Mac disk image with a project icon whose **default tool is Amitosh** starts
Amitosh with that image as the start disk: it comes first in the disk list for
this run only (the saved settings stay as they are, the settings window is
skipped, the other disks follow). If Amitosh runs already, the image is mounted
into the running Mac instead, read-only, exactly like dropping it on the window
(needs "Drop files on the Mac window", on by default). Images are recognised like
dropped ones: `.hfv`, `.hfs`, `.dsk`/`.img` with a Mac signature, DiskCopy; a CD
image can only be mounted, not started from. From a Shell: `Amitosh BOOT=<image>`.

The icon: `Amitosh/Icons/def_hfv.info`. Its default tool is `Amitosh:Amitosh`,
so either add `Assign Amitosh: <your Amitosh drawer>` to `S:User-Startup`, or set
the default tool in the icon's Information window to the full path of the
`Amitosh` program (e.g. `Work:Amitosh/Amitosh`). Then:

- **one image:** copy the icon next to it under the image's name plus `.info`
  (`Copy Amitosh/Icons/def_hfv.info Work:Mac/System755.hfv.info`);
- **all `.hfv` files (DefIcons, OS 3.5 and later):** copy it to `ENVARC:Sys/def_hfv.info`
  and give DefIcons a file type `hfv` that matches the name pattern `#?.hfv`
  (the DefIcons/file type preferences of your OS version). Not tried yet: per-image
  icons are what was tested.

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

The quickest way: **Send report**. It packs the logs, the settings and a
description of the Amiga (CPU and AttnFlags, Kickstart and Workbench versions,
PiStorm/Emu68, Vampire or UAE when their libraries or devices are found, RTG
library versions, the memory list) into `SYS:Amitosh-Report.lha`, or into the
drawer `SYS:Amitosh-Report` when no LhA is installed in `C:`. A `README.txt` in
it lists every file it holds. Never included: the Mac ROM, disk images, the PRAM
file; nothing is removed from the logs, which show file names, paths and volume
names. Three ways to make one:

- the settings window: the "Send report..." button (MUI: About page; GadTools:
  next to the First-boot assistant button) or Project > Send report... (Amiga-R);
  best right after a crash or freeze, before the Mac is started again;
- while the Mac runs: Ctrl + Left Alt + Left Shift + R in the Mac window, or the
  "Send report" button (key `s`) on the Info tab of Amitosh Control. The report
  is made in the background; a requester says where it is (in a window; on an own
  screen the display flashes);
- remote control: `rx amitosh-ctl.rexx REMOTE REPORT`, or
  `tools/amitoshctl/amitoshctl.py report` (needs only the pref `agent`).

**Freeze report:** when the Mac makes no progress for 30 s (its `Ticks` counter
stands still while it should run), Amitosh writes `SYS:Amitosh-Freeze.txt` once
per freeze and flushes the volume, so it survives the reset that usually follows:
the HEARTBEAT state, the last EmulOp, a guess of the Mac's pc, the interrupt state,
the task list and the last 20 log lines. It is written by a separate process; the
emulator never waits for the disk. The debug pref `freezetest N` stops the Mac for
45 s, N seconds after it started, to try it; `hangtest N` hangs it for good
(interrupts off) and `tickstalltest N` stops the 60 Hz process, to try the
forced quit. If timer.device stops answering
the refresh timer for more than 3 s, a once-a-second watchdog logs
`WARNING PRESENTER timer.device ...` and asks again (debug pref
`timerstalltest N` loses one request on purpose). Since 0.2.3 the same is done for
the 60 Hz process that drives the Mac's interrupts (`WARNING TICK ...`).

Please open an issue at https://github.com/thomas-luebker/amitosh/issues with
the report and:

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
| `SYS:Amitosh-Freeze.txt` | written when the Mac made no progress for 30 s |

For speed problems, turn the sampling profiler on: add the line `profile true`
to `ENV:Amitosh_prefs` and `ENVARC:Amitosh_prefs` while Amitosh is not running
(it is off by default; settings saved by a 0.1.18 to 0.2.0 test build may still
have it on). It adds `PROF` and `CPU` lines to the log. To turn logging off,
create `ENVARC:Amitosh-NoLog` and restart the Amiga.

## New in 0.2.4

The first release run on real Amigas by us: "A4000" is an A4000 with a TF4060
(68060 at 50 MHz), ZZ9000 and AmiGUS on AmigaOS 3.2.3; "A1200" an A1200 with a
TF1260 and P-Vision. Numbers and method are in [docs/BACKLOG.md](docs/BACKLOG.md)
(the "0.2.4" sections). The full emulator release test of 0.2.3 was not
repeated for 0.2.4.

| Change | Verified where |
|---|---|
| **QuickDraw acceleration** (pref `qdaccel`, on): solid fills, inverts and screen-to-screen copies on an own RTG screen go to the graphics card | A4000, own 800x600x8, Mac OS 7.5.5: rect 168 -> 2133 ops/s, scroll 28 -> 536 ops/s. FS-UAE 68040: Finder scenario pixel-identical with it on and off. 15/32-bit own screens and Mac OS 8.1: not measured |
| **Window refresh within a CPU budget** (`refreshidle` 4, `refreshbusy` 50, `refreshboot` 10): the presenter no longer compares the whole frame at every tick | A4000, 800x600x16 window: presenter 61 % -> 6 to 8 % of the CPU when idle, Mac 30 -> 57 ticks/s; frame and window identical pixel for pixel. Not judged by hand: how it feels |
| **Instruction cache flushed after writing 68k code into Mac heap blocks** (shared volume, sound component, Ethernet driver). Was: Mac OS 8.1 Finder "error type 10" / "CHK error" depending on the screen size; possibly other random crashes on 68040/68060 | A4000: at the same state the old build bombs and the fixed one boots, twice each way |
| **Sound on Mac OS 8.1**: the Apple Mixer's calls run at the caller's interrupt level | A4000 (AHI, AmiGUS): heard. A1200 (Paula, Mac OS 8.0): by the counters only |
| **Paula: no reset of the Amiga at quit** | A4000: three starts and Shut Downs in one session; 0.2.3 reset there |
| **AHI mode checked before use**; a 68060 CopyBack note shown once; idle CD drives | FS-UAE 68040 only |
| **Own screens below 512x384 refused** | A4000 (ZZ9000 320x240 mode): message, volumes intact |
| **32-bit own screen** opens with `SA_Depth 24` | A4000 |
| **Faster host start-up** (no `MEMF_CLEAR` for the Mac RAM, faster ROM searches) and `BOOT` timeline lines in the log | A4000: main() to ROM start 1.2 s |
| **AHI watchdog**: the stream is restarted when AHI stops calling the hook for 2 s | never fired; untested |
| Mac OS 8.1 Special > Restart | A4000: worked once (was a Sad Mac) |
| Off by default, experimental: `diskcache`, `privinline`, `directtraps`, `flushlines` | A4000: `diskcache 1024` and `privinline` measured, no real gain. `directtraps` and `flushlines`: no recorded result |

Against ShapeShifter 3.11 on the A4000 (same image, ROM, 32 MB, own 800x600x8):
CPU, FPU and memory 97 to 98 %, text and copybits 91 to 92 %, disk the same,
scrolls 66 %, fills 52 %; a 7.5.5 boot takes 14.9 s against 11.0 s. Known: the
Mac's tick clock loses ticks during disk transfers.

## New in 0.2.3

"FS-UAE" is FS-UAE without an MMU running AmigaOS 3.2.3 (68040 with the 68040
build unless said otherwise; 68020 and 68030 with the 68020 build), "Amigo" the
Amigo emulator with a 68060 running the 68060 build. Nothing here has run on a
real Amiga yet. The release test is in [docs/BACKLOG.md](docs/BACKLOG.md)
("0.2.3 release test").

| Change | Verified where |
|---|---|
| **Forced quit:** a Mac that hangs with its interrupts off (and a 60 Hz process that has stopped) never took the quit request; now, 3 s after Quit now (close gadget, hotkey, remote `QUITEMU`), Amitosh stops the emulation task from outside (`WARNING QUIT ... forcing the quit`) | FS-UAE 8.0, debug prefs `hangtest 25` + `tickstalltest 40`: forced 3 s after the request, `QUIT done`, supervisor stack 0, Amiga alive; the build without it never quit (> 2 min). Release test: the same with the release build. Real hang on real hardware: not seen |
| **60 Hz watchdog:** if the process that drives the Mac's interrupts has not ticked for 2 s (timer.device stalled), its request is aborted and sent again (`WARNING TICK`) | FS-UAE 8.0, `tickstalltest`: warning 3 s into the stall, Mac Ticks at 57-60/s afterwards. Whether a real timer.device stall is released this way: not seen |
| **File names with umlauts** on the volume "Amiga": Mac Roman <-> ISO-8859-1 both ways; characters without a twin as `%XX` (Mac `/` = `%2F`, `™` = `%AA`; Amiga `½` = `%BD` on the Mac), so every name converts back to itself. A path component over 31 characters no longer overflows a buffer | host test of all short names both ways; FS-UAE 8.0: Amiga `Grüße ½.txt`, `café`, `100% %2F x` show as "Grüße %BD.txt", "café", "100% / x"; Finder rename to "Größe™a/b" gives Amiga `Größe%AAa%2Fb`; also in the release test. Not run: 7.5.5/8.1, PFS3/SFS |
| A second start (a double-clicked image handed to the running Amitosh, "already running", a start-up error) no longer saves an empty PRAM over the saved one (found in the release test) | FS-UAE 8.0: `ENV:Amitosh_XPRAM` unchanged after an image hand-over (was all zeros); Amigo: unchanged after the three start-up errors |
| Diagnostics: `HEARTBEAT macexc` names the last zero divide/CHK/TRAPV passed to the Mac; debug builds `AMITOSH_ZEROWATCH` (writes to Mac address 0) and `AMITOSH_LOWWATCH` | used to investigate PPP, Settlers II on 8.1 and address 0 (BACKLOG, "0.2.3 compatibility fixes") |
| **Double-click a Mac disk image** (project icon `Amitosh/Icons/def_hfv.info`, default tool Amitosh; Shell `BOOT=<image>`): starts Amitosh with it as the first disk for this run (settings unchanged, settings window skipped), or mounts it read-only into the running Amitosh through its drop process | FS-UAE, Mac OS 8.0 running: `test.hfv` (8 MB HFS) opened as a Workbench object: the second start handed it over and quit, the volume appeared on the Mac desktop. Nothing running: `os755.hfv` opened: 7.5.5 booted from it, `os80.img` mounted as the second disk, `ENVARC:Amitosh_prefs` unchanged. Opened with `OpenWorkbenchObject` (what a double-click does), not with a real mouse; DefIcons type: not set up. Release test (FS-UAE, the packaged `def_hfv.info` copied next to the image): 7.5.5 started from `os755.hfv`, prefs unchanged; a two-partition `.hfv` handed to a running 8.0 mounted both volumes |
| **Full screen hotkey** Ctrl + Left Alt + Left Shift + F: window <-> own true colour RTG screen (Mac's size, or the next larger mode with the Mac centred), the Mac keeps running. **Small Mac twice as large** (pref `scale2x`, checkbox): a window shows a small Mac size 2x2 if it fits the Workbench | FS-UAE (uaegfx 1280x720, 16 bit), Mac OS 8.0: 800x600 window to an 800x600 screen and back 12 times, clicks land right on both; 512x342 with `scale2x`: a 1032x697 window, clicks map; to full screen in a 640x360 screen with the Mac centred, clicks map, back to the doubled window; 20 hotkeys fired quickly (some lost, Mac fine). Release test: 512x342 with `scale2x` (1032x697 window) to a 640x360 screen and back, clicks land in both. A real RTG card, PiStorm and real hardware: not run |
| **Mouse wheel** scrolls the active Mac window: each step clicks its scroll arrow `wheellines` times (default 3) while the Mac's cursor stays put; raw keys `$7A`-`$7D` and AmigaOS 3.2 `IDCMP_EXTENDEDMOUSE`. Checkbox "Mouse wheel", pref `wheel` | FS-UAE, Mac OS 8.0, wheel steps injected through input.device: Finder window (one step = 3 arrow clicks = 48 pixels; five quick steps = 15 clicks), SimpleText, up and down; pointer over an inactive window scrolls the active one; the cursor stays where it was; Intuition 3.2 turns raw wheel keys into `IDCMP_EXTENDEDMOUSE` (down = +1). Release test: System Folder window, 2 steps down and 1 up scrolled as expected. A real wheel, Amigo and real hardware: not run; horizontal: only a Finder window whose horizontal bar had nothing to scroll |

## New in 0.2.2

"FS-UAE" is FS-UAE without an MMU running AmigaOS 3.2.3 (68040 with the 68040
build unless said otherwise; 68020 and 68030 with the 68020 build), "Amigo" the
Amigo emulator with a 68060 running the 68060 build. Nothing here has run on a
real Amiga yet. The release test is in [docs/BACKLOG.md](docs/BACKLOG.md)
("0.2.2 release test").

| Change | Verified where |
|---|---|
| Quit requester **Shut down Mac \| Quit now \| Cancel** for the close gadget and the quit hotkey. Shut down Mac brings the Finder to the front and asks it to Shut Down, so programs ask about unsaved documents; after 20 s a second requester offers Keep waiting \| Quit now \| Back to the Mac. Own screen: hotkey once = Shut down Mac, twice = Quit now. Remote verb `SHUTMAC` | Amigo, Mac OS 8.0: Shut down Mac from the hotkey requester 3/3, close gadget 3/3, Quit now 3/3, Special > Shut Down 3/3, all in one Amiga session, `QUIT done`, Amiga alive, free memory steady; unsaved SimpleText document: the save dialog appears, Cancel keeps the Mac and the document, the 20 s requester and Back to the Mac work, then Don't Save shuts down. Own screen: not run |
| Every quit step is logged (`QUIT step: ...`) and, from the quit on, each disk log line is flushed, so `SYS:Amitosh-Host.log` shows the last step before a reset. Hardened against the reset at quit reported on PiStorm (a log race at the quit, a DOS call from the Mac's 1 Hz interrupt, guard stubs counting into freed memory, cache flush after the CAS2 hook) | every guest run: 28 or 29 `QUIT step` lines and `QUIT done`. The PiStorm reset itself was never reproduced, so it is **not confirmed fixed** |
| **Send report** (settings window, hotkey Ctrl + Left Alt + Left Shift + R, Amitosh Control, remote `REPORT`): logs, settings and a machine description in `SYS:Amitosh-Report.lha` (a drawer without LhA). Never the ROM, disk images or PRAM. **Freeze report**: a Mac that makes no progress for 30 s leaves `SYS:Amitosh-Freeze.txt` | Amigo, Mac OS 8.0: Amitosh Control's Send report button gave a 7-file archive (README, machine.txt, logs, prefs; no ROM, image or PRAM); debug pref `freezetest 20`: report written 30 s into the stall, the Mac ran on after it, then a clean quit |
| Mac OS 8.1 Setup Assistant no longer stops the Mac: AppleTalk on the modem and printer ports (LocalTalk, which needs the Mac's serial chip) answers "not available" instead of running driver code that wrote to Amiga low memory; its `move (sp),sr` is now emulated | FS-UAE 68040, 8.1 with the Setup Assistant in Startup Items: log `PATCH atlk 1/3: LocalTalk install fails (no SCC)`, the Assistant opens and pages through, Mac ticks run on for 3 minutes, the Amiga stays up, then Quit and Shut Down: `QUIT done` |
| The supervisor stack no longer grows by 4 bytes when Amitosh quits inside a task exception (exec's return address is dropped) | every guest run: `supervisor stack 0 bytes in use` at start and end, also over 20 start/quit cycles in one Amigo session |
| 68020 build: reaches the Finder (a compiler peephole pass removed a `clr.l`, so the first `SetGamma` copied 4 GB over the Amiga); `movec vbr` into any register is emulated (SoftwareFPU on Macs without an FPU) | FS-UAE 68020 and 68030 (no FPU), Mac OS 7.5.5: 2/2 cold boots each to the Finder and `QUIT done` |
| Time zone from the Amiga: at every start the Mac's time zone (Map / Date & Time, kept in PRAM) is set from the Amiga's Locale preferences, and daylight saving time from `ENV:TZ` when it is set in POSIX form (`CET-1CEST,M3.5.0,M10.5.0/3`); without `ENV:TZ` the Mac's own daylight saving switch is kept. The clock itself was already the Amiga's: the Mac reads the Amiga time at start and every second | FS-UAE, Mac OS 8.0: menu bar clock = Amiga `Date`; locale Germany (GMT offset -60) gives "60 min east of GMT" in the log. Map / Date & Time not opened. Release test: the time zone line on every start (FS-UAE and Amigo) |
| Clearer start-up errors: a missing, unreadable, wrong-size or wrong-version Mac ROM names the file and says that it must be your own 1 MB Quadra/Centris ROM (version 067C); a startup disk image that is in use by another program (ShapeShifter, Fusion, a mounted image), a drawer, empty or unreadable is refused before the Mac starts. A read-only disk (`*` in front) may be shared and no longer counts as "not found" | FS-UAE, settings window and its requester: wrong-version ROM + disk held open by another program + missing second disk + floppy set to a drawer (all four listed); missing ROM; 512 KB ROM; read-only disk held open (accepted). Read-protected files: RAM: and FFS do not enforce the `r` bit, so not seen. Release test, Amigo (`nogui`): missing ROM, missing disk and a 512 KB ROM each refused with the file named |
| Mac keyboard layout from the Amiga keymap: at every start the Mac gets the layout of the Amiga's keymap (`d` German, `gb` British, `f` French, `i` Italian, `e` Spanish, `s` Swedish, `sf` Finnish, `dk` Danish, `n` Norwegian, `ch1`/`ch2` Swiss, `cdn` Canadian French, `usa` U.S.). Keys still go by position, so the Mac types what the key cap says. With a U.S. or British layout the key left of 1 now types ` ~ (was the section sign). Pref `keylayout`: `auto` (default), `mac` (keep the Mac's own choice), or a Mac `KCHR` number. Mac OS writes the layout into its System file at Shut Down; harmless, it is set again at the next start | FS-UAE, Mac OS 8.0: keymap `d` gives the German layout (flag in the menu bar); Amiga keys Z Y ö ä ü ß < > # Shift-# \ 1 Shift-1 Shift-3 typed `zyöäüß<>#'# 1!§` in a text field; back to keymap `usa`: U.S. layout, ` ~ \ | y z ; : ' [ ] typed right. Release test: Amigo (keymap `d`) German layout, FS-UAE (`usa1`) U.S. layout |
| Sleep when idle is on by default: while the Mac waits for input, Amitosh gives the CPU back to the Amiga (SynchIdleTime patch). The pref is now called `idlesleep`; the old `idlewait` line, which every saved configuration holds as `false`, is ignored and dropped at the next Save, so everyone starts with the new default once. Untick "Sleep when idle" only to compare speed | FS-UAE, Mac OS 7.5.5, 8.0, 8.1, each off and on: an Amiga program at priority -2 got 30-77 blocks/s with sleep off and 1921-3383/s with it on (about 4000/s with no Mac running); boot to the Finder the same (7.5.5 3 s, 8.0 11-13 s, 8.1 11-12 s from ROM start, from the log); Amitosh Control benchmark on 7.5.5 off/on: file write 42.8/45.8 MB/s, read 53.2/61.9 MB/s, no phase slower beyond run-to-run noise. An old prefs file with `idlewait false` started with the patch in (8.0). Network not measured; real hardware not run. Release test, Amigo 8.0: a priority -2 program got 6443 blocks/s with no Mac, 4840/s with sleep on (old prefs with `idlewait false`), and did not finish within 60 s with `idlesleep false` |

## New in 0.2.1

Where a fix was checked: "FS-UAE" is FS-UAE with a 68040 and no MMU running
the 68040 build, "Amigo" the Amigo emulator with a 68060 running the 68060
build, both AmigaOS 3.2.3. Nothing here has run on a real Amiga yet.

| Change | Verified where |
|---|---|
| Text clipboard both ways (Mac Roman <-> ISO-8859-1, CR <-> LF, 256 KB limit), in a process of its own so a busy clipboard never stops the Mac | Amigo, Mac OS 8.0 and 7.5.5: Amiga -> Mac into the Finder (Show Clipboard, name fields) and SimpleText; Mac -> Amiga from the Finder and SimpleText (several lines, umlauts); window and own screen |
| Drag and drop from Workbench onto the Mac window: images mounted read-only, files and drawers copied to "Dropped" | Amigo, Mac OS 8.0 and 7.5.5: floppy image mounted (also during the boot and behind a modal alert), text and binary files, a drawer; drawer over 64 MB and whole disk refused; quit during a 156 MB copy stops it and leaves nothing behind. Several icons in one drop: not run (our input tool cannot hold Shift during a drag) |
| Settings: "Clipboard" and "Drop files on the Mac window" in both settings windows | Amigo: MUI and GadTools, saved and read back |
| No more long wait before the Happy Mac: the ROM no longer waits for a SCSI disk that cannot come | Amigo, Mac OS 8.0: ROM start to System 2 s (was 16 to 17 s); FS-UAE about 7 s, as before |
| PRAM is kept: the ROM's check of the saved PRAM failed and it was cleared at every start | FS-UAE, Mac OS 8.0 and 8.1: values in the saved PRAM survive Special > Restart and Shut Down; log `signature NuMc` on every start |
| Special > Restart works (was Sad Mac `0000000F` / `0000000A`) | FS-UAE, Mac OS 8.0 and 8.1: back to the Finder, then Shut Down as usual |
| Mac OS 8.1 with its Startup Items no longer resets the whole Amiga: the Mac overwrote address 4 (ExecBase); Amitosh puts it back | FS-UAE, Mac OS 8.1 with Mac OS Setup Assistant: the Amiga stays up (the log counts the overwrites). The Mac itself still stops there (Known problems) |
| No more occasional divide-by-zero or hang early in the boot (a garbage screen mode read from PRAM) | FS-UAE: 20 cold starts with fresh PRAM (10 x Mac OS 8.0, 10 x 8.1) all reached the Finder and quit cleanly; before the fix 5 of 20 hung |
| PPP control panel opens (the Appearance Extension drew a button ring for a window that does not exist and jumped to address 0) | FS-UAE: Mac OS 8.0 and 8.1, the PPP window opens. On 8.1 it still crashed until the release test; the patch now also recognises 8.1's version of that code |
| Built-in NAT (`ether nat`) hardened: a Mac frame over 1514 bytes is refused instead of overflowing an Amiga buffer, and more checks found with host tests | FS-UAE, Mac OS 8.0: Netscape 3 on frogfind.com (search, news, weather, an article) for several minutes, no NAT error, clean quit. The reported iCab crash on PiStorm was not reproduced here, so it is not confirmed fixed |
| A divide by zero, `CHK` or `TRAPV` in Mac code goes to the Mac (an error dialog) instead of stopping Amitosh | FS-UAE: with the old PRAM bug the boot's divide by zero went to the Mac (it restarted) and no longer stopped Amitosh |
| A Mac `TRAP #n` no longer leaves 4 bytes on the supervisor stack | built and run; on Amigo the supervisor stack still grows by 4 bytes on some runs, so this was not the whole leak (Known problems) |
| SCSI units 1 to 7 and floppy units other than 0 can be chosen (`scsiN`, floppy prefs were all read as unit 0), crash report values fixed | host check of every format string (`make test`); a second SCSI unit was not run |
| The Finder shows a newly mounted or renamed Amiga drive in the "Amiga" window by itself | FS-UAE and Amigo, Mac OS 8.0: `Relabel` of RAM Disk shows up in the open window |
| Several HFS partitions in one disk image: each one mounts | FS-UAE, Mac OS 8.0: an image with two HFS partitions opened from the Mount tab, both volumes on the desktop; the row's Eject removes both |
| Mount tab: the click after a double-click no longer selects a row in the new list | FS-UAE and Amigo, Mac OS 8.0: "Selected: (none)" after a double-click opens a drive; on Amigo a double-click on an image mounts it and the row's Eject removes it |
| A colour window too big for the Workbench (PAL 256 lines) opens an own screen instead of showing only the top left part | not run |
| Quit gives back 128 KB that every run used to keep | Amigo: free memory the same after three start / Shut Down cycles (was 128 KB less each time) |
| Drag and drop also starts on a slow, busy machine | FS-UAE 68020: "appdrop: on" (before: "the drop process did NOT start") |
| Video driver calls traced in the log and in `Amitosh.crash`, for boot problems | every start |

## New in 0.2.0

| Change | Verified where |
|---|---|
| Faster calls from the Mac to the Amiga on 68040/68060 (F-line words instead of `$71xx` EmulOps, which Emu68 traced at about 19 ms each). Came in 0.1.19; `oldemulops true` goes back | PiStorm/Emu68 (tester, 0.1.19): 85 to 107 % of ShapeShifter, was 10 to 36 %. Emulators: Amigo 68060, FS-UAE 68040 |
| Fix for a freeze when the Mac closes the serial port (seen in a PiStorm log): every wait is now bounded and logged as `SERIAL` lines | Amigo and FS-UAE: serial open and close through a print job, no hang. The original freeze on PiStorm: **not yet confirmed fixed** |
| All Amiga drives in the Mac volume "Amiga" (`extfs *`, new default) | FS-UAE 68040 and Amigo 68060, Mac OS 8.0: drives listed, copies both ways |
| Mount tab: images marked `[I]`, double-click or Return mounts | FS-UAE 68040 and Amigo 68060: floppy image mount and eject; CD image with Return on FS-UAE |
| Crash report `Amitosh.crash` capped at 2 MB, smaller on a nearly full disk (an FS-UAE crash once left a 1.4 GB file) | host tests only |

## Known problems

- **Reset at quit on PiStorm** (reported for 0.2.1): never reproduced in an
  emulator. 0.2.2 hardens the quit and logs every step (`QUIT step:`), so if
  it still happens, `SYS:Amitosh-Host.log` shows how far the quit got.
- **A Mac that hangs completely** (no Mac ticks) does not answer Shut down
  Mac; use Quit now (forced after 3 s since 0.2.3; an old 0.2.0 session was
  seen ignoring it). Send the freeze report if one was written.
- **68020/68030:** the 68020 build has only run in emulators (FS-UAE 68020 and
  68030, Mac OS 7.5.5), never on a real 68020 or 68030.
- Settlers II [k] crashes shortly after its start on Mac OS 8.1 (system error or
  Amitosh's crash report; it reaches its title screen on 8.0). Investigated in
  0.2.3: one of its own containers holds garbage and a virtual call jumps to
  address 0; where the garbage comes from is **not found**, so not fixed.
- **Seen once** (FS-UAE 68040 with UAE's slower "compatible" CPU, Mac OS 8.0,
  after about ten openings of the System Folder): the Finder hung at 100 % in
  a heap walk, a free block's header overwritten with pixel rows. Not seen in 25
  more tries; cause unknown. Quit now ended it.
  CD games need "No CD-ROM" off (`nocdrom false`).
- With the older **PrepareEmul** reservation our emulated test Amiga hung at the quit hotkey;
  quit with Shut Down. The `A1200` switch of Prepare Amitosh hangs that machine at
  its restart: do not use it.
- **Own screen:** size changes from the Monitors control panel
  (`screenswitch`, off) hang; other programs' requesters can hang the Amiga
  while the Mac is on its own screen. Use a window if that happens.
- **Supervisor mode** (`supervisor`, off, experimental): Mac OS 8.0 bombs.
- Mac OS 8's Shared Library Manager is handled on a 68060; on a 68040 it is
  untested (remove that extension if the Mac freezes).
- Mounting a hard disk image at run time has not been tested.
- Never run: AHI sound, SANA-II network cards, the ARexx scripts in
  `Amitosh/Scripts`.

The full working list is [docs/BACKLOG.md](docs/BACKLOG.md).

## Roadmap

- **0.2.4 (this release):** QuickDraw acceleration on own screens, a window
  refresh that leaves the CPU to the Mac, the instruction cache fix behind the
  8.1 Finder bomb, sound on Mac OS 8.1, and the first tests on real Amigas.
- **0.2.3:** mouse wheel scrolling, full screen hotkey, small
  Mac twice as large in a window, starting or mounting a `.hfv` by double-click,
  umlauts in file names on the volume "Amiga", and a forced quit for a Mac that
  hangs with its interrupts off.
- **0.2.2:** a clean quit (Shut down Mac from the close gadget
  and hotkey, every step logged), Send report and freeze report, Mac OS 8.1
  Setup Assistant, the 68020 build, time zone and keyboard layout from the
  Amiga, sleep when idle on by default.
- **0.2.1:** drag and drop from Workbench onto the Amitosh window (files copied
  to the Mac, disk images mounted), and the clipboard in both directions for
  text.
- **Quality of life, not scheduled:** printing.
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
Amitosh) and `Launcher`. `scripts/package.sh 0.2.4` builds all three CPUs and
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
