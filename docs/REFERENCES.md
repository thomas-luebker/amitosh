# References

Written 2026-12-07 from reading sources. Nothing from the third-party trees was
built or run, and no claim here was tested on an Amiga. Line numbers in our tree
are from that day; other work was in progress, so check them.

Marks: **[S]** read in the source. **[N]** only stated in release notes, README or
manual. **[?]** inference, not established.

## Sources

| Source | URL | Version | Licence | Authors | What we may reuse |
|---|---|---|---|---|---|
| Basilisk II | https://github.com/cebix/macemu | commit `0fc600a` (in `src/basilisk/`) | GPL v2 or later | Christian Bauer and contributors | already our base; modified files stay GPL, keep headers |
| ShapeShifter 3.11 | Aminet `misc/emu/ShapeShifter_src.lha` (in `upstream/shapeshifter/`) | 3.11 | ISC, (c) 2001 Christian Bauer | Christian Bauer; `PrepareEmul.asm` also Dirk-Michael Brosig | code may move into our GPL files with the ISC notice |
| ShapeShifter continuation | https://github.com/lainejones/ShapeShifter (not copied into this repo) | 3.26, commit `7b8373d`, 2026-12-02 | ISC (`LICENSE.txt` names only Bauer; README says later changes are Laine Jones's, same licence) | Laine Jones; ExtFS (`MacEmulExtFS.asm`, `src/extfs/`) by Jens Weichert for his 3.12, "with his permission" [N]; commits co-authored by Claude | same as 3.11; credit Laine Jones (and Jens Weichert for ExtFS), copy the ISC text, add a NOTICE.md row. Never move GPL code the other way |

