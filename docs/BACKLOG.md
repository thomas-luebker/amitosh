# Backlog

State 2026-12-16: 0.2.4 (QuickDraw acceleration, window refresh budget, instruction cache fix for the 8.1 Finder
bomb, sound on 8.1, Paula quit fix, faster start) is packaged from branch `release-0.2.4`; the sections "0.2.4"
below hold what ran on the A4000 and the A1200. `flushlines` and `directtraps` (written late on 2026-12-15, no
result recorded) ship **off**; measure them before they default on. 0.2.3 and 0.2.2 were tester previews, 0.2.1
the last public one before this.
History is in `git log`, the test tables in `docs/TEST-RESULTS-*.md`,
older long-form notes in earlier versions of this file.

Order of targets: **high-end Amigas first** (68060, PiStorm and Vampire with RTG). 68030 and lower later.

Words used here:

- **guest**: run on the Amigo emulated Amiga (68060, OS 3.2.3). Says nothing about Emu68 or real caches.
- **real hardware**: a tester's report, or since 2026-12-13 our own A4000 (TF4060, ZZ9000) and A1200 (TF1260).
- **untested**: builds and host tests (`make test`) at most.

## 0.2.4 package test on the A4000 (2026-12-16)

`dist/Amitosh-0.2.4.lha` as built by `scripts/package.sh 0.2.4` (`make test` passes, archive verified), unpacked
with LhA on the A4000 (35 files, all OK) into a fresh drawer; `Version` says 0.2.4 for the launcher and the 060
build. `flushlines` and `directtraps` at their new default (off); the log says "ranges up to 0 bytes line by line".

| Step | Result |
|---|---|
| Start from Workbench (`WBRun` on the launcher icon), prefs with `nogui false` | MUI settings window opens with the saved ROM, 32 MB, window 800x600, 256 colours, "Ready to start" |
| "Start Mac", Mac OS 7.5.5, 800x600x8 window | Finder 10.5 s after the ROM start, 60 ticks/s, error 0; shutter sound through AHI (AmiGUS): 17 blocks, loudest 32382; Special > Shut Down, `QUIT done` |
| Mac OS 8.1, 800x600x8 window, started from Workbench with `nogui true` | Finder at 30.2 s, settled at 43.6 s, 54 ticks/s, error 0, shutter sound 17 blocks, Shut Down, `QUIT done` |
| Mac OS 8.1, own 800x600x8 screen (ZZ9000 `50051000`) | Finder at 26.7 s, settled at 37.0 s, 59 ticks/s, error 0, fills on the card, shutter sound, Shut Down, `QUIT done` |

One run each. Not run for 0.2.4: the A1200 (switched off), the 040 and 020 builds, any emulator release matrix, the
GadTools window, the First Boot Assistant, `ether nat`, clipboard and drag and drop (last run with 0.2.3 there).

## 0.2.4: merged branch `release-0.2.4` and its A4000 numbers (2026-12-15)

`release-0.2.4` = `audio-024` (which holds perf-024, qdaccel-024, win-024) + `boot-024` + `fix-small-024`.
Conflicts only in the Makefile test list and this file. `make test` passes, 68020/68040/68060 build. Local.

A4000 (TF4060 68060 at 50 MHz, ZZ9000), Mac OS 7.5.5, own 800x600 8-bit screen, 060 build, Amitosh Control
benchmark (median of 2 runs after a discarded one; three such sets agreed within 0.5 %):

| test (ops/s) | 0.2.3 | 0.2.4, qdaccel off | 0.2.4, qdaccel on | ShapeShifter 3.11 |
|---|---|---|---|---|
| rect 200x200 | 168 | 163 | 2133 (13x) | 2350-4584 |
| scroll 400x300 | 28 | 27 | 536 (20x) | 448-871 |
| copybits off-screen -> screen | - | 12446 | 12463 | - |
| text | - | 1320 | 1332 | - |

CPU phases are the same either way (alu 2.69 M/s, fpu 0.95 M/s, memcpy 18.1, memset 32.7, read 36.3 MB/s).
Card calls during the runs: 119,573 fills and 38,209 copies, 252 us on average, 13 handed back for the pattern.
So fills and scrolls are now inside ShapeShifter's range, at its lower end. Not accelerated and with no
ShapeShifter number to compare: copybits and text.

