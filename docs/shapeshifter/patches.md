# ShapeShifter 3.11 ROM and system patches versus Amitosh (Basilisk II)

Study of `upstream/shapeshifter/src/MacEmulPatches.asm` (3518 lines) plus the parts of
`MacEmul.asm` that decide CPU/ROM handling, compared with `src/basilisk/rom_patches.cpp`,
`rsrc_patches.cpp`, `emul_op.cpp`, `macos_util.cpp` and the Amiga side
(`AmigaOS/asm_support.asm`, `main_amiga.cpp`, `timer_amiga.cpp`). Read-only; nothing was
built or run, nothing was tested on hardware. Line numbers are for the files as they stand
(Latin-1 sources, comments partly German). Statements marked **(inferred)** are my reading of
the code, not something I observed running.

Companion to `docs/SHAPESHIFTER-PORT.md` section 4, which covers the same ground more briefly.
Where I disagree with it, section 6 says so.

## 1. The two designs are different, which changes what "missing" means

| | ShapeShifter | Amitosh (Basilisk II AmigaOS port) |
|---|---|---|
| Where Mac code runs | Amiga task in **supervisor mode** (`MacEmul.asm:1380-1384`: `SetTaskPri -1`, `SuperState`), with its own Amiga VBR copy (`:1394-1405`) | Amiga task in **user mode**; privileged instructions are trapped and emulated (`asm_support.asm:534-660`), unhandled ones crash (`main_amiga.cpp:896-900`) |
| How ROM hooks reach native code | ROM bytes rewritten to `jsr`/`jmp` into 68k routines in the same binary (`MacEmulPatches.asm:197-208` and throughout) | ROM bytes rewritten to `$71xx` EMUL_OP opcodes, which raise an illegal-instruction trap into C (`main_amiga.cpp:848-893`, `emul_op.cpp:57`) |
| ROM location | patched at fixed byte offsets, mostly without a signature check | found by byte signature in a window (`find_rom_data`, `rom_patches.cpp:74`) with the ROM label (ROM15, ROM22 ...) in a comment |
| Mac traps | replaced after the fact with `SetOSTrapAddress` (`dc.w $a247`, `:768-852`) | emul-op patch inside ROM code, trap table entries installed from `InstallDrivers` (`rom_patches.cpp:709-760`) |
| Caches | explicit `CacheClearU` after each patch, and real cache traps (`HWPriv`, `CacheFlush`) re-implemented | `FlushCodeCache` = `CacheClearE` (`main_amiga.cpp:491-494`), `movec cacr` and `cpusha` emulated (`asm_support.asm:1296-1340`) |

Consequence: a long list of ShapeShifter patches exists only because the Mac ran in supervisor
mode on real cache hardware (VBR writes, `fsave` frame layouts, MMU probes, `PTEST`). Basilisk
removes many of them by construction. The remaining question for each item is whether the
Basilisk mechanism already covers the failure the patch prevented.

## 2. ROM version detection and supported ROMs

ShapeShifter, `MacEmul.asm`:
- File size must be exactly `$080000` (512 KB) or `$100000` (1 MB), otherwise a requester
  (`:719-726`, `ROMSizeExit :1612`).
- Version word at ROM+8 must be `$067c` (32-bit-clean Mac II family), otherwise
  `ROMVersionExit` (`:1121-1123`). ROM+18 is stored as `ROMSubVersion` (`:1125`).
- 68040 compatibility is detected by looking at the cache-setup code: if the long at
  `ROMCacheStuff+2` (ROM+$188) is `$00003919` the ROM is *not* 040 aware, `ROMIs68040Comp` is
  cleared and, on a 68040 or better, `FixROMFor68040` is set (`:1126-1131`). That flag turns
  the Amiga data cache **off** for such ROMs (`:1520-1527`).
- Checksum is verified (`:1134-1160`); a mismatch only asks the user.
- `PatchROM` returns `ROMNotUsable` when four signatures fail: the machine record
  (`$dc000505 $3fff0100`, `:240-255`), the IRQ patch site (`:320-330`), the "misc" patch site
  (`:331-340`) and the ADB init loop (`:436-451`).
