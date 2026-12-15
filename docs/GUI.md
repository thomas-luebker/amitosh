# GUI (specification, not yet built)

MUI, matching the other tools in this family. The emulator stays usable from
the Shell without it.

    +- Amitosh ---------------------------------------------------+
    | Machines          |  "Quadra, Mac OS 8.1"                 |
    |  > Quadra 8.1     |  [ screenshot of last session ]       |
    |    System 7.5.5   |                                       |
    |                   |  CPU 68040   RAM 64 MB   800x600x16   |
    |  [New] [Copy]     |  [ Start ]   [ Settings ]             |
    +-------------------+---------------------------------------+

- **Machine library:** several Macs side by side, each with its own settings
- **First-run assistant:** pick a ROM (identified by checksum, with a plain
  verdict), create a disk, point at an installer CD
- **Settings pages:** System, Disks, Display, Network, Sound, Sharing
- **Display (both windows and the assistant, parity rule):** never one long cycle. A real machine with
  dozens of RTG modes could not open the old "every window size and every screen mode" cycle (a tester had to
  click through all entries). Now: a cycle `Window on Workbench / Own screen` (a third entry `Other: <pref>`
  appears only for a hand-edited or old value such as `pip/640/480`, which is kept unchanged), a `Window size`
  cycle (640 x 480, 800 x 600, 1024 x 768, 1280 x 1024, plus one entry for an unlisted saved size), a `Colours`
  cycle (Black and white / 256 / Thousands / Millions; an own screen has no black and white), a
  `Choose screen mode...` button (enabled for Own screen) and a text line with the chosen mode (`1024 x 768, 16 bit  <name>`).
  The button opens asl.library's screen mode requester (`ASL_ScreenModeRequest`, `display_pick_mode` in
  `settings.c`) with a filter hook that lists only CyberGraphX/Picasso96 modes of at least 640 x 480;
  size and depth are properties of the mode, so the requester's own size/depth gadgets are off. Switching to
  Own screen preselects an RTG mode (smallest of at least 640 x 480 with 15+ bit). Pref strings are unchanged:
  `win/W/H` (black and white), `win/W/H/8|16|32`, `scr/<hex id>/8|16|32` (`scr/<id>` without depth reads as 8).
  The pure part (parse/format/kind switching) is `displaypref.c`, host-tested by `tests/displaypref_test.c`
  and in `tests/prefs_test.cpp`. Other cycles checked: Network card (at most 24 entries, normally 3-6),
  Configuration (at most 32 names), Memory and sizes (fixed, short): not changed, but a cycle of more than
  about 12 entries would need the same treatment.
- **Sound choice (both windows, parity rule):** a cycle Off / Paula (Amiga hardware) / AHI (sound card),
  plus, for AHI, a button "Choose audio mode..." that opens AHI's own audio mode requester
  (`AHI_AllocAudioRequest`/`AHI_AudioRequest`, `ahipick.c`) and a line with the chosen mode's name
  (`AHIDB_Name`; "Default mode (AHI preferences)" when none was picked). The button is disabled unless AHI
  is selected and `ahi.device` is installed; without AHI the line says so and Paula plays. Stored as pref
  `sound ahi/<hex id>` (`sound ahi` = default mode; no item = Paula; `nosound` = Off). Paula stays the
  default and the fallback: if AHI cannot be opened or refuses to play, the emulator logs a line
  ("Amitosh sound: ...") and plays through Paula. `ahi.device` is opened only while the requester is
  shown, and by the emulator when AHI is really used.
  Before `AHI_AllocAudio` the mode is checked (`ahi_mode_problem`, ahipick.c): `AHI_GetAudioAttrs`
  must know it and open its driver, and for drivers known to stop the machine when their card is
  missing the card must be there (`ahi_driver_hardware` in soundpref.h: `zz9000ax` needs a ZZ9000 whose
  `AudioConfig` register has the "AX present" bit; without it zz9000ax.audio raised a recovery alert
  that blocked an A4000 for minutes). A mode that fails is not allocated: the log says why, Paula plays,
  and a requester says so once (key `ahi-mode-<id>` in `ENVARC:Amitosh_notes`). With `sound ahi` and
  no usable default mode, `AHI_BestAudioID` (16 bit stereo) is tried. The mode requester lists only
  modes that pass (`AHIR_FilterFunc`), and the mode line starts with "No hardware:" for such a mode.
- **Host check:** shows CPU, MMU, FPU, RTG modes and SANA-II devices found,
  and presets that suit a 68060, PiStorm or Vampire
- **Problems explained before Start**, not after a crash
- AppIcon, ARexx port, localisation, proper icons

## First-boot assistant (built, untested on hardware)

One window with six pages and Back / Next / Cancel; the last page has
**Save and finish** and **Start Amitosh now**. Both toolkits show the same
pages (parity rule); `assistant.c` holds all logic, `gui_assistant_mui.c` and
`gui_assistant_gadtools.c` only draw.

1. **Welcome**: what Amitosh is, what you need, and whether low memory is
   reserved. If not, a button explains PrepareEmul (it never runs it).
