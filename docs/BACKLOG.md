# Backlog

State 2026-12-09: 0.2.1 (clipboard, drag and drop, the release-plan fixes) release-tested on FS-UAE 68040 and Amigo
68060 (section "0.2.1 release test") and packaged as a preview on branch `release-0.2.1`, not merged into `main`; 0.2.0 is the first public preview (guest-tested on FS-UAE 68040 and Amigo
68060, merged into `main`). History is in `git log`, the test tables in `docs/TEST-RESULTS-*.md`,
older long-form notes in earlier versions of this file.

Order of targets: **high-end Amigas first** (68060, PiStorm and Vampire with RTG). 68030 and lower later.

Words used here:

- **guest**: run on the Amigo emulated Amiga (68060, OS 3.2.3). Says nothing about Emu68 or real caches.
- **real hardware**: only what a tester reported. We have run nothing on a real Amiga ourselves.
- **untested**: builds and host tests (`make test`) at most.

## 0.2.1 (branch release-0.2.1, guest-tested 2026-12-09)

`release-0.2.1` = `main` (0.2.0 + boot-wait) + `dnd-clipboard`, version 0.2.1. Three CPU builds and `make test`
pass. Archive `Amitosh-0.2.1-preview.lha` (no ROM, `profile` off).

- **Clipboard, text both ways** (`clip_amiga.cpp` rewritten, pure parts `cliptext.h`, `tests/clip_test.c`; pref
  `clipboard`, default on, checkbox in both settings windows). Before: Basilisk's PutScrap patch wrote an FTXT
  from the emulation task through iffparse, with the **unconverted** Mac bytes; GetScrap was empty, so Amiga ->
  Mac never worked. Now the process "Amitosh clipboard" does all clipboard.device I/O (unit 0, raw FORM FTXT,
  `CBD_CHANGEHOOK`), so a program holding the clipboard can only stall that process, never the Mac. Mac ->
  Amiga: the PutScrap patch copies the text into a message, the process converts and writes it. Amiga -> Mac: on
  a change the process reads and converts the clip and leaves an "offer"; the next GetScrap (emulation task)
  puts it into the Mac scrap with ZeroScrap + PutScrap (`ScrapPutProc`, 8 words in the unused .Sony space of the
  ROM, rom_patches.cpp) under the application's A5. Own writes are recognised by clip ID. Mac Roman (8.1 table)
  <-> ISO-8859-1 with ASCII spellings for what the other side lacks ("1/2", "TM", "..."), CR <-> LF, ANSI
  sequences dropped; `noclipconversion` keeps the characters. 256 KB at most each way. The Amiga clipboard at
  the start is offered too. `CLIP` lines in the host log.
- **Drag and drop from Workbench** (`appdrop_amiga.cpp/.h`, rules in mountcmd.cpp `drop_classify`, `drop_name`,
  `drop_tree_verdict`, tests in `tests/mount_test.c`; prefs `appdrop` (default on) and `dropdir`). The Mac
  window is an AppWindow (presenter process). No drag and drop on an own screen (logged once). The process
  "Amitosh drop" (priority -1) mounts Mac images read-only (sure extensions, or a Mac signature for
  `.img/.dsk/.bin`/others), copies files and drawers (2000 entries, 64 MB, 16 levels; `.info` left out) into
  `dropdir` or `<shared>/Dropped`, names cut to 31 characters with " 2", " 3" for taken ones. Mounting needs the
  Mac Memory Manager at task time: the 60 Hz interrupt `NMInstall`s a notification record that asks for nothing
  visible; its response procedure (ROM, after `ScrapPutProc`) calls host function 20, which mounts and writes the
  `DROP:` lines into the Mac log. Window title shows progress and a summary for 8 s.
- **Fixed on the guest (2026-12-09):** (1) the AppWindow was never made: the presenter starts in VideoInit and
  called `appdrop_open()` before `AppDropInit()` had read the pref; it reads the pref itself now. (2) A taken name
  became "random 0.bin": `drop_name()` used `sprintf("%d")`, and the Amiga link uses amiga.lib's RawDoFmt
  `sprintf` (16-bit `%d`); `%ld` now.
- **Guest results (Amigo 68060, OS 3.2.3, 060 build, 2026-12-09)**, Mac OS 8.0 slim image unless noted:
  - Boot-wait still holds: ROM start to System 2.0 s.
  - Drop a floppy image (HFS) on the window: mounted read-only at once ("Amiga Test Disk" on the desktop);
    also ~5 s into the boot (Mac uptime 5.5 s), behind a modal Finder alert, and on 7.5.5. A 48 MB file with an
    HFS volume inside (no image extension) mounted as hard disk, by signature. An 800 KB random `.img` was
    copied, not mounted.
  - Drop a text file, a binary file, a drawer: copied into `Shared/Dropped` (created on first use); the Finder
    shows them in Amiga > Dropped. Same name again: "Gruesse 2.txt" ... "Gruesse 4.txt", "Sub 2". Drawer with
    156 MB refused (title and log), whole disk (RAM Disk) refused. Title "copying big.dat, 6%" during a copy.
  - Shut Down during a 156 MB copy: copy stopped (DOS error 304), partial file deleted, `QUIT drop process
    ended`, `QUIT done`.
  - Amiga -> Mac: umlauts, ß, ©, «», ½ ("1/2"), three lines: right in the Finder's Show Clipboard, in a Finder
    name field (Paste) and in SimpleText (7.5.5), also when SimpleText already ran before the Amiga clip changed.
    A 111 KB clip went into the scrap (the Finder says "not enough memory to show the Clipboard": its TextEdit
    limit); 272 KB refused with a log line; a picture (FORM ILBM) logged as "no text"; an empty FTXT ignored.
  - Mac -> Amiga: a Finder name with umlauts and four lines from SimpleText (7.5.5): right in the Amiga
    clipboard (ISO-8859-1, LF), immediately at Copy.
  - Own screen (`scr/50031000/16`): log says no drag and drop there; clipboard Amiga -> Mac works.
  - `clipboard false` / `appdrop false`: `INIT ... off` lines, no CLIP reaction, drops ignored (no AppWindow).
  - Settings: MUI (page Network & Sound) and GadTools show "Clipboard" and "Drop files on the Mac window";
    switching and Save writes `clipboard`/`appdrop` and both read back.
  - Every run quit with `QUIT done`, no crash report.
