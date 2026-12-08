# Running the Mac the way ShapeShifter does

Design, 2026-12-07. Written from reading the sources only: nothing here has been
built or run. ShapeShifter is (C) Christian Bauer, ISC licence
(`upstream/shapeshifter/`); anything ported from it keeps that notice and gets an
entry in NOTICE.md.

Four ports, in this order, each behind its own pref, each tested and reported
before the next. With the pref off the code path is today's.

| # | Pref | Port |
|---|---|---|
| 1 | `directaline` | Mac A-line traps through our own CPU vector (stage A) |
| 2 | `diskthread` | disk image I/O in its own process |
| 3 | `directvideo` | draw straight into card memory in more cases |
| 4 | `supervisor` | the Mac runs in 68k supervisor mode (stage B) |

All default to `false` until they have run on the hardware concerned.

**Not established:** why the PiStorm A1200 is slow and sometimes freezes. None of
the four is a confirmed fix. Before and after each port, record boot time,
Amitosh Control results and the `HEARTBEAT` trap counters on the same machine.

## Status per port (2026-12-07)

"Nothing here has been built or run" above is about the design text as first written.

| # | Pref (default off) | On `main` | Guest (68060) | Real hardware |
|---|---|---|---|---|
| 1 | `directaline` | yes | run: 7.5.5 and 8 boot, see "Results of port 1" | no report |
| 2 | `diskthread` | yes, step 2a only | run: boots, file copy, floppy/CD mount, ten start/quit cycles; no device drives, no hard disk mount, no quit during a transfer | no report |
| 3 | `directvideo` | yes | run partly: 16 bit window and own screen; not 8 bit window, switching, own screen 8/32 bit | no report |
| 4 | `supervisor` | **no** (separate branch, to be merged) | result pending | no report |

None of them is known to fix the PiStorm slowness or freeze.

## 0. What ShapeShifter does

File references are `MacEmul.asm` unless named.

- Priority -1, then `SuperState()` (1380-1387). From then on the task is in
  supervisor mode; A7 is the supervisor (interrupt) stack, which the Mac points
  into its own RAM (`DoReset`, MacEmulPatches.asm 691). USP stays on the Amiga
  task stack, and that is where exec saves the context on a task switch.
- VBR is moved off 0 if needed (386-407). The Amiga table at VBR is patched in
  place (1393-1480). The Mac table at address 0 is only data.
- Line A (`$28`) jumps through the Mac table without a task test (2325).
- `$0C-$1C, $24, $38, $80-$BC` go to `ExceptHandler` (2328), which uses the Mac
  table for the emulation task and the saved Amiga table for everyone else.
- Line F and FPU vectors `$2C, $C0-$DC` are taken only with a 68040 ROM and not
  on a 68060 (1420-1432), so 68060.library keeps them there.
- Scheduler: exec never preempts a task interrupted in supervisor mode, so it
  patches `ex_LaunchPoint`, `ExitIntr` (LVO -36) and `Schedule` (LVO -42)
  (2370-2527). Our task is preempted from supervisor mode only if
  `DontSwitchEmul` is clear, the saved SR is `$20xx` (no M bit, IPL 0), SOFTINT
  is enabled and `NoSuperSwitch` is negative. The switch itself goes through
  exec's `Switch` (the jump operand at -52).
- `NoSuperSwitch` is 0 at reset, -1 once Mac interrupts are on
  (MacEmulPatches.asm 897), and is raised around library calls and Mac interrupt
  routines (`EJSRLIB`/`NJSRLIB`, macros.i). `Wait()` stays legal.
- `DontSwitchEmul` is set when the task is being switched out and cleared at
  launch.
- Mac interrupts: Amiga interrupt servers (CIA 60 Hz, VBlank, soft interrupts)
  call Mac routines directly; if the interrupted SR masks interrupts the tick is
  dropped. Preemption for the Thread Manager is done by rewriting the interrupt
  frame in `ExitIntr` into a level 1 frame and entering `([$64])` (2421-2428).
- Quit: `UserState(SysStack)`, old SP back, `Disable`, restore vectors,
  `ex_LaunchPoint` and the two functions, `Enable`, `Delay(2)` (2175-2190,
  1643-1670).
- Correction to `docs/shapeshifter/core.md` section 5: `$6e4` and `$d94` in
  `ExitIntr` are Mac low memory (the deferred task queue), not exec internals.

### Per CPU

