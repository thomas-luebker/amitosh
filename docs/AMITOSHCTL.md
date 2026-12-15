# amitoshctl: scripting Amitosh from outside

Amitosh already takes commands from `RAM:Amitosh-Mac.cmd` and answers in `RAM:Amitosh-Mac.log`
(`docs/MACAGENT.md`). `tools/amitoshctl/` wraps that convention so amiagent, amimcp or a script on the Amiga can drive a
running Mac without typing into the Mac. These file-based verbs need no emulator changes; the remote control verbs
below are served by Amitosh itself.

| File | What |
|---|---|
| `tools/amitoshctl/amitoshctl.py` | the Mac-side client (Python 3 standard library only), built on `amiga.Amiga` / the fleet's `connect()` |
| `tools/amitoshctl/amitoshlog.py` | pure parser of the log (the exact `mountcmd.cpp` formats), the "which line answers my command" matcher, a media table replay |
| `tools/amitoshctl/amitosh-ctl.rexx` | the same verbs on the Amiga (`rx`), for Shell, Workbench and docks |
| `tools/amitoshctl/amitosh-mount.rexx` | ARexx-callable helper: other programs mount an image with one call |
| `tools/amitoshctl/fakeagent.py`, `test_amitoshctl.py` | fake amiagent + fake Amitosh host and the tests (`make test` runs them) |

## Remote control verbs

`rstatus`, `diag`, `report`, `shot`, `move`, `click`, `drag`, `button`, `key`, `keydown`, `keyup`, `text`, `ui`, `uiclick`,
`menu`, `quitemu`, and with AmitoshAgent `sysinfo`, `ps`, `launch`, `quitapp`, `front`, `volumes`, `ls`, `mkdir`,
`delete`, `copy`, `type`, `get`, `put`. Protocol, prefs and error codes: docs/MACAGENT.md "Remote control". With
`--json` every reply has `ok`, `status`, `code`, `detail`, `lines`, `fields` (and `rows`, `ui` or `files` where it
fits); exit 4 on any timeout. Needs the pref `remote true` for everything but `rstatus`, `diag` and `report`.

Status (2026-12-07): the protocol has run on the Amigo guest (Mac OS 7.5.5) for status, diag, shot, click, key, ui, ps,
ls, put, get, launch, quitapp and delete. `drag`, `text`, `menu`, `uiclick`, Mac OS 8.x and the remaining verbs are not
run; nothing on real hardware.

## Usage (Mac)

```
amitoshctl.py [--node NAME | --host H --port P --token T] [--json] [--timeout S] <verb>
```