- **Not run:** several icons in one drop (amiagent cannot hold Shift during a drag; the code loops over the
  AppMessage arguments); Mac -> Amiga over 256 KB (no Mac program here makes that much TEXT); `noclipconversion`;
  `dropdir`; GadTools window on a 640x256 screen; a mode switch while dropping; 68020/68040 builds; real
  hardware.
- **Seen, not 0.2.1:** a file renamed on the Mac in the volume "Amiga" gets the Mac Roman bytes as its Amiga
  name ("Größe" -> "Gr§e"): extfs does not convert names. The "the Mac took the Amiga text" log line appears
  only at the clipboard process's next wake-up.
## 0.2.1 release test (2026-12-09)

Guests: own FS-UAE copies (68040 no MMU, 040 build, OS 3.2.3) and Amigo (68060, 060 build). Private images, not
in the repo.

| Test | Guest | Result |
|---|---|---|
| 10 cold boots each, Mac OS 8.0 and 8.1, fresh XPRAM | FS-UAE | 20/20 Finder, `INIT Amitosh 0.2.1`, `signature NuMc`, wait patch, no PROF lines, no ERROR, abs4 0, QUIT done 20/20; ROM->System 7-8 s (FS-UAE speed) |
| 3 more cold boots each, 8.0 and 8.1, with the final 040 build (all fixes below) | FS-UAE | 6/6 Finder, NuMc, wait patch, no PROF, QUIT done; Appearance 8.0 "dialog added, FrontWindow added", 8.1 "dialog NOT found, FrontWindow added" |
| Fresh 8.0 boot | Amigo | ROM->System 2 s, Shut Down -> QUIT done |
| Final 060 build: 8.0 and 7.5.5, hotkey then Shut Down, twice each | Amigo | Finder, 0 ERROR, QUIT done; free memory unchanged between runs |
| Special > Restart, 8.0 and 8.1 | FS-UAE | back to the Finder, then QUIT done |
| PRAM kept through Restart and Shut Down (markers written into XPRAM) | FS-UAE 8.0/8.1 | kept, ENV = ENVARC. A real control-panel change: not run (injected click did not register) |
| Quit hotkey, Shut Down, start again in one Amiga session | Amigo 8.0 and 7.5.5 | QUIT done each time; free memory equal after the tab15 fix (below); supervisor stack still +4 on some runs (item 8) |
| 8.1 with Setup Assistant | FS-UAE | Amiga stays up (abs4 counted, put back); Mac stops with crash report vector 8 at `move (sp),sr` ($46D7) in LocalTalk code. Emulating $46D7 in doprivviol was tried: then the whole emulated Amiga hung (Guru), so it was reverted; open as 2b |
| PPP 8.0 / 8.1 | FS-UAE | opens / crashed (FS-UAE itself died: the Mac ran into the vector table) -> fixed, see below; opens |
| `ether nat`, Netscape 3 on frogfind.com, ~6 min | FS-UAE 8.0 | no NAT lines, no ERROR, QUIT done |
| Drag and drop (floppy image, text file), clipboard both ways | Amigo 8.0 | pass |
| Relabel RAM: -> shown in "Amiga"; Mount tab double-click, image mount, row Eject | Amigo 8.0 | pass |
| 7.5.5 boot and quit | Amigo | pass |
| 68020 build | FS-UAE 68020 (`uae_cpu_compatible`), 7.5.5 | **fails**: the whole emulated Amiga hangs in EmulOp $7119 VIDEO_CONTROL at Mac ticks 2-4; 0.2.0's 020 build the same, so not a regression. 8.0 needs a 68040. Cycle-exact A1200 too slow, non-compatible mode crashed FS-UAE |

Fixed during the test (none a regression against 0.2.0):
- **128 KB lost at every quit**: `VideoExit()` never freed the shared 15-bit lookup (`tab15`, 131080 bytes).
  Amigo: free memory fell by 131080 per start/quit; 0 after the fix over three runs.
- **Drag and drop did not start on the 68020 guest** ("the drop process did NOT start"): the drop process
  started at priority -1 and never ran within `AppDropInit()`'s wait on a busy slow machine. Now it starts at 0
  and lowers itself to -1 once ready. FS-UAE 68020: "appdrop: on".
- **PPP on 8.1**: 8.1's Appearance INIT -20233 has the same activate handler as 8.0, ending in
  `movem.l (sp)+,d4-d5/a2-a3 ; rts`; `hwpatch_appr_frontwindow` accepted only `rts` at the done label. Now both
  (host test added). Real resources: 8.0 nil=1 front=1, 8.1 nil=0 front=1 (the dialog-filter code is not in 8.1).
  FS-UAE 8.1: log "FrontWindow added", PPP window opens, QUIT done.

Open from the test: 68020 hang (new item below), supervisor stack +4 (item 8), 8.1 Setup Assistant (2b).
Not run: a real PRAM control-panel change, several icons in one drop, PAL screen, real hardware.

## Release plan

### 0.2.1: drag and drop, clipboard, and every known bug fix

Features: drag and drop onto the window, shared text clipboard (branch `dnd-clipboard`, being guest-tested).
Already fixed for it: long wait before the Happy Mac (`boot-wait`, merged into main). Bugs, in order:

1. [x] **iCab + google.com (HTTPS) over `ether nat`: Mac crash, then the whole Amiga** (tester, PiStorm;
       ShapeShifter survives the same steps). Fixed (branch `nat-crash`): Mac frames over 1514 bytes overflowed an Amiga buffer; not reproduced on FS-UAE.
