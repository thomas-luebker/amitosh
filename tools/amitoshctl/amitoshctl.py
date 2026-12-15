#!/usr/bin/env python3
"""amitoshctl - script a running Amitosh from the Mac through amiagent.

    amitoshctl.py [--node NAME] [--json] [--timeout S] status
    amitoshctl.py info | media | quit | exit
    amitoshctl.py mount <path> [floppy|cd|hd|auto] [ro|rw] [--no-confirm]
    amitoshctl.py eject <handle|path> [--force]
    amitoshctl.py bench

Remote control (screenshot, input, diagnostics, and with AmitoshAgent processes and files;
needs the pref "remote true", except rstatus, diag and report):
    amitoshctl.py rstatus | diag [--out folder] | report | shot --out mac.png | click X Y | key cmd+q
    amitoshctl.py ui | menu File Quit | ps | ls "Macintosh HD:" | get "HD:file" RAM:file
(amitoshctl.py --help lists all of them.)

How it works (docs/MACAGENT.md, docs/AMITOSHCTL.md): the verb is appended to
RAM:Amitosh-Mac.cmd on the Amiga, the Mac (Amitosh Control) or the host polls it, and the
answer comes back as RESULT / BENCH lines in RAM:Amitosh-Mac.log, which is read from the
offset it had before the command.  Python standard library only.

Exit codes: 0 ok, 1 the host reported an error, 2 usage, 3 Amiga/agent unreachable or agent
error, 4 timeout (Mac not polling / host agent off), 5 mounted but no volume appeared.
"""
import argparse
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "macagent"))
import amitoshlog as L          # noqa: E402
import benchparse               # noqa: E402
import remote                   # noqa: E402

for _p in (os.environ.get("AMIMCP_SERVER", ""), os.path.expanduser("~/Development/amimcp/server")):
    if _p and os.path.isdir(_p) and _p not in sys.path:
        sys.path.append(_p)
try:
    from amiga import AmigaError, AmigaUnreachable      # noqa: E402
except Exception:                                       # no amimcp on this machine (tests, CI)
    class AmigaError(Exception):
        pass

    class AmigaUnreachable(Exception):
        pass

LOG = "RAM:Amitosh-Mac.log"
CMD = "RAM:Amitosh-Mac.cmd"
TMP = "RAM:Amitosh-Mac.cmd.tmp"
EXIT_OK, EXIT_HOST, EXIT_USAGE, EXIT_AMIGA, EXIT_TIMEOUT, EXIT_UNCONF = 0, 1, 2, 3, 4, 5


class CtlError(Exception):
    def __init__(self, msg, code=EXIT_HOST):
        Exception.__init__(self, msg)
        self.code = code


def q(path):
    """Quote a path for a command-file line (the host has no escape for a quote)."""
    if '"' in path or "\n" in path or "\r" in path:
        raise CtlError("path contains a double quote or line break, which the command file cannot carry", EXIT_USAGE)
    if re.search(r"\s", path) or path.isdigit():
        return '"%s"' % path
    return path


def build_line(verb, path="", kind="", rw=None, force=False, handle=0):
    verb = verb.upper()
    if verb == "MOUNT":
        parts = ["MOUNT", q(path)]
        if kind and kind != "auto":
            parts.append(kind)
        if rw is not None:
            parts.append("rw" if rw else "ro")
        return " ".join(parts)
    if verb == "EJECT":
        parts = ["EJECT", str(handle) if handle else q(path)]
        if force:
            parts.append("force")
        return " ".join(parts)
    return verb


