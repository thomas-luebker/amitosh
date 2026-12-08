# ShapeShifter study: network, sound, serial, clipboard

Read-only study of ShapeShifter 3.11 (`upstream/shapeshifter/src`, ISC licence, comments partly
German) against the Basilisk II code Amitosh runs today. Notation:

- `SS:` = `upstream/shapeshifter/src/`
- `BA:` = `src/basilisk/AmigaOS/`
- `B:`  = `src/basilisk/`

Nothing here was run on hardware. Statements about real Mac OS behaviour that I could not check
in the source are marked **(verify)**.

## 0. Summary

1. `MacEmulTCP.asm` is a dead stub. The bsdsocket.library open is commented out
   (`SS:MacEmul.asm:214-218`, `;!!`), so `MacTCPEmul` is always cleared (`:807-809`) and the driver
   is never installed; the source readme agrees (`upstream/shapeshifter/ShapeShifter_src.readme:20`).
   Only TCP create/active-open/close/abort/release, a fake status, `IPCtlGetAddr` and DNR lookups
   exist; send, receive, passive open and all UDP return `-17`. Do not port it; it is a map of how
   a MacTCP driver can be injected into a 68k Mac with no Mac-side file.
2. `MacEmulNet.asm` has the same design Basilisk's `ether_amiga.cpp` still has (one process owns
   the SANA-II device, N read requests per Mac protocol, slot-ROM `.ENET` driver). Basilisk is
   the better base; ShapeShifter adds PLIP/AmokNet and a different RX context.
3. Sound differs most: ShapeShifter emulates the Apple Sound Chip FIFO (8-bit, 22050 Hz, 740-byte
   blocks, Paula or AHI, ROM patches); Basilisk implements a Sound Manager 3 output component
   (16-bit stereo, 2048-frame blocks, AHI only), never run in Amitosh (`docs/BACKLOG.md:34`).
4. Clipboard: ShapeShifter does both directions (TEXT); Basilisk's Amiga port does Mac to Amiga
   only (`GetScrap` is an empty stub, `BA:clip_amiga.cpp:113`).
5. Recommendation: (a) a **packet-level NAT behind the existing ethernet driver**, using
   bsdsocket.library from one private worker process: no Mac-side software, works for MacTCP and
   Open Transport, no SANA-II card; (b) SANA-II exists and needs verification and fixes; (c) AHI
   exists and needs a test, latency/format work, optionally sound input. Effort in section 8.

## 1. MacEmulTCP.asm: MacTCP on bsdsocket.library (unused code)

### 1.1 Architecture

The idea: instead of an Ethernet card the Mac sees a *replacement MacTCP driver* whose calls go
straight to the Amiga's TCP stack. No ethernet frames exist; the Mac and the Amiga share the
Amiga's IP address (`IPCtlGetAddr` returns `gethostid()`, `SS:MacEmulTCP.asm:426-433`).

Mac-side pieces, all created by the emulator at start (no extension, no control panel file):

| Piece | Where | What |
|---|---|---|
| `.ipp` driver | `IPPHeader` `SS:MacEmulTCP.asm:264`; `InstallIPP` `:229-257` | Driver header injected into unit-table slot -54 with `DrvrInstallRsrvMem` (`$a43d`), locked with `HLock`; flags `$5c00` (control, status, needs lock, needs goodbye) |
| Gestalt `'mtcp'` | `IPPGestalt` `:402-415` | Returns 3 ("MacTCP 2.x") only after the driver was opened |
| DNR patch | `SS:MacEmulPatches.asm:1789-1832` | Patches `GetIndResource`/`Get1IndResource`: when the Mac loads the `'dnrp'` code resource, the first 6 bytes are overwritten with `jmp DNREntry` (`:1807`, `:1830`), so the Mac's own `OpenResolver`/`StrToAddr` go to the Amiga |
| install hook | `SS:MacEmulPatches.asm:928-930`, `:2116-2121` | Called from `InstallDrvrs`; `GetIndResource` patch only if `MacTCPEmul` |

Switch: tooltype/CLI keyword `MACTCPEMUL` (`SS:MacEmul.asm:546-550`, `:3119`), no GUI entry. The
LVO table (`SS:MacEmulTCP.asm:84-97`) is the AmiTCP bsdsocket v4 table, which Roadshow and Miami
also implement, so library offsets are not the obstacle.

### 1.2 Data flow and what is mapped

`IPPControl` (`:300`) dispatches `csCode` 20..43 through `CtrlJmp` (`:319-342`), the MacTCP
TCP/UDP csCodes; `csCode 15` is `IPCtlGetAddr`, `-1` shutdown. The `Return` tail (`:361-376`)
implements the Device Manager "queued vs immediate" return convention (`noQueueBit`, `JIODone`).