Not covered by that licence: the MacBrowse tools shipped in their archive are a
separate project (https://github.com/lainejones/MacBrowse), not examined.

Paths below starting `ss/` are `src/` of the continuation; `ours/` is
`src/basilisk/`.

## What 3.12-3.26 does that Amitosh lacks or does worse

Items already present in 3.11 are marked "(3.11)".

### Tester problems (A1200 PiStorm: slow; Mac freezes with idle CPU)

**No change found in 3.12-3.26 that explains either.** The scheduler, supervisor
and interrupt code is not touched by the diff against 3.11 [S]. The structural
differences are old ones:

- Cache flushes. ShapeShifter runs in supervisor mode and puts `cpusha bc` in the
  ROM BlockMove and SANE paths (`ss/MacEmulPatches.asm:541-600,657`) (3.11) [S]:
  no trap, no library call. Ours calls exec per BlockMove
  (`ours/AmigaOS/asm_support.asm:155`, `ours/rom_patches.cpp:731`), or traps with
  `fastflush false` (`ours/rom_patches.cpp:1807`); any other `cpusha` traps and
  calls `CacheClearU` (`asm_support.asm:1811`) [S]. What a flush costs on Emu68
  was not measured [?].
- Freeze, two weak candidates [?]: (a) LocalTalk polling a missing SCC (below);
  that would normally keep the CPU busy, so it fits the symptom badly. (b) Their
  README: Mac OS 8.1 with TCP/IP set to load at start-up and no network device
  stalled in the Finder [N]. Ask the tester to try "Load only when needed".

### A. For the supervisor-mode work (port 4)

1. **Put ExecBase back at address 4** (3.20 beta 6). `SECURE` on, `FIX4` before
   every autovector interrupt and Line-A: `ss/MacEmul.asm:21,28,2543,2600` [S].
   Cause per their source comment: Mac OS 7.6 AppleShare `.AFPTranslator` writes
   through a null pointer and clears the low word of ExecBase; the Amiga halts
   [N]. **We are exposed today, in user mode too**: no restore anywhere, only a
   trace-build check (`ours/AmigaOS/main_amiga.cpp`, "AbsExecBase changed") [S].
   Needs autovector wrappers (VBR is already moved).
2. **68060 Process Manager** (3.20). Every `scod` resource is now pattern-patched,
   because 8.1 runs a second one (-16465/-16466):
   `ss/MacEmulPatches.asm:1963-1970,2170` [S]; Thread Manager FPU frames
   `:2280` (3.11). We have no `scod`, `gpch 669` or `lpch 63` FPU patch in
   `ours/rsrc_patches.cpp` [S]. Our user-mode `fsave` is faked
   (`asm_support.asm:1315`); in supervisor mode it runs for real, so these are
   required on a 68060 with FPU. Their patch also hooks "forced quit".
3. **Cache instructions run natively** in supervisor mode: replace our
   `EMUL_OP_BLOCK_MOVE` / exec calls with `cpusha bc` on 040/060 as above, and
   measure on Emu68 before and after.
4. **Only restore vectors you still own.** They record the table after patching
   and restore only changed entries (`ss/MacEmul.asm`, `NewVBRTable`, exit code
   near `:1833`) [S].
5. **Fault ring.** CPU faults (vectors 2-15 without Line-A) are logged into 32
   entries of 48 bytes, with PC, SR, SSP, registers, Ticks and task
   (`ss/MacEmul.asm`, before `ExcNoLog` at `:2586`) [S]. Cheap diagnostic for a
   mode where a crash is less contained.
6. **Blocking from a Mac driver call.** Depth switching hands the screen reopen to
   the refresh task and the Mac `Wait`s with SR `$2000`, `CrsrBusy` set
   (`ss/MacEmulVideo.asm:366`, `DoSwitch :1366`) [S]. Useful for our unexplained
   own-screen switch hang [?].
7. Task name and priority are restored on exit [S]. The new bus error handler
   (`ss/MacEmul.asm:2508`) and 030 MMU refresh need an MMU: not for us.

### B. Cheap, high value

| # | Item | Theirs | Ours |
|---|---|---|---|
| 1 | **SANA-II packets 4 bytes short**: SANA-II data has no CRC, subtract 14 not 18 | `ss/MacEmulNet.asm:1060` [S] | `ours/AmigaOS/ether_amiga.cpp:728` still `- 18` [S]. Same bug; test SANA-II after the change |
| 2 | **Double DisposeHandle** can free a master pointer block: patch `_DisposeHandle` (`$A023`), return `memWZErr` for a non-relocatable block, 32-bit mode only | `ss/MacEmulPatches.asm:847,1692` [S] | none [S] |
| 3 | **8.1 Setup Assistant / LocalTalk freeze**: SCC reads get their own area that always reads `$54`, writes go elsewhere | `ss/MacEmulPatches.asm:293`, `ss/MacEmul.asm:3614` [S]; the freeze itself [N] | all hardware bases point at one uncleared scratch block (`ours/rom_patches.cpp:1346`, `main_amiga.cpp:585`) [S]. We do disable `ltlk 0` (`rsrc_patches.cpp:346`); whether 8.1 still reaches the SCC is not known [?] |
| 4 | **MacsBug "unimplemented trap" at boot**, depending on where the ROM lands: bit 3 of byte `$41` | `FixVector16`, `ss/MacEmulPatches.asm:952` [S] | none [S] |
| 5 | **Slow image seek warning**: time one read at 8 MB; FFS on large images makes the Mac start look hung. Worth asking the PiStorm tester which file system holds his image | `ss/MacEmulCheck.asm:40,278` [S] | none in `src/amiga/gui/precheck.c` [S] |
| 6 | Right button as double-click or as Control (contextual menus); Ctrl+LShift+LAlt+Del sends the Mac Power key | `ss/MacEmul.asm` `RMBNext`, key handler [S] | right button is a second ADB button only (`ours/AmigaOS/video_amiga.cpp:1179`) [S] |

### C. Video

- Changed-area detection: 3.11 already has a no-MMU compare buffer
  (`ss/MacEmulVideo.asm:3789`) and MMU modified bits on 040/060; 3.23 adds the
  68030 MMU (`ss/MacEmulMMU30.asm:73`) [S]. Ours probes every fourth row of a
  16-row band (`video_amiga.cpp:1911`) [S]. MMU methods are excluded by our rule
  as a requirement. 68030 boot-time gains are [N].
- Depth switching with a fixed Mac buffer at the largest depth, one slot mode per
  depth, LoadRGB32 table re-terminated after a switch
  (`ss/MacEmulVideo.asm:401,1170`) [S]. We have switching in windows; own screen
  is unstable.
- PrismRTG: the screen bitmap is held with `LockBitMap` (`:4707`) [S]. 16-bit
  RGB565 converters (`:4035`) [S]. Colour Workbench window (3.22, `:2157`) [S].
  We have equivalents for these three.
- 8-bit AGA screens: check the bitmap is really interleaved and take its row
  length (800 wide has 832-pixel rows) (`:1571`) [S].

### D. Disks and other features users would notice

| Feature | Theirs | Ours |
|---|---|---|
| Format an empty disk or drive range as HFS, with checks against Amiga RDB partitions | `ss/MacEmulHFS.asm:816,887`, `ss/MacEmulADD.asm:1856` [S] | none: the Mac initialises |
| Device disks beyond 4 GB, wide positioning | `ss/MacEmulADD.asm:935,1818,1856` [S] | present (compiled, never run) |
| File disks reopened after Mac Restart | `ss/MacEmulAFD.asm:770` [S] | their own regression; not checked with run-time mounts here |
| Live Amiga drawer (ExtFS) | `ss/extfs/` [S]; "written anew", concept from Basilisk II | we have Basilisk II ExtFS |
| Synced drawer (copy in and out through MacBrowse) | `ss/MacEmulShare.asm` | not needed with ExtFS |
| PRAM saved while running | `ss/MacEmulPRam.asm:37` [S] | have (XPRAM watchdog) |
| `mfm.device` close bug on floppy drives | `ss/MacEmulADD.asm:2026` [S] | not checked |
| Magneto-optical (SCSI type 7) as hard disk | [N] | not checked |
| Installer, first-start setup, 14 catalogs, German manual | [S] files present | assistant yes; no localisation, no installer |
| Tested hardware: A1200/030, A4000/060, A2000/030, 4 h session | [N] | we have one guest and tester reports |

Already ours or not applicable: DiskCopy 4.2 and cue/bin images, named
configurations, pre-start checks, Time Manager record pool, gamma and
GetEntries fixes (Basilisk II has its own code).

## ReserveLow: replacing PrepareEmul

Decision (user, 2026-12-07): Amitosh replaces the old PrepareEmul the way the
continuation does. **Read "Main risk" first.**

File: `ss/ReserveLow.asm` (548 lines, version 1.1, 11.11.2026), first published
with 3.20 beta 1. It has no copyright line of its own; it is under the
repository's ISC `LICENSE.txt` and, per their README, is Laine Jones's work
(commit co-authored by Claude). If we take it, add a header naming Laine Jones,
the repository and commit, and the ISC text, plus a NOTICE.md row. All below is
[S] unless marked.

### How it works

1. `Start` (`:69`): needs dos.library 36. Arguments `CHECK`, `QUIET`.
2. Chip memory header already at `$2000` or higher: done, return 0.
3. `CHECK`: return 5 if not reserved, change nothing (`:108`).
4. Its code is already in `CoolCapture` (mark `RLOW`) but memory is not reserved:
   report and return 5, **no second reboot**, so no loop (`:116`).
5. Left mouse button or Caps Lock: do nothing (`:136`).
6. `ExecBase - LIB_NEGSIZE` below `$4020`: refuse, change nothing (`:150`).
7. `Install` (`:162`): copy a position-independent block to the top of Chip
   (`MEMF_REVERSE|MEMF_CHIP`), hook `CoolCapture` keeping the old vector, redo the
   ExecBase checksum, `CacheClearU`, `Delay(75)`, `ColdReboot` (`:194-205`).
8. At every reset exec calls `CoolEntry` (`:300`), after expansion.library and
   before other modules: call the old vector, `AllocAbs` the block, honour the
   mouse button, require 64 KB free above `$4020` (`:354`), cut the free list
   below `$4020`, move the chip MemHeader to `$4000` with `mh_Lower = $1000`
   (`:397`).
9. `MoveExpansion` (`:424`): ConfigDevs below `$4020` are copied (in Chip, a
   TF4060 firmware needs a low address [N]) and relinked; ExpansionBase is
   copied, its self-pointers and lists fixed. This uses the private board list
   offset `$3c`.

No ROM scan, no re-entry of the ROM reset code, no KickTag or resident module.
One reboot after power-on; the hook survives warm resets until power-off, or
until something overwrites `CoolCapture` or ExecBase is rebuilt (then it installs
and reboots again).

### Supported systems and limits

- Kickstart: no ROM version dependence; tested by them on 3.1 and 3.2.3 [N].
- CPU: plain 68000 code, no CPU test, no `movec`. **It does not move the VBR**;
  the emulator must (we do: `_MoveVBR`, `asm_support.asm:566`, called at
  `main_amiga.cpp:668`).
- MMU: not used. `mh_Lower = $1000` is for the 68040.library. Enforcer-type and
  mmu.library setups are not addressed in the file [?].
- Started from `S:Startup-Sequence`, first line, `C:ReserveLow QUIET`, or once by
  hand. Their installer asks first, defaults to **No**, and keeps a backup of the
  Startup-Sequence [N/S: `dist-src/Install_ShapeShifter`].
- Escape: hold the left mouse button at start or reset.
- **No Workbench startup handling**: started from an icon it would repeat our
  Guru 87000004. It needs our `prep_start.asm`.
- **No disk flush or validation check** before the reboot.
- Allocations made before `CoolCapture` that lie low are not moved; only the free
  list and the expansion data are handled.
- It does not look at where the supervisor stack is [?: check it ourselves].
- Their testing is on few machines; they call it new [N].

### Main risk

**ReserveLow cannot work where ExecBase is in Chip memory**, which per its header
and manual is the case when the only fast memory comes from expansion
(autoconfig) boards. PrepareEmul handles that by moving ExecBase. Whether the
A1200 PiStorm/Emu68 and MiSTer put ExecBase in Chip is **not known**; if their
fast RAM is autoconfigured, a plain replacement would take away a machine that
booted Mac OS 8.1 with 0.1.13. Before removing PrepareEmul, read the long at
address 4 on the tester's PiStorm, on MiSTer and on the fleet (below `$4020`
means ReserveLow refuses), and ask the tester which tool reserved his memory.

