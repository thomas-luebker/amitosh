"""A fake amiagent + fake Amitosh host for testing amitoshctl without hardware.

FakeAmiga offers the subset of amiga.Amiga the client uses (ping, system_info, exec_command
for Rename/Type/Delete, read_file, write_file, read_range) over an in-memory RAM: disk.
FakeHost reproduces what agent_amiga.cpp does with the command file and the log: takes the
first non-empty line, answers with the exact mountcmd.cpp formats, folds identical
consecutive lines, and can be switched off (mac_polling False = Amitosh Control not running).
The fake clock advances only through sleep(), which also lets the host poll once.
"""
import re

import amitoshctl as C

SAMPLE_BENCH = [
    "BENCH run=1", "BENCH info bufsz=4194304 host=1 fpu=0 runs=2",
    "BENCH alu reps=1048576 ticks=214 us=3567000 size=0", "BENCH fpu skipped reason=nofpu",
    "BENCH run=2", "BENCH alu reps=1048576 ticks=120 us=2000000 size=0", "BENCH done",
]


class FakeAmiga:
    def __init__(self, host=None):
        self.files = {}
        self.host = host
        self.now = 0.0
        self.calls = []

    # time
    def sleep(self, s):
        self.now += s
        if self.host:
            self.host.poll(self)

    def clock(self):
        return self.now

    # amiga.Amiga surface
    def ping(self):
        return "amiagent 0.13.1 (fake)"

    def system_info(self):
        return {"agent": "0.13.1"}

    def read_file(self, path):
        if path not in self.files:
            raise C.AmigaError("object not found: " + path)
        return bytes(self.files[path])

    def write_file(self, path, data):
        self.files[path] = bytes(data)

    def read_range(self, path, offset, length):
        if path not in self.files:
            raise C.AmigaError("object not found: " + path)
        d = self.files[path]
        if offset > len(d):
            raise C.AmigaError("seek past end of file")
        return d[offset:offset + length]

    def exec_command(self, command, timeout=120.0):
        self.calls.append(command)
        m = re.match(r'Rename FROM "(.*)" TO "(.*)"$', command)
        if m:
            if m.group(2) in self.files or m.group(1) not in self.files:
                return 20, "Rename failed"
            self.files[m.group(2)] = self.files.pop(m.group(1))
            return 0, ""
        m = re.match(r'Type "(.*)" >> "(.*)"$', command)
        if m:
            self.files[m.group(2)] = self.files.get(m.group(2), b"") + self.files[m.group(1)]
            return 0, ""
        m = re.match(r'Delete "(.*)" QUIET$', command)
        if m:
            self.files.pop(m.group(1), None)
            return 0, ""
        return 10, "unknown command"


