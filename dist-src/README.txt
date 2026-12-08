Amitosh - Mac OS 7 to 8.1 on AmigaOS 3.x          FIRST PREVIEW 0.2.0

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
  Best: Special > Shut Down in the Mac (the Mac saves its disks). Also: the
  window's close gadget, or Ctrl + Left Alt + Left Shift + Q. These two ask
  first in a window; on an own screen the hotkey quits at once. Neither lets
  the Mac save its disks.

NEW IN 0.2.0
  - The Mac volume "Amiga" shows ALL Amiga drives, each as a folder.
  - Mount tab of Amitosh Control: disk images are marked [I] and listed first;
    double-click one to mount it.
  - Fix for the freeze on PiStorm (closing the serial port waited forever).
  - A crash report (Amitosh.crash) can no longer grow huge: 2 MB at most,
    less on a nearly full disk.

WHERE WE STAND
  - Our own tests are all on emulated Amigas (68060 and 68040, OS 3.2.3) with
    Mac OS 7.5.5 and 8.0. We have not run it on real hardware ourselves.
  - From a tester: Mac OS 8.1 reached the desktop on an A1200 PiStorm CM4.
    Since 0.1.19 it is fast there: 85 to 107 % of ShapeShifter in the
    tester's benchmark (was 10 to 36 %). A freeze there was found in the log;
    the fix is in 0.2.0 and is not yet confirmed on that machine.
  - A crash on MiSTer BigMig (Guru 80000004) is unexplained.

THIS IS TEST SOFTWARE
  Expect bugs, some of which take the whole Amiga down. Use a machine where a
  crash costs you nothing and keep backups of your Mac disk images.
  The Mac ROM and Mac OS are NOT included.

PLEASE TEST AND REPORT
  See TESTGUIDE.txt: the log files, the settings to try, what to send.
  Issues: https://github.com/thomas-luebker/amitosh/issues
  Please never attach a Mac ROM or a Mac OS image.
  Website: https://amitosh.amiga-imager.com

LICENCE
  GPL v2 or later. Built on Basilisk II and ShapeShifter by Christian Bauer.
  See Docs/COPYING and Docs/NOTICE.md.
