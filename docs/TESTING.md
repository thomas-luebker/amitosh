# Acceptance test before ANY package goes to testers

Why this exists: the first real-hardware tester (2026-12-06) never got past the icons. `Prepare Amitosh` from Workbench gave Guru `#87000004`, and the launcher, the First Boot Assistant, the MUI settings and Amitosh itself said "insert volume PROGDIR:". Everything had only been tested from a Shell on the guest, where both bugs hide. So: **a build is not a test, and a Shell start is not a user start.** No package is sent until this list is done on the guest, and the Workbench parts are done on a real Amiga when one is available. Nothing here may be marked PASS from a compile or a host test.

Evidence so far: this procedure has been run only in part, on the guest (`docs/TEST-RESULTS-*.md`). On real
hardware we know only what testers reported: one booted Mac OS 8.1 to the desktop on an A1200 PiStorm CM4 (0.1.13,
very slow, one unexplained freeze), and there is an unexplained crash on MiSTer BigMig (Guru `80000004`). Keep the
three apart in every report: **guest**, **real hardware (reported by whom)**, **untested**.

Rules for the run:

- Act like the tester. Do not hand-edit prefs, do not type commands except where the step says so, do not use `assign PROGDIR:`, do not start anything from a Shell (except the quit method "break").
- Take a **screenshot of every step** (region grabs of the Amitosh screen are fine since the Chip free-list fix, 2026-12-06; never `screencapture` the Mac desktop of the user). Name them `NN-step.png` and keep them with the filled table.
- Test with the **archive**, not with the build tree: the archive from `scripts/package.sh`, verified (`archive verified`), then unpacked on the Amiga.
- Write the result of every step in the table at the end. A step that was not run is `NOT RUN`, never PASS.

## 0. Preparation

1. `make test` passes on the Mac (all host tests). Build `scripts/package.sh <version>`, check it says `archive verified`.
2. Copy `dist/Amitosh-<version>.lha` to the Amiga. Real LhA unpacks it (the lhasa tool on the Mac cannot; that is not a bug of the archive).
3. Needed on the Amiga: a Mac ROM (067C family, 1 MB Quadra), a Mac OS 7.5.5 disk image, a Mac OS 8.x disk image (Shared Library Manager works since 2026-12-07 on a 68060 thanks to the CAS2 emulation), optional an installer CD image, a floppy image.
4. Fresh state: delete `ENVARC:Amitosh_prefs`, `ENV:Amitosh_prefs`, the drawer `ENVARC:Amitosh/`, and the old program drawer. Reboot cold. Prepared state of the machine is written down (CPU, RAM, graphics card, Workbench depth and screen mode, OS version, keymap).
5. Delete the old logs: `RAM:Amitosh-Host.log`, `SYS:Amitosh-Host.log`, `RAM:Amitosh-Mac.log`, `RAM:Amitosh-Mac.cmd`,
   `Amitosh/CPU/Amitosh.crash`.

## 1. Unpack and install (as a user)

1. Unpack with real LhA from a Shell: `lha x <archive> Work:` (or Workbench LhA). Check the `Amitosh` drawer holds `Amitosh`, `Amitosh Settings (MUI)`, `Amitosh Settings (GadTools)`, `First Boot Assistant`, `Prepare Amitosh`, `CPU/`, `Docs/`, `Shared/`, `Scripts/`, and that every one has its icon.
2. Put the drawer in a path **with a space** (for example `Work:My Programs/`) for the second run of section 2, to repeat the PROGDIR: test.

## 2. Start only from icons (Workbench, double-click)

For each: no Shell open, nothing assigned, default tool types, a fresh ENVARC.

