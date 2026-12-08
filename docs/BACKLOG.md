# Backlog

State 2026-12-08: 0.2.0 is the first public preview (guest-tested on FS-UAE 68040 and Amigo 68060, packaged, merged
into `main`); 0.1.19 was the one before. History is in `git log`, the test tables in `docs/TEST-RESULTS-*.md`,
older long-form notes in earlier versions of this file.

Order of targets: **high-end Amigas first** (68060, PiStorm and Vampire with RTG). 68030 and lower later.

Words used here:

- **guest**: run on the Amigo emulated Amiga (68060, OS 3.2.3). Says nothing about Emu68 or real caches.
- **real hardware**: only what a tester reported. We have run nothing on a real Amiga ourselves.
- **untested**: builds and host tests (`make test`) at most.

## 0.2.0 (tester release, guest-tested 2026-12-08)

- **Merged:** `friendly-mount` (all Amiga drives on the Mac, double-click mount; next section) and
  `serial-close-fix` (serial close freeze; section below). `nat-browser` (68k browser and `ether nat` test) is
  expected later; merge it here when it is ready.
- **Crash report capped** (`crash_logic.h`, `tests/crash_test.c`). A crash on FS-UAE left a 1.4 GB
  `Amitosh.crash`. The only writer is `crash_report()` in main_amiga.cpp, and it wrote about 700 bytes from a
  static buffer with `MODE_NEWFILE`, so a correct run of that code cannot make such a file. Not established why
  it did; the likely candidates are a corrupted `Write()` length (the report runs on the Mac's stack, in the trap
  handler) or a fault inside the report starting it again. Now: hard limit 2 MB; 512 KB of the volume stay free;
  a nearly full volume gets the 2 KB header only; free space unknown: 256 KB; the old report is deleted first; a
  short or failed `Write()` stops all writing; a second fault while writing parks the task without a second
  report. Contents: version, registers, code around pc (1 KB), stack from a7 (2 KB), 64 bytes at a0 to a6
  (only inside Mac RAM, ROM and low memory), queued log lines, last 64 KB of `RAM:Amitosh-Host.log`. New log
  line `ERROR crash report: N bytes ... (limit, free KB)`. Not yet seen: a real crash writing the new report.
- **Serial at the quit:** `SerialExit()` now closes a port the Mac left open (bounded) before deleting its
  object (before, the process kept a pointer to a deleted object). A process abandoned after a close timeout gets
  up to 3 s more; if it still runs, the program's seglist is taken from the Shell (`cli_Module`) or Workbench
  (`sm_Segment`) and left in memory, logged as `WARNING QUIT ... program code kept in memory on purpose`, rather
  than unloaded under it. Not run anywhere: it needs a serial device that does not answer.
- **Version 0.2.0** (`AMITOSH_VERSION` in main_amiga.cpp, dist-src/README.txt, TESTGUIDE.txt, README.md,
  `scripts/package.sh` usage). **Public "first preview" (2026-12-08): `profile` is now off by default**
  (`profile true` turns it on; documented in README.md and TESTGUIDE.txt). Settings saved by a 0.1.18 to
  0.2.0 test build keep `profile true`, because the prefs file stores every pref; that only affects the tester.
  Archive `Amitosh-0.2.0-preview.lha`; README/TESTGUIDE addressed to the public, not to one tester.
- Status: three CPU builds and `make test` pass. Packaged (`Amitosh-0.2.0-test.lha`, `-WITH-ROM-PRIVATE`,
  `AmitoshAgent-0.2.0.lha`); the binaries run on the guests are the packaged ones. Next: the tester runs it.
