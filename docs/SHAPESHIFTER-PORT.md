# ShapeShifter to Amitosh: what to port, in what order

Written 2026-12-06. Read-only comparison of `upstream/shapeshifter/src/` (ShapeShifter 3.11,
ISC, Christian Bauer) with the Amitosh tree (`src/basilisk/` + `src/basilisk/AmigaOS/` +
`src/amiga/`). Nothing was run; every statement is from reading code unless it says "measured".
All ShapeShifter files are Latin-1 with German comments; keep the encoding and the copyright
headers when porting (NOTICE.md). Line numbers refer to the files as they are today.

Goals used for ranking: fastest Mac emulator on a classic Amiga, high-res colour, networking,
68060 compatibility, easy setup.

## 1. Summary table, ranked

| # | Item | Goal served | Effort | Value |
|---|------|-------------|--------|-------|
| 1 | Find out why Mac OS asks for grays (section 2) | colour | S | blocker |
| 2 | 68060 patches: `scod` FPU frame, Thread Manager, forced quit (4.1) | 060 | M | very high |
| 3 | Byte-swapped RTG formats: refresh converters for RGB15PC/RGB16PC/RGB24/BGR24/BGRA32/RGBA32 (3.2) | colour, speed | M | very high |
| 4 | QuickDraw acceleration via CyberGraphX blitter (3.4) | speed | M | very high |
| 5 | Colour in window mode and on screens without RTG: planar 2/4/8-bit screens, CGX window (3.3) | colour, easy setup | L | high |
| 6 | Dirty-area refresh without an MMU (compare buffer) (3.3) | speed | M | high |
| 7 | MacTCP over bsdsocket.library (5.1) | network | L | high |
| 8 | Paula sound path, sound input (6) | speed, easy setup | M | medium |
| 9 | Clipboard Amiga to Mac (ChangeHook) (9) | easy setup | S | medium |
| 10 | SCSI: Apple HD emulation, LUNs, "fastcrap" (7.3) | easy setup | M | medium |
| 11 | ADD/AFD details: removable media, MaxTransfer, mfm/Catweasel workarounds (7.1, 7.2) | easy setup | M | medium |
| 12 | Localisation: catalogs + locale.library (11) | easy setup | M | medium |
| 13 | Machine record / model ID handling (2.5, 4.4) | colour, 060 | S | possible link to #1 |
| 14 | MacHandler (Amiga-side access to HFS volumes) (7.4) | easy setup | L | low |
| 15 | SERD (serial driver extras) (8) | - | M | low |
| 16 | Native RTG drivers Picasso/Merlin/RetinaZ3/DracoGfx, external video interface (3.5) | - | L | low (CGX/P96 cover the cards) |
| 17 | Two monitors (3.6) | - | L | low |
| 18 | A-Max, Emplant, DraCo, MacInABox, EGS paths | - | - | do not port |

## 2. The grays problem: what ShapeShifter tells the Mac, and what we tell it

Symptom (docs/BACKLOG.md line 26): Mac OS sends `cscSetGray 1` at boot even with XPRAM deleted,
then loads a 256-gray ramp itself. Slot ROM attribute word 6 vs 7 changed nothing.

Important context: our video code is Basilisk II's, and Basilisk normally boots in colour.
So the cause is either something Amitosh-specific (our modes, defaults, ROM/model choice) or
a Basilisk quirk that only shows with these ROMs/Systems. ShapeShifter is the control that is
known to give colour on the same Mac OS images, so its answers are the baseline.

### 2.1 Side-by-side of what the Mac sees

