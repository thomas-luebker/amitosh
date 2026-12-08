# ShapeShifter 3.11: storage, shared folders, SCSI, settings GUI

Read-only study of `upstream/shapeshifter/src` against Amitosh (`src/basilisk/AmigaOS`,
`src/amiga/gui`). Line numbers are for the original Latin-1 files.
Not read: `MacEmul.gui` is a PowerPacker (PP20) blob of the compiled GUI. The layout
comes from `MacEmulGUI.i/.s` and `MacEmulPrefs.asm` instead. The comments are German
and were translated by reading. Nothing here was run on hardware.

## 0. Correction to the brief

`MacHandler.asm` does not show Amiga folders on the Mac desktop. It does the opposite:
it mounts a Mac (HFS) volume as an AmigaDOS volume, so Amiga programs can read and
write the Mac disk. See section 3. ShapeShifter has no shared Amiga folder on the Mac
side. That feature is Basilisk's ExtFS, which Amitosh already has. So Amitosh is
ahead on "shared folder" and behind on "Amiga sees the Mac disk".

## 1. Disks: ADD, AFD and the drive model

ShapeShifter replaces the Mac Sony floppy driver and adds drivers of its own. It does
not use the ROM's SCSI disk path for these.

| Mac drive no. | What | Source |
|---|---|---|
| 1, 2 | Amiga floppy drives (mfm.device, trackdisk, DraCo `dracodisk.device`) | MacEmulADD.asm:97-166 (SearchFloppys), 322-379 |
| 3, 4 | "DeviceDisk 1/2": any Amiga block device or partition, shown as an HD20-style fixed disk | MacEmulADD.asm:380-452 |
| 5, 6 | "FileDisk 1/2": a file used as a hard disk (hardfile) | MacEmulAFD.asm:32 (`AFDDrive = 5`), 72-155 |

### 1.1 ADD (Amiga Device Disk), `MacEmulADD.asm`

- **Floppy detection.** `SearchFloppys` asks `disk.resource` (`GetUnitID`) for the
  first two non-empty units, DF0-DF3, and stores them as `Floppy1/Floppy2` (:97-139).
  `Floppy1/Floppy2` are prefs, so the Mac-to-Amiga floppy mapping can be changed. There
  is a "Search floppies" button (MacEmulPrefs.asm:367). On DraCo it uses
  `dracodisk.device` instead (:141-166).
- **Inhibit.** An option runs `DOS Inhibit` on the drive so AmigaDOS leaves it alone
  while the Mac owns it (:1195-1215).
- **Media change.** One IORequest does I/O. A second sits on `TD_ADDCHANGEINT`
  (:1777), with `TD_CHANGESTATE` and `TD_PROTSTATUS` polled by a VBL task. Insert and
  eject therefore show up on the Mac desktop. Drive and disk icons come from the
  driver (`dsDiskIcon`, `dsDriveIcon`, :340-345).
- **Floppy formats.** `Get Format List` reports 1440 or 2880 sectors depending on
  `dsHDDisk`, which comes from `TD_GETDRIVETYPE` (:845-860). An optional
  tooltype (`Kludge720K`, MacEmul.asm:530-534) reports 1439. MFM-format floppies only: no
  GCR or Mac 400K/800K support, because the Amiga drive cannot write GCR.
- **Workarounds worth knowing.** mfm.device V40.6 trashes d3 in OpenDevice (:1741).
  mfm.device older than V41 needs "crap mode" with a single shared IORequest
  (:1745-1757, :1838).
- **DeviceDisk = a partition.** The prefs hold device name, unit, start sector,
  sector count and max transfer (MacEmul.asm:3501-3586). Sectors are always 512 bytes.
  It is registered as an HD20 drive: `dsStartByte = StartSector*512`,
  `dsDriveSize = Sectors` (:393-407).
- **Max transfer.** Per-disk limit, rounded down to 512, applied by splitting reads and
  writes (:403-407, :1304-1343). It works around devices that fail on large transfers.
- **Removable flag.** `ADDRemovable1/2` decides whether `DTOpenDevice` treats the
  disk as removable (:1179-1190, :1711-1800).
