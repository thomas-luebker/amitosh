# Design

## Approach

Basilisk II's AmigaOS port is the running base. ShapeShifter (35,000 lines of
68k assembly) is mined for what it did better on real Amigas; pieces are ported
or rewritten one at a time. Mac and Amiga share one address space and the real
CPU executes Mac code.

**Rule: the Amiga host layer stays CPU-neutral.** Video, sound, network,
storage, GUI and preferences must not assume the Mac runs on the same CPU as
AmigaOS. A later PowerPC backend (SheepShaver-style, see WATCH.md) should be
able to reuse them unchanged; only the CPU, ROM and trap layer would differ.

## Target machines

**Rule: nothing may require an MMU.** Where one exists it may speed things up.

| Target | CPU seen by AmigaOS | To watch | Evidence |
|---|---|---|---|
| 68060 | 68060 | 68060.library; Super Bypass is disabled (CPU bug Mac OS 8 triggers); `CAS2` emulated by us | guest only |
| PiStorm (Emu68) | 68040-compatible, JIT | no MMU emulation; patched code must be flushed; speed | a tester booted 8.1: very slow, one unexplained freeze |
| MiSTer (BigMig) | per core setting | | a crash, Guru `80000004`, unexplained |
| Vampire | 68080 | measure MMU and FPU behaviour before relying on them | none |
| 68040 / 68030 / 68020 | as is | baseline | built only |

A target is called supported only after it was measured on hardware.

All CPU builds are soft-float and link the 68020 libraries, so no FPU is needed
(`mathieeedoubbas.library` and `mathieeedoubtrans.library` are). Never run on a
CPU without FPU.

## Subsystems

| Area | Now | Open |
|---|---|---|
| Low memory | ShapeShifter's PrepareEmul reserves the bottom 8 KB of Chip RAM | own tool (`src/amiga/PrepareEmul.asm`) to be verified |
| Video | chunky presenter (Fast RAM buffer, converted through CyberGraphX, any card format); direct drawing on matching own screens; `directvideo` extends it | QuickDraw acceleration |
| Network | built-in NAT over bsdsocket.library; SANA-II device | SANA-II never run |
| Sound | Paula by default, AHI when chosen | AHI never run |
| Storage | hardfiles, devices, SCSI, CD images with CD audio, shared folder, run-time mounting | MacRoman file names |
| Traps and caches | `fastflush` (on): cache flushes call exec from Mac code. `directaline` (off): own A-line vector | `docs/SUPERVISOR.md` |
| Disk I/O | in the emulation task; `diskthread` (off): own process | asynchronous requests |
| GUI | GadTools and MUI settings windows and first-boot assistant (`docs/GUI.md`) | newer prefs have no gadget |
| Mac side | host channel, Amitosh Control, remote control and AmitoshAgent (`docs/MACAGENT.md`) | |
| Picasso96 API (PIP) | compiled out (`HAVE_P96API=0`) | P96 headers |

## Colour depth and resolution switching

Prefs `modeswitch` and `resswitch` (default true) act on window mode (seen on the
guest only). An own
screen also needs `screenswitch` (default false, experimental). Idea studied in
ShapeShifter 3.24 (`DEPTHSWITCH`; ISC licence, nothing copied).

- **One fixed buffer.** The display is always the chunky presenter. The Mac
  draws into one Fast RAM buffer sized for the largest offered mode; its base
  address never changes, only size, row bytes and pixel format.
- **Offered sizes.** Window: the standard sizes that fit the Workbench screen.
  Own screen: the sizes of the card's true colour modes. Limit: frame plus
  shadow of a size at most a quarter of the free memory. The boot size is
  always offered. Every size has all depths.
- **Nothing is opened from the Mac's driver call.** `set_mode()` publishes the
  new geometry (sequence counter); the presenter process adopts it between two
  frames and, for a new size, opens the new window or screen before closing the
  old one. If opening fails the old one stays and shows the part that fits.
- **Boot size.** Display Manager restores the last size at start-up. Size
  changes are refused until the first click or (non-qualifier) key press, so
  every start has the size of the prefs. The Monitors list may still highlight
  the remembered size.
- **Boot depth.** The configured depth has Apple mode `$80`, which a fresh PRAM
  asks for. A depth the Mac remembered from an earlier session is accepted: when
  it was refused, Mac OS drew in that depth anyway and the picture was garbled.
- **Not covered:** 1 bit windows and `modeswitch false` keep the old
  single-mode drivers (including the direct video memory path of own screens).

## Quit requester

Close gadget and quit hotkey open a `BuildEasyRequest` requester that the
presenter polls, so the Mac keeps running. `SysReqHandler()` is only called
when its port has a message: called empty it blocked until the next click.
Own screens quit at once (the guest hung at the click after a requester on an
own screen was closed). Ctrl-C and `break` never ask.

- Mode switching: pure logic lives in `src/basilisk/include/video_logic.h`, tested by
  `tests/video_test.c` (`make test`).

## PrismRTG

From 3.24: PrismRTG is recognised by "Prism" in the `cybergraphics.library`
IdString (`vl_is_prism`). Quirks and how Amitosh treats them:

- Prism swaps bitmaps that are not on display out of card memory unless they
  are locked, while the Mac keeps writing to the address it got. In the direct
  VRAM path (`driver_screen_cgfx`, exact RGB15/ARGB32/LUT8 mode) the bitmap lock
  is therefore held for the whole run on Prism (a Prism lock is a counter and
  blocks nothing); on CyberGraphX/P96 long locks stay forbidden, so the lock
  is released as before. The chunky presenter needs nothing (WritePixelArray).
- 16 bit Prism modes are RGB565, which the Mac cannot draw into. Through the
  chunky presenter any format works. If the card also has a 15 bit mode of the
  same size, Amitosh picks it for the direct path automatically (3.24 asks
  the user; Prism mode IDs carry the depth in bits 8-15: 1 = 16 bit, 4 = 15 bit).
- Prism's PIP window stays empty (3.24 changelog 3.21, A4000 + ZZ9000), so PIP
  is never chosen on Prism (PIP is compiled out anyway, `HAVE_P96API=0`).
- Not verified: nothing has run on a Prism machine.

## Workbench colour windows (`win/W/H/16` and `/32`)

The window is opened on the default public screen and filled with
`WritePixelArray`/`WriteLUTPixelArray`. It shows the Mac's real colours only
when **the Workbench screen is 15, 16, 24 or 32 bit** (an RTG Workbench). On a
palette (8 bit or planar) Workbench, CyberGraphX approximates every pixel with
the screen's pens: it still draws, with at most the Workbench's colours. Rule
and test: `vl_screen_true_colour`. The settings window now appends
"(Workbench N bit: approximated)" to the colour window entries when the
Workbench screen is below 15 bit (`displays_init` in `settings.c`), and a
`vlog` build logs the screen depth when the window opens. The behaviour of
CyberGraphX on a palette screen is documented behaviour, not measured here.