Related: their manual says plain PrepareEmul restarts but reserves nothing on an
A1200 with a 68030 card under 3.2.3, and `PrepareEmul A1200` works there [N]. Our
icon cannot pass `A1200` (no arguments from Workbench, `PrepareEmul.asm`,
`NoArgs`).

### Differences from our PrepareEmul

| | `src/amiga/PrepareEmul.asm` + `prep_start.asm` | ReserveLow |
|---|---|---|
| Reserved up to | `$2000` | `$4000` |
| Reset hook | KickTag; `A1200` mode uses Cold/CoolCapture | CoolCapture |
| ROM | scans `$F80000` for instruction patterns and re-runs reset code (the scan has no end test) | none |
| ExecBase in Chip | moves it | refuses |
| VBR | moves it | leaves it |
| Before reboot | shutdown.library, or validation check, flush and inhibit volumes | 1.5 s delay |
| Escape | Caps Lock (`FORCE` overrides) | left mouse button or Caps Lock |
| Status | none | `CHECK`, return code 5 when not reserved |
| Workbench | handled, asks before restarting | not handled |
| CPU / OS floor | 68020, exec 37 | 68000, dos 36 |

### Adoption plan

Done in source 2026-12-07 (steps 1-9; ExecBase not yet measured on real
machines, and step 10, the tests, is open). PrepareEmul is linked into "Prepare
Amitosh" as the fallback. Also done in source from table B: items 1-5. None of it
has run on an Amiga yet.

