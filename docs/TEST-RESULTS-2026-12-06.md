# Test results 2026-12-06 (Amigo guest, 68060, OS 3.2.3)

Archive tested first: dist/Amitosh-0.1.5.lha. Final archive: dist/Amitosh-0.1.8.lha (installed on the guest with the real LhA, started from icons / Shell).
Evidence screenshots: /private/tmp/claude-501/s/209192402873/scratchpad/tr/ (not in the repo).
Only steps with a screenshot or log line are marked PASS. Nothing is claimed for steps not run.

| Step | Result | Notes / evidence |
|---|---|---|
| 1 Prepare: requester, console, reboot | PASS after fix | 0.1.5 hung the guest (OpenDevice via DOS base, PrepareEmul.asm); fixed in 0.1.6, reboot verified (06-prepare, 07, 12) |
| 1 Prepare: Cancel | PARTIAL | 06b-prepare-cancel on 0.1.5; not re-run on 0.1.6 |
| 1 Prepare: already prepared | PASS after fix | 0.1.5 printed a spurious Caps Lock text; 0.1.6 says nothing more to do (46-prep). Text still mentions Caps Lock wording: see backlog |
| 2 First Boot Assistant (GadTools, MUI) | PARTIAL | 0.1.5 defaults wrong when ROM is found (fixed, settings: fresh flag); MUI/GadTools write+reopen (2.5/2.6) not re-run |
| 2 Finder in win/640/480/16 | PASS | 16/17-mac-finder16, 41:02 and 42:24 runs |
| 3 Settings display, own screen, "Choose screen mode..." | PARTIAL | ASL filter hook took the ModeID as a pointer (fixed); chosen mode not verified on guest |
| 3 Depths 1, 8, 16, 32 | FAIL / NOT-TESTABLE | 16 bit PASS (first sessions). 1 bit, 8, 32: Mac stalls at mac ticks ~785 (see open defect) |
| 4 Quit: Special > Shut Down | PASS | 51-finder, log "QUIT done" |
| 4 Quit: close gadget | PASS | 53-after-close |
| 4 Quit: Ctrl+LAlt+LShift+Q | PASS | log "PRESENTER quit hotkey" |
| 4 Second start | PASS (twice) | 42:24 |
| 4 Single-instance guard | FAIL, fixed | 0.1.5 opened a second settings window; 0.1.6 checks before it. Not re-run on guest |
| 5 Host log, HEARTBEAT, ticks | PASS | ticks advance while the Mac runs; stall visible in hang case. hlog buffer overflow and interleaving fixed (buffers, semaphore); not re-run |
| 6 Shared folder, Amitosh Control, floppy/CD | NOT TESTED | |
| 7 Launcher with spaces / Shell, no PROGDIR: requester | NOT TESTED | icon launch via wbopen only |
| 8 Sound Paula / AHI | NOT TESTED | |
| 9 modelid 5 maps to 14 | NOT TESTED (prefs written by the assistant had modelid 14) | |
| Long requester text | PASS after fix | 58-confirm wraps; Amiga EasyRequest does not wrap |

## Defects fixed in source
- src/amiga/PrepareEmul.asm: OpenDevice called with a6 = dos.library (guest hang); "prepared already" fell through into the Caps test.
- src/amiga/gui/settings.c mode_filter: ModeID passed by value, not pointer.
- src/amiga/gui/settings.h, prefs_editor.cpp, gui/assistant.c: fresh-defaults logic (`fresh`).
- src/amiga/gui/textwrap.h (+ tests/textwrap_test.c, gui_*.c, main_amiga.cpp alerts): long requester text is wrapped.
- src/amiga/kprintf.c hlog: line buffers enlarged, semaphore around the file write.
- src/basilisk/AmigaOS/main_amiga.cpp: single-instance check before the settings window; hlog of Mac RAM address.
- src/basilisk/disk.cpp: hlog line per disk (opened or COULD NOT BE OPENED).

## Result table, second round (0.1.7 archive, same guest)