| Step | Do | Expect |
|---|---|---|
| 2.1 | Double-click `Prepare Amitosh` | A window explains, no Guru. It reserves low Chip RAM (ReserveLow, or PrepareEmul if it must) and restarts the Amiga. (Caps Lock off.) |
| 2.2 | After the restart: double-click `Amitosh` | The First Boot Assistant opens (fresh ENVARC). No "insert volume" requester. |
| 2.3 | Walk through the assistant: ROM found (or browse), disk, display, memory, sound, network, Save and finish | Every page draws, nothing overlaps on a 640 x 256 screen, the plain-words verdicts make sense. |
| 2.4 | `Save and finish` then `Start Amitosh now` (second time: use `Start` from `Amitosh`) | The Mac window or screen opens. |
| 2.5 | Double-click `First Boot Assistant` | The assistant opens again. Cancel. |
| 2.6 | Double-click `Amitosh Settings (MUI)` and `(GadTools)` | The windows open, show the saved values. Change one value, Save, reopen: it stuck. |
| 2.7 | In Settings: open Display > `Choose screen mode...` | The requester lists only RTG modes; a mode can be chosen; the mode line updates. |
| 2.8 | Repeat 2.2 to 2.6 with the drawer in a path with a space | Same results. |
| 2.9 | Start without having run `Prepare Amitosh` (after a cold boot) | A clear message "Low memory is not reserved", no crash. |

Do **not** mark any of this PASS when only Amitosh was started from a Shell.

## 3. Boot Mac OS in window mode at 1, 8, 16 and 32 bit

Fresh ENVARC prefs written only by the settings window. Workbench screen at 16 or 32 bit for colour windows.

For Mac OS 7.5.5 and for Mac OS 8.x, in a window (`win/W/H/D`), each depth 1 (black and white), 8, 16, 32:

1. Start from the icon. The Mac reaches the Finder (note how many seconds).
2. Colour check: the desktop is **colour at 8 bit, not gray** (the gray bug was a ROM patch; a ROM without the byte pattern gets no patch). 1 bit is black and white. 16/32 bit show true colour (open the Color control panel or a colour picture). No stripes, correct window size.
3. Mouse follows, click, double-click, menus, keyboard (type a text in SimpleText), and the Amiga stays responsive (drag a Workbench window).
4. Note the CPU load of the idle Mac desktop (the Mac sleeps while idle with pref `idlesleep`, on by default since 0.2.2; it was `idlewait`, off).
5. Screenshot.

## 4. Boot on an own screen

Settings > Display > Own screen > `Choose screen mode...` > an RTG mode. Repeat at 8, 16 and 32 bit (a mode whose depth differs from the Mac depth must still work). Check mouse and keyboard on the screen, switching back to Workbench (screen to back), screenshot with a region grab. On a 640 x 480 or larger mode.

## 5. Quit three ways

Each, then check that Workbench is usable and that the next start works without `Prepare Amitosh` again:

1. **Special > Shut Down** inside the Mac (the clean way: the Mac flushes its disks). The Mac disk image keeps its files on the next boot.
2. The window's **close gadget**: a requester asks; Cancel keeps the Mac running, Quit quits.
3. **Ctrl + Left Alt + Left Shift + Q**: the same requester in a window, immediate on an own screen.

Also (optional, from a Shell): `status` to find the process, `break <n> C`. If the Mac hangs, the quit takes effect after about 3 seconds. Ctrl-C and the hotkey and close gadget do not flush the Mac's disks: do 1 first on a disk you care about.

## 6. Mount and eject

With the default `extfs *` (button `All Amiga drives`, or the assistant): the volume "Amiga" appears on the Mac desktop with every mounted Amiga volume as a folder and `Amitosh Control` in its root; run `Amitosh Control`. Copy a file into a drive's folder and out of it; insert a floppy or USB stick and see its folder appear.

1. Mount a floppy image from the Mount tab (double-click it, images are marked `[I]` and listed first), see it on the Finder desktop, eject.
2. Mount a CD image (needs pref `nocdrom false`), eject.
3. Mount a hard disk image, eject.
4. Eject a volume with an open file: the Mac must refuse (fBsyErr) and stay up.
5. Agent tab: status, the log lines, the paths.
6. Benchmark: run it; keep `Amitosh Control Results.txt`.