| MacTCP call | ShapeShifter | Mapping |
|---|---|---|
| `TCPCreate` (30) | `:519-535` | allocates a 40-byte `Stream` record (socket, RDS buffer, ASR pointer); note `:520` writes `strUserData(a4)` before `a4` is loaded (bug) |
| `TCPActiveOpen` (32) | `:553-634` | `socket(AF_INET,SOCK_STREAM)`, optional TTL/TOS via `setsockopt`, then a **blocking** `connect()`. The whole emulator stops until it finishes; the non-blocking `IoctlSocket(FIONBIO)` call is commented out (`:566-568`) |
| `TCPClose` / `TCPAbort` / `TCPRelease` | `:678-714`, `:774-790` | `CloseSocket`/`shutdown(2)`, free stream |
| `TCPStatus` (40) | `:722-768` | zeros, plus state 8 (established) if the socket exists |
| `TCPPassiveOpen`, `TCPSend`, `TCPRcv`, `TCPNoCopyRcv`, `TCPRcvBfrReturn`, `TCPExtendedStat`, `TCPGlobalInfo`, all UDP | `:438-516`, `:544-550`, `:642-675`, `:791-795` | `ErrControlImpl` (-17), nothing happens. `UDPMaxMTUSize` returns 548 |
| DNR `StrToAddr`/`AddrToStr`/`AddrToName` | `:849-966` | `Inet_addr`, `gethostbyname`, `gethostbyaddr`, `Inet_ntoa`; `herrno` mapped to `authNameErr`/`noAnsErr`/`dnrErr` (`:984-1015`). `EnumCache`, `HInfo`, `MXInfo` unimplemented |

Receive was meant to be asynchronous: `OpenTCP` (`:190-211`) allocates a signal (`TCPSig`) and
registers it as the stack event mask (`SBTC_SIGEVENTMASK`, `:1042`); the emulator task takes it as an
*exception* and `TCPExcept` (`:971-981`) would call `GetSocketEvents` and fire the Mac ASR. Today it
only logs. The exception dispatcher lives in the serial driver (`SS:MacEmulSERD.asm:1407-1433`).

### 1.3 Threading and limits

The stack is opened and used by the **emulator task itself** (`_SocketBase`), so `connect()`,
`gethostbyname()` and any `recv()` would block the Mac CPU. A real implementation needs its own
process (bsdsocket bases and sockets are per task). Limits as designed: Mac and Amiga share one IP;
no listening, UDP, ICMP or AppleTalk; MacTCP applications only (Open Transport bypasses `.ipp`, so
Mac OS 8.x gets nothing); the MacTCP API is big (ASR callbacks, WDS/RDS, buffer ownership) and
about a tenth was done.

## 2. MacEmulNet.asm: SANA-II and the Mac Ethernet driver

### 2.1 Architecture

- **Mac side**: a slot-ROM sResource ("Network_Ethernet_Apple_SANA-2", `SS:MacEmulSlot.asm:430-471`,
  driver `.ENET` v1.1.1) whose Open/Prime/Control/Status/Close are `jmp` stubs into the emulator
  (`EDOpen..EDClose` `:460-470`). The ROM is patched so ROMs >= $27 do not delete sResource $fd
  (`SS:MacEmulPatches.asm:594-601`); XPRAM is set to EtherTalk when there is no real SCC
  (`:708-712`). No Mac extension is needed: MacTCP, Open Transport and AppleTalk see a normal
  `.ENET` card.
- **Control calls** (`EtherControl` `SS:MacEmulNet.asm:177-206`): csCodes 245..253 =
  DelMulti, AddMulti, AttachPH, DetachPH, Write, Read (unsupported, pops a requester), RdCancel,
  GetInfo, SetGeneral. KillIO returns -1.
- **Amiga side**: one process (`NetTaskMain` `:360`, started by `OpenNetwork` `:62-98`). Entry
  points never touch the device: they set a global (`NetParmBlock`, `NetWDS`), `Signal()` the
  process, and either `Wait(NTReadySet)` for the answer (`:209-322`) or return "in progress"
  (Write, `:273-289`).

### 2.2 Data flow

Transmit (`EtherWrite` `:273`, `NTWrite` `:737-801`):
1. Mac builds a WDS (length/pointer pairs). Driver rejects < 14 bytes (`-92`).
2. Process sums the WDS, pads to 60 bytes, patches the source MAC into the header with
   `MyEtherAddr`, derives packet type (<= $5dc becomes 0 = 802.3), chooses `CMD_WRITE`,
   `S2_MULTICAST` or `S2_BROADCAST`, then `IOS2_DATA` = the WDS itself and the driver pulls the
   bytes through the `S2_COPYFROMBUFF` callback `MyCopyFromBuff` (`:1067-1095`), which gathers
   the WDS into the device's buffer (so no bounce copy).
3. On completion the process raises the `NetworkSig` exception on the emulator task
   (`NTWriteDone` `:803`); `NetworkExcept` (`:1144-1165`) calls `JIODone` in supervisor mode.

Receive (`NTAttachPH` `:817-880`, `MyCopyToBuff` `:1033-1065`):
1. `AttachPH` for a protocol type creates a `Protocol` node with `NUM_REQUESTS = 30`
   (`:42`) pre-queued `CMD_READ` requests for that type, `SANA2IOF_RAW`. A second attach for the
   same type returns `-94` (`lapProtErr`).
2. The device calls `S2_COPYTOBUFF` -> `MyCopyToBuff` **in whatever context the driver
   runs**, possibly a hardware interrupt. If the Mac runs (`MacRunning`), it enters supervisor
   with `Supervisor()`, increments `NoSuperSwitch`, and calls the Mac protocol handler
   directly with the ReadPacket/ReadRest helpers (`:1098-1138`), no intermediate buffer.