2. **Mac ROM**: scans the program drawer, Data:, Work:, SYS: and their `ROMs` /
   `Mac` drawers (files of 512 KB, 1 MB, 2 MB, or with the usual ShapeShifter /
   Basilisk ROM names), lists them with the plain verdict, usable ones first.
   Pick one or browse.
3. **Mac OS disk**: use an existing image or device, or create a new empty disk
   (size choice) and install from a CD or installer image. The installer is added
   as an extra disk; with a new disk it boots first because the new one is empty.
4. **Display**: the same four controls as the settings window (Window on
   Workbench / Own screen, window size, colours, Choose screen mode...). Default for a
   first run: a 640 x 480 window in thousands of colours, which works everywhere; the
   hint says an own screen is faster. Next is blocked for Own screen without a
   graphics card driver or a chosen mode.
5. **Memory, sound, network**: memory suggested as a quarter of the free Fast
   RAM, rounded down to the choices, at least 8 MB; sound on/off (Paula or AHI stays as
   chosen in the settings window; the summary says which); the network
   list (none, built-in, SANA-II devices). A first run defaults to the built-in
   choice if a TCP/IP stack is running.
6. **Summary** in words. Both finishing buttons save (`ENVARC:` and `ENV:`) and
   write the choices through the normal prefs path.

When it runs: automatically when no prefs file existed at start-up, when the
ROM is missing or unusable, or when the pref `assistant` is true. Force it with
`Amitosh ASSISTANT` or the tool type `ASSISTANT`; `GADTOOLS` forces GadTools.
The settings window has a **First-boot assistant...** button that runs it
again and then returns to the settings. Cancel leaves everything unchanged.
The new disk file is only created when you press a finishing button.

`tests/assistant_test.c` checks the memory suggestion on the host
(`cc -I src/amiga/gui -o /tmp/t tests/assistant_test.c && /tmp/t`).

## Image files and devices in the disk / floppy / cdrom entries (2026-12-06)

No new preferences: the file is looked at when it is opened.

- Flat disk images, `.iso`, Toast and `.cdr` (2048 byte blocks), raw `.bin` (2352 byte sectors, Mode 1 or Mode 2), 2336 byte images, `.cue` sheets (give the `.cue`; the `.bin` it names must be in the same drawer) and DiskCopy 4.2 images (`.dc42`, `.image`) are recognised. Raw CD and DiskCopy images are read-only. Use them as `cdrom` entries to appear as CDs (a hybrid ISO with an Apple partition map mounts its HFS volume); a `disk` or `floppy` entry also works for installers.
- **Images of 2 GB and more:** a plain `disk` entry can name a file larger than 2 GB when the file system offers 64-bit file access (tried automatically: MorphOS `ACTION_SEEK64`, then the AmigaOS 4/AROS 64-bit position packets; AmigaOS 3.2 FFS2, PFS3 and SFS are the candidates). Otherwise the image is refused with a message and a device or partition must be used. Not verified on hardware yet; `tools/seek64probe` reports what a file system answers.
- **Audio CDs from `.cue`/`.bin`:** the cue's audio tracks (several FILE entries, WAVE or raw files, INDEX 00/01, PREGAP) appear in the CD's table of contents and play from Mac CD players (Apple Audio CD, CD Remote) through Paula or AHI (whatever `sound` selects). The image player is a second audio stream next to the Mac's sound. With Paula it needs the second stereo pair free and plays at 22.05 kHz, 8 bit (Paula's limit); AHI plays 44.1 kHz 16 bit. A cue with only audio tracks opens as a disc without a file system. Real CD drives are unaffected. Not verified on hardware yet.
- Image files must be under 2 GB (AmigaOS 3.x limit); larger ones are refused with a message.
- Devices: `/dev/<device>/<unit>` alone now means the whole drive, sized from the drive itself. The long form `/dev/<device>/<unit>/<flags>/<start block>/<blocks>/<block size>` still works; a block count larger than the drive is reduced with a warning. Drives beyond 4 GB need a driver with NSD or TD64 support, otherwise they are refused.
- Not tested on an Amiga yet; see BACKLOG.

## Named configurations (built, untested on hardware)

Several complete setups side by side (a Quadra with Mac OS 8, a Plus with System 6, ...).

- **Storage:** `Default` is the file `ENVARC:Amitosh_prefs` (+ `ENV:`), exactly as before, so
  existing installs keep working. Every other configuration is the file
  `ENVARC:Amitosh/<name>.prefs` (the drawer is made on first use). Names: letters, digits,
  space, `-` and `_`, at most 30 characters; anything else is dropped (`config_sanitize`,
  `src/amiga/gui/config.h`). `default` in any case means `Default`.
- **Which one runs:** the pref `config` names the active configuration. The Default files
  carry it, so a plain start loads the one used last. `CONFIG=<name>` overrides it:
  from a Shell `Amitosh CONFIG=Mac8` or `Amitosh CONFIG Mac8` (quotes for a name with spaces:
  `CONFIG="My Mac"`), or as a tool type. The Default settings are loaded first and the named
  file over them. A name that does not exist yet starts from Default; the file appears on Save.