## 7. Sound

Paula (default): the startup chime and system beeps, correct speed, no crackle. Then AHI: Settings > Sound = AHI > `Choose audio mode...` > a mode > Save > Start. If AHI cannot be used the Shell shows "Amitosh sound: ..." and Paula plays: record the line. Sound control panel volume.

## 8. Check the log

After every run (and after any failure):

- `RAM:Amitosh-Host.log` (every detail, HEARTBEAT blocks) and `SYS:Amitosh-Host.log` / `.old` (important lines, a
  HEARTBEAT every 30 s). Tester builds always write them; `ENV:Amitosh-NoLog` switches logging off,
  `ENV:Amitosh-LogFile` names another disk file. The pref `log` is not consulted.
- `RAM:Amitosh-Mac.log` (host channel; pref `maclog`; capped at 256 KB). Look for errors, repeated lines, `RESULT` lines.
- Shell output when started from a Shell (the sound fallback line, the ROM message).
- `Amitosh/CPU/Amitosh.crash` (written on an unexpected trap).
- `ENVARC:Amitosh_prefs` and `ENVARC:Amitosh/*.prefs`: copy them into the report.

## 8a. Optional features

One at a time, same machine and disk image, off and then on, noting boot time and keeping both logs: `fastflush`
(on by default), `directaline`, `diskthread`, `directvideo`, `supervisor` (experimental, only when it is in the
build). `remote`: the verbs in `docs/MACAGENT.md`. What the guest has and has not covered: `docs/BACKLOG.md`.

## 9. Pass/fail table (copy this and fill it in)

Run: date ______  by ______  package ______  machine ______ (CPU / RAM / card / WB depth / OS / keymap)

| Step | PASS / FAIL / NOT RUN | Screenshot | Notes |
|---|---|---|---|
| 1 Unpack with real LhA, icons present | | | |
| 2.1 Prepare Amitosh from Workbench | | | |
| 2.2 Amitosh (first start, assistant) | | | |
| 2.3 Assistant pages | | | |
| 2.4 Start from the assistant / icon | | | |
| 2.5 First Boot Assistant icon | | | |
| 2.6 Settings MUI and GadTools | | | |
| 2.7 Screen mode requester | | | |
| 2.8 Drawer path with a space | | | |
| 2.9 No Prepare: message, no crash | | | |
| 3 Mac OS 7.5.5 window 1 bit | | | |
| 3 Mac OS 7.5.5 window 8 bit (colour) | | | |
| 3 Mac OS 7.5.5 window 16 bit | | | |
| 3 Mac OS 7.5.5 window 32 bit | | | |
| 3 Mac OS 8.x window 1 bit | | | |
| 3 Mac OS 8.x window 8 bit (colour) | | | |
| 3 Mac OS 8.x window 16 bit | | | |
| 3 Mac OS 8.x window 32 bit | | | |
| 4 Own screen 8 bit | | | |
| 4 Own screen 16 bit | | | |
| 4 Own screen 32 bit | | | |
| 5.1 Quit: Special > Shut Down | | | |
| 5.2 Quit: close gadget | | | |
| 5.3 Quit: Ctrl + LAlt + LShift + Q | | | |
| 6 Mount / eject floppy, CD, hard disk | | | |
| 7 Sound Paula | | | |
| 7 Sound AHI | | | |
| 8 Log checked, nothing alarming | | | |

A package goes out only when 1, 2.x, 3 (at least 7.5.5 at 16 bit and 8 bit), 5.1 to 5.3 and 8 are PASS and every FAIL is either fixed or written into the tester's known problems. Everything that is NOT RUN is stated as untested in `dist-src/TESTGUIDE.txt`.

### Run of 2026-12-07: package 0.1.15, Amigo guest (68060, OS 3.2.3), not real hardware

