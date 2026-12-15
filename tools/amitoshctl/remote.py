"""Remote control verbs of amitoshctl (docs/MACAGENT.md, "Remote control").

A request is one line "<id> VERB args" in RAM:Amitosh-Host.cmd; the answer is the file
RAM:Amitosh-Reply.<id>, written complete: a status line "OK ..." or "ERR <code> <text>",
then data lines. Everything is non-interactive and ends within a timeout.
"""
import os
import random

HOSTCMD = "RAM:Amitosh-Host.cmd"
REPLY = "RAM:Amitosh-Reply"
SHOT = "RAM:Amitosh-Shot.png"
DIAGDIR = "RAM:Amitosh-Diag"

# verb -> (arguments: name or [name] for optional; the Amiga paths among them; default timeout; help)
VERBS = {
    "rstatus": ("STATUS", [], (), 15, "state of host, Mac and AmitoshAgent (works with remote off)"),
    "diag": ("DIAG", [], (), 90, "diagnostic report: screenshot, logs, prefs, info (works with remote off)"),
    "report": ("REPORT", [], (), 120, "Send report: logs, prefs, machine info into SYS:Amitosh-Report.lha (works with remote off)"),
    "shot": ("SHOT", [], (), 60, "screenshot of the Mac screen"),
    "move": ("MOVE", ["x", "y"], (), 15, "move the mouse"),
    "click": ("CLICK", ["x", "y", "[button]", "[count]"], (), 15, "click (button 0 left; count 2 = double)"),
    "drag": ("DRAG", ["x1", "y1", "x2", "y2"], (), 20, "press, move, release"),
    "button": ("BUTTON", ["button", "down"], (), 15, "press (1) or release (0) a mouse button"),
    "key": ("KEY", ["combo"], (), 15, "a key with modifiers, e.g. cmd+shift+3, return"),
    "keydown": ("KEYDOWN", ["key"], (), 15, "hold a key"),
    "keyup": ("KEYUP", ["key"], (), 15, "release a key"),
    "text": ("TEXT", ["text"], (), 60, "type on the US layout (no software in the Mac)"),
    "ui": ("UI", ["[application]"], (), 20, "windows, controls and menus"),
    "uiclick": ("UICLICK", ["window", "control", "[application]"], (), 20, "click a control by name"),
    "menu": ("MENU", ["menu", "item", "[application]"], (), 40, "choose a menu item by name"),
    "quitemu": ("QUITEMU", [], (), 15, "quit the emulator (also when the Mac hangs)"),
    "shutmac": ("SHUTMAC", [], (), 15, "Mac Special > Shut Down, then the emulator quits"),
    # these need AmitoshAgent running in the Mac
    "sysinfo": ("SYSINFO", [], (), 40, "Mac system information (AmitoshAgent)"),
    "ps": ("PS", [], (), 40, "Mac processes (AmitoshAgent)"),
    "launch": ("LAUNCH", ["macpath"], (), 40, "start a Mac application (AmitoshAgent)"),
    "quitapp": ("QUITAPP", ["name"], (), 40, "ask an application to quit (AmitoshAgent)"),
    "front": ("FRONT", ["name"], (), 40, "bring an application to the front (AmitoshAgent)"),
    "volumes": ("VOLUMES", [], (), 40, "Mac volumes (AmitoshAgent)"),
    "ls": ("LS", ["macpath"], (), 60, "list a Mac folder, Disk:Folder (AmitoshAgent)"),
    "mkdir": ("MKDIR", ["macpath"], (), 40, "new Mac folder (AmitoshAgent)"),
    "delete": ("DELETE", ["macpath"], (), 40, "delete a Mac file or empty folder (AmitoshAgent)"),
    "copy": ("COPY", ["macfrom", "macto"], (), 300, "copy a file within the Mac (AmitoshAgent)"),
    "type": ("TYPE", ["text"], (), 90, "type text, any layout (AmitoshAgent)"),
    "get": ("GET", ["macpath", "amigapath"], ("amigapath",), 600, "Mac file -> Amiga (AmitoshAgent)"),
    "put": ("PUT", ["amigapath", "macpath"], ("amigapath",), 600, "Amiga file -> Mac (AmitoshAgent)"),
}
# verbs whose data lines are tab separated columns
COLUMNS = {
    "ps": ["name", "type", "signature", "size_kb", "free_kb", "front"],
    "ls": ["kind", "data_bytes", "rsrc_bytes", "type", "creator", "name"],
    "volumes": ["name", "free_kb", "total_kb"],
}
KEYVALUE = ("rstatus", "sysinfo")