- Sub-version special cases in the code: `$15` is rewritten to `$13` in the header byte when
  the CPU is below 68040, because the 1 MB ROM then raised "uninstalled trap" through its
  `lodr`/`lpch` resources (`:183-195`, comment "Deep Magic"); `$11` is excluded from the "FPU
  optional" machine-record change (`:265-269`); "ROMs from `$27` on" delete the Ethernet
  sResource (`:594-602`); `$22` and `$17` appear only in `src/changes` (V1.14 "sub-version $22
  runs", 3.0c "sub-version 17 ... not recommended").
- Supported in practice: the 512 KB IIci-layout ROM and the 1 MB Quadra-layout ROMs. Offsets
  such as `ROMVBRPatch2 = $8d200`, `ROMPTESTPatchL = $87000`, `ROMEtherPatch = $a68e2` are
  hard-coded for 1 MB only (guarded by `ROMSize == $100000`, `:538, :594, :603`). Mac OS 8
  requires the 1 MB ROM (`src/changes`, 3.10).

Amitosh/Basilisk: `CheckROM` accepts `$067c` (and the classic `$0276` in non-real-addressing
builds), `rom_patches.cpp:830-841`. 512 KB vs 1 MB is distinguished by `ROMSize` inside
`patch_rom_32`; the comments list ROM10/11/13/15/19/20/22/23/26/27/32 as covered
(`rom_patches.cpp:1287-1700`). Amitosh's first boots used ROM `420DBFF3` (Quadra 700/900,
BACKLOG M1). Basilisk is the wider net; it never looks at `ROM+18`.

Not in Amitosh: the `FixROMFor68040` rule (data cache off for non-040-aware ROMs), the
checksum test, the sub-version `$15` -> `$13` rewrite for 68030 (`MacEmulPatches.asm:183-195`).

## 3. Patches applied to the ROM (`PatchROM`, `MacEmulPatches.asm:173-646`)

"Basilisk" column: where Amitosh does the same job, or "none".