class FakeHost:
    LOG, CMD = C.LOG, C.CMD

    def __init__(self, existing=(), mac_polling=True, agent_on=True, confirm_after=2, no_volume=False):
        self.existing = set(existing)       # image paths that can be opened
        self.mac_polling, self.agent_on = mac_polling, agent_on
        self.confirm_after, self.no_volume = confirm_after, no_volume
        self.media = {}                     # handle -> dict
        self.next_handle = 1
        self.last_text = None
        self.t = 1.0
        self.pending_guest_eject = []
        self.ticks = 0

    def log(self, am, text):
        if not self.agent_on:
            return
        if text == self.last_text:
            self.folded = getattr(self, "folded", 0) + 1
            return
        self.last_text = text
        self.t += 0.25
        line = "[%5d.%03d] %s\n" % (int(self.t), int((self.t % 1) * 1000), text)
        am.files[self.LOG] = am.files.get(self.LOG, b"") + line.encode("latin-1")

    def restart(self, am):
        """Amitosh started again: the host deletes and recreates the log"""
        am.files.pop(self.LOG, None)
        self.last_text = None
        self.media.clear()

    def poll(self, am):
        self.ticks += 1
        for h, m in list(self.media.items()):
            if m["state"] == "pending":
                m["wait"] -= 1
                if m["wait"] <= 0:
                    if self.no_volume:
                        m["state"] = "unconfirmed"
                        self.log(am, "RESULT MOUNT unconfirmed handle=%d mac=drive %d (no volume appeared after 20 s: "
                                     "not an HFS volume, or this Mac OS does not mount it without a restart)" % (h, m["drive"]))
                    else:
                        m["state"] = "mounted"
                        self.log(am, 'RESULT MOUNTED handle=%d vol="%s" vref=%d drive=%d' % (h, m["vol"], -5 - h, m["drive"]))
        for h in self.pending_guest_eject:
            m = self.media.pop(h, None)
            if m:
                self.log(am, "RESULT EJECTED handle=%d by=guest path=%s" % (h, m["path"]))
        self.pending_guest_eject = []
        if not self.mac_polling:
            return
        data = am.files.get(self.CMD)
        if data is None:
            return
        text = data.decode("latin-1")
        s = text.lstrip()
        if not s:
            am.files.pop(self.CMD, None)
            return
        line, _, rest = s.partition("\n")
        rest = rest.lstrip("\r\n")
        if rest:
            am.files[self.CMD] = rest.encode("latin-1")
        else:
            am.files.pop(self.CMD, None)
        self.execute(am, line.strip())

    def execute(self, am, line):
        verb = line.split(None, 1)[0].upper() if line.split() else ""
        arg = line.split(None, 1)[1] if len(line.split(None, 1)) > 1 else ""
        if verb == "MOUNT":
            self.do_mount(am, arg)
        elif verb == "EJECT":
            self.do_eject(am, arg)
        elif verb == "MEDIA":
            self.log(am, "RESULT MEDIA count=%d" % len(self.media))
            for h, m in sorted(self.media.items()):
                st = {"mounted": "mounted", "unconfirmed": "unconfirmed"}.get(m["state"], "pending")
                t = "RESULT MEDIA handle=%d kind=%s ro=%d state=%s mac=drive %d" % (h, m["kind"], m["ro"], st, m["drive"])
                if st == "mounted":
                    t += ' vref=%d vol="%s"' % (-5 - h, m["vol"])
                self.log(am, t + " path=" + m["path"])
        elif verb == "INFO":
            self.log(am, "BENCH hostinfo ver=1 cpu=60 fastkb=262144 chipkb=1800")
        elif verb == "RUNBENCH":
            for t in SAMPLE_BENCH:
                self.log(am, t)
        # QUIT / EXIT: only consumed

    def do_mount(self, am, arg):
        m = re.match(r'^(?:"([^"]*)"|(\S.*?))(?:\s+(floppy|cd|hd|auto|ro|rw))*\s*$', arg, re.I)
        if not arg or not m:
            self.log(am, "RESULT MOUNT error arg (missing path)")
            return
        words = arg.split()
        opts = []
        path = arg
        if arg.startswith('"'):
            path = arg[1:arg.index('"', 1)]
            opts = arg[arg.index('"', 1) + 1:].split()
        else:
            while len(words) > 1 and words[-1].lower() in ("floppy", "cd", "hd", "auto", "ro", "rw"):
                opts.insert(0, words.pop())
            path = " ".join(words)
        kind = next((o.lower() for o in opts if o.lower() in ("floppy", "cd", "hd")), "cd" if path.endswith(".iso") else "hd")
        rw = "rw" in [o.lower() for o in opts]
        if path not in self.existing:
            self.log(am, "RESULT MOUNT error notfound (cannot open the image) path=%s" % path)
            return
        if any(m["path"] == path for m in self.media.values()):
            self.log(am, "RESULT MOUNT error already (image is mounted) path=%s" % path)
            return
        h = self.next_handle
        self.next_handle += 1
        drive = 8 + h
        self.media[h] = {"kind": kind, "ro": 0 if (rw and kind != "cd") else 1, "path": path, "state": "pending",
                         "wait": self.confirm_after, "drive": drive, "vol": path.rsplit("/", 1)[-1].rsplit(":", 1)[-1].split(".")[0]}
        self.log(am, "RESULT MOUNT ok handle=%d kind=%s ro=%d mac=drive %d path=%s" % (h, kind, self.media[h]["ro"], drive, path))

    def do_eject(self, am, arg):
        force = arg.lower().endswith(" force")
        if force:
            arg = arg[:-6].strip()
        h = int(arg) if arg.isdigit() else next((k for k, m in self.media.items() if m["path"] == arg.strip('"')), 0)
        if h not in self.media:
            self.log(am, "RESULT EJECT error nohandle (no such media (see MEDIA)) path=%s" % ("" if arg.isdigit() else arg.strip('"')))
            return
        m = self.media[h]
        if m.get("busy") and not force:
            self.log(am, "RESULT EJECT error busy (the Mac says the volume is in use) path=%s" % m["path"])
            return
        del self.media[h]
        self.log(am, "RESULT EJECT ok handle=%d%s" % (h, " forced=1" if force else ""))