2. [x] **Mac OS 8.1 with its Startup Items resets the Amiga** (ranked item 1). Fixed, branch `fix-pram-restart`:
       the Mac cleared address 4 (ExecBase); section "PRAM and Restart". Left: the Mac itself still hangs there (2b).
   2b. [ ] **Mac OS 8.1 Setup Assistant hangs the Mac** (no longer the Amiga): Mac Ticks stop right after it loads
       AppleTalk (atlk 1, ltlk); same Mac writes the value $0F to address 4, so likely LocalTalk code using a
       hardware base of 0. Workaround: Startup Items off. Release test: crash report vector 8, privileged
       `move (sp),sr` ($46D7) not emulated, pc in LocalTalk code (`... 46D7 08EA 0000 03AA`). Emulating it (like
       popsr without the pop) made the whole FS-UAE Amiga hang with a Guru instead: the code after it probably touches
       hardware that is not there (FS-UAE logged address errors). Better: keep LocalTalk from loading.
3. [x] **PPP control panel crashes Mac OS 8.0 on FS-UAE**, once with an Amiga-side alert (0.2.0 section).
       Cause: the Appearance Extension's dialog filter reads a NIL window, i.e. Mac low memory, where Amitosh's
       ROM address makes a flag look set; fixed with two resource patches (branch `fix-ppp`). PPP opens.
4. [x] **Special > Restart: Sad Mac 0000000F / 0000000A** on 8.0 and 8.1 (ranked item 6). Fixed, branch
       `fix-pram-restart` (section "PRAM and Restart").
5. [x] **PRAM is reset at every start**: the ROM's XPRAM signature check fails (boot-wait section). Fixed,
       branch `fix-pram-restart`.