3. Length passed to the handler is `datalen - 18` for ethernet (14 header + 4 CRC, `:1050-1054`)
   or `- 14` for the others.

GetInfo (`NTGetInfo` `:704-735`) returns MAC plus three counters from `S2_GETGLOBALSTATS`.

### 2.3 Device types

`NetTaskMain` (`:420-495`) issues `S2_DEVICEQUERY` and accepts `S2WIRETYPE_ETHERNET`, **PLIP**
(pseudo MAC `08:53:53:0x`/`'SS'`, destination is the other unit, `:469-475`, `:757-765`) and
**AmokNet** (pseudo MAC `08:53:53:53:xx:xx`, `:487-490`); SLIP is commented out (`:477-486`,
`;!!`). Anything else shows an `EasyRequest` (`:566`). Ethernet uses the card's own station
address as the Mac's MAC (`:545-547`) - the same as Basilisk (`BA:ether_amiga.cpp:456`).

### 2.4 Threading, configuration, limits

Four contexts: emulator task (control calls), network process (device owner), driver
(`CopyToBuff`, maybe interrupt), Mac exception level. `NoSuperSwitch` guards task switching while
Mac handler code runs from a foreign context; `MacRunning` drops packets during reset;
`CleanupNetwork` (`:134`) removes all handlers on reset (`NTCleanup` `:924`, `RemoveProtocol`
`:1004-1026`).

Prefs: device name (80 bytes, `Sana2Name`, `SS:MacEmul.asm:3536`) and unit; an empty name disables
everything (`MacEmulNet.asm:62`); "Get" button lists devices (`SS:MacEmulPrefs.asm:463-470`).
Limits: one write in flight (`NetWDS`, `WriteIO` global), 30 read requests per protocol, 60-byte
minimum frame, CRC assumed present on receive, no promiscuous mode. The Mac therefore shares the
card's MAC and "needs its own IP address" (Basilisk README line 265).

### 2.6 Basilisk's `ether.cpp` / `ether_amiga.cpp` compared

| Aspect | ShapeShifter | Basilisk (Amitosh today) |
|---|---|---|
| Mac driver | asm, jump stubs to emulator (`SS:MacEmulSlot.asm`) | slot ROM with emul ops (`B:slot_rom.cpp:375-437`), logic in `B:ether.cpp:217-392` |
| Process | `CreateNewProc` `NetTaskMain` | `CreateNewProcTags` "Basilisk II Ethernet Task", priority 1 (`BA:ether_amiga.cpp:140-146`, `net_func` `:351`) |
| RX context | handler called from the driver callback, supervisor, no buffer | `read_buf[32][1518]` per protocol (`:73-78`); process signals `SetInterruptFlag(INTFLAG_ETHER)`+`TriggerInterrupt()` (`:619`, `:629`); `EtherInterrupt` (`:665-705`) runs on the emulator task and `Execute68k`s the handler. The comment at `:299-305` explains why |
| TX completion | exception on emulator task | `write_done` flag, interrupt, `EnqueueMac` of a Deferred Task that calls `JIODone` (`:667-670`) |
| Packet length | `datalen-18` | same, `io->ios2_DataLength - 18` (`:693`) |
| PLIP / AmokNet | yes | no: warning and ethernet disabled (`:440-443`) |
| UDP tunnel | no | `ether.cpp` has an AppleTalk-over-UDP mode (`udptunnel`, `B:ether.cpp:91-157`) guarded by `SUPPORTS_UDP_TUNNEL`, which is not defined on Amiga, so it is compiled out; it needs `ether_start_udp_thread` (not written) |
| Prefs | `Sana2Name`, `Sana2Unit` | `ether "dev/unit"` (`B:prefs_items.cpp:46-50`; also `etherconfig`, `udptunnel`, `udpport`, `redir`) |

## 3. MacEmulSound.asm: Paula and AHI

### 3.1 Architecture: an Apple Sound Chip, not a Sound Manager component

