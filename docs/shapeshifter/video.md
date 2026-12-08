# ShapeShifter 3.11 video: how it works, and what Amitosh should take from it

Read-only study, 2026-12-06. Sources: `upstream/shapeshifter/src/` (Latin-1, German comments; cites are
`file:line`, counted on the file as it is). Amitosh files cited as they were when read; two of them
(`video.cpp`, `video_amiga.cpp`) were being edited during the study (a `case 0` Reset was added), so
their line numbers drift. Nothing was run. Where this says "I could not establish" it means exactly that.

`shapesupport.i` is NOT video: it is the interface by which an Amiga program installs Mac routines through
the "ShapeShifter Semaphore" (`shapesupport.i:57-83`). `shapeextvideo.i` is the video one (section 9).

## 1. Architecture in one page

| Piece | File | Job |
|---|---|---|
| Slot declaration ROM | `MacEmulSlot.asm` | Static sResource tree, patched at start with depth, size, row bytes, base; copied to the top of the Mac ROM (`MacEmulPatches.asm:410-433`) |
| Mac video driver | `MacEmulVideo.asm:157-846` | A `.Display_Video_Apple_Amiga1/2` DRVR (68020 stubs in the ROM jump to Amiga code) answering Open/Prime/Control/Status/Close |
| Screen opening | `MacEmulVideo.asm:870-2070` | One of: Amiga planar screen, CyberGfx screen, EGS screen, external driver, Amiga window, Mac-in-a-Box (P96 PIP) |
| Refresh task | `MacEmulVideo.asm:2079-2190` | Separate DOS process; converts the Mac frame buffer to the Amiga format and shows it, only when needed |
| Refresh converters | `MacEmulVideo.asm:2194-3480` | 2/4/8-bit chunky to planar, RGB15/16/24/32 to every byte order, plain copy; each in 3 variants |
| QuickDraw accel | `MacEmulQDAccel.asm` | Replaces two QuickDraw vectors so blits/fills/inverts/lines run on the card blitter |
| Input and pointer | `MacEmul.asm:2698-3055`, `MacEmulVideo.asm:3589-3692` | Hardware mouse counters, IDCMP, pointer hide/show |
| External drivers | `shapeextvideo.i`, `Picasso.asm`, `Merlin.asm`, `RetinaZ3.asm`, `DracoGfx.asm` | Plug-in OpenScreen/CloseScreen/Lock/LoadRGB32 for cards without CyberGfx |

Everything is built around ONE idea: the Mac frame buffer is either the Amiga display memory itself (no work
at all) or a plain buffer that is converted by a low-priority task only while someone looks at it.

## 2. The slot declaration ROM (`MacEmulSlot.asm`)

### 2.1 Structure
- Format block at the end (`:477-484`): directory offset, length, CRC, rev 1 format 1, test pattern
  `$5a932bc7`, byte lanes `$0f`. CRC is the usual rotate-add over the whole block, computed after the copy
  (`MacEmulPatches.asm:418-433`). Amitosh has the same (`slot_rom.cpp:441-477`).
- Directory (`:187-199`): `$01` board, `$86` video 1, `$87` video 2 (only with two monitors), `$f0` CPU,
  `$fd` Ethernet. `InitSlot` picks the one-monitor or two-monitor directory by pointing the format block at it (`:94-106`).
  Amitosh: video slot ids start at `$80` (`video.cpp:45`), Ethernet `$f1`.
- Board (`:206-248`): board ID 31 (`$20`), **PrimaryInit `$22` and SecondaryInit `$26`** (tiny 68020 routines that
  only set `seStatus=1`), vendor info. Amitosh has no init records (`slot_rom.cpp:272-277`), as stock Basilisk.
- Video sResource (`:255-264`): type 3/1/1/4242, name, driver dir, hardware ID, **`$0a` minor base = the Mac screen
  base and `$0b` minor length = bytes/row * height** (filled by `InitSlot`, `:81-92`), gamma dir `$40`,
  **VidAttributes `$7d` = %110** (comment: default to color, built-in), one mode `$80`. Amitosh: identical `$7d`
  (6), but minor length is 0 "unspecified" (`slot_rom.cpp:188`).
- **Exactly one mode (`$80`)** and no resolution list. The depth is whatever the user picked in prefs; the one
  VidModeParms block is rewritten once, before the ROM is copied (`InitVidParam`, `:127-175`):
  row bytes at +8, bounds bottom +14, right +16, pixel type +34 (16 = direct), pixel size +36, component count +38,
  component size +40, device type 2 (direct) in the mode record for 15/24-bit. 1/2/4/8 bit: type 0, size = depth.
  15-bit = size 16, 3 comps of 5; 24-bit = size 32, 3 comps of 8. HRes/VRes `$00480000`. Page count 1.
  `MacEmulVideo.asm:64-66` states the design rule: no depth switching, so no mode ladder.
- Video DRVR (`:293-334`): flags `$4c00`, five `jmp` stubs to Open/Prime/Control/Status/Close, name
  `.Display_Video_Apple_Amiga1`, version 1. Amitosh's driver is 0x72 bytes of stubs that EmulOp into C++ (`slot_rom.cpp:284-318`): same idea.
- Gamma dir `$40` -> id `$80` -> "Mac HiRes Std Gamma" id `$2000`, 1 channel, 256 entries, 8 bit (`:336-365`).
  The curve is brighter than linear (idx 1->5, 8->0x17, ~0x80->0xAB, 255->255). Identical bytes in `slot_rom.cpp:324-349`.