class Ctl:
    def __init__(self, amiga, log=LOG, cmd=CMD, sleep=time.sleep, clock=time.monotonic, poll=0.5):
        self.a, self.log, self.cmd = amiga, log, cmd
        self.sleep, self.clock, self.poll = sleep, clock, poll
        self.off = 0
        self._partial = ""

    # ---- amiga plumbing ----
    def _guard(self, fn, *args):
        try:
            return fn(*args)
        except AmigaUnreachable as e:
            raise CtlError("Amiga unreachable: %s" % e, EXIT_AMIGA)

    def _read(self, path):
        """bytes, or None when the file does not exist"""
        try:
            return self._guard(self.a.read_file, path)
        except AmigaError:
            return None

    def _exec(self, command):
        rc, out = self._guard(self.a.exec_command, command)
        if rc != 0:
            raise CtlError("amiga command failed (rc=%s): %s %s" % (rc, command, out.strip()), EXIT_AMIGA)
        return out

    def mark(self):
        """Remember the end of the log: only lines after it belong to the next command."""
        data = self._read(self.log)
        self.off = len(data) if data is not None else 0
        self._partial = ""

    def new_events(self):
        """Complete log lines since the last call, parsed. Copes with the log being recreated."""
        raw = b""
        try:
            while True:
                chunk = self._guard(self.a.read_range, self.log, self.off + len(raw), 16384)
                if not chunk:
                    break
                raw += chunk
                if len(chunk) < 16384:
                    break
        except AmigaError:
            raw = b""
            whole = self._read(self.log)
            if whole is not None and len(whole) < self.off:     # new Amitosh run: log deleted and recreated
                self.off, self._partial = 0, ""
                raw = whole
            elif whole is None:
                return []
        if not raw:
            return []
        self.off += len(raw)
        text = self._partial + raw.decode("latin-1")
        cut = text.rfind("\n")
        if cut < 0:
            self._partial = text
            return []
        self._partial = text[cut + 1:]
        return L.parse_text(text[:cut + 1])

    def send(self, line):
        """Append one verb line. Command file absent: write a temp file and rename it, so the
        Mac never reads a half-written file. Present: write a temp file and `Type tmp >> cmd`
        (the host rewrites the file when it takes a line, so a race stays possible, see docs)."""
        existing = self._read(self.cmd)
        lead = b"\n" if existing and not existing.endswith(b"\n") else b""
        self._guard(self.a.write_file, TMP, lead + line.encode("latin-1") + b"\n")
        try:
            if existing is None:
                self._exec('Rename FROM "%s" TO "%s"' % (TMP, self.cmd))
            else:
                self._exec('Type "%s" >> "%s"' % (TMP, self.cmd))
        finally:
            if existing is not None:
                try:
                    self.a.exec_command('Delete "%s" QUIET' % TMP)
                except Exception:
                    pass

    def _retract(self, line):
        data = self._read(self.cmd)
        if data is not None and data.decode("latin-1").strip() == line.strip():
            try:
                self.a.exec_command('Delete "%s" QUIET' % self.cmd)
                return True
            except Exception:
                pass
        return False

    def _why_silent(self, line, saw_log_growth):
        pending = self._read(self.cmd)
        if pending is not None and line.strip() in pending.decode("latin-1"):
            retracted = self._retract(line)
            return ("the command is still in %s: the Mac is not polling (Amitosh Control not running, busy "
                    "in a benchmark, or Amitosh not started)%s" % (self.cmd, "; the line was withdrawn" if retracted else ""))
        if not saw_log_growth and self._read(self.log) is None:
            return ("the command was consumed but there is no %s: the host agent is off (pref agent) or "
                    "Amitosh is not running" % self.log)
        return "the command was consumed but no matching result line appeared"

    # ---- the generic command round trip ----
    def run(self, line, aw, timeout, collect=None):
        self.mark()
        base = self.off
        self.send(line)
        t0 = self.clock()
        grew = False
        while True:
            for ev in self.new_events():
                grew = True
                if collect is not None:
                    collect.append(ev)
                aw.feed(ev)
            if aw.done:
                return aw.result
            if self.clock() - t0 >= timeout:
                break
            self.sleep(self.poll)
        why = self._why_silent(line, grew or self.off != base)
        raise CtlError("timeout after %gs: %s" % (timeout, why), EXIT_TIMEOUT)

    # ---- verbs ----
    def mount(self, path, kind="", rw=None, confirm=True, timeout=45):
        line = build_line("MOUNT", path=path, kind=kind, rw=rw)
        r = self.run(line, L.Await("MOUNT", path=path, confirm=confirm), timeout)
        return self._finish_result("mount", r)

    def eject(self, target, force=False, timeout=30):
        handle = int(target) if str(target).isdigit() else 0
        path = "" if handle else target
        line = build_line("EJECT", path=path, handle=handle, force=force)
        r = self.run(line, L.Await("EJECT", path=path, handle=handle), timeout)
        return self._finish_result("eject", r)

    def media(self, timeout=15):
        try:
            r = self.run("MEDIA", L.Await("MEDIA"), timeout)
        except CtlError as e:
            if e.code != EXIT_TIMEOUT or "consumed but no matching" not in str(e):
                raise
            # The host folds a line identical to the one before it, so an unchanged MEDIA answer
            # leaves no new lines. Fall back to the last answer in the log.
            return self._finish_result("media", self._last_media(), stale=True)
        return self._finish_result("media", r)

    def _last_media(self):
        text = (self._read(self.log) or b"").decode("latin-1")
        return {"status": "ok", "media": L.replay(text)}

    def info(self, timeout=15):
        r = dict(self.run("INFO", L.Await("INFO"), timeout))
        r["hostinfo"] = {k: int(v) for k, v in re.findall(r"(\w+)=(-?\d+)", r.get("text", ""))}
        return self._finish_result("info", r)

    def fire(self, verb, timeout=15):
        """EXIT / QUIT answer nothing in the log: success is the Mac taking the line."""
        self.mark()
        line = verb.upper()
        self.send(line)
        t0 = self.clock()
        while self.clock() - t0 < timeout:
            if self._read(self.cmd) is None:
                return self._finish_result(verb.lower(), {"status": "ok"})
            self.sleep(self.poll)
        raise CtlError("timeout after %gs: %s" % (timeout, self._why_silent(line, False)), EXIT_TIMEOUT)

    def bench(self, timeout=900):
        evs = []
        r = self.run("RUNBENCH", L.Await("RUNBENCH"), timeout, collect=evs)
        text = "\n".join(e["text"] for e in evs if e["type"] == "bench")
        parsed = benchparse.parse(text)
        summ = benchparse.summarize(parsed)
        out = {"info": parsed["info"], "skipped": parsed["skipped"], "summary": summ,
               "table": benchparse.render(parsed, summ)}
        return self._finish_result("bench", dict(r, **out))

    def status(self):
        res = {"verb": "status", "ok": True, "exit": EXIT_OK, "status": "ok"}
        try:
            res["agent"] = self._guard(self.a.ping).strip()
        except CtlError:
            raise
        except Exception as e:
            raise CtlError("amiagent did not answer: %s" % e, EXIT_AMIGA)
        try:
            res["system"] = self.a.system_info()
        except Exception:
            res["system"] = {}
        data = self._read(self.log)
        res["log"] = {"path": self.log, "exists": data is not None, "bytes": len(data) if data else 0}
        res["media"] = []
        if data:
            text = data.decode("latin-1")
            lines = [l for l in text.splitlines() if l.strip()]
            res["log"]["last_line"] = lines[-1] if lines else ""
            res["media"] = L.replay(text)
        pend = self._read(self.cmd)
        res["command_file"] = {"path": self.cmd, "pending": pend.decode("latin-1").strip() if pend else ""}
        res["hint"] = ("the host has written a log: Amitosh is (or was) running" if data else
                       "no log: Amitosh not running, agent pref off, or nothing logged yet")
        return res

    @staticmethod
    def _finish_result(verb, r, **extra):
        out = {"verb": verb}
        out.update(r)
        out.update(extra)
        st = out.get("status", "ok")
        out["ok"] = st == "ok"
        out["exit"] = EXIT_OK if st == "ok" else EXIT_UNCONF if st == "unconfirmed" else EXIT_HOST
        if st == "error":
            out["error"] = {"code": out.get("code", ""), "detail": out.get("detail", ""), "path": out.get("path", "")}
        return out


