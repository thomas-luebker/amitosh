# Amitosh Control and the host channel

Two parts that work together but do not depend on each other:

* **The host channel** (`src/basilisk/AmigaOS/agent_amiga.cpp`, `include/agent.h`): one extended
  opcode that lets Mac code ask the Amiga side things. Pref `agent` (default **true**) switches the
  channel on or off; it is the layer amimcp/amiagent builds on.
* **Amitosh Control** (`tools/macagent/`): a classic 68k Mac application (APPL, creator `AMAG`)
  that runs under Amitosh, ShapeShifter and on real Macs. It is ordinary quality-of-life software
  and is never gated: with the agent off it still runs, the benchmark uses TickCount only and the
  views that need the host say "host agent off". It is a tabbed window (see "The window" below):
  *Info*, *Benchmark*, *Mount* (browses the Amiga and mounts and ejects disk images while the Mac runs, see
  "Mounting images while the Mac runs") and *Agent* (state of the host channel). More tabs go into the `views:`,
  `tabnames:` and `btntabs:` tables in `control.s`.

**What changed for 0.2.0** (release branch, not yet run on a guest as a whole): the Mac volume "Amiga" shows all
Amiga drives by default (pref `extfs *`, below; seen on FS-UAE 68040 and the Amigo guest on the `friendly-mount`
branch), and the Mount tab marks disk images `[I]`, lists them first and mounts on double-click or Return. Since
0.1.19 the host channel, like every EmulOp, is reached through silent F-line words on 68040+ (below); on
PiStorm/Emu68 this took the cost of one call from about 19 ms to about 5 us (measured by the tester).

**Status (2026-12-06, Amigo guest, 68060, Mac OS 8.0 booted from the CD image with 7.5.5 alongside):**
Amitosh Control was redesigned as a tabbed GUI (tab strip with real tab shapes, rounded push buttons with a pressed
state and a default-button ring, disabled buttons dimmed, bar charts, progress bar, window draggable by its title bar).
**Verified on screen on the guest** (screenshots of every tab at 560x400, and of the Info / Benchmark / Mount tabs in a
test build that pretends to be a 512x342 screen, i.e. a 500x292 window): Info, Benchmark (empty, running, finished: the
rate table with the 3 runs and the average, bar charts, progress bar, summary line), Mount (volume list, folder walk,
image selection, media list), Agent (host state, channel alive, last command, log ring updating live); tab switching by
mouse and by the keys `i b m a`; the **Eject button pressed state** and **Mount of `Games:amitosh8/test.img` (floppy)** and
**Eject from the Eject button** (`RESULT EJECT ok`); `MEDIA`, `MOUNT` and `EJECT` sent through the command file **while the
benchmark was running** (answered between the phases: `RESULT MEDIA count=0` 9 s into a run, `RESULT MOUNT ok` /
`RESULT MOUNTED` mid-run); `EJECT 2` through the command file; `INFO` / `AGENT` commands switching tabs; a **CD**
mount (`MOUNT RAM:test.iso cd`, an HFS floppy image used as a CD on a guest started with `nocdrom false`: CD icon on the
desktop, `kind=cd` row in the media list, `RESULT EJECT ok` from the row's Eject button; on a guest with `nocdrom true` it
answers `RESULT MOUNT error driver`, as it should). The old garbage after a run is gone: the window is repainted from scratch
after the graphics phases and when the run ends, update events are served between phases. During the three QuickDraw
phases (`rect`, `copybits`, `scroll`) the benchmark still paints test pictures over the window for a few seconds (that is
what it measures); they are cleaned up when the phase ends.
**Added later the same day (the tab was seen on the guest afterwards, see "Not verified"):** host functions 12 (log tail) and 13 (file paths) and
the Agent tab that uses them (host log lines, configured paths, 1.5 s refresh). `tests/agent_tail_test.c` and `test_control.py` pass,
the A5 world grew to 5 KB (`BELOW_A5` = $1400 in `build.py`), 68020/68040/68060 compile.
Built but **not** verified on screen: Option-click (forced) Eject, Mount R/W, the `fBsyErr` path, a hard disk image mount,
`QUIT` / `EXIT` arriving mid-run, a real 512x342 screen (only simulated with `-DTEST512=1`), Mac OS 7.5.5 as the frontmost
system, real hardware. Compiles for 68020/68040/68060; `test_build.py`, `test_benchparse.py`, `test_icons.py`,
`test_control.py` and `tests/mount_test.c` pass. Known oddity (host side, not Control): after an Eject the Finder leaves a
dimmed ghost icon of the volume on the desktop.

## The window

* **Size**: the main GDevice rect less the menu bar and a margin, at most 560x400 (the layout is made for 500x292, which is what a
  512x342 screen gives). The window can be dragged.
* **Tabs** (click, or keys `i` `b` `m` `a`; `r` or Return = run the benchmark / refresh the tab, except Return on the Mount tab with an image selected = Mount; `q` = quit the app). The command
  file verbs `INFO` and `AGENT` switch tabs, `RUNBENCH` starts the benchmark on its tab.
* **Info**: labelled rows - Mac CPU / FPU / System version / screen / window / free memory / largest block / benchmark buffers,
  then the host: agent on/off and protocol version, marker file found, Amiga CPU, Amiga free memory, timer used. Button: Refresh
  (asks the host again).