- CPU sResource swaps to `CPU_68040` name/type on a 68040 (`:108-117`); Ethernet sResource `OpenAtStart` (`:430-443`).
- sPRAM: not declared in the ROM. The default-mode byte lives in real slot PRAM, accessed from the driver (4.4).

### 2.2 What is patched around it (`MacEmulPatches.asm`)
- Machine record (MachDef) found by pattern `dc000505 3fff0100` (`:241-253`). ModelID forced to **14 (Quadra 900)
  only with a 1 MB ROM and "MacOS 8 mode"** (`:257-261`); otherwise the ROM's own (IIci). 3.9 changelog: Quadra700
  on 040/060 (`changes:437`, not found as code in 3.11; the surviving rule is the 1 MB test).
- **VideoDef rewritten** (`:288-298`): two records of {base, base, base, `$0b560000`} all set to `ScrnBase1`.
  **SlotDef** (`:300-306`) = `03 08 08 08 ...` (no NuBus slots), identical to Basilisk's `rom_patches.cpp:1207-1211`.
  The VideoDef rewrite has no Basilisk counterpart (existing doc `docs/SHAPESHIFTER-PORT.md` already notes this).
- PRAM at every reset (`:702-716`): `NuMc` at `$0c`, OSDefault=MacOS (`$76`), 32-bit mode byte `$8a`=%101, EtherTalk if
  no SCC, volume 0 without audio. Initial values at load (`MacEmul.asm:1231-1235`): `$78`=`ffff0000` (startup driver: any),
  `$10..` SysParam `a8000022 cc0acc0a`, `$1c`=`00026300`, `$08`=`1788004c`.
  Correction to the existing doc: Amitosh/Basilisk also loads XPRAM defaults with `NuMc` (`main.cpp:104-132`); the
  difference is `$08..$0b` = `13 88 00 cc` there vs `17 88 00 4c` here, and ShapeShifter re-forces `$76/$8a` every reset.
  I could not establish what `$08` means to the ROM; low odds.
- VBL: the ROM's own VBL entry is NOPped "otherwise every VBL is called twice" (`:452-453`).

## 3. Open, Control, Status: what the Mac is told (`MacEmulVideo.asm`)

### 3.1 Open (`:157-272`)
Finds its own sResource with `SNextTypesRsrc` by type 3/1/1/4242 (slot `$86`) or 4243 (`$87`), fetches the ROM gamma with
`SFindStruct`/`SGetBlock` and **keeps a pointer to it as the live gamma table** (`:207-225`). Initial state: gray flag
clear, `vCurrentMode = vDefMode = $80`, `vNumColors = 1<<(1<<mode)`, direct flag for 15/24-bit (`:232-249`), a 16-byte
slot queue element allocated, then `EnableVGuts` (`:634-640`): `SIntInstall` type 6 with `BeginIH` that just returns 1.
Prime = `DisposeHandle` of d1 then jump to Open (`:285-287`; purpose not established). The palette is **not** touched at Open (zero state).

### 3.2 Control: only codes 0-9 (`:295-326`)
Anything above 9 is `controlErr` (`cmp.w #9,d0; bhi`). So: no `SwitchMode` (10), no `SavePreferredConfiguration` (16).
| Code | ShapeShifter | Notes |
|---|---|---|
| 0 Reset | csMode=`$80`, csPage 0, csBaseAddr (`:319-322`) | Amitosh stock Basilisk returned controlErr; `case 0` now added |
| 1 KillIO | ok | |
| 2 SetMode | ok iff mode == current (`:330-334`, `VCheckMode :842`), returns base | can never change depth |
| 3 SetEntries | `:337-545`, see 3.4 | error in direct modes |
| 4 SetGamma | `:548-599`; accepts gVersion 0, gType 0 or 24; reallocates if bigger; nil = linear ramp (`:601-612`) | applied to the *next* SetEntries only, not retroactively |
| 5 GrayPage | **only checks page==0, paints nothing** (`:615-618`) | Basilisk fills a dithered pattern |
| 6 SetGray | `vGrayFlag = (csMode byte & 1)` (`:621-623`) | |
| 7 SetInterrupt | records flag, installs/removes the SInt element (`:626-645`) | no real VBL source behind it |
| 8 DirectSetEntries | controlErr | direct modes have no palette and no gamma in this driver |
| 9 SetDefaultMode | `SReadPRAMRec` / patch byte 3 / `SPutPRAMRec` (`:655-668`) | persists in slot PRAM |

### 3.3 Status: only codes 2-9 (`:679-791`)
2 GetMode (`$80`, page 0, base); 3 GetEntries (returns `vLoadRGBColors`, i.e. the post-gamma/post-gray values, 8 bit
doubled to 16, `:709-744`); 4 GetPages (1); 5 GetPageBase; 6 GetGray (flag); 7 GetInterrupt; 8 GetGamma (the pointer); 9
GetDefaultMode: byte 3 of the sPRAM record (`:777-787`, **zero on a fresh PRAM**). Everything else, including
GetConnection, GetModeTiming, GetNextResolution, GetVideoParameters, GetCurrentMode, GetPreferredConfiguration,
GetMultiConnect: `statusErr` (`:790`). So the Display Manager never gets a "modeless connection" answer; the Mac runs
the classic Slot-Manager path.