| What / where (ROM offset) | Why | Line | Basilisk |
|---|---|---|---|
| Reset vectors at 12/16/$2c and `ROMEntry-6` jump to `DoReset` | own startup: PRAM init, MemInfo, MachDef registers, no MMU | 197-208, 692-757 | `EMUL_OP_RESET` at `$8c` (`rom_patches.cpp:1248-1253`, `emul_op.cpp:84`) |
| NOP the cache-off code at `$186` and any `$4e92301f` in `$4400-$4500` | ROM must not turn Amiga caches off (PRAM byte `$8a` negative on ROMs >= `$27`) | 205-222 | `$190` EnableExtCache only (`rom_patches.cpp:1414-1417`); `movec cacr` is ignored by emulation, so equivalent |
| NOP `$1a6` (`ori #$2700,sr` + `move sr`) | reset must not mask interrupts | 224-227 | n/a (user mode) |
| `rts` at `$9a0`/`$9c0`/`$a30` | skip SCSI, IWM, SCC hardware init (SCC only without real SCC) | 228-239 | "Don't init SCC/IWM/SCSI/ASC" (`:1380-1411`) |
| Machine record: found by signature, ModelID -> 14 for 1 MB ROM in Mac OS 8 mode; FPU flag "optional" when no FPU (not `$11`); ChipDef bases -> ROMBase and a fake chip area (`ChipFakeBase`); ASC, VIA, SCC pointers; VideoDef base = Amiga screen; SlotDef set | tells the ROM what machine it is, and removes NuBus slots | 240-306 | UniversalInfo found by signature (`rom_patches.cpp:1201-1216`), NuBus slots off, ModelID from prefs, FPU optional (`:1242-1246`); no VideoDef rewrite (see `SHAPESHIFTER-PORT.md` 2.1) |
| SysZone start/limit at `$50a` -> `MemBase`, `+$1800` | system zone at the start of Mac RAM | 307-312 | `REAL_ADDRESSING` branch `$50a` (`:1441-1448`) |
| `$1ca` -> `jsr PatchTraps` (+ `$9a96` continuation) | install trap replacements after the ROM's own trap table build | 314-319, 760-873 | trap patches done through emul-ops and `InstallDrivers` |
| `$23a`/`$23c` -> `jsr PatchIRQ` | switch Mac interrupts on, start CIA timer, set `MacRunning` | 320-330, 875-899 | `$9bc4`/`$a296` -> `EMUL_OP_IRQ` (`:1822-1836`) |
| `$2ca`/`$2cc` -> `jsr PatchStuff` | `JSwapMMU` vector, Amiga-mouse `SetCursor` | 331-340, 905-920 | none (no MMU swap) |
| `$2a38` SysError wait loop | allow emergency shutdown during a bomb | 341-345, 949-957 | none |
| `$b418` OSEventAvail | per-poll hook: `EmergShutDown`, NMI (`ProgSwitch`), `CheckClip`, `ExecuteAT` | 346-350, 959-987 | none (see `SHAPESHIFTER-PORT.md` 4.2, clipboard and MacHandler) |
| `$bb8c`, `$efde` WaitIO | emergency shutdown plus drive completion polling (`AFD/ADD WaitComplete`) | 351-358, 1732-1760 | none |
| `$113e` InstallDrvrs | install ADD, IPP, AFD, AppleCD after ROM drivers | 360-364, 925-934 | `EMUL_OP_INSTALL_DRIVERS` (`:1572-1574`) |
| `$25f4` NOP | do not set VBR to 0 | 365-368 | `movec vbr` emulated (`asm_support.asm:1090-1190, 1265-1290`) |
| copy Sony DRVR 4, SERD 0 over ROM drivers; sound DRVR 3 `SndDrvrPatch` | own floppy, serial, sound drivers | 369-409 | `rom_patches.cpp:1718-1747` (Sony, SERD, Disk, AppleCD) |
| Slot sResources copied to ROM end, slot CRC recomputed | own video/Ethernet card | 410-435 | `slot_rom.cpp`, `rom_patches.cpp:1506-1512` |
| ADB init loop `btst #5,$15d(a3)` -> `bclr` (no wait for interrupt) | ADB init would wait forever | 436-451 | InitADB VIA writes removed (`:1585-1620`) |
| `$a2a8` VBL NOP | VBL handler would otherwise run twice | 452-454 | n/a |
| `$6498`, `$b990`, `$269f8`: pointer tests against ROMBase replaced by `cmp2.l ROMLimits` | ROM is not at its original address | 455-469 | none **(see 5.1)** |
| `$1b8f4` ResLoad -> `ResLoadPatch` | hook for resource patches | 470-474, 1845 | `vCheckLoad` emul-op (`:1784-1796`) |
| `$800` speed test replaced by four `move.w #x,TimeDBRA/TimeSCCDBRA/TimeSCSIDBRA/TimeRAMDBRA` with **measured** values | Mac timing loops depend on `TimeDBRA` | 475-490 + `MacEmul.asm:2224-2281` | **constant 10000** (`rom_patches.cpp:1423-1438`) |
| `$ccb4` NOP, `$db6a`/`$dbf8` -> `BERRPatch1/2` | do not overwrite SysBase at address 4; validate handles and zones with `TypeOfMem` instead of a bus error | 491-502, 1690-1730 | `$ccb4` yes (`:1464-1468`); BERR none |
| `$2e29a` InitCursor NOP in Amiga-pointer mode | hide Mac cursor | 503-509 | n/a |
| `.EDisk` DRVR `$33`: clear scan end `$e00000` | do not scan Amiga memory for RAM disks | 510-531 | same (`:1705-1716`) |
| `$87000-$87800` BlockMove `PTEST` -> `jmp PTESTPatch` (`cpusha bc; moveq #0,d0; rts`), SANE PACK 4 (two copies) likewise | 040/060 `PTEST` is a privileged MMU op and BlockMove needs a cache push | 532-592, 649-657 | `EMUL_OP_BLOCK_MOVE` -> `FlushCodeCache` (`:1668-1694`, `emul_op.cpp:551-553`) |
| Ethernet sResource delete (`SDeleteSRTRec` -> `moveq #0`) at `$a68e2` | ROMs >= `$27` would drop the Ethernet card | 594-602 | none (Amitosh slot ROM different) |
| `$8d200` (+8) `movec vbr,a0` -> `sub.l a0,a0` | FPSP in 1 MB ROM must not write the Amiga VBR | 603-614 | handled by `movec vbr` emulation |
| `$71f0` SCSI load: boot only from disks | do not boot from scanners/CD | 615-627, `SCSILoadPatch` | SCSIDispatch replaced wholesale (`:1778-1782`) |
| `$4234` absolute `$50f1a101` access | hardware access | 628-634 | same (`:1387-1395`) |
| `$4f14a` do not replace `MemoryDispatch` with an unimplemented trap | VM stub | 635-640 | same (`:1696-1703`) |