* **Benchmark**: one row per test with a bar (the average relative to the best test of the same unit: MB/s, kops/s, Mpix/s), the
  three runs, the average (bold) and the unit; a progress bar (finished steps of 3 x 11), a status line ("Running: run 2 of 3 - memcpy
  (47 s elapsed)" / "Finished: 3 runs in 148 s. Timer: ... Results: ..."), a summary line (alu, memcpy, rect, fwrite averages)
  and a `>` marker on the running test. The rates are computed on the Mac in 32-bit arithmetic from the same numbers that go to
  the log (`reps`, `us` or ticks, `size`): MB/s = reps x size / 1 MiB / s, kops/s = reps / ms, Mpix/s = reps x size / us. Button: Run
  benchmark (dimmed while running). The average is over all three runs (the first includes warm-up; `benchparse.py` still
  reports the median of runs 2..N). The log lines and the results file are unchanged.
* **Mount**: see below. Buttons Mount, Mount R/W, Eject (selected media row), Refresh, Prev, Next; every media row has its own Eject
  button (Option-click forces).
* **Agent**: host agent state, marker file, the **configured** command and log file paths (host function 13; the last 56
  characters when a path is longer; the defaults `RAM:Amitosh-Mac.cmd` / `.log` are shown only when the host does not answer
  function 13), the command channel ("alive" = the host answers the poll, with the number of commands that reached this app), the
  last command, and **the last 10 lines of the host log, newest last** (host function 12: exactly what is in `RAM:Amitosh-Mac.log`,
  with the `[ssss.mmm]` stamp, cut at 79 characters: BENCH lines, `CMD ...`, `MOUNT: ...`, `PING` and the host's own
  `RESULT MOUNT / MOUNTED / MEDIA / EJECT / EJECTED` lines). The heading carries the number of bytes the host has written to the
  log file. While the tab is visible the tail is fetched every 1.5 s and the tab is repainted when a new line arrived. When the
  host cannot answer function 12 (an older Amitosh, or agent off) the tab falls back to the Mac-only ring of the last 10 lines this
  program logged itself (heading says so). `MOUNT`, `EJECT` and `MEDIA` never reach the app (the host executes them), so they do
  not count as commands here. Buttons: Refresh (also asks for the paths again), Ping host (writes `PING from Amitosh Control,
  tick N` to the Amiga log).
* **Commands while the benchmark runs**: between two phases (every 2-8 s) the program calls the host poll (so `QUIT`, `EXIT`,
  `MOUNT`, `EJECT`, `MEDIA` work) and drains the event queue (update events repaint the window, clicks and keys work, so the
  tabs can be browsed during a run; `RUNBENCH` / Run benchmark during a run only show the tab). Not polled inside a phase.

## The Mac volume "Amiga": all drives (pref `extfs *`)

Since 0.2.0 the default of pref `extfs` is `*` ("All Amiga drives" in both settings windows and the assistant). The root
of the Mac volume "Amiga" is then virtual (`extfs_amiga.cpp`, logic in `vroot.h`, tests in `tests/vroot_test.c`):

* every volume in the DOS list whose handler runs is a folder (`Work`, `RAM Disk`, an inserted CD ...). Drives without a
  disk have no volume there, so nothing waits for an empty floppy or CD drive, and paths are touched with requesters
  suppressed. The list is read again at most every half second and the root's modification date moves when it changes;
  the Finder (8.0 in FS-UAE) still shows a new or renamed drive only after the window is closed and opened again.
* a CD drive mounted from `DEVS:DOSDrivers` whose handler nobody has started yet (no `Info`, no access to `CD0:`
  since the boot) has no volume either, though a disc is in it. At the start Amitosh starts the handlers of such CD
  file systems once (DOS type `CD..`: `CD01` of CDFileSystem, `CDFS`, ...; a `Lock` on `CD0:` with requesters off,
  as `Info` would), so the CD is listed. CDs are read-only: the Finder says the disk is locked. Other idle handlers
  (a network share could wait for its server) are left alone. The log names the volumes and the idle file system
  devices whenever the list changes (`EXTFS volumes: ...; idle: SMB0:(...)`).
* names are made HFS-safe: at most 31 characters, no control characters, a leading `.` becomes `_`; equal names
  (two floppies called `Empty`) get ` 2`, ` 3`, ... and are then reached through their device (`DF1:`), not the volume name.
* the entries of the `Shared` drawer next to Amitosh (`PROGDIR:Shared`, or `PROGDIR:/Shared` for a CPU build) are listed
  in the root as well: `Amitosh Control`, the agent's marker files, the root's `.finf` / `.rsrc` helpers. Anything the
  Mac creates in the root goes there. The volumes cannot be deleted or renamed from the Mac.
* moving a file from one drive's folder to another (one Mac volume, two Amiga volumes) is a copy plus delete of the file
  and its helpers; folders cannot be moved across drives that way (the Finder reports the error).

Any other value (`WORK:`, `Work:Amitosh/Shared`, saved by older versions) shares that one drawer as before.

## Building the application into a shared drawer

```
python3 tools/macagent/build.py <drawer>        # the drawer Amitosh shares as the Mac volume (pref extfs)
python3 tools/macagent/test_build.py            # parses the generated resource fork back
python3 tools/macagent/test_icons.py            # icon art, BNDL/FREF/icon resources, resource map
python3 tools/macagent/test_benchparse.py
python3 tools/macagent/test_control.py          # source checks of control.s (variables, log format, polling, tabs/buttons)
```

`build.py` needs `vasmm68k_mot` (`~/opt/amiga/bin`, or set `VASM`) and creates what extfs presents
as one real application (`.rsrc` / `.finf` helper files, see `extfs_amiga.cpp`):

| File | Content |
|---|---|
| `<drawer>/Amitosh Control` | empty data fork |
| `<drawer>/.rsrc/Amitosh Control` | resource fork: `CODE 0` (A5 world: above 40, below 4096, one jump table entry), `CODE 1` (the program), `SIZE -1` (10 MB preferred, 2 MB minimum, 32-bit clean), `vers 1` |
| `<drawer>/.finf/Amitosh Control` | 16-byte FInfo: `APPL` `AMAG`, flags 0x2100 (has-been-inited + has-bundle), location (-1,-1) |

## Icon

The resource fork also carries what a classic Finder needs for an application icon: the signature
resource `AMAG` 0 (Pascal string `Amitosh Control 0.1`), `BNDL` 128 (signature `AMAG`, `ICN#` local 0
-> ID 128, `FREF` local 0 -> ID 128), `FREF` 128 (`APPL`, local icon 0) and the icon family 128:
`ICN#`/`icl4`/`icl8` (32x32) and `ics#`/`ics4`/`ics8` (16x16). The `.finf` flags carry the bundle bit
(`kHasBundle` 0x2000); `extfs_amiga.cpp` `get_finfo` copies the 16 bytes verbatim, so the bit survives.

The art is a compact Mac (beige case, dark screen) with a red/white Boing ball (darker shaded side)
and a green heartbeat line, drawn as hand-placed pixels in `mkicons.py` (`ART32`/`ART16`, one character
per pixel, exact Mac system 4-bit and 8-bit palettes; the `ICN#` mask is the full silhouette).
`python3 tools/macagent/mkicons.py [dir]` writes preview PNGs (default `/tmp/macicons/`, `sheet.png`
shows every size). `python3 tools/macagent/test_icons.py` parses the fork back (BNDL/FREF/ICN# ids,
byte lengths 256/512/1024/64/128/256, mask = silhouette, resource map).

The Finder caches icons in its Desktop file: after replacing an existing build, rebuild the desktop
(hold Cmd+Option at start-up) or the old generic icon may stay. Verified on the host only (parsing),
not yet on a running guest.

## What the benchmark does (built like amimcp's amibench)

* **Self-calibrating**: each phase starts with a small repetition count and quadruples it until the
  phase runs at least 2 s (host microsecond clock when the host answers, else 120 ticks of
  TickCount). The final count is kept, so later runs normally need one try.
* **Buffers larger than any cache**: two 4 MB buffers (cleared `NewPtr`), halved while the free
  heap (`MaxBlock`) is too small; the size actually used is printed (`bufsz=`).
* **Phases**: `alu` (dependency chain: add, sub, mulu.w, shifts, divu.w, eor, ror), `fpu` (fmul,
  fdiv, fadd, fsub dependent chain; skipped when Gestalt `'fpu '` says no), `memcpy`, `memset`,
  `read` (MOVE.L loops, add chain), QuickDraw `rect` (PaintRect+FillRect 200x200), `copybits`
  (256x128 inside the window; until 0.2.4 a 256x256 copy whose destination lay outside the window), `scroll` (ScrollRect 400x300), `text` (DrawString), File Manager `fwrite` / `fread`
  (4 MB file in 64 KB blocks on the boot volume, falling back to the default volume; creates and
  deletes `Amitosh Control Temp`; the Mac file cache may serve reads).
* **No rate maths on the Mac.** It only prints raw numbers. The whole suite runs **3 times** in one
  launch; `benchparse.py` discards run 1 and reports the median.
* Starts with the Run benchmark button (key `r` or Return on the Benchmark tab) or the `RUNBENCH` command and ends with `BENCH done`. Keys: `i` `b` `m` `a` tabs, `r` run / refresh, `q` quit.

### Output format (window, log, results file)

```
BENCH run=1
BENCH info bufsz=4194304 host=1 fpu=0 runs=3
BENCH hostinfo ver=1 cpu=60 fastkb=... chipkb=...
BENCH alu reps=1048576 ticks=214 us=3567000 size=0
BENCH memcpy reps=64 ticks=130 us=2160000 size=4194304
BENCH fpu skipped reason=nofpu
BENCH hostcounters frames=... idle=... irqs=...
BENCH done
```

`us=` is only present when the host clock answers (low 32 bits of the difference); `size` is the
working set per rep (bytes; pixels for `rect`/`copybits`/`scroll`; 0 where it means nothing). Skip reasons:
`nofpu`, `nomem`, `nofile`, `ioerror`. A `BENCH fileerr create|open err=-N` line explains a failed temp file.
The window shows a rate table instead of the lines (see "The window"). All
lines go to the host log, and the program writes the complete text (all runs, CR line ends) to
`Amitosh Control Results.txt` next to itself, i.e. into the shared drawer.

`python3 tools/macagent/benchparse.py <log | Results.txt | transcribed lines>` prints MB/s, iter/s,
ops/s per phase (median of runs 2..N; `--json` for tools). 1 MB = 1048576 bytes; the tick fallback
uses 60.15 Hz. One `rect` rep is two operations, one `fpu` rep is one 4-flop chain step.

## Host channel protocol

Mac code executes the illegal opcode **`$7139`** (`M68K_EMUL_OP_AGENT` = `$7100` + 0x39, see
`emul_op.h`), function code in d0. Unknown codes return `d0 = $FFFFFFFF`. With pref `agent false`
the opcode answers `$FFFFFFFF` to everything (hello included) and the marker below is not written.
On 68040+ the host rewrites the loaded `$7139` to the silent F-line form `$FE79` after its first
use (`emulop_code.h`, for Emu68); the agent itself keeps `$7139`, which every Amitosh version accepts.
Pref `oldemulops true` keeps the `$71xx` words everywhere (for comparison only: on Emu68 every one of them makes
Emu68 print a register dump, about 19 ms per call in the tester's 0.1.19 log, against 5 us for the F-line form).

| d0 | Function | In | Out |
|---|---|---|---|
| 0 | hello / info | | d0 `'AMIT'`, d1 version (2), d2 host CPU (20/30/40/60), d3 free Fast KB, d4 free Chip KB |
| 1 | log line | a0 = NUL-terminated string in Mac memory | d0 = 0 |
| 2 | high-resolution time | | d0 = microseconds high, d1 = low (E-clock, since start of the emulation) |
| 3 | host counters | | d0 presenter frames, d1 `idle_wait` calls, d2 interrupts delivered (since start) |
| 4 | poll command | a0 = buffer, d1 = size | d0 = length of the next command line (0 = none); the line is consumed |
| 5 | quit emulator | | sets the clean-quit request (same path as Ctrl-C and `runsecs`), d0 = 0 |
| 6 | list directory | a0 = Amiga path (C string; `""` = the online volumes and devices), a1 = buffer, d1 = size, d2 = first entry | d0 = records written (or negative error), d1 = entries in all. Records of 36 bytes: type (1 = dir, 2 = file, 3 = volume/device, +`$80` when the name was cut), size (4, big endian, bytes, 0 for dirs), name (31 bytes, NUL padded, at most 30 characters). Sorted: volumes, folders, files, each case-insensitive. Reads at most 1024 entries |
| 7 | mount | a0 = path, d1 = kind (0 auto, 1 floppy, 2 CD, 3 hard disk), d2 = flags (bit 0 read-only, bit 1 write) | d0 = handle (> 0) or a negative error code |
| 8 | unmount / eject | d1 = handle, d2 = flags (bit 2 = force) | d0 = 0 or a negative error code |
| 9 | list mounted media | a0 = buffer, d1 = size | d0 = records written, d1 = media in all. Records of 168 bytes: handle (1), kind (1), read-only (1), state (1: 0 waiting for the Mac, 1 the Mac shows a volume, 2 no volume appeared), Mac drive number (2), volume reference number (2, valid in state 1), path (128, C string; the tail when longer), volume name (32, C string) |
| 10 | last error text | a0 = buffer, d1 = size | d0 = length; C string written (the text of the last failed call of 6..11) |
| 11 | path of an entry | a0 = directory path, a1 = buffer (>= 256), d1 = size, d2 = entry index of the listing of function 6 (`$FFFFFFFF` = the parent) | d0 = length of the full path written (C string). Needed because names are cut at 30 characters in the records and because the parent of `Work:a` is `Work:` and of `Work:` the volume list |
| 12 | log tail | a0 = buffer, d1 = size, d2 = max lines | d0 = n = lines written (at most 10, at most size / 80, at most the lines held), d1 = bytes written to the log file so far, d2 = lines logged since the start (a counter that changes whenever a line arrives). n records of **80 bytes** at a0, oldest first, newest last: a C string of at most 79 characters, NUL padded. The text is the line as written to the file, `[ssss.mmm] text` without the line end, control characters as spaces. The host keeps the last 16 lines in memory (`log_text`), so no file is read; the ring also runs when the log file could not be opened or has reached its 256 KB limit. Repeat folding is the same as in the file (`(previous line repeated N times)`) |
| 13 | file paths | a0 = buffer, d1 = size (<= 256), d2 = which (0 = log file, pref `maclog`; 1 = command file, pref `maccmd`) | d0 = full length of the path; C string at a0, the **last** size-1 characters when it does not fit. Another d2: `$FFFFFFFF` |
| 14 | next request for AmitoshAgent | a0 = buffer, d1 = size | d0 = length (`id TAB VERB TAB args`), 0 none, -2 switched off |
| 15 | reply data | a0 = bytes, d1 = length, d2 = request id | d0 = 0 or -1 (32 KB per request, then `truncated=1`) |
| 16 | request finished | a0 = `OK ...` / `ERR code text`, d2 = id | d0 = 0 or -1 |
| 17 | read the Amiga file of a PUT | a1 = buffer, d1 = length, d2 = id, d3 = fork (0 data, 1 resource, 2 Finder info), d4 = offset | d0 = bytes, negative error |
| 18 | write the Amiga file of a GET | a0 = bytes, d1, d2, d3, d4 as above (offset 0 creates) | d0 = bytes, negative error |
| 19 | remote control switch | d1 = 0 off, 1 on, 2 ask | d0 = state, -2 = pref `remote` is off |
| 20 | task time (0.2.1, not for applications) | | d0 = 0. Called by the host's own Notification Manager response procedure (`TaskTimeNM`, rom_patches.cpp) so that drag and drop can mount images at Mac task time; works with pref `agent` off. See "Drag and drop" below |
| 21 | Send report (0.2.2) | | d0 = 0. Only sets a flag: the presenter process starts report.c's worker, which writes `SYS:Amitosh-Report.lha` and shows where it is in an Amiga requester. Amitosh Control's "Send report" button (Info tab, key `s`) |

Mac code never names an Amiga path in 15..18: it only holds the id of a transfer that the Amiga side asked for.

Error codes (negative d0; the names appear in `RESULT` lines): -1 `notfound` (path missing, not a file or cannot
be opened as an image), -2 `kind`, -3 `busy` (the Mac says the volume is in use), -4 `already` (that image is
mounted), -5 `full` (16 images at most), -6 `nomem`, -7 `macerror`, -8 `arg`, -9 `nohandle`, -10 `driver` (the
Mac disk drivers are not up yet or ran out of memory). Function 10 gives the text.

Only d0..d4 are changed (d0..d2 by the functions above). Pure parts of 12 and 13 (`lt_push`, `lt_fetch`, `lt_text_tail` in
`mountcmd.cpp`) are covered by `tests/agent_tail_test.c`, fed with the real `RESULT` formats. The 68k code must not execute the opcode unless the marker is present.

### Drag and drop and the clipboard (0.2.1, untested)

Not part of Amitosh Control, but they write to the same Mac log, so they show up in the Agent tab:

* **Drag and drop** (pref `appdrop`, default on; `appdrop_amiga.cpp`): icons dropped from Workbench on the Mac
  window (window mode only: Workbench takes drops on its own screen only). A Mac disk or CD image
  (`drop_classify` in mountcmd.cpp: `.iso .toast .cdr .cue .hfv .hfs .dc42 .diskcopy .dmg` always; `.img .dsk
  .hdf ...` or no extension only with a Mac signature; `.bin` only with raw CD sectors) is mounted read-only where
  it is, as with function 7, and answered with the usual `RESULT MOUNT` line. Anything else is copied by the
  process "Amitosh drop" into the drop folder (pref `dropdir`; default `Dropped` in the shared drawer, which the Mac
  sees as the folder "Dropped" on the volume "Amiga"); a drawer only up to 2000 entries, 64 MB and 16 levels
  (else refused), icons (`.info`) left out, names cut to 31 characters. Lines start with `DROP:`. The window title
  shows what happens. Mounting needs the Mac Memory Manager, which the 60 Hz interrupt must not use, so the
  interrupt installs a notification record that asks for nothing visible (`NMInstall` is allowed at interrupt
  time); its response procedure runs at task time and calls function 20.
* **Clipboard** (pref `clipboard`, default on; `clip_amiga.cpp`, pure parts `cliptext.h`): Mac `TEXT` <->
  clipboard.device unit 0 FTXT, Mac Roman <-> ISO-8859-1 (pref `noclipconversion` keeps the characters), CR <-> LF,
  256 KB at most. Logged in the host log as `CLIP ...` lines only.

### The host marker (a file, not memory)

Executing `$7139` on a Mac that is not Amitosh raises an illegal-instruction exception, so the
application first tries to open the file **`Amitosh Host Agent`** in its own folder (the shared
drawer) and only continues when it exists. Amitosh creates it from `agent_init()` when `agent` is
on, deletes it when the pref is off and at quit. A first version kept a long in Mac low memory
(`$0BF0`); that **corrupted the Mac OS 8 boot** (hard hang on the guest, 2026-12-06), so the marker
now lives outside Mac memory. If the app is started from somewhere else the marker is simply not
found and it reports "host agent off".

### Files (the hook for amimcp / amiagent)

| Pref | Default | Meaning |
|---|---|---|
| `agent` | `true` | host channel on/off (also `struct settings.agent` in the setup plumbing) |
| `maclog` | `RAM:Amitosh-Mac.log` | log file, created when the Mac writes the first line; one line `[ssss.mmm] text` per call, flushed every line (plain dos.library handle, no buffering). In a `AMITOSH_VIDLOG` build each line is echoed through `kvlog` as `MAC: ...` |
| `maccmd` | `RAM:Amitosh-Mac.cmd` | command file the Mac app polls (about every 30 ticks) |

How amiagent/amimcp uses them: read Mac state by fetching `maclog` (e.g. `tail`), or the benchmark
results from the shared drawer; send commands by appending a line to the command file
(`echo "RUNBENCH" >> RAM:Amitosh-Mac.cmd`). Commands understood by Amitosh Control: `RUNBENCH`, `INFO`,
`AGENT` (show that tab), `EXIT` (leave the app), `QUIT` (host function 5: quit the emulator). `MOUNT`, `EJECT` and `MEDIA` are executed by
the host itself while it hands out the next command (see below); like all commands they are only picked up while
Amitosh Control is running, because the Mac application does the polling (also during a benchmark run, between its phases). The host reads at most 4 KB, hands out the
first non-empty line and rewrites the rest; a line appended in the same instant may be lost. This is an
Amiga-side convention only; amiagent itself does not know these files yet.

## Mounting images while the Mac runs

ShapeShifter 3.26 can swap images at run time; here it is scriptable and reports back. Images can come from
anything AmigaDOS can open: local disks, USB, a network share (SMB, NFS, ...), `RAM:`.

### How it works

* **Floppy, CD and hard disk image** each become a drive of their own in the matching emulated driver
  (`.Sony` / `.AppleCD` / `.Disk`): `SonyAttach`, `CDROMAttach`, `DiskAttach` (`sony.cpp`, `cdrom.cpp`, `disk.cpp`) add a
  drive queue element (`AddDrive`), flag the disk for mounting and the driver's 1 Hz interrupt posts the disk-inserted
  event within a second; Mac OS mounts the volume the same way as for a real disk. Image layouts (iso, Toast, bin/cue,
  DiskCopy 4.2, partition maps) are the ones `imagefmt` / `cdimage` / `Sys_open` already handle.
* After an eject the drive stays in the drive queue (the Mac cannot be made to forget a drive) and is reused by the next
  image of the same kind, so the number of drives only grows to the largest number mounted at once.
* **Kind `auto`** (`mnt_pick_kind`): `.iso .cue .toast .cdr .bin` = CD; `.hfv .hdf .hda .dmg` = hard disk; otherwise the
  content decides (`imgfmt_detect`: CD sector layouts = CD, DiskCopy 4.2 = floppy), then the size (400K / 720K / 800K /
  1.44M = floppy), everything else = hard disk image.
* **Read-only unless asked**: CDs are always read-only. A floppy or hard disk image is writable only when the write flag
  is given explicitly (`rw`, "Mount R/W") and read-only is not. Hard disk images are announced like removable disks
  (so that they can be ejected again); this is the one difference to a disk from the preferences.
* **Eject is polite.** The host calls the Mac's own `PBEject` (trap `$A017`) for the volume. That unmounts it, flushes it and
  ejects the drive through the driver, which takes the disk offline; only then is the image closed. When the Mac answers
  `fBsyErr` (-47, files open) the result is `busy` and nothing changes. With `force` (command word `force`, flag bit 2,
  Option-click in the Mount view) the drive is taken offline anyway: the guest's volume is left behind and files open
  on it get errors, so use it only for a hung guest. Any other Mac error is reported as `macerror`.
* **The guest ejecting by itself** (Finder, Special > Eject Disk, dragging to the trash) is noticed: the image is
  closed and `RESULT EJECTED handle=N by=guest` is logged.
* **Confirmation of what the guest sees.** Every poll the host looks for a volume control block (`VCBQHdr`, `$356`)
  with the drive number of each image; when it appears `RESULT MOUNTED` carries its name and volume reference
  number, and `MEDIA` / function 9 show it. If none appears within 20 s the state becomes `unconfirmed` (see below).
* Hard disks: `AddDrive` plus a disk-inserted event is what Mac OS does for removable SCSI media, so this should
  work without a restart on System 7 and later. **That has not been tried.** If a Mac OS version ignores a new
  drive the state stays `unconfirmed` and the result says so; it is not reported as mounted. A volume that is not
  HFS (or a partition map without an HFS partition) also ends as `unconfirmed`; a disk-inserted event with an
  error is shown in the Mount view's status line and logged as `MACERR diskEvent ...`.

### Command file verbs

Append a line to `RAM:Amitosh-Mac.cmd`; the answer is one or more `RESULT` lines in the Mac log
(`RAM:Amitosh-Mac.log`, each prefixed `[ssss.mmm]`), so an Amiga script can wait for them. Paths with spaces may be in
double quotes; without quotes the option words at the end are peeled off.

| Line | Meaning |
|---|---|
| `MOUNT <path> [floppy\|cd\|hd\|auto] [ro\|rw]` | mount an image (default `auto`, `ro`) |
| `EJECT <handle\|path> [force]` | eject by handle (from `MOUNT` / `MEDIA`) or by the image path |
| `MEDIA` | list what is mounted |

```
RESULT MOUNT ok handle=3 kind=cd ro=1 mac=drive 9 path=Share:Mac/Disc 4.iso
RESULT MOUNTED handle=3 vol="Mac Software" vref=-5 drive=9              (later: the Mac shows the volume)
RESULT MOUNT unconfirmed handle=3 mac=drive 9 (no volume appeared after 20 s: ...)
RESULT MOUNT error busy|notfound|kind|already|full|nomem|driver|arg (text) path=...
RESULT MEDIA count=1
RESULT MEDIA handle=3 kind=cd ro=1 state=mounted mac=drive 9 vref=-5 vol="Mac Software" path=Share:Mac/Disc 4.iso
RESULT EJECT ok handle=3                    (forced=1 appended after a forced eject)
RESULT EJECT error busy (the Mac says the volume is in use ...) path=...
RESULT EJECTED handle=3 by=guest path=...   (the guest ejected it itself)
```

`mac=pending` replaces `mac=drive N` while the driver has not given the image a drive number. The Mount view logs
the same `RESULT` lines for its own clicks, so a script sees both. Typical use from amiagent: `echo "MOUNT
Share:Mac/Disc4.iso cd" >> RAM:Amitosh-Mac.cmd`, then poll the log for `RESULT MOUNT` and `RESULT MOUNTED` with that
path (`MOUNT ok` comes at once, `MOUNTED` once the Finder has the volume).

### The Mount tab (key `m`)

A list of the Amiga: volumes and devices first, click a volume or folder to enter, `[..] parent` to go back (long
folders: Prev / Next, "1-8 of n" beside them). Files that look like disk images (extension `.iso .toast .cdr .cue .bin
.img .image .dsk .disk .hfv .hfs .hda .hdf .dmg .dc42 .diskcopy .smi`, or a floppy size; flag `$40` in the record of
function 6, `mnt_is_image`) are marked `[I]` and listed before the other files (0.2.0). Click an image file to select it;
a **double-click** (within the Mac's double-click time) or **Return** with an image selected mounts it like the Mount button.
With nothing selected the status line says what to do: in the volume list that the drives are folders of the Mac volume
"Amiga" already (pref `extfs *`), inside a drive "Select a disk image ([I]: .iso .img .hfv .dsk ...) and click Mount,
or double-click it". **Mount** (kind auto, read-only), **Mount R/W** (explicit write
access, floppy and hard disk images), **Eject** (the selected row of the media list) and Refresh. Below, the media list
from function 9 (handle, kind, ro/rw, volume name or state, path tail) with an Eject button per row; Option-click forces. Buttons that cannot work (no selection, no medium) are dimmed.
The last error text (function 10) is on the status line. The list refreshes every 1.5 s, so a volume appearing or the
guest ejecting shows up by itself. Without the host (`agent` off or not under Amitosh) the view only says "host agent
off" and never executes the opcode. Everything that walks the Amiga (listing, size probing) suppresses AmigaDOS
requesters, so a missing volume gives an error instead of a "please insert" window behind the Mac screen.

### Safety rules

* Nothing is mounted read/write unless asked; CDs never are. Hard disk images writable only with `rw` / bit 1.
* One image mounted twice is refused (`already`); 16 images at most.
* `EJECT` asks the Mac first; `force` is the only way past a busy volume.
* Listing walks at most 1024 entries; the emulator waits while an Amiga call runs, so a slow network share can stall the
  Mac for the duration of a directory read (function 6 and 11 read the directory again each time).
* The commands only run while Amitosh Control polls (its main loop, and between the benchmark phases during a run).

### Demo workflow: a Mac software CD from an Amiga network share, no restart

1. Mac booted under Amitosh with the shared drawer containing *Amitosh Control* (`python3 tools/macagent/build.py <drawer>`), `agent` on (default).
2. Start Amitosh Control in the Mac, press `m`.
3. Click the share's volume, open the folders, click `Mac Software Collection.iso`, click **Mount**.
4. Status: "Mounted, handle 1"; within a second or two the CD icon appears on the Mac desktop and the media list row changes from "waiting for the Mac" to the volume name. Open it in the Finder.
5. When done, close its windows and click the row's **Eject** (or drag the icon to the trash: the image is released by itself). Mount the next disc the same way. No restart.
6. Amiga side, same thing without touching the Mac: `echo "MOUNT Share:Mac/Disc2.iso cd" >> RAM:Amitosh-Mac.cmd`, read `RESULT MOUNT` / `RESULT MOUNTED` from `RAM:Amitosh-Mac.log`, later `echo "EJECT 2" >> RAM:Amitosh-Mac.cmd`.

## Remote control

For troubleshooting (by a person or an AI driving amiagent): look at the Mac, operate it and collect facts without
touching it. Everything is a one-line request and a reply file, never interactive.

### What is switched on by what

| Setting | Effect |
|---|---|
| pref `agent false` | everything off: no host channel, no marker, no command file is read. Mac software can turn nothing on |
| pref `agent true` (default), `remote false` (default) | only `STATUS`, `DIAG` and `REPORT` are answered (the user's own diagnostic report) |
| pref `remote true` | all verbs below. The "Remote: On/Off" button on Amitosh Control's Agent tab can pause them (stored as the file `Amitosh Agent Off` in the shared drawer); it is greyed out when `remote` is off |

Add `remote true` to the preferences file; there is no settings-window checkbox yet. AmitoshAgent is a separate,
optional application (below). Host verbs need no software in the Mac.

### Protocol

Append nothing to the Mac command file: remote control has its own. Write a temp file and rename it to
`RAM:Amitosh-Host.cmd` (pref `hostcmd`); each line is `<id> VERB [args]`, arguments with blanks in double quotes
(no escape for `"`). The answer to each line is the file `RAM:Amitosh-Reply.<id>` (pref `hostreply`), which appears
complete: first line `OK [key=value...]` or `ERR <code> <text>`, then data lines (tab separated). Delete it after
reading. Amiga paths are Latin-1, Mac names and Mac data Mac Roman.

Error codes: `args`, `unknown`, `remote_off`, `switched_off`, `io`, `notfound`, `exists`, `busy`, `locked`,
`diskfull`, `macerr`, `nomac` (not started), `noagent` (AmitoshAgent not polling), `timeout` (30 s without progress
from the Mac), `disabled_item`.

Host verbs (executed by a process of their own, also while the Mac boots or hangs):

| Verb | Does |
|---|---|
| `STATUS` | `key=value`: Mac started, ticks and interrupts per second (0 = hung), System version, current application, last system error, ROM, screen, memory, remote and agent state |
| `REPORT` | Send report, as the settings-window button: `SYS:Amitosh-Report.lha` (drawer `SYS:Amitosh-Report` without LhA) with `README.txt`, `machine.txt`, the host logs, the Mac log, `Amitosh.crash`, `Amitosh-Freeze.txt`, the prefs. Reply `OK` and the text the user would see. No ROM, no disk images, no PRAM |
| `DIAG <drawer>` | writes `screenshot.png`, `info.txt`, `prefs.txt`, `mac.log`, `host.log` (missing when logging is off, `ENV:Amitosh-NoLog`), `ui.txt`, `report.txt`; with AmitoshAgent answering also `sysinfo.txt`, `processes.txt`, `volumes.txt`. No ROM, no disk images (paths of them appear in `prefs.txt`) |
| `SHOT <file>` | the Mac screen as PNG (all depths) |
| `MOVE x y`, `CLICK x y [button] [count]`, `DRAG x1 y1 x2 y2`, `BUTTON n 0\|1` | mouse. The reply carries `ticks=N`: 0 means the Mac is not processing input |
| `KEY cmd+shift+3`, `KEYDOWN k`, `KEYUP k`, `TEXT "..."` | keyboard. `TEXT` assumes a US layout in the Mac (use `TYPE` otherwise). The Mac layout follows the Amiga keymap (pref `keylayout`), so on an Amiga with a German keymap `TEXT` types y for z |
| `UI [app]` | windows, controls (buttons, check boxes, scroll bars) and menus of an application |
| `UICLICK window control [app]` | click a control by title (substring match; `""` = any window) |
| `MENU menu item [app]` | by command key when the item has one, else pulls the menu down and moves until the menu definition reports that item |
| `QUITEMU` | quit the emulator |
| `SHUTMAC` | ask the Mac for Special > Shut Down (applications ask about unsaved documents); the emulator quits when the Mac is off, as with "Shut down Mac" in the quit requester |

`UI` reads the Mac's own structures in the 60 Hz interrupt or idle hook, in the context of whichever application is
current then (`app` waits for that one by name). When none becomes current within 2 s (hang) memory is read as it
stands and the reply says `synced=0`. Limits: dialog items that are not controls (static text, edit fields), floating
palettes of other layers and submenus are not covered.

AmitoshAgent verbs: `SYSINFO`, `PS`, `LAUNCH path`, `QUITAPP name` (sends the quit Apple event; the application may
still ask to save), `FRONT name`, `VOLUMES`, `LS path`, `MKDIR path`, `DELETE path` (file or empty folder), `COPY from
to`, `TYPE text`, `GET macpath amigapath`, `PUT amigapath macpath [force]`. Mac paths are HFS paths
(`Macintosh HD:Folder:File`). `GET`/`PUT` carry both forks and the Finder info, stored on the Amiga the way the shared
drawer does it (`.rsrc/` and `.finf/` beside the file). `COPY` and `PUT` never overwrite without `force` (`COPY` has
none: delete first).

From the other computer: `tools/amitoshctl/amitoshctl.py --json rstatus | diag --out folder | shot --out mac.png |
click 100 200 | ui | ps | get ...` (`--help` lists all). On the Amiga: `rx amitosh-ctl.rexx REMOTE DIAG RAM:Diag`.

### AmitoshAgent (optional, separate)

A faceless 68k application (`APPL` `AMRA`), no INIT, no patches. Built and shipped separately from the package
(`python3 tools/macagent/macbuild.py <folder>`; `scripts/package.sh` makes `dist/AmitoshAgent-<ver>.lha`). Not
installed and not started unless the user does it. It waits 5 s, looks for the host marker on the volumes (idle
without it), then polls three times a second; it quits on the quit Apple event (Shut Down, Restart).

## Installing the tools on a Mac disk

For people who want the tools inside an existing Mac disk image. It is done by the running Mac (nothing writes HFS
from the Amiga side), and only on a click:

1. Boot the Mac from that image, with the shared drawer holding *Amitosh Control* (and, if wanted, the drawer
   *AmitoshAgent* from the separate archive). Start Amitosh Control from the shared volume.
2. Info tab: **Install Control** copies it to the boot disk's `System Folder:Apple Menu Items` (appears in the Apple
   menu at once). **Remove Control** takes it out again.
3. Agent tab, only if wanted: **Install Agent** copies AmitoshAgent to `System Folder:Startup Items`; it starts at the
   next restart. **Remove Agent** asks a running agent to quit and deletes it.

The folders are found with `FindFolder`, so localized systems work. Both forks and the Finder info are copied. An
existing copy is only replaced after a second click (Install and Remove need System 7), a file of another application with that name never. The window
title shows the result ("Installed in ...", "write protected", "disk is full"); a failed copy leaves the old one.
**Mac OS 7.5.5:** the same two folders and buttons; the Apple Menu Items folder needs the Apple Menu Options /
System 7 Apple menu (standard). Holding Shift at start-up skips Startup Items (and extensions). The Control copy in
the Apple menu cannot remove itself: use the one in the shared volume.

**The marker and the opcode.** Control and AmitoshAgent execute the host opcode only when the marker file is on the
volume Control was started from (as before) or in the root of one of Amitosh's own shared volumes (FSID `ba`), never
because a copy of the file lies on another disk. Control's start-up runs no C code; `mac/setup.c` runs only on a click
of Install, Remove or the Remote switch. Control is high level event aware (needed to send the quit event to the agent)
and quits on the quit Apple event itself.

**Review (2026-12-07):** trap numbers, selectors, stack order and parameter block offsets in `mac/traps.s` and
`mac/macos.c` were compared with the Multiversal Interfaces definitions (autc04/multiversal) and `extfs_defs.h`.
That is a reading, not a run. Open point: `build.py code0()` writes jump table offset 4; if that counts from behind the
segment header, Control skips its first instruction (`pea -4(a5)` before `InitGraf`). Control has run on the guest, so
it was left alone; the agent's loader starts with two `nop`s and works either way.

**Status (2026-12-07):** built (68020/040/060) and host-tested (`tests/hostctl_test.c`, `tests/macagent_test.c`,
`test_macbuild.py`, `test_remote.py`). **Run on the guest (Mac OS 7.5.5):** `STATUS`, `DIAG`, `SHOT`, click, key, `UI`,
AmitoshAgent's `ps`, `ls`, `put`, `get`, `launch`, `quitapp`, `delete`, and Install / Remove Agent. Two bugs were found
and fixed there (garbled numbers in `STATUS`/`UI`; request ids over 9 digits ignored). **Not run:** Mac OS 8.x, `DRAG`,
`TEXT`, `MENU`, `UICLICK`, resource forks through `GET`/`PUT`, the other verbs, ARexx, anything on real hardware.

## Not verified

Option-click (forced) Eject and `fBsyErr` for a volume with open files, Mount R/W, a hard disk image mount (and whether one mounts without a
restart on Mac OS 7.5.5 and 8.1), `QUIT`/`EXIT` arriving mid-run, the file benchmark on a second volume, a real 512x342 screen (the
layout was only checked in a test build that pretends to be one, `-DTEST512=1`), the 16x16 icon in the Finder (the desktop file must be
rebuilt), the settings-window checkbox on screen, anything on real hardware. Host functions 12 and 13: the Agent tab showed a log
line and the paths on the guest (`docs/TEST-RESULTS-2026-12-06.md`); a `RESULT MOUNT` line in the tail, repaint flicker, long paths
and the fallback for an old host are not checked. Verified otherwise: see the status paragraphs above.