def add_parsers(sub):
    for name, (_, args, _, _, text) in VERBS.items():
        p = sub.add_parser(name, help=text)
        for a in args:
            if a.startswith("["):
                p.add_argument(a[1:-1], nargs="?", default="")
            else:
                p.add_argument(a)
        if name == "shot":
            p.add_argument("--out", help="also download the PNG to this local file")
            p.add_argument("--amiga", default=SHOT, help="where the Amiga writes it")
        if name == "diag":
            p.add_argument("--out", help="also download the report into this local folder")
            p.add_argument("--amiga", default=DIAGDIR, help="drawer on the Amiga")
        if name == "put":
            p.add_argument("--force", action="store_true", help="replace an existing Mac file")


def quote(value, encoding, error):
    value = str(value)
    if '"' in value or "\n" in value or "\r" in value or "\t" in value:
        raise error("an argument contains a double quote, tab or line break, which the command file cannot carry")
    try:
        b = value.encode(encoding)
    except UnicodeEncodeError:
        raise error("%r has characters that %s does not have" % (value, encoding))
    if not b or b" " in b:
        return b'"' + b + b'"'
    return b


def request_line(name, args, ident, error):
    verb, names, amiga, _, _ = VERBS[name]
    parts = [str(ident).encode(), verb.encode()]
    if name == "shot":
        parts.append(quote(args.amiga, "latin-1", error))
    if name == "diag":
        parts.append(quote(args.amiga, "latin-1", error))
    values = []
    for a in names:
        key = a.strip("[]")
        v = getattr(args, key)
        values.append((v, "latin-1" if key in amiga else "mac_roman", a.startswith("[")))
    while values and values[-1][2] and values[-1][0] == "":
        values.pop()
    # an optional argument left out before a given one keeps its default
    defaults = {"click": {"button": "0", "count": "1"}}.get(name, {})
    for i, (v, enc, _) in enumerate(values):
        if v == "":
            v = defaults.get(names[i].strip("[]"), "")
        parts.append(quote(v, enc, error))
    if name == "put" and args.force:
        parts.append(b"force")
    line = b" ".join(parts)
    if len(line) > 590:
        raise error("the request is longer than the host accepts")
    return line


def run(ctl, args, C):
    """C is the amitoshctl module (errors, exit codes)."""
    name = args.verb

    def usage(msg):
        return C.CtlError(msg, C.EXIT_USAGE)

    ident = random.randint(1, 999999999)
    line = request_line(name, args, ident, usage)
    timeout = args.timeout or VERBS[name][3]
    reply = "%s.%d" % (REPLY, ident)

    t0 = ctl.clock()
    while ctl._read(HOSTCMD) is not None:           # someone else's request not taken yet
        if ctl.clock() - t0 >= 5:
            break
        ctl.sleep(ctl.poll)
    tmp = "%s.%d" % (HOSTCMD, ident)
    ctl._guard(ctl.a.write_file, tmp, line + b"\n")
    if ctl._read(HOSTCMD) is not None:              # never taken: left over, the host is not there
        ctl.a.exec_command('Delete "%s" QUIET' % HOSTCMD)
    ctl._exec('Rename FROM "%s" TO "%s"' % (tmp, HOSTCMD))

    t0 = ctl.clock()
    while True:
        data = ctl._read(reply)
        if data is not None:
            break
        if ctl.clock() - t0 >= timeout:
            if ctl._read(HOSTCMD) is not None:
                ctl.a.exec_command('Delete "%s" QUIET' % HOSTCMD)
                why = ("the request was not taken: Amitosh is not running, its pref \"agent\" is false, "
                       "or it is an older version without remote control")
            else:
                why = "the request was taken but no reply came"
            raise C.CtlError("timeout after %gs: %s" % (timeout, why), C.EXIT_TIMEOUT)
        ctl.sleep(ctl.poll)
    ctl.a.exec_command('Delete "%s" QUIET' % reply)
    res = parse_reply(name, data)
    if res["status"] == "ok" and getattr(args, "out", None):
        download(ctl, args, res)
    res["verb"] = name
    res["ok"] = res["status"] == "ok"
    res["exit"] = C.EXIT_OK if res["ok"] else C.EXIT_TIMEOUT if res["code"] == "timeout" else C.EXIT_HOST
    return res