1. Measure ExecBase as above; log it and `SysStkLower` in Amitosh's start log.
2. Add `src/amiga/ReserveLow.asm` with the header described above.
3. Adapt: entry becomes `_main`, linked after `prep_start.asm`; skip `ReadArgs`
   when `_wbstart` is set; Amitosh texts; keep the "Restart now / Cancel"
   requester; make the closing console text depend on the return code (today
   `s_done` would claim success after a refusal).
4. Carry over PrepareEmul's validation check, flush and inhibit before
   `ColdReboot`. Do not move the VBR here.
5. Keep PrepareEmul in the package as the fallback for "ExecBase is low" until
   every first-class target has been shown to work with ReserveLow. This goes
   further than the continuation, which drops it and points to the 3.11 archive.
6. Start-up check (`main_amiga.cpp`, "chip memory" header `< 0x2000`; and
   `low_memory_ready()` in `gui/settings.c:393`): the header test stays valid with
   `$4000`. Add: ExecBase minus its jump table, the supervisor stack and
   ExpansionBase must all be at `$2000` or higher. Keep
   `unlink_low_chip_chunks()` (`mh_Lower` is still `$1000`). Fix the trace build's
   hard-coded header address `0x2000` (`main_amiga.cpp:1278`).
7. Build: `Makefile` rule for `$(BUILD)/PrepareEmul` (around line 50);
   `scripts/package.sh:97`. Keep the icon name "Prepare Amitosh"
   (`icon/prepare.info`).
8. Startup: document `C:ReserveLow QUIET` as the first line, with the mouse button
   escape. The assistant does not edit the Startup-Sequence today; if it ever
   does, ask, default No, keep a backup.
9. Texts: `user_strings_amiga.cpp` (`STR_NO_PREPARE_EMUL_ERR`), `gui/precheck.c`,
   `gui/assistant.c`, `gui/gui_mui.c`, `launcher/launcher.c`, `README.md`,
   `dist-src/README.txt` and `TESTGUIDE.txt` (all say 8 KB), `NOTICE.md`.
10. Test per `docs/TESTING.md`, from the icon and from the Startup-Sequence: cold
    start, warm reset, mouse button, `CHECK`, a second run, a machine where it
    must refuse; Kickstart 3.1 and 3.2; 040 with 68040.library; 060; PiStorm.

## Prior art noted 2026-12-08 (not ported)

- Seamless windows: kanjitalk755/macemu, branch `zydeco_rootless`, `BasiliskII/src/SDL/video_rootless.cpp`
  (2019, Jesus A. Alvarez; no licence header, presumably GPL like the project). Reads window regions, menu bar,
  menus and cursor from the Process and Layer Managers and draws one transparent overlay. Uses undocumented
  offsets; the supported Mac OS versions are not stated.
- lainejones/Execintosh (GPL-3.0: ideas only). Idea: skip the full redraw when the palette has not changed
  (`set_palette` in `video_amiga.cpp`). Not done.