- **Picking a partition by DOS name.** `AnalyzePart` (:1891-1960) takes `DH0:`,
  locks the DosList, reads `FileSysStartupMsg` and `DosEnvec`, and fills the five
  fields. The block size comes from `de_SizeBlock`, so a 1 KB-block RDB partition
  works. The GUI offers this through an ASL requester where the user types a
  partition name (MacEmulPrefs.asm:1690).
- **Boot choice.** `BootFrom` can be any, FileDisk 1, DeviceDisk 1, or CD-ROM
  (MacEmul.asm:1275-1290). "Any" is the default. The ROM's normal drive scan
  otherwise decides.

### 1.2 AFD (Amiga File Disk), `MacEmulAFD.asm`

- A hardfile is opened with `MODE_OLDFILE`, and size = `fib_Size/512`
  (:72-155). Empty names are skipped. The file is raw, so there is no DiskCopy or
  ISO detection and no partition map; the Mac reads it as one HFS volume.
- **I/O.** A subtask (`FileTaskMain`, :492) does `Seek`/`Read`/`Write` with a
  cached file position (`dsFilePos`) to avoid redundant seeks. `PrimeAsync/PrimeSync`
  (:280-286) choose asynchronous I/O (`ASYNCIO = 1`, :22).
- **Control calls.** Eject and Format are accepted and ignored ("nothing is
  formatted here", :330). `Get Drive Info` returns "unspecified fixed drive"
  (`$0401`, :345). A periodic `accRun` posts a disk event so the volume mounts
  (:300-312).
- **Hardfile creation.** A "Make..." button next to each FileDisk (the
  `GD_MakeAFD1/2` gadgets). It opens a small "Size in KB" window
  (`EnterSizeWindow`), then an ASL save requester, then `Open(MODE_NEWFILE)`,
  `SetFileSize`, and writes 2048 zero bytes at the start (MacEmulPrefs.asm:1878-1960,
  buffer `AFD2kEmptyBuf` at :3339). A new disk is not formatted. The Mac says
  "unreadable disk, initialize?" on first boot. Failure shows `MSG_BADAFD`.

### 1.3 Basilisk / Amitosh equivalent

- Basilisk `Sys_open` (sys_amiga.cpp:170-277) handles files and devices. Device syntax
  is `/dev/<name>/<unit>/<flags>/<startblock>/<blocks>/<blocksize>`. It probes
  `NSCMD_DEVICEQUERY` and uses 64-bit `NSCMD_TD_READ64/WRITE64` where offered. That is
  a clear improvement on ShapeShifter (no 4 GB limit, any block size).
- File images get layout detection (`FileDiskLayout`, :217). That covers raw, DiskCopy
  4.2, partitioned images and ISO, none of which ShapeShifter could do.
- The core takes any number of `disk`, `floppy` and `cdrom` prefs (disk.cpp:155-161,
  sony.cpp:155-161, cdrom.cpp:291-297). ShapeShifter has two FileDisks and two
  DeviceDisks.
- Auto-discovery is thin. `SysAddFloppyPrefs` (sys_amiga.cpp:114-123) adds HD floppies
  (DRT_150RPM) as `/dev/mfm.device/N/0/0/2880/512`, and always trackdisk-style mfm.
  `SysAddDiskPrefs` is empty and `SysAddCDROMPrefs` is `//!!` (:132-153), so CD-ROMs are
  never found automatically.
- Removable media: `SysIsDiskInserted`, `SysEject`, `SysPreventRemoval` exist
  (:643-818). It is not verified here whether the DiskTask-style change interrupt
  exists. ShapeShifter registers `TD_ADDCHANGEINT`, so check Basilisk's polling.

## 2. SCSI emulation, `MacEmulSCSI.asm`

ShapeShifter emulates the **SCSI Manager** and forwards commands to real Amiga devices.

- **Layout.** Mac IDs 0-6 each have their own device name and unit prefs
  (`SCSIName0-6`, `SCSIUnit0-6`, MacEmul.asm:3532-3550). Defaults: `scsi.device`, units
  0..6, all enabled (`SCSIEnable = $7f`, MacEmul.asm:624-651). IDs can be switched
  off one by one, a fix for machines where probing ID 0 fails (`changes`: "SCSI-IDs
  einzeln schaltbar").
- **LUNs.** Eight LUNs per ID are opened as `unit + LUN*10` (:148-215), the usual
  Amiga convention.
- **Probe.** An Inquiry via `HD_SCSICMD` + autosense stores the device class per
  ID/LUN (:196-215). Class 5 = CD-ROM, which drives `.AppleCD` (:1195).
- **Boot guard.** `SCSILoadPatch` stops the Mac booting from anything but a direct
  access disk (:293-303).
- **Commands.** `SCSIDoCmd` caches the command (:432). `SCSIRead/SCSIWrite` run the
  transfer through the Mac's TIB (transfer instruction block) interpreter
  (:587-1004). A "simple transfer" check (:783-870) allows one contiguous move.
  `SCSIDirect` skips the bounce buffer if the TIB is simple (:601, :654).
- **Fast-crap / "Summer" mode.** Works around `z3scsi.device` (Fastlane Z3) returning a
  wrong `scsi_Actual` (:618; readme explains it). The GUI label is "Summer mode".
- **AppleHD emulation.** On Mode Sense page `$30` it rewrites the reply to look like an
  Apple drive ("APPLE COMPUTER, INC") so Apple's formatting tools (HD SC Setup)
  accept a third-party disk (:500-541). It only applies to direct-access devices.
- **Buffer memory type.** User-selectable: Chip, 24-bit DMA, or any (`SCSIMemType`,
  buffer at least 64 KB, :34, :1090). This fixes DMA controllers that cannot reach Fast
  RAM. ROM memory type is chosen separately.
- **AppleCD.** A generic `.AppleCD` driver at refnum `CDROMRefNum` (:1184-1320):
  pre-read/main-read/post-read for non-2048 sectors (:1323-1460). It fakes the root
  block on read errors so audio CDs still mount (:1458). The Control routine
  (:1479-2094) is a long list of audio and TOC calls (play, pause, scan, volume).
  Status (:2094) and eject/lock (:2242-2290) follow. Boot from CD is supported.

### 2.1 Basilisk / Amitosh equivalent

- `scsi_amiga.cpp` is the same idea in C: 8 IDs x 8 LUNs, `scsiN` prefs as
  `device/unit` (:63-129), autosense with the "fake Request Sense from stored sense
  data" shortcut (:240-250). Direct transfers exist but only for memtype 2 (:63-80).
  The Mac-side SCSI Manager is common code (`scsi.cpp`).
- **Missing:** no GUI for any of it in Amitosh. The GadTools/MUI windows
  (`settings.h:23-34`) have no SCSI, CD-ROM, floppy-drive or serial fields. The
  full Basilisk editor has them (prefs_editor_amiga.cpp:96-110, panes at
  :144-148) but is **not built** (Makefile:25-31 lists `prefs_editor.o`, `settings.o`,
  `gui_mui.o`, `gui_gadtools.o` only). So these are `prefs` file edits today.
- **Missing:** the AppleHD-emulation trick, "fast-crap" mode, per-ID enable, and a
  memory-type default tuned per card family. Unknown whether the common `scsi.cpp`
  does the Mode Sense rewrite. Not checked.
- **Missing:** CD audio in the Mac (play/pause/volume) is implemented for Amiga
  (`SysCDPlay`... sys_amiga.cpp:820-1120), so this is covered where the CD device
  speaks SCSI-2 audio.

## 3. MacHandler: Mac volumes as AmigaDOS volumes, `MacHandler.asm`

2836 lines. An Amiga DOS handler, started per Mac volume by `Mount`; it only works
while ShapeShifter is running.

- **Mounting.** `Main` refuses to run as a CLI program (:157-160). The startup packet's
  Arg2 is the Mac volume index (:196-200). `GetVolInfo` calls `PBHGetVInfo` by volume
  index (:2284-2293). It adds a `DLT_VOLUME` DosList entry (name from the Mac volume,
  creation date, `ID_DOS_DISK`) (:213-250). It sends a disk-inserted event
  (`SendEvent`, :252). On exit it removes the entry and sends "removed" (:262-295).
  No automatic remount when the Mac volume appears: the mountlist entry is static.
- **How it calls the Mac.** Via the **ShapeShifter semaphore**
  (`"ShapeShifter Semaphore"`, shapesupport.i). It checks `ss_MacRunning`, fills a
  `MacProc` and calls `ss_ExecMacProc` (:2150-2180). The Mac routine runs in the
  emulator in supervisor mode and `Signal()`s the handler task when done. One call at a
  time. This is the "interface to call Mac routines from Amiga programs" added in
  V1.7 (`changes`). Everything is the real File Manager (`PBHGetFInfo`,
  `PBHOpen`, `PBHOpenRF`, `PBHRead`...). That is why names, dates and fork sizes are
  always right.
- **Actions** (table at :394-1530): LOCATE_OBJECT, EXAMINE_OBJECT/NEXT/FH, PARENT,
  COPY_DIR, SAME_LOCK, FINDINPUT/OUTPUT/UPDATE, READ/WRITE/SEEK, CREATE_DIR,
  DELETE, RENAME, SET_PROTECT, SET_DATE, SET_COMMENT, DISK_INFO, RENAME_DISK,
  FLUSH, IS_FILESYSTEM. Locks are `MacObject` records (volume, parent dir ID, dir ID,
  position, size, name; :106-122). So directories are addressed by HFS directory ID,
  not by path walking.
- **Type/creator mapping.** Two-way and explicit:
  - The **file comment** is `"TEXT/ttxt"` (4+1+4). `SET_COMMENT` writes it into
    `ioFlFndrInfo` (`fdType/fdCreator`) via `PBHSetFInfo` (:985-1048). It must be
    exactly 9 characters (:1004), or `ERROR_OBJECT_WRONG_TYPE`.
  - `EXAMINE` returns the type/creator as the comment (:699-800), so `ls`/Workbench
    show them.
  - New files default to `TEXT`/`ttxt` (:170-171).
- **Resource forks.** `ACTION_USER` 2050 (`MacHandler.asm:1527`) switches the whole
  handler between data and resource fork (`UseRsrcFork`). When set, opens use
  `PBHOpenRF` (:2519, :2531, :2560) and sizes use `ioFlRLgLen` (:739). No separate
  Amiga name for the fork, and the switch is global state, so concurrent users of
  the volume can interfere.
- **Dates and attributes.** Mac seconds <-> DateStamp (:1664-1695). Protection bits
  map to the Mac lock flag (`SET_PROTECT`, :898).
- **Known fix** from `changes:321`: "Destination file removed" bug when copying.
- **Gaps in the original** (visible in the code): no HFS+ concept (pre-8.1 only),
  no links, no `ACTION_EXAMINE_ALL`, global fork switch, no automatic mount.

### 3.1 The other direction: Amiga folder on the Mac (Basilisk ExtFS)

- Common code `extfs.cpp` presents a host directory tree as a Mac volume. The prefs
  key is `extfs` (prefs_items.cpp:35). It is a single root path. Amitosh's GUI has one
  "shared folder" field, and `prefs_amiga.cpp` defaults it to `WORK:`.
- Finder info and resource forks live in **helper directories** beside the data:
  `/path/.finf/<file>` (32 bytes FInfo+FXInfo) and `/path/.rsrc/<file>`
  (extfs_amiga.cpp:69-141, :216-300). A name starting with `.` is hidden from the
  Mac (extfs.cpp:1333, :1457, :1519) so these folders do not show up on the Mac.
  They do show up in Amiga Workbench, and on `DOS` they appear as unrelated
  directories. A file renamed or deleted on the Amiga leaves orphans.
- Type/creator without a `.finf`: a **built-in extension table**, ~55 entries
  (`.txt`, `.jpg`, `.lbm` -> `ILBM`/`GKON`, `.sit`, `.8svx`, `.mid`...) in
  extfs_amiga.cpp:157-214, applied in `get_finfo` (:216-249). It has no `.lha`,
  `.lzx`, `.dms` or `.adf` entry (checked by reading the table), and only the first match is used. The Amiga file comment is not read as a type.
- Names pass through unchanged: `host_encoding_to_macroman` is a stub
  (extfs_amiga.cpp:395-403), the BACKLOG item "MacRoman file names in the shared
  folder" (docs/BACKLOG.md:69). Amiga names are ISO-8859-1, Mac names are MacRoman,
  so all accented characters and `/` vs `:` differ.
- Compared with MacHandler: ExtFS stores Mac metadata in sidecar files, MacHandler
  stores it in the real HFS volume. Neither maps Amiga protection bits, file notes
  or soft links. Not checked: how long names are handled against the Mac's 31-character limit.
- ExtFS handles data and resource forks, rename, delete, and the `ftruncate` shim
  (:324-393). It is a **file-level** mirror, so Mac programs doing `PBHRead` on
  large files go through DOS packets with no caching. Speed not measured.

## 4. Preferences, `MacEmulPrefs.asm` and the GUI

### 4.1 Preference store

- **Binary struct dump.** The whole `EmulPrefs..EmulPrefsEnd` block is written as one
  file (MacEmulPrefs.asm:1367-1405, read at :1329-1350). The comment says "do not
  reorder": the layout *is* the file format. The version issue is solved by never
  moving fields. Padding fields named `prefsunused1-5` are reserved.
- **A prefs file is a document.** Saving creates a `.info` icon if missing
  (`PutDiskObject`, :1395-1405). Double-clicking the prefs icon starts ShapeShifter
  with that file: first Workbench argument becomes `PrefsName` (MacEmul.asm:571-596).
  The default name is `PROGDIR:ShapeShifter Prefs` (MacEmul.asm:3117). Project > Open
  and Save As give several named machines (MacEmulPrefs.asm:1307-1366).
- **Tooltypes** on the program icon: `QUICKSTART` skips the window and starts
  directly (MacEmul.asm:485-500; `changes` V1.12), plus further tooltypes for QuickDraw acceleration, the 720K floppy kludge, Enforcer and
  debug (exact spellings not checked; MacEmul.asm:485-534).
- **Defaults** (MacEmul.asm:615-692): serial `serial.device/0`, printer port
  `parallel.device/0` flagged parallel, SCSI IDs 0-6 on `scsi.device` units 0-6, all
  enabled, refresh every 10 VBLs, 1-bit Amiga screen 640x480, Overscan Text, memory
  `$1b8000` (units not checked), ROM in any memory, direct mouse, AppleCD on, black
  border on, sound on, `ADDMaxTransfer = -1`, display `$00039024` (VGA Productivity)
  if available else `$00008004` (Hires Interlace). Floppies are searched.
- **Amitosh equivalent.** Text prefs (`ENV:Amitosh_prefs` plus `ENVARC:`,
  prefs_amiga.cpp:34-65), one machine only. `LoadPrefs` writes defaults if the file is
  missing. Defaults added: `extfs=WORK:` and `scsimemtype=0`. The prefs file has no
  per-machine name and no icon-as-document.

### 4.2 Option inventory (all of ShapeShifter's)

Grouped as the original GUI groups them (MacEmulGUI.i constants, MacEmul.asm:3501-3586).

| Group | Options |
|---|---|
| Graphics | video type (Amiga bitplanes, CyberGfx, EGS, "Mac in a Box", external driver), depth 1/2/4/8/15/24 bit, DisplayID (+ picker), width, height, overscan, refresh rate, black border, refresh always, MMU refresh, Amiga mouse pointer, second monitor with the same set (`NumMonitors`) |
| Volumes | FileDisk 1/2 (+ Make), DeviceDisk 1/2: name, unit, start sector, sectors, max transfer, removable, partition picker; Boot from (any / FileDisk 1 / DeviceDisk 1 / CD-ROM) |
| Floppy | Mac drive 1 and 2 mapped to none/DF0-DF3/PH0-1, search, inhibit 1 and 2 |
| SCSI | per ID 0-6: enable, device, unit; SCSI memory type; direct transfers; AppleCD; AppleHD; "Summer" mode |
| Memory | size (integer), largest free block, ROM in fast memory, ROM memory type, "max" button |
| Misc | direct mouse, write-protect ROM, Mac OS 8 mode (Quadra 900 ID with a 1 MB ROM), audio on, use AHI, AHI mode picker |
| Serial | ports A and B: device, unit, "is parallel", picker; use SCC serial |
| Network | SANA-II device, unit, picker |

Not in the list on purpose: no ROM path (it must be called `ShapeShifter ROM` in the
program drawer, MSG_NOROM), no CPU model choice, no RAM disk, no keyboard layout.

### 4.3 How the GUI is organised

- One **main window** (`SettingsWindowTags`, MacEmulGUI.s:1842) with an OK/Cancel pair
  and `Save`, plus **eight buttons** that each open a topic window:
  `OpenGraphics/Volumes/Misc/Serial/Network/SCSI/Memory/Floppy`
  (MacEmulGUI.i:3-14, handled at MacEmulPrefs.asm:696-750). Each topic window is a
  separate GadTools window, so only one topic is on screen at a time, and the main
  window stays small.
- The main window has a menu: Project (About, Open, Save, Save As, Start, Quit) and a
  `Start` button (MSG_START_MENU/GAD). Keyboard: all gadgets have underlined keys
  ("Gadgets in the main window can now be used from the keyboard", `changes` V1.12).
- **What makes it easy:** every field has a picker next to it (ASL requester for
  files, screen mode, partition, device, AHI mode, serial device); MakeAFD creates
  the disk on the spot; Search Floppies fills drive defaults; interdependent gadgets
  are ghosted (e.g. no SCC without SCC hardware, :1329-1350); errors are explained in
  plain words (`MSG_*` set, below) instead of a crash.
- **What does not make it easy:** no first-run flow. The ROM is a manual file copy,
  PrepareEmul is a separate program, and a missing prerequisite is reported when
  Start is pressed (`MSG_NOPREP`, `MSG_NOROM`). There is no wizard and no summary
  page, and eight windows is a lot for a first run. The user must know SCSI vs
  DeviceDisk vs FileDisk.
- **Localisation.** `locale.library` with `ShapeShifter.cd` and a `.catalog` per
  language (`changes` V1.13): about 150 `MSG_*` strings (`Catalogs/ShapeShifter.cd`,
  535 lines), 11 translations (dansk, deutsch, greek, italiano, magyar, nederlands,
  norsk, polski, srpski, suomi, svenska). Gadget labels, menus, requester texts and
  error messages go through `GetString`. `LocalizePrefs` (MacEmulPrefs.asm:937-1300)
  patches the compiled gadget tables with the strings at runtime. The six file
  requester "hail" texts (`MSG_FILEHAIL`, `MSG_DEVICEHAIL`, `MSG_PARTHAIL`...) are
  the only help text. There is no per-gadget bubble help.

### 4.4 Amitosh's GUI today

- Structure: `struct settings` (settings.h:23-34): ROM, up to 8 disk paths (index 0
  boots), one floppy path, one shared folder, one SANA-II choice, a screen string,
  memory in MB, sound on/off. Shared by two windows (MUI `gui_mui.c`, GadTools
  `gui_gadtools.c`), kept equal by the PARITY RULE (settings.h:6-8).
- **Already easier than ShapeShifter** in places: a single window (gui_mui.c:187-222);
  ROM identified by size and checksum with a plain verdict (`rom_verdict`,
  settings.c:100; `find_rom` looks next to the program, :135); a one-click
  `New disk...` with size presets 100 MB-2 GB (`disk_new`, :328; `create_disk`, :168);
  `start_problem` lists what is missing before Start (:215-236); tooltips
  (`MUIA_ShortHelp`); the network device list is built from `DEVS:Networks`
  (`ether_init`, :359); screen modes are listed from CyberGfx at 8 bit.
- **Not there yet:** no SCSI, CD-ROM, floppy-drive mapping, serial port, boot-from,
  max-transfer, AHI mode or refresh options; no `Open/Save As` (one machine only); no
  localisation (strings are English literals, `BACKLOG.md:65`); no first-run
  assistant; no icon-as-document.

## 5. Feature gaps (ShapeShifter has, Amitosh lacks)

1. **Pick a real Amiga partition or device as a Mac disk.** The core can do it
   (`/dev/...` syntax, sys_amiga.cpp:170). There is no way to choose it, because the
   full Basilisk editor is not built. ShapeShifter picks by DOS name (`DH1:`), and
   `analyze_partition` already exists (prefs_editor_amiga.cpp:627-660).
2. **Floppy drive mapping and inhibit.** Amitosh takes a path in a single field.
   The Basilisk core supports multiple floppies but only auto-adds HD drives.
3. **CD-ROM auto-detection and boot from CD.** `SysAddCDROMPrefs` is empty. BACKLOG
   line 17 says a boot floppy must be attached as `floppy`, not `disk`.
4. **Per-ID SCSI device mapping** (real SCSI disks and CD-ROM drives under the Mac
   SCSI Manager) with GUI, per-ID enable, "Summer" mode, direct transfer toggle.
5. **AppleHD emulation** for third-party formatting tools (needs checking in
   common `scsi.cpp` first).
6. **Several named machines** with prefs files that start by double-click
   (MacEmul.asm:571-596), and tooltype `QUICKSTART`.
7. **MacHandler: Amiga programs reading Mac volumes** (type/creator as file
   comment, resource fork select, live in the running emulation). Nothing similar
   exists in Amitosh.
8. **Localisation:** `.cd`/`.catalog` for 11 languages (strings can be reused from
   the ShapeShifter catalogs for equivalent concepts, though the licence of the
   translations needs checking, as `upstream/` is ISC).
9. **Second monitor, overscan, refresh options** (belongs to the video study).
10. **Hardfile "Make" with arbitrary KB size.** Amitosh covers presets only (100 MB-2 GB).
    Equivalent, so a custom size is a small addition.

Where Amitosh is ahead: unlimited volumes, 64-bit device access, image-format
detection (DiskCopy, ISO), ExtFS (Amiga folder on the Mac) and a validation step
before Start.

## 6. Implementation plan (priority order)

Effort: S under 1 day, M 1-3 days, L about a week or more. Risk is about hardware
behaviour we cannot test from a desk.

| # | Item | Effort | Risk | Mac-side pieces | Notes |
|---|---|---|---|---|---|
| 1 | **Partition / device picker** in the disks list: "Add Amiga partition..." that lists DosList devices (`DH0:`), uses the `analyze_partition` logic, then writes the `/dev/...` string. Filter out the boot partition and mark write-protect by default. Show the RDB partition type (DOS\1, MAC...) so a user sees a Mac volume was never put there. | M | Medium: a real FFS partition must never be handed to the Mac for writing. The Mac "initialize?" dialog would erase it. Default to read-only and confirm. | None. The core already handles the string. Possibly Mac partition-map detection for a raw partition (a bare HFS volume without a map boots via the ROM driver only if ID/driver is right). Test with an HDF on the 4000. | Reuse prefs_editor_amiga.cpp:627-660. Needs hardware validation (amiga-fleet) |
| 2 | **Auto-detect floppies and CD-ROMs** (`SysAddFloppyPrefs` already does HD floppies; implement the `//!!` in `SysAddCDROMPrefs` by scanning the DosList for devices answering SCSI Inquiry class 5, plus `NSDEVTYPE_TRACKDISK` check) and expose them as a drop-down in the GUI. | S-M | Low. Scanning opens devices, which can wake a drive. | None (cdrom.cpp driver is common). | Fixes "boot from CD" for installs. BACKLOG:17. |
| 3 | **Settings pages beyond the first window**: SCSI IDs, floppy, CD, boot-from, serial. Either build the existing Basilisk editor (it is complete: volumes, SCSI, graphics, serial/network, memory panes) as the "Advanced" window, or add pages to `struct settings` under the parity rule. | M (reuse) to L (two new GUI sets) | Low code risk; high maintenance cost if the parity rule is kept for every field. | None | Suggest: keep the simple window as the default, add a MUI-only "Expert" page group for what Basilisk exposes. GadTools keeps the editor already compiled. |
| 4 | **First-run assistant** (the GUI.md spec, "pick ROM, create disk, point at CD"): reuse `find_rom`, `rom_verdict`, `disk_new` and `start_problem`. Add detection of CD-ROM drives, size recommendation from free space (`Info`), model preset per CPU (060, PiStorm, Vampire, as DESIGN.md says), and a final summary page. | M | Low | None | The original had no wizard, so this is where we can beat it. Most functions exist. |
| 5 | **Named prefs files** (Open / Save As / Machines) and double-click by icon: `PROGDIR:Machines/<name>.prefs`, one `.info` each, first WB argument selects the file, `QUICKSTART` tooltype. | S-M | Low | None | Matches the "Machine library" in docs/GUI.md. Key off `PrefsName` as in MacEmul.asm:571-596. |
| 6 | **Localisation**: move GUI strings to a `.cd`, `catalogs/<lang>/Amitosh.catalog`, `OpenCatalog` with English fallback. The existing `locale_hook` in prefs_editor_amiga.cpp:162-205 shows a Basilisk way. | M | Low | None | Do after the GUI settles, or every new field costs a catalog update. |
| 7 | **ExtFS quality**: MacRoman <-> ISO-8859-1 name mapping (BACKLOG:69), `.lha/.lzx/.dms/.adf` entries in the type table, read the Amiga file comment `TYPE/CRTR` as MacHandler does (:985-1050), keep `.finf/.rsrc` out of Workbench view (or use a single hidden dir), clean up orphans on delete/rename. | M | Medium: name mapping changes files created by earlier runs. Test with accented names on a real FFS/PFS3 volume, and the 31-char limit. | None (host side). The Mac name conversion hook already exists. | Probably the most visible quality win for users who share files. |
| 8 | **SCSI device mapping** with GUI: per-ID `device/unit`, defaults `scsi.device` 0-6, direct-transfer and memtype choices; check `scsi.cpp` for Mode Sense (AppleHD) and add it if absent; add "Summer" mode if a Fastlane Z3 user appears. | M | High: only real controllers show the bugs (z3scsi, 2060scsi, A3000 DMA). Needs fleet hardware with real SCSI disks. | Common Mac SCSI Manager code (scsi.cpp), plus a possible ROM patch for boot guard (SCSILoadPatch equivalent) so the Mac does not boot from a CD-ROM by accident. | Low priority for PiStorm and emulator users who have no SCSI. |
| 9 | **Hardfile size entry** (any size in MB, with free-space check and a 4 GB warning for HFS), format hint after creation. | S | Low | None. For the first boot, an "initialize disk" prompt is normal. | An HFS-formatted template image would remove it (not ShapeShifter's way, but the amiga-disk skill/AmigaDiskKit can write images). |
| 10 | **MacHandler equivalent: Amiga sees the Mac disks** while the emulator runs. A DOS handler plus an `ExecMacProc`-style hook into our core (BasiliskII has no such interface). Option: a simpler path is to expose the Mac volume images through the existing image tools (`amiga-disk` skill) while the emulator is stopped. | L | High: re-entrancy into the emulator from another task, plus cache coherency with the 68k core; only one task at a time. | New Mac-side entry point: run a routine on the emulated CPU at a safe point (the original runs it in supervisor mode with multitasking off). Needs an interrupt/EmulOp style trampoline in the core. | Defer. Not a goal of a Mac emulator. Exporting files through ExtFS covers most needs. |
| 11 | **Removable-media change interrupts** for real floppies (verify `SysIsDiskInserted` polling gives insert/eject on the Mac desktop). | S | Low | Basilisk `sony.cpp` already polls. | Verify on the 4000 with a floppy before claiming support. |

### Suggested order

1 then 2 (disks and CD from real hardware), 5 and 4 (the "easy setup" experience, which
the GUI spec in docs/GUI.md already wants), 7 (shared folder), 6, 3, then 9. Leave 8
and 10 until someone has a real SCSI machine and a use case.

### Cautions from the code

- ShapeShifter treats a DeviceDisk as an HD20-style raw drive with 512-byte blocks.
  `DosEnvec` block sizes above 512 are folded into sectors (`de_SizeBlock >> 7`,
  :1913-1930). Basilisk stores the real block size, so keep the `dev_bsize` field
  honest if the picker is rewritten.
- `MaxTransfer` from the DosEnvec is copied (:1952). Some devices only work with it
  set. Our picker should copy `de_MaxTransfer` too, and the Basilisk string has no
  field for it (7 fields: name, unit, flags, start, size, bsize). Check whether
  `Sys_read` splits large requests.
- Do not let the picker offer the partition AmigaOS booted from or a mounted RW volume
  without a clear warning. ShapeShifter does not warn either.