Icons were started with `OpenWorkbenchObject` (a Workbench start, not a mouse double-click), from a path with a
space. Fresh `ENVARC:Amitosh_prefs`.

| Step | Result |
|---|---|
| 1 Unpack with real LhA 2.15 (agent archive: `lha t`) | PASS |
| 2.1 Prepare Amitosh: Cancel, then Restart now | PASS |
| 2.2 / 2.5 Assistant from `Amitosh` and its own icon | PASS |
| 2.3 Assistant pages | pages 1-3 only |
| 2.6 Settings MUI and GadTools | opened; save/reopen NOT RUN (a GadTools label is clipped) |
| 2.4, 2.7, 2.8 without a space | NOT RUN |
| 2.9 not reserved | PASS for the assistant's warning; Start not pressed |
| 3 7.5.5 and 8.0, window 16 bit (from a Shell, hand-written prefs) | PASS |
| 3 other depths, 4 own screen, 6 mount, 7 sound | NOT RUN |
| 5.1 Shut Down, 5.2 close gadget (Cancel, Quit) | PASS |
| 5.3 Hotkey | PASS with ReserveLow; guest HANG with the PrepareEmul reservation (as 0.1.14) |
| Apps: 7.5.5 Calculator, Chooser, Key Caps, Note Pad, Scrapbook, Find File, Jigsaw; 8.0 SimpleText, Amitosh Control | PASS |
| 8 `Amitosh.crash` | none |

## 10. Lessons from real hardware (keep this list growing)

- **Shell tests prove nothing about icon starts.** Under Workbench there is no CLI, `Output()` is 0, a WBStartup message must be taken and replied, and `PROGDIR:` does not exist in a process started by `SystemTags`. The launcher now resolves its own drawer to a full path and quotes it; `Prepare Amitosh` takes the WBStartup message and opens its own CON: window. Never pass `PROGDIR:` to `SystemTags` / `Execute`, never recommend a global `assign PROGDIR:`. Test from a drawer with spaces.
- **PrepareEmul reboot.** The low Chip RAM reservation is made by `Prepare Amitosh`, which restarts the Amiga; it is lost at power-off (the guest too, at every fresh session). After the reboot the Mac memory in low Chip RAM must not be in exec's free list: Amitosh unlinks stale chunks below `$2000` at start and once a second. `Prepare Amitosh` is `src/amiga/ReserveLow.asm` with `PrepareEmul.asm` linked in as fallback; it does nothing with Caps Lock on or the left mouse button held.
- **Gray versus colour.** The Mac used to come up in grays at 8 bit because the ROM's `NewGDevice()` treats video mode `$80` as the monochrome mode. Fixed by a ROM patch (`rom_patches.cpp`), found by a byte pattern: a different ROM may skip it silently, so check 8 bit colour with every ROM. 1 bit windows are black and white by design.
- **German keymap.** The key table maps raw keycodes by position; not tested on a German keymap on real hardware. In the test: type Y and Z, umlauts, `@`, `{ }`, Option combinations; note the Amiga keymap in the report.
- **Mac OS 8 extension `Shared Library Manager` froze the whole Amiga** (fixed 2026-12-07): it uses CAS2.L, not implemented by the 68060; Amitosh now emulates it. On an older build remove the extension.
- **Do not trust a build as a test**, and do not trust `sprintf` `%d` with 16-bit ints on this toolchain: use `%ld` and casts (it garbled "Window 0 x 640" labels and once wrote a 450 MB log).
- **Guest practice:** wait about 12 s after writing files on the guest before restarting it (unflushed writes vanish); an amiagent screenshot of a running Mac used to crash the guest before the Chip fix (2026-12-06).
- **Real devices only report the truth:** AHI, SANA-II, 64-bit image access, copyback on a 68060, and keyboard maps all differ on real hardware. Say "untested" until it ran there.

## 0.1.16 (2026-12-08)

Guest results are in `docs/BACKLOG.md`, "0.1.16 on the guest".