| Step | Result | Evidence |
|---|---|---|
| 3 colour depth 1 bit (monochrome Finder) | PASS | tr/d0-mac.png |
| 3 colour depth 8 bit, colour (rainbow Apple) | PASS | tr/d1-finder.png |
| 3 colour depth 16 bit | PASS | tr/65-clean.png and earlier runs |
| 3 colour depth 32 bit | PASS | tr/d4-mac.png (prefs saved `win/640/480/32`) |
| 3 Own screen + "Choose screen mode..." | PASS | tr/93-asl.png (list filtered to 8/16/32 bit), tr/94-mode.png (mode line updates to 800 x 600, 16 bit), tr/95-own-screen.png (Mac on an 800x600 screen) |
| 4 single-instance guard, window mode | PASS | tr/100-second.png ("already running" requester, first Mac keeps running) |
| 4 single-instance guard, own screen | NOT-TESTABLE | the guest hangs when ANY Intuition window opens on Workbench while the own screen is in front (also with a plain RequestChoice); guest/RTG issue, not Amitosh code |
| 5 host log, long numbers | PASS | `INIT allocating Mac RAM, 67108864 bytes`, `ROM loaded, 1048576 bytes`, HEARTBEAT counters in the thousands |
| 6 shared folder | PASS | tr/122-vol.png (Amiga volume with Amitosh Control and the Amitosh Host Agent marker) |
| 6 Amitosh Control Info/Agent tab, log lines (functions 12/13) | PASS | tr/124-agent.png, tr/125-agent2.png (PING line, paths, 49 bytes written). Note: the line "Amitosh Control started" is not in the host log |
| 6 floppy mount | PASS | `amitoshctl mount ... floppy ro`: volume on the desktop, tr/126-floppy.png |
| 6 CD image mount | PASS | tr/127-cd.png ("Gabriel Knight") |
| 6 floppy eject | PARTIAL | `eject 1` reported ok, icon dimmed (tr/128-ejected.png) |
| 6 CD eject (round 2) | FAIL | the next eject timed out: after the floppy mount the Mac's tick counter stopped (heartbeat mac ticks frozen at 5811) and the Mac later stopped polling, did not react to the menu (tr/129-apple.png) and ignored the quit hotkey and Ctrl-C (process had to be killed by restarting the guest). Not diagnosed |
| 7 launcher from "Programs:My Programs/Amitosh" via Shell and via icon, no PROGDIR: requester | PASS | tr/111-shell.png, tr/112-icon-spaces.png |
| 8 sound Paula | NOT-TESTABLE | no audio capture; no AUDIO lines in the host log |
| 8 sound AHI | NOT TESTED | ahi.device exists but opening the guest's AmiGUS driver raises a blocking requester (memory note); not attempted |
| 9 old prefs `modelid 5` | PASS | Mac boots (tr/102-mac.png); after "Save and finish" in the assistant the saved ENVARC:Amitosh_prefs has `modelid 14` (prefs_editor.cpp:91) |
| 2 First Boot Assistant MUI: all 6 steps, save, reopen | PASS | tr/113-asst.png, tr/114-step3.png, tr/114-step6.png, tr/115-after-save.png |
| 2 Settings GadTools: change colours, save, reopen, Quit | PASS | tr/116-gt.png, tr/117-gt-changed.png (prefs `win/640/480/32`) |
| 2 Assistant GadTools variant | NOT TESTED | only the GadTools settings window was exercised |

## Stall at mac ticks ~785: ROOT CAUSE FOUND AND FIXED
Mac RAM was allocated with AllocVec(RAMSize + 0x100000, MEMF_PUBLIC), not cleared (src/basilisk/AmigaOS/main_amiga.cpp, "allocating Mac RAM"). The first start after a guest reboot got zeroed memory and booted; every later start in the same guest session got the previous Mac's dirty RAM and the ROM boot stalled at mac ticks ~787 (13 s, stippled grey, tick beats/IRQs still running).
Evidence: clean reboot + fresh Prepare + pristine OS7.5.5: first run ticks 2195 (Finder); second run ticks 787 (stall), also with a freshly copied pristine image; same binary with MEMF_CLEAR added: second run ticks 1969 (Finder), later runs also boot (tr/65-clean.png, 70-run2-ok.png).
Fix: MEMF_CLEAR added.