The Mac "hardware" is an EASC register page (`ASCRegs`, 4 KB, `SS:MacEmulSound.asm:2126`;
base pointer written into the ROM's hardware table at `SS:MacEmulPatches.asm:278`). Offsets used:
`$000-$3ff` FIFO A (left), `$400-$7ff` FIFO B (right), `$800` version (forced `$0f`), `$801` mode
(1 = FIFO), `$802` channels (2 = stereo), `$804` status (FIFO half-empty bits), `$806` volume.

ROM routines that stuff the FIFO are patched to write into `ASCRegs`+`FIFOPtr` instead of the
absent chip:

| Patch | Where | Role |
|---|---|---|
| `SiftPatch1-4` | `:700-833` | Sound Manager "sift" mono/stereo to mono/stereo copy loops |
| `Snth5Patch1-5` | `:834-915` | `'snth'` 5 (sampled synth) FIFO writes, 740-byte limit |
| `SndDrvrPatch` | `:916-938` | `.Sound` driver single-byte writes |
| `SquareWaveProc` | `:939-1130` | a replacement square wave synthesizer using real Paula channels and `SinTab` (`sintab.bin`), voices through `AllocVoice` (`:1937-`) with `audio.device` allocation |

Installed from `SS:MacEmulPatches.asm:404-405`, `:2963-2964`; offsets depend on the ROM.

### 3.2 Paula path (no AHI)

`OpenAudio` (`:106-246`): picks PAL/NTSC clock (`:106-115`), builds four voice control blocks
(`vcb`, `:48-72`, `:118-170`), opens `audio.device` for all four channels (also used by
SquareWave), then allocates channels 0 and 1 (`Alloc1Voice1`). On success `GotChannel01 = -1`,
period = clock/22050 (`:211-213`), `ac_len = 370` words, installs an audio interrupt on
`INTB_AUD0` with `SetIntVector` (`:229-235`) and starts DMA on both channels
(`$8003`, `:236`).

Per-block flow, `SoundInt` (`:381-496`), runs on every channel-0 DMA completion (about 29.8 Hz):
1. `eor.w #$400,SoundBufPtr`: swap halves of the double buffer (`SoundBufV1/V2`, `$800` each,
   `:2140-2143`).
2. If the ASC is not in FIFO mode or `FIFOPtr <= 3`: point both channels at `SoundEmpty`
   (silence) and clear `$804`.
3. Else convert unsigned to signed (`eor #$80`) 4 bytes at a time from FIFO A to channel 0 and
   FIFO B (or A for mono) to channel 1, set volume from `$806 >> 2` (0-64), `ac_len = FIFOPtr/2`.
4. Clear `FIFOPtr`, set `$804` as "FIFO empty", then call the Mac sound interrupt vector
   (`$d80`) via `MacAudioInt` (`:657-696`), which runs the Sound Manager's two completion hooks
   (`ExpandMem+$110`) in supervisor mode.

The Mac keeps producing 740-byte (33.6 ms) blocks; Paula plays them on two channels, left/right.

### 3.3 AHI path

`OpenAudioAHI` (`:248-312`): `AHI_AllocAudioA` with the prefs `AudioID` (default
`AHI_DEFAULT_ID`), two dynamic `AHIST_S8S` samples (`AHISoundBuf0/1`, `$800` bytes,
`:2134-2135`) plus an empty one, 22050 Hz. The AHI sound hook `AHISoundFunc` (`:498-621`)
interleaves the FIFOs into 8-bit stereo (mono duplicated), sets volume from `$806`, starts the
next buffer with `AHI_SetSound` and calls `MacAudioInt`. `FakeAudioInt` (`:623-656`) keeps the
Mac's sound interrupt alive when no audio device opened, so Sound Manager does not hang.
Prefs `AudioOn`, `UseAHI`, `AudioID` (`SS:MacEmul.asm:3577-3584`; GUI `SS:MacEmulPrefs.asm:548-586`).

### 3.4 Sound input

`InstallSndInput` (`:1164-1200`) installs a Mac **sound input driver** `.AmigaSoundInput` at
unit -56 and registers it with `SPBSignInDevice` as "Parallelport"; no Mac-side file. It handles
the Sound Input Manager selectors (`SIControl` `:1316-1535`) at 4-48 kHz nominal (default 22 kHz),
8-bit mono. The source is a **parallel-port sampler**: `IntRecord` (`:1834-1912`) reads `ciaa prb`
on each Paula interrupt of a voice (period from the rate, `SIPrime` `:1273-1311`), with
play-through, level meter and user IRQ; it needs `misc.resource`. No AHI recording.

### 3.5 Threading and limits

All real work is in interrupt context: the Paula interrupt (`SoundInt`) and the AHI hook run on
whichever task is current and enter the Mac via `Supervisor()` with `NoSuperSwitch` raised; no
extra tasks. Limits: 8-bit only; fixed 22050 Hz (the real ASC runs at 22254.5 Hz, about 0.9 %
off); the Paula path takes channels 0+1 from AmigaOS; patch offsets are ROM-specific.

### 3.6 Basilisk's `audio_amiga.cpp` compared

| Aspect | ShapeShifter | Basilisk (Amitosh today) |
|---|---|---|
| Mac interface | ASC registers + ROM patches | Sound Manager 3 output component (`B:audio.cpp`, selectors `AudioGetInfo/SetInfo`, mixer via `adat*` entry points); needs SM 3.0+ (README line 673) |
| Output | Paula (default) or AHI | AHI only (`BA:audio_amiga.cpp:94-98`), `sound "ahi/<hexid>"` pref (`:105-109`), `nosound` pref |
| Format | 8-bit stereo, 22050 Hz | 16-bit stereo; sample rates from the AHI mode's list, nearest to 22050 chosen (`:130-156`) |
| Block | 740 frames, 33.6 ms | 2048 frames, 92.9 ms, double-buffered, so about 190 ms latency (`:160`) |
| Callback | AHI hook calls Mac code directly | AHI hook flips buffer, copies Mac stream data, `SetInterruptFlag(INTFLAG_AUDIO)` (`:304-310`); `AudioInterrupt` (`:320-337`) runs on the emulator task and calls the mixer |
| Rate/size/channel switching | none | stubs: the 8-bit and mono set functions are commented out (`:369-390`); only 16-bit stereo offered (`:86`, `:155`) |

Observations in Basilisk's AHI code that matter for the first hardware test:
- `AHIA_MixFreq` is read from `AudioStatus.sample_rate` (`BA:audio_amiga.cpp:113`) before that
  field is filled in (`:156`), so it is 0 and AHI picks the mode default **(verify)**; set it.
- Blocks are only refilled when the Mac interrupt has run (`audio_block_fetched`, `:241-243`);
  a starved emulator task silently plays zeros. Sound input: none (ShapeShifter has the sampler).
- `docs/BACKLOG.md:19-20`: the `nosound` crash in `audio_enter_stream` is guarded (`:210-217`).

## 4. MacEmulSERD.asm: serial (and parallel)

### 4.1 Architecture

ShapeShifter replaces the four ROM serial drivers `.AIn`, `.AOut`, `.BIn`, `.BOut` (units -6..-9)
with headers pointing at emulator routines; `SERDEntry` (`SS:MacEmulSERD.asm:227-250`) is
position independent and installed with `DrvrInstallRsrvMem`/`HLock`. Per port (`serd_*`, `:35-66`):
reply and control ports, three `IOExtSer` requests, device name/unit, `IsPar` flag, pending flags,
cumulative errors. `OpenSerial` (`:78-163`) sets `TC_EXCEPTCODE` of the emulator task to
`SERDExcept` (`:143-153`) with both reply-port signals as exception mask.

### 4.2 Data flow

- **Open** (`OutOpen` `:362-428`): `OpenDevice` with `SERF_SHARED|SERF_7WIRE` (or `PARF_SHARED`),
  defaults `IO_CTLCHAR=$11130000`, `IO_RBUFLEN=64`, `IO_BRKTIME=250000`; failure returns `-23`.
  Port ownership follows the Mac protocol: `AllocPort` (`:1272-1300`) returns `-98` (AppleTalk
  owns the port) or `-99`.
- **Config** (`SerConfig` `:761-808`): baud word to `IO_BAUD = 115200 / (n+2)`, parity, stop and
  data bits, `SDCMD_SETPARAMS`; handshake, break, DTR, buffer size, reset, status in the
  Control/Status routines (`:823-850`, `SERDStatus` `:517-629`).
- **Write/Read** (`OutPrime` `:1079`, `InPrime` `:1144`): spin until the previous request is done
  (`:1086-1089`), then `SendIO` straight from/to Mac memory, return queued.
- **Completion**: `SERDExcept` (`:1407-1433`) is the one exception handler of the emulator task
  for **network, serial A/B and TCP**, dispatching to `NetworkExcept`, `SERDExceptA/B`,
  `TCPExcept`. Serial: `WaitIO`, copy `io_Actual`, convert the error (`ConvError` `:1179-1232`),
  call `JIODone` in supervisor mode (`:1486`; interrupts deliberately not masked, "else FreePPP
  breaks"). `IsPar` makes the same driver use `parallel.device` (output only).

### 4.3 Basilisk compared (`BA:serial_amiga.cpp`)

Same shape: `ASERDPort` object per port, process per port with `MSG_PRIME_IN/OUT`, message
port + `SetInterruptFlag(INTFLAG_SERIAL)` (`:819`, `:827`) instead of an exception, request
`ln_Name` carries the Mac parameter block, device syntax `name/unit`, leading `*` for
parallel. Differences worth noting:
- ShapeShifter's `UseSCCSerial` option only exists with a real SCC, i.e. an A-Max Mac card
  (`SS:MacEmul.asm:408-423`, `:805`). Not relevant to Amitosh.
- ShapeShifter reports the AppleTalk port ownership errors; Basilisk does not.
- `RAD_BOOGIE` for 8N1 without handshake is only in Basilisk (`BA:serial_amiga.cpp:553-556`).
  Neither can do LocalTalk (Basilisk README line 679).
- **(verify)** ShapeShifter's default receive buffer is 64 bytes (`IO_RBUFLEN`, `SS:MacEmulSERD.asm:403`);
  PPP at 57600+ over `serial.device` may drop bytes unless the Mac asks for a larger buffer
  via Control 9 (`SerSetBuf`, `:810`). Check what Basilisk uses.

## 5. MacEmulClip.asm: clipboard sharing

### 5.1 Architecture

One subtask ("ShapeShifter ClipTask", `SS:MacEmulClip.asm:278`), `clipboard.device`
(`PRIMARY_CLIP`), `iffparse.library`, `CBD_CHANGEHOOK`. Text only: Amiga `FTXT/CHRS`, Mac `'TEXT'`.

- **Mac to Amiga**: `PutScrap` (A9FE) is patched (`SS:MacEmulPatches.asm:847-849`);
  `PutScrap` (`SS:MacEmulClip.asm:189-241`) converts TEXT Mac Roman to ISO Latin-1
  (`ConvMacToIso`, `SS:MacEmul.asm:2287`, CR to LF) and signals the ClipTask, which writes
  `FORM FTXT/CHRS` (`CTMac2Amiga` `:455-502`). `EmulDidChange` makes it ignore its own hook call.
- **Amiga to Mac**: `ChangeHook` (`:166-182`) runs in the writer's context, so it only signals
  the ClipTask. `CTAmiga2Mac` (`:383-453`) parses `CHRS`, converts, stores in `AmigaScrap` under
  `Forbid`. The **Mac task** imports it in `CheckClip` (`:243-268`), called from `OSEventAvail`
  (`SS:MacEmulPatches.asm:955-968`) on every event poll: real `ZeroScrap` + `PutScrap('TEXT')`
  traps, with `EmulDidPut` set so the patched `PutScrap` does not echo it back.

### 5.2 Limits

TEXT only (no PICT, no `'styl'`), one 128-entry table each way, import only while the Mac polls
events (a modal loop does not update).

### 5.3 Basilisk compared (`BA:clip_amiga.cpp`)

`ClipInit` opens the clipboard via `iffparse` (`:71-83`); `PutScrap` writes TEXT with a
`mac2iso` table (`noclipconversion` pref disables it); `ZeroScrap` and **`GetScrap` are empty**
(`:104`, `:113`), so Amiga to Mac does not work and there is no iso-to-mac table (ShapeShifter has
`ConvIsoToMac`, next to `ConvMacToIso`, `SS:MacEmul.asm:2287`). Mac to Amiga is untested.

## 6. Mac-side software: what is required

- **SANA-II ethernet (today)**: no Mac file; the driver is a slot-ROM sResource
  (`B:slot_rom.cpp:375-437`). MacTCP: Ethernet link plus own IP. Open Transport: TCP/IP control
  panel "Ethernet". OT on 68k generally wants a 68030 or better **(verify)**, so 68020 targets
  are MacTCP-only.
- **bsdsocket NAT (proposed)**: **no Mac-side software**, the Mac sees the same `.ENET` card.
  MacTCP: manual `10.0.2.15`, mask `255.255.255.0`, gateway `10.0.2.2`, DNS `10.0.2.3`. OT: the
  same by hand, or "DHCP Server" if the NAT answers DHCP.
- **MacTCP-API shim in ShapeShifter's style (not proposed)**: nothing to install (it injects
  `.ipp` at -54) but MacTCP only, and ~25 csCodes with ASR callbacks to write. An **Open
  Transport** provider would need a real Mac-side module built with the OT SDK; not recommended.
- **AHI sound**: Sound Manager 3.0+ (built in from System 7.5); the Sound panel offers only
  16-bit stereo today. A ShapeShifter-style sound input needs no Mac file either
  (`.AmigaSoundInput` is installed by the emulator, `SS:MacEmulSound.asm:1164-1200`).
- **Serial, clipboard**: nothing on the Mac (MacPPP/OT PPP for dial-up; TEXT only).

Conclusion: **no Mac-side extension has to be written** if the bsdsocket mode is an
ethernet-level NAT.

## 7. Design for Amitosh

### 7.1 (a) bsdsocket-based network mode, "NAT", no SANA-II card needed

Goal: Wi-Fi and single-card machines, or machines whose only card is owned by Roadshow/AmiTCP/
Miami, with working IP access for the Mac (`docs/DESIGN.md:29`, `docs/BACKLOG.md:62`).

**Why packet-level, not MacTCP-level.** ShapeShifter's approach reimplements an API: MacTCP only,
shares the Amiga's IP, ~25 async calls, no Open Transport or Mac OS 8. A small user-mode gateway
behind the existing `.ENET` driver (what Basilisk's `slirp` mode does on Unix) serves both stacks
with the same Mac-side setup and leaves `B:ether.cpp` and the slot ROM unchanged.

**Components**

1. *Backend split.* `ether_amiga.cpp` implements the seven entry points `ether.cpp` calls
   (`ether_init/exit/reset`, `ether_add/del_multicast`, `ether_attach_ph/detach_ph`,
   `ether_write`, plus `EtherInterrupt`, `BA:ether_amiga.cpp:124-290`, `:665`). Keep it and add
   `ether_nat.cpp` with the same entry points, chosen by the `ether` pref (`nat`; a value like
   `xyz.device/0` stays SANA-II). A dropdown entry fits the "Serial/Network" pane
   (`BA:prefs_editor_amiga.cpp:120-127`, `:1469-1502`) and `docs/GUI.md`.
2. *Worker process.* Its **own** `OpenLibrary("bsdsocket.library", 4)` (the base and sockets
   belong to the opening task), `SocketBaseTags` for `errno`/`h_errno` and, if needed, a larger
   descriptor table (`SBTC_DTABLESIZE`); a `WaitSelect()` loop whose sigmask includes the message
   port and `SIGBREAKF_CTRL_C`; all sockets non-blocking (`IoctlSocket(FIONBIO)`). If the library
   does not open, warn and behave as a dummy card.
3. *Frame I/O.* TX: `ether_write` messages the process (`MSG_WRITE`, `:568`), which gathers the
   WDS as `copy_from_buff` (`:320`) does and completes at once. RX: the NAT queues frames and
   calls `SetInterruptFlag(INTFLAG_ETHER); TriggerInterrupt()`; `EtherInterrupt` (`:665-705`)
   pops them and calls the Mac protocol handler as today. Attach/detach only register handlers
   (no read IOs); the key is the packet type, 0 for 802.3.
4. *Virtual network* (slirp conventions, familiar to users of the Basilisk documentation,
   `docs/BasiliskII-README.md:339-352`): Mac `10.0.2.15/24`, gateway `10.0.2.2`, DNS `10.0.2.3`;
   gateway MAC `52:54:00:12:35:02`; Mac MAC `52:54:00:12:34:56` (locally administered, so
   no collision with the real card).
5. *Protocol handling* (phase 1: IPv4 only, MSS 1460, fragments dropped):
   - ARP for `10.0.2.2/.3`; ICMP echo to the gateway answered locally (echo to the Internet
     only if a raw socket opens; **verify** per stack).
   - UDP: one datagram socket per `(srcport, dstip, dstport)`, 60 s idle timeout. DNS
     (`10.0.2.3:53`): answered with `gethostbyname`/`gethostbyaddr` (A and PTR only), which
     avoids reading the stack's resolver config; stalls only this private process.
   - BOOTP/DHCP responder leasing `10.0.2.15`, so OT can use "DHCP Server"; MacTCP 2.0.6
     BOOTP behaviour **(verify)**.
   - TCP as a *terminating proxy*: Mac SYN starts a non-blocking `connect()`, SYN/ACK when it
     completes, RST with the mapped `errno` on failure; payload goes to `send()` and is ACKed
     as accepted; `recv()` data is cut into MSS segments within the Mac's advertised window.
     The virtual link is lossless and ordered, so no congestion control or retransmit timer;
     duplicates must be tolerated. FIN/RST both ways, `shutdown` for half-close. Two 16 KB
     rings per flow, at most about 32 flows (descriptor table).
   - Inbound: use the existing `redir` pref (`B:prefs_items.cpp:50`): `listen()` on the Amiga,
     inject a SYN to the Mac on `accept()`. Active FTP needs passive mode (Basilisk README
     line 677).
   - Not supported: AppleTalk/EtherTalk (non-IP frames dropped; `udptunnel`, 7.2, is the
     substitute), IPv6.
6. *Stack differences.* AmiTCP, Roadshow and Miami all export `bsdsocket.library` v4 with the
   same core LVOs (`SS:MacEmulTCP.asm:84-97`); do not rely on Roadshow/Miami extensions. Miami
   can be offline with the library still open, so treat `ENETUNREACH`/`EHOSTUNREACH` on
   `connect()` as the portable "offline" signal. Descriptor limits and buffer defaults differ.
   Take `SO_*`/`errno` values from the stack headers, not from ShapeShifter's table
   (`SS:MacEmulTCP.asm:99-170`). The socket prototypes need the Roadshow/netinclude headers;
   the stock NDK may not ship them (**verify** in the amiga-gcc tree).
7. *Alternative*: vendor QEMU's slirp (BSD licence; Basilisk uses it on Unix). Quicker to
   feature-complete (FTP/IRC helpers, DHCP, TFTP) but written around `select()`, `fork` and large
   mbuf pools, so it needs `WaitSelect`/`CloseSocket` shims and is heavy on 4-8 MB machines.
   Start with the small own NAT; keep slirp as plan B.

**Rules for the new backend** (from 2.4, 3.5): only the worker touches bsdsocket; Mac code is
never called from the worker or stack callbacks, frames reach the Mac only through the
interrupt flag path (the reason for the comment at `BA:ether_amiga.cpp:298-305`); `ether_reset`
drops all flows and sockets.

### 7.2 (b) Proper SANA-II

SANA-II is already implemented (Basilisk). The work is verification and fixing:

1. **Hardware test of the whole path** (`docs/BACKLOG.md:29`, `:61`): MacTCP and OT, ping, FTP,
   large transfers, measured with the amiga-bench network tests; Amigo `uaenet.device` first,
   real cards next.
2. **CRC assumption.** Both emulators subtract 18 from the received length
   (`SS:MacEmulNet.asm:1050-1054`, `BA:ether_amiga.cpp:693`) and size buffers for a 4-byte CRC
   (`:77`). A driver that does not append the CRC in raw mode loses the last 4 payload bytes of
   every packet. Test with a payload checksum per device; make the strip conditional if needed.
3. **Coexistence with Roadshow on one unit** (`docs/DESIGN.md:29`): whether both openers get
   IP/ARP copies is device-specific **(verify)**. The Mac also uses the card's own MAC
   (`BA:ether_amiga.cpp:456`): add an `ethermac` pref, optionally opening with `SANA2OPF_PROM`
   and filtering in software, falling back to the card MAC. Wi-Fi cards never allow a second
   MAC, hence mode (a).
4. **Memory and bursts**: 32 x 1518 bytes per attached protocol is about 49 KB, 200 KB for IP,
   ARP, AppleTalk, AARP; use 8-16 requests or a shared pool. `write_io`/WDS are single, as in
   ShapeShifter; test Open Transport with bursts.
5. **AppleTalk over UDP**: `SUPPORTS_UDP_TUNNEL` is undefined on Amiga; it needs the missing
   `ether_start_udp_thread` as a bsdsocket process, cheap once 7.1 exists.
6. **PLIP/AmokNet** (`SS:MacEmulNet.asm:469-495`, `:757-765`): only if someone asks. Multicast
   refusal pops a requester (`BA:ether_amiga.cpp:491`); make it a log line.

### 7.3 (c) AHI sound

State: output exists but is untested (`docs/BACKLOG.md:34`). Proposed order:

1. **First test** with a Sound Manager 3.x Mac (System 7.5.5, Mac OS 8): beep, a QuickTime clip,
   a game; fix `AHIA_MixFreq`; re-check `nosound`.
2. **Latency**: 2048 frames at 22050 Hz = 93 ms per block, two blocks. Try 740-1024 frames
   (`audio_frames_per_block`, `BA:audio_amiga.cpp:160`; ShapeShifter ran 740) and count hook calls
   without a fetched block (`audio_block_fetched`, `:241-243`, `:335`).
3. **Formats**: honour the Mac's rate/size/channel requests (stubs at `BA:audio_amiga.cpp:355-390`),
   at least 8-bit and mono, converting in `audio_callback`; decide whether to pass the nearest AHI
   mode rate or resample for modes with only 44.1/48 kHz.
4. **Paula direct path**: not worth porting (ROM patches, steals two channels; AHI's Paula
   mode covers the same hardware).
5. **Sound input (optional)**: port the `.AmigaSoundInput` idea (`SS:MacEmulSound.asm:1164-1311`)
   but record through `ahi.device`, not the parallel-port sampler; the emulator installs the Mac
   driver itself, no Mac file.

### 7.4 Serial and clipboard

- **Serial**: Basilisk is equivalent; keep. Measure 57600/115200 PPP on a real Amiga and check
  the receive buffer size (4.3).
- **Clipboard**: add Amiga to Mac through Basilisk's existing `GetScrap` patch
  (`B:emul_op.cpp:245-248`, `:515-519`; stub `BA:clip_amiga.cpp:113`): on `GetScrap('TEXT')` read
  the clipboard via `iffparse`, convert with a new iso-to-mac table (LF to CR), and place the
  data in the scrap handle. No polling, `CBD_CHANGEHOOK` or ClipTask. ShapeShifter's change-hook
  plus `CheckClip` design is the fallback if lazy `GetScrap` proves unreliable. TEXT only at first.

## 8. Implementation plan and effort

Focused work days for someone who knows the tree, testing included. Fleet hardware use needs
the user's go-ahead.

| # | Item | Depends on | Days |
|---|---|---|---|
| 1 | Backend split of `ether_amiga.cpp`, `ether` pref parsing (`nat`), settings entry, dummy-card fallback | none | 1.5 |
| 2 | bsdsocket worker: library open per task, `WaitSelect` loop, message port, frame queue + interrupt path | 1 | 2 |
| 3 | ARP, ICMP-to-gateway, BOOTP/DHCP responder | 2 | 2 |
| 4 | UDP flows and DNS (gethostbyname/addr) | 2 | 2 |
| 5 | TCP terminating proxy (handshake, windows, FIN/RST, errno mapping, flow cap) | 2 | 5 |
| 6 | `redir` inbound ports | 5 | 1 |
| 7 | Tests: MacTCP (7.5.5), OT (7.6/8.x), ping/telnet/HTTP/FTP passive/IRC, on Roadshow, AmiTCP, Miami; offline behaviour; memory use | 5 | 3 |
| | **Subtotal (a) NAT, own TCP** | | **~16** |
| 8 | SANA-II: hardware test run, CRC check, Roadshow coexistence, buffer trimming | none | 3 |
| 9 | SANA-II: own MAC / promiscuous option | 8 | 1.5 |
| 10 | AppleTalk over UDP backend (reuses 2) | 2 | 1.5 |
| | **Subtotal (b)** | | **~6 (+3 optional)** |
| 12 | AHI: first run, `MixFreq` fix, `nosound` check, latency tuning | none | 2 |
| 13 | AHI: rate, 8-bit, mono conversion | 12 | 2 |
| 14 | AHI sound input (driver + AHI record) (optional) | 12 | 4 |
| | **Subtotal (c)** | | **~4 (+4 optional)** |
| 15 | Clipboard Amiga to Mac via `GetScrap`, tables, tests | none | 2 |
| 16 | Serial throughput check, buffer size | none | 1 |

Suggested order: 12 (cheap; shipped but untested), 8, then 1-7 for the NAT (the only item that
changes what users can do), 15, then the optional items.

## 9. Open questions (need hardware or a Mac)

1. Do the Amigo `uaenet.device` and real cards deliver the 4-byte CRC in raw reads? Do two openers
   of one SANA-II unit (Roadshow plus Amitosh) both receive IP/ARP?
2. Which stacks allow `SOCK_RAW` ICMP; how many non-blocking sockets per task (`SBTC_DTABLESIZE`)?
3. MacTCP 2.0.6 BOOTP/DHCP against a tiny responder; minimum CPU for Open Transport on 68k.
4. Sound Manager 3 behaviour when the AHI mode lacks 22050 Hz; does `GetScrap` fire for every
   paste path (Edit > Paste, drag, Scrapbook)?