def parse_reply(name, data):
    head, _, body = data.partition(b"\n")
    head = head.decode("latin-1")
    text = body.decode("latin-1" if name in ("diag", "rstatus", "report") else "mac_roman")
    rows = [r for r in text.split("\n") if r]
    res = {"status": "ok", "code": "", "detail": "", "lines": rows, "fields": {}, "remote": True}
    words = head.split(" ", 2)
    if words[0] == "OK":
        res["fields"] = dict(w.split("=", 1) for w in head.split()[1:] if "=" in w)
        res["detail"] = head[3:]
    else:
        res["status"] = "error"
        res["code"] = words[1] if len(words) > 1 else "reply"
        res["detail"] = words[2] if len(words) > 2 else head
        res["error"] = {"code": res["code"], "detail": res["detail"], "path": ""}
    if name in COLUMNS:
        res["rows"] = [dict(zip(COLUMNS[name], r.split("\t"))) for r in rows]
    if name in KEYVALUE:
        res["fields"].update(r.split("=", 1) for r in rows if "=" in r)
    if name == "ui":
        res["ui"] = parse_ui(rows)
    if name == "diag":
        res["files"] = dict(r.split("\t", 1) for r in rows if "\t" in r)
    return res


def parse_ui(rows):
    ui = {"application": "", "windows": [], "controls": [], "menus": []}
    for r in rows:
        f = r.split("\t")
        if f[0] == "APP" and len(f) >= 2:
            ui["application"] = f[1]
        elif f[0] == "W" and len(f) >= 10:
            ui["windows"].append({"rect": [int(v) for v in f[2:6]], "visible": f[6] == "1", "active": f[7] == "1",
                                  "title": f[9]})
        elif f[0] == "C" and len(f) >= 10:
            ui["controls"].append({"window": int(f[1]), "rect": [int(v) for v in f[2:6]], "visible": f[6] == "1",
                                   "enabled": f[7] == "1", "value": int(f[8]), "title": f[9]})
        elif f[0] == "M" and len(f) >= 6:
            ui["menus"].append({"title": "Apple" if f[5] in ("?", "\x14") else f[5], "enabled": f[4] == "1",
                                "items": []})
        elif f[0] == "I" and len(f) >= 6 and int(f[1]) < len(ui["menus"]):
            ui["menus"][int(f[1])]["items"].append({"text": f[5], "enabled": f[3] == "1",
                                                    "key": "" if f[4] == "-" else f[4]})
    return ui


def download(ctl, args, res):
    if args.verb == "shot":
        with open(args.out, "wb") as f:
            f.write(ctl._guard(ctl.a.read_file, args.amiga))
        res["saved"] = args.out
        return
    os.makedirs(args.out, exist_ok=True)
    sep = "" if args.amiga.endswith((":", "/")) else "/"
    saved = []
    for name in list(res.get("files", {})) + ["report.txt"]:
        if os.path.basename(name) != name or name.startswith("."):
            continue
        data = ctl._read(args.amiga + sep + name)
        if data is not None:
            with open(os.path.join(args.out, name), "wb") as f:
                f.write(data)
            saved.append(name)
    res["saved"] = args.out
    res["downloaded"] = saved


def render(res):
    v = res["verb"]
    if res["status"] == "error":
        return "%s failed: %s (%s)" % (v, res["code"], res["detail"])
    out = ["%s: ok %s" % (v, res["detail"])]
    out += res["lines"]
    if res.get("saved"):
        out.append("saved to %s" % res["saved"])
    return "\n".join(out)