The node is a fleet node (amifleet's preferences, see the `amiga-fleet` skill); default `$AMITOSH_NODE`, else `env`
(`AMIGA_HOST` / `AMIGA_TOKEN`). `--log` / `--cmd` override the two file names when the prefs `maclog` / `maccmd` were changed.

| Verb | Sends | Waits for |
|---|---|---|
| `status` | nothing | one amiagent ping, the log (size, last line, media table replayed from it), the pending command line |
| `info` | `INFO` | `BENCH hostinfo ...` (host agent version, Amiga CPU, free Fast/Chip KB) |
| `mount <path> [floppy\|cd\|hd\|auto] [ro\|rw] [--no-confirm]` | `MOUNT ...` | `RESULT MOUNT ok`, then `RESULT MOUNTED` (the Finder has the volume) or `unconfirmed`; `--no-confirm` returns at `ok` |
| `eject <handle\|path> [--force]` | `EJECT ...` | `RESULT EJECT ok` / `error` |
| `media` | `MEDIA` | `RESULT MEDIA count=N` and N rows |
| `bench` | `RUNBENCH` | `BENCH done` (default 900 s), then `benchparse.py` turns the lines into a table (median of runs 2..N) |
| `quit` / `exit` | `QUIT` / `EXIT` | the Mac taking the line (the command file disappears); these log nothing |

Exit codes: 0 ok; 1 the host reported an error (`RESULT ... error CODE`); 2 usage; 3 Amiga or agent unreachable / amiga-side
command failed; 4 timeout; 5 mount accepted but no volume appeared (`unconfirmed`).

How a command travels: the client remembers the log's length, appends the verb line to the command file, and polls the log
with `read_range` from that offset until the matching line arrives. Writing the line: if the command file is absent a temp
file is written and renamed into place (the Mac never sees half a line); if it exists the temp file is appended with
`Type tmp >> cmd`. The host rewrites the file when it takes a line, so a line appended in that instant can still be lost
(a limit of the protocol, `docs/MACAGENT.md`). If the log is recreated while waiting (Amitosh restarted) the client starts
again from offset 0.

Timeouts say why: command still in the file = **the Mac is not polling** (Amitosh Control not running, or busy in a
benchmark) and the line is withdrawn so it does not fire later; consumed but there is no log = **host agent off** (pref
`agent`) or Amitosh not running; consumed, log present, no answer = something else. `media` has one special case: the host
folds a line identical to the previous one in the log, so a second `MEDIA` with an unchanged answer writes nothing; the
client then replays the log and marks the result `"stale": true`.

## Demo flow (the "browse, mount, eject, report" story)

1. Amitosh running with a shared drawer holding *Amitosh Control*, `agent` on, the Control app running (it polls the file).
2. `amitoshctl.py --node Amigo status` : agent answers, log present, nothing mounted.
3. Browse: in the Mac, key `m` in Amitosh Control lists the Amiga volumes (or ask amiagent: `list_dir("Share:Mac")`).
4. `amitoshctl.py mount "Share:Mac/Disc 4.iso" cd` : prints `handle=1 ... volume "Mac Software" (vref -5) is on the Mac desktop`
   once the Finder shows the CD (a second or two; up to 20 s before it gives up with exit 5).
5. Work in the Mac (or `amitoshctl.py media` to report what is mounted: handle, kind, ro/rw, volume, path).
6. `amitoshctl.py eject 1` : polite eject (`PBEject`); `busy` if files are open, `--force` as a last resort.
7. `amitoshctl.py --json bench` to report speed back, `amitoshctl.py quit` to leave the emulator.

## On the Amiga

```
rx tools/amitoshctl/amitosh-ctl.rexx MOUNT "Share:Mac/Disc 4.iso" cd
rx amitosh-ctl.rexx MEDIA
rx amitosh-ctl.rexx EJECT 1 FORCE
rx amitosh-ctl.rexx            (no arguments: lists the media and keeps the window open 8 s: Workbench icon / dock entry)
```

Copy both scripts to `REXX:` (or `S:`) to call them from anywhere. Output is one result line, exit code 0 / 5 (unconfirmed) /
10 (host error) / 20 (timeout or usage). For programs: `OPTIONS RESULTS; r = amitosh-mount('Work:x.iso','cd')` returns
`OK handle=1 kind=cd volume="Disc 4" vref=-6`, `ERROR busy (...)`, `UNCONFIRMED ...` or `TIMEOUT ...`. Through amiagent the same
thing works as `AREXX`: `rx amitosh-mount.rexx "Work:x.iso"` via `exec_command`. A project icon with DefaultTool `SYS:Rexxc/RX`
(or an `RX` entry in the dock) runs it from Workbench.

## JSON (`--json`)

Always one object; `ok` boolean, `exit` the process exit code, `verb`, `status` (`ok | error | unconfirmed | ejected | timeout | failed`).

```
mount   {"verb":"mount","ok":true,"status":"ok","exit":0,"handle":1,"kind":"cd","ro":true,"drive":9,
         "path":"Share:Mac/Disc 4.iso","vol":"Mac Software","vref":-5}
        status "unconfirmed" adds "detail" (exit 5); "--no-confirm" leaves "vol":"" / "vref":null
eject   {"verb":"eject","ok":true,"status":"ok","exit":0,"handle":1,"forced":false}
media   {"verb":"media","ok":true,"exit":0,"media":[{"handle":1,"kind":"cd","ro":true,"state":"mounted|pending|unconfirmed",
         "drive":9,"vref":-5,"vol":"Mac Software","path":"..."}],"stale":false}
info    {"verb":"info","ok":true,"exit":0,"hostinfo":{"ver":1,"cpu":60,"fastkb":...,"chipkb":...},"text":"BENCH hostinfo ..."}
bench   {"verb":"bench","ok":true,"exit":0,"info":{...},"skipped":{...},"summary":{"alu":{"median":..,"unit":"iter/s",
         "runs":2,"min":..,"max":..,"clock":"host"}, ...}}      (the same schema as benchparse.py --json)
status  {"verb":"status","ok":true,"agent":"...","system":{...},"log":{"path":..,"exists":true,"bytes":N,"last_line":".."},
         "media":[...replayed from the log...],"command_file":{"path":..,"pending":""},"hint":".."}
error   {"verb":"mount","ok":false,"status":"error","exit":1,"error":{"code":"busy|notfound|kind|already|full|nomem|macerror|
         arg|nohandle|driver","detail":"...","path":"..."}}
timeout / unreachable: {"ok":false,"status":"timeout|failed","exit":4|3,"error":{"code":"timeout|client|amiga","detail":"why"}}
```

## Tests

`python3 tools/amitoshctl/test_amitoshctl.py` (also in `make test`). `fakeagent.py` is an in-memory `amiga.Amiga` look-alike
(read/write/range read, `Rename`, `Type >>`, `Delete`) plus a fake host that takes command lines and logs in the exact
`mountcmd.cpp` formats, including identical-line folding, a Mac that does not poll, an agent that is off, a recreated log, a
mount that never produces a volume. The parser tests use literal log text for `RESULT MOUNT ok`, `MOUNTED`, `MOUNT unconfirmed`,
`MOUNT error`, `MEDIA` head and rows, `EJECT ok` (with `forced=1`), `EJECT error`, `EJECTED by=guest` and the "previous line
repeated" line.

## Verification of the file-based verbs (nothing on real hardware)

* **Verified 2026-12-06 against the Amigo guest** (amiagent 0.15.0, Amitosh on a 68060, Mac OS 8.0): `status`, `media` (text and
  `--json`), `mount <path> floppy ro` (volume appeared on the Mac desktop), `eject <handle>`, `eject <path>`, `eject` with a
  wrong handle (`nohandle`, exit 1), and `bench` (table from the log). Not yet driven from the client: CD and hard disk mounts,
  `--force`, `quit`, an unreachable Amiga, a Mac that does not poll. The unit tests still use `fakeagent.py`.
* The ARexx scripts were written without an ARexx interpreter and have **not been run or even syntax-checked**; expect a first
  round of fixes (stem handling, `PARSE` templates, `Open(...,'A')` behaviour).
* Assumed, not observed: `read_range` at exactly end-of-file (the client copes with an empty answer or an error); `exec_command`
  running `Rename`, `Type ... >>` and `Delete` with `RAM:` paths; `INFO` writing a `BENCH hostinfo` line to the log (inferred from
  `control.s`, which prints that string; the Mac app must be in its main loop to run `INFO`).
* The `unconfirmed`, `busy` and `fBsyErr` paths, CD and hard disk mounts and `EJECT` are exactly as unverified as in
  `docs/MACAGENT.md`; this client only reports what the host logs.
* Path matching: a successful `EJECT` line carries no path, so `eject <path>` accepts the first `EJECT ok` after the command; use
  the handle when other scripts may also be ejecting. Paths over 300 characters are cut by the host and compared as a prefix.
* amiagent itself does not know these files; the client is an amiagent *user*, not an amiagent feature.