## Guest reset at quit: caused by remote access during the quit (round 3)
Exit-path trace: new AMITOSH_QUITLOG define (kvlog to serial only, no DOS; production speed), marks in QuitEmulator and ExitAll. In every reset the serial trace shows the exit path running (the last lines can be lost at the reset), including "QUIT exit(0)"; no quit step is implicated (skipping ClipExit did not help either).
Harness results (same build, window mode, 16 bit, quit by input_script hotkey or `break N C`):
- no access to the guest between the quit command and 33 s later: 30 quits, 0 resets;
- `ui_tree` polled continuously for 8 s after the quit: reset in the 7th cycle (6 ok before);
- earlier harnesses that polled `status`, the log or `ui_tree` during the exit: 3 resets in about 46 quits.
Conclusion: only seen while amiagent walks the window list during the teardown; never without it (6 in about 80 quits). Not an Amitosh quit-path bug as far as can be shown. Text in dist-src/TESTGUIDE.txt updated accordingly.

## Round 3 findings fixed
- CD eject froze the Mac: PBEject ran inside an EmulOp with the Mac's interrupts masked (EmulatedSR 0x2700); the Mac waits for ticks there and never returned (serial: "EJECT calling PBEject id -4" without a return). mac_trap() in agent_amiga.cpp now runs PBUnmountVol then PBEject with interrupts enabled; floppy and CD eject both return 0, the icons disappear, ticks keep running (tr/m6-ejected.png).
- Requester on an own screen: Amitosh's alert requesters (ErrorAlert, WarningAlert, ChoiceAlert) now open on the own screen's window (`amitosh_alert_win`), and a second start finds the running instance's window through the instance port. The second start no longer wipes the running instance's host log (kprintf.c, hlog_decide). With the fix the guest stayed reachable when a second Amitosh was started during an own-screen run; the requester itself could not be seen (a repeating-key storm in the guest dismissed it at once), so the TESTGUIDE keeps its own-screen warning.
- Amitosh Control Agent tab and the quit hotkey: with a key storm in the guest (thousands of repeated key events after injected hotkeys) the quit hotkey and sometimes `break C` are ignored. Quit with `break N C` or Shut Down.
- GadTools first-boot assistant: PASS (6 steps, "Save and finish", prefs written, settings reopened with the values; tr/g1.png, g6.png, g7.png).
- Floppy + CD mount no longer stalls the Mac (ticks advance after both mounts, tr/m2-mounted.png); the round 2 stall was the CD eject.

## Other observations
- Injected hotkeys (amiagent input_key press and release in two requests) can leave a key repeating: the Mac then receives thousands of key events (heartbeat "keys 14309"), which may be what wedges the later session. Use input_script with press and release in one script.
- Requesters on a hidden Workbench screen while the own screen is in front freeze the guest (see table).

## Round 4 (2026-12-07): games and Shared Library Manager
- Gabriel Knight: `$ABFF` = _DebugStr, unimplemented in the Quadra ROM; stubbed (ROM stub + EmulOp logging the string). Error 12 gone.
- Settlers II: quits because of the CD copy check (`.AppleCD`); needs `nocdrom true` or a game CD.
- Shared Library Manager: root cause CAS2.L on the 68060 (not emulated by the guest's 68060.library; a bare Amiga test program hangs the guest too). Amitosh now emulates CAS2 itself on a 68060; installed OS 8 HD with all extensions boots to the Finder (tr/slm_cas5.png equivalent: scratchpad slm_cas5.png).
- Harness: the amiagent connection can be refused for a while after a run; wait, then fresh.sh. Single-step (trace) in a test build needs `dotrace` bypassed (AMITOSH_RING8 does it).