6. [ ] **Settlers II on 8.1: blank white window** (ranked item 7).
7. [ ] **Hang with the PrepareEmul reservation** (ranked item 5).
8. [x] **Supervisor stack grows by 4 bytes** on some runs (ranked item 3, last note). Found an unbalanced path:
       `doTrapXX` (a Mac `TRAP #0-15`, asm_support.asm, inherited from Basilisk II) removed 8 of the 12 bytes
       (vector number + 4-word frame) from the supervisor stack, so every Mac TRAP left 4 bytes behind. Fixed.
       Not confirmed that this is the leak seen on the guest (the bytes left would be the low pc word and the
       frame's format word, not obviously "a Kickstart address"); watch `CPU ... supervisor stack N bytes in use`.
       **Release test 2026-12-09 (Amigo 060): still grows**: 12, 16, 16, 16, 20, 20, 20, 24, 24, 28 over repeated
       starts in one Amiga session, after both the hotkey and Shut Down. So there is a second unbalanced path.
       **Static review 2026-12-14 (branch `claude/gifted-wright-fenhj8`, not assembled: no vasm in that
       session; untested).** Every exit of asm_support.asm that leaves the supervisor stack without `rte` was
       checked against the frame it is given. Four inherited Basilisk bugs, fixed:
       - `doillinstr`, not an EmulOp (goes to the Mac's vector $10): removed 12 bytes after popping the 4-byte
         vector slot, so 4 more than the format 0 frame. Each real illegal instruction in Mac code left the SSP
         4 bytes *higher*; later exceptions then write above SysStkUpper. Shows as fewer bytes "in use", so not
         the growth above.
       - `pvrte` (emulated Mac `rte`): for a Mac frame larger than format 0 it copied the extra words to the
         supervisor stack *above* the 8-byte privilege-violation frame, i.e. over memory above the stack; our
         `rte` never uses them. Now they are only skipped on the Mac stack (USP ends where it did before).
       - `dofline_mac`: assumed a format 0 frame, but it is also where non-format-0 F-line frames go (68040/060
         unimplemented FPU instruction: format 2 or 4). Left 4 or 8 bytes on the supervisor stack and gave the
         Mac a cut frame. Now copies and removes the whole frame by `StackFormatTable`. The only one of the four
         that *grows* the stack in steps of 4: a candidate for the growth above, not proven (it needs an FPU
         instruction that 68040/68060.library does not take first).
       - `trapcrash`: removed 12 bytes whatever the frame; a format 2 frame from `domacexc` (vectors 5-7 outside
         Mac code) or a bus error frame left the rest. Now by format.
       Next: assemble, then on the Amigo guest watch `supervisor stack N bytes in use` over ten starts, and count
       `_FlineMacCount` per run to see whether the F-line path is what grows it.
9. [x] **Finder does not show a newly mounted Amiga drive** until the window is reopened. Cause: the Finder
       rescans open windows only when the volume's modification date changes; extfs took it once at mount
       (`root_stat`). Fixed: the root is stat'ed again (at most once a second, from every extfs call) and
       `vcbLsMod` / `ioVLsMod` follow it, also from a 1 Hz check (the idle Finder reads the VCB without calling
       us). Second cause: the "*" root's date was max(time() at the last list change, Shared drawer date), and
       on FS-UAE the drawer date was an hour ahead of time(), which hid every change; the reported date now steps
       past the last one whenever the list changes. Guest (own FS-UAE copy, 68040, 8.0, `extfs *`): `Relabel RAM:
       Scratch9` with the "Amiga" window open: the window shows Scratch9 within 10 s, log
       `EXTFS the shared root changed: volume date moved on`.
10. [x] **One ROM crash (vector 5, divide by zero) with `extfs *` on FS-UAE**. Cause proved (branch `fix-021b`,
       FS-UAE 68040 no MMU, Mac OS 8.1): the same CLKNOMEM bug that `fix-pram-restart` fixed. At boot the Start
       Manager ($D54 -> $DE0) picks the main screen's mode from the video slot's PRAM record: `sReadPRAMRec`
       (pseudo-slot $B from UniversalInfo, XPRAM $56-$5D, mode byte $58; main.cpp writes `B2`, the boot depth's
       mode, 0). The 8-byte `_ReadXPRam` returned the stack buffer unchanged, so the mode byte was stack garbage.
       It is checked only with `sFindStruct` in the video sResource, where $01/$02/$04/$08/$0A/$0B also exist
       (type, name, driver, ...): a garbage $0B passed, NewGDevice got mode $0B, the driver's SetMode answered
       paramErr (-50), InitGDevice left the PixMap empty (pixelSize 0, rowBytes 0, no bounds), and InitGraf's
       `divu.w` at $31622 divided by 0. Evidence: new driver-call trace (video.cpp, 32 calls, in the crash report
       and readable from the Amiga) plus a GDevice dump of a failed boot: `Control 2 mode $000B -> -50`,
       `gdMode $0000000B`, PixMap all zero but baseAddr; a good boot shows `Control 2 mode $0080 -> 0`,
       pixelSize 16. Since the divide-by-zero vector goes to the Mac's own handler (domacexc), a failed boot no
       longer writes a crash report: the Mac restarts and hangs in the ROM hardware probe (mac ticks 2-3, EmulOps
       942). Rates, same image and prefs, 20 cold boots each: old CLKNOMEM (fix-021b part A) 5 of 20 hung at
       ticks 2 (the trace of a hung one shows the $0B SetMode); with `fix-pram-restart` (release-0.2.1 + trace)
       0 of 20, and every boot's first SetMode was mode $80. So the PRAM fix is the fix; this branch adds only
       the driver-call trace (`VideoTraceFormat` in `Amitosh.crash`, `VIDEO driver call trace at` in the log).
       Not run: 68020/68060 on a guest, other Mac OS versions, real hardware. Old notes:
       Reproduced 2026-12-08 on a private FS-UAE copy (68040, no MMU, 0.2.0+fixes, `extfs *`): 1 boot in 6
       (the first after cloning the image; not again with the same XPRAM file). **Not extfs**: it happens about 1 s
       into the boot. The ROM base is not page aligned (`rom 44A0684C`), so pc 44A37E70 is ROM offset $31624, and
       the 0.1.19 crash (pc 44A3BD08, rom 44A0A6E4) is the same offset: the instruction after `divu.w d1,d0` at
       $31622, in the boot code that copies the main screen into QuickDraw's screenBits (rowBytes / `pixelSize` of
       TheGDevice's PixMap, `0xCC8` -> gdPMap -> +32). So the main GDevice sometimes has pixelSize 0 at that
       point; why is open (slot ROM VPBlocks are fine; the code just before reads the 'scrn' resource). Next: catch
       it with a Mac memory dumper (a local tool, not in the repo; prints MainDevice/TheGDevice/DeviceList and their
       PixMaps; Mac RAM is addressed directly from the Amiga side) right after a crash. Crash report header fixed
       on the way (libnix `%x`/`%d` are 16 bit).
11. [x] **Mount tab: the click after a double-click selects a row in the new list.** Fixed (branch `fix-small-021`):
       a click within the double-click time after the list changed is ignored. Guest (own FS-UAE copy, 8.0):
       double-click on Host: and on images: the new list opens with "Selected: (none)" and the row under the
       pointer unselected; a later single click selects as before.
12. [x] **Several HFS partitions in one image: only the first mounts.** Cause: the disk driver had one drive per
       image and took the first `Apple_HFS` entry of the map. Fixed: every further `Apple_HFS` partition (up to 8)
       becomes its own drive sharing the file handle, both for `disk` prefs and for the Mount tab; the Mount tab's
       Eject ejects all of them, the image is closed once the last one is gone (`imgfmt_find_hfs_n`, tested in
       imagefmt_test). Guest (own FS-UAE copy, 8.0): a hand-made APM image with two HFS partitions
       (`TwoParts.hfv`) mounts both volumes from the Mount tab; the row Eject removes both; put away one in the
       Finder and the media entry stays, put away the other and it goes.
13. [x] **PAL 256-line Workbench with a colour window shows only the top left part.** Cause: no Mac size fits
       256 lines, so the 800x600 window stayed and `WA_AutoAdjust` shrank it. Fixed: a colour window for which
       no Mac size fits the Workbench opens an own true colour RTG screen of the window size (or 640x480) instead,
       logged as `VIDEO no Mac size fits ...`; without such a mode it stays as before and says so. Untested.
14. [ ] **CD audio ignores the chosen AHI mode** (uses unit 0). Not changed: the CD player streams through
       `ahi.device` (CMD_WRITE), and the device interface has no mode, only units (set in AHI prefs). The chosen
       mode (`sound ahi/<id>`) is an ID for the low-level API (`AHI_AllocAudio`), which audio_amiga.cpp uses for the
       Mac's sound. A proper fix is either (a) the CD player on the low-level API with its own `AHI_AllocAudio`
       (two dynamic sounds, double-buffered from a SoundFunc; fails when the mode's driver allows one
       allocation only, which the Mac's sound already holds), or (b) better, a second channel in the Mac sound's
       own allocation (`AHIA_Channels 2`) fed by the CD player. Both need an AHI test machine; AHI was never run.
15a. [ ] **68020 build hangs early** (release test, FS-UAE 68020 `uae_cpu_compatible`, 7.5.5): the whole
       emulated Amiga stops inside EmulOp $7119 (VIDEO_CONTROL) at Mac ticks 2-4. 0.2.0's 020 build the same.
       Not seen on 040/060 (F-line EmulOps there). Needs a look at the $71xx path + a real 68020/68030.
15. [ ] Waiting for the tester: serial freeze fix confirmed? MiSTer Guru 80000004 (needs logs).
16. [x] **16-bit printf conversions** (branch `fix-021b`). Proven: the link map shows `sprintf` comes from
       amiga.lib (`libamiga.a(sprintf.o)`, 20 bytes: a `RawDoFmt` call, LVO -522), because `-lamiga` is named on
       the link line; `snprintf`, `vsprintf`, `printf`, `fprintf` come from libnix (standard C). A probe linked
       with Amitosh's flags, run on the FS-UAE guest: `sprintf("scsi%d", 3)` -> `scsi0`, `"%d %d %lx", 3,
       0x12345, x` -> `0 3 12345` (everything after shifted), `"%c%c"` -> empty, return value an address
       (1079701266), while `snprintf`/`printf` print `scsi3 74565 12345`. RawDoFmt also has no `%i %p %+ %*
       %lld`. kprintf, hlog, mlog, vlog, kvlog and profile's `add` format with RawDoFmt too. Real bugs this hid:
       `scsi%d` (every `scsiN` pref read as `scsi0`, so units 1-7 never opened), the floppy pref
       `/dev/mfm.device/%d/...` (always unit 0), the slot ROM's revision string, `STR_SCSI_BUFFER_ERR`, and
       ~400 debug/log lines (`D(bug(...))`, `IDLELOG`, `mlog` in timer.cpp and rsrc_patches.cpp). Fixed: every
       such format is `%ld/%lu/%lx/%lc` with a `(long)`/`(unsigned long)` cast (`%p` -> `%08lx`, `%X` -> `%lx`).
       Guard: `tests/fmt_check.py` (first step of `make test`) parses every Amiga-built source and fails on a
       16-bit conversion, an unknown conversion or a used `sprintf` return value in a RawDoFmt format, also
       for `GetString(STR_...)` formats; `fmt-ok` in a comment opts a line out. Untested on the guest: a
       `scsi1` pref (no SCSI device there); the debug lines (DEBUG builds only) were compiled with DEBUG 1.

### 0.2.2: robust and tester-friendly

- [ ] A crashing Mac must not take the Amiga down (general guard; no MMU, so catch and stop the Mac cleanly).
- [ ] "Send report" button: logs, prefs and machine info in `SYS:Amitosh-Report.lha`.
- [ ] Automatic freeze report to `SYS:` when the Mac stalls for more than 30 s.
- [ ] Close gadget = Mac Shut Down, then quit.
- [ ] Mac clock from the Amiga at every start.
- [ ] Clear error messages for a missing ROM or disk image.
- [ ] German keymap chosen automatically.
- [ ] Idle CPU (`idlewait`) tested and made the default (needs a migration, see ranked item 10).

Later: seamless windows, printing, named configurations, double-click `.hfv`, mouse wheel, 2x scaling,
supervisor mode, AHI and SANA-II on real hardware.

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
  - **Found 2026-12-08 (branch nat-crash, diagnostic build on FS-UAE 68040):** PPP calls a NULL function
    pointer. Its code saves the original `_FrameRoundRect` ($A8B0) in a global when it patches that trap, but
    it patches only if the byte at ExpandMem($2B6)->$2A8->+$0E is non-zero; under Amitosh it is 0, the patch
    is skipped, and the drawing code still calls the saved (NULL) address (`move.l abs,a0; jsr (a0)`, return
    address in PPP, stack filled with $6F7B). The Mac then executes its vector table from address 0 until an
    illegal word ($1A/$1E: Mac "error type 3"); what those words do varies with the vectors, which explains
    the other outcomes (type 10, address error loop, the "terribly stupid" access at 6F7B6F7B, once an
    Amiga alert). Next: what that ExpandMem structure is and why the byte differs from a real Mac (Appearance
    or QuickDraw globals?); compare with Basilisk II. No MMU, so a jump to 0 cannot be fenced off in general.
  - **Fixed on the way (commit 2420582):** a Mac zero divide, CHK or TRAPV (vectors 5 to 7) parked Amitosh
    with a crash report instead of going to the Mac (ShapeShifter routes them); now the Mac's handler gets
    them when the pc is in Mac RAM/ROM. Seen working on FS-UAE: the intermittent boot-time zero divide at
    ROM+31624 (`divu` by a word at a4+$20 that is 0; another agent's prfs/div0.log has it too) now ends in
    Mac "error type 4" instead of a parked Amitosh. And the crash report: `sprintf` is amiga.lib's RawDoFmt
    wrapper, whose return value is no length, so `crash_report()` wrote memory until the limit (2 MB on every
    report seen today, the 1.4 GB file before the limit) and printed values shifted by 16 bits (`%04x`, `%d`).
    Fixed with l formats and strlen(); not yet seen writing a real report.
  - **Cause found and fixed (branch `fix-ppp`, 2026-12-08, FS-UAE 68040, 8.0):** the entry above had it half
    right. ExpandMem+$2A8 is the Appearance Manager's globals (the Appearance Extension, `INIT -20233`, puts
    them there) and the byte at +$0E is its "system-wide appearance" flag, read from its `pref -20233`; under
    Amitosh it is 1, as on a real Mac, the `_FrameRoundRect` patch is installed and its saved pointer is the
    ROM routine (logged). The crashing code is that patch, in the Appearance Extension, not PPP. What actually
    happens (registers and user stack captured at the moment of the jump): Appearance's standard dialog filter
    gets an activate event while `FrontWindow()` is NIL (the PPP control panel opening) and reads
    `spareFlag` ($71) of that NIL window, i.e. the low-memory byte $71, part of the level-4 autovector, which
    holds a ROM address. On a real Quadra the ROM is at $408xxxxx, the byte is $80, nothing happens. Amitosh's
    ROM sits where the Amiga allocated it ($44A0xxxx-$44A2xxxx on FS-UAE), bit 5 is set, and Appearance draws
    the default-button ring of the NIL window: `SetPort(NIL)`, `FrameRoundRect`, the ROM's FrameRoundRect
    reads `thePort->grafProcs` = the long at $68 (the level-2 autovector, ROM+$9B40), takes `rRectProc` at +12
    (code bytes, 0) and jumps to 0; the Mac runs its vector table. So it depends on the ROM address: another
    Amiga memory layout may never show it, or show it in other Mac programs that call the standard filter with
    no front window.
    Fix (`rsrc_patches.cpp` CheckLoad, patterns in `hwpatch.h`, host test `tests/hwpatch_test.c`), two patches
    in `INIT -20233`: (1) the filter refuses a NIL dialog that equals a NIL window (same 16 bytes); alone it did
    not help (2 runs, still the jump to 0). (2) the activate handler returns at once when `FrontWindow()` is NIL
    (a NIL test before `btst #5,113(a0)`, one `_FrontWindow` less, same 26 bytes): this is the path that
    crashed. Both match the code around them, log `PATCH Appearance INIT -20233: ...` with "added"/"NOT found",
    and change nothing else.
    Seen on FS-UAE (68040 build, Mac OS 8.0): before, PPP crashed on every run that reached the Finder (5 with
    diagnostic builds today, plus the runs above); after, the PPP window opens (4 runs), Options... opens its
    dialog with the default button ring, Return closes it. Once (1 of 3 runs with Options...) PPP then quit
    with "error of type 2" (FS-UAE: address error at Mac RAM+$311BC4); not traced, may be a second bug. The
    intermittent boot-time zero divide (above) hit 4 of 15 runs and has nothing to do with PPP. Not run:
    Mac OS 8.1 (its Appearance may differ; the log then says "NOT found"), 7.5.5 (no Appearance Extension),
    real hardware, 68020/68060 builds (built only).
  - **A guard for jumps to address 0 (tried, not in the build):** with the long at 0 set to $4AFC4AFC
    (`ILLEGAL`), the same crash became a clean Mac "The application has unexpectedly quit, error of type 3" and
    the Finder kept running, instead of the vector table running. Not shipped: something writes an Amiga
    address to location 0 early in every start (e.g. $405E7C50, $406E6F80, three writes of one value at the
    first second; the writer is not found), so the guard would have to be re-armed from a periodic task and
    would overwrite that; and a NIL handle dereference in a Mac program would then read from $4AFC4AFC, which
    is unmapped Zorro III space on many Amigas (a bus error where today it reads RAM). Worth doing once the
    writer of location 0 is known.

## PRAM and Restart (branch `fix-pram-restart`, FS-UAE 68040, Mac OS 8.1, 2026-12-08)

- **PRAM wiped at every start, cause proved (ROM code + host test).** The ROM's ClkNoMem (Quadra 700/900 at
  $841BA) keeps d0 and d1 and reads into the low byte of d2 only (`roxl.b`). Basilisk's EmulOp CLKNOMEM returned
  d0 = 0, d1 = d2, d2 = byte. (a) The power-on check at $B2FE collects "NuMc" with `lsl.l #8,d2` between four
  reads: it saw $00000063, so it rewrote the signature and cleared $00-$07 and $20-$FF on every start (the
  "check at $C60C" of the boot-wait notes is the later InitUtil copy of the same test). (b) _ReadXPRam /
  _WriteXPRam ($B1AE) keep the next command in d0: every byte after the first became command $8438 = a
  *write* to XPRAM $01 of the caller's buffer byte, and the read gave back the buffer unchanged. So every
  multi-byte PRAM read returned stack garbage and $01 got random values (the changing "$8438" writes; `$8438`
  is decoded correctly, bit 15 is the ROM's carry trick, not an address bit). Fix: `clknomem.h` (decode +
  register results like the real routine for ROM_VERSION_32; classic ROMs keep upstream behaviour), host test
  `tests/clknomem_test.c` replays the ROM's loops (old behaviour fails them). Upstream Basilisk II and
  kanjitalk755 have the same code (d0 = 0, d1 = d2).
- **Restart Sad Mac, cause proved (FS-UAE).** New log line `HEARTBEAT fline: N F-line exceptions passed to the
  Mac, last at ... (rom ...), opcode ...`. It showed `pmove tt0` at ROM $86D3C, in _HWPriv selector 8 (protect the
  RAM disk, $86EF0), called by the ROM's RAM disk driver ($E7B08). Why a RAM disk: InitMMU reads PRAM $AF (RAM
  disk size) and $8A through the routine at $84000, which Basilisk replaces by EmulOp READ_XPRAM2 (returns d0);
  but InitMMU takes the byte from its buffer (a3), which nobody wrote: stack garbage. On a first start Mac RAM
  is cleared (0, no RAM disk); after Restart the old stack gave a 25.5 MB RAM disk, odd BootGlobs MMU flags
  ($66/$4E instead of 0), then the 68030 MMU code. Fix: READ_XPRAM2 writes 0 to the buffer (what every first
  start saw; PRAM $AF/$8A are not honoured there, as before). Also: _HWPriv selector 8 returns noErr at once
  (`hwpriv_patch.h`, found by the dispatcher pattern, host test `tests/hwpriv_test.c`; log `EDisk protect patch
  at 5464`); RESET clears d3-d7/a2-a5 (Mac OS 8 leaves d6 = 'rest') and Mac low memory $8-$1FFF (no warm
  start), and leaves the Mac with SR $2700 (the ROM's `move #$2700,sr` at $8C is what RESET replaces).
- **Mac OS 8.1 Setup Assistant resets the Amiga (item 2), cause proved (FS-UAE).** Only the Setup Assistant
  (ConvertAICK alone boots fine). Right after it loads AppleTalk (atlk 1, ltlk) the Mac writes to address 4: the
  value seen there was 0, later $0F (5 writes per run). Address 4 is AbsExecBase. Kickstart's exception dispatch
  for user-mode exceptions (3.2: $F80C5C, `movea.l $4.w,a0`, ThisTask, tc_TrapCode) then took a garbage trap
  handler: the next exception jumped to address 0 in supervisor mode, an illegal instruction there gave Guru
  80000004 (task field 400022E4, the supervisor stack), and after the alert timeout exec rebooted. Evidence: a
  diagnostic build recorded the last vector 4/8 exceptions (PC, SR, $4) into chip memory that survives the reboot;
  the last privilege trap still saw $4 = $4000089C, the illegal one at PC 0 (SR $2004) saw $4 = 0; ExecBase
  LastAlert after the reboot was 80000004. No exception reached Amitosh, so the host log and the trace build
  showed nothing. Fix: `abs4_guard.h`, a 44-byte stub in front of each CPU vector 2-63 (ShapeShifter's FIX4):
  puts ExecBase back at 4 if it changed, counts it, jumps on; CCR kept; installed after MoveVBR, removed at quit
  (stubs left if a vector was taken over). Log `INIT abs4 guard`, `HEARTBEAT abs4: the Mac overwrote address 4
  ... N times, last value X`. Host test `tests/abs4_test.c` (bytes checked against vasm). Guest: before 6 of 6
  runs reset the Amiga 30-60 s after the start; after, the Amiga stayed up (Setup Assistant on screen, 200 s+),
  log "overwrote address 4 5 times, last value F". The Mac itself hangs there (Ticks stop): item 2b. The
  MiSTer Guru 80000004 of the release plan may be the same thing (not checked). Real hardware not run.
- **Tried and dropped:** clearing all Mac RAM on RESET made the restart clean but reset the Amiga (FS-UAE log:
  address error in Kickstart at $F818E6, then exec's reboot): some Amiga structure lives in Mac RAM (the
  emulation task's swapped stack is the whole Mac RAM block). Not investigated further; do not clear Mac RAM
  under a running Amitosh.
- **Guest (own FS-UAE copy, 68040, no MMU, 040 build, Mac OS 8.1 `MacOS81-HD.img`):** Special > Restart: before,
  Sad Mac (F-line at rom $86D3C) 3 of 3; after, the Finder again with the same BootGlobs as the first start, no
  RAM disk, Amiga up (2 of 2 with the final code, plus earlier variants). PRAM: markers at $30 and $E8 in the
  saved XPRAM survived a start and Shut Down (the ROM used to clear $20-$FF); log `signature NuMc`. Boot-wait
  still patched (`ROM wait patch at 146E`), FS-UAE ROM to System about 8 s as before.
- **Not run:** Mac OS 8.0 Restart, 7.5.5, a real control panel setting (Startup Disk, Monitors) across a quit
  and restart of Amitosh, 68020/68060 builds on a guest, real hardware. Item 10 (divide by zero at ROM $31624 on
  FS-UAE) happened twice here with the old CLKNOMEM and not in about 10 starts after; it divides by a value
  that plausibly came from a garbage PRAM read, so it may be the same bug: suspected, not proved.

## Long wait before the Happy Mac (branch `boot-wait`, guest-tested 2026-12-08)

- **Tester log (PiStorm/Emu68, 0.1.19, Quadra 700/900 ROM, two `MSHF:` hardfiles):** ROM start [07:26], the
  System only at [08:18]; the first PROF block has the Mac 93.5 % at rom+1494, which is the 64-byte bucket of
  the ROM's wait for a SCSI startup disk (Start Manager at $1460, called from the boot code at $135C).
- **What the ROM does:** `_InternalWait` GetWaitFlags (XPRAM $01, bit 7 = do not wait); if clear, GetTimeout
  (XPRAM $01 & $1F s, 0 = 20 s), default SCSI ID from low memory $0C2F (XPRAM $03 & 7, or the ID of a default
  startup refnum -33..-40 in XPRAM $7A-$7B), then poll the drive queue every 15 ticks for dQRefNum -33-ID until
  Ticks passes the timeout. Our drives are .Disk/.AppleCD/.Sony, never a SCSI refnum, so it always times out.
- **Why XPRAM did not protect us:** upstream sets $01 = $80 only when the "NuMc" signature is missing. But
  every boot the ROM's XPRAM check at $C60C finds the signature wrong (it is read back correctly, byte by byte,
  through EmulOp CLKNOMEM: not yet understood why the compare fails), clears $20-$FF and $00-$07 and writes its
  defaults (including $78-$7B = drive -1, refnum -33). Then ROM commands `$8438` that CLKNOMEM decodes as
  XPRAM $01 write dozens of changing values. On the Amigo guest $01 held $0E (14 s) when the wait began, so the
  guest waited 14 s on every boot too; the tester's ~31 s fits $01 & $1F = 31. The XPRAM file name was already
  Amitosh's own (`ENV(ARC):Amitosh_XPRAM`, since 30eb4ed); `SheepShaver_NVRAM` is only used by a PPC build.
- **Fix:** `src/basilisk/include/boot_wait.h`. ROM patch: the `bne.s` after GetWaitFlags becomes `bra.s`,
  found by pattern (`307C 0002 A07F 0200 0080 66xx 91C8 A07F`, whole ROM, word aligned), Quadra 700/900 at
  $146E. Fallback for ROMs without that code: XPRAM $01 bit 7 forced at load and on every CLKNOMEM write.
  The Startup Disk panel's $78-$7B is not touched. New log lines `INIT XPRAM startup: ...` (as loaded) and
  `QUIT XPRAM startup: ...` (as the Mac left it): $01, timeout, SCSI IDs, default device, patch offset.
  Host test `tests/bootwait_test.c`.
- **Guest (Amigo 68060, Mac OS 8.0, 060 build), ROM start to System (`fastflush` from RAM):** before 16.1 to
  17.3 s (8 runs, saved XPRAM $01 = $FF, $1F, $1F with $02-03 = $4848; the wait was 14 s of it, Ticks 2 to
  850); after 2.0 s (2 runs with the ROM patch, $01 = $FF and $1F) and 2.0 s with the XPRAM fallback alone
  (patch disabled in a test build). Finder reached and Shut Down worked in every run.
- Special > Restart could not be tested: it ends in Sad Mac 0000000F / 0000000A on Mac OS 8.0 too, with and
  without this change (so item 6 below is not only 8.1).
- **Not run:** real hardware/PiStorm (expected: about 30 s less before the Happy Mac), other ROMs (the pattern
  is only verified on the Quadra 700/900 ROM; IIci/IIfx/LC/Quadra 650 etc. untested), a Mac booting from a real
  SCSI disk through `scsi0..6` (it no longer waits for a slow disk to spin up; the drive scan still runs).
- **Open, found here:** the per-boot XPRAM reset above means Mac PRAM settings (the Startup Disk choice, $20-$FF)
  do not survive a restart of Amitosh. Find why the signature compare at $C618 fails (the `$B22` bit 6 path
  through $A060) and whether `$8438` is a mis-decoded address ($21?) before changing CLKNOMEM.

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

## Built-in NAT: iCab crash took the Amiga down (branch nat-crash, 2026-12-08, host-tested only)

- **Report:** PiStorm CM4/Emu68, A1200, OS 3.2, 0.1.19, `ether nat`, own 8.x image: iCab, google.com ->
  iCab crashed in Mac OS; iCab started again -> whole Amiga dead (blinking power LED). Same steps under
  ShapeShifter's own networking: fine.
- **Not reproduced.** FS-UAE 68040 no MMU, its emulated bsdsocket, 8.1, iCab 2.9.9 68k (3.0.5 is PPC only,
  so 2.9.9 is likely what the tester ran): http google and frogfind load; HTTPS never completes (modern TLS),
  so the large incoming TLS data of the report never flows here. Once (by hand, 0.1.19) iCab gave "error
  type 10" at its relaunch after a Force Quit, Amiga still alive; the step after (Restart) was not seen.
  The Force Quit dialog freezes the Mac under remote input also without NAT, and 0.1.19 without NAT once
  froze the whole emulated Amiga at the first key typed into iCab: neither is a NAT matter. Scripts:
  local, not in the repo.
- **Cause: suspected, not proved.** Code review plus a new host test (`tests/nat_test.cpp`: the real
  ether_nat.cpp on shims, ASan/UBSan) found these, each fixed and each failing its test when reverted:
  1. `ether_wds_to_buffer()` checked the length only before each WDS entry: one long or garbage entry
     (up to 65535 bytes) was copied into a 1516-byte ring slot in Amiga memory (ASan: heap overflow).
     This is the only path found by which a confused Mac stack writes into Amiga memory through NAT.
     Now refused, `ERROR NAT: Mac frame longer than 1514 bytes (WDS ...)`.
  2. The RHA had no room behind the header: a handler reading the 8 bytes Inside Macintosh allows into it
     overwrote the ReadPacket routine (also the SANA-II path). ReadPacket moved to +64.
  3. IP handler attached again without detach (crashed owner): was refused, so the old (maybe freed)
     handler kept being called. Now replaced (`WARNING NAT: protocol 0800 attached again`); attach,
     replace, detach and Mac reset drop the old stack's NAT connections (`NAT: Mac TCP/IP restarted`).
  4. A SYN on the ports of a live connection (restarted stack reusing a port) now replaces it.
  5. A socket number freed and reused within one WaitSelect() round got the old socket's ready bits (new
     connection "connected" too early, then RST). Also a WaitSelect() returning 0 now means nothing ready.
  6. Full table drops the longest-idle connection; worker stack 24 -> 64 KB with a guard
     (`ERROR NAT: worker stack overflow`) and `NAT: worker stack used N of M bytes` at the quit.
  The TCP data path itself held up: 16 connections, 3 to 10 % loss, small/zero windows, byte-exact.
- **Untested:** all of it on real hardware and Roadshow; a real HTTPS download through NAT; the tester's
  exact sequence. Ask the tester for `RAM:Amitosh-Host.log` (ERROR/WARNING NAT lines) with the fixed build.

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
   during the run ends normally, no error before the reset (`os81/q_host.log`, `q01.png`). **Cause found and fixed
   (2026-12-08, `fix-pram-restart`): the Setup Assistant overwrites address 4; see "PRAM and Restart".** On 8.0
   the same two items only froze the Mac (see the 8.0 games image section). `os81/` was a temporary
   working folder and may be gone.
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
- [x] PAL 256-line Workbench with a colour window (RTG): own RTG screen now (0.2.1 item 13).
- [ ] Monitors highlights the remembered size after a restart.

### Mac helper and remote control
- [ ] Hard disk image mount, forced eject, `fBsyErr`, Mount R/W; Agent tab log tail.
- [ ] Dialog items (DITL) and submenus in `UI`; non-US layouts in `TEXT`.
- [ ] Mount view: keyboard navigation, sorting. (Several HFS partitions: fixed for 0.2.1.)
- [ ] CD audio uses AHI unit 0, not the chosen mode. MP3/FLAC tracks play silence (MHI possible, low priority).

### Product
- [ ] Localisation, installer or amipkg package, Aminet.
- [ ] Picasso96 API headers, re-enable PIP.
- [ ] Release check runs nothing (layout and hunk magic only); lhasa cannot unpack our archives (`docs/RELEASE.md`).
- [ ] Review compiler warnings and `-fpermissive` fallout.

## Quality of life

Done in **0.2.1** (see the 0.2.1 section at the top; guest-tested 2026-12-09), and what follows:

- [x] **Drag and drop from Workbench onto the Amitosh window** (AppWindow): files copied into "Dropped" on the
      volume "Amiga", disk images mounted read-only. Window mode only. Guest.
- [x] **Clipboard both ways for text.** Basilisk's `clip_amiga.cpp` did Mac -> Amiga only, unconverted, from the
      emulation task; rewritten. Guest.
- [ ] **Clipboard pictures**: Mac `PICT` <-> Amiga ILBM (FORM ILBM on unit 0). Needs a PICT decoder/encoder for
      at least 8-bit and direct pixmaps; `pict.c` in the core only writes PICTs.
- [ ] Drag and drop the other way (a Mac file onto Workbench) - needs the seamless windows work.
- [ ] Mac alert after a drop ("3 files are in Amiga > Dropped"), if the title bar is not enough: the
      notification record of the drop code can carry a text (`nmStr`).
- [ ] extfs file names: convert Mac Roman <-> ISO-8859-1 (a Mac name with an umlaut is wrong on the Amiga; the
      clipboard tables in `cliptext.h` could be reused).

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