Boot of 7.5.5 there: main to ROM start 1.2 s (boot-024's host start-up work, first hardware number), ROM start
to Finder 8.8 s, idle at 10.8 s; 58-59 Mac ticks/s when idle. 121,402 privileged traps to the Finder (11,178/s).

Open for performance: `diskcache` on hardware (off by default), the merged trap for the interrupt-mask
triples, 15/16/32-bit own screens and the window modes with this build, Mac OS 8.1, the 040 build on PiStorm.

## 0.2.4 against ShapeShifter 3.11 on the A4000 (2026-12-15)

A4000 (68060 at 50 MHz, ZZ9000), both on the same `os755.img`, the same Quadra ROM, 32 MB, own 800x600 8-bit
screen (mode 50051000), sound off, the same Amitosh Control binary. Amitosh: `release-0.2.4` (4cecdd4 plus the
uncommitted whole-frame boot refresh, which does not touch own screens), timed by the host's microsecond clock.
ShapeShifter: timed by TickCount, which matched the wall clock (212 s against 214 s for the suite). Median of runs
2 and 3 of one launch each.

| test | Amitosh | ShapeShifter | Amitosh / ShapeShifter |
|---|---|---|---|
| alu (M iter/s) | 2.75 | 2.83 | 97 % |
| fpu (M iter/s) | 0.97 | 0.98 | 98 % |
| memcpy / memset / read (MB/s) | 18.4 / 33.4 / 37.4 | 19.0 / 34.2 / 38.2 | 97 to 98 % |
| rect, 200x200 (ops/s) | 2187 | 4180 | **52 %** |
| scroll, 400x300 (ops/s) | 547 | 825 | **66 %** |
| copybits (ops/s) | 12806 | 13958 | 92 % |
| text (ops/s) | 1352 | 1480 | 91 % |
| fwrite / fread (MB/s) | 2.2 / 2.1 | 2.2 / 2.2 | about the same |
| boot: launch until the Finder has drawn its open window (s, 3 boots) | 14.8 / 14.9 / 15.1 | 11.0 / 11.2 / 10.9 | **135 % of the time** |

- Against 2026-12-14 (0.2.3: rect 4 to 7 %, scroll 3 to 6 %): fills and scrolls are now at half to two thirds.
  ShapeShifter's 4180 / 825 are the upper end of the range seen then (2350 to 4584, 448 to 871).
- **Boot is the largest gap: 3.9 s.** Amitosh's own log for the same boots: ROM start 1.1 s after launch, the
  Finder starts 9.0 s after that, then 4.8 s until its window is drawn. Not yet split against ShapeShifter.
- **Open, found here: the Mac's tick clock runs slow under Amitosh.** The same suite timed by TickCount instead of
  the host clock gives alu 2.86 M (4 % too high) and fwrite 3.7 MB/s (70 % too high): ticks are lost, most of all
  during disk transfers. Anything on the Mac that measures time by ticks is wrong by that much.
- Boot timing method: `region_hash` of an 80x14 area (the open window's title) every 0.4 s from the launch, time of
  the last change. A larger area polled as fast as possible slowed both boots to 21 to 26 s; do not do that.
- How it was driven (scripts are scratch, the steps are here): ShapeShifter from `Porgrams:ShapeShifter/755` as
  `ShapeShifter PREFSFILE=RAM:SSduel.prefs QUICKSTART`, the prefs a patched copy of the user's (MouseDirect off,
  VideoMode 3, mode id / 800 / 600 / 32 MB at offset 12, file disks at 28 and 108, BootFrom 1, AppleCD and AudioOn
  0, no network driver; layout: `EmulPrefs` in `MacEmul.asm`). The benchmark from `Data:Amitosh-Images/Bench.hfv`
  (4 MB HFS made with hfsutils, Amitosh Control inside, its window left open): type `am`, right Amiga + O, `b`,
  `r`; results are read out of the image file (`BENCH run=1` ... `BENCH done`). Shut Down by injected mouse: home,
  77 steps of 5 right (3 px each on the Mac), button down, 44 steps of 5 down, release. The user's prefs were not
  touched, the PRAM file was put back.

## 0.2.4: where a boot's time goes on the A4000 (branch `release-0.2.4`, 2026-12-15)

A4000 (68060 at 50 MHz, ZZ9000, IDE), own 800x600 8-bit screen, 060 build. Boot times are now exact to 17 ms on
own screens too (the presenter ticks at 60 Hz until the Mac has settled; before, it ticked once a second there
and every time was a whole second).

| | 7.5.5 | 8.1 |
|---|---|---|
| ROM start to the Finder | 8.5 s | 25.3 s |
| to "settled" (the Mac idles) | 13.6 s | 34.5 s |
| of that in disk reads | 4.2 s | 7.9 s |
| privileged traps | 141,000 | 733,000 |

Findings, each measured:

- **Disk reads are at the drive's speed.** A native test program reads the same image file at 0.47 ms per
  512-byte `Read()` and 2.3 to 2.4 MB/s for large ones; buffer alignment makes no difference, Chip RAM costs
  30 %. A 7.5.5 boot makes 2471 reads of 3.8 MB: 2061 of them of 512 bytes (0.94 ms median inside Amitosh), 677
  repeats of an earlier read.
- **Disk cache (`diskcache`): 16 KB chunks were a loss, 2 KB chunks are a small gain.** With 16 KB chunks it
  fetched 8.5 MB instead of 3.8 and the boot took 1.0 s longer. Replaying the recorded trace against chunk sizes
  put the optimum at 1 to 2 KB. Now 2 KB chunks, 4-way sets (the search no longer walks every slot):
  7.5.5 with `diskcache 1024` reaches the Finder as fast (8.50 against 8.54 to 8.60 s) and settles 0.5 s
  sooner (13.06/13.08 against 13.56/13.60 s, 2 runs each). 8.1: no difference (25.36/34.54 against
  25.26/34.46 s). Stays **off** by default: one machine, and it sits in the path of every write.
- **Privileged traps cost little.** New pref `privinline` (off): the Mac's "save SR, mask interrupts"
  (`move sr,-(sp)` + `ori #$0700,sr`, six bytes) becomes a `jsr` to a native routine, in the ROM (73 places) and
  in resources as they load (94 places in 20 resources on 7.5.5). 7.5.5: 141,214 traps become 81,960, the boot
  is not faster (8.64/8.92 s with, 8.52/8.52 s without), the benchmark is the same within 1 %. So a trap costs
  well under 2 us here, not the 8 us assumed before. On 8.1 it removes only 28,000 of 733,000: the hot places
  there (ram 138036, 62,939 passes of six traps each, `move sr,d1` + `ori`) are in code that does not pass
  CheckLoad. Not worth more work on a 68060; untested where a trap may cost more (Emu68).
- **8.1 is CPU-bound**: of 34.5 s to settled, 7.9 s are disk, 1.6 s idle, 0.6 s interrupts; the rest is Mac
  code running. No cheap win found.
- In a window, during the boot, the presenter task ("Basilisk II IDCMP Handler") takes 19 to 28 % of the CPU
  and `scsi.device` 8 to 15 % (profiler, 7.5.5). The window boot is 3 s slower than the own-screen boot
  (11.8 against 8.5 s to the Finder with the profiler on). **Fixed:** new pref `refreshboot` (default 10): the
  presenter's share of the CPU while the picture changes is 10 % instead of 50 % (`refreshbusy`) until the Mac
  idles for the first time. 7.5.5 in an 800x600 window, to the Finder / settled, two runs each:
  10.80/16.74 and 10.80/16.80 s at 50 %, 10.04/15.36 and 10.20/15.80 s at 10 %, 9.56/14.88 s at 4 % (one run).
  Not looked at: how the boot screen updates at 10 % (bands QuickDraw drew into are still first in line).
- **8.1 Special > Restart works** with this build (once: Finder, Restart, back in the Finder with the shared
  volume mounted again, error 0). Was item 6 (Sad Mac 0F/0A); probably the instruction cache fix.

## 0.2.4: QuickDraw acceleration (branch `qdaccel-024`, from `perf-024`, FS-UAE 68040 uaegfx, 2026-12-13)

Why: A4000 own 800x600x8, Amitosh vs ShapeShifter 3.11: rect 168 vs 2350-4584 ops/s, scroll 28 vs 448-871.
ShapeShifter patches the BitBlt vector ($1A00) and gives solid fills and screen-to-screen copies to the card
(technique credited in NOTICE.md; ISC). Done the same way, no code copied:

- `qdaccel_amiga.cpp` + `qdaccel.h` (pure logic, `tests/qdaccel_test.c`), EmulOp $713B, asm filter in
  `asm_support.asm` (`_QDBltDirect`, `_QDBltDirty`). Installed at the first accRun of the disk drivers, like
  ShapeShifter's PatchAfterFinder. Color QuickDraw calls BitBlt only with a rectangular clip, so region clips never
  reach us.
- Own screen, direct (driver_screen_cgfx, 8 bit; 15/32 bit when the card has the Mac's format): srcCopy fills
  (patCopy, solid pattern of `8*depth` bytes) -> RectFill / FillPixelArray; patXor black -> COMPLEMENT /
  InvertPixelArray; srcCopy screen-to-screen with fg black / bk white (CGrafPort pixel values or GrafPort
  colour constants 33/30) -> BltBitMap (blitter handles overlap). WaitBlit + Lock/UnLockBitMap before returning.
  Everything else (other modes, patterns, colours, outside the screen, small) goes to the old BitBlt; the size check
  is in asm so small calls cost no EmulOp.
- Buffered (window/presenter): no card call; the filter marks the 16-line bands touched and the presenter takes them
  as `ps_hint` (due now), so it does not wait for its band compare.
- Prefs `qdaccel` (default on), `qdaccelmin` (bytes, 256), `qdaccellog` (log N BitBlt calls). INIT line says on/off
  and the old vector; `PROF qdaccel` every 10 s: card ops per kind, kpix, us avg/max, fallbacks per reason.
- `tools/macagent/control.s`: copybits destination now inside the window (256x128 at local y 150) -> rebuild Bench.
  The scroll rect (40,20)-(340,420) still runs past the 400-high window; left so the A4000 numbers stay comparable.

FS-UAE 68040, uaegfx 800x600x8 own screen, 7.5.5, Amitosh Control benchmark, 3 runs each (ops/s):

| test | qdaccel off | qdaccel on |
|---|---|---|
| rect 200x200 | 4040 (162 Mpix/s) | 10200 (408 Mpix/s), 2.5x |
| scroll 400x300 | 2400 | 5400, 2.2x |
| copybits off-screen -> screen | ~205k | ~205k (unchanged, not accelerated) |
| text | ~16k | ~16k |

FS-UAE's VRAM is as fast as Fast RAM, so this understates the A4000 gain (ZZ9000: CPU writes 9 MB/s).

Correctness: Finder scenario (select, scroll arrows, window drag, View menu, list scroll, open a window on top,
bring a covered window forward, drag it) with qdaccel on vs off: all 8 screenshots pixel-identical apart from
the clock. Bug found and fixed on the way: the port read took CurrentA5 as thePort (one indirection short).

Found: the Finder's own drags/scrolls go through region clips and are not accelerated (same as ShapeShifter);
inverts are rare in 7.5 (menus/icons draw, not invert): 0 in the scenario. Most calls handed back: srcOr icons,
notPatXor drag outlines, small fills.

Open, needs the A4000 (asked):
- 8-bit own screen rect/scroll vs 168/28 and SS 2350-4584 / 448-871; pointer position effect (cursor shielding is
  QuickDraw's own, before BitBlt; the hook adds none).
- 15-bit own screen on the ZZ9000 ("direct 1", rect 94.5 / scroll 14.7 now): the hook does fills/copies there too.
  If it is still behind the buffered 16-bit window (rect 234), make byte-swapped direct modes default to buffered.
- 32 bit direct, OS 8.1, 68060/PiStorm builds: untested.

## 0.2.4: boot time (branch `boot-024`, FS-UAE 68040 throttled, 2026-12-14)

Why 7.5.5 boots 34-43 % slower than ShapeShifter on the A4000. Measured on the
FS-UAE 68040 guest (`uae_cpu_throttle = -800`), 32 MB, Mac OS 7.5.5, with the
new `BOOT` log lines (step times from main(), "settled" = SynchIdleTime called
steadily for 2 s). Not yet run on the A4000.

- **Host start-up, main() to the ROM start: 2.2-3.4 s -> 1.1-1.3 s (done).**
  Mac RAM with MEMF_CLEAR took 0.74-0.84 s (now 0.02 s, only ROM + calibration
  area cleared, as ShapeShifter does); find_rom_data/find_rsrc_data memcmp at
  every offset made PatchROM 1.3 s (now ~1.0 s; still the largest step).
- **Disk: 2381 reads per boot, 1978 of 512 bytes, ~1.85 ms each on the guest
  (3.5 ms on the A4000), 20-25 % of the boot.** Pref `diskcache` (KB, 16 KB
  chunks, write-through, off by default): 2263 Mac reads -> 539 file reads;
  DISK_PRIME time 4.6 s -> 2.5 s with the profiler; settled 8.38 -> ~7.8 s
  without. Needs an A4000/PiStorm run before it can default on.
- **Window presenter: 16-bit window settles at 12-14 s against 8.4 s on an
  8-bit own screen**; refreshbusy 0 triples the boot (40.7 s). The duel config
  (own screen) does not pay this.
- Not causes: extfs (13.9 vs 13.3 s), sound, idle sleep (off is slower: 19.2 s).
- Privileged traps: ~132k per boot (~10k/s), all move-sr/ori-#$700 interrupt
  masks (ROM queue code $9930-$9952, Memory Manager). 4-5 % of samples. A
  merged trap for the save/mask/restore triples is the remaining lever.
- Remaining: PatchROM ~1 s (bisect with the BootStep marks), the presenter in a
  window, priv traps, diskcache on hardware.

## 0.2.4: presenter CPU (branch `perf-024`, 2026-12-14)

Found on the A4000 (TF4060 68060 at 50 MHz CopyBack, OS 3.2.3, ZZ9000, 7.5.5 in an 800x600x16 Workbench window):
the presenter compared the whole frame with its copy at every tick, 1.9 MB at 33.6 MB/s = 58 ms per frame. It used
61% of the CPU and the Mac (priority -1) got 30 of its 60 ticks/s. `tools/membench` on the A4000: TF4060 local
Fast read 39, write 36, compare 33.6 MB/s; ZZ9000 Zorro III RAM read 6.3/write 3.7; VRAM read 6.1/write 8.9;
Chip read 4.2. The frame buffer, its copy and Mac RAM were already in local Fast RAM, so Zorro III was not the
cause. The compare itself was simply too much work for 60 Hz.

Done (no MMU needed): `present_sched.h` (host test `present_sched_test`) chooses which 16-row bands to compare.
A band that changed is compared again at the next tick. A band that didn't is compared after a gap that doubles
up to 250 ms. A CPU budget (`refreshidle` 4%, `refreshbusy` 50% after input or while the picture moves;
`refreshbusy 0` = the old full compare) limits the work. A mouse button press or release compares the whole
frame, starting nearest the click. A key does the same at most every 0.4 s. The area around the Mac's mouse is
compared at every tick. After 1 s of quiet the tick rate halves, and Amiga input wakes it. The frame buffer and
its copy prefer local Fast RAM ($01000000-$0FFFFFFF) and their placement is logged. New log lines: `PROF presenter`
and `HEARTBEAT refresh`. The `HEARTBEAT refresh` line counts bands looked at, how late changes were found, and
the time from a click to the first change.

| Guest / mode | Before (0.2.3) | After |
|---|---|---|
| A4000, window 800x600x16, idle | presenter 61%, Mac 30 ticks/s, exec idle ~28%, Finder 30-40 s | presenter ~6-8%, Mac 56.6 ticks/s, exec idle 77%, Finder 20 s |
| A4000, same, menus/window opens/drags via remote input | - | presenter ~18% (busy budget), Mac 54 ticks/s; click to first change avg 4 ms, max 33 ms (24 clicks) |
| A4000, own screen 800x600x32 (merged SA_Depth 24 fix), idle | 20 ticks/s, 7 fps | Mac 59 ticks/s, presenter 7.7%, Finder 12 s; clicks answered in 0-66 ms (one at 231 ms) |
| A4000, all modes after the merge of `hw-a4000-023`, idle (Finder time / Mac ticks/s) | window 16: 30-40 s / 30 | window 8: 12.9 s / 55; own 8: 8.7 s / 60; window 16: 12.6 s / 54 (with Paula 12.4-13.0 s / 55); own 16 RGB565PC: 12.4 s / 60; own 15 (Mac format, direct): 12.5 s / 60; own 32: 12.7 s / 56-59 |
| FS-UAE 68040 throttled to A4000 speed (`uae_cpu_throttle -800`), window 800x600x16 | presenter 66%, Mac 26.5 ticks/s | presenter ~10% (4% compare), Mac 51.7 ticks/s |
| FS-UAE 68040 full speed, same | presenter 19%, exec idle 75% | presenter 3.8%, exec idle 91% |

Correctness: the Mac frame (Remote SHOT) and the Amiga window/screen (grab) were identical, pixel for pixel. This
held on the A4000 for the window at 16 bits (idle and after a window drag) and for the 32-bit own screen. On
FS-UAE it held at 8, 16 and 32 bits and with scale2x. It held through idle, opening a disk window, a held menu,
window drags, scroll arrows and the scroll box, typing in SimpleText, and the full-screen hotkey there and back.
Every run ended with QUIT done.

Open, needs real hardware:

- pointer and redraw feel by hand on the A4000 window (the numbers above come from remote input)
- PiStorm, Vampire, 020/030
- directvideo and 1-bit window on hardware
- 2/4-bit modes (only via the Monitors control panel)

Risks:

- With no input, a change in a quiet area (a clock, a progress bar) is seen up to ~1.5 s late on the A4000:
  the idle budget covers about 1 band in 20 per tick. The changed band is then hot and updated at every tick.
- If local Fast RAM is full, the frame buffer falls back to Zorro RAM; this is only logged.
- directvideo stays off by default. membench shows ZZ9000 VRAM writes over Zorro III at 8.9 MB/s, so making it
  the default needs a measurement first.

A4000 note: with Paula sound on, a second Mac Shut Down in one Amiga session reset the A4000 at `QUIT step:
AudioExit` (release-0.2.3 code). With 7d09139 merged from `hw-a4000-023`: 3 starts with Paula in one session, each
ended in Shut Down and QUIT done, no reset.

Boot time: the window and the own 16/32-bit screens now boot alike in ~12.5 s. Own 8-bit is faster (8.7 s)
because the Mac draws straight into the screen. An 8-bit window spends its first seconds blitting whole
frames into the 16-bit Workbench. That costs 878 ms in 3 s, worst frame 346 ms: an 8 to 16 bit conversion into
VRAM over Zorro III. Possible next step: paint less often while the Mac changes the whole screen and nobody
gives input.

## 0.2.4: A4000 and A1200 session (branch `audio-024`, from `win-024`, 2026-12-14/15)

Real hardware: A4000 (TF4060, 68060 at 50 MHz, ZZ9000, AmiGUS through AHI, Mac OS 8.1) and, new on
2026-12-15, the A1200 (TF1260, 68060 rev1 at 50 MHz, P-Vision, A314CP, Mac OS 8.0). Local commits
0afe465, 6ed29c5, 0df5770, a8c36fb; not merged, not pushed.

### Finder "error type 10" / "CHK error" on Mac OS 8.1: stale instruction cache (fixed, hardware-tested)

- **Seen:** 8.1 bombs in the Finder on a desktop without icons, "error type 10" (once "CHK error"),
  log `HEARTBEAT fline: 1 F-line exceptions passed to the Mac, last at ... (ram 00002D22..2D50), opcode 0000`.
  In 0.2.3 too. It came and went with the screen size: it bombed when the Mac started at the size of
  its last clean shutdown and booted at another size.
- **Cause:** `InstallExtFS()` writes its 68k routines into a block fresh from the Mac's system heap and
  did not flush the caches. When the block had held code before, the 68060 ran what its instruction
  cache still had for those addresses. The fault address lies inside that block (routines at ram 2CCC,
  802 bytes), and the memory there reads 0000 because the instruction that trapped was never in
  memory. Where the heap puts the block depends on the screen size and the saved desktop, hence the
  pattern. Without the shared volume (`extfs` pointing nowhere) the same start booted.
- **How it was found:** pref `extfstrace` showed no call ever reaching the volume in a bad boot; a log
  line per Mac call of the installation showed that it started and never finished.
- **Fix (6ed29c5):** `FlushCodeCache()` after the routines are written, in `extfs.cpp`, and the same in
  `audio.cpp` (sound component) and `ether.cpp` (Ethernet driver), which had the same omission.
- **Tested on the A4000:** at the same state the 0.2.4 work build (`win024c`) bombs and the fixed build
  boots, twice each way. Fixed build: window 800x600 and 640x480, own screen 640x480 and 800x600,
  and the same size again after a clean Shut Down.
- **Wrong leads from 2026-12-14** (kept so nobody repeats them): an improper shutdown, a damaged image
  (`os81-damaged` is probably fine), the XPRAM file, AHI against Paula, `qdaccel`, the System's saved
  screen configuration. A native FPSP test (`fmovecr`) had passed, so the host's F-line chain was never
  the problem.

### No sound on Mac OS 8.1 (fixed, hardware-tested, heard on the A4000)

- **Cause:** the Apple Mixer's `AddSource` returned -624 (interruptsMaskedErr): its Mac code ran through
  `Execute68k` inside an EmulOp, where `EmulatedSR` has the interrupt mask at 7.
- **Fix (0afe465):** the dispatcher's Mac calls run at the caller's interrupt level (`AudioExecute68k`,
  `EmulOpCallerSR`); `AudioInterrupt` stays out while such a call runs. Pref `soundtrace` logs the
  component calls; the remote STATUS has an `audio=` line with the stream's counters.
- **Tested:** A4000, AHI on the AmiGUS (mode `0ACF0004`): four sources added, Gabriel Knight produced
  213,000 blocks with a full-level signal. A1200, Paula, Mac OS 8.0: the screenshot shutter sound
  (Cmd-Shift-3, a handy remote test) gives 17 blocks, loudest 32382 of 32767. The shutter sound was heard
  by ear on 2026-12-15 (A4000, AmiGUS); the A1200 has not been listened to.
- **Open:** AHI stopped calling the sound hook once, after about 80 minutes of Gabriel Knight (counters
  frozen for 13 hours, Mac running). Cause unknown. a8c36fb starts the stream again when the hook stays
  away for 2 s while sources exist and logs a WARNING; it has not fired yet, so it is untested.

### Screen modes smaller than 512x384 (fixed, hardware-tested)

- ZZ9000 mode `50031000` is 320x240. Mac OS 8.1 started on it and destroyed the A4000's DOS device list
  ("Please insert volume ENV", SYS: unreachable); a reboot brought everything back.
- **Fix (0df5770):** the mode's size is read before the screen opens; below 512x384 Amitosh says so and
  does not start. Tested: refused with the message, volumes intact.
- Mode ids belong to the card: on the P-Vision `50031000` is 640x480 at 8 bits.
  ZZ9000: `50041000` 640x480, `50051000` 800x600. P-Vision: `50331000` 512x384, `50031000` 640x480,
  `50061000` 800x600, `50071000` 1024x768 (all 8 bits).

### Smaller findings

- **Heartbeat on own screens (0df5770):** the block came once; now every 30 s with the Mac ticks.
- **Remote `SHUTMAC` on 8.1 works.** It looked dead because a modal dialog ("not shut down properly")
  or a program that ignores the quit request (Gabriel Knight at its title menu) was in front. The
  request stays queued and the Mac shuts down as soon as the Finder gets to it. Could tell the caller.
- **`amitoshctl menu` and `uiclick`** fail with "no such menu" while a modal dialog is up;
  `uiclick "<window title>" OK` dismisses the dialog.
- **`ether nat` on 8.1:** the 0.2.4 work build once hung at "Starting Up". The fixed build boots to the
  Finder with it. Likely the same missing flush in the Ethernet driver; not proven, the hang was not
  reproduced for an A/B.
- **0.2.3 resets the Amiga at quit with Paula sound on** (log ends at `QUIT step: AudioExit`): the known
  bug, fixed by 7d09139 in the 0.2.4 branches.
- **A second start while Amitosh runs** is refused cleanly ("already running").
- The trace code wrote a 154 MB file once: `sprintf` in this build returns the buffer, not the length.
  Use `strlen`.

### First run on the A1200 (TF1260, P-Vision, A314CP), 2026-12-15

- Reached through the A314's Pi: fleet node `PicoWiFy`, the Mac needs the route to the A314 network
  (set by hand, gone after a Mac restart). amiagent 0.15.0.
- 0.2.3 package unpacked to `Work:Amitosh`, ROM and `MacOS8-HD.img` in `Work:Mac`. Without
  `Prepare Amitosh` the start says "Low memory is not reserved" and quits cleanly. `Prepare Amitosh
  QUIET` from a Shell reserved it and restarted the Amiga; back on the network about 2 minutes later.
- Fixed build (`Amitosh.060-audio024`), `nogui true`: Mac OS 8.0 boots to the Finder in a 640x480
  window on the 1280x720 16-bit Workbench (57 ticks/s, Amiga CPU 15 % when idle) and on an own
  640x480 8-bit P-Vision screen (58 ticks/s). Shared volume mounted, clean Shut Down from the remote
  menu, sound blocks through Paula. Data cache in CopyBack, as on the A4000.
- Not tested there: 8.1, AHI, a game, the settings window, a start from the Workbench icon.

## 0.2.3 release test (2026-12-11/12)

Guests: own FS-UAE copies (AmigaOS 3.2.3, no MMU: 68040 with the 040 build, 68020 and 68030 with the 020 build)
and Amigo (68060, 060 build). Private images, not in the repo. Every run below ended with `QUIT done` and
`QUIT supervisor stack: 0 bytes in use at the start, 0 now` unless said otherwise.

| Test | Guest | Result |
|---|---|---|
| 10 cold boots each, Mac OS 8.0 and 8.1, fresh PRAM | FS-UAE 68040 | 20/20 Finder, `INIT Amitosh 0.2.3`, `signature NuMc`, no PROF lines, no ERROR or WARNING, 28 `QUIT step` lines, QUIT done 20/20; ROM->System 8 s (8.1 8-9 s; 0.2.2: 10-12 s on the same guest) |
| 7.5.5, 020 build, 4 cold boots each | FS-UAE 68020, 68030 | 8/8 Finder, NuMc, QUIT done; ROM->System 4-5 s |
| 7.5.5 boot and Shut Down, 4 times | Amigo | Finder in 3-6 s, 60 ticks/s, QUIT done |
| Quit: hotkey requester > Shut down Mac, close gadget > Shut down Mac, Quit now, Special > Shut Down, 2 each in one Amiga session | Amigo 8.0 | 8/8 QUIT done in 2 s, 28-29 steps, Amiga alive, no crash file, free memory steady |
| Forced quit: `hangtest 25` + `tickstalltest 40`, QUITEMU | FS-UAE 8.0 | `WARNING TICK` 3 s into the stall, freeze report at 30 s, `WARNING QUIT ... forcing the quit` 3 s after the request, QUIT done, supervisor stack 0, Amiga alive |
| Special > Restart, then Shut Down; PRAM markers ($30 = 5A, $E8 = A5) | FS-UAE 8.0, 8.1; Amigo 8.0 | back to the Finder, then QUIT done; markers kept, ENV = ENVARC |
| 8.1 Setup Assistant (opened from Assistants; it is no longer in Startup Items of that image), paged forward | FS-UAE 68040 | `PATCH atlk 1` and `3`, Mac ticks 60/s, Amiga up; Quit, Shut Down, QUIT done |
| PPP control panel 8.0 / 8.1 | FS-UAE 68040 | opens (`FrontWindow added`), closes, `last_system_error=0` |
| `ether nat`, Netscape 3 on frogfind.com, FrogNews | FS-UAE 8.0 (FS-UAE bsdsocket) | pages load, no NAT or ERROR lines, QUIT done. Without bsdsocket: the requester "needs a running TCP/IP stack" and networking off, as meant |
| Umlaut file names | FS-UAE 8.0, `extfs *` | Amiga `Grüße ½.txt`, `café`, `100% %2F x` -> Mac "Grüße %BD.txt", "café", "100% / x"; Finder rename typed with Option keys -> Amiga `Größe%AAa%2Fb`, shown on the Mac as "Größe™a/b" |
| Clipboard both ways | FS-UAE 8.0; Amigo 8.0 | Amiga -> Mac "Grüße vom Amiga" pasted as a Finder name; Mac -> Amiga FTXT with the Latin-1 bytes; Amigo the same (a Finder name list) |
| Drag and drop: a text file and an `.hfv` from a Workbench drawer | FS-UAE 8.0 (input.device drag tool) | `DROP copied ... (16 bytes)`; image mounted read-only |
| `.hfv` double-click (OpenWorkbenchObject, packaged `Icons/def_hfv.info`) | FS-UAE | Amitosh running (8.0): two-partition image handed over and mounted; nothing running: 7.5.5 started from `os755.hfv`, `os80.img` second, ENVARC prefs unchanged |
| Mount tab: Host: > images > floppy image double-click, row Eject of a two-partition image | FS-UAE 8.0 | mounted, both partitions ejected |
| Send report (Amitosh Control button) | FS-UAE 8.0 | 7 files, LhA return code 0 |
| `freezetest 20` | Amigo 8.0 | `SYS:Amitosh-Freeze.txt` 30 s into the stall, the Mac runs on after 46 s, QUIT done |
| Wheel (injected raw keys $7A/$7B over the window) | FS-UAE 8.0 | `IDCMP_EXTENDEDMOUSE`, System Folder window 2 steps down, 1 up |
| Full screen hotkey + `scale2x` at 512x342 | FS-UAE 8.0 (uaegfx 1280x720) | 1032x697 window; hotkey -> 640x360 screen, Mac centred, click selects the right icon; back -> doubled window, click maps |
| Keyboard layout | Amigo (`d`), FS-UAE (`usa1`) | KCHR German / U.S. |
| Idle sleep: a priority -2 Amiga program, 10 s | Amigo 8.0 | no Mac 6700 blocks/s, old prefs `idlewait false` (sleep on) 5378/s; `idlesleep false` did not finish (as in 0.2.2) |
| Start-up errors (`nogui`): missing ROM, missing disk, 512 KB ROM | Amigo | each refused with the file named, no process left, saved PRAM unchanged |

Found and fixed during the test:
- **A second start overwrote the saved PRAM with zeros.** The second Amitosh of a `.hfv` hand-over (and every start
  that quits early: "already running", start-up errors) ran ExitAll, whose XPRAMExit saved its never-loaded, empty
  XPRAM to `ENV:`/`ENVARC:Amitosh_XPRAM`. The running Mac writes its PRAM again at its own quit, so it showed only
  after a crash or reset; the start-up error path has done it since 0.2.0. Fix: `xpram.cpp` saves only after
  XPRAMInit has loaded the file. Guest: after the fix the file stays the same through a hand-over (FS-UAE) and three
  start-up errors (Amigo); before it was all zeros.

Notes: the 8.0 cold boots and the Amigo quit/Restart/freeze/clipboard runs used the build before that fix (it
changes only that save); 8.1 runs 2-10, the 7.5.5 boots marked final, PRAM/Restart, Setup Assistant, NAT, hand-over
and start-up errors used the release build. One 8.1 run counted `init=0` in the harness: the line is in the saved
log (a copy race of the log loop).

Not run: own screen quit hotkey, unsaved-document path of Shut down Mac (unchanged since 0.2.2), wheel/full screen/
`.hfv` on Amigo, a real wheel, a real RTG card, umlaut names on 7.5.5/8.1 and on PFS3/SFS, AHI, Settlers II 8.1
(known, not fixed), the compatible-CPU heap hang (seen once in the hangs work, not looked for again), real hardware.

## 0.2.3: hangs (branch fix-hangs-023, from release-0.2.2, FS-UAE 68040 guest, 2026-12-11)

### 60 Hz watchdog (done, guest-tested)

`TickWatch()` (presenter, once a second, next to QuitWatch): if the 60 Hz process has not ticked for 2 s, its
timer request is aborted (it comes back at once and the process sends a new one), logged as
`WARNING TICK the 60 Hz process has not ticked for 2 s ...` (at most 20 lines). Before, a MICROHZ stall (seen on
FS-UAE 2026-12-09; the presenter got its own watchdog in 0.2.2, the 60 Hz process none) stopped the Mac's
interrupts: Ticks stand still, the Mac freezes - the symptom of items 2 and 3 below as reported. Guest (FS-UAE
68040, compatible CPU, 8.0): `tickstalltest 40` -> warning 3 s after the stall, Mac Ticks 57/s afterwards,
Special > Shut Down, `QUIT done`. Whether a real MICROHZ stall is released this way: not seen (not reproduced).

### System Folder Cmd-O freeze (item 2) and the 68040 `uae_cpu_compatible` freeze (item 3): not reproduced as reported

- Reported symptom of both: Mac Ticks and the presenter heartbeat stop, remote control still answers. That is the
  MICROHZ stall picture (both processes waiting for timer.device); suspected, not proved. The 60 Hz watchdog
  above now wakes the 60 Hz process in that case.
- Tried: System Folder Cmd-O on `os80.img` (both copies, with and without `extfs *`), 30 open/close cycles
  non-compatible, 25 cycles compatible: no freeze, heaps intact. 0.2.2 release binary on the old f040 compatible
  config, 7 min idle in the Finder: no freeze.
- **Seen once (compatible CPU, after ~10 System Folder openings):** a different hang. Ticks ran on, the Finder
  sat at 100 % (no idle calls) in its own heap walk (code in the system heap, `adda.l d1,a4` loop) over the
  Process Manager zone: the header of a free block (40FFEA84) had been overwritten with 16-bit pixel rows
  (256 bytes per row, Platinum greys and white), size $481710A4, so the walk left the zone and spun on unmapped
  memory. Who wrote the pixels is **unknown** (stale GWorld pixels after a heap move, or emulated 040 cache
  coherence in compatible mode around the UAE filesystem's direct writes were considered; neither proved). Not
  reproduced in 25 further compatible cycles. Quit now worked on it (interrupts were on). Evidence (log,
  screenshot) kept privately, not in the repo.
- Not fixed: whatever corrupts that heap. Next: a heap check after each cycle (tools `hwalk`, `memd`), more
  compatible-mode runs, the same with the Mac image on the hardfile instead of a UAE directory.

### Forced quit (done, guest-tested)

The quit request (close gadget, hotkey, Quit now, the 20 s Quit now, remote `QUITEMU`, Ctrl-C) is taken by the
emulation task in the Mac's next interrupt; the only fallback was the 60 Hz process sending Ctrl-C after 3 s.
A Mac that hangs with its interrupts masked *and* a 60 Hz process that has stopped (timer.device MICROHZ stall,
seen on FS-UAE 2026-12-09) therefore never quits: **reproduced** with the new debug prefs (`hangtest 25` +
`tickstalltest 40`, binary without the fix): quit requested, no `QUIT` line after more than 2 min, the task
still running - the 0.2.0 Amigo picture (Mac Ticks stopped, SR 2700, quit confirmed, task never ended).
Whether the Amigo session stalled the same way is **not proved** (0.2.0 logged no quit steps).

- `QuitWatch()` (main_amiga.cpp), called by the presenter about once a second (report_tick; its UNIT_VBLANK
  watchdog keeps that going with MICROHZ stalled): 3 s after the request, if QuitEmulator was not entered, it
  logs `WARNING QUIT the emulation task has not taken the quit request ... forcing the quit` (Mac SR, Ticks, task
  state and signals), sets `quit_force`, puts Ctrl-C back into the task's exception signals and sends it; again
  every 2 s (pref supervisor: `SuperForceQuit`). exec runs the exception the next time the task gets the CPU,
  whatever Mac code it is in. `quit_force` makes ExceptionHandlerAsm quit even when a DOS reply is pending (it
  defers to the next interrupt otherwise, which never comes in a hang). QuitReason: "forced quit: ...".
- Inside QuitEmulator `quit_stage` says where it is; a 60 Hz process that has not stopped 2 s after it was told
  gets its timer request aborted (`WARNING QUIT the 60 Hz process has not stopped after 2 s ...`), which wakes it.
  Without that the forced quit hung in "stopping the 60 Hz process".
- Not done: RemTask or redirecting the Mac pc through exec's saved context (layout differs per exec/CPU; the
  exception does the same job portably). A task stuck in Forbid/Disable or in supervisor code cannot be reached.
- Debug prefs: `hangtest N` (N s after the Mac started, the Mac's interrupt handler is left into
  `move #$2700,sr; bra` - privilege traps, interrupts masked; `-N`: `bra.s *`), `tickstalltest N` (N s after the
  start the 60 Hz process asks timer.device for one hour).

| Test (FS-UAE 68040, A1200 OS 3.2.3, 040 build, Mac OS 8.0) | Result |
|---|---|
| `hangtest 25` + `tickstalltest 40`, QUITEMU, binary without QuitWatch | never quits (> 2 min, task alive) |
| the same with the fix | forced after 3 s, 60 Hz timer aborted after 2 s, `QUIT done` 5 s after the request, supervisor stack 0 |
| `hangtest -25` (plain loop), QUITEMU | forced after 3 s, `QUIT done` |
| `hangtest 25` alone, QUITEMU (0.2.2 code path) | the 60 Hz Ctrl-C fallback quits, as before |
| `tickstalltest 50` alone (Mac idle in the Finder), QUITEMU | forced, 60 Hz timer aborted, `QUIT done`, Avail back to the value before |
| regressions in one Amiga session: QUITEMU, SHUTMAC, Special > Shut Down | 5/5 `QUIT done`, none forced (QUITEMU 2, Special > Shut Down 2, SHUTMAC 1), supervisor stack 0; Amiga alive |

Not run: the quit requester's buttons clicked (they call the same RequestQuit as QUITEMU), own screen, Amigo, real
hardware, 020/060 builds (built only).
## 0.2.3 compatibility fixes (branch `fix-compat-023`, 2026-12-10)

- **File names with umlauts in the volume "Amiga" (extfs), fixed.** Names passed through unconverted: a name
  the Mac wrote kept its Mac Roman bytes on the Amiga ("Größe" -> "Gr§e") and ISO-8859-1 Amiga names looked
  wrong on the Mac. Now `extfsname.h` converts both ways with the clipboard tables of `cliptext.h`, but only
  characters with an exact twin on the other side; everything else is written as `%XX` (its own byte, upper-case
  hex) and read back: Mac `/` (an Amiga path separator; extfs.cpp keeps it as `:` internally), TM, dagger,
  Apple, ... become `%2F`, `%AA`, ... on the Amiga; Latin-1 ½, ², Eth, Thorn, soft hyphen and $80-$9F become
  `%BD`, ... on the Mac. A `%` that would read as an escape is written `%25`, so every name converts back to
  itself (host test `tests/extfsname_test.c`: all 1- and 2-character names both ways, every name up to 6
  characters over the tricky set `% 2 5 F B D A / ½ ™ ö`). Mac names stay at most 31 characters, cut before a
  character, never inside an escape. Control characters ("Icon\r") pass through as before. kanjitalk755
  converts the whole name with CFString and falls back to the raw bytes when one character does not convert
  (no round trip for those); Basilisk's Unix code does nothing. Also: a path component over 31 characters no
  longer overflows `strn2cstr`'s 32-byte buffer.
  Guest (own FS-UAE copy, 68040, Mac OS 8.0, `extfs *`): Amiga-made `Nämes/Grüße ½.txt`, `café`,
  `100% %2F x` show as "Nämes", "Grüße %BD.txt", "café", "100% / x"; renaming `café` in the Finder to
  "Größe™ a/b" gives the Amiga name `Größe%AA a%2Fb`; Duplicate of "Grüße %BD.txt" gives Amiga
  `Grüße ½.txt copy`; after Shut Down and a new start the names read the same and "Grüße %BD.txt" opens in
  SimpleText. Not run: Mac OS 7.5.5/8.1, 68020/68060 builds, real hardware, a non-FFS file system (PFS3, SFS,
  CrossDOS: their own name rules apply). Files a pre-0.2.3 Mac wrote with raw Mac Roman bytes now show
  escapes (e.g. `Gr%9A§e`); rename them once.

- **New diagnostics.** Always on (costs nothing until it fires): `HEARTBEAT macexc` names the last zero
  divide/CHK/TRAPV passed to the Mac (vector, instruction address, code words), as `HEARTBEAT fline` does for
  F-line. Debug builds: `EXTRADEFS=-DAMITOSH_ZEROWATCH` logs every change of Mac address 0 as `HEARTBEAT zero`
  (compared around every EmulOp: "inside" an EmulOp names it, "before" names the Mac code after the previous one),
  except the one write every start makes on purpose (below); not in normal builds because two Chip RAM reads per
  EmulOp are slow on PiStorm. `EXTRADEFS=-DAMITOSH_LOWWATCH` fills $2000-$3FFF with $A5 when the chip header is
  at $4000 or above and logs which bytes the Mac changed.
- **Who writes an Amiga address to Mac address 0 (item 5 groundwork): we do, on purpose.** Zero watch, FS-UAE 68040,
  8.0 and 8.1, every start: exactly one change, `00000000 -> <ScratchMem>` between EmulOps CLKNOMEM (ROM $B1E4) and
  FIX_MEMSIZE (ROM $4A4), op #51, Mac ticks 0, never again. It is Basilisk's ROM patch at $CCAA (`rom_patches.cpp`,
  "Set fake handle at 0x0000 to scratch memory area"): the long at 0 is a fake master pointer, so a NIL handle
  reads and writes ScratchMem (Amiga memory) instead of the ROM, which is writable RAM here. The values seen before
  ($405E7C50, ...) are ScratchMem. So an `ILLEGAL` at 0 and that fake master pointer are the same long: the guard
  needs a ScratchMem whose address starts with a trapping word, e.g. $4AFCxxxx (`ILLEGAL`) or $4E4xxxxx (`TRAP`),
  which is Zorro III space: possible with `AllocAbs` where Z3 RAM covers it (FS-UAE with 256 MB Z3: $40000000 up),
  not on PiStorm/Emu68 (Fast RAM at $08000000 up gives harmless move/ori words) or plain A1200s; elsewhere keep
  today's pointer. Not built. Nothing else wrote address 0 in any run with the watch (PPP 9 runs, Settlers 8.1
  crashes, 8.0 boots), so the "jump to 0" crashes execute ScratchMem's address bytes, then ExecBase at 4 and the
  vector table.
- **PPP "error of type 2" after Options (0.2.1 note), not reproduced.** Own FS-UAE copy of the `fix-ppp` harness
  (68040, no MMU, Mac OS 8.0 `MacOS8-HD.img`, prefs as then): Apple menu > Control Panels > PPP, Options..., Return,
  14 runs (this branch's builds; the last 9 with the zero watch). Every run: PPP opens ("FrontWindow added"), the Options dialog opens and closes, PPP stays the current
  application, `last_system_error=0`, no exception in the FS-UAE log. The failing run of 2026-12-08 (diagnostic
  build) had FS-UAE "Exception 3 at Mac RAM+$323A04" (a heap address, different from the $311BC4 noted) without a
  host log line; nothing points at our patches (both re-read: stack and flags balanced on every path). If it comes
  back, `HEARTBEAT zero`/`macexc`/`fline` now say more.
- **Settlers II FAT [k] on Mac OS 8.1, investigated, not fixed (not shown to be ours).** Reproduced on FS-UAE 68040
  with the 8.1 image (5 of 5 runs): after launch the screen goes 8 bit and white, then a system error whose type
  varies (CHK, illegal instruction, F-line, or Amitosh's crash report "privileged instruction, pc 00000010");
  0.1.19's white window with 660000 privilege traps a second was the same thing running wild. The same game, build
  and prefs on 8.0 reach the title screen. Also crashes with `idlesleep false`, with 32 MB, and without the volume
  "Amiga" (`extfs` on a missing drawer). The uncracked "Settlers II" stops at its own "insert your original CD"
  alert on 8.1 (the [k] copy differs from it in 2 bytes of the data fork, i.e. it skips that check).
  What it is (memory dumps through a small Amiga tool, crash report): the 68k code is CFM-68K (A5 reload after
  every call through transition vectors). In the crashing run it took an element from one of its own containers
  (`bsr` to an iterator, element 40842A78) and made a C++ virtual call through it: `movea.l (a3),a1;
  movea.l 56(a1),a1; movea.l (a1)+,a0; jsr (a0)` with the slot 0, so it jumped to the long at 0 (ScratchMem, see
  above), ran through the vector table and stopped on a privileged word at $10. 40842A78 is not a Mac address: the
  same four bytes are code in 8.1's system heap (`48E7 4084 2A78 0B7C` = `movem.l ...; movea.l $0B7C,a5`), so the
  container held garbage. Other runs jumped into zero-filled memory near Mac RAM+$27FC000 (64 MB) or +$7FFEDC
  (32 MB) and slid into a CHK or an F-line word. No EmulOp was involved, address 0 was not changed by anything but
  the ROM patch, `HEARTBEAT fline` shows no FPU emulation traps. Not found: where the garbage comes from (needs the
  game's container code traced on 8.1 against 8.0; a real 68040 Mac with 8.1 would tell whether the crack itself
  fails there). Untested: Amigo 68060 with 0.2.x, sound on (`nosound true` in every run).
- **Hang with the PrepareEmul reservation (ranked item 5), not reproduced.** FS-UAE 68040, `Prepare Amitosh A1200
  QUIET` (PrepareEmul's way; CHECK says reserved, chip header $2C00), Mac OS 8.0, SimpleText open, quit hotkey
  (injected through input.device): the requester opens, the Amiga answers, the Mac keeps running; "Shut down Mac"
  and in a second run "Quit now" both end with `QUIT done`, Amiga alive. The `LOWWATCH` build (ReserveLow, header
  $4000) saw the Mac write nothing between $2000 and $3FFF from boot to the Finder, so a Mac write into a
  PrepareEmul header above $2000 is unlikely. Old reports were 0.1.17 on the Amigo 68060 with the header at $2000;
  not run there now (no Amigo for this branch).

## 0.2.2 release test (2026-12-10)

Guests: own FS-UAE copies (AmigaOS 3.2.3, no MMU: 68040 with the 040 build, 68020 and 68030 with the 020 build)
and Amigo (68060, 060 build). Private images, not in the repo. Every run below ended with `QUIT done` and
`QUIT supervisor stack: 0 bytes in use at the start, 0 now` unless said otherwise.

| Test | Guest | Result |
|---|---|---|
| 10 cold boots each, Mac OS 8.0 and 8.1 | FS-UAE 68040 | 20/20 Finder, `INIT Amitosh 0.2.2`, `signature NuMc`, no PROF lines, no ERROR, 28 `QUIT step` lines, QUIT done 20/20; ROM->System 10-12 s (8.1 9-18 s, first run 18) |
| Speed reference: the 0.2.1 release 040 binary, same guest, 8.0, 2 boots | FS-UAE 68040 | ROM->System 10 s, so the 0.2.1 test's 7-8 s was the other guest copy, not a 0.2.2 slowdown |
| 7.5.5, 020 build, 2 cold boots each | FS-UAE 68020, 68030 | 4/4 Finder, NuMc, QUIT done; ROM->System 8-9 s |
| 7.5.5 boot and Shut Down | Amigo | Finder 6 s, NuMc, QUIT done |
| Quit: hotkey requester > Shut down Mac, close gadget > Shut down Mac, Quit now, Special > Shut Down, 3 each in one Amiga session | Amigo 8.0 | 12/12 QUIT done, 29 steps, Amiga alive, no crash file, free memory steady (5 KB) |
| Unsaved SimpleText document: Shut down Mac > Cancel in the save dialog; 20 s requester > Back to the Mac; again > Don't Save | Amigo 8.0 | Mac and document kept, second requester appears and returns, then shut down after 8 s |
| Special > Restart, then Shut Down | Amigo 8.0; FS-UAE 8.0, 8.1 | back to the Finder (second ROM start in the log), then QUIT done |
| PRAM markers ($30 = 5A, $E8 = A5) through Restart and Shut Down | FS-UAE 8.0, 8.1 | kept, ENV = ENVARC |
| 8.1 with the Setup Assistant in Startup Items | FS-UAE 68040 | `PATCH atlk 1` and `3: LocalTalk install fails (no SCC)`; Assistant opens, pages forward, Mac ticks 60/s for 3 min, Amiga up; Quit, Shut Down, QUIT done |
| PPP control panel 8.0 / 8.1 | FS-UAE 68040 | opens (Appearance "FrontWindow added" on both), closes, QUIT done |
| `ether nat`, Netscape 3 on frogfind.com: search, news, weather, ~6 min | FS-UAE 8.0 (FS-UAE bsdsocket) | pages load, no NAT or ERROR lines, QUIT done |
| Drag and drop: a text file and an HFS image from a Workbench drawer | FS-UAE 8.0 (input.device drag tool) | `DROP copied ... (16 bytes)` into Shared/Dropped; image mounted read-only and opened in the Finder. On Amigo, amiagent's injected drags never reached Workbench as a drop (0.2.1 the same): harness |
| Clipboard both ways, with umlauts and a ½ | Amigo 8.0 | Amiga -> Mac "Grüße vom Amiga 1/2" in SimpleText; Mac -> Amiga 12 bytes FTXT |
| Relabel RAM: -> RAMTEST shown in "Amiga"; Mount tab: floppy image double-click mount, row Eject | Amigo 8.0 | pass |
| Send report (Amitosh Control button; remote `REPORT`) | Amigo 8.0; FS-UAE 8.0 | 7 files (README, machine.txt, 3 host logs, Mac log, prefs); no ROM, image, PRAM or host path |
| `freezetest 20` | Amigo 8.0 | `SYS:Amitosh-Freeze.txt` 30 s into the stall, the Mac runs on after 46 s, QUIT done |
| Keyboard layout | Amigo (keymap `d`), FS-UAE (`usa1`) | KCHR German / U.S. in the log, German flag in the menu bar |
| Idle sleep: a priority -2 Amiga program, 10 s | Amigo 8.0 | no Mac 6443 blocks/s; old prefs with `idlewait false` (patch in) 4840/s; `idlesleep false` did not finish within 60 s |
| Start-up errors, `nogui`: missing ROM, missing disk, 512 KB ROM | Amigo | each refused before the Mac starts, file named, `ERROR` line; no process left |

Found during the test:
- **A leftover 0.2.0 session on Amigo** (started before this test) had hung with Mac ticks 0 and SR $2700
  (about 1.4e9 privilege traps); MENU Shut Down timed out and `QUITEMU` was logged ("PRESENTER quit
  confirmed") but the emulation task never ended. A Mac that no longer runs cannot take Shut down Mac, and
  Quit now relies on the emulation task reaching its quit check. Not reproduced with 0.2.2; worth a forced
  quit path (Known problems in the README).
- No regression against 0.2.1 found; no code change during the test (version strings only).

Not run: own screen (hotkey once/twice), a real PRAM control-panel change, the keyboard on 7.5.5, AHI, real
hardware (the PiStorm reset at quit is not confirmed fixed).

## LocalTalk and the supervisor stack (branch fix-ltlk-stack, FS-UAE 68040, 2026-12-09)

- **Mac OS 8.1 Setup Assistant stopped the Mac (item 2b), fixed.** Cause: the Setup Assistant puts AppleTalk
  on the modem port; `atlk 3` then loads the SCC LocalTalk driver `ltlk 2` (Basilisk II only disables
  `ltlk 0`, the printer port). `ltlk 2` programs the SCC through `SCCRd`/`SCCWr` (`movea.l $1dc,a1 ; addq.w
  #2,a1 ; move.b #$0F,(a1)`), and those point at Amiga low memory: the $0F written to address 4. Its privileged
  `move (sp),sr` ($46D7) was not emulated, hence the crash report. Why emulating it hung the Amiga before: the
  driver then went on poking "SCC registers" in low memory. Why it runs in user mode at all: all Mac code does
  on Amitosh, privileged instructions are emulated one by one in `doprivviol`. Fix: `atlk 1` and `atlk 3`
  answer "not available" to install (their jump table entry 1 points at the -1 exit, as for a port in use;
  `hwpatch_atlk_off`, host test with the real 8.1 layout), so no `ltlk` code runs; log `PATCH atlk N:
  LocalTalk install fails (no SCC)`. Also `move (sp),sr` is now emulated (like `move dN,sr`). Tried and
  dropped: turning `ltlk 2` off like `ltlk 0` (`jmp (a0)` at entry 0): that entry is the driver's write
  entry, not a return through a0, and the whole FS-UAE Amiga hung 30-40 s in (twice). Guest (own FS-UAE copy,
  68040, 040 build, fresh copy of the private 8.1 image with the Setup Assistant in Startup Items): before
  (fix-quit-021 build) Mac Ticks stopped at about 50 s, crash report vector 8 at $46D7; after, Mac Ticks ran
  for 174 s (8877), no crash report, no address-4 write, Setup Assistant window on screen with the clock
  running, then a clean quit. Not run: going through the Setup Assistant's pages (the remote MENU verb did not
  find the application by name), AppleTalk on Ethernet with `ether`, other Mac OS versions, 68020/68060,
  real hardware.
- **Supervisor stack grows by 4 bytes (item 8), cause proved, fixed.** Kickstart (3.2, exec 47.13 at
  $F815E2) calls its `Exception()` with `bsr`, so while a task's exception code (our `ExceptionHandlerAsm`,
  which runs the Mac's interrupt handler) runs, exec's return address ($F815E4, "a Kickstart address") sits on
  the supervisor stack; it is popped when the handler returns. Amitosh quits from inside it whenever the quit
  request (hotkey, close gadget, remote, `runsecs`) is acted on in `EMUL_OP_IRQ`, or on Ctrl-C there: `exit()`
  never returns, the 4 bytes stay. Whether a run leaks depends on whether that interrupt came through the task
  exception or was delivered on the spot (`deliver_irq`), hence "some runs". Fix: `ExcDepth` counts entered,
  not returned task exceptions; at the end of `QuitEmulator`, `SspDrop` removes exactly 4 bytes per level, and
  only if the stack base is exactly that much below the base measured at INIT. New log lines `INIT supervisor
  stack: N bytes in use` and `QUIT supervisor stack: ... quit inside N task exception(s): ...` (always, not
  only with `profile`). Also seen while reading: `doillinstr` (an illegal instruction handed to the Mac)
  removes 12 bytes after a 4-word frame, 4 too many (inherited from Basilisk II; would shrink the stack, not
  grow it; not changed, not seen to happen). Guest (own FS-UAE, 68040, 8.1, `runsecs 45`, 4 runs in one Amiga
  session): 3 runs quit inside a task exception, each found exec's 4 bytes and dropped them, stack 0 bytes in
  use at every start and end; plus the Setup Assistant run (dropped). Not run: Amigo 68060 (where the growth
  was seen), the Ctrl-C path, nestirq, real hardware.
## Send report + freeze report (branch feat-report, from fix-quit-021; guest-tested 2026-12-09)

Two tester aids from the 0.2.2 plan. Own FS-UAE copy (A1200, 68040, no MMU, OS 3.2.3, 68040 build, Mac OS 8.0,
window 800x600). No real hardware, no Amigo, 68020/68060 builds only built.

- **Send report** (`src/amiga/report.c`, pure parts `report_logic.h`, `tests/report_test.c`): fills
  `SYS:Amitosh-Report/` with `README.txt` (what to send where, every file listed with its source and size, what was
  looked for and not found, what is never included), `machine.txt` (Amitosh version and build CPU, CPU/FPU from
  AttnFlags incl. 68080, exec and version.library versions, clocks, graphics/intuition/dos/cybergraphics/P96/rtg/MUI/
  AHI versions, default public screen, memory list, every library/device/resource in memory, hardware hints from their
  names: Emu68/PiStorm, Vampire/SAGA, UAE; the emulation state while the Mac runs), the end (at most 512 KB) of
  `RAM:Amitosh-Host.log`, the disk log, `SYS:Amitosh-Host.old`, `RAM:Amitosh-Mac.log`, `PROGDIR:Amitosh.crash`,
  `SYS:Amitosh-Freeze.txt`, `ENV:Amitosh_prefs` and the active named configuration. With `C:LhA`/`C:lha` (or SYS:C,
  SYS:Tools, ...) it is packed into `SYS:Amitosh-Report.lha` and the drawer removed; without, the drawer stays. Never
  the ROM, disk images, XPRAM; nothing is redacted (README says logs show paths and names).
  Ways in: MUI settings window (About page button, Project > Send report..., Amiga-R), GadTools window (button next
  to the assistant, key p, menu), hotkey Ctrl + Left Alt + Left Shift + R in the Mac window (worker process, then an
  Amiga requester on the Mac window's screen; on an own screen only a display beep), Amitosh Control in the Mac
  (Info tab "Send report", key s: host function 21 only sets a flag; the presenter starts the worker), remote verb
  `REPORT` (needs only `agent`; `amitoshctl.py report`, `amitosh-ctl.rexx REMOTE REPORT`).
  - Seen on the guest: REPORT verb (lha, 6 to 8 files; `lha l` lists them; README and machine.txt read on the Mac);
    hotkey (requester "Amitosh report", closed with Amiga-V); MUI button and menu shortcut; GadTools button, key p
    and menu; Amitosh Control button (Mac title "Report: being written ...", Amiga requester); without `C:lha` the
    drawer with 7 files; `PROGDIR:Amitosh.crash` found from the remote process and from the worker. Quit after it:
    `QUIT done`.
- **Freeze report** (presenter process, video_amiga.cpp `report_tick`): about once a second `freeze_step()` looks at
  the Mac's Ticks ($16a) and the EmulOp count. Ticks unchanged for 30 s while the Mac should run (started, no quit,
  no shutdown asked; a gap of more than 5 s in the presenter's own looks restarts the count; at least 20 looks)
  -> one `SYS:Amitosh-Freeze.txt` per freeze: stall length, whether EmulOps went on, the state of the HEARTBEAT lines
  (task state, last EmulOp, doing-word, SR and interrupt mask, InterruptFlags, tick counts, mac pc guess and code
  addresses), all tasks (name, priority, state, signals; copied under a short Disable), the last 20 log lines (new
  in-memory ring in kprintf.c, no file read). Formatted in the presenter, written by report.c's worker process,
  which flushes the volume (ACTION_FLUSH); no DOS from Mac context or interrupts. Log lines `WARNING FREEZE ...`
  (to the disk log too), "over" when Ticks move again. Debug pref `freezetest N`: N s after the Mac started, the
  Mac's 60 Hz interrupt EmulOp spins for 45 s (emul_op.cpp, released at once by a quit request).
  - Seen on the guest: `freezetest 20` -> report 30 s into the stall (5.6 KB), "over" after 45 s, Mac usable after.
    FS-UAE killed (kill -9) within 2 s of the "written" line: after the restart the file was on SYS:, complete.
- **Timer watchdog** (found while testing): one guest run hung with the Mac at 100 % CPU, SR mask 7, Ticks and
  the 60 Hz process's tick count frozen, the presenter without heartbeats. A task dump showed the presenter
  and the 60 Hz process both waiting for their `UNIT_MICROHZ` requests; the moment another program sent a
  new MICROHZ request (`rtools/tm`), both came back and the pending quit ran. So timer.device MICROHZ can
  stop answering (FS-UAE, OS 3.2.3; cause unknown; it started about 4 s after a remote REPORT that ran LhA,
  so a connection with the report is not ruled out, though nothing in it touches timer.device). The freeze watch ran on that
  very timer and wrote nothing. Now the presenter also has a 1 s `UNIT_VBLANK` watchdog: it runs the
  freeze watch and Send report on its own, and when the refresh request is 3 s overdue it logs
  `WARNING PRESENTER timer.device (UNIT_MICROHZ) has not answered ...` and aborts it, so that a new one is
  sent (which is what released the hang). Display drivers without a refresh tick (directvideo screens)
  get a 1 s MICROHZ tick for the same work.
  - Seen on the guest: debug pref `timerstalltest 40` (one refresh request sent for an hour) -> warning
    after 3 s, refresh and heartbeats went on; `freezetest` still reports with the watchdog in.
  - Not seen: the watchdog releasing a real MICROHZ stall (not reproduced); whether the 60 Hz process,
    which has no watchdog of its own, always comes back with it; the 1 s tick of directvideo screens (no
    own-screen run was made).
- **Not tested:** real hardware; Amigo; 68020/68060 builds; own screen (no requester there, beep only); a real
  Mac hang (only `freezetest`); quitting while the worker is still writing (VideoExit waits up to 10 s, then keeps
  the code resident); the hint names for Emu68/PiStorm/Vampire (taken from their usual library/device names, not
  checked on such a machine); lha other than LhA 2.15 (the command is `lha a archive names...`); a named
  configuration's prefs file in the report; a full or write-protected SYS:.
## 68020 boot hang (branch fix-020, FS-UAE 68020/68030, 2026-12-09)

Item 15a. **Cause 1, proved: a compiler miscompile.** bebbo's gcc 6.5 runs its own peephole passes after
GCC's (`-fbbb=`, default `abcefhilmnprsz0`). Pass `e` ("dead assignments + redundant loads") removed the
`clr.l d0` in front of `move.w 4(a2),d0` in the **68020** build of `monitor_desc::set_gamma_table()`,
although `moveq #-50,d0` (the error value, hoisted above the branch) had just been put there. gFormulaSize 0
was read as $FFFF0000, the table size became -65268 (logged), and `Mac2Mac_memcpy` -> libnix `memcpy` ->
exec `CopyMem` copied ~4 GB from the Mac's gamma table upwards: the first `cscSetGamma` (Control 4) at Mac
ticks 2-4 never returned and the copy overwrote the Amiga's memory, so the whole emulated Amiga stopped
(seen: HEARTBEAT exc PC $F82DC0 = CopyMem's movem loop, d0 counting down from ~$FFFF.... by ~125 MB/s).
The 040/060 builds schedule the code differently and keep the `clr.l`. The $71xx dispatch, caches, frame
formats and VBR handling were not involved. Fix: the Makefile builds everything with `-fbbb=abcfhilmnprsz0` (`BBB`, all of bebbo's passes but
`e`); ~1.3% more instructions. Guard: `tests/bbb_check.py` (in `make test`) compiles `tests/bbb_repro.cpp`
(same shape) with the Makefile's flags for 020/040/060 and fails on a sign-extended `moveq` leaking into a
16-bit load used as a long; its self-test shows the fault with the default `-fbbb=+`. A scan of all
sources (asm of every unit, all three CPUs, with and without `e`) found no other instance of that
pattern; the other suspects a looser scan flagged were harmless when read (shift counts, values bounded
by an earlier mask or zero-extended chain: extfs, ether_nat, audio, serial, clip, cdrom, diskthread,
VideoTraceFormat). The libnix/amiga.lib objects were built by the same compiler and are not rebuilt.

**Cause 2, proved: SoftwareFPU's `movec vbr,d7`.** With the hang gone, the 7.5.5 image stopped with the
crash report "privileged instruction we do not emulate", pc in an INIT that loads only without an FPU
(gestalt `FPUE`, `PPCCheckFLine`...: SoftwareFPU; the 68020/68030 configs have no FPU, so 040/060 never load
it). Below Mac OS 8.5 it reads the VBR with `movec vbr,d7` from user mode; doprivviol emulated only
`movec vbr` into a0, a1, a2 and d1. Now every register but a7 reads 0 (as before: VBR appears at 0).

Guest results (own FS-UAE copy, A1200 OS 3.2, no MMU, `uae_cpu_compatible`, 7.5.5 image, fresh XPRAM):
- **68020** (no FPU, `uae_cpu_compatible`), 020 build: 3/3 cold boots to the Finder (screenshot checked
  once), `INIT Amitosh 0.2.1`, NuMc, wait patch, no ERROR, Special > Shut Down -> `QUIT done` 3/3, Amiga
  alive after (Avail). Before the fix: hang at the first SetGamma in every run (5, with debug lines).
- **68030** (no FPU, AttnFlags 0007), 020 build: 3/3 Finder and `QUIT done`.
- **68040**, 040 build with the new flags (FS-UAE config as in the 0.2.1 release test, no
  `uae_cpu_compatible`): 8.0 2/2 and 7.5.5 1/1 Finder and `QUIT done`. With `uae_cpu_compatible = true`
  on the 040 the Mac froze soon after the Finder came up (ticks stopped, presenter heartbeat stopped,
  remote control still answering) with **the 0.2.1 release 040 binary too**: an FS-UAE-config matter or an
  older bug, not this change; not looked into further.
- **68060**: FS-UAE 68060 did not boot this OS 3.2 system disk (no 68060.library there); the 060 build
  is only built and host-tested.
**Untested**: a real 68020/68030 (FS-UAE does not model the 020/030 caches' timing), Mac OS 7.6 (no
image here), a 68030 with its MMU on, the 060 build on a guest, the `AMITOSH_VIDLOG`/`DEBUG` builds with
the new flags, 020/030 with an FPU (SoftwareFPU then stays out).

## Quit crash on PiStorm + "Shut down Mac" (branch fix-quit-021, guest-tested 2026-12-09)

Tester (A1200, PiStorm CM4, Emu68 1.1.0 beta1, OS 3.2, 0.2.1 040 build, probably own screen): Mac
Special > Shut Down, the window goes, the Amiga resets. No log yet. **Not reproduced**: FS-UAE 68040
(no JIT) and Amigo 68060 always reach `QUIT done`. Cause unproved; hardened what looked suspect:

- `hlog_flush_deferred` race (presenter and main task both at the quit): `ml_out` could pass `ml_in`
  and the 8 slots were then logged ~4 billion times (seen on FS-UAE: quit stalled, RAM: filled). Fixed.
- ExtFS 1 Hz interrupt (new in 0.2.1) logged with `hlog`, a DOS call from the Mac's interrupt on the
  Mac stack. Now `mlog`. **Best suspect** for a hard reset on real hardware.
- ExecBase guard stubs counted into program data: a stub left resident after the unload wrote into
  freed memory. Counters now live in the stub block.
- `CacheClearU` after the CAS2 hook is taken out; address 4 rewritten before the exit.
- Every quit step logs `QUIT step: ...` and, from the quit on, each disk log line is flushed
  (`ACTION_FLUSH`), so the tester's `SYS:Amitosh-Host.log` will show the last step before a reset.

New: the quit requester (hotkey, close gadget) is **Shut down Mac | Quit now | Cancel**. Shut down
Mac brings the Finder to the front and sends it its own Shut Down Apple event, so applications ask
about unsaved documents; after 20 s a second requester offers Keep waiting | Quit now | Back to the
Mac. Own screen: hotkey once = Mac Shut Down, twice = quit now. Remote verb `SHUTMAC`.
(`ShutDwnPower` alone lost unsaved documents; the Apple event sent from behind another application
did nothing after an earlier cancelled Shut Down. Both seen on Amigo.)

Guest results, all `QUIT done`, Amiga alive, no reboot: Amigo 060: Shut down Mac 12/12, close gadget
8/8, Quit now 6/6, Mac Special > Shut Down 6/6; Amigo 040 build Shut down Mac 6/6; save dialog shown,
Cancel and a second Shut down Mac work. FS-UAE 040 (own screen scr/508E1100/16 and window): Mac Shut
Down 8/8, remote QUITEMU 8/8, SHUTMAC 6/6. Seen: with a modal alert up (the "not shut down properly"
alert after a hard quit) the Finder holds the Shut Down until the alert is closed, then shuts down;
the second instance started meanwhile was refused by the single-instance check, as it should be.
**Untested**: PiStorm/Emu68 (the bug), the 020 build, any JIT.
Open: Avail falls ~140 KB per cycle on FS-UAE (probably the RAM: logs, not checked).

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

Open from the test: 68020 hang (new item below), supervisor stack +4 (item 8), 8.1 Setup Assistant (2b); the
last two fixed on branch `fix-ltlk-stack`.
Not run: a real PRAM control-panel change, several icons in one drop, PAL screen, real hardware.

## Release plan

### 0.2.1: drag and drop, clipboard, and every known bug fix

Features: drag and drop onto the window, shared text clipboard (branch `dnd-clipboard`, being guest-tested).
Already fixed for it: long wait before the Happy Mac (`boot-wait`, merged into main). Bugs, in order:

1. [x] **iCab + google.com (HTTPS) over `ether nat`: Mac crash, then the whole Amiga** (tester, PiStorm;
       ShapeShifter survives the same steps). Fixed (branch `nat-crash`): Mac frames over 1514 bytes overflowed an Amiga buffer; not reproduced on FS-UAE.
2. [x] **Mac OS 8.1 with its Startup Items resets the Amiga** (ranked item 1). Fixed, branch `fix-pram-restart`:
       the Mac cleared address 4 (ExecBase); section "PRAM and Restart". Left: the Mac itself still hangs there (2b).
   2b. [x] **Fixed, branch `fix-ltlk-stack`** (section "LocalTalk and the supervisor stack": `atlk` install
       fails, no LocalTalk code runs). Was: **Mac OS 8.1 Setup Assistant hangs the Mac** (no longer the Amiga): Mac Ticks stop right after it loads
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
6. [ ] **Settlers II on 8.1: blank white window** (ranked item 7). 0.2.3: investigated, the game calls through a
       garbage container element (section "0.2.3 compatibility fixes"); not fixed.
7. [ ] **Hang with the PrepareEmul reservation** (ranked item 5). 0.2.3: not reproduced on FS-UAE (same section).
8. [x] **Supervisor stack grows by 4 bytes** on some runs (ranked item 3, last note). Found an unbalanced path:
       `doTrapXX` (a Mac `TRAP #0-15`, asm_support.asm, inherited from Basilisk II) removed 8 of the 12 bytes
       (vector number + 4-word frame) from the supervisor stack, so every Mac TRAP left 4 bytes behind. Fixed.
       Not confirmed that this is the leak seen on the guest (the bytes left would be the low pc word and the
       frame's format word, not obviously "a Kickstart address"); watch `CPU ... supervisor stack N bytes in use`.
       **Release test 2026-12-09 (Amigo 060): still grows**: 12, 16, 16, 16, 20, 20, 20, 24, 24, 28 over repeated
       starts in one Amiga session, after both the hotkey and Shut Down. So there is a second unbalanced path.
       **Cause found and fixed (branch `fix-ltlk-stack`)**: quitting inside exec's task exception leaves exec's
       4-byte return address; see section "LocalTalk and the supervisor stack". To confirm on the Amigo.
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
15a. [x] **68020 build hangs early** (release test, FS-UAE 68020 `uae_cpu_compatible`, 7.5.5): the whole
       emulated Amiga stopped inside EmulOp $7119 (VIDEO_CONTROL) at Mac ticks 2-4. Fixed on branch `fix-020`:
       a gcc miscompile (bebbo's pass `e`) in SetGamma, then SoftwareFPU's `movec vbr,d7`; see section
       "68020 boot hang". Needs a real 68020/68030.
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
- [x] "Send report" button: logs, prefs and machine info in `SYS:Amitosh-Report.lha` (branch feat-report, guest).
- [x] Automatic freeze report to `SYS:` when the Mac stalls for more than 30 s (branch feat-report, guest).
- [ ] Close gadget = Mac Shut Down, then quit.
- [x] Mac clock from the Amiga at every start (branch `feat-qol`): the clock was already the Amiga's; the time zone
      now comes from Locale (+ `ENV:TZ` for daylight saving). FS-UAE 8.0: menu bar clock = Amiga time, PRAM bytes
      logged. Map / Date & Time not opened.
- [x] Clear error messages for a missing ROM or disk image (`feat-qol`): ROM missing / drawer / in use / read-protected /
      wrong size / wrong version, disk image in use (exclusive-lock test) / drawer / empty / unreadable, in the
      pre-start checks (settings window, its requester, and the `nogui` start). FS-UAE GadTools window and requester:
      seen; `nogui`: the host log has the text, the Shell output of a `Run` start was empty (old, not looked into). MUI
      window: not installed on the guest. Read-protected: FFS and RAM: ignore the `r` bit, not seen.
- [x] German keymap chosen automatically (`feat-qol`): Mac `KCHR` from the Amiga keymap through `itlb` 0 (pref
      `keylayout`), ` ~ key for U.S./British layouts. FS-UAE 8.0: German and U.S. typed right through the real Amiga
      raw-key path. 7.5.5 and 8.1, the Keyboard control panel, Option combinations and dead keys: not run.
- [x] Idle CPU tested and made the default (`feat-qol`): pref renamed `idlewait` -> `idlesleep` (default true); the
      old item is still known so old files load, but it is not read and Save drops it. FS-UAE 040, 7.5.5/8.0/8.1,
      off/on: spare Amiga CPU at priority -2 30-77 -> 1921-3383 blocks/s (about 4000 with no Mac); boot time equal
      from the log (ROM start -> Finder: 3 / 11-13 / 11-12 s); Amitosh Control bench on 7.5.5 off/on no slower
      (fwrite 42.8/45.8, fread 53.2/61.9 MB/s); an old `idlewait false` file started with the patch in (8.0).
      Not run: network page, sound, PiStorm/real hardware, `tickirq`/`nestirq`.
- [ ] FS-UAE 040 + `os80.img`: opening the System Folder (cmd+O) froze the Mac (ticks stop, heartbeat log stops).
      Same with the `fix-quit-021` build, so older than `feat-qol`. Other folders open. Not looked into.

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
10. **Idle CPU (done in 0.2.2, see there: pref `idlesleep`, default on).** Old note: the Mac uses 100 % unless `idlewait true` (checkbox). 0.1.17 guest, 7.5.5 and 8.0: patched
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
- [x] MacRoman file names in the shared folder (0.2.3, `extfsname.h`).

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
- [x] extfs file names: convert Mac Roman <-> ISO-8859-1 (0.2.3, `extfsname.h`, see the 0.2.3 section).

Not scheduled:

- [x] "Send report" button (branch feat-report, see the section at the top).
- [ ] Clean quit: the close gadget asks the Mac to Shut Down, then quits.
- [x] Mac clock set from the Amiga at every start (time zone from Locale, see 0.2.2).
- [x] Window/fullscreen hotkey, and 2x scaling for small modes (0.2.3, branch feat-023). Ctrl + LAlt + LShift
      + F in the chunky presenter only: `toggle_screen` opens the other display (own true colour screen of the
      Mac's size or the smallest larger one, centred, borderless window over the whole screen; or the Workbench
      window at its old place) and `swap_display` hands over like `adopt_mode` (port, appdrop, quit requester,
      wheel, buttons up). The Mac's frame buffer, size and depth do not change, so the old `screenswitch` hang
      (item 9: Mac-side size changes) is not on this path. Guest: 800x600 x12 and 512x342 both ways, clicks map;
      20 quick hotkeys lose some keys while the window changes (harmless). `scale2x` (pref + checkbox, off):
      `present_zoomed` doubles pixels and rows to ARGB, 4 Mac rows per WritePixelArray; only when 2x fits the
      Workbench. Not run: real RTG cards (P96 modes picked through cybergraphics), PiStorm, 1-4 bit with zoom
      (written, unseen), CPU cost of zoom on a real 68k.
- [x] Automatic freeze report: `SYS:Amitosh-Freeze.txt` (branch feat-report).
- [ ] Named configurations: finish and show them (compiled, never seen on a screen; see above and
      "Settings and GUI").
- [x] Start an image by double-clicking a `.hfv` on Workbench (0.2.3, branch feat-023). The launcher turns the
      project (`sm_ArgList[1]`) into `BOOT="<path>"`; `prefs_amiga.cpp` reads it (Shell word or WB argument).
      Main, before `instance_refuse`: classify (`AppDropImageKind`, drop rules); a running Amitosh: its instance
      port (now `magic2` "DROP", the drop process's port variable, the job size), `AppDropHandOver` sends a
      `drop_job` with `mount_only` and a reply port; the drop process mounts read-only and replies; the second
      start quits. Else the image goes first in this run's disk list (dupes removed, not saved), settings window
      skipped. Icon `icon/def_hfv.info` (mkicon.py, default tool `Amitosh:Amitosh`), packaged as
      `Amitosh/Icons/def_hfv.info`. Guest: both paths seen (8.0 running: mounted; nothing running: 7.5.5 booted
      from `os755.hfv`). Not run: a real double-click with the mouse (OpenWorkbenchObject was used), DefIcons
      type setup, an older Amitosh running (refuses by magic2), a CD image, error requesters.
- [ ] Print to the Amiga printer, or to PDF.
- [x] German keymap chosen automatically (see 0.2.2).
- [x] Mouse wheel scrolling in Mac programs (0.2.3, branch feat-023). Mac OS before 8.6 has no wheel and
      the 3rd-party drivers of the time patched the Mac; Amitosh clicks instead: per step `wheellines` (3)
      clicks on the scroll arrow of the active window (`wheel_logic.h` picks it from the window list,
      `hc_ui_read`), the Mac's mouse warped there with CrsrCouple 0 so the cursor stays (`ADBMouseWarp`),
      each click waits until MBState shows it and the event left the queue. Raw keys $7A-$7D and V47
      `IDCMP_EXTENDEDMOUSE` (Intuition 3.2 turns raw wheel keys into it when asked). Pref `wheel` (checkbox),
      `wheellines`. Guest: FS-UAE 8.0, Finder and SimpleText. Open: programs with their own scroll bars (not
      Control Manager controls) do not scroll; the window list is read in whatever process context runs
      (retried until an active window is seen); horizontal not seen scrolling. Against Amigo's stray wheel raw keys
      (about 60/s, see 0.1.17): more than 40 steps/s for 3 s switches the wheel off for the run (guest: an
      injected flood of ~50/s tripped it, one of ~25/s did not). Not run on Amigo or with a real wheel.
- [x] Clearer error messages for a missing ROM or disk image (see 0.2.2).
- [ ] Seamless windows (like Parallels Coherence): Mac app windows as Workbench windows without the Mac desktop.
      Stages: (1) one chosen Mac window cut out of the framebuffer plus menu bar strip, (2) all windows of one app
      with matched stacking order, menus/dialogs/palettes followed, (3) Workbench icon that launches a Mac app.
      Reuse remote control `UI`/`LAUNCH`. Start after the tester's slowness and freeze are solved.
      Prior art: kanjitalk755/macemu branch `zydeco_rootless` (see `docs/REFERENCES.md`).

## A4000 hardware test (2026-12-13/14, Amitosh 0.2.3)

A4000, TF4060 68060 rev6 @ 50 MHz, data cache CopyBack, OS 3.2.3, ZZ9000 RTG + ZZ9000Net, Roadshow, AmiGUS
sound card (no ZZ9000AX), ~510 MB Fast, German keymap. Installed to `Porgrams:Amitosh`, images in
`Data:Amitosh-Images` (7.5.5, 8.0 Internet). 68060 build. Prepare Amitosh (ReserveLow) restart: 88 s.

Results:
- 7.5.5 in a WB window 800x600x16: Finder 30-40 s after launch (start -> System ~3 s; FS-UAE 4-5 s).
  NuMc, German KCHR 3, mouse, keyboard incl. umlauts and Alt+Shift+1 = @, clipboard both ways (Latin-1
  FTXT), drag and drop onto the Mac ("Grüße-Drop.txt" -> Amiga/Dropped), "Amiga" volume with umlaut
  names: all pass.
- 8.0 (Internet image), ether nat: Finder 70 s; Special > Restart back at the Finder in 82 s; Netscape 3
  loaded frogfind.com and FrogNews through NAT with Roadshow; Special > Shut Down: pass.
- Quit ways: hotkey -> Shut down Mac, close gadget -> Quit now, Quit now right after the Finder, hotkey with
  an overlapping Shell, Special > Shut Down, Special > Restart, remote SHUTMAC, quit hotkey on an own
  screen: all end with QUIT done, memory back, no crash files (fixed build).
- Own screens: 8 bit (0x50051000) Ticks 60/s, Finder ~12 s; 32 bit (0x50051303) only after the fix below,
  correct picture but slow (Ticks 20/s, 7 fps through the chunky presenter). Full-screen hotkey there and
  back passes. scale2x 640x480 + frameskip 4: works, presenter 35-39 % CPU, Ticks ~46/s.
- 8.1 not tested (image not uploaded: disk ~1.8 MB/s, network ~1.2 MB/s). SANA-II skipped (sharing the
  ZZ9000Net with Roadshow is not safe). Mouse wheel untested (no wheel to inject). Paula sound worked
  in every run.
- After a clean reboot (C:Reboot, agent back in 46 s): AHI through the AmiGUS. AHI lists 21 modes
  0x0ACF0000-0x0ACF0014 (8/16/24 bit, mono/stereo/stereo++, normal/Fast/HiFi; AHI_BestAudioID for 16 bit
  stereo picks 0x0ACF000A); no ahi.prefs. `sound ahi/0ACF0004` (16 bit stereo): `INIT audio: AHI, mode
  0ACF0004`, Finder 35 s, the AmiGUS.audio task (pri 127) ran at 1-1.5 % while the Mac played its alert
  sounds (stop alert, Sound control panel volume), Shut Down: `stream stopped`, QUIT done, memory back.
  Audible output not confirmed by ear.
- Send report (remote REPORT): SYS:Amitosh-Report.lha in 2.9 s, 65 KB, 6 plain-text files (README,
  machine.txt, three logs, prefs); no ROM, disk image or PRAM inside.

Bugs:
- [ ] **Reset at quit, release build** (once): close gadget -> Quit now, second start, imp3 open with
      overlapping windows. Disk log ends at `QUIT step: AudioExit`. Not reproduced. Commit 7d09139 closes
      real holes in the Paula teardown (requests still owned by audio.device were freed); with it every
      quit way passed, but the cause of that one reset is not proven.
- [x] **32 bit own screen: "Cannot open Mac screen"**: Intuition refuses SA_Depth 32 (OSERR_TOODEEP) on
      the ZZ9000/P96; fixed in a178603 (SA_Depth at most 24).
- [x] **Validate the AHI mode ID before opening it.** `sound ahi/CAFE0000` (a ZZ9000AX mode, no such card
      in the machine) made ahi.device load the ZZ9000AX driver: Guru naming the ZZ9000AX, machine blocked
      for 8 minutes until the alert was dismissed. Check the ID with AHI_GetAudioAttrsA (and fall back via
      AHI_BestAudioIDA) and, when the mode's hardware is absent, use Paula or no sound with a log line.
      "Choose audio mode..." must not offer such modes either.
      Cause: AHI has no "hardware present" attribute. zz9000ax.audio's LibInit only needs a ZZ9000, so its
      modes stay in the database (DEVS:AudioModes/ZZ9000AX is installed on the A4000); its
      AHIsub_AllocAudio then reads the AX strap (ZZ9000 register $F4 bit 0), finds none and calls
      DisplayAlert(RECOVERY_ALERT, "ZZ9000AX not detected"), which holds the machine until clicked
      (driver source: BlitterStudio/zz9000-drivers ahi/driver/zz9000ax-ahi.c).
      Fixed on `fix-small-024`: `ahi_mode_problem()` (ahipick.c) before AHI_AllocAudio: AHI_GetAudioAttrs
      must know the mode and open its driver; for `zz9000ax` the ZZ9000 must have the AX bit
      (`ahi_driver_hardware`, soundpref.h). A failing mode: log line, Paula, a requester once
      (`ENVARC:Amitosh_notes`, key `ahi-mode-<id>`). `sound ahi` without a usable default tries
      AHI_BestAudioID. The mode requester hides such modes (AHIR_FilterFunc); the mode line says "No hardware:".
      FS-UAE 040 (AHI 4.180, paula.audio, a stand-in zz9000ax.audio that counts AllocAudio calls and a
      ZZ9000AX mode file): cafe0002 refused before AllocAudio (0 calls), Paula, requester text once;
      unknown 12340000 refused; paula.audio 00020002 and `sound ahi` unchanged (AHI back-end, clean quit);
      the requester lists no ZZ9AX modes. **A4000 to do:** `sound ahi/CAFE0000` -> no alert, Paula, one
      requester; AmiGUS 0ACF0004 still AHI; "Choose audio mode..." without ZZ9000AX entries.
- [ ] **Presenter starves the Mac in a window.** At 800x600x16 the presenter takes ~61 % CPU (frame compare
      ~58 ms per frame, memory-bound on the TF4060); the Mac task (-1) gets Ticks ~30/s, half the irqs lost
      "task not scheduled". `directvideo true`: Ticks 57/s, presenter 32 %, Finder 19 s instead of 30-40 s.
      Consider directvideo as the default on RTG, or a cheaper dirty check (MMU-less: Mac-side QuickDraw
      dirty rects).
- [x] **68060 copyback requester at every GUI start.** The Mac ran fine with copyback on here; show it once,
      or only when a problem is seen.
      Origin: 6e8be7e (2026-12-06, settings/precheck), copied from ShapeShifter's "68060 under UAE without
      NOCOPYBACK" advice; no Amitosh failure with copyback was ever recorded. Fixed on `fix-small-024`: a
      note shown once (key `copyback-68060` in `ENVARC:Amitosh_notes`, written after the requester that
      showed it), softer text; the start-up log says `INIT 68060 data cache: copyback|write-through` every
      time. Host test only (precheck_amiga_test): FS-UAE here has no 68060.library, a 68060 guest does not
      boot. **A4000 to do:** first start shows the note, the second does not; log line present.
- [x] RoadshowCD (CD0:) is not listed on the "Amiga" volume.
      Not reproduced: in FS-UAE a CD through CDFileSystem (uaescsi.device, DOS type CD01) is listed,
      readable, and read-only ("disk is locked"). The root lists only DOS volumes whose handler runs; a CD0
      mounted from DEVS:DOSDrivers that nothing has touched since the boot has no handler and no volume
      (reproduced in FS-UAE with a second drive CD1). Likely the A4000 case (CD0 is its only DOSDrivers
      mount; AmigaShare/SMB0 was missing too), unproven. Fixed on `fix-small-024`: at start the handlers of
      idle CD file systems (DOS type `CD..`) are started once with a Lock, requesters off (FS-UAE: disc
      found 0 ms; empty drive: "no disc", no requester); other idle handlers (network) are left alone.
      The log now names the volumes and the idle file system devices whenever the list changes
      (`EXTFS volumes: ...; idle: ...`). **A4000 to do:** with a disc in CD0 it is listed; read the
      `EXTFS volumes` line to see what CD0 and SMB0 were (idle, not mounted, or another reason).
- [ ] Cosmetic: the Finder listed `c2.bin` twice in RAM Disk while the directory changed (index enumeration
      in extfs re-reads the directory, inherited from Basilisk).

## Debugging notes

- Serial trace: build with `ASMDEFS=-DAMITOSH_TRACE` and `-DAMITOSH_TRACE` in `OPT`; Amigo
  `unix.serial_port=TCP://127.0.0.1:2345`. Survives a frozen guest, very slow. `AMITOSH_QUITLOG` traces the exit
  path, `AMITOSH_VIDLOG` writes `Data:amitosh/vid.log`.
- Every fresh guest session loses the PrepareEmul reservation. Wait about 12 s after writing files on the guest
  before restarting it.
- A reboot at quit was seen only while amiagent walked the window list (`docs/TEST-RESULTS-2026-12-06.md`).

### Window refresh on the A4000 (win-024, 2026-12-14)

The tester reported windows rendering "super slow" in the 800x600x16 window. Measured on the A4000
(clean method: one snapshot per trial at a fixed delay; polling `region_hash` steals Zorro bandwidth and
CPU from the Mac and made every case look 3-5x slower):

| Build | Menu complete | Finder folder window complete |
|---|---|---|
| perf-024 (CPU-hog fix) | 0.3-0.6 s | 1.0-1.5 s |
| win-024 budget fix (c5c6416) | 0.3 s | - |
| + direct writes into the card | 0.2 s | 1.0-1.5 s (0/4 at 1.25 s) |
| + changed span only | 0.1-0.2 s | 1.0-1.25 s (4/4 at 1.25 s) |
| own 8-bit screen, for reference | 0.05-0.15 s | <= 0.5 s |
| own 15-bit screen, for reference | 0.09-0.6 s | 0.5-1.0 s |

- Profile: WritePixelArray of a 16-bit band (widened to ARGB by us, narrowed by Picasso96) cost 12.7 ms
  per 800x16 band; the direct write in the card's format about 3-4 ms.
- Busy budget 25/50/75/95 % makes no measurable difference any more.
- Correctness: window pixels against the Mac's own picture (`amitoshctl shot`) after idle, opening a
  folder, dragging a window, menus, and an Amiga Shell window covering part of ours: 0 differing pixels.
- Open: the remaining gap to an own screen when opening windows; a soft-sprite pointer on other RTG
  boards with the direct window path is untested (ZZ9000 has a hardware pointer); other boards untested.

#### Mac OS 8.0 and 8.1 (same day, same method, A4000)

| | Menu complete | Disk window complete |
|---|---|---|
| 8.0, 16-bit window, perf-024 | 0.6 s | 2.0 s |
| 8.0, 16-bit window, win-024 | 0.1-0.2 s | ~2.0 s |
| 8.0, own 8-bit screen | 0.1 s | 1.0 s |
| 8.1, 16-bit window, perf-024 | 0.6 s | 3-4 s |
| 8.1, 16-bit window, win-024 | 0.1-0.2 s | 2.0 s |
| 8.1, 8-bit window, win-024 | 0.1 s | <= 1.0 s |
| 8.1, own 8-bit screen | 0.1 s | 0.75 s |
| 8.1, own 15-bit screen | 0.1 s | 1.0-1.5 s |

- Pixels match the Mac's own picture on 8.0 and 8.1 (idle, after opening a window).
- Only the 16-bit window still costs extra when the Mac draws a lot. Profile (8.1, opening a folder):
  the presenter (IDCMP handler, priority 0) takes 31-38 % of the CPU, almost all of it comparing
  (2.1-2.5 ms per 800x16x2 band), and the Mac task (priority -1) is "ready, waiting for the CPU" 44 % of
  the time. refreshbusy 25: 1.5-2.0 s; 12: menus slower. Next ideas: run the presenter at the Mac's
  priority while it compares, or let QuickDraw hints (qdaccel) decide which bands to compare while busy.
- `amitoshctl shutmac` failed twice on 8.1 (own 8-bit screen, and the 8-bit window): once the Mac went to
  the "Starting Up" picture and hung (Ticks running, no idle calls) instead of shutting down; `quitemu`
  ended both cleanly. Not looked into yet.

## Mac OS 8.1 with `ether nat` on the A4000 (2026-12-14)

- **0.2.3 release (`Amitosh.060-rel023`), real hardware, Roadshow: works.** First real-hardware run of the
  built-in NAT. Fresh `MacOS81-Internet-HD.img`, window 800x600x8, 32 MB: boots to the Finder; Netscape 3.01
  loads frogfind.com, a FrogFind search ("amiga 4000") and the en.wikipedia Amiga 4000 article with its picture
  through FrogFind. No ERROR or NAT lines in the host log. Gabriel Knight starts (Sierra logo).
- **Regression: win024c (0.2.4 work) hangs at "Starting Up" with `ether nat`**, at the first extension icon.
  Same fresh image boots without `ether nat`. Mac PC loops at 0A040B84 (RAM), only IRQ EmulOps, no NAT/ether
  lines after `INIT EtherInit`. Lowering the NAT worker to priority -5 changes nothing, so not CPU starvation.
  Not yet bisected: perf024 / qdaccel / win024 commits since 0.2.3. Logs: scratch `hang-nat.log`, `hang-nat2.log`.
- The 8.1 image on the A4000 was thought damaged by the earlier failed shutmac (Finder "error type 10" at boot)
  and replaced from the private archive; the old copy is in `Data:Amitosh-Images/os81-damaged/`. **Wrong
  (2026-12-15):** the bomb was the stale instruction cache in `InstallExtFS()`, see the `audio-024` section; the
  image is probably fine.
