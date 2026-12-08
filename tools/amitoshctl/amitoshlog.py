#!/usr/bin/env python3
"""Pure parser for the Amitosh Mac log (RAM:Amitosh-Mac.log): no I/O, no network.

The formats are the ones src/basilisk/AmigaOS/mountcmd.cpp (mnt_fmt_*) and agent_amiga.cpp
write.  A log line is "[ssss.mmm] text"; identical consecutive texts are folded by the host
into a later "    (previous line repeated N times)" line (no timestamp).

parse_line(line) -> event dict or None.  Every event has "type":
  mount_ok, mounted, mount_unconfirmed, media_head, media_row, eject_ok, ejected,
  error (with "verb"), bench, repeat, other (a RESULT line we do not know).
"""
import re

_PREFIX = re.compile(r"^\[\s*(\d+)\.(\d+)\]\s?")

_MOUNT_OK = re.compile(r"^RESULT MOUNT ok handle=(\d+) kind=(\w+) ro=(\d) mac=(drive \d+|pending) path=(.*)$")
_MOUNTED = re.compile(r'^RESULT MOUNTED handle=(\d+) vol="(.*)" vref=(-?\d+) drive=(\d+)$')
_UNCONF = re.compile(r"^RESULT MOUNT unconfirmed handle=(\d+) mac=(drive \d+|pending)(?: \((.*)\))?$")
_ERROR = re.compile(r"^RESULT (\w+) error (\w+)(?: (.*))?$")
_MEDIA_HEAD = re.compile(r"^RESULT MEDIA count=(\d+)$")
_MEDIA_ROW = re.compile(r"^RESULT MEDIA handle=(\d+) kind=(\w+) ro=(\d) state=(\w+) mac=(drive \d+|pending)"
                        r'(?: vref=(-?\d+) vol="(.*)")? path=(.*)$')
_EJECT_OK = re.compile(r"^RESULT EJECT ok handle=(\d+)( forced=1)?$")
_EJECTED = re.compile(r"^RESULT EJECTED handle=(\d+) by=guest path=(.*)$")
_REPEAT = re.compile(r"^\s+\(previous line repeated (\d+) times\)$")


def _drive(s):
    return int(s.split()[1]) if s.startswith("drive") else 0


def split_prefix(line):
    """-> (seconds or None, text)"""
    line = line.rstrip("\r\n")
    m = _PREFIX.match(line)
    if not m:
        return None, line
    return int(m.group(1)) + int(m.group(2)) / 1000.0, line[m.end():]


def _error_tail(rest):
    """'(detail) path=P' | 'path=P' | '(detail)' | '' -> (detail, path)"""
    rest = rest or ""
    detail, path = "", ""
    if rest.startswith("("):
        # the detail is at most 120 chars and may itself contain ') ' sequences; the path
        # (when present) is introduced by the first ') path=' or the text ends with ')'
        i = rest.find(") path=")
        if i >= 0:
            detail, path = rest[1:i], rest[i + 7:]
        elif rest.endswith(")"):
            detail = rest[1:-1]
        else:
            detail = rest[1:]
    elif rest.startswith("path="):
        path = rest[5:]
    return detail, path


def parse_line(line):
    ts, text = split_prefix(line)
    if not text.strip():
        return None
    ev = None
    m = _REPEAT.match(text)
    if m:
        return {"type": "repeat", "count": int(m.group(1)), "ts": ts, "raw": line.rstrip("\r\n")}
    if text.startswith("BENCH "):
        ev = {"type": "bench", "text": text}
    elif text.startswith("RESULT "):
        ev = _parse_result(text)
    if ev is None:
        return None
    ev["ts"] = ts
    ev["raw"] = line.rstrip("\r\n")
    return ev


def _parse_result(text):
    m = _MOUNT_OK.match(text)
    if m:
        return {"type": "mount_ok", "handle": int(m.group(1)), "kind": m.group(2), "ro": m.group(3) == "1",
                "drive": _drive(m.group(4)), "path": m.group(5)}
    m = _MOUNTED.match(text)
    if m:
        return {"type": "mounted", "handle": int(m.group(1)), "vol": m.group(2), "vref": int(m.group(3)),
                "drive": int(m.group(4))}
    m = _UNCONF.match(text)
    if m:
        return {"type": "mount_unconfirmed", "handle": int(m.group(1)), "drive": _drive(m.group(2)),
                "detail": m.group(3) or ""}
    m = _ERROR.match(text)
    if m:
        detail, path = _error_tail(m.group(3))
        return {"type": "error", "verb": m.group(1), "code": m.group(2), "detail": detail, "path": path}
    m = _MEDIA_HEAD.match(text)
    if m:
        return {"type": "media_head", "count": int(m.group(1))}
    m = _MEDIA_ROW.match(text)
    if m:
        return {"type": "media_row", "handle": int(m.group(1)), "kind": m.group(2), "ro": m.group(3) == "1",
                "state": m.group(4), "drive": _drive(m.group(5)),
                "vref": int(m.group(6)) if m.group(6) is not None else None,
                "vol": m.group(7) or "", "path": m.group(8)}
    m = _EJECT_OK.match(text)
    if m:
        return {"type": "eject_ok", "handle": int(m.group(1)), "forced": bool(m.group(2))}
    m = _EJECTED.match(text)
    if m:
        return {"type": "ejected", "handle": int(m.group(1)), "by": "guest", "path": m.group(2)}
    return {"type": "other", "text": text}