- **One icon per configuration:** duplicate the Amitosh icon (Workbench: Icons - Copy), open
  Information and add the tool type `CONFIG=Mac8`. The launcher passes it to the right CPU
  build. Double-click the copy and that setup starts.
- **Both settings windows** have a Configuration row above the settings: a cycle gadget listing
  Default and the files in `ENVARC:Amitosh`, and the buttons **New...**, **Duplicate**,
  **Delete**. Picking another entry reloads every field from that file (unsaved edits in the
  window are dropped; Save first). New keeps the hardware choices (ROM, memory, display,
  sound, network) and has no disks; Duplicate is an exact copy of what the window shows;
  Delete asks first and falls back to Default (Default cannot be deleted). Save writes to
  the active configuration. Names are typed into a small GadTools requester
  (`ask_text`) in both toolkits.
- **First-boot assistant:** when `Default` already has a usable ROM, the summary page shows
  "Name this setup" (default: the active name). A new name becomes a new configuration,
  an existing other name is refused, `Default` replaces Default. When Default has no usable
  ROM there is no field and the setup is saved into the active configuration.

## Checks before Mac OS starts (built, untested on hardware)

`precheck()` in `src/amiga/gui/precheck.c` is one function used by both windows and by start-up
(`PrefsPreStartCheck` in `prefs_editor.cpp`, called from `main_amiga.cpp`), so a start from the
Shell is checked too. Each problem is a plain sentence with the fix.

Hard (refuse to start):

- ROM file missing, unreadable, wrong size or not 32-bit clean
- no disk at all (no `disk`, no `floppy`)
- a disk image file or `/dev/<name>/...` device that is not there (also the floppy image)
- screen mode: a `scr/XXXXXXXX` id that is not in the graphics card's mode list
  (`NextDisplayInfo` + `IsCyberModeID`, as the video code opens it), no cybergraphics.library for
  a card screen, or a display string Amitosh does not know
- low memory not reserved (PrepareEmul)

Warnings (shown, can be confirmed with "Start anyway"):

- Mac memory (+ 1 MB for the ROM) larger than the largest free Fast RAM block, so Amitosh would
  start with less; or leaving less than 4 MB of free RAM for AmigaOS (Chip RAM counts when there is
  no Fast RAM)
- 68060 (`AFF_68060`) with the data cache in copyback mode (`CacheControl(0,0)`), the ShapeShifter
  "68060 under UAE without NOCOPYBACK" case. UAE is not required to warn: it is mentioned in the
  text when `uae.resource` exists. The fix given: `CPU NOCOPYBACK`. Since 0.2.4 a note shown once:
  no failure is known in Amitosh (the A4000 with a TF4060 ran 7.5.5 and 8.0 with copyback on), so
  after the requester that showed it (Start anyway or Cancel, or the pre-start warning)
  `precheck_confirmed` writes `copyback-68060` to `ENVARC:Amitosh_notes`. The start-up log has
  `INIT 68060 data cache: copyback|write-through` every time. Deleting the notes file brings the
  note back.

"ROM in Chip memory" does not apply: Amitosh allocates the ROM in the Mac RAM block.

Where it shows: MUI has a status line under the register ("Not ready: ..." / "Warning: ..." with
the first sentence of the first problem and "(and N more)"; the tool tip holds all of them, and
the Start button shows the full text). GadTools has no status line; Start opens a requester with
the same text. Hard problems only offer OK; warnings offer "Start anyway" / Cancel.
After the window, `PrefsPreStartCheck` repeats the checks for starts that skipped the window
(`nogui true`, a window that could not open, the assistant's Start button): hard problems show an
error and quit, warnings show a requester and go on.

Host test of the pure parts: `cc -I src/amiga/gui -o /tmp/t tests/precheck_test.c && /tmp/t`.


## Mac helper channel (agent) (built, untested on screen)

Pref `agent` (default on): the host channel the Mac-side Amitosh Control uses to talk to the
Amiga (benchmark, mounting images; see MACAGENT.md). Both windows have the same checkbox,
"Mac helper channel (agent)", with the hint "Lets Amitosh Control in the Mac talk to the
Amiga. Mac programs run without it." The MUI window has it on the Network & Sound tab (the
tooltip adds "benchmark, mounting images"); GadTools shows the hint as a line under the
checkbox. The assistant does not ask; its summary page only shows "Mac helper channel: on/off"
and keeps the current value. Switching configuration reloads the checkbox.

## Host tests

`make test` runs all of them and fails loudly: the C tests in `tests/` (imagefmt, cdimage,
video, precheck, assistant), `disklist_test` (disk order: first disk is the startup disk, add,
remove, move up), `precheck_amiga_test` (the real `precheck.c`: missing disk, device, floppy,
ROM, screen, memory, ordering; AmigaOS faked in `tests/shim/amiga`), `prefs_test` (settings to
prefs and back through the real `prefs_editor.cpp`, faked prefs in `tests/shim/prefs`), and the
Python tests in `tools/macagent`.