### 3.4 Palette, gamma and gray, step by step (`:337-545`)
1. Reject nil table, reject direct mode, count must be <= numColors (`:337-363`).
2. Gamma tables located: red table = after the formula data; with 1 channel all three share it; with 3 channels the
   offsets are `gDataCnt * ceil(width/8)` (`:343-359`).
3. Per entry (sequence or indexed by `csStart` sign): take the 16-bit R,G,B. If gray flag: luminance
   `L = (R*0x4ccc + G*0x970a + B*0x1c29) >> 16` (.299/.587/.114 in 16-bit fixed point; `:383-393`), then R=G=B=L.
   Take the top `dataWidth` bits as index (`bfextu`), look up the gamma byte per channel (`:398-400`).
4. Store as replicated 32-bit values (`0xRRRRRRRR` etc.) in `vLoadRGBColors` (`:433-438`).
5. Push to the display: planar screen without V39: `SetRGB4` per entry (4 bit); with V39 and CyberGfx: one
   `LoadRGB32` for all entries after the loop (`:514-539`); EGS: `SetRGB8`; external driver: its `LoadRGB32` hook gets
   the whole 256*3 long table (`:524-534`). Each entry is pushed as it is parsed; the bulk call happens once at the end.
6. **SetGray does not repaint anything and does not re-run the table.** It only changes how later SetEntries are mapped.
   Real Mac OS follows `SetGray 1` with a fresh `SetEntries` of its own.

Gamma applies only to indexed modes. Amitosh's `driver_open` builds a *linear* ramp (`set_gamma_table(0)`, `video.cpp:469-472`)
even though its comment says "find default"; ShapeShifter uses the ROM table. Output colours differ in brightness
(ShapeShifter brighter mid-tones). Either can be right for a PC monitor; make it a pref.

### 3.5 The gray question: why does Amitosh get `cscSetGray 1` and gray, while ShapeShifter gives colour?

What I can establish from the sources, side by side. Items marked SAME were checked and cannot explain it.

| Answer / property | ShapeShifter | Amitosh | Verdict |
|---|---|---|---|
| sRsrc VidAttributes `$7d` | 6 (`Slot:262`) | 6 (`slot_rom.cpp:212`), 7 tried | SAME, no effect |
| Mode record params (pixel type/size/cmp, devtype) | as 2.1 | `slot_rom.cpp:108-176` same values | SAME |
| Gamma sResource | identical bytes | identical bytes | SAME (but driver ignores it) |
| Gray flag at Open | 0 | `luminance_mapping=false` (`video.cpp:454`) | SAME |
| GetGray/SetGray semantics | flag | flag | SAME |
| Mac mode ids | one id `$80` for the chosen depth | ids assigned to *available* depths in order (`video.cpp:94-100`): in a CGX screen with 8/16/32 only, `$80`=8 bit, `$81`=16, `$82`=32 | DIFFERENT, but ShapeShifter's `$80` can also be 8 bit |
| Mode ladder | none, no switching | several depths, `SetMode` really switches, ROM patched at runtime (`video.cpp:373-425`) | DIFFERENT |
| Display Manager visible | no: status/control > 9 are errors | yes: GetConnection(8, flags `0x43`), GetNextResolution, GetVideoParameters, GetModeTiming (`video.cpp:808-945`) | **DIFFERENT, the biggest behavioural gap** |
| Reset (control 0) | answered | was controlErr, `case 0` now added | was DIFFERENT |
| Default mode storage | real sPRAM, **zero on a fresh PRAM** | host variable = current depth id (`video.cpp:455-456`) | DIFFERENT |
| Palette at Open | untouched | solid 50 % gray 256 entries (`video.cpp:216-224, 475`) and again on every mode switch (`:364`) | DIFFERENT (explains a *gray screen*, not `SetGray 1`) |
| Machine record / ModelID | MachDef patched, VideoDef rewritten, IIci or Quadra900 | model from prefs, VideoDef untouched | DIFFERENT |
| PRAM defaults | `$08`=`1788004c`, forced every reset | `13 88 00 cc` only if signature missing | DIFFERENT, meaning unknown |
| Minor length | real size | 0 | DIFFERENT, probably harmless |
| Primary/SecondaryInit | present, no-op | absent | DIFFERENT, probably harmless |

Important observation: a dithered gray desktop is also what a **1-bit** Mac looks like, and Amitosh's window mode only
offers 1 bit (`video_amiga.cpp:~268-271`, `add_modes(...VDEPTH_1BIT)` and colour only when `window_depth` is 8/16/32).
Check which depth the gray reports were really in before chasing `SetGray`.

I could not establish from source who sends `cscSetGray 1`: neither driver contains the logic, it is in the Mac ROM /
System. The decisive, cheap experiments, in order (all in Amitosh, no ShapeShifter code needed):
1. **Log the caller.** In `driver_control`/`driver_status` log code, and 3-4 return addresses from the Mac stack
   (`r->a[7]` in the EmulOp handler). A ROM offset (`< ROMSize`) means Start Manager; a heap address means a System
   extension (Display Manager, Monitors). Also log whether `SetGray 1` precedes or follows the first `GetNextResolution`/`GetConnection`.
2. **Classic-driver switch** (`AMITOSH_CLASSIC_VIDEO`): make control 10/16 and status > 9 return controlErr/statusErr
   exactly like ShapeShifter (table 3.2/3.3), keep one depth. If gray disappears, bisect: first `GetConnection`
   (flags 0x43 "all modes valid and safe, non-standard tagging"), then `GetModeTiming`, `GetNextResolution`.