def parse_text(text):
    out = []
    for line in re.split(r"[\r\n]+", text):
        ev = parse_line(line)
        if ev:
            out.append(ev)
    return out


class MediaState:
    """Replays events into the table of mounted images (what the host believes)."""

    def __init__(self):
        self.media = {}

    def apply(self, ev):
        t = ev["type"]
        if t == "mount_ok":
            self.media[ev["handle"]] = {"handle": ev["handle"], "kind": ev["kind"], "ro": ev["ro"],
                                        "state": "pending", "drive": ev["drive"], "vref": None,
                                        "vol": "", "path": ev["path"]}
        elif t == "mounted" and ev["handle"] in self.media:
            self.media[ev["handle"]].update(state="mounted", vol=ev["vol"], vref=ev["vref"], drive=ev["drive"])
        elif t == "mount_unconfirmed" and ev["handle"] in self.media:
            self.media[ev["handle"]]["state"] = "unconfirmed"
        elif t in ("eject_ok", "ejected"):
            self.media.pop(ev["handle"], None)

    def rows(self):
        return [self.media[h] for h in sorted(self.media)]


def replay(text):
    s = MediaState()
    for ev in parse_text(text):
        s.apply(ev)
    return s.rows()


class Await:
    """Decides when the answer to one command line has arrived.

    verb: MOUNT | EJECT | MEDIA | INFO | RUNBENCH.  feed(event) after each new event; done is
    True when finished; result is a dict with "status" ok | error | unconfirmed | ejected.
    """

    def __init__(self, verb, path="", handle=0, confirm=True):
        self.verb = verb.upper()
        self.path = path
        self.handle = handle
        self.confirm = confirm
        self.done = False
        self.result = {}
        self.events = []
        self._h = 0
        self._count = None
        self._rows = []

    def _same_path(self, p):
        if not self.path:
            return True
        if p == self.path:
            return True
        return len(p) >= 300 and self.path.startswith(p)    # the host cuts paths at 300

    def _finish(self, status, **kw):
        self.done = True
        self.result = dict(kw, status=status)

    def feed(self, ev):
        if self.done:
            return
        self.events.append(ev)
        t = ev["type"]
        v = self.verb
        if t == "error" and ev["verb"] == v:
            if v == "MOUNT" and ev["path"] and not self._same_path(ev["path"]) and not self._h:
                return                                            # somebody else's mount
            if v == "EJECT" and ev["path"] and self.path and not self._same_path(ev["path"]):
                return
            self._finish("error", code=ev["code"], detail=ev["detail"], path=ev["path"])
        elif v == "MOUNT":
            if not self._h:
                if t == "mount_ok" and self._same_path(ev["path"]):
                    self._h = ev["handle"]
                    self.result = {"handle": ev["handle"], "kind": ev["kind"], "ro": ev["ro"],
                                   "drive": ev["drive"], "path": ev["path"], "status": "ok", "vol": "",
                                   "vref": None}
                    if not self.confirm:
                        self.done = True
            elif t == "mounted" and ev["handle"] == self._h:
                self.result.update(vol=ev["vol"], vref=ev["vref"], drive=ev["drive"], status="ok")
                self.done = True
            elif t == "mount_unconfirmed" and ev["handle"] == self._h:
                self.result.update(status="unconfirmed", detail=ev["detail"])
                self.done = True
            elif t == "ejected" and ev["handle"] == self._h:
                self.result.update(status="ejected")
                self.done = True
        elif v == "EJECT":
            if t == "eject_ok" and (not self.handle or ev["handle"] == self.handle):
                self._finish("ok", handle=ev["handle"], forced=ev["forced"])
        elif v == "MEDIA":
            if t == "media_head" and self._count is None:
                self._count = ev["count"]
            elif t == "media_row" and self._count is not None:
                self._rows.append(ev)
            if self._count is not None and len(self._rows) >= self._count:
                self._finish("ok", media=[{k: r[k] for k in ("handle", "kind", "ro", "state", "drive", "vref",
                                                              "vol", "path")} for r in self._rows])
        elif v == "INFO":
            if t == "bench" and " hostinfo " in " " + ev["text"][6:] + " ":
                self._finish("ok", text=ev["text"])
        elif v == "RUNBENCH":
            if t == "bench" and ev["text"].strip() == "BENCH done":
                self._finish("ok")
