# Test results 2026-12-07: mode switching and quit requester

Amigo guest (68060, OS 3.2.3, Workbench 1512x982x16), build tree binary started from a Shell, not a package. Not run on real hardware, 68020 or 68040 (build only). `make test` passes.

| Step | Result | Notes |
|---|---|---|
| Window 640x480x16 boot, Mac OS 7.5.5 | PASS | boots at the configured mode |
| Window boot, Mac OS 8 | PASS (boot only) | earlier build of the same day; the test image has no Monitors panel |
| Window depths 1, 2, 4, 8, 16, 32 bit | PASS | at 800x600, 7.5.5 Monitors |
| Window sizes 512x384, 640x480, 800x600, 832x624, 1024x768, 1280x720, 1152x870 | PASS | repeated switching |
| Shut Down, restart: size from the prefs again | PASS | depth is what the Mac remembered |
| Close gadget and hotkey requester, Cancel, Quit, second click | PASS | one requester only |
| `break` with the requester open | PASS | quits at once |
| Own screen, defaults: boot, menus, hotkey quit | PASS | no switching, no requester |
| Own screen, `screenswitch`: depths 1, 2, 4, 8, 16 | PASS once | |
| Own screen, `screenswitch`: size change 640x480 to 800x600 | picture PASS, then FAIL | guest hung at a later click (twice) |
| Own screen, quit requester | FAIL, removed | shows and Cancel redraws; guest hung at the next click (twice) |
| A game switching resolution by itself | NOT RUN | |
| Settings windows, Workbench start | NOT RUN | |
| Size clamp for a too large window | NOT RUN | host build only |