# ---- output ----
def render(res):
    v = res["verb"]
    if res.get("remote"):
        return remote.render(res)
    if res.get("status") == "error":
        return "%s failed: %s (%s)" % (v, res.get("code"), res.get("detail") or "no detail")
    if v == "mount":
        s = "mount: handle=%s kind=%s %s drive=%s" % (res["handle"], res["kind"], "ro" if res["ro"] else "rw", res["drive"])
        if res["status"] == "ok" and res.get("vol"):
            return s + ' volume "%s" (vref %s) is on the Mac desktop' % (res["vol"], res["vref"])
        if res["status"] == "unconfirmed":
            return s + " - NO VOLUME APPEARED: " + res.get("detail", "")
        if res["status"] == "ejected":
            return s + " - the guest ejected it again"
        return s + " (not waiting for the volume)"
    if v == "eject":
        return "eject: handle=%s ok%s" % (res["handle"], " (forced)" if res.get("forced") else "")
    if v == "media":
        rows = res.get("media", [])
        out = ["%d image(s) mounted%s" % (len(rows), " (unchanged answer folded in the log; last known state)" if res.get("stale") else "")]
        for r in rows:
            out.append("  %-3s %-6s %-2s %-11s %-24s %s" % (r["handle"], r["kind"], "ro" if r["ro"] else "rw", r["state"],
                                                          '"%s"' % r["vol"] if r["vol"] else "-", r["path"]))
        return "\n".join(out)
    if v == "info":
        h = res["hostinfo"]
        return "host agent v%s, Amiga CPU 680%s, free Fast %s KB, Chip %s KB" % (
            h.get("ver"), h.get("cpu"), h.get("fastkb"), h.get("chipkb"))
    if v == "bench":
        return res["table"]
    if v == "status":
        out = ["amiagent: %s" % res["agent"], res["hint"],
               "log: %s (%d bytes) last: %s" % (res["log"]["path"], res["log"]["bytes"], res["log"].get("last_line", "")),
               "pending command: %s" % (res["command_file"]["pending"] or "none"),
               "mounted images (replayed from the log): %d" % len(res["media"])]
        for r in res["media"]:
            out.append("  %s %s %s %s %s" % (r["handle"], r["kind"], r["state"], r["vol"], r["path"]))
        return "\n".join(out)
    return "%s: ok" % v