| Item | ShapeShifter | Amitosh (Basilisk code) |
|------|--------------|-------------------------|
| sRsrc video attributes `$7d` | `%110`, `MacEmulSlot.asm:255-266` | 6 (`slot_rom.cpp:212`); 7 tried, no change |
| Modes in the sRsrc | exactly one, id `$80`, depth chosen in prefs (`MacEmulSlot.asm:65-125, 367-380`; 1/2/4/8/15/24 bit patched into the one VidModeParms by `InitVidParam`) | one per available depth, ids `$80..$85` assigned only to depths that exist (`video.cpp:94-100`, `slot_rom.cpp:213-224`) |
| Window mode depths | any (Amiga screen up to 8 bit, CGX window 15/24 bit) | **1 bit only** (`video_amiga.cpp:268-271`); PIP is 16 bit but disabled (`HAVE_P96API` off) |
| Screen mode depths | the depth the user picked, one | 8/16/32 bit where CGX has a mode of the same size (`video_amiga.cpp:316-321`); default = `MaxDepth` of the chosen mode (`video_amiga.cpp:301-313`) |
| Control codes answered | 0..9 only (`MacEmulVideo.asm:295-326`): Reset, KillIO, SetMode, SetEntries, SetGamma, GrayPage, SetGray, SetInterrupt, DirectSetEntries, SetDefaultMode | 2..9, 10 (`SwitchMode`), 16 (`SavePreferredConfiguration`); **code 0 (Reset) is not handled and returns controlErr** (`video.cpp:668-672`) |
| Status codes answered | 2..9 only (`MacEmulVideo.asm:679-700`) | adds GetCurrentMode, GetConnection, GetModeTiming, GetModeBaseAddress, GetPreferredConfiguration, GetNextResolution, GetVideoParameters, GetMultiConnect (`video.cpp:792-935`) |
| Display Manager | never engaged: no GetVideoParameters/GetNextResolution, errors for any status code above 9 | engaged: the first GetVideoParameters flips `dm_present` (`video.cpp:877-880`); the Mac then drives modes by id/depth pairs |
| `GetConnection` | not implemented (statusErr) | display type 8 (modeless), flags `0x43`, `video.cpp:800-806` |
| `Reset` reply | `csMode = vDefMode ($80)`, page 0, base address (`MacEmulVideo.asm:319-323`) | none |
| Default mode storage | real sPRAM through the Slot Manager: `SPutPRAMRec`/`SReadPRAMRec`, byte 3 = csID (`MacEmulVideo.asm:655-672, 777-795`) | host variable `preferred_apple_mode`; sPRAM is never written (`video.cpp:648-653, 787-790`) |
| `GetDefaultMode` result | whatever sPRAM holds (after the first `SetDefaultMode`), default zeroed record | `preferred_apple_mode` = the current mode at Open (`video.cpp:453`) |
| Gamma | the ROM's own "Mac HiRes Std Gamma" table, read back with `SFindStruct`/`SGetBlock` (`MacEmulVideo.asm:206-224`), applied to SetEntries (`:337-401`) | ROM table exists (`slot_rom.cpp:324-353`) but the driver allocates a **linear** ramp instead (`video.cpp:300-320`) and ignores the ROM one |
| Gray flag | `vGrayFlag`; luminance mapping in `SetEntries` (`:383-391`) | same logic (`video.cpp:560-562, 582`), plus extra `set_gray_palette()` at every mode switch (`video.cpp:358-364`) |
| Palette at Open | zero | solid 50 % gray, 256 entries (`video.cpp:216-224, 475`) |
| Slot interrupts | slot queue element installed at Open (`SIntInstall`, `MacEmulVideo.asm:634-640, 253-255`); `SetInterrupt` installs/removes it | no slot queue; `interrupts_enabled` flag only, VBL delivered from the 60 Hz level 1 handler (`emul_op.cpp:444-460`); initial value false |
| Board sRsrc | `PrimaryInit` and `SecondaryInit` code blocks (`MacEmulSlot.asm:206-250`) | none |
| CPU sResource | 68030, or 68040 patched in (`:65-110, 411-417`) | 68020 fixed (`slot_rom.cpp:359-373`) |
| Ethernet sResource | flag `$07 = 2` (open at start), name `Network_Ethernet_Apple_SANA-2` (`MacEmulSlot.asm:430-436`) | no open-at-start flag (`slot_rom.cpp:376-425`) |
| ModelID | IIci; Quadra 900 in "MacOS 8 mode" for 1 MB ROMs; since 3.9 Quadra 700 on 68040/060; machine record patched (`MacEmulPatches.asm:256-270`; changes: 3.9, 3.10) | prefs `modelid`, default 5 (IIci) (`prefs_items.cpp:89`, `rom_patches.cpp:1213-1215`); README says 14 is needed for Mac OS 8 |
| Machine record VideoDef | rewritten with the screen base address (`MacEmulPatches.asm:284-298`) | not touched; only the NuBus info is patched (`rom_patches.cpp:1207-1211`) |
| XPRAM defaults | `'NuMc'` at `$0c`, OSDefault, 32-bit mode flag `$8a`, SysParam block `$10-$1f` (`MacEmulPatches.asm:702-716`, `MacEmul.asm:1231-1235`) | all zero unless a file exists (`xpram.cpp:43`) |

### 2.2 Ranked hypotheses (none confirmed; each is a cheap experiment)

Use the existing `AMITOSH_VIDLOG` build (BACKLOG line 26) and log every Control/Status call
with its code and arguments, in order, from `Open` to the first `SetGray`. That log answers
most of the below by itself: what is asked just before `SetGray 1`.

1. **Model ID and machine record.** Amitosh runs a Quadra 700/900 ROM with `modelid 5`
   (IIci) unless the user changed it. ShapeShifter forces a coherent set: Quadra for the
   1 MB ROM, a rewritten machine record, a `VideoDef` that names the screen. A mismatch between
   what the ROM's Universal table says (built-in video, monitor sense) and the id may make the
   Start Manager choose a gray default. Try `modelid 14` first (one pref, no code), then
   copy the `VideoDef`/`SlotDef` rewrite from `MacEmulPatches.asm:284-306`.