| CPU | ShapeShifter | Consequence for us |
|---|---|---|
| 68020/030 | frames formats 0/2/9/A/B; caches through exec; no MMU needed | VBR move is enough. The 68030 has no `cpusha`/`cinv`; a 040 ROM path using them must stay on line F or be patched |
| 68040 | optional MMU ROM write protect (bus error vector = `rte`); Mac ROM FPSP takes line F and FPU vectors | no MMU use (project rule). Decide FPSP routing per ROM as ShapeShifter does |
| 68060 | Super Bypass off (PCR bit 5); 68060.library keeps line F/FPU; CAS2 and MOVEP etc. trap to vector 61 | we already disable Super Bypass and hook CAS2; the hook needs a supervisor fix (4.6) |
| Emu68 | reports 68040; runs ShapeShifter fast (user's observation) | flush after every patch (`CacheClearU`); vector and scheduler behaviour to be measured, not assumed |
| 68080 | not covered | untested; stays off |

MSP/ISP: AmigaOS runs with SR.M = 0, so only the ISP is used. Whether anything
in the Mac ROM or System sets M is **not verified**; the audit in 4.2 must show it.
With M set ShapeShifter would simply stop preempting (the `$20` test).

FPU: nothing special in supervisor mode. Exec saves FPU state in `Switch` as for
any task; `fsave`/`frestore` run natively instead of our fake idle frames.
ShapeShifter patches the Mac's own task switch for the 68060 frame format
(`Scod060Patch1`, MacEmulPatches.asm 2127); that is needed for 4 with an FPU.

## 1. Direct A-line vector (`directaline`)

Today: A-line -> CPU -> exec's trap dispatcher -> `tc_TrapCode` ->
`TrapHandlerAsm` (three compares) -> `doaline`, which copies the frame to the
user stack and jumps through `([$28])`.

New: vector `$28` of the Amiga table points at our handler; the Mac stays in user
mode with `EmulatedSR`.

```
        move.l  a0,-(sp)
        move.l  c_sys(pc),a0            ;never absolute 4: the Mac owns it
        move.l  ThisTask(a0),a0
        cmpa.l  c_task(pc),a0
        bne     chain                   ;another task: previous vector
        btst    #5,4(sp)                ;from supervisor mode: not the Mac
        bne     chain
        move.l  usp,a0
        move.l  8(sp),-(a0)             ;frame to the Mac stack
        move.l  4(sp),-(a0)
        bset    #5,(a0)                 ;faked S bit, as doaline does
        move.l  a0,usp
        andi.w  #$001f,4(sp)            ;stay in user mode, keep CCR
        move.l  $28.w,6(sp)             ;into the Mac's handler
        move.l  (sp)+,a0
        rte
```

Changes:
- `asm_support.asm`: a position independent blob like the CAS2 one (data: old
  vector, task, SysBase), plus get/set vector under `Supervisor()`/`Disable()`.
- `main_amiga.cpp`: install after `MoveVBR`, clear `c_task` at quit, restore the
  vector only if it still points at the blob (otherwise leave the blob resident).
  Remove it before `crash_report` parks the task.
- Not changed: `Execute68kTrap` (uses the Mac table directly), `emul_op`, video,
  agent. `AMITOSH_TRACE` builds keep the pref off (TraceTrap would not see A-lines).

Expected gain: small to moderate. It removes exec's dispatcher and our compares
from every Mac system call, but the CPU exception remains, and privileged
instructions are still trap-emulated. Measure it; do not promise it.

Tests: 7.5.5 and 8 boot, an application launch, benchmark off/on, quit and
restart, another program doing an A-line gets its normal Guru path.

## 2. Disk I/O in a subtask (`diskthread`)

ShapeShifter (`MacEmulADD.asm`): `CreateDiskTask` (174); `Prime` signals it; with
a completion routine it waits (`PrimeSync`, 569), otherwise it returns "pending"
(`PrimeAsync`, 563) and the next request or completion goes through
`ADDWaitComplete`/`IODone`.

Ours: `Sys_read`/`Sys_write` run in the emulation task (`DiskPrime`, `SonyPrime`,
`CDROMPrime`), so DOS and device waits happen on the Mac's stack with task
exceptions armed.

Step 2a, synchronous:
- A process "Amitosh disk" with its own `MsgPort`, one request block
  (operation, handle, buffer, offset, length, result).
- `Sys_read`/`Sys_write` fill it, `Signal` the process and `Wait` on a private
  signal that is **not** in the `SetExcept` mask. Called from any other task, or
  with the pref off, they run inline.
- Device handles: the process puts its own port into `io->io_Message.mn_ReplyPort`
  for the transfer and restores it. Image files need no change. The CD audio
  semaphore is then taken by the disk process.
- Created in `SysInit`, stopped after the drivers have closed in `SysExit`.
- Cache: device DMA is handled by the device; images through DOS likewise. No change.

Status 2026-12-07: 2a is implemented (`diskthread_amiga.cpp`, host test
`diskthread_test`); run on the guest only (see "Status per port"). Differences from the plan above:
the process is started by the emulation task after `InitAll` (the pref can still
change in the settings window after `SysInit`), so start-up reads stay inline;
each request is a message of its own. 2b is not started. Heartbeat word `DTWT`:
handed to the disk process, which has not marked its own work.

Step 2b, asynchronous (separate test): when the request is queued and has no
`ioCompletion`, `DiskPrime` returns 1. The ROM stub's `IOReturn` already treats
a positive value as pending. On completion the process sets a new
`INTFLAG_DISK`; the level 1 handler in `emul_op.cpp` writes `ioActCount`,
`dCtlPosition` and calls `jIODone` (`$8FC`) with A1 = DCE, D0 = result. The next
`Prime`, `Eject` or quit waits for the outstanding request first.

SCSI (`scsi_amiga.cpp`) and the shared folder (`extfs`) stay in the emulation
task; stage 4 guards them.

Expected gain: 2a alone is unlikely to be faster (it adds two task switches); its
value is moving DOS off the Mac context before stage 4. 2b lets the Mac and sound
run during transfers. Measure large copy and boot.

## 3. Drawing straight into card memory (`directvideo`)

Already direct today: an own screen (`driver_screen_cgfx`) in 8 bit, or in
16/32 bit when the card has a mode of that size in exactly RGB15 (big endian) or
ARGB32, provided `depthswitch`/`screenswitch` do not force the presenter and
`nodirect` is 0. ShapeShifter does the same (`MacEmulVideo.asm`, refresh type
"none") and converts otherwise.

What is possible:

| Case | Possible |
|---|---|
| Own screen, 8 bit LUT mode | direct (today) |
| Own screen, RGB15 BE / ARGB32 mode | direct (today); extend to every such mode of the size |
| Own screen, card row bytes differ from width x pixel size | direct, if the Mac is told the card's row bytes (today: error alert) |
| Own screen, RGB16, byte swapped, BGRA | conversion needed; can write into the locked bitmap instead of `WritePixelArray` |
| Own screen with depth or size switching | stays on the presenter. A direct driver would have to hand Mac OS a new base address on each switch; not attempted while the own-screen switch hang is unexplained |
| Workbench window, any depth | no direct drawing: the bitmap is shared, the window moves and is overlapped, the Mac needs one fixed base. A copy always remains |

With `directvideo true`:
1. Log, for the chosen screen, mode ID, pixel format, row bytes and the reason
   when it falls back (this also tells us what the PiStorm tester's card offers).
2. Pick a matching exact-format mode of the same size automatically.
3. Take the card's row bytes (`vl_rowbytes_fit`) into the mode table before the
   slot ROM is built, instead of refusing.
4. Fall back to `driver_chunky` instead of the error alert.

Risks: the card may move the bitmap (screen to back); the current code takes the
address once and holds a lock only on PrismRTG. Reading from card memory can be
slow (scrolling), so direct is not automatically faster: compare both on each
machine. QuickDraw acceleration (`MacEmulQDAccel.asm`) is not part of this.

### As implemented (2026-12-07; guest run partly, see "Status per port")

- Own screen, `screenswitch` off: one size is offered. An exact-format mode
  (LUT8, RGB15, ARGB32) is chosen by pixel format; the card's row bytes are
  taken over. Otherwise the presenter runs on a true colour screen. The timer
  runs in the direct case too, so `HEARTBEAT` lines appear there (without the
  pref they do not), and a moved bitmap is logged.
- Presenter: each band of 16 rows is probed on every fourth row (a change of
  fewer than four rows can wait up to three frames more), then only the
  changed rectangle is copied, converted and shown, from the shadow buffer.
  On an own screen with no other window on it, it is converted straight into
  the locked bitmap (15, 16 and 32 bit formats; 24 bit and LUT8 go through
  cybergraphics). A window is opened with refresh messages and repainted
  after being uncovered.
- `nodirect 1`: no direct drawing at all. `nodirect 2`: the Mac does not draw
  directly but the presenter may write card memory (for testing that path).
- `HEARTBEAT video:` gives the average time per frame, with the pref on or off.
- Unchanged: the 1 bit window (`driver_window`).
- Logic: `include/video_direct.h`, test `tests/video_direct_test.c`.

## 4. Supervisor mode (`supervisor`)

Requires 1; recommended with 2.

### 4.1 Start and stacks
- Allocate a private Amiga stack (64 KB) and `StackSwap` to it, **not** into Mac
  RAM: USP is exec's context save area and the Mac must not own it.
- Install patches under `Disable`, `SuperState()`, remember the old SSP, load A7
  with the Mac boot stack, jump into the ROM.

### 4.2 Privileged instructions run for real
Today anything odd traps and is faked or refused. In supervisor mode `reset`,
`movec` to VBR/CACR/TC/TTx/URP/SRP, `pflush`, `ptest`, `stop`, and `move to usp`
**execute**. Each one is able to kill the Amiga. Before enabling:
1. Add a log mode to the existing privilege handler: (PC, opcode) of every
   privileged instruction while booting 7.5.5 and 8.x and running the test apps.
2. Patch every such site in `rom_patches.cpp`/`rsrc_patches.cpp`, porting
   ShapeShifter's patches (VBR patches 1 and 2, reset entry, cache routines;
   MacEmulPatches.asm 196-620, 1590-1680). `move sr`, `rte`, `ori/andi sr` stay.
3. Scan ROM and System for the opcodes statically as a second net: the log only
   covers executed paths. A site missed here is the main risk of this stage.

### 4.3 Vectors
Own handlers for `$0C-$1C, $24, $28, $38, $80-$BC` (plus `$2C, $C0-$DC` per the
ShapeShifter rule), each testing the task and chaining to the saved vector.
`$10`: `0x71xx` is `EmulOp`; the handler builds `trap_regs` on the Mac stack and
calls C in supervisor mode. `$20` is no longer used by the Mac.
All Mac-table dispatch replaces `TrapHandlerAsm`; `EmulatedSR` is unused (code
that reads it must read the real SR: `emul_op.cpp`, quit path, agent heartbeat).

### 4.4 Scheduler
Port `NewLaunchPoint`, `NewExitIntr`, `NewSchedule`/`IntSchedule` with
`DontSwitchEmul` and `NoSuperSwitch`. Rules for our code:
- `EmulOp` entry increments `NoSuperSwitch`, exit decrements. So every library
  call from host code is covered (exec, DOS, graphics, `LoadRGB32`, SANA, AHI).
  `Wait` still sleeps (disk thread, `idle_wait`).
- `Execute68k`/`Execute68kTrap` save the counter, set -1, restore: Mac code run
  from the host must stay preemptible.
- `fastflush` blob: calls exec from Mac code, so raise the counter or keep it off.
- Interrupt-time code never calls anything that can wait.

### 4.5 Interrupt delivery
`SetExcept`/`tc_ExceptCode` cannot be used on a task in supervisor mode.
- `TriggerInterrupt` only sets `InterruptFlags` (and signals the idle signal).
- The 60 Hz source becomes a `timer.device` request replying to a `PA_SOFTINT`
  port, so it fires while the Mac task is running. The tick process keeps the
  slow work (time, agent, XPRAM, chip free list).
- In `ExitIntr`, for our task: if flags are pending, the saved SR has IPL 0 and
  the counter is negative, push the Mac a level 1 frame (format word `$0064`),
  set SR `$2100` and enter `([$64])`, as ShapeShifter does for the Thread Manager.
  Also checked at `EmulOp` exit.
- Worst case latency is one 60 Hz period (an interrupt masked at tick time waits
  for the next tick, or the next Amiga interrupt).
- Ctrl-C and `runsecs` become a flag read at the same two places.

### 4.6 Other changes
- CAS2/CAS hook: when the stacked SR has S set, register 15 is the SSP above the
  frame, not USP.
- `cache` instructions in `FlushCodeCache` stay on exec calls.
- `crash_report`: leave supervisor mode (`UserState`), restore the patches, then
  report and park. Never park in supervisor mode.
- `unlink_low_chip_chunks` unchanged.
- Video: the Mac calls the driver in supervisor mode; `set_mode` already only
  publishes data.
- Agent: runs in its own process; its `EmulOp` calls fall under 4.4.

### 4.7 Removal
Only from Mac context at IPL 0 (the quit `EmulOp`): counter to 0, `UserState`,
old SP, then `Disable`, restore vectors, `ex_LaunchPoint`, `SetFunction` the two
LVOs, `Enable`, `Delay(2)`. If a LVO or vector no longer holds our address,
someone patched on top: leave our code resident as a pass-through.

### 4.8 What gets worse
- The Mac's interrupt mask is the real one: Mac code at IPL 1-7 holds off Amiga
  interrupts, and a Mac hung at a high IPL freezes the Amiga. The 3 second forced
  quit only works while an Amiga interrupt can still get through.
- A Mac crash is less contained.
- Hooks private exec entries. ShapeShifter 3.11 runs on the 3.2.3 Amigo guest,
  which suggests they still hold on Exec 47; our port must be proven there itself.
- Another running ShapeShifter-like patcher must be detected and refused.

### 4.9 Order inside stage 4
1. Privilege log and ROM/System patches, still in user mode, boots unchanged.
2. Scheduler patches installed with the task still in user mode (pass-through),
   start/quit 20 times under load.
3. SuperState with interrupts from `ExitIntr`; boot 7.5.5 to the Finder.
4. OS 8, sound, network, disk thread, shared folder, quit three ways.
5. 68060 and 68040 guest, then PiStorm tester, then real 030/040 if available.

## Verification

Per `docs/TESTING.md`, off and on, from icons for anything packaged. The emulator
guest proves logic, not Emu68 or real caches; claim hardware support only after a
run there.

## Results of port 1 (2026-12-07, Amigo guest, 68060)

Pref `directaline`, default off. Booted Mac OS 7.5.5 (on and off) and the OS 8
disk with Shared Library Manager (on) to the Finder, quit with Shut Down, vector
restored. `alinetest 200000`: 74554 us through exec, 59129 us direct (0.37 and
0.30 us per trap). Amitosh Control, off against on, one run each: all phases
within a few percent, no consistent direction. 7.5.5 boot 16.3 s with both.
Not tested: 68040, 68020/030, PiStorm, real hardware, another program using
A-line while the hook is in, repeated start/quit, own screen, sound, network.

## Notes for port 4 (ideas, no code written)

These refine section 4 and would make it smaller than ShapeShifter's version.

- Run only Mac code in supervisor mode; keep `EmulOp` and all host C code in user
  mode on a private Amiga stack, as today. Transitions: a marker `illegal` in our
  own code, recognised by PC in the illegal-instruction vector (drop the frame to
  stay in supervisor mode); `andi #$dfff,sr` to leave. `Execute68k` enters and
  leaves the same way. Then `NoSuperSwitch` is not needed and DOS calls are safe.
- With an "in Mac code" flag, patch only `ExitIntr` (every other case jumps to
  the original, so other tasks behave exactly as before) and `ex_LaunchPoint`
  (for our task: SR `$2700`, clear `DontSwitchEmul`). `Schedule` need not be
  patched, because exec only reaches it for our task from user mode.
- A switch from `ExitIntr` jumps into `Switch` through the operand at -52(a6),
  as `IntSchedule` does. `SuperState` is not needed: load SSP with the Mac stack
  once and restore the old SSP at quit.
- Delivery only in `ExitIntr` would run late: the tick process preempts the Mac
  and the return to it is not an interrupt exit. A `timer.device` request with a
  `PA_SOFTINT` port firing every few ms gives a delivery point; block delivery
  while `in_emulop` is set.
- The privileged instructions Mac code can be executing today are only those
  `doprivviol` handles (anything else already crashes), so a log of `movec` and
  `move usp` sites there is enough to find what needs patching. `fastflush`
  should be off in this mode.
- CAS2 hook: for a supervisor frame, A7 is the address above the 8 byte frame.

## Port 4 as implemented (2026-12-07)

Everything compiles for 68020/68040/68060 and `make test` passes. No line of it
has run on a guest or a real machine.

Differences from section 4 (following the notes above):

- Only Mac code runs in supervisor mode. An `EmulOp` rebuilds the frame exec's
  trap dispatcher would give and continues in `TrapHandlerAsm`, so host code,
  `EmulatedSR` and DOS calls are as without the pref. The way back is an
  `illegal` at `SuperEnter`. `NoSuperSwitch`, `SuperState` and a `Schedule`
  patch are not needed. SSP is the Mac stack while Mac code runs, the Amiga's
  system stack otherwise.
- `Execute68k`/`Execute68kTrap` do not raise the real interrupt level for the
  `EmulOp`'s interrupt mask; they inhibit delivery instead, so the Amiga stays
  preemptive.
- Mac interrupts are delivered from `ExitIntr` and on the way back from an
  `EmulOp`; a 4 ms `PA_SOFTINT` timer request provides interrupt exits.
- `movec` is replaced in the ROM and in loaded code resources by `737A`/`737B`
  and emulated as `doprivviol` does; `cinv` next to a CACR access becomes
  `cpush`; two `reset` sites per ROM become `nop`. `move usp` is not
  patched: USP is forced back to the private block before every switch.
- `fastflush` is off in stage 3.
- `fsave -(sp)`/`frestore (sp)+` become `7327`/`735F` and are faked.

Prefs: `supervisor` (default false), `supervisorstage` (1 patches only, 2 hooks
installed and passing through, 3 on; default 3), `privlog` (logs privileged
instruction sites, with or without `supervisor`). The log is written at quit as
`PRIVLOG` lines; `HEARTBEAT supervisor` has the counters.

Open risks:

- `reset`, `stop`, `pmove`, `pflush`, `ptest`, `moves` and `movec` in code that
  is not a patched resource now execute for real. `doprivviol` handles none of
  the first six, so no tested boot path uses them; applications might.
- A Mac bus error, or any exception we do not take, is an Amiga alert.
- A Mac hung with its interrupts masked freezes the Amiga; the forced quit only
  works at interrupt level 0.
- `ex_LaunchPoint` and the `ExitIntr` stack layout are exec internals, taken on
  ShapeShifter's word; stage 2 and the counters are there to check them.
- The privileged instruction scan was done on 420DBFF3 (Quadra 700/900, the
  guest's and the tester's), F1ACAD13 and F1A6F343. Other ROMs get the movec
  and cinv patches by pattern; their `reset` sites are not checked.
- 68020/030: the ROM's `pmove` paths are assumed unreachable. 68040: the ROM
  takes the FPU vectors. 68060: line F for FPU opcodes and vectors `$C0-$DC`
  stay with 68060.library. 68080: refused.

## Port 4: guest results, state and next step (2026-12-07)

Amigo guest, 68060, ROM 420DBFF3. **Experimental, off by default: 7.5.5 works,
8.0 does not, and it is not faster here.**

| | pref off | stage 1 | stage 2 | stage 3 |
|---|---|---|---|---|
| 7.5.5 | boots, shuts down | same | same | boots, shuts down |
| 8.0 (with SLM) | boots, shuts down | boots | not run | bomb as the Finder starts |

- 7.5.5 boot, two runs each: 16.6 s off, 18.1 s on (about 9% slower).
- Stage 3: five starts each ended with Ctrl-C; all quit cleanly.
- Pattern patching must not take words that are not instructions. Three kinds
  stopped the guest: `4EBA 4E70` at ROM 1cdb0 (a `jsr`, not `reset`),
  `6000 4E7A` in `scod -16463` (a `bra.w`, not `movec`), and `F3xx` words in
  the data of `lpch 31` (froze the Amiga). `fsave`/`frestore` are therefore
  patched only in recognised surroundings.
- `fsave -(sp)` and `frestore (sp)+` are faked as with the pref off, so
  ShapeShifter's 68060 `scod` FPU patch is not used and the Mac's FPU registers
  are not switched between Mac tasks, exactly as today.

The 8.0 bomb: CHK (or line F) in RAM that is data, deterministic (same address
every run). The last traps are `_CodeFragmentDispatch` and `_MixedModeMagic`
into a CFM-68K transition vector; no trap and no interrupt lies between that
and the bomb. Ruled out: the patches (8.0 boots at stage 1), `fastflush` off,
the real or patched `fsave`, and unpatched privileged instructions (the
`privlog` of 8.0 shows only patched sites).

Next step: find what that fragment code does differently with a real S bit.
What still behaves differently in stage 3: reads and writes of SR, `rte`,
`cpusha`, `move usp`, and CAS2 emulated from a supervisor frame. Ideas: run
stage 1 with the S bit forced into `EmulatedSR`; check the CAS2 counter and
operands at the bomb. `HEARTBEAT supervisor exception` lines show what the Mac
is given.