def connect(args):
    if args.host:
        from amiga import Amiga
        return Amiga(args.host, port=args.port, token=args.token or os.environ.get("AMIGA_TOKEN", ""),
                     timeout=args.timeout_connect)
    root = os.environ.get("CLAUDE_PLUGIN_ROOT", os.path.expanduser("~/Development/AllAmigaTooling"))
    for d in (os.environ.get("AMIGA_FLEET_DIR", ""), os.path.join(root, "skills/amiga-fleet/scripts")):
        if d and os.path.isdir(d):
            sys.path.insert(0, d)
            break
    from fleet import connect as fc
    return fc(args.node, timeout=args.timeout_connect, ignore_claim=True)


def make_parser():
    p = argparse.ArgumentParser(prog="amitoshctl", description="Script a running Amitosh through amiagent.")
    p.add_argument("--node", default=os.environ.get("AMITOSH_NODE", "env"),
                   help="fleet node (default $AMITOSH_NODE, else 'env' = $AMIGA_HOST/$AMIGA_TOKEN)")
    p.add_argument("--host")
    p.add_argument("--port", type=int, default=7846)
    p.add_argument("--token")
    p.add_argument("--json", action="store_true")
    p.add_argument("--timeout", type=float, help="seconds to wait for the answer (default per verb)")
    p.add_argument("--timeout-connect", type=float, default=30.0)
    p.add_argument("--log", default=LOG)
    p.add_argument("--cmd", default=CMD)
    sub = p.add_subparsers(dest="verb", required=True)
    for n in ("status", "info", "media", "bench", "quit", "exit"):
        sub.add_parser(n)
    m = sub.add_parser("mount")
    m.add_argument("path")
    m.add_argument("opts", nargs="*", help="floppy|cd|hd|auto and ro|rw")
    m.add_argument("--no-confirm", action="store_true", help="return at MOUNT ok, do not wait for the volume")
    e = sub.add_parser("eject")
    e.add_argument("target", help="handle number or image path")
    e.add_argument("--force", action="store_true")
    remote.add_parsers(sub)
    return p


def dispatch(ctl, args):
    t = {"timeout": args.timeout} if args.timeout else {}
    v = args.verb
    if v in remote.VERBS:
        return remote.run(ctl, args, sys.modules[__name__])
    if v == "status":
        return ctl.status()
    if v == "info":
        return ctl.info(**t)
    if v == "media":
        return ctl.media(**t)
    if v == "bench":
        return ctl.bench(**t)
    if v in ("quit", "exit"):
        return ctl.fire(v, **t)
    if v == "eject":
        return ctl.eject(args.target, force=args.force, **t)
    kind, rw = "", None
    for o in args.opts:
        o = o.lower()
        if o in ("ro", "rw"):
            rw = o == "rw"
        elif o in ("floppy", "cd", "hd", "auto"):
            kind = o
        else:
            raise CtlError("unknown mount option %r (floppy|cd|hd|auto, ro|rw)" % o, EXIT_USAGE)
    return ctl.mount(args.path, kind, rw, confirm=not args.no_confirm, **t)


def main(argv=None, amiga=None, sleep=time.sleep, clock=time.monotonic):
    args = make_parser().parse_args(argv)
    try:
        if amiga is None:
            try:
                amiga = connect(args)
            except SystemExit:
                raise
            except Exception as e:
                raise CtlError("cannot connect: %s" % e, EXIT_AMIGA)
        res = dispatch(Ctl(amiga, args.log, args.cmd, sleep=sleep, clock=clock), args)
        code = res["exit"]
    except CtlError as e:
        res = {"verb": args.verb, "ok": False, "status": "timeout" if e.code == EXIT_TIMEOUT else "failed",
               "error": {"code": "timeout" if e.code == EXIT_TIMEOUT else "client", "detail": str(e), "path": ""},
               "exit": e.code}
        code = e.code
    except (AmigaError, AmigaUnreachable) as e:
        res = {"verb": args.verb, "ok": False, "status": "failed",
               "error": {"code": "amiga", "detail": str(e), "path": ""}, "exit": EXIT_AMIGA}
        code = EXIT_AMIGA
    if args.json:
        res.pop("table", None)
        print(json.dumps(res, indent=1, sort_keys=True))
    elif res.get("ok") or res.get("status") in ("unconfirmed", "ejected"):
        print(render(res))
    else:
        print("amitoshctl: %s" % (render(res) if res.get("status") == "error" else res.get("error", {}).get("detail")),
              file=sys.stderr)
    return code


if __name__ == "__main__":
    sys.exit(main())
