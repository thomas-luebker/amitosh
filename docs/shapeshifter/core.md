# ShapeShifter core: boot, native execution, interrupts, quit

Read-only study of ShapeShifter 3.11 (ISC) for Amitosh. Sources are under
`upstream/shapeshifter/src/`; line numbers refer to those files (read as Latin-1) unless a
path says otherwise. Comparison targets: `src/basilisk/AmigaOS/main_amiga.cpp`,
`timer_amiga.cpp`, `asm_support.asm`, `src/amiga/PrepareEmul.asm`, `docs/BACKLOG.md`.
Nothing here was run on hardware; every claim about behaviour is from reading the code.

## 0. What the files are

| File | Role |
|---|---|
| `MacEmul.asm` (3588 lines) | The emulator: init, ROM load, trap/interrupt glue, quit. The whole Mac runs inside this one Amiga task. |
| `PrepareEmul.asm` (720) | Separate tool: frees Chip RAM `$0-$2000` for the Mac, moves VBR, then cold-reboots the Amiga. |
| `ShapeShifter-Startup` | NOT runtime code. A CygnusEd/PhxAss shell alias script (assemble, link, edit aliases; `Stack 100000` on line 1 is only the dev shell's stack). Documents the build: PhxAss + PhxLnk, `Qstartup.obj`/`small.lib` for PrepareEmul, `Astartup.obj` for MacControl (lines 33-60). |
| `MacControl.asm` (104) | Tiny CLI tool. Sends `ACTION_USER` (2050) with 0/1 to the MacHandler filesystem to switch data fork / resource fork view (lines 33-48). Unrelated to the emulator core; only the Mac-side file handler cares. |
| `macros.i` (241) | `PUBLIC` declarations of globals and prefs, `VTYPE_*`/`SCSIMEM_*` constants, `JSRSELF`/`JMPSELF`, and `EJSRLIB`/`NJSRLIB` (line 161): library call wrapped in `addq/subq #1,NoSuperSwitch`, see section 5. |
| `macinclude.i` (258) | Only Mac OS structures (QHdr, DCE, ParamBlock, HFS blocks). No hardware knowledge. |
| `shapesupport.i` | Public interface for Amiga programs: the "ShapeShifter Semaphore" with `ss_MacRunning` and `ss_ExecMacProc` (lines 36-80). |

## 1. Design in one paragraph

ShapeShifter does not emulate a CPU. The Amiga's own 68020+ executes Mac ROM and Mac
applications directly, in **supervisor mode, inside the emulator's own Amiga task**
(`SuperState` at 1386, `jmp` into the ROM at 1554). Mac addresses are real Amiga addresses.
The Mac's hardware (VIA, SCC, IWM, SCSI chips, video) is not mapped; the Mac ROM is patched
(MacEmulPatches.asm) so drivers call Amiga-side code instead of touching registers. What
makes it a task and not a takeover is a set of patches to Exec that let a supervisor-mode
task be preempted and let Mac interrupt handlers be called from Amiga interrupt servers.

## 2. Boot sequence

### 2.1 PrepareEmul (run before the emulator, from User-Startup)

`PrepareEmul.asm` is a two-stage thing. Stage one (command line, `_main` 46-301):

- Bails out silently on a CPU below 68020, Exec below V37 (46-53), or **Caps Lock held**
  (54-70, the user's escape hatch if it breaks the boot). Amitosh's copy adds a `FORCE`
  switch and a visible message (`src/amiga/PrepareEmul.asm` diff).
- Checks whether the Chip memory header already starts below `$2000` (`FindName "chip
  memory"`, 100-105). If yes or if the KickTag is already resident, only fixes VBR.
- Otherwise installs a **RTF_COLDSTART KickTag** in reverse Chip memory (109-160), flushes
  and inhibits all volumes (`ACTION_FLUSH`, `Inhibit`, 176-300), and
  **`ColdReboot`s** (301, or `shutdown.library` fast restart 162-174).

Stage two (the KickTag, `KTInitCode` 411-448, "how it works" comment ~385-400): during the
next boot, in two Exec-reset passes, it shrinks the Chip `MemHeader` to start at `$2020`
(`MH_LOWER $1000`, `MH_FIRST $2020`, `KTSuperProc` 450-456), allocates a **new ExecBase above `$2020`**
by re-running the ROM reset routine from a RAM copy with a patched copy of the ROM code
(457-535), and in pass two re-creates the MemHeader at `$2000` (423-446). Result: addresses
`$0-$1FFF` are free and never touched by Exec. `MH_LOWER` is `$1000` rather than `$2000`
because 68040.library otherwise marks page `$1000` invalid (comment 452-454).

`KickTagPresent` (307-330) and the emulator itself both **move VBR off 0** if it is still
there: allocate `$400` bytes of RAM, `CopyMem` the vector table, `CacheClearU`, `movec` in
supervisor (MacEmul.asm 386-407). That frees physical address 0 for the Mac's vector table.
Also contains `_dmb_*` code (537-715): an A1200 reset-proof variant that hooks
`CoolCapture/ColdCapture` so the KickTag survives soft resets (`A1200/S`).

Basilisk equivalent: `main_amiga.cpp:236-239` only checks `FindName("chip memory") <
0x2000` and errors with STR_NO_PREPARE_EMUL_ERR; `MoveVBR` is `asm_support.asm:86-121`.
So Amitosh already inherits the same requirement and the same trick.

### 2.2 MacEmul `_main` (148-1560), in order

1. **Task identity** (148-153): `FindTask(0)` into `MyTask`, task renamed. `MyTask` is the
   key of everything later: every patched handler compares `ThisTask` with it.
2. **Libraries/resources** (156-260): Intuition, Graphics, GadTools, Asl, Utility, IFFParse,
   Icon, Expansion (all V37); resources Cia, Disk, Misc, FDC; AHI and bsdsocket are optional
   (bsdsocket is commented out, 195-198). DraCo detected by `draco.resource` (253-255);
   it changes many decisions (no CIA, no custom chips).
3. **Cache state saved** (270-276): `CacheControl(0,0)` into `OldCacheStatus`.
4. **Singleton semaphore** (281-310): `FindSemaphore("ShapeShifter Semaphore")` -> refuse
   a second instance (`SemaTwiceExit`), else `AddSemaphore` with `ss_ExecMacProc =
   ATInstallProc`. Prefs name is the first CLI/WB argument (460-520).
5. **Machine check** (322-452): PrepareEmul present, `AttnFlags` into `CPUType`
   2/3/4, `Has68060` (bit 7), `HasFPU`. **MMU only if a 68040 whose MMU is already on**
   (`movec srp/tc` via `Supervisor`, 348-381): page size 4 K or 8 K from TC bit 14; the
   root pointer is kept in `MMURoot`. `PageSize` defaults to `$100` so `AllocMMU` still
   works without an MMU. VBR move (386-407). Real AMAX (VIA+SCC) and Emplant (SCC)
   cards are probed via `FindConfigDev` (410-452) and give a real VIA/SCC base.
6. **Prefs and sanity** (`LoadEmulPrefs` 615, `AdjSettings` 742-830): no MMU clears
   `ProtectROM`/`MMURefresh` (762-766); 68060 clears `ProtectROM` (769-771); screen
   widths rounded to 16; DraCo forces AHI and no direct mouse; no SCC means no SCC serial.
7. **Optional 8 KB remap** (`DoRemap8K` 2001-2043, call at 829): needs
   `HasMMU`. Copies Amiga `$0-$2000` into 8 KB of aligned Fast RAM and redirects page 0 (and
   page 1 for 4 K pages) with a cacheable write-through descriptor. Purpose: Mac low-memory
   globals live in cached Fast RAM instead of slow uncached Chip RAM. Undone at exit
   (`Unmap8K` 2044-2072).
8. **Signals and timers** (836-972): `AllocSignal` into `SubtaskSig/SubtaskSet`, the
   handshake bit for every subtask. 60 Hz timer via CIA Timer A, else Timer B
   (`AddICRVector`, 849-896); interval `EClockFrequency/60` (889-891); started later by
   the Mac side (`PatchIRQ`, MacEmulPatches.asm ~880-900). DraCo uses a 16667 us
   `timer.device` request instead (898-930). A second `timer.device` unit MICROHZ with a
   `PA_SOFTINT` reply port serves the Mac Time Manager (932-967, softint `TimeMgrInterrupt`).
   `ProcessorSpeed` (2227-2286) calibrates DBRA loop timings against `ReadEClock` under
   `Forbid` and writes `TimeDBRA` etc. for the Mac's timing loops.
9. **Interrupt servers** (973-1011): `AddIntServer` on INTB_VBLANK (level 3) always; on
   INTB_PORTS (3) for a real VIA, INTB_EXTER (13) for a real SCC.
10. **Memory** (1013-1100): ROM and Mac RAM allocated with `AllocVec/AllocMMU`
    (page-aligned: free, round, `AllocAbs`, 1920-1954). RAM comes from any fast memory
    (`MemSize`, or the largest block minus 256 bytes if the user agrees, 1028-1066); ROM
    allocated *before* RAM if `FastROM` (so it gets fast memory), else after; memory type
    from prefs (chip/24-bit/any, 811-825). **Mac RAM and ROM are not at fixed addresses.**
    `ChipFakeBase` = `AllocVec($2800)+$800` (1086-1096): the simulated Mac chip area.
11. **ROM load** (1102-1160): `Open/Read` the whole file into `ROMBase`; require read size ==
    `ROMSize`; check word at offset 8 == `$067C` (ROM version); `ROMSubVersion` from byte 18;
    the long at `$186+2` == `$00003919` marks a ROM that is *not* 68040-safe, which sets
    `FixROMFor68040` on 68040/060 (1121-1130); **checksum** = sum of all 16-bit words
    (zero-extended) after the first long, compared with that first long (1133-1155). A
    mismatch is not fatal: a requester asks whether to continue.
12. **PRAM** (1231-1280): 256-byte file loaded into `XPRam` with defaults first; saved on quit.
13. **Window ports** (1163-1191): `UserPort` and `EGSUserPort` are `PA_SOFTINT` message
    ports, so an Intuition input message raises an Exec software interrupt
    (`WindowInterrupt`, `EGSInterrupt`). This is the entire keyboard/mouse input path.
14. **Video and subsystems open** (1195-1230 and the `JSRSELF Open*` calls) then
    `TheTrickyPart`.

### 2.3 TheTrickyPart (1378-1554): taking over the CPU

Order matters and is the core of the design:

1. `SetTaskPri(MyTask,-1)` (1384): the Mac runs *below* every normal Amiga task. This is how
   Workbench remains usable, not a scheduler trick.
2. `InitialUSP = sp`; **`SuperState()`** (1385-1387). The task now runs in supervisor; the
   old supervisor stack pointer is kept in `SysStack`.
3. `Disable()`; copy the 64 Amiga vectors into `OldVBRTable` (1393-1401); patch the **Amiga
   VBR table** in place (see section 4).
4. Hook `ex_LaunchPoint` (1482) and `SetFunction` Exec `-36` (ExitIntr) and `-42`
   (Schedule) (1488-1503).
5. `clr.l $cfc` (WarmStart flag, 1507). `CacheClearU` (patched code). Optional
   `DoProtectROM` (68040 MMU write-protect bit on the ROM pages, 1956-1977).
6. Cache fix-ups (1523-1541): ROMs not 68040-safe -> data cache off; prefs `NOCOPYBACK`
   -> copyback off. **68060: `movec pcr` bit 5 set** (Super Bypass off; MacOS 8 trips a CPU
   bug) (1543-1545). Basilisk does the same: `asm_support.asm:125-145`.
7. `Enable()` and `jmp ROMBase+$118-6`. From here Mac ROM code runs natively.

Memory picture while running: `$0-$1FFF` Mac low memory (real Chip RAM, or remapped Fast
RAM); Amiga ExecBase and Chip free list above `$2020`; the Amiga VBR table elsewhere in RAM
and still the one the CPU uses (the Mac's vector table at 0 is software data only, reached
by jumping through it); `ChipFakeBase` block; `MemBase..MemTop` Mac RAM; ROM image; the Mac
supervisor stack is set at `MemTop-$10000` by `DoReset` (MacEmulPatches.asm 683-686). The
VBL server writes `ChipFakeBase` into location 0 every frame so stray NULL-based writes
by Mac programs hit harmless memory (2712-2713).

## 3. The Mac clock and interrupt delivery

Mac interrupts are **not** delivered by the Amiga interrupt vectors to Mac vectors
(`SECURE` is 0, `NewAutoInt1-6` 2340-2370 are compiled out, 1448-1456). Instead Amiga
interrupt servers call Mac routines directly. `MacRunning` gates everything: the first
statement of every server is `tst.w MacRunning; beq IntNothing` (2531-2566).

| Source | Amiga mechanism | Mac routine called | Citation |
|---|---|---|---|
| 60 Hz tick | CIA ICR vector (level 2) `TimerInterrupt` | Mac tick routine at `ChipFakeBase` slot `$196`, and once per 60 ticks `$192` (1 Hz) | 2592-2630 |
| VBL / cursor | `INTB_VBLANK` server (level 3) | `JVBLTask` (`$d28`) for the cursor; ROM patching; mouse poll | 2702-2766 |
| Time Manager | `timer.device` reply port `PA_SOFTINT` | the TMTask's routine | 2548-2552; Patches 1282-1303 |
| ADB keyboard/mouse | Intuition IDCMP to `UserPort` softint | `ADBBase` ($cf8) device handler, Talk 0 | 2821-2862, 2904-2960, 2800-2812 |
| VIA (AMAX only) | `INTB_PORTS` | Timer1/Timer2 vectors `$1aa/$1a6` | 2634-2653 |
| SCC (Emplant only) | `INTB_EXTER` | Mac level-4 handler through `$70` | 2673-2686 |
| Disk/SCSI/serial/net completion | subtask `Signal`s or driver `JIODone` | Mac `IODone` jump | MacEmulSCSI 2237; ADD 986-1001 |
| Amiga task asking Mac to run code | `ss_ExecMacProc` | enqueued, run by `ExecuteAT` at the next `OSEventAvail` | 1867-1917; Patches 951-969 |

Details worth knowing:

- **The tick runs inside the hardware interrupt, whichever task was interrupted.** It
  checks the *interrupted SR's interrupt mask* on the stack (`statTimer(sp)` 2597-2599); if
  the Mac code was running with interrupts masked, the tick is **dropped, not queued**
  (jump to `TimerSrvExit`). Same for VBL (2719-2722). So tick delivery latency is
  microseconds when the Mac is interruptible, and a lost tick (no catch-up) when it is not.
- While the Mac tick routine runs, `NoSuperSwitch` is incremented (2606-2609) so Exec
  cannot context-switch away from half-run Mac interrupt code.
- `$110` (StkLowPt) is cleared before every tick (2606, 2640) so the Mac's stack checking
  never complains about running on the Amiga interrupt stack.
- CIA-B Timer A is tried first, then Timer B, via `AddICRVector`; if both are taken the start fails
  with `NoTimerExit` (856-884).
- **SCSI and disk I/O**: `MacEmulSCSI.asm` does `DoIO` straight from Mac driver context,
  wrapped in `NoSuperSwitch` (1080); `MacEmulADD.asm` (disk files/devices) hands the
  request to a **subtask** (`CreateDiskTask` 174-205) with a signal and the main task
  `Wait`s on `DTReadySet` for sync requests or returns "pending" and `ADDWaitComplete`
  later (547-585, 1029-1040). Serial uses `SetExcept` on the main task (MacEmulSERD.asm
  146-175).
- ADB is entirely faked: key and mouse events are translated and the Mac's own ADB
  handler is **called with synthesized 3-byte data**, never a real ADB bus. Mouse can also be
  polled straight from `JOY0DAT`/CIA in the VBL (`DoMouse` 2774-2797, `MouseDirect`), which is
  why it feels more direct than IDCMP.
- Thread Manager preemption is emulated: VBL sets `ThreadPreEmptive`; on the next
  `ExitIntr` the handler clears the fake VIA intreq at `ChipFake+$1a00` and **fakes a
  level-1 interrupt frame into the Mac's `$64` vector** (2421-2428, 2472-2479; 2723).

## 4. Traps, line-A, line-F, exceptions: zero cost by design

Because the Mac runs on the real CPU in supervisor mode, hardware exceptions just work
as the Mac expects. ShapeShifter only needs to keep the Amiga's other tasks alive.

- **Shared vector table, per-task dispatch** (1398-1480). In the Amiga's own VBR table:
  - Line-A (`$28`) -> `NewLineA` (2321-2326): `move.l $28,-(sp); rts`, i.e. jump through the
    **Mac's** table at address 0. Comment (2317-2319): not routed via the common handler
    "because Line-As are also called from interrupts".
  - Address error, illegal, zero divide, CHK, TRAPV, format error, Trace (non-DraCo),
    Trap #0-#15 -> `ExceptHandler` (2328-2338): reads the exception vector number from the
    frame, and **if `ThisTask == MyTask` jumps through the Mac table, else through
    `OldVBRTable`** (Amiga's original vector). Other Amiga tasks keep normal Guru behaviour.
  - Line-F (`$2c`) and the six FPU vectors `$c0-$dc` are taken over **only if the ROM is
    68040-compatible and the CPU is not a 68060** (1415-1432): the Mac ROM's FPSP stubs
    must handle them; on 060 the 68060.library handles them (comment line 1414).
  - Bus error is taken only when `ProtectROM` is on and is just `rte` (2313-2314): a
    write to protected ROM is swallowed silently.
  - `DebugMode` replaces the error vectors with `CoreDump` (1462-1470; 2152-2170): registers
    to `$17FF00`, ROM base and USP, low memory copy to `$180000`, blink, `stop #$2700`.
    Dead machine on purpose; only for the developer.
- **No Amiga exception frame faking**: the A-line trap enters the Mac's handler as a normal
  68020 exception. Compare Basilisk's `doaline` (`asm_support.asm:411-430`), which runs in
  user mode, copies the frame to USP, ORs `$2000` into the faked SR and jumps to `$28`.
- Basilisk gets every trap through `tc_TrapCode` (`main_amiga.cpp:336-337`), then
  `_TrapHandlerAsm` (`asm_support.asm:262-350`). Per-trap cost is Exec's trap path plus
  that routine. Any privileged instruction Mac code executes (`move sr`, `rte`, `movec`,
  `move usp`...) goes through `doprivviol` (534-640) with 40+ decode paths (659-1400).
  ShapeShifter has none of this.

## 5. Scheduling, task and stack switching

The Mac "thread" is the Amiga task `MyTask`, priority -1, always in supervisor mode.
Stock Exec will never switch away from a task that was in supervisor mode when an interrupt
arrived, so ShapeShifter patches three places:

- **`ExitIntr` (`NewExitIntr` 2379-2430)**, installed with `SetFunction(-36)`. If the
  interrupted task is **not** `MyTask`, it does the normal thing. If it is, it asks:
  `DontSwitchEmul` clear; if in supervisor, is the interrupt level `$20` (all unmasked)
  and `$dff01d` bit 2 (SOFT int enabled); and `NoSuperSwitch < 0` (the sync flag).
  Then it either enters `IntSchedule` (if `TDNestCnt<0`, i.e. not Forbid()den, and
  `SysFlags` has SAR) or runs deferred "Amiga" tasks through the exec private entry
  `$6e4` / `$d94` (2403-2417) then returns.
- **`Schedule` (`NewSchedule`/`IntSchedule` 2484-2527)**, `SetFunction(-42)`. Re-implements
  Exec's reschedule, but when it deactivates `MyTask` it **sets `DontSwitchEmul` with
  `st.b`** (2504-2506; comment 2506-2507 warns never to replace with `seq.b`) so that the
  next `ExitIntr` for the same task does not switch away mid-way.
- **`ex_LaunchPoint` (`NewLaunchPoint` 2371-2377)**: when `MyTask` is dispatched in again, clear
  `DontSwitchEmul`.
- **`NoSuperSwitch`** (counter in `MacEmul.asm:3232`; -1 means "Mac idle-able and
  preemptible", 0 or more means "do not switch"). Library calls from Mac context use
  `EJSRLIB/NJSRLIB` (macros.i) that wrap the call in `+1/-1`. `Wait()` called from Mac
  context is therefore legal and **really sleeps the task** (the sync disk/net/SCSI paths
  above). This is the one place ShapeShifter sleeps.
- Stacks: **no stack swapping**. `SuperState` returns the old SSP in `d0` (kept in `SysStack`);
  the Mac builds its own supervisor stack (`MemTop-$10000`, Patches 683-686) in `DoReset`.
  The user SP is saved as `InitialUSP` (1385) and put back at quit. Basilisk instead does
  `StackSwap` to the top of its RAM/ROM block (`main_amiga.cpp:366-371`) and runs the Mac in
  user mode, so its exception handler runs on that stack.
- FPU/context: `Scod060Patch1` (Patches 2127-2160) is the 68060 FPU frame save/restore
  (`fsave`/`frestore` with the FPU state test) used by the Mac task switcher; it is
  already listed in `docs/BACKLOG.md` as to-port.
- The fragility: ShapeShifter touches **private Exec offsets**: `$13b8` (Dequeue), `$6e4`,
  `$d94`, `$160` bit 6 (1887-1917, 2403-2417), `-52(a6)`, `SysFlags`, `TDNestCnt`,
  `$dff01d`. These match Exec 3.0/3.1; on 3.2 (Exec 47) they were not verified here. A
  hardware check is needed before copying any of it.

## 6. Idle behaviour: ShapeShifter does not sleep

Search results: the only `stop` instruction in the whole source is the crash blinker
(`MacEmul.asm:2166`). No path from the Mac idle loop (`GetNextEvent`/`WaitNextEvent`,
the Mac `Idle` vector, the SynchIdleTime hook) reaches `Wait()`. The Mac task spins at
priority -1: real Amiga tasks preempt it (so the Amiga stays responsive), but when the
Amiga is otherwise idle ShapeShifter uses 100% of the CPU. The "Mac is idle" information
is never produced. (The `Idle?` comment at Patches 2137 is the FPU state, unrelated.)
The 60 Hz CIA tick still fires, so an Amiga CPU monitor shows 100% in either case.
Amiga-side helpers sleep: the video refresher uses `Delay(RefreshRate)` in a loop
(`MacEmulVideo.asm` 2090-2125, checks `IsEmulActive`, `PointerBlank`).

Conclusion: ShapeShifter is *not* the benchmark for idle behaviour; Amitosh can be better.
This is item A1 below.

## 7. Clean quit and cleanup

Quit triggers (all set a flag; **nothing quits from inside the handler**):
`CloseWindow` IDCMP -> `EmergShutDown` (2855, `WindowServer`), a key sequence (2911), the
Mac `SysError` handler (`SysError1`, Patches 949-952) and `ProgSwitch` for NMI (2921). The
Mac side polls them at `OSEventAvail` (Patches 957-967): `tst.b EmergShutDown; bne PowerOff`,
but only when the Mac SR interrupt mask is 0 (959-961). So quitting happens from normal
Mac context at a safe moment.

`PowerOff` (2175-2220) and `Exit` (1638-1851):

1. `ResetVIA/ResetSCC` (real hardware only), clear `MacRunning`, `NoSuperSwitch` and
   `ss_MacRunning` (2178-2181).
2. **`UserState(SysStack)`** and `sp = InitialUSP` (2183-2187): the task is a normal Amiga
   user task again.
3. Save PRAM to file and write its icon if absent (2190-2224).
4. `Exit`: restore `CacheControl` (1638-1641); if traps installed: `Disable`, **copy 64
   vectors back into the real VBR table** (1650-1654), restore `ex_LaunchPoint`,
   `SetFunction` the Exec functions back (1656-1664), `Enable`, then **`Delay(2)`** to let
   in-flight interrupts drain (1668-1670).
5. Close the Time Manager and `timer.device`; Draco timer: set the reply port to
   `PA_IGNORE`, `AbortIO`, **spin until the request is `NT_REPLYMSG`**, then close
   (1688-1716). Remove SCC, VIA, CIA (stop timer first, 1717-1735) and VBL servers
   (1743-1749).
6. `DeleteDiskTask` (signals the subtask and waits on `SubtaskSet`), then close file disks,
   TCP, network, serial, audio, clipboard, SCSI, video, free ports (1750-1790). **ROM
   unprotect before free** (1781-1785); free Mac RAM; remove the semaphore with the
   `Forbid; RemSemaphore; ObtainSemaphore; ReleaseSemaphore; FreeVec; Permit` dance so any
   Amiga program still holding it finishes first (1787-1800); `FreeSignal`; `Unmap8K`;
   close libraries in reverse (1807-1860).
7. The error exits (`NoXExit` labels 1564-1627) all funnel into the same `Exit` chain, so a
   failure at any init stage unwinds exactly what has been set up (flags like
   `TrapsInstalled`, `VBLIntInstalled`, `TimerOpen` guard each step). All of it is written
   without 68020 instructions (`MACHINE 68000` at 1560).

Crash handling (the opposite of quit): no recovery. A real fault in Mac code is handled by
the Mac's own handler (bomb dialog); a wild write to the Amiga's memory kills the machine
and the Guru shows. `DebugMode` writes the dump described in section 4. `ExceptHandler`'s
task test keeps *other* tasks' faults on the Amiga's own Guru path.

## 8. Cooperating Amiga tasks

All are separate Exec tasks; all signal `MyTask` with `SubtaskSet`/`DTReadySet`/etc.
(`AllocSignal` bit chosen at 836-842) and wait for it on creation (`CreateDiskTask`):

| Task | Where | Cooperation |
|---|---|---|
| Disk task (ADD/AFD) | MacEmulADD.asm 160-222, 1029-1100; AFD 133-173 | Mac driver `Signal`s `DiskTask` and either returns "pending" (async) or `Wait`s on `DTReadySet` (sync); disk-change handlers `IntDiskChange` signal the task, only if `MacRunning` (1693-1704) |
| Clipboard | MacEmulClip.asm 75-130, 344 | `Signal`s, `ChangeHook` checks `MacRunning` (166) |
| Network | MacEmulNet.asm 583, 698-731, 811 | write/read ports; "exception" = `Signal(MyTask, NetworkSet)` |
| Serial | MacEmulSERD.asm 146-175 | `SetExcept` on main task |
| Video refresh | MacEmulVideo.asm 2090-2125 | `Delay(RefreshRate)`; reads Mac frame buffer; quit signalled via `RefQuitSet` |
| Audio | MacEmulSound.asm 483-691 | `audio.device`/AHI interrupts call the Mac sound interrupt at `$d80` under `NoSuperSwitch`; `FakeAudioInt` when no channels (2621-2625) |
| Third-party Amiga apps | shapesupport.i | semaphore + `ss_ExecMacProc` (1867-1917), runs at next `OSEventAvail` with Mac interrupts masked (`or.w #$0700,sr`, 1909) |

The pattern: Amiga-side tasks do the blocking work; the Mac task is told by `Signal` and
picks it up in an interrupt/softint server or at the next OS event call. The Mac task never
waits for its own subtasks except in synchronous I/O.

## 9. Comparison: Basilisk II AmigaOS (what Amitosh runs today)

| Aspect | ShapeShifter | Basilisk II Amiga | Cost/benefit for Amitosh |
|---|---|---|---|
| CPU mode | supervisor, native, all Mac supervisor code | user mode with virtual SR/supervisor bit; `tc_TrapCode` + privileged-instruction emulation (`asm_support.asm:262-1400`) | SS faster on privileged-heavy paths; Basilisk simpler and safer |
| Trap/A-line | hardware vector -> Mac table | trap -> frame rewrite (411-430) | see section 4 |
| Tick | CIA ICR interrupt, calls Mac directly | `tick_func` process, prio 5, `timer.device` 16625 us (`main_amiga.cpp:555-621`) -> `Signal(MainTask)` -> task exception -> faked frame (`asm_support.asm:212-231`) | SS has no task hop; Basilisk tick can only be delivered when `MainTask` (prio -1) is scheduled |
| Interrupt delivery | immediate if Mac SR unmasked, else dropped | queued in `InterruptFlags`, re-signalled when SR drops (`main_amiga.cpp:891-892`) | Basilisk never loses ticks, but is late under load |
| Priority | MyTask -1 | MainTask -1 (`main_amiga.cpp:363`) | same |
| Stack | native; SSP via `SuperState` | `StackSwap` into Mac RAM top (`main_amiga.cpp:371`) | |
| Idle | none | `idle_wait()` is **an empty stub** (`timer_amiga.cpp:145-148`), already called from the Mac idle hook (`emul_op.cpp:560-565`, only if `ReadMacInt32(0x14c)==0`) | free win, see A1 |
| Quit | flag polled from safe Mac point; ordered unwind | `QuitEmulator` (`main_amiga.cpp:403-440`); Ctrl-C calls it **from the task exception handler** (`asm_support.asm:233-254`) | BACKLOG: "Ctrl-C quit resets the Amiga" |
| Crash | Mac handler or dead | `crash_report` writes `PROGDIR:Amitosh.crash`, parks the task in `Wait(0)`, leaves AmigaOS running (`main_amiga.cpp:814-845`) | Basilisk/Amitosh is better here |
| Mac RAM/ROM | separate blocks, ROM page-aligned | one block, ROM at top (`main_amiga.cpp:268-287`) | |
| Low memory | PrepareEmul, optionally remapped to Fast | PrepareEmul only; `memset(8,0,0x2000-8)` (`main_amiga.cpp:332`) | Remap needs MMU |
| Hardware | none visible; ROM patched | none visible; ROM patched by Basilisk's emul-ops | |

## 10. What a native-68k design cannot do (no MMU) and how ShapeShifter copes

Both designs run the Mac in the same flat address space as the Amiga. Without an MMU
(Amitosh rule: nothing may require one):

- **No address translation**: Mac code sees real Amiga addresses. Mac RAM, ROM and fake
  chips can live anywhere; so the ROM is patched so Mac hardware pointers are
  `ChipFakeBase`-relative (the `$2800` block) and `$0-$2000` must be real memory
  (PrepareEmul). ShapeShifter copes by *finding* the Mac's addresses at boot
  (`MemBase`/`ROMBase`) and patching them into the Mac, not by mapping.
- **No hardware access trapping**: a Mac program poking `$50F00000` (VIA) or any
  unmapped address hits whatever the Amiga has there (or nothing). There is no bus-error
  emulation (`NewBusError` is a bare `rte`, 2313). ShapeShifter copes by patching ROM and
  well-known drivers; the Mac is not protected from itself and neither is the Amiga.
- **No ROM write-protect** (and no write-to-ROM faults): only with a 68040 MMU already on
  does ShapeShifter set WP bits (`DoProtectROM`, 1956-1977). On 060 it is forced off
  (769-771), without MMU also off (762-766). It *works around* a ROM write by a known OS
  (System 7.0.1 writes `ROM+$FFF5`) by letting it hit unprotected RAM (2702-2710).
- **No virtual memory, no 24/32-bit mode switching for the guest**: Mac OS VM needs
  MMU paging (`SwapMMU`, patched at `$dbc`, Patches `PatchStuff`); ShapeShifter runs 32-bit
  addressing only (`XPRam+$8a`, Patches 700) and leaves VM off.
- **No cacheability control**: the low 8 KB in Chip RAM stays slow. Optional MMU 8K remap
  (section 2.2 item 7) is the only mitigation, MMU-only. Without an MMU you keep it
  uncached or put up with Chip RAM speed; Chip DMA contention also steals cycles.
- **Cache coherency is manual**: every patched code byte needs `CacheClearU`
  (1507, plus after each patch pass); DMA drivers (SCSI/disk) must flush. 68040/060 copyback
  makes it worse (NOCOPYBACK pref, 1530-1533).
- **Isolation**: nothing prevents Mac code corrupting AmigaOS. ShapeShifter's mitigations
  are `MyTask` checks in handlers, `ChipFakeBase` in location 0 (2713), and stack limit
  suppression (`$110`).

## 11. What Amitosh should adopt

Tagged as speed (S), stability (T), compatibility (C). Effort and risk are my estimates.

### A. Low effort, high value (do first; Basilisk architecture unchanged)

- **A1. Idle sleeping (S).** ShapeShifter has none; Basilisk has the hook, unimplemented
  (`timer_amiga.cpp:145`, `emul_op.cpp:560`). Do not just `Wait(IRQSigMask)`: IRQSig is
  *also* in the task's exception mask (`SetExcept`, `main_amiga.cpp:344`), and Exec
  dispatches exception signals to the handler rather than satisfying `Wait`.
  Use a **second signal** (`IdleSig`) that `TriggerInterrupt()` also sets, i.e.
  `Signal(MainTask, IRQSigMask|IdleSigMask)` (`main_amiga.cpp:540-543`, and 892), and have
  `idle_wait()` do `SetSignal(0,IdleSigMask)`, re-check `InterruptFlags` and the Mac event
  queue, then `Wait(IdleSigMask)`. Clear-then-check-then-wait avoids a lost wakeup. The 60 Hz
  tick wakes it every 16 ms anyway, so this alone takes an idle desktop from 100% to a few
  percent. Needs a hardware check that the 060 and PiStorm do not lose time
  (Time Manager) when sleeping; it also helps battery/heat on PiStorm hosts.
  Backlog: "CPU stays at 100 % on the idle Mac desktop".
- **A2. Interrupt latency: signal from the interrupt, not through a process (S/C).**
  Replace the `tick_func` process (prio 5, `timer.device` reply -> `Signal`) by what
  ShapeShifter does: a CIA ICR vector or the VBlank server (849-896, 973-981) whose only
  job is `InterruptFlags |= 60HZ; Signal(MainTask, IRQSigMask|IdleSigMask)`.
  `Signal` is interrupt-safe. Removes a task switch and a `timer.device` round trip from
  every tick and removes the process that must also be shut down at quit (one handshake
  less in `QuitEmulator`). Use `EClockFrequency/60` for the divisor as SS does (889-891) instead
  of a fixed 16625 us (Basilisk comment says 60.15 Hz is intended; either needs a one-line
  decision, a real Mac tick is 60.15 Hz). Keep Basilisk's *queued* flag semantics: they
  never lose a tick, unlike SS (2597-2601).
- **A3. Clean quit (T).** Copy ShapeShifter's pattern: the exception handler must **only
  set a flag** (and wake the task); the actual quit runs from Mac context at a safe point
  (the interrupt-return path `EMUL_OP_IRQ` or the `OSEventAvail` equivalent, mirroring
  Patches 957-967) while interrupts are masked, on the Mac stack, in the *normal* control
  flow. The present `ExceptionHandlerAsm` calls `_quit_emulator` straight from the
  exception (`asm_support.asm:233-254`), i.e. while the task is inside `Exception`
  dispatch, on the swapped stack, with tick process and timer.device live. That is a very
  likely reason for the "Ctrl-C resets the Amiga" backlog item (not verified).
  Also adopt: restore `OldCacheStatus` (SS 270-276, 1638-1641); `Delay(2)` after unhooking
  and before freeing (1668-1670); abort-and-wait on outstanding `timer.device` requests
  (`CheckIO/AbortIO/WaitIO`, which Basilisk's `tick_func` already does); remove public
  semaphores/ports under `Forbid` so late users finish; save PRAM at exit; free in strict
  reverse order with a per-step "installed" flag so every error path uses the same unwind.
- **A4. Singleton semaphore (T).** Add a `FindSemaphore` check at start so a second
  Amitosh cannot start over the first; ShapeShifter does it first thing (281-290). Also
  worth exporting the `ss_MacRunning` semaphore (shapesupport.i) later for Amiga/Mac
  integration tools. `docs/GUI.md` or the watchers can use it as the running flag.
- **A5. Machine/ROM checks as SS does (C).** Verify ROM version word `$067C` plus the
  checksum, and warn but allow on checksum mismatch (1121-1155); detect 68040-unsafe ROM at
  offset `$186` (1121-1130) to decide FPU/line-F routing and data-cache policy.

### B. Medium effort, needs measurement on hardware

- **B1. 68060 FPU frame patch and Thread Manager (C).** Port `Scod060Patch1` (Patches
  2127-2160) plus the preemptive thread tick: `ThreadPreEmptive` at VBL, fake level-1
  interrupt in the exit path (2421-2428, 2723) (already in `docs/BACKLOG.md`).
- **B2. Line-F/FPU vector policy (C).** SS routes Line-F and FPU vectors only when the ROM
  is 68040-compatible *and* not 060 (1415-1432). Basilisk's `dofline` (`asm_support.asm:432`)
  and `doTrapFPU` (361) take every one. Compare on the A4000/060 with
  68060.library; decide per CPU.
- **B3. Optional 8K low-memory remap (S).** Only when an MMU is *already enabled*
  (`GetMMUProc` check, SS 348-381). Cacheable write-through Fast RAM for Mac low memory
  helps every OS global access. Must stay optional (project rule), tested on 68040 and 060;
  Vampire/PiStorm behaviour is unknown (DESIGN.md says to measure first).
- **B4. Reuse ShapeShifter's measured calibration (C).** `ProcessorSpeed` (2227-2286)
  times DBRA loops against `ReadEClock` and puts the result in the Mac's `TimeDBRA` variables
  so driver delay loops are right on a 68060 or PiStorm that runs 10x faster than a IIci. Check
  what Basilisk patches into the same slots before copying.
- **B5. Crash reporting stays Amitosh's own (T).** Basilisk's `crash_report`
  (`main_amiga.cpp:814-845`: file, then park, AmigaOS keeps running) is better than SS's
  `CoreDump`. Add SS's `NoSuperSwitch`-style guard only if supervisor-mode ever lands.

### C. Architectural question (decide with data, not by default)

ShapeShifter's supervisor-mode model removes all per-trap and privileged-instruction cost,
but it works by patching Exec internals (`ExitIntr`, `Schedule`, private offsets in section 5), takes
interrupt context seriously (Mac code runs inside Amiga interrupts), and needs a verified
Exec 3.2 layout before it could be trusted. Basilisk's user-mode model is portable and
survives AmigaOS updates but pays for every privileged instruction. Suggested
experiment rather than a rewrite: profile Basilisk in Amitosh on the 060 with the existing
trace build (`AMITOSH_TRACE`) to count how many traps/privileged instructions per second
a Finder session executes, then compare against SS on the same machine ("BENCHMARKS against
ShapeShifter" in BACKLOG). Only if privileged emulation is > ~10-15% of CPU is a
supervisor-mode port worth designing. Until then A1-A5 and B1-B4 give most of the win.

## 12. Open questions needing hardware

- Does `SuperState` + patched `ExitIntr` work on Exec 47 (3.2)? SS's offsets are for <=3.1.
- On PiStorm (Emu68) and Vampire: does `movec pcr`/`cpusha`/`pflusha` exist? (SS runs
  them unconditionally on 040+ when MMU/ROM-protect are on: 2109-2135.)
- Real cost of tick delivery latency under load in Basilisk vs SS (measure with
  `Microseconds` / a Mac timing test while a CPU-bound Amiga task runs at priority 0).
- What exactly `PrepareEmul` leaves in `mh_Lower` on OS 3.2 (BACKLOG; SS comment at
  PrepareEmul.asm 431-434 explains `$1000`).
