Amitosh - Mac OS 7 to 8.1 on AmigaOS 3.x          PREVIEW 0.2.4

WHAT IT IS
  Runs the Macintosh 68k system natively on your Amiga's CPU (no instruction
  emulation), with colour on CyberGraphX / Picasso96 cards, a built-in network
  mode that needs no network card, sound, and two settings windows (MUI and
  GadTools) plus a First Boot Assistant.

WHAT YOU NEED
  - AmigaOS 3.x, 68020 or better (68040/68060 recommended), no MMU needed
  - No FPU needed (never yet run without one)
  - A Mac ROM image from a Mac you own (1 MB Quadra/Centris ROM)
  - Mac OS 7.5 to 8.1 (disk image, or an installer CD image)
  - For colour: a CyberGraphX or Picasso96 graphics card (a window on the
    Workbench screen works too)

INSTALL
  Drag the "Amitosh" drawer anywhere. Nothing else to install; the right build
  for your CPU is picked by itself.
  Run "Prepare Amitosh" ONCE: it reserves the bottom of Chip RAM and restarts
  the Amiga (it asks first). Run it again after every power-off. With Caps Lock
  on, or the left mouse button held while the Amiga starts, it does nothing.
  Optional: copy it to C:PrepareAmitosh and make "C:PrepareAmitosh QUIET" the
  first line of S:Startup-Sequence (keep a copy of that file first).
  Put your Mac ROM in the Amitosh drawer, or in Work:, Data: or SYS: (top level
  or one drawer down), or pick it with the "..." button.

FIRST START
  Start "Amitosh". The First Boot Assistant finds the ROM, helps you pick or
  create a disk, a display and a network, then starts the Mac. Use a window for
  the first try. "Amitosh Settings (MUI)" and "(GadTools)" change it later.

QUIT
  Best: Special > Shut Down in the Mac (the Mac saves its disks). The
  window's close gadget and Ctrl + Left Alt + Left Shift + Q ask "Shut down
  Mac | Quit now | Cancel": "Shut down Mac" is the same as Special > Shut
  Down; "Quit now" ends at once and does not let the Mac save anything.
  On an own screen: the hotkey once = Shut down Mac, twice = Quit now.
  A Mac that hangs with its interrupts off is stopped from outside 3 s
  after "Quit now" (since 0.2.3).

NEW IN 0.2.4 (the first release we have run on real Amigas ourselves: an
A4000 with a 68060, ZZ9000 and AmiGUS, and an A1200 with a 68060 and
P-Vision; see WHERE WE STAND
  - Real Amigas we have run 0.2.4 on ourselves:
    A4000, TF4060 (68060 at 50 MHz), ZZ9000, AmiGUS, AmigaOS 3.2.3,
    Roadshow: Mac OS 7.5.5 and 8.1, in a window and on own screens, sound
    through AHI (AmiGUS) and Paula, the built-in network, clipboard, drag
    and drop, German keyboard, every way to quit.
    A1200, TF1260 (68060 at 50 MHz), P-Vision: Mac OS 8.0 to the desktop in
    a window and on an own screen, sound through Paula, clean Shut Down.
    Not yet there: Mac OS 8.1, AHI, the settings windows.
  - Speed on the A4000 against ShapeShifter 3.11 (same Mac disk, same ROM,
    own 800x600 screen with 256 colours): processor, memory and disk 97 to
    98 %, text and picture copies 91 to 92 %, scrolling 66 %, filled
    rectangles 52 %. Starting Mac OS 7.5.5 takes 15 s against 11 s.
  - From a tester, A1200 with PiStorm CM4 / Emu68: Mac OS 8.1 runs, fast
    since 0.1.19, Internet works (0.2.1). A reset of the Amiga at Mac Shut
    Down was reported there for 0.2.1; 0.2.2 hardened the quit and logs
    each step ("QUIT step:" lines in SYS:Amitosh-Host.log). Not confirmed
    fixed on that machine: please tell us.
  - Emulated Amigas (FS-UAE 68020/68030/68040, Amigo 68060, AmigaOS 3.2.3):
    the full release test was last run for 0.2.3, with Mac OS 7.5.5, 8.0
    and 8.1. The 68020 version reaches the Mac desktop there (7.5.5); it
    has never run on a real 68020 or 68030.
  - Not tested by anyone we know of: Vampire / Apollo, real 68040 boards,
    real 68020/68030 machines. Reports are very welcome.
  - A crash on MiSTer BigMig (Guru 80000004) is unexplained.

THIS IS TEST SOFTWARE
  Expect bugs, some of which take the whole Amiga down. Use a machine where a
  crash costs you nothing and keep backups of your Mac disk images.
  The Mac ROM and Mac OS are NOT included.

PLEASE TEST AND REPORT
  Something went wrong? "Send report..." (settings window: About page or
  Project menu; while the Mac runs: Ctrl + Left Alt + Left Shift + R) puts
  the logs, the settings and a description of your Amiga into
  SYS:Amitosh-Report.lha (no ROM, no disk images). Attach it to an issue.
  A Mac that stops for 30 s leaves SYS:Amitosh-Freeze.txt (it is in the
  report too).
  See TESTGUIDE.txt: the log files, the settings to try, what to send.
  Issues: https://github.com/thomas-luebker/amitosh/issues
  Please never attach a Mac ROM or a Mac OS image.
  Website: https://amitosh.amiga-imager.com

LICENCE
  GPL v2 or later. Built on Basilisk II and ShapeShifter by Christian Bauer.
  See Docs/COPYING and Docs/NOTICE.md.