Anything Basilisk does that ShapeShifter does not (for context, not an action item): replace
Time Manager, ClkNoMem/XPRAM, DebugUtil, SCSIDispatch, PowerOff, PutScrap/GetScrap, InitMMU
patches (`rom_patches.cpp:1293-1360, 1751-1812`).

## 4. Patches applied to the running system

### 4.1 Trap table replacements (`PatchTraps`, `:760-873`)

All through `SetOSTrapAddress` unless noted: `WriteParam $a038`, `ReadDateTime $a039`,
`SetDateTime $a03a`, `InitUtil $a03f` (chained), `ReadXPRam $a051`, `WriteXPRam $a052`,
`StripAddress $a055` (rts), `InsTime/RmvTime/PrimeTime/Microseconds $a058/9/a/$a093` (own
Time Manager on `timer.device`, `:1060-1330`), `PowerOff $a05b`, `SwapMMUMode $a05d`,
`ADBOp $a07c` (emulated ADB keyboard and mouse, `:1336-1456`), `DebugUtil $a08d` (not on DraCo,
`:1458-1527`), `Translate24To32 $a091`, `HWPriv $a198` (chained), `CacheFlush $a0bd`,
`SCSIDispatch $a815`, `PutScrap $a9fe`, `DebugStr $abff` (Amiga requester).
Also `MemInfo`, `$cb1` (no MMU), `$1ef4/$1ef8` memory sizes.

Basilisk: Time Manager, ADBOp, DebugUtil, SCSIDispatch, PutScrap, PowerOff replaced (same
list, different mechanism); **no `CacheFlush $a0bd`, no `HWPriv $a198`**, no `DebugStr`, no
`StripAddress`.

### 4.2 Resource patches via `ResLoadPatch` (`:1845-1992`), keyed on type and ID

| Resource | What | Why | Line | Basilisk `rsrc_patches.cpp` |
|---|---|---|---|---|
| `ptch 26` | absolute `$40833610` -> `ROMBase+$33610` (trap `$ABC4`) | ROM not at `$40800000` | 1995-2025 | yes, 181-193 |
| `ptch 420` | 7.5: NOP the `$a030 ... $c06efef6` sequence; 8.0: NOP two words | **turn Virtual Memory off** | 2027-2076 | **none** |
| `scod -16463/-16464` (Process Manager) | 060: replace `fsave -(sp); tst.b (sp)` and `frestore (sp)+; rts` with `Scod060Patch1/2`; all CPUs: `move.l #$4e22,d0; SysError` -> `ForcedQuitPatch` (deferred task, `JDTInstall` via `$d9c`) | 060 FPU frame, forced quit (Cmd-Opt-Esc) | 2078-2134 (060 code 2136-2177, forced quit 2179-2194) | **none** |
| `gpch 669` / `lpch 63` (Thread Manager, only if `Has68060`) | four context switch routines rewritten (non-FPU/FPU x non-FPU/FPU), 7.x and 8.x variants; 8.x variant also saves/restores Mixed Mode Manager context through trap `$aa59` selectors 3/4; `ThInitFPUPatch` fixes FPU init | 060 FPU frame in thread switch | 2200-2631 | **none** |
| `lpch 24` | NOP the three `$a247` trap replacements after `moveq #$59` | do not replace Time Manager | 2633-2663 | yes, 237-253 |
| `lpch 31` | WaitIO -> `MacWaitIO` (two code shapes) | emergency shutdown and drive poll | 2665-2706 | partial: SCSI manager and VIA parts (254-281), not WaitIO |
| `gpch 750` (only CPU >= 040) | BlockMove `PTEST`: NOP the `beq`, keep `cpusha` | no `PTEST` on 040/060 | 2708-2742 | yes (`EMUL_OP_BLOCK_MOVE`), 219-235 |
| `gpch 16` | 7.5.1 `KeyTrans()`: mask bug (`jsr Gpch16Patch`) | key release bug | 2744-2780 | **none** |
| `gpch 650` | no `SonyVars` access (7.5.2, 7.5.3, 7.5.5, 7.6, 8.0 variants) | no real floppy controller | 2782-2843 | none; instead writes a fake `$134 = $deadbeef` (`sony.cpp:273-274`) **(see 5.6)** |
| `PTCH $067c` | NOP interrupt-4 VBR write; NOP SCSI manager install (`moveq #$15 / $a647`); **relocate five `$4088xxxx`/`$40xxxxxx` absolute ROM addresses and rewrite a SANE ROM-range check for ROM `$15`** | no VBR, own SCSI, ROM at a different address | 2845-2923 | **none** (only classic `PTCH 630`, 154-180) |
| `snth 1`, `snth 5`, `sift -16563` | ASC/EASC emulation for Sound Manager 2.x/3.0 | own audio | 2925-3088 | replaced by one `sift` rewrite and `thng` flags (`rsrc_patches.cpp:282-305`) |
| `boot 2`, `boot 3` | NULL handle to a safe area; boot stack pointer (`Boot3Patch`: 3/4 of RAM) | system writes through location 0 | 3090-3179 | yes, 92-153 (`FIX_BOOTSTACK`) |
| `ltlk 0/2` | LocalTalk: no SCC polling, measured speed tests | no SCC | 3181-3343 | whole LocalTalk disabled (`:332-342`) |
| `scrn 0` | screen base address | video | 3345-3366 | not needed (own slot ROM) |
| `ccod 23` | AppleScript extension bug | clear byte 6(a3) | 3368-3409 | **none** |
| `inst -19069` | NOP `Microseconds` replacement (QuickTime 2.0) | keep own Microseconds | 3411-3440 | yes, 306-318 |
| `ppci` -16409 | restore `SCSIDispatch` at `$e54` | PowerPC card driver reset it | 1960-1963 | n/a |
| `GetIndResource`, `Get1IndResource` for `dnrp` | MacTCP DNR hook | MacTCP emulation | 1792-1843 | none (network doc) |