2. **`Reset` (control 0) unanswered.** ShapeShifter answers it with the default mode, page and
   base address (`MacEmulVideo.asm:319-323`); we return controlErr. The Slot Manager/Start
   Manager uses that reply to initialise the main device. Add `case 0` returning
   `csMode = preferred_apple_mode`, `csPage = 0`, `csBaseAddr = mac_frame_base`. Five lines.
3. **Display Manager path.** ShapeShifter gives the System only the classic calls, so on
   System 7.5.5/8.0 Display Manager has no connection data and falls back to the sRsrc.
   We expose `GetConnection`/`GetNextResolution`/`GetVideoParameters`, which makes DM run
   the modal Monitors logic. Experiment: make status codes above 9 return statusErr and
   control codes 10 and 16 return controlErr (exactly ShapeShifter's table) and see whether the
   `SetGray 1` disappears. If so, the real culprit is one particular answer; bisect.
4. **sPRAM default mode.** Port `SetDefaultMode`/`GetDefaultMode` onto `SPutPRAMRec`/
   `SReadPRAMRec` (`MacEmulVideo.asm:655-672, 777-795`) instead of the host variable. With a
   zeroed XPRAM and a zeroed sPRAM record the Mac reads default mode 0, not the mode we
   have (`preferred_apple_mode` is e.g. `0x80`/`0x83`). Also apply ShapeShifter's XPRAM
   defaults (`'NuMc'`, `$76`, `$8a`, SysParam) when no PRAM file exists. Cheap: S.
5. **One mode in the sRsrc.** ShapeShifter's sRsrc has a single `$80` mode; Basilisk's
   dynamic patching in `switch_mode` (`video.cpp:373-425`) rewrites ROM bytes at runtime.
   Experiment: build a single-depth slot ROM (the depth the user picked), same as
   ShapeShifter. This also removes the "depth that is not available on the card" cases.
6. **Gamma.** Our driver ignores the ROM gamma and uses a linear ramp. Switch to the ROM
   table (ShapeShifter's way). This changes the look but should not cause gray; low odds.
7. **1-bit window mode.** In window mode the only offered depth is 1 bit
   (`video_amiga.cpp:268-271`), so a gray, dithered desktop there is expected, not a bug.
   Make sure the gray reports were taken on a CGX screen, not the window (BACKLOG line 12:
   first boots were window mode). The 256-gray ramp in screen mode is a separate matter.
8. **Video attribute bit meaning.** Both drivers use `%110`; no difference expected, and 7
   was tried. Do not spend more time here.

Evidence that should settle it: the order of calls in the log. If `GetDefaultMode`/
`GetPreferredConfiguration` is read right before `SetGray 1`, hypothesis 4 or 5. If
`SetGray` is the very first call after Open, look at 1-2. If it comes after
`GetConnection`/`GetNextResolution`, hypothesis 3.

## 3. Video (MacEmulVideo.asm, 4231 lines; MacEmulSlot.asm, 484)

### 3.1 What ShapeShifter does
- One Amiga task refreshes the screen (`RefTaskMain`, `MacEmulVideo.asm:2075-2190`): waits
  `RefreshRate` ticks, checks the emulator window is active and the pointer is visible, then
  per monitor calls Lock, Refresh, Unlock procedures from the video info structure
  (`VideoInfo`, `:70-130`).
- Seven open paths: Amiga planar screen (`DoOpenAmiga1`, `:1011-1147`), CyberGfx screen
  (`DoOpenCyber`, `:1154-1305`), EGS (`:1697-`), Mac-in-a-Box, external driver
  (`DoOpenExternal`, `:1310-1460`), window (`DoOpenWindow`, `:1465-1514`), P96 PIP (`:1520-`).
- "No refresh" when the card's native format equals what the Mac writes: LUT8, RGB15 (big
  endian), ARGB32. Then the Mac draws straight into card memory (`:1180-1215`).
- Refresh converters, each in three variants (all pixels / MMU dirty pages / compare buffer),
  `:2194-3500`: 2/4/8 bit planar (chunky to planar) `Refresh2Bit` `:2203`, `Refresh4Bit`
  `:2422`, `Refresh8Bit` `:2794` (self-modifying code, patched for the row width at `:1096`);
  `RefRGB15PC` `:3053`, `RefBGR15PC` `:3107`, `RefRGB16PC` `:3172`, `RefRGB24` `:3235`,
  `RefBGR24` `:3285`, `RefBGRA32` `:3343`, `RefRGBA32` `:3399`, `RefPlainCopy` `:3445`.
- MMU dirty-page refresh (`AllocRefMem` `:1825-1895`, `GetMMUPage`) or, without an MMU, a
  comparison buffer (`vComparisonBuf`, `IsDeltaRefresh`, `:1134-1142`); `MMURefresh` is off by
  default (`MacEmul.asm:757`) and only switched on with a usable MMU configuration.

### 3.2 Amitosh now
`video_amiga.cpp` (1246 lines, Basilisk's): window = 1 bit, copied with `BltBitMap`-style
from a bitmap (driver_window), CGX screen = only the three formats the Mac can write directly
(`video_amiga.cpp:852-875`: LUT8, RGB15, ARGB32). Any card whose 16/32 bit modes are byte
swapped (RGB16PC, BGRA32, etc., which is most PCI/Zorro III cards and likely the Vampire and
PiStorm virtual cards) is rejected; BACKLOG line 36 records "RGB16 and byte-swapped formats".
No dirty tracking: the 60 Hz timer copies the whole frame in refreshed modes
(`periodic_func`, `video_amiga.cpp:531-680`).

### 3.3 Port plan, video
- **Converters (value: very high, effort M).** Port the CGX converters from `:3053-3480` to
  C (or assembly in `asm_support.asm`) and register them per pixel format in
  `video_amiga.cpp` next to the format check. Keep the `movep.l` loops (`:3088`) out: `movep` is
  not implemented in hardware on 68060 and traps to 68060.library; use shifts/`move.l` plus
  `swap`/`ror.w`. Test with a CGX mode of each format.
- **Compare-buffer delta refresh (value: high, effort M).** `Ref8Delta` `:2945`, `Ref2Delta`
  `:2326`, `Ref4Delta` `:2622`. Our rule forbids requiring an MMU, so only the compare-buffer
  variant (`IsDeltaRefresh`) is wanted; skip the MMU page tables entirely. Gives the refresh
  task a rectangle list that also feeds `WritePixelArray`/`BltBitMap` of only the changed
  region, which is the dirty-region item in BACKLOG M3.
- **Window and non-RTG colour (value: high, effort L).** The 1-bit window is why a
  standard A4000/AGA setup gets no colour. ShapeShifter opens an Amiga planar screen of 2/4/8
  bit with chunky-to-planar refresh (`DoOpenAmiga1`), or, on an RTG screen, a 15/24-bit
  window ("Amiga Window mode in 24 bit colour", changes 3.6). Minimum useful port: window
  mode with a 8-bit LUT bitmap (`DISPLAY_WINDOW` in `video_amiga.cpp:268`), refreshed with
  `WritePixelArray8`/`WriteChunkyPixels`; then planar AGA.
- **Refresh rate and pointer rules.** Skip refresh when the window is inactive or the pointer
  is blanked (`:2094-2112`); Amitosh refreshes at a fixed frame skip. S.
- **Cache coherency.** ShapeShifter flushes the cache before MMU refresh (`MacEmul.asm:2745`).
  If a page is not copy-back-clean the converter reads stale data on 060; note when porting.

### 3.4 QuickDraw acceleration (MacEmulQDAccel.asm, 645 lines)
- ShapeShifter patches two QuickDraw low-memory jump vectors, `BitBlt` at `$1a00` and
  `FastLine` at `$1c70` (`:19-34`), only when the screen is a CyberGfx screen without refresh
  (`IsRefreshing` clear). Accelerated: screen-to-screen `BitBlt` through `BltBitMap` with
  minterm table (`:121-200`), pattern fills `DoPatBlt` for 8/15/24 bit (`:205-410`), inverts
  `DoInvBlt` (`:412-600`), and horizontal/vertical `FastLine` through `RectFill` (`:60-100`),
  using `FillPixelArray`/`InvertPixelArray` of cybergraphics.library (`:11-12`). `WaitBlit` after each.
  Everything else falls back to the old routine (`DoOldBitBlt` `:600`).
- The routines read Mac QuickDraw's stack frame by fixed A6 offsets (`-152` transfer mode,
  `-114..-110` clip, `-578/-580` global offsets...). That is why they work only on the
  Color QuickDraw of 7.1-8.1 and why 3.6 added `NOQDACCEL`. Keep the same off switch.
- Amitosh: `docs/DESIGN.md` plans it; nothing exists. Value: very high on any RTG card,
  because 68k writes across Zorro/PCI are what makes direct-VRAM drawing slow. Effort M:
  assemble `MacEmulQDAccel.asm` as is with vasm (it uses PhxAss syntax: `jmp ([OldFastLine])`,
  `EJSRLIB`; macros in `macros.i`) and install from our boot patch, or translate to C
  keeping the frame offsets. Port after the converters.

### 3.5 External video drivers and the RTG files
- Interface `shapeextvideo.i` (111 lines): a loaded segment starting with `SHAPEEXV`, a tag
  list with OpenScreen/CloseScreen/Refresh/LockDisplay/UnlockDisplay/LoadRGB32/pointer
  visibility, refresh types NONE/CUSTOM/RGB15PC/BGR15PC/RGB16PC/RGB24/BGR24/RGBA32/BGRA32.
- Drivers: `Picasso.asm` (398 lines, vilintuisup.library, 8/15/24 bit), `Merlin.asm` (427),
  `RetinaZ3.asm` (469), `DracoGfx.asm` (478, dracographics.library). They exist because
  CyberGfx/P96 did not support those cards in 1995. They are 130 lines of boilerplate each
  around one native screen open call and one RTYPE answer.
- Amitosh: CGX and P96 (`video_amiga.cpp`) cover every one of these cards. **Do not port the
  drivers.** What is worth taking: the table of which format each card needs (RTYPE answers
  at `Picasso.asm:132-161`, `Merlin.asm:126-155`, `RetinaZ3.asm:156-186`) as test data for the
  converters in 3.3, and the idea of a per-card override in prefs for cards that mis-report formats.

### 3.6 Two monitors
`MacEmulSlot.asm` has two video sResources (`sRsrcVideo1/2`, `:255-300`) and `NumMonitors`.
Amitosh's `VideoMonitors` vector supports several monitors in the generic code but
`video_amiga.cpp` creates one. Low value, large work; skip.

## 4. Patches (MacEmulPatches.asm, 3518 lines; Amitosh `rom_patches.cpp` 1877, `rsrc_patches.cpp` 359)

### 4.1 68060 patches (value: very high, effort M)
- `scod -16463/-16464` (`MacEmulPatches.asm:2076-2145`): on a 68060 the Process Manager's
  context switch uses `FSAVE/FRESTORE` with a 68040 frame layout; the 060 frame is different
  and Mac OS 8 crashes at the first application switch. ShapeShifter replaces
  the save and restore sequence (`Scod060Patch1`, `Scod060Patch2`, `:2127-2160`, the first
  checks `fsave`/`tst.b 2(sp)` idle state and saves `fp0-fp7/fpiar/fpsr/fpcr` by hand), and
  also hooks forced quit (`ForcedQuitPatch`, `:2166-2186`, a deferred task that raises
  `SysError $4e22`).
- `gpch 669` / `lpch 63` (`:2197-2625`): same job for the Thread Manager. Four routines
  (non-FPU to non-FPU, non-FPU to FPU, FPU to FPU, FPU to non-FPU) found by pattern and
  replaced (`ThNonFPUPatch`, `ThFPUFPUPatch`, ...).
- Related: `gpch 750` BlockMove with PTEST (`:2706`, only 040/060); machine record "FPU
  optional" when no FPU (`:262-266`); no ROM write protection on 060 (`MacEmul.asm:759`);
  Super Bypass off (`MacEmul.asm:1537-1560`; already done in Amitosh, `main_amiga.cpp:328`).
- Amitosh: none of the `scod`/Thread Manager patches. The hook point exists:
  `CheckLoad()` in `rsrc_patches.cpp` already matches `lpch` 24/31, `boot` 3, `sift`, `thng`.
  Add `scod -16463/-16464`, `gpch 669`, `lpch 63` there, with the routines in
  `asm_support.asm`. This is also the BACKLOG item at line 36 and the vault Next Actions.
  Needs hardware test: run two Mac applications and switch (Cmd-Tab / application menu),
  once with FPU use (e.g. an app using SANE/68881), on the 060 fleet machine.
- Cautions: the 060 `fsave` on 68060.library traps; `fmovem.x` and `fmove.l fpiar` are
  implemented on 060 in hardware, `movep` is not (see 3.3).

### 4.2 Speed related patches ShapeShifter has
- CPU speed test replaced by constants (`TimeDBRA` etc., `:475-490`); Amitosh has an
  equivalent (`rom_patches.cpp:1423`).
- Cache handling: no `PTEST` (`:532-553`, 040/060, 1 MB ROM) and in SANE (`:553-600`); Amitosh
  has "Don't use PTEST" (`rom_patches.cpp:1668`).
- `MacWaitIO` (`:1732-1760`, plus ROM patch points `:351-358` and `lpch 31` `:2663`): the
  Mac does not spin on `ioResult`; it calls `AFDWaitComplete`/`ADDWaitComplete` that let the
  Amiga run the file/device task, then loops. Amitosh drivers complete synchronously from
  the 68k thread. Low gain; note if disk I/O stalls on idle.
- `OSEventAvail` patch (`:959-980`): calls `CheckClip` and `ExecuteAT` (queued Amiga-to-Mac
  calls) every event poll. Used by Clip (section 9) and MacHandler.
- Idle: Amitosh's `idle_wait()` is an empty stub (`timer_amiga.cpp:145-148`) and the
  `idlewait` pref is never added in `prefs_items.cpp`, so `patch_idle_time()` in
  `rsrc_patches.cpp:57-82` never installs the patch. (Old note: implemented since, pref
  `idlesleep`, on by default from 0.2.2.) That is the likely reason for the 100 %
  CPU on the idle desktop (BACKLOG line 40). ShapeShifter itself does not have an idle
  wait either, so there is nothing to port, only to implement: `Wait()` on a signal that
  `TriggerInterrupt` sets, and add the pref. S.

### 4.3 Compatibility patches worth taking (all small)
`ptch 26` absolute ROM address for trap `$ABC4` (`:1993`); `ptch 420` switch virtual memory off
(`:2025`, 7.5.x, needed because there is no MMU; check whether Basilisk's `rom_patches.cpp`
covers it); `gpch 16` 7.5.1 `KeyTrans()` (`:2742`); `gpch 650` no `SonyVars` access (`:2780`);
`PTCH $067c` misc (`:2843`); `snth 1`, `snth 5`, `sift -16563` (ASC emulation for Sound
Manager 3.0, `:2923-3088`; Amitosh has its own `sift`/`thng` in `rsrc_patches.cpp:272-300`);
`boot 2` NULL handle (`:3088`, 7.5/8.0, compare with Amitosh `boot 3`); `ltlk` LocalTalk speed
test (`:3179`); `ccod 23` AppleScript extension bug (`:3366`); `inst -19069` Microseconds
(`:3409`, QuickTime 2.0). Check each against `rsrc_patches.cpp`; take the ones missing.

### 4.4 ModelID
ShapeShifter changed to Quadra 700 on 040/060 in 3.9 and to a "MacOS 8 mode" (Quadra 900) in
3.10 (changes file). Amitosh asks the user (`prefs_editor_amiga.cpp:410-418`: 5 or 14). Make
this automatic: 1 MB ROM and 040/060 or a Mac OS 8 boot disk gives 14. Part of hypothesis 1.

## 5. Networking

### 5.1 MacEmulTCP.asm (1060 lines): MacTCP over bsdsocket.library
- What it is: an Amiga-side MacTCP driver (`.IPP`) installed into the Mac (`:225-260`), with
  Open/Prime/Control/Status/Close (`:261-400`), Gestalt (`:399`) and the DNR entry
  (`DNREntry`, `:800`, hooked through patched `GetIndResource` for `dnrp`,
  `MacEmulPatches.asm:2218-2240`, `:1790-1820`). Mac calls handled: IPCtlGetAddr, UDPCreate/
  Read/Write/Release/MTUSize/Status/Multi, TCPCreate/ActiveOpen/PassiveOpen/Send/Rcv/Close/
  Abort/Status/Release/GlobalInfo (`:423-790`). Sockets via `socket/IoctlSocket/...` with
  `SO_EVENTMASK` and Amiga signals (`:85-140`, `:186-225`).
- Honest status: the source readme says it is **incomplete, never released, and only
  activated by an undocumented tooltype** (`ShapeShifter_src.readme`). Treat it as a design
  sketch, not as a finished feature.
- Value: high. It gives the Mac an IP connection through the Amiga's own stack (Roadshow,
  Miami, Genesis) without a SANA-II card and without a second IP address; works over Wi-Fi
  and PPP. Only MacTCP (System 7.x, 8.0 with Classic Networking); Open Transport needs
  Ethernet (SANA-II) or a different backend.