- **Guest results 2026-12-08** (FS-UAE 68040 no MMU with the 040 build, Mac OS 8.0; Amigo 68060 with the 060
  build, Mac OS 8.0 slim image and 7.5.5):
  - Fresh prefs (no `extfs` line) boot to the Finder on both; the volume "Amiga" shows every drive plus Amitosh
    Control. Shut Down ends in `QUIT done` on both. Log: `INIT Amitosh 0.2.0` and `INIT EmulOp exception cost`.
  - Saved `extfs WORK:`: FS-UAE (has Work) shows Work's contents as "Amiga", quits cleanly. Amigo (no WORK:)
    prints "The shared folder WORK: was not found; the Mac starts without it." and boots without the volume.
  - Copy both ways through "Amiga": FS-UAE RAM Disk to Macintosh HD and a Mac file into RAM Disk; Amigo the
    same, including an alias with resource fork (.rsrc/.finf written).
  - Mount tab on both: drive, folders, double-click a floppy image mounts it (icon on the desktop), Eject.
    Seen on both: after a double-click opens a drive or folder, the second click selects the row under the pointer
    in the new list (harmless; with injected clicks).
  - Serial with the default `seriala serial.device/0`: Chooser, ImageWriter on the modem port, Finder "Print
    Window...": `SERIAL open serial.device/0: ok, 16 ms` / `SERIAL close ...: ok, 0 ms` (FS-UAE, 8.0) and
    1 ms / 1 ms (Amigo, 7.5.5; the 8.0 slim image has no Chooser or control panels). No hang, clean quit after.
    The "SERIAL at the quit" path (port left open) and a device that does not answer are still not run.
  - **Open, not 0.2.0 specific:** on FS-UAE, opening the PPP control panel (8.0) crashes the Mac: 0.1.19 and
    0.2.0 with `seriala none/0` both give "error of type 3"; 0.2.0 with the default serial gave an address error
    loop once and, the first time, an Amiga-side alert (FS-UAE: exception 3 at Mac RAM+34C74, then "terribly
    stupid" access at 6F7B6F7B), which took the whole Amiga down and wrote no crash report. No SERIAL line was
    logged before any of them, so the serial port is not involved. Not tried on Amigo (slim image has no PPP).

## Friendlier mounting (merged for 0.2.0)

- **All Amiga drives in the Mac volume "Amiga"** (pref `extfs *`, new default, "All Amiga drives" button in both
  settings windows, the assistant offers it): every DOS volume is a folder, plus the Shared drawer's entries
  (Amitosh Control) in the root; details in docs/MACAGENT.md. Seen on screen: FS-UAE 68040 (8.0): drives listed,
  a file copied Amiga to Mac and opened in SimpleText, a Mac file with resource fork copied into Work, a file moved
  from Work to the root (copy plus delete across Amiga volumes), Amitosh Control started from the root (marker found),
  two volumes named Work shown as "Work" / "Work 2" (the second reached through RAM:). Amigo 68060 (8.0): MUI
  settings "All Amiga drives" button sets `*`, Start keeps it, the volume shows Data, Games, Programs, RAM Disk,
  System and Amitosh Control. Not seen: GadTools window, a floppy/USB inserted while the Mac runs (a relabelled
  volume appears only after the Finder window is closed and opened again: the Finder does not rescan by itself),
  CD drive without a disc, names longer than 31 characters, real hardware.
  One FS-UAE boot with `extfs *` crashed in the ROM (vector 5, divide by zero, pc 44A3BD08) before the Finder;
  the next four boots, three of them with `*`, did not. Cause unknown, not reproduced.
- **Mount tab**: disk images marked `[I]` and listed before other files, double-click or Return mounts, status line
  tells what to do with nothing selected. Seen on FS-UAE: double-click mounted a floppy image, Return a CD image,
  row Eject, `MEDIA` through the command file.

## Quiet EmulOps for Emu68 (0.1.19, confirmed by the tester)

- **Tester result (a tester, PiStorm/Emu68 1.1.0-beta.1, 0.1.19):** the old `$71xx` EmulOp cost 19,266 us
  (Emu68's dump), the F-line form 5 us; the Mac's 60 Hz handler went from about 23 ms to about 0.2 ms. His
  benchmark: Amitosh now at 85 to 107 % of ShapeShifter (was 10 to 36 %). This was the PiStorm slowness.

- **EmulOps as F-line words (0.1.19).** Emu68 1.1.0-beta.1 prints a message and register/memory dumps over serial on every execution of a $71xx/$73xx word. They are now $FE40-$FE83 on 68040+ (src/basilisk/include/emulop_code.h); pref `oldemulops true` goes back. Guest (Amigo 68060, 040 and 060 builds, 7.5.5 and 8.0): boots to the Finder, quits via Shut Down, also with `oldemulops` and `directaline`; `supervisor` boots 7.5.5 and bombs 8.0 exactly as with the old words. FS-UAE 68040 (no MMU): default boots, no illegal-instruction samples. Not run: Emu68/PiStorm (does the dump go away, is it faster?), AmitoshAgent after the in-place rewrite of $7139, 68020/030 (keeps $71xx). The log line `INIT EmulOp exception cost` times both forms (0 to 9 us on the guests, meaningless there; on Emu68 it should show the difference).

## Built-in NAT with a Mac browser (guest, 2026-12-08)

- **Works end to end on the guest, no code change needed.** 0.1.19 release `Amitosh.060`, `ether nat`, Amigo
  (its bsdsocket.library 4.1 is the emulator's, not Roadshow). Mac OS 8.0 and 8.1: Open Transport DHCP gives
  10.0.2.15 / 255.255.255.0 / router 10.0.2.2 / DNS 10.0.2.3 (seen in the TCP/IP panel); Netscape Navigator
  3.01 (ships with Mac OS 8) loads frogfind.com, 68k.news, info.cern.ch, textfiles.com, a FrogFind search and
  Wikipedia through FrogFind with a picture; unknown names fail at once; 230 KB text page in 4 to 5 s
  (~50 KB/s incl. drawing). No hang, no crash, no error lines in the host log in about 10 min per system.
- Only trap found: Mac OS ships with TCP/IP **inactive**, so Netscape says "unable to create a network socket
  connection" until the TCP/IP panel is opened and "Make TCP/IP active" is answered Yes. Documented.
- HTTPS sites fail in the 1997 browser (no common cipher); documented: use plain-HTTP old-web sites.
- Private test images: Desktop `Amitosh-0.1.19-MacOS8-Internet-PRIVATE.lha` / `...MacOS81-Internet-PRIVATE.lha`
  (games disks + TCP/IP active + home page and bookmarks). Never commit or upload them.
- Not run: Roadshow/AmiTCP/Miami, real hardware, downloads to disk, mail, Netscape 4.08 / iCab / IE 4.
- Tooling note: amiagent `input_text` into the Mac loses Shift (`:` arrives as `.`, `-` as `/`, capitals as
  lower case); explicit Shift down (raw $60) + key works. Unclear whether Amitosh ignores qualifier-only Shift
  or the injection sends none; a real keyboard sends the Shift key, so testers should not see it.

## Serial close freeze (merged for 0.2.0, open)

- **Workaround until the fix is confirmed:** `seriala none/0` and `serialb none/0` in the prefs. Not needed
  any more once the tester has run 0.2.0 without the freeze.

- **Tester log (PiStorm/Emu68, 0.1.19, his Mac OS 8.x hardfile):** frozen about 34 s into the boot. The last EmulOp was
  `711F` SERIAL_CLOSE: the emulation task was in `Wait(SIGF_SINGLE)` for the serial process, which never ended.
- **Cause (from the code and the Kickstart 3.2 ROM, not seen on hardware):** the serial process's quit path
  (and KillIO) did `if (!CheckIO(r)) { AbortIO(r); WaitIO(r); }` on the read and write requests whether or not
  they had ever been sent, with `ln_Type` forced to 0. In exec 47.115, `CheckIO()` only reports "done" for
  `IOF_QUICK` or `ln_Type == NT_REPLYMSG`, `WaitIO()` sleeps until `NT_REPLYMSG`, and `OpenDevice()` sets neither.
  So a request that was never sent (for example no write since the open) is waited for forever, unless the
  device's Open happens to set one of them. Which device the tester has is unknown (ROM or DEVS:
  serial.device, `*parallel.device` for serialb).
- **Fix:** our own flags track which requests are at the device (`serial_logic.h`). The process waits at most
  1 s for aborted requests; after that it leaves the device open and the requests leaked rather than hang. The
  emulation task never waits unbounded: 5 s for the open, 5 s per command (after that the port is "wedged"
  until it is closed), 2 s for the close. On a timeout it logs and leaves the process to finish on its own;
  whichever side finishes last frees the shared context. A dedicated signal replaces `SIGF_SINGLE`. New log
  lines: `SERIAL open/close <dev>/<unit>: ok|failed, N ms` and `WARNING serial ...`. New test:
  `tests/serial_test.c`. Status: three CPU builds and `make test` pass. Guest 2026-12-08: open and close
  run without a hang on FS-UAE and Amigo (ImageWriter on the modem port, Finder "Print Window..."; 0.2.0 section). Not run
  on real hardware.
  Next: the tester runs the fixed build. Its log will then name the device and show how long the close took.

## Real hardware: what was reported

| Report | State |
|---|---|
| First tester report (2026-12-06): Guru `#87000004` from Prepare Amitosh, "insert volume PROGDIR:" requester, gray screen, model message, freeze at "init", unusable Display list | fixed in source, checked on the guest. The tester later got further (next row); the fixes were not confirmed one by one |
| A tester, A1200 PiStorm CM4, 0.1.13: Mac OS 8.1 boots to the desktop | works; was **very slow**, and one **freeze** |
| A tester, PiStorm/Emu68, 0.1.19: speed | **solved**: 85 to 107 % of ShapeShifter (was 10 to 36 %), F-line EmulOps |
| A tester, PiStorm/Emu68, 0.1.19: freeze | log shows it in EmulOp `711F` SERIAL_CLOSE; fix in 0.2.0, **not yet confirmed** |
| MiSTer BigMig: crash, Guru `80000004` (illegal instruction) | **unexplained**, not reproduced |

## Open, ranked

1. **A guest must never reset the Amiga: Mac OS 8.1 boot resets the host.** Guest, 0.1.19, 2026-12-08: Mac OS 8.1
   with the installer's two Startup Items (Mac OS Setup Assistant, ConvertAICK) back in System Folder:Startup Items
   resets the whole Amiga 17 to 25 s after the start, while the extensions load; 3 of 3 boots of `os81/t81.hfs`.
   Control `os81/clean81.hfs` (same disk, items in "Disabled Startup Items") boots fine. The host log copied
   during the run ends normally, no error before the reset (`os81/q_host.log`, `q01.png`). Cause unknown. On 8.0
   the same two items only froze the Mac (see the 8.0 games image section). `os81/` is the agent scratchpad
   (`/private/tmp/claude-501/s/209192402873/scratchpad/os81/`) and may be gone.
2. **PiStorm freeze.** Found in the tester's 0.1.19 log: serial close (section above). Fix in 0.2.0, not yet
   confirmed. If it still freezes: `RAM:Amitosh-Host.log`, copied at least 30 s into the freeze.
3. **PiStorm speed.** Solved in 0.1.19 (F-line EmulOps, confirmed by the tester). The notes below are from
   the search and stay for reference. Compare on the same machine, one pref at a time, boot time and log:
   `fastflush` on/off, `directaline`, `diskthread`, `directvideo`, (not `supervisor`: 8.x bombs). ShapeShifter is
   reported fine on that machine.
   - `tickirq` (off, guest only): 60 Hz from a `timer.device` software interrupt, missed periods added to
     Ticks. Why the tick process only ran about 18 times a second is **not established**; "HEARTBEAT tick" now
     logs rates and the longest gaps.
   - `irqhold` (off, guest only): emulated interrupts were already held back during EmulOps (all disk, extfs,
     serial and network calls). Only gap found: `Execute68k` did not restore the mask in user mode. "HEARTBEAT
     irq" counts whether that ever happens.
   - `nestirq` (off, guest only): re-enables the exec interrupt signal inside the handler, up to 4 levels.
     Without it nothing further arrives until the Mac's handler returns. That this causes the freeze is a guess.
   - `exacttimer` (off, guest only): Time Manager on the E clock with `timer.device` wakeups (0.5 ms floor).
     Always on: 512 instead of 64 tasks, `PrimeTime(0)` after reinstall, `ADBOp` without completion returns 0,
     quick clicks are queued.
   - `profile` (on in the 0.1.18 to 0.2.0 test builds, **off from the 0.2.0 preview**, guest only): sampling profiler, interrupt latency/loss, presenter and disk
     timing (`PROF` lines) and calibration (`CPU` / `PROF calib` lines: the Amitosh Control `alu` loop and a
     call+memory loop in our code hunk, fresh Fast RAM and the Mac block; before the Mac setup, before the start,
     and every 15 s while the Mac runs; CACR/CacheControl, memory list). Tester baseline: ShapeShifter's `alu`
     result on that machine is about 7.6 ns per repetition, Amitosh's Mac result 46 to 74 ns. Default false
     since the 0.2.0 preview; saved prefs of the test builds keep `profile true`.
     Not covered: supervisor mode. Guest 68060 (7.5.5, 8.0): about 190 samples/s, unknown PC 0 to 2 %, a
     priority 0 busy loop listed by name, Amitosh Control times profile on/off differ by 0 to 3 % (file write
     up to 7 %, noisy); Mac `alu` 117 ns per repetition against 90 ns native with the Mac task running 80 %.
   - `morepatches` (off, guest only): `ltlk 2` SCC wait loop, `SCSIDispatch` restored on `ppci -16409`.
     Not ported from ShapeShifter: the `ltlk` `$2300` to `$2600` change (any mask blocks our interrupts) and
     its LocalTalk speed test retiming.
   - Found 2026-12-08 on the guest, cause unknown: the **supervisor stack grows by 4 bytes** (a Kickstart
     address) on some Amitosh runs, also with `profile false`. Measured 0 to 32 bytes over about 15 runs in one
     boot. Not known whether 0.1.17 does it too, or whether it is specific to the 68060 / this ROM.
4. **MiSTer BigMig Guru 80000004.** Needed: Amitosh version, CPU setting of the core, `Amitosh.crash`, both logs.
5. **Guest hang with the PrepareEmul reservation** ($2000). Mac OS 8.0, SimpleText open, quit hotkey: still
   hangs in 0.1.17. Serial trace: Chip list sound, the "Really quit?" requester opens, one more frame is drawn,
   then nothing. Reproduced again with the wheel-key fix. Also tried, no cure: taking free Chip memory between
   $2000 and $4000 off the list. With ReserveLow (header $4000) the same steps pass.
   `Prepare Amitosh A1200` still hangs the guest at its restart (d0 defect fixed, was not the cause).
6. **Mac OS 8.1 Special > Restart: Sad Mac 0000000F / 0000000A** (F-line exception); the Amiga stays up. Guest,
   0.1.18 and 0.1.19 (`os81/restart_host.log`, `r10.png`, scratch, may be gone). Shut Down works.
7. **Settlers II FAT [k] on Mac OS 8.1: blank white window**, clock stops, Mac busy (waited 10 min). Guest,
   0.1.17 and 0.1.19; the same game on 8.0 reaches its main menu under 0.1.19 (`os81/settlers81_019.log`,
   `settlers80_019.log`, scratch, may be gone).
8. **Supervisor mode** (merged, pref `supervisor`, off): guest 7.5.5 works, boot 16.6 s off / 18.1 s on;
   8.0 bombs as the Finder starts. Never on real hardware. Next step: end of `docs/SUPERVISOR.md`.
9. **Own-screen hang** (`screenswitch`, off). 0.1.17 guest: with ReserveLow, five size changes (640x480 /
   800x600, 7.5.5, 16 bit) with clicks after each: **no hang**. With PrepareEmul the guest hung on an own screen
   while opening Monitors, before any size change. So it is probably item 5 and not mode switching; one run
   each, not proven. Stays off.
10. **Idle CPU:** the Mac uses 100 % unless `idlewait true` (checkbox). 0.1.17 guest, 7.5.5 and 8.0: patched
    ("PATCH idlewait: SynchIdleTime patched"; the other places say NOT found, normal), idle sleeps counted,
    folder opens, quit. Not measured: boot time, disk/sound/network throughput, repeated start/quit, with
    `tickirq`/`nestirq`/supervisor, PiStorm. **Not default on.** When it becomes the default: every saved
    configuration holds `idlewait false` (Save writes it), so a changed default alone does nothing; it needs
    a new pref name or a one-time migration.
11. **0.1.17 guest, passed:** covered window repaint (16 and 8 bit); palette changes (Monitors grays/colours,
    16/256); too small Workbench (tested with a 640x256 PAL screen as default public screen, not a PAL
    Workbench): own 1 bit screen, click and quit hotkey; checkboxes load and save in MUI and GadTools.
12. **AHI sound**, never run. **SANA-II network**, never run (built-in NAT works on the guest, see above).
13. **Speed against ShapeShifter** (guest, 3.11, 8 bit RTG: boot 21.7 s against 16.3 s on 2026-12-06; port 1
    results in `docs/SUPERVISOR.md`). QuickDraw acceleration, 68060 `scod`/Thread Manager patches.

## Guest results of the newest features (2026-12-07)

| Feature (default) | Run | Not run |
|---|---|---|
| `modeswitch` / `resswitch` (on) | 7.5.5 window: 1 to 32 bit, seven sizes | a game switching by itself; Mac OS 8 (test image has no Monitors panel) |
| `screenswitch` (off) | depth changes once | size change hangs the guest |
| `fastflush` (on) | 7.5.5 and 8.0 boot on and off | speed effect on Emu68 |
| `directaline` (off) | 7.5.5 and 8 boot; 0.37 to 0.30 us per trap, benchmark and boot time unchanged | 040, PiStorm, repeated start/quit, own screen, sound, network |
| `diskthread` (off) | 7.5.5 and 8.0 boot; large Finder duplicate intact after restart; floppy/CD mount; ten start / Shut Down cycles | device-backed drives, hard disk image mount, quit during a transfer |
| `directvideo` (off) | 16 bit window repaint; about 0.8 instead of 7.4 ms per frame idle; 16 bit own screen runs | 8 bit window, depth/size switching, own screen 8/32 bit, `nodirect` 1 and 2 |
| `remote` (off), AmitoshAgent | on 7.5.5: STATUS, DIAG, SHOT, click, key, UI, ps, ls, put, get, launch, quitapp, delete, Install/Remove Agent | 8.x, DRAG, TEXT, MENU, UICLICK, resource forks through GET/PUT, ARexx |

## ReserveLow and 0.1.15 on the guest (2026-12-07)

Passed: `CHECK` returns 5 on a cold boot; Workbench start asks, Cancel changes nothing, Restart now restarts
once and reserves to $4000; a warm reset keeps it; first line of Startup-Sequence restarts once, no loop; the
PrepareEmul fallback (forced with a test build) reserves to $2000 with one restart; Mac boots after each.
Not run: a machine with ExecBase in Chip (the real fallback case), escape by mouse button / Caps Lock, FORCE.

## 0.1.16 on the guest (2026-12-08, Amigo 68060, ReserveLow, 640x480x16 window)

- Defaults: 7.5.5 and 8.0 boot, click, double click, drag, menu, typing, 5 min idle (8.0), Shut Down, hotkey,
  close gadget, Ctrl-C: pass.
- `tickirq`, `irqhold`, `morepatches`, `exacttimer`, `nestirq` alone and all five with `frameskip 12`: pass on
  both systems. `tickirq` raises the Mac tick rate from about 55-58 to 60 per second here.
- 10 start/quit cycles: `exacttimer`, and `nestirq`+`exacttimer`+`morepatches`+`frameskip 12`: all quit, no crash.
- All stay **off**: one emulator, never real hardware.
- PrepareEmul quit hang: see item 5.
- Shared folder `extfs Data:` (a whole volume) works on both; the Mac leaves `Desktop`, `.finf`, `.rsrc`,
  `DesktopPrinters DB`, `OpenFolderListDF` in the volume root.

## Fixed in 0.1.17 (guest)

- Shared folder SetEOF never changed a file (`ftruncate` passed the wrong DOS handle). 7.5.5 duplicate is now
  150000 bytes and identical.
- Mouse wheel raw keys ($7A-$7F) went to the Mac as key $FF and wrote past `key_states`. The Amigo guest sends
  about 60 of them per second, so **earlier guest tests ran with this noise**.
- A modifier released while the window was inactive stayed down (reproduced: plain W closed a window).
  Whether that or the key flood caused the once-seen stuck Command with `irqhold`+`nestirq` is not known;
  30 further rounds with both on did not show it.
- The ROM file is closed after loading.

## Found while building the Mac OS 8.0 games image (guest, 2026-12-08)

Causes unknown; both are worked around in that image only.

- The System file as patched by the 8.0 installer stops at about 10 % of "Starting Up". Workaround: the System file from the CD.
- The Mac freezes with the installer's two Startup Items (Mac OS Setup Assistant, ConvertAICK). Workaround: moved to "Disabled Startup Items".

## Needs real hardware

- Workbench starts of all icons, also from a path with spaces.
- Prepare Amitosh (ReserveLow) reboot cycle; where ExecBase lies on PiStorm and MiSTer.
- RTG cards: screen mode requester, own screen in each pixel format, `directvideo`.
- 8 bit colour with each ROM (the fix is a ROM byte pattern, skipped silently when it does not match).
- German keymap typing test (Y/Z, umlauts, `@`, Option combinations).
- 68040, 68060, CPUs without FPU (all builds are soft-float, never run without one), Vampire.
- CAS2 emulation (Shared Library Manager) outside the 68060 guest.
- AHI, CD audio from cue/bin, SANA-II (A4000 with ZZ9000Net).
- Images of 2 GB or more and devices over 4 GB (`tools/seek64probe`).
- PrismRTG.
- `tools/amitoshctl` ARexx scripts (never run anywhere).

## Compiled, never seen on a screen

List requester for more than 8 networks/configurations; named configurations (New / Duplicate / Delete,
`CONFIG=`); several pre-start check messages.

## Features and cleanup

### Emulation
- [ ] `diskthread` step 2b (asynchronous Prime).
- [ ] Remaining privileged traps (SR accesses, about 830 cpusha/cacr per boot).
- [x] Mac OS 8.1 on the guest: updated from the 8.0 games image with the 8.1 updater (2026-12-08); private games
  image packed for 0.1.19. Open problems: items 1, 6 and 7 of the ranked list.
- [ ] 68060: ShapeShifter's `scod` FPU-frame and Thread Manager patches.
- [ ] Drop the PrepareEmul fallback once every first-class target is shown to work with ReserveLow.
- [ ] MacRoman file names in the shared folder. Compare with the kanjitalk755 fork.

### Settings and GUI
- [ ] Checkboxes for the experimental prefs (today: prefs file only).
- [ ] Ask before a configuration switch drops unsaved edits; mirror named configurations to `ENV:`.
- [ ] PAL 256-line Workbench with a colour window (RTG): shows only the top left part.
- [ ] Monitors highlights the remembered size after a restart.

### Mac helper and remote control
- [ ] Hard disk image mount, forced eject, `fBsyErr`, Mount R/W; Agent tab log tail.
- [ ] Dialog items (DITL) and submenus in `UI`; non-US layouts in `TEXT`.
- [ ] Mount view: keyboard navigation, sorting. Several HFS partitions: only the first mounts.
- [ ] CD audio uses AHI unit 0, not the chosen mode. MP3/FLAC tracks play silence (MHI possible, low priority).

### Product
- [ ] Localisation, installer or amipkg package, Aminet.
- [ ] Picasso96 API headers, re-enable PIP.
- [ ] Release check runs nothing (layout and hunk magic only); lhasa cannot unpack our archives (`docs/RELEASE.md`).
- [ ] Review compiler warnings and `-fpermissive` fallout.

## Quality of life

Planned for **0.2.1**:

- [ ] **Drag and drop from Workbench onto the Amitosh window** (AppWindow): files are copied to the Mac (for
      example into a "Dropped" folder on the volume "Amiga", or onto the Mac desktop), disk images are mounted.
- [ ] **Clipboard both ways for text**, later pictures. First check Basilisk's `clip_amiga.cpp`: does it work
      on Amitosh at all?

Not scheduled:

- [ ] "Send report" button: host log, Mac log, prefs and machine info packed into one `SYS:Amitosh-Report.lha`.
- [ ] Clean quit: the close gadget asks the Mac to Shut Down, then quits.
- [ ] Mac clock set from the Amiga at every start.
- [ ] Window/fullscreen hotkey, and 2x scaling for small modes.
- [ ] Automatic freeze report: Mac stalled for more than 30 s: a short report to `SYS:`.
- [ ] Named configurations: finish and show them (compiled, never seen on a screen; see above and
      "Settings and GUI").
- [ ] Start an image by double-clicking a `.hfv` on Workbench.
- [ ] Print to the Amiga printer, or to PDF.
- [ ] German keymap chosen automatically.
- [ ] Mouse wheel scrolling in Mac programs (check first what works today; 0.1.17 only stopped the wheel raw
      keys from reaching the Mac as key $FF).
- [ ] Clearer error messages for a missing ROM or disk image.
- [ ] Seamless windows (like Parallels Coherence): Mac app windows as Workbench windows without the Mac desktop.
      Stages: (1) one chosen Mac window cut out of the framebuffer plus menu bar strip, (2) all windows of one app
      with matched stacking order, menus/dialogs/palettes followed, (3) Workbench icon that launches a Mac app.
      Reuse remote control `UI`/`LAUNCH`. Start after the tester's slowness and freeze are solved.
      Prior art: kanjitalk755/macemu branch `zydeco_rootless` (see `docs/REFERENCES.md`).

## Debugging notes

- Serial trace: build with `ASMDEFS=-DAMITOSH_TRACE` and `-DAMITOSH_TRACE` in `OPT`; Amigo
  `unix.serial_port=TCP://127.0.0.1:2345`. Survives a frozen guest, very slow. `AMITOSH_QUITLOG` traces the exit
  path, `AMITOSH_VIDLOG` writes `Data:amitosh/vid.log`.
- Every fresh guest session loses the PrepareEmul reservation. Wait about 12 s after writing files on the guest
  before restarting it.
- A reboot at quit was seen only while amiagent walked the window list (`docs/TEST-RESULTS-2026-12-06.md`).