Amitosh has these that ShapeShifter lacks: `PTCH 630` and `ptch 34` (classic ROMs), `DRVR -20066`
(.Infra), `DRVR 41` (ROM85 pointer in 8.0/8.1), `lpch 31` SCSI manager, `idle` patch
(`rsrc_patches.cpp:57-82`).

## 5. 68040/68060 specific handling in ShapeShifter

### 5.1 ROM and cache model

- Amiga data cache disabled for non-040-aware ROMs (`MacEmul.asm:1520-1527`), copyback
  disabled with the `NOCOPYBACK` tool type (`:1529-1535`, template `:3119`).
- Caches flushed with `CacheClearU` after every patch run; each resource patch ends in
  `CacheClearU` (e.g. `:1990`, `:2019`, `:2069`).
- ROM write-protect through the 040 MMU (`DoProtectROM`, `MacEmul.asm:1953-1972`) and a
  `NewBusError` that returns (`:2312`); cleared on 060 (`:759-761`, `src/changes` 3.1h) and
  without MMU. Amitosh must not require an MMU (CLAUDE.md), so this is out of scope.
- Low 8 KB remapped to cacheable fast RAM when an MMU exists (`DoRemap8K :1998-2040`); out of
  scope (no MMU rule), but note that without it Mac low memory lives in whatever PrepareEmul
  left at address 0.
- Super Bypass off on 060 (`:1537-1548`, changes 3.11). **Amitosh already does this**
  (`asm_support.asm:125-146`, `main_amiga.cpp:328-330`).