- Amitosh: no bsdsocket code at all (grep); BACKLOG M3 lists "NAT networking over
  bsdsocket.library". Effort L, as a rewrite in C++ against Basilisk's driver stubs
  (`ether.cpp`/`emul_op`), taking the structure and the MacTCP parameter-block layouts
  and error tables (`MacEmulTCP.asm:51-80, 147-185`) from ShapeShifter.

### 5.2 MacEmulNet.asm (1272 lines): SANA-II
- Subtask with a ControlPort/ReadPort/WritePort (`:356-1000`), AttachPH/DetachPH/Write/
  Read/GetInfo/AddMulti/DelMulti (`:203-320`), Protocol Handler install/remove, copy-buffer
  callbacks (`:1029-1140`), packets padded to 60 bytes, error requesters for devices
  without multicast or non-Ethernet types (changes 3.1g, 3.3e).
- Amitosh `ether_amiga.cpp` (705 lines, Basilisk's) already does the same with the same SANA-II
  calls (`S2_*`, lines 361, 435-598). Nothing to port beyond:
  (a) the Ethernet sResource "open at start" flag and name (`MacEmulSlot.asm:430-436`),
  (b) EtherTalk as default when there is no real SCC (`MacEmulPatches.asm:709-712`),
  (c) the user-visible requesters, (d) padding to 60 bytes if our driver does not.
  Effort S. Verify first on the A4000 with ZZ9000Net before changing anything (BACKLOG).

## 6. Sound (MacEmulSound.asm, 2146 lines; Amitosh `audio_amiga.cpp`, 523)
- ShapeShifter has three back ends: Paula via `audio.device`, 4 voice control blocks
  (`:102-240`, interrupt `SoundInt` `:373-495`, hardware-register driven, DMA started by the
  program), AHI (`:247-304`, `AHI interrupt` `:494-620`), and a fake interrupt when
  `audio.device` cannot be opened (`:620-695`). It emulates the ASC FIFO the ROM expects
  (`:385-480`) and the Sound Manager patches (`sift`, `snth`, `:696-1160`), plus a **sound input
  driver** (`InstallSndInput`, `:1164-`, `MacEmulPatches.asm:942`).
- Amitosh: AHI only (`audio_amiga.cpp:25-112`); no Paula path, no sound input. If AHI is not
  installed the user gets a warning (`STR_NO_AHI_WARN`) and no sound.
- Value: medium. Paula output works on every Amiga with no extra install and costs less CPU
  than AHI on a 68020/030; on 060 machines AHI is fine. Sound with AHI enabled has never been
  tested in Amitosh (BACKLOG line 38). Order: test AHI first, then port the Paula output
  (not the input driver) if a stock A1200/A4000 needs it. Effort M.

## 7. Disks

### 7.1 MacEmulAFD.asm (757 lines): file disks
Two "Amiga File Disk" drivers (hard-disk image files) via a subtask (`:492-`). Amitosh uses
Basilisk's `sys_amiga.cpp` (1122 lines) for hardfiles and devices; functionally equal. The
extra in ShapeShifter: "The first 2048 bytes of newly created FileDisks are cleared" (3.7) so
a stale image does not look like an old disk, and FileDisks are faster (3.9). Check Amitosh's
disk creation in `src/amiga/gui/settings.c` for the same clearing. S.

### 7.2 MacEmulADD.asm (2204 lines): device disks / floppies
Up to 4 drives, floppy auto-search (`:94-170`), per-drive `DrvSts`, VBL task for disk change
(`:315-455`), max transfer, removable-media flag per drive, `mfm.device` V40.9 workarounds
(changes 3.1b, 3.4a), multidisk.device (Catweasel) (3.7), DraCo FDC. Amitosh `sys_amiga.cpp`
handles trackdisk-like devices with 64-bit commands (`:230-330`), eject/change state
(`:652-740`). Missing: maximum transfer size, the mfm.device workarounds, Catweasel, disk
change icons on screen ("blinking digits", 3.10). Value medium for floppy users. M.

### 7.3 MacEmulSCSI.asm (2521 lines)
Maps the Mac SCSI Manager to `HD_SCSICMD` for 7 IDs x 8 LUNs (`:103-240`). Extras over
Basilisk's `scsi_amiga.cpp` (289 lines): Apple HD emulation answering Mode Sense pages
(`:500-540`, `:1058`) so Apple HD SC Setup/Drive Setup can initialise a disk; autosense
(`:479`), direct transfers (3.1f), LUNs (3.2b), `SCSILoad` patch to boot only from disks
(`:293-305`), per-ID device/unit settings, "fastcrap" workaround for Fastlane z3scsi's wrong
`scsi_Actual` (3.3c), CD-ROM audio mode pages (`:1952, 2055`). Value: medium; Apple HD
emulation matters most for "easy setup" because a Mac cannot otherwise partition a raw
Amiga hard disk. M, S for the Mode Sense part alone.

### 7.4 MacHandler.asm (2836 lines)
An AmigaDOS handler that mounts a Mac HFS volume to the Amiga side by calling Mac routines
through the "ShapeShifter semaphore" (`shapesupport.i`, a way for Amiga programs to execute
Mac code, queued by `ExecuteAT`). Control tool `MacControl.asm` switches data/resource fork
views. Value: low; Amitosh has the shared-folder ExtFS (`extfs_amiga.cpp`) for file exchange
and AmigaDiskCLI for images. Revisit after everything else. L.

## 8. Serial (MacEmulSERD.asm, 1515 lines)
Four serial drivers (modem/printer in/out) on `serial.device`, optional parallel on both
ports, 230 kbps and 115 kbps speed calls, SERD control call 15, DTR modes, Emplant and A-Max
ports. Amitosh: Basilisk `serial_amiga.cpp` (861 lines) covers the standard case. Take the high
speed calls and "no 7-wire handshake implied by DTR" fix only if modem/PPP work is planned. M, low.

## 9. Clipboard (MacEmulClip.asm, 612 lines)
Two-way, event driven: a clip task with a `ChangeHook` on the Amiga clipboard sets a flag,
`CheckClip` (called from the patched `OSEventAvail`) copies the text into the Mac scrap; the
Mac side `PutScrap` patch notifies the task (`:185-272`, `:273-`, task `:7-14`).
Amitosh: `clip_amiga.cpp` (166 lines): `PutScrap` Mac to Amiga `TEXT` with a Latin-1 table
(`:47-160`); `GetScrap` at line 113 is a stub for Amiga to Mac. Port the ChangeHook task
(about 150 lines to C) plus an `OSEventAvail` check or a periodic hook. S to M. Medium value
for daily use.

## 10. PrepareEmul (720 lines) and startup
- ShapeShifter: `PrepareEmul` (by Dirk-Michael Brosig, see NOTICE.md) installs a KickTag that
  reserves the lowest 8 KB of chip RAM (`:374-530`, "first pass shortens the exec reset
  routine and changes the chip MemHeader, second pass sets a new header at $2000") and
  restarts the machine without validating drives (`:177-300`, locks all volumes first),
  survives COLD/COOLSTART resets (`:532-700`), A1200 variant, does nothing with Caps Lock on
  (`:54-74`, BACKLOG line 54), supports `shutdown.library` and the Emplant `RsrvMem`. `MacEmul.asm`
  checks it is installed (`:310-325`), moves VBR if non-zero (`:386-408`), saves and restores
  cache state (`:271-276, 1511-1645`).
- Amitosh: `src/amiga/PrepareEmul.asm` (736 lines, rebuilt), `prep_start.asm`. BACKLOG: our build
  hung the guest once and is untrusted, the original works. Next step is a diff of the two
  (they are 16 lines apart) and a run of the original's binary against ours on a spare image
  before touching anything on hardware. Easy-setup angle: ship PrepareEmul as a
  one-click "Prepare" button in the settings window rather than a separate program. M.

## 11. Preferences, GUI, localisation
- ShapeShifter prefs (`MacEmulPrefs.asm`, 3364 lines; GadTools window tree in
  `MacEmulGUI.s`/`.i`): ROM in fast RAM, largest block, screen type/mode/depth, black border,
  always refresh, Amiga mouse pointer, per-drive removable flags, MMU refresh, number of
  monitors, serial/parallel, floppies auto-find, boot-from (`:261-373`), loadable "project"
  files (3.2b), `QUICKSTART`/`NOQDACCEL`/`USKEYMAP` tooltypes, `MacOS 8 mode`.
- Amitosh: new MUI and GadTools windows (`src/amiga/gui/`); not a port target, but the
  setting list is a check-list. Missing from Amitosh: auto-find floppies, "always refresh"
  and "black border" equivalents, projects (save under a name), `QUICKSTART`, a one-click
  Prepare.
- Localisation: `Catalogs/ShapeShifter.cd` is the catalogue description (about 150 strings in
  `MSG_*(//)` format), with 11 translations (`dansk`, `deutsch`, `greek`, `italiano`,
  `magyar`, `nederlands`, `norsk`, `polski`, `srpski`, `suomi`, `svenska`), each a `.ct` text
  and a compiled `.catalog`, loaded through `locale.library` at `MacEmul.asm:253-267`.
  Amitosh: strings are in `user_strings_amiga.cpp`, no catalogs; BACKLOG M4 "localisation
  still open". Reuse the translations only for strings that still exist (about a third will
  match the GUI wording). Define the Amitosh `.cd` and then run the old translations through
  as a start, flagged for review. M.

## 12. Recommended port order
1. **Grays** (section 2): the logged call trace, then hypotheses 2, 4, 1, 3 in that order.
   All S. Do not start on video work that depends on colour before this is settled.
2. **Idle wait** (4.2) and the missing small patches (4.3): S each; removes the 100 % CPU and
   some Mac OS 7.5.x faults.
3. **060 `scod`/Thread Manager/forced quit patches** (4.1): the 060 is the first target.
4. **Byte-swapped RTG converters + compare-buffer delta refresh** (3.2, 3.3): unlocks 16/32-bit
   colour on most cards and the PiStorm/Vampire RTG; benchmark against ShapeShifter after.
5. **QuickDraw acceleration** (3.4): the largest speed gain on RTG.
6. **Window/AGA colour path** (3.3): needed for stock A1200/A4000; start with an 8-bit LUT window.
7. **Own PrepareEmul debugged + Prepare button** (10), then **Apple HD emulation** (7.3),
   **clipboard both ways** (9), **FileDisk clearing** (7.1): the easy-setup set, all small.
8. **MacTCP over bsdsocket** (5.1): the big networking item, after SANA-II is verified (5.2).
9. **Paula sound** (6), **ADD workarounds** (7.2), **localisation** (11).
10. Later or never: MacHandler (7.4), SERD extras (8), two monitors (3.6), native RTG drivers
    (3.5), A-Max/Emplant/DraCo/EGS/MacInABox.

## 13. Porting mechanics
- License: ISC code goes into the GPL tree with its copyright notice and the file header
  intact (`NOTICE.md`); never the other way. Keep Latin-1.
- Assembler: ShapeShifter is PhxAss syntax (`EJSRLIB`, `JSRSELF`, `dc.w $a06e` for toolbox
  traps, `jmp ([x,d0.w*4])` memory-indirect modes, `MACHINE 68060` switches). `asm_support.asm`
  is built with vasm; macros live in `macros.i`/`macinclude.i` (258 + 241 lines). Memory-indirect
  and `movep` forms need a 020+ assembler setting and care on 060 (the 060 has no `movep`,
  and 68060.library's emulation is slow).
- Everything that a port adds to the video path must be measured on the 060 fleet machine
  before it is claimed (CLAUDE.md: a build is not a test): screenshot only small regions
  of the exclusive screen (BACKLOG).