3. **sPRAM default mode**: implement 9 and status 9 through `SPutPRAMRec/SReadPRAMRec` as ShapeShifter does (`:655-668`, `:777-787`)
   and also try returning 0 on a fresh PRAM (that is what ShapeShifter's Mac sees).
4. **Single-depth slot ROM** (3.2: one `$80` mode, no runtime patching).
5. **Model id**: try the other of IIci/Quadra with the same ROM; copy the VideoDef rewrite.
6. Palette at Open: set to *black*, not 127 gray, to separate "Mac loaded a gray ramp" from "we left gray in".
Do not spend more time on VidAttributes bit meanings.

## 4. Choosing the screen: modes, depth, what the Mac is shown

### 4.1 Prefs and defaults
`VideoType1/2` (Amiga, CyberGfx, EGS, MacInABox, External), `DisplayID`, `OverscanType`, `VideoMode` (depth), `ScreenX/Y`.
Widths are rounded up to a multiple of 16 (`MacEmul.asm:763-771`; the converters work on whole longwords of 16 pixels).
Defaults (`MacEmul.asm:662-677`): RefreshRate 10, MouseDirect on, BlackBorder on. Two monitors: Amiga-mouse mode off (`:750-753`).
There is **no list of modes shown to the Mac**: one mode, `$80` (3.1). The user's choice in the prefs GUI is the list.

### 4.2 Per type (`DoOpenVideo :1004`)
- **Amiga planar** (`:1019-1147`): only 1/2/4/8 bit (15/24 -> `DOVNoTrueAmiga`). `OpenScreenTagList` with the
  display ID, depth, overscan rect from `QueryOverscan`, quiet, autoscroll; **8 bit gets `SA_Interleaved`** (`:1040-1043`).
  Optional black border via `VideoControl(BORDERBLANK)` (`:1465-1478`). Mac row bytes: from the BitMap for 1/2/4 bit
  (`bm_BytesPerRow << depth`); `ScreenX` for 8 bit (`:1078-1087`).
  **1 bit: no refresh at all, `vScrnBase` is plane 0** (`:1090-1091`): 1-bpp planar is byte-identical to Mac 1-bpp.
  2/4/8 bit: Mac gets a separate buffer (`AllocRefMem`, `:1130`), `IsRefreshing` set, refresh converts chunky to planar.
- **CyberGfx** (`:1154-1303`): needs cybergraphics V40; mode must be a Cyber ID. Depth from the mode: 8 -> 8 bit; 15 -> 15 bit;
  **16 -> refused** (`DOVNo16BitMode`, RGB565 is not what the Mac writes); other -> 24 bit (32 bpp). Opens an
  exclusive quiet screen, loops `ScreenToFront` until it really is first (`:1220-1225`), gets `CYBRMATTR_DISPADR`,
  and **Mac row bytes = width * depth/8** (`:1236-1242`, it does not read the card's modulo).
  Pixel format decides the path (`:1250-1295`): **LUT8, RGB15 (big-endian), ARGB32 = no refresh, the Mac draws straight into card
  RAM**; RGB15PC, BGR15PC, RGB24, BGR24, BGRA32, RGBA32 each get a converter, a Fast-RAM Mac buffer and the refresh task;
  anything else falls to the window path unconverted. LUT8 can be forced to the buffered path by pref `RefreshAlways`
  (`:1252-1254`, `RefPlainCopy`): useful when VRAM reads are slow.
- **EGS**: same idea through `egs.library` locks (`EGSLockProc :3550`). Do not port.
- **External driver** (`:1310-1458`): section 9.
- **Window** (`DoOpenWindow :1465-1507`) is the common tail: borderless custom-screen window `0,0`, full size, `NoCareRefresh`,
  `WA_Activate`, `WA_RMBTrap` (`WindowTags :4105-4117`); the window's UserPort is replaced by the emulator's port;
  IDCMP RAWKEY|MOUSEBUTTONS always, MOUSEMOVE (+DELTAMOVE unless Amiga-mouse) only if not `MouseDirect`, `ReportMouse` on.
- **Mac-in-a-Box** (`:1514-1690`): P96 PIP in a Workbench window (15 bit), else a 1-bit window drawn with `BltTemplate`
  (`WinRefProc :3485-3514`: `BltTemplate` or CGX `WritePixelArray` ARGB).

## 5. The refresh engine (what makes the buffered paths cheap)

### 5.1 Task and gating (`RefTaskMain :2079-2177`)
Process priority 1 (`:3996-3999`), made by `CreateNewProc` only if some screen needs refresh (`:946-950`), handshake by signal.
Loop: check the quit signal, `Delay(RefreshRate)` (DOS ticks = 1/50 s, default 10 = 5 updates/s: a conservative default;
the pref comment says "VBLs"), then skip the round unless
1. `MacRunning` (`:2112`),
2. the emulator window is the active window (`IsEmulActive :3575-3583`; skipped for Mac-in-a-Box),
3. **`PointerBlank` is set** (`:2123`): when the user has released the mouse from the Mac with Ctrl-Tab
   (`MacEmul.asm:2924-2931` -> `TogglePointer`), refresh stops (the Mac-in-a-Box title shows `***FROZEN***`,
   `BoxFrozenName :3836`).
Then per monitor: **Lock** (reads plane pointers or `DISPADR` afresh each time, `:3523-3553`), **Refresh** (the converter),
**Unlock**. Stopping: `CloseVideo` first signals the task and waits for its exit signal (`:1883`, `:2180-2190`).

### 5.2 Dirty tracking: three variants of every converter
1. **MMU pages (default when an MMU exists, `MMURefresh`)**: the Mac buffer comes from `AllocMMU` (`:1841`); at open the
   emulator builds a table of pointers to each page's MMU descriptor (`:1850-1869`). A refresh runs `FlushMMU`, then for each page does
   `bclr #4,(descriptor)` (the 68030/040 M "modified" bit): only pages that were written since last time are converted.
   Free for the Mac: no write hooks. `pflusha` is also issued in the VBL handler so cached descriptors do not hide writes
   (`MacEmul.asm:2745-2753`). Cleared when no MMU (`MacEmul.asm:754-757`). Remainder after the last full page handled separately (`vScreenRest`).
2. **Comparison buffer (no MMU)**: a second full-size buffer `vComparisonBuf` (`:1136-1142`, `IsDeltaRefresh`); the loop compares 8
   source bytes with the saved copy and skips the planar conversion on equality (`Ref8Delta :2945-2970`).
3. **Everything** (`Ref8All :2852`), used if the compare buffer cannot be allocated.

### 5.3 The converters, and why they are quick
- **2/4-bit chunky to planar** (`Refresh2Bit :2203`, `Refresh4Bit :2422`): `add.l d3,d3; addx.w` bit-peeling into plane words:
  one 32-bit read of 16/8 pixels produces whole words for each plane; no per-pixel branches.
- **8-bit chunky to 8 planes** (`:2794-3050`): reads 8 pixels (2 longs), transposes with masks `$0f0f0f0f`, `$55555555`,
  `$3333cccc` into 8 plane bytes (a 8x8 bit-matrix transpose in registers, no lookup table), writes one byte per plane.
  **Self-modifying code**: the `move.b dN,offset(a1)` displacements are patched at open for the row stride between interleaved
  planes (`:1096-1128`), followed by `CacheClearU`. Hence the `SA_Interleaved` screen.
- **RGB15PC / BGR15PC / RGB16PC** (`:3053-3230`): byte swap and channel shuffle using `movep.l` (two interleaved `movep` pairs
  swap 4 pixels per loop, `:3088-3091`), or mask/shift arithmetic on 2 pixels per longword. RGB16PC keeps the last converted
  longword and **reuses it when the next source longword is identical** (`:3207-3226`): large flat areas cost almost nothing.
- **RGB24/BGR24/BGRA32/RGBA32** (`:3235-3440`): `movem.l` 4 pixels (16 bytes) per iteration, re-pack with shifts.
  Packed 24 bpp writes are the slow case (3 byte lanes).
- **RefPlainCopy** (`:3445-3480`): longword copy loop.

## 6. QuickDraw acceleration (`MacEmulQDAccel.asm`)

- **Not trap patches.** It replaces two RAM vectors that the System uses internally: the BitBlt bottleneck
  at low memory `$1a00` and the FastLine at `$1c70` (`:29-35`), saving the old ones (`:29-30`). FastLine only in 8 bit (`:32-34`).
- **When/where installed:** `AccelQuickDraw` is called from `PatchAfterFinder` (`MacEmulPatches.asm:938-942`), a hook run
  after the System file is loaded (via the ADD driver's periodic action), because the vectors only exist once the System has set up QuickDraw. Skipped
  with tooltype `NOQDACCEL`, and **only for monitor 1, CyberGfx, and only when the Mac draws straight into card RAM**
  (`IsRefreshing` false, `:20-23`). In every buffered case the CPU converts anyway and the blitter is irrelevant.
- **BitBlt hook (`:121-187`):** takes over only if source and destination PixMap base are the same and equal to `ScrnBase1`
  (screen-to-screen), and the transfer mode is 0-7 (srcCopy ... notSrcBic): clips the destination against the clip rect kept in
  QuickDraw's frame (`-114..-110(a6)`), derives source coordinates, converts the mode to a blitter minterm (`BlitModeTab :189-196`:
  `$c0` copy, `$e0` or, `$60` xor, `$20` bic, and the "not source" four), then **`BltBitMap` + `WaitBlit`** on the screen's own BitMap.
  Mode 8 (patCopy) with a *solid* pattern and no mask (`-142(a6)`=0) becomes **FillRect** (8-bit: `RectFill` with the pen set to the colour, `:205-280`;
  15-bit: `FillPixelArray` from CyberGfx with the colour converted to ARGB, `:283-349`; 24-bit disabled, "currently causes problems", `:211-212`).
  Mode 10 (patXor) with an all-ones pattern becomes **InvertRect** (`RP_COMPLEMENT` `RectFill` in 8 bit, `InvertPixelArray` in 15/24, `:412-598`).
  Anything else, and all unaccelerated cases, jump to the old routine (`DoOldBitBlt :600`).
- **FastLine hook (`:60-100`):** 8 bit only, only when the line is on screen (`-324(a6)`). If the line's two Y values are equal (a horizontal line) it
  goes to the old routine; otherwise it is treated as a vertical line and drawn as a one-pixel-wide `RectFill` with the Mac pen colour and mode
  (`LineModeTab :104-106`: JAM1, COMPLEMENT, JAM2|INVERSVID), then `WaitBlit`, `ShowCursor` (`$f4c`) and a hand-made epilogue that restores the System's stack frame (`:90-98`).
- **Why it is fast:** VRAM is read very slowly by a 68k over Zorro/PCI. QuickDraw scrolls and blits by reading and writing the
  screen; the hook sends them to the blitter, so the CPU never touches VRAM for the common operations: window drags,
  scrolling, desktop fill, selection invert. Cost per call: a few dozen instructions plus the library call.
- **Fragility:** the frame offsets (`-152`, `-142`, `-136`, `-114`, `-578`, ...) are the local variables of the System's QuickDraw
  `BitBlt` routine, so this is tied to the System version/ROM. It was shipped for System 7.x and MacOS 8 with a 1 MB ROM; anything else needs checking on a live Mac.
- `NoSuperSwitch` is bumped around the CyberGfx calls (`:343-345` etc.): the emulator is in supervisor mode inside a Mac trap and must not be task-switched
  into a library that could block.

## 7. Pointer, mouse and VBL

### 7.1 Three mouse modes
1. **MouseDirect (default, planar/CGX screens):** every Amiga VBL the emulator reads the Denise mouse counters
   `$dff00a` (`MacEmul.asm:2774-2792`, init `:2768-2772`), only if the emulator window is active and input grabbed (`InputActive`):
   byte-wise difference, **halved with rounding** (`:2776-2785`: one Mac pixel per two counts), left button from CIA `$bfe001` bit 6, assembled
   as an ADB mouse packet (`DoMacMouse :2800`). No Intuition messages at all for movement. RMB -> Option key, MMB -> Shift (`:2995-3008`).
2. **IDCMP delta mode** (MouseDirect off): `IDCMP_MOUSEMOVE|DELTAMOVE`, same halving (`DoMouseMove :3014-3034`).
3. **UseAmigaMouse (Mac-in-a-Box only, `:746-748`):** the Mac cursor is not drawn at all. Window-relative pointer position is stored in
   `AmigaMouseXY` (`:3036-3054`, clamped to the screen) and written straight into low-memory `Mouse` (`$830`) every VBL, with
   `CrsrNew` `$8ce` and `CrsrObscure` `$8d2` cleared (`:2757-2762`). `InitCursor` in ROM is NOPped and `SetCursor` (`$818`) is replaced by a stub that
   sets `CrsrNew=-16` and returns (`MacEmulPatches.asm:503-508`, `:911-914`, `:1781-1785`): no cursor ever painted into the frame buffer, hence no dirty rectangles from it.
- Keyboard: `RAWKEY` -> Mac ADB via a static table; key repeat is dropped (`IEQUALIFIER_REPEAT`, Mac repeats itself, `:2904-2905`).
  Ctrl-Tab toggles grab and sends Ctrl-up (`:2924-2931`); Ctrl-Shift-Alt-Esc is emergency shutdown; Ctrl-Shift-Alt-Help is NMI (`:2907-2922`).

### 7.2 The Amiga pointer
Hidden with `SetPointer` and a 16-wide, 2-high **Chip-RAM** null sprite `NullPointer` (1024 bytes, `:4229`, `DefPtrInvProc :3643-3653`), shown again with `ClearPointer`
(`DefPtrVisProc :3673-3678`). `TogglePointer` (`:3593-3637`) flips `PointerBlank` for both monitors and is called once at start (`MacEmul.asm:1378`). The
Amitosh `null_pointer` is 12 bytes of Chip RAM, height 1: valid (`video_amiga.cpp`, `AllocMem(12, CHIP)`).

### 7.3 VBL and timing
- Mac 60 Hz: a **CIA timer set to EClock/60** drives a level-2 server (`MacEmul.asm:882-895`, `IntTimer :2538`); `TimerServer`
  (`:2592-2626`) calls the ROM tick routine (`$196` via the fake chip base, which runs the VBL queue / `Ticks`) and every 60th tick the seconds routine (`$192`).
  Masked if the Mac's SR has interrupts masked (`:2593-2594`). DraCo uses `timer.device` 16667 us (`:2574-2589`).
- Amiga VBL (level 3, `AddIntServer INTB_VBLANK`, `:973-977`): `VBLServer` (`:2702-2754`) does ROM write-protect fixups, the direct mouse read,
  the cursor VBL task (`JVBLTask` `$d28`) and sets `ThreadPreEmptive`. **Not** the Mac's video VBL.
- The video slot interrupt (`SIntInstall`, `BeginIH`) never fires; apps that wait on the slot VBL are served by the 60 Hz tick path. Amitosh stock: `VideoInterrupt()` is empty
  and the 60 Hz tick calls `DoVBLTask(0)` through `Execute68kTrap` every tick (`emul_op.cpp:447-466`), a 68k round trip per frame.

## 8. Disk icons and misc
`DrawDisk1Icon..EraseDiskIcon` (`:3699-3828`) paint a 6-row blinking digit/clear icon straight into the Mac frame buffer
top-right in the current depth to signal disk activity. Nothing to port unless wanted as a status LED (Amitosh could use its own window title or an Amiga-side overlay instead).

## 9. External video drivers (`shapeextvideo.i`, level 2)

- **Format:** a loadable segment starting with `moveq #0,d0; rts`, then `"SHAPEEXV"` and a TagItem list pointer (`:25-36`). The host checks the ID and `SHEV_Level >= 1`
  (`MacEmulVideo.asm:1322-1337`), then reads routine tags: `OpenScreen`, `CloseScreen` (both required), `LockDisplay`, `UnlockDisplay`, `Refresh`, `LoadRGB32`,
  `PointerVisible/Invisible` (`:1339-1389`; missing ones default to no-ops).
- **Call convention:** `a0` = in-taglist, `a1` = out-taglist, `a2` = context, `a6` = utility.library, so a driver needs no globals. OpenScreen is given
  screen X/Y, DisplayID, overscan, video mode, and must return screen, screen base, bytes/row, **refresh type** and optionally the flag `DblWidthWin`
  (`:1403-1426`, tag lists `:4055-4080`).
- **Refresh type decides cost:** `RTYPE_NONE` (Mac draws into the card), `RTYPE_CUSTOM` (driver's own Refresh, Mac buffer is host buffer),
  or one of RGB15PC, BGR15PC, RGB16PC, RGB24, BGR24, RGBA32, BGRA32 selecting the built-in converter (`:1429-1453`, `ExtRefProcTab :3855`).
- **LoadRGB32:** gets a pointer to 256*3 replicated-byte longs (`ExtLRGBOutTab`, `:524-534`).
- **The four shipped drivers** are ~400-480 lines each, all the same shape (open helper library, ask video mode, open screen, return base and row bytes, SetRGB4 palette loop):
  `Picasso.asm` (Picasso II via `vilintuisup.library`: 8 bit none, 15 bit RGB15PC, 24 bit BGR24; `:121-161`), `Merlin.asm` (`hrgsystem.library`: 8 none, 15 RGB16PC, 24 RGB24),
  `RetinaZ3.asm` (`retina.library` + `retinaemu.library`, waits after open "seems to need this", checks the screen opened on the Retina), `DracoGfx.asm` (`dracographics.library`, as Retina).
  Their only real content is the pixel-format table above and library vector numbers.
- Relevance for Amitosh: none. CyberGraphX/P96 cover these cards; the mechanism is useful only as proof that "refresh type" is the whole interface.

## 10. Why ShapeShifter is fast, and where it is not

Fast:
1. **Zero conversion** when the host format equals the Mac's (LUT8, RGB15 BE, ARGB32 on RTG; 1-bit planar): the refresh task does not even exist.
2. **Free dirty tracking** through the MMU modified bits: cost proportional to what changed, no write hooks, no compare reads.
3. **Blitter for the heavy QuickDraw operations** on direct-VRAM screens, avoiding slow CPU reads of VRAM.
4. **Hand-tuned converters** (register transpose, `movep`, longword reuse, `movem` bursts, self-modifying strides, interleaved planar screens).
5. **Gating**: no work when inactive, frozen, or Mac not running; a low-priority task so conversion never delays emulation.
6. **No cursor in the frame buffer** (Amiga-mouse mode) and hardware-register mouse (no input.device latency).
7. **One mode, no mode switch**: no re-open of screens, no ROM patching, no Display Manager traffic.

Slow or weak:
- Default refresh is 5/s (`Delay(10)`), so planar screens feel laggy; fine for RTG-direct only.
- No dirty-rect hints from QuickDraw; no MMU means a full compare buffer pass (twice the memory traffic).
- RGB565 RTG screens refused; 16/24-bit planar impossible; 24-bit PatBlt acceleration disabled for bugs.
- Accelerated paths depend on private QuickDraw frame layout.

## 11. Ordering and timing constraints (what must not be reordered)

1. Open video (screens, buffers) **before** building and copying the slot ROM; `InitSlot` documents "after OpenVideo and OpenNetwork" (`MacEmulSlot.asm:61-63`). Amitosh's `InstallSlotROM` already follows this ("after VideoInit").
2. Slot ROM copied to ROM top, then CRC computed; any later patch (Amitosh's `switch_mode`) must recompute (`ChecksumSlotROM`) and call `SUpdateSRT`.
3. Screen opened and brought to front (`ScreenToFront` until first) **before** reading `DISPADR`; read it again on each lock if the screen may move.
4. Window with `NoCareRefresh`, `RMBTrap`, `Activate` opened last, replacing the UserPort; IDCMP set after (`:1488-1504`).
5. Refresh task created last, after all screens (needs the converter table filled), stopped first on close.
6. Palette pushes happen inside Control; for planar OCS/ECS (no V39) one `SetRGB4` per entry, V39 one `LoadRGB32`.
7. QuickDraw hooks only after the System file is loaded (`PatchAfterFinder`).
8. In Mac interrupt servers `NoSuperSwitch` must be raised around calls that can switch tasks.
9. 8-bit planar: patch row-stride displacements and `CacheClearU` before the first refresh (`:1096-1128`).
10. Skip VBL-driven work if the Mac masks interrupts (`statVBL/statTimer` mask test).

## 12. What Amitosh should do (concrete, ranked)

Current state (read, not run): `video.cpp` is stock Basilisk plus VIDLOG and a runtime-patching `switch_mode`;
`video_amiga.cpp` has `driver_window` (1 bit, `BltTemplate`), `driver_screen_cgfx` (direct VRAM, CGX 8/15/32 only), and a new `driver_chunky`
(Fast RAM Mac buffer, 16-row band compare against a shadow copy, `WritePixelArray`/`WriteLUTPixelArray`).

1. **Gray first (section 3.5).** Add the call-trace with caller addresses; add the `AMITOSH_CLASSIC_VIDEO` switch; test single depth; make
   default mode persist in sPRAM or return 0 like ShapeShifter. One of these will isolate it. Also stop painting 127-gray into the palette at Open (use black).
2. **Reduce the Mac's choices.** Offer exactly the depths that are cheap and correct on the chosen display (8, 16 RGB555, 32 xRGB), ids `$80...` in a stable order, and avoid a
   *runtime* mode switch where possible (it reopens the screen and rewrites ROM bytes; ShapeShifter never does). If DM is needed for MacOS 8 resolution changes, keep it, but make it a pref.
3. **Direct path for the matching formats** (the single biggest win, `driver_chunky` currently never does it): when the CGX/P96 pixel format is LUT8, RGB15 (BE) or ARGB32, let the Mac draw directly into card memory
   (`RefreshType NONE`), exactly like `:1250-1283`, with `RefreshAlways`-style fallback to the Fast RAM buffer when VRAM reads are slow (Zorro). On PiStorm/Vampire/Emu68 the RTG
   memory is host RAM, so direct is usually best. Keep `driver_chunky` for everything else.
4. **Dirty rectangles without an MMU.** Replace "compare the whole frame every tick" (3 MB twice at 1024x768x32 per frame) by: (a) QuickDraw bottleneck hooks (BitBlt/FillRect/StdText equivalents) that record a dirty
   rect, (b) the existing 16-row band compare only for bands flagged dirty, (c) a slow full compare every N ticks to catch direct pokes. Use the MMU modified-bit method only as an optional extra on CPUs where it is safe, never as a requirement (project rule).
5. **QuickDraw accel for the direct path** (high risk): port `BitBlt` (screen-to-screen 8/15-bit, modes 0-7), solid-pattern FillRect and InvertRect, installed after the System is loaded
   (`PatchAfterFinder` equivalent), only when drawing directly into VRAM. Verify frame offsets on every ROM/System supported; guard with a ROM check and the `NOQDACCEL` tooltype. In the Fast-RAM-buffer path, hook
   the same entry points only to **record dirty rects**, not to blit (the CPU is fast on Fast RAM).
6. **Converters.** Port the idea (not the code) of `RefRGB16PC` (longword reuse), `RefRGB24` (`movem` 4 pixels), and the 15-bit `movep`/shift swaps for byte-swapped formats; add RGB565 conversion (ShapeShifter refuses it)
   with 2 pixels per longword mask/shift (green LSB duplicated). Replace the 15-bit lookup table `tab15` (128 KB, cache hostile on 060) by arithmetic. Add BGRA/RGBA converters (listed in `docs/BACKLOG.md` "16/32-bit screens").
7. **Pointer.** Offer ShapeShifter's two good ideas: (a) hardware mouse counters read in the VBL (`$dff00a`, halve) as relative-mouse mode for exclusive screens; (b) *Amiga-pointer-only* mode for window and RTG screens: do not draw the Mac cursor,
   write `Mouse` (`$830`)/clear `CrsrNew` each tick, NOP ROM `InitCursor`/stub `SetCursor`. That removes the cursor from the frame buffer, which is the main source of needless dirty regions and lag.
   Note Amitosh found relative mouse mode "crashed Mac OS during boot" (`video_amiga.cpp` comment); the ShapeShifter ADB packet builder (`DoMacMouse`) is the reference.
8. **Gating.** Make the presenter and the 60 Hz window timer conditional on: Mac running, our window/screen active or front, input grabbed. ShapeShifter saves most idle CPU this way (existing BACKLOG item "CPU stays at 100 % on idle desktop").
9. **Bug to check:** in `periodic_func` the 60 Hz timer that calls `drv->present()` is started only `if display_type == DISPLAY_WINDOW` (`video_amiga.cpp:599`), but `driver_chunky` is also used for `DISPLAY_SCREEN_CGFX` above 8 bit (`video_open`). Unless the edit in progress changes this, the chunky RTG screen is never presented.
10. **Refresh rate.** Make it independent of the Mac: drive present from the 60 Hz timer already running (`main_amiga.cpp:552-603`) or a `timer.device` 1/50 s, default 60/30 Hz with `frameskip`; ShapeShifter's 5 Hz default is not a model.
11. **VBL.** Run `DoVBLTask` cheaper: call the ROM tick routine directly (ShapeShifter calls `$196`) instead of an `Execute68kTrap(0xa072)` per frame; mask-aware as in `:2592-2594`.
12. **Gamma.** Use the ROM gamma table optionally ("Mac gamma on/off") for indexed modes; ShapeShifter does, Amitosh builds a linear ramp.
13. **GrayPage.** ShapeShifter's is a no-op and Mac OS is fine with it; Basilisk's pattern fill is only worth keeping if something visibly needs it.
14. **Do not port:** EGS, Mac-in-a-Box PIP, the four external drivers, A-Max/Emplant, disk-icon overlay, the two-monitor path (until single monitor is solid), `MMURefresh`.

## 13. Open points (not determined by reading)
- Who sends `cscSetGray 1` and why (3.5). Needs the logged trace.
- Meaning of PRAM `$08..$0b` and the machine-record VideoDef fields (`$0b560000`).
- Whether Amitosh's default `$80`-is-8-bit numbering matters to the Mac.
- Exact System/ROM combinations for which the QuickDraw vectors `$1a00/$1c70` and the frame offsets hold. Test on the target Mac OS before shipping accel.
- Any statement of hardware support is unproven until run on hardware (project rule).