- `PTEST` removed from BlockMove and SANE (above); both Amitosh and ShapeShifter do it.
- Trace/illegal/CHK/TRAPV/format vectors, TRAP #0-15: pointed at `ExceptHandler`
  (`MacEmul.asm:1403-1465`, `:2322-2335`) which dispatches to the Mac's own low-memory vector
  for the Mac task and to the saved Amiga VBR table for any other task. Line-F and the seven
  FPU exception vectors are hooked **only when the CPU is not a 060 and the ROM is 040 aware**
  (`:1428-1438`): then the Mac ROM's own FPSP serves 040 FPU emulation. On a 060 the vectors are
  left alone and `68060.library` serves unimplemented FP and integer instructions
  (`ROMVBRPatch2 :603-614` keeps the ROM's FPSP init from touching the Amiga VBR).

### 5.2 FPU: 68881/68882 versus 060 emulation

- `HasFPU` from `AFB_68881` (`MacEmul.asm:343-344`); no FPU -> machine record "FPU optional" and
  the `HWCfgFlags` FPU bit cleared in `DoReset` (`:263-269`, `:737-741`). Option "do not use
  FPU" exists for 060 (changes 2.0e/2.0k).
- Real 68040/060 `fsave` and `frestore` are privileged and use frames that differ in size and
  layout from the 68881 (idle 4 bytes on 040, 12 on 060, busy up to 96). The ROM and the System
  assume the 040 shape. ShapeShifter fixes this only on the 060, in three places:
  `Scod060Patch1` (`:2136-2170`) does `fsave`, and if byte 2 of the frame says "not null" saves
  `fp0-fp7`, `fpiar`, `fpsr`, `fpcr` by hand plus a `-1` "busy fake longword", then switches
  integer context itself (`3$` helper); `Scod060Patch2` (`:2171-2177`) builds a null frame for
  `frestore`; the four `Th*` routines (`:2352-2620`) do the same inside the Thread Manager,
  with separate bodies for 7.x (`Th*Patch`) and 8.x (`Th*Patch2`, which also saves the Mixed
  Mode Manager context, `$aa59` selectors 3 and 4, `:2444-2480`).
- `ThInitFPUPatch` (`:2620-2626`) skips FPU register clearing for new threads when the thread
  has no FPU flag.
- Changes history: 3.1a "68060 FPU problems fixed", 3.1h "Problems with Thread Manager on 68060
  fixed", 3.2a "Pre-emptive threads fixed for external FPUs", 3.0c "FPU exceptions intercepted on
  the Mac side".

How Amitosh sees this **(inferred)**: user-mode Mac code cannot run `fsave`/`frestore` on 040/060, so
`asm_support.asm` emulates two forms of each: `fsave -(sp)` and `fsave xxx(a5)` write the fixed
4-byte idle frame `$41000000` (`:824-852`), `frestore (sp)+` and `frestore xxx(a5)` do nothing
beyond skipping the instruction (`:856-884`). `doTrapFPU` (`:361-368`) masks FPU exception
enables, matching 3.0c. Because the frame is always "idle, non-null, 4 bytes", the Mac's own
040-style save code should save `fp0-fp7` itself and never see a 060 frame layout. The Mac OS 8
Finder reached the desktop on the 060 guest (BACKLOG M1), consistent with this. Gaps that would
remain: any other addressing mode of `fsave`/`frestore` crashes through `PrivViolHandler`; and
the thread switch routines have not been exercised with an FPU application.

### 5.3 Self-modifying and generated code

ShapeShifter's guards, in order of coverage:
1. Per-patch `CacheClearU` (all resource patches; `MacEmul.asm:1512`).
2. `CacheFlush $a0bd` trap -> `CacheClearU` (`:1563-1572`); `HWPriv $a198` selectors 0-6 and 9
   mapped onto `CacheControl`/`CacheClearE` (`:1575-1688`), with `FlushCodeCacheRange`
   flushing the whole I cache.
3. BlockMove: `PTESTPatch` ends in `cpusha bc` (`:649-657`).
4. `NOCOPYBACK` as a user-visible escape hatch.

Amitosh: 3 (`EMUL_OP_BLOCK_MOVE`), 1 (`FlushCodeCache` in every patch), `movec cacr` writes
clear caches (`asm_support.asm:1296-1308`), `cpusha dc` and `cpusha dc/ic` clear caches
(`:1323-1339`). Missing: 2 as traps (the ROM's own `HWPriv` code runs instead, and uses
whatever privileged cache instructions the ROM uses; **forms other than `movec cacr` and the
two `cpusha` opcodes (for example `cinva`, `cpushl`, `cpushp`) are not emulated and would hit
`PrivViolHandler` and crash** (inferred from `asm_support.asm:622-625`; not checked against
the actual ROM), and 4.

### 5.4 Unimplemented-instruction handling

- ShapeShifter: none of its own. 68060 integer (`movep`, 64-bit mul/div, `cas2`) and FP
  unimplemented instructions go to `68060.library` because the 060 vectors are left alone
  (above). The `TRAPV`/`CHK`/`Trace`/`Illegal` vectors go through `ExceptHandler`.
- Amitosh: `$71xx` words are EMUL_OPs (`IllInstrHandler`), other illegal instructions crash
  with a report; F-line exceptions that `68060.library` or `68040.library` did not consume are
  forwarded to the Mac's `$2c` vector (`asm_support.asm:429-447`). `movep`, 64-bit multiply and
  `cas2` are therefore not an Amitosh problem as long as the library is installed
  (DESIGN.md says so), but a 68020/030 without the library hits them directly (no change from
  Basilisk).

## 6. Where this changes the existing port plan

`docs/SHAPESHIFTER-PORT.md` 4.1 ranks the `scod` and Thread Manager patches "very high".
Reading the Amiga side first changes that:
- On 060, ShapeShifter patched real `fsave` frames. Amitosh never produces a real frame
  (section 5.2), so the frame-layout crash they prevented may not occur: the frame is always
  idle-non-null, so the Mac should save the FP registers itself. **Test first** with two FPU-using Mac applications and a context switch before porting 1400 lines of
  assembly.
- What `scod` does that Amitosh may still need: the forced-quit fix (`ForcedQuitPatch`) and the
  Process Manager integer-context switch is untouched in Basilisk anyway.
- `PTCH $067c` (item 1 below) is not in the older doc's top list and is the item I would verify
  first, because it is a correctness issue for any 1 MB ROM whose patch resource contains
  `$40800000`-relative constants, independent of CPU.

## 7. Speed related patches

ShapeShifter has no idle-time patch: the Mac task runs at priority -1 (`MacEmul.asm:1380`) and
Amiga multitasking simply runs around it; it never yields when the Mac is idle. Basilisk has
the Mac-side hook (`patch_idle_time`, `rsrc_patches.cpp:57-82`, `EMUL_OP_IDLE_TIME`,
`emul_op.cpp:560-565`), but `idle_wait()` is empty (`timer_amiga.cpp:145-148`) and `idlewait`
is never set, hence the 100 % CPU in the BACKLOG. That is an Amitosh job, not a port.

Items that are ShapeShifter speed work:
- Measured TimeDBRA values (`MacEmul.asm:2224-2281`) versus Basilisk's fixed 10000
  (`rom_patches.cpp:1423-1438`): affects every `Delay`-style busy loop in drivers and
  applications, not throughput.
- `MacWaitIO` (`:1732-1760`): lets the Amiga run the disk task instead of spinning.
- QuickDraw acceleration `BitBlt $1a00` / `FastLine $1c70` / FillRect / InvertRect through
  CyberGfx (`MacEmulQDAccel.asm`; installed from `PatchAfterFinder`, `:938-943`); covered in
  `SHAPESHIFTER-PORT.md` 3.4.
- Own `Microseconds` on `timer.device` (`:1309-1327`): Amitosh equivalent.
- `OSEventAvail` hook doing `ExecuteAT`: bridges Amiga-to-Mac calls without polling.
- No disk cache, no Memory Manager shortcut and no `Delay` trap shortcut exists in
  `MacEmulPatches.asm` (searched: no `Delay`, `a03b`, zone or cache patches beyond the above).
  "Memory manager" work is limited to `BERRPatch1/2` (robustness) and the SysZone placement.

## 8. Mac OS 7.x and 8.x specifics, collected

| System | Patch |
|---|---|
| 7.0.1 | LocalTalk crash (`ltlk`), boot disks "will no longer crash" (changes 2.0k) |
| 7.1 | `ptch 26` ABC4; "System 7.1 runs again" (1.14) |
| 7.5 | `ptch 420` VM, `gpch 750`, `boot 2/3`, `lpch 24/31`, `sift` Sound Manager 3.0 |
| 7.5.1 | `gpch 16` KeyTrans |
| 7.5.2 - 7.6 | `gpch 650` (four code shapes), PTCH `$067c` |
| 8.0 | `ptch 420` second shape, `gpch 650`, thread patch variants (`Th*Patch2`, MMM context), MacOS-8 ModelID 14 for 1 MB ROM (`:261`), Finder file copy fix (3.11), Super Bypass off |
| QuickTime 2.0 | `inst -19069` |
| AppleScript | `ccod 23` |

## 9. Prioritised port list

Effort S/M/L = under a day / a few days / a week or more. Risk = chance of breaking a working
boot or of unverifiable behaviour without a Mac ROM image.

| # | Item | Why | Effort | Risk | Needs hardware |
|---|---|---|---|---|---|
| 1 | `PTCH $067c` absolute-ROM-address relocations (`:2845-2923`) | correctness on any CPU, `ROMBaseMac` is an Amiga heap address (`main_amiga.cpp:285-288`) and the ROM has `$40800000`-based constants; Basilisk only relocates `ptch 26`. First dump the resource from the actual 1 MB ROM to see which constants it really contains **(inferred; not verified, no ROM on this machine)** | S | low (pure patch of a loaded resource; signature match; `FlushCodeCache`) | no, a ROM dump is enough |
| 2 | Verify 060 FPU context switching with real FPU use; port `Scod060Patch*`/`Th*Patch*` only if it fails | 060 correctness; frames are faked already (5.2) | S to test, L to port | high if ported (1400 lines of frame logic with a different mode); low if only tested | yes, 060 |
| 3 | `idle_wait()` implementation and `idlewait` pref (not from ShapeShifter) | speed, 100 % CPU idle | S | low | yes |
| 4 | `ForcedQuitPatch` (`:2179-2194`, `scod` second pattern) | Cmd-Opt-Esc / force quit would otherwise call SysError from the wrong context | S | medium (needs `JDTInstall` at `$d9c` and DTQueue flag at `$d92`) | yes |
| 5 | Trap `privileged instruction we do not emulate` sweep: log hits, then add `cinva`, `cpushl`, `cpushp`, `cinvl` as cache clears (5.3) | 040/060 stability; `HWPriv`/`CacheFlush` replacement is the ShapeShifter answer | S | low | yes (use `AMITOSH_TRACE`) |
| 6 | `NOCOPYBACK` tool type (`MacEmul.asm:1529-1535`) | diagnostic switch for self-modifying code on 040/060 | S | low | yes |
| 7 | `ptch 420` VM off (`:2027-2076`) | stops Mac OS 7.5/8.0 from trying VM; check first whether `InitMMU` patching already leaves `MMUType` at "none" (`rom_patches.cpp:1293-1334`) | S | low | boot test |
| 8 | Measured `TimeDBRA` etc. (`MacEmul.asm:2224-2281`, 475-490) | timing loops on a fast 060 run `10000/true` times shorter | S | low | yes |
| 9 | `gpch 16` KeyTrans, `gpch 650` SonyVars check, `ccod 23` | 7.5.1/7.5.x/AppleScript bugs | S each | low | no (OS-version specific) |
| 10 | `MacWaitIO` and `lpch 31` WaitIO (`:1732-1760`, `:2665-2706`) | stops spinning on `ioResult`, emergency shutdown | M | medium (touches the driver completion model) | yes |
| 11 | `BERRPatch1/2` (`:1690-1730`) | robust Memory Manager checks with bad handles | S | medium (changes core MM paths) | yes |
| 12 | `OSEventAvail` hook + `SysError` hook (`:959-987`, `:949-957`) | only needed together with Clip/MacHandler work | M | medium | yes |
| 13 | QuickDraw accelerators | visible speed, separate plan | M-L | medium | yes |
| 14 | Not recommended: ROM write-protect and low-8K remap (need MMU), `FixROMFor68040` unless 512 KB ROMs on 040 become a goal, sub-version `$15`->`$13` (030 only), Ethernet sResource delete, `snth 1/5` ASC emulation, `ltlk` speed tests | covered by Amitosh's own design or outside scope | n/a | n/a | n/a |

### Which items matter for 68060 correctness versus speed

- Correctness on 060: 1 (relocated ROM constants, any CPU), 2, 4, 5.
- Correctness on every CPU: 1, 7, 9.
- Speed: 3, 8, 10, 13. Item 6 is a debugging aid.

## 10. Open questions (not answered by reading)

1. Which constants the actual `PTCH $067c` resource of ROM `420DBFF3` contains (needs a dump of
   the ROM file; none is checked in or present in the searched folders).
2. Whether the ROM's `HWPriv` implementation for 040 uses `cinva`/`cpushl` forms; the quickest
   test is a 060 run with `AMITOSH_TRACE` and a look at `Amitosh.crash`.
3. Whether the 060 behaviour of fake `fsave`/`frestore` frames corrupts FPU state across Mac
   Thread Manager switches (items 2).
4. `gpch 650` and the fake `SonyVars = $deadbeef` (`sony.cpp:273`): untested on 7.5.5 and 8.0
   with the real address space (REAL_ADDRESSING); the 7.5.5 boot freeze in the BACKLOG was
   attributed to something else, so it is not known whether this path is hit.
