#!/usr/bin/env python3
"""Host tests for amitoshlog (parser) and amitoshctl (client against a fake agent + host)."""
import io
import json
import os
import sys
import unittest
from contextlib import redirect_stdout, redirect_stderr

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import amitoshlog as L
import amitoshctl as C
import fakeagent as F

ISO = "Share:Mac/Disc 4.iso"
LOGTEXT = """[    1.250] RESULT MOUNT ok handle=3 kind=cd ro=1 mac=drive 9 path=Share:Mac/Disc 4.iso
[    2.500] RESULT MOUNTED handle=3 vol="Mac Software" vref=-5 drive=9
[    3.000] RESULT MOUNT unconfirmed handle=4 mac=drive 10 (no volume appeared after 20 s: not an HFS volume)
[    3.100] RESULT MOUNT error busy (the Mac says the volume is in use) path=Work:a b.hfv
[    3.200] RESULT MOUNT error arg (missing path)
[    3.300] RESULT MEDIA count=2
[    3.301] RESULT MEDIA handle=3 kind=cd ro=1 state=mounted mac=drive 9 vref=-5 vol="Mac Software" path=Share:Mac/Disc 4.iso
[    3.302] RESULT MEDIA handle=4 kind=hd ro=0 state=pending mac=pending path=Work:x.hfv
[    4.000] RESULT EJECT ok handle=3 forced=1
[    4.100] RESULT EJECT error nohandle (no such media (see MEDIA))
[    4.200] RESULT EJECTED handle=4 by=guest path=Work:x.hfv
    (previous line repeated 3 times)
[    5.000] BENCH done
[    5.001] MACERR diskEvent -1
"""


class ParserTest(unittest.TestCase):
    def setUp(self):
        self.ev = L.parse_text(LOGTEXT)

    def test_mount_forms(self):
        e = self.ev
        self.assertEqual(e[0], dict(e[0], type="mount_ok", handle=3, kind="cd", ro=True, drive=9, path=ISO, ts=1.25))
        self.assertEqual((e[1]["type"], e[1]["vol"], e[1]["vref"], e[1]["drive"]), ("mounted", "Mac Software", -5, 9))
        self.assertEqual((e[2]["type"], e[2]["handle"], e[2]["drive"]), ("mount_unconfirmed", 4, 10))
        self.assertIn("not an HFS", e[2]["detail"])

    def test_errors(self):
        e = self.ev
        self.assertEqual((e[3]["verb"], e[3]["code"], e[3]["path"]), ("MOUNT", "busy", "Work:a b.hfv"))
        self.assertIn("in use", e[3]["detail"])
        self.assertEqual((e[4]["code"], e[4]["detail"], e[4]["path"]), ("arg", "missing path", ""))
        self.assertEqual((e[9]["verb"], e[9]["code"], e[9]["path"]), ("EJECT", "nohandle", ""))
        self.assertEqual(e[9]["detail"], "no such media (see MEDIA)")

    def test_media_eject_repeat(self):
        e = self.ev
        self.assertEqual(e[5], dict(e[5], type="media_head", count=2))
        self.assertEqual((e[6]["state"], e[6]["vol"], e[6]["vref"]), ("mounted", "Mac Software", -5))
        self.assertEqual((e[7]["state"], e[7]["drive"], e[7]["vref"], e[7]["ro"], e[7]["path"]), ("pending", 0, None, False, "Work:x.hfv"))
        self.assertEqual((e[8]["type"], e[8]["handle"], e[8]["forced"]), ("eject_ok", 3, True))
        self.assertEqual((e[10]["type"], e[10]["by"]), ("ejected", "guest"))
        self.assertEqual((e[11]["type"], e[11]["count"]), ("repeat", 3))
        self.assertEqual(e[12]["type"], "bench")
        self.assertEqual(len(e), 13)        # MACERR line is not a RESULT: ignored

    def test_replay(self):
        self.assertEqual(L.replay(LOGTEXT), [])
        rows = L.replay("\n".join(LOGTEXT.splitlines()[:2]))
        self.assertEqual([(r["handle"], r["state"], r["vol"]) for r in rows], [(3, "mounted", "Mac Software")])

    def test_await_mount_confirm(self):
        aw = L.Await("MOUNT", path=ISO)
        aw.feed(self.ev[0])
        self.assertFalse(aw.done)
        aw.feed(self.ev[1])
        self.assertTrue(aw.done)
        self.assertEqual((aw.result["status"], aw.result["vol"]), ("ok", "Mac Software"))

    def test_await_ignores_foreign_path(self):
        aw = L.Await("MOUNT", path="Other:x.iso")
        for e in self.ev[:2]:
            aw.feed(e)
        self.assertFalse(aw.done)
        aw.feed(L.parse_line("RESULT MOUNT error notfound (cannot open) path=Other:x.iso"))
        self.assertEqual(aw.result["code"], "notfound")

    def test_await_media_empty_and_unconfirmed(self):
        aw = L.Await("MEDIA")
        aw.feed(L.parse_line("[ 1.000] RESULT MEDIA count=0"))
        self.assertTrue(aw.done)
        self.assertEqual(aw.result["media"], [])
        aw = L.Await("MOUNT", path="x")
        aw.feed(L.parse_line("RESULT MOUNT ok handle=4 kind=hd ro=1 mac=pending path=x"))
        aw.feed(self.ev[2])
        self.assertEqual(aw.result["status"], "unconfirmed")


def rig(**kw):
    host = F.FakeHost(existing=[ISO, "Work:a b.hfv"], **kw)
    am = F.FakeAmiga(host)
    return am, host, C.Ctl(am, sleep=am.sleep, clock=am.clock, poll=0.5)


class ClientTest(unittest.TestCase):
    def test_mount_and_media_and_eject(self):
        am, host, ctl = rig()
        r = ctl.mount(ISO)
        self.assertEqual((r["status"], r["handle"], r["vol"], r["exit"]), ("ok", 1, "Disc 4", 0))
        m = ctl.media()
        self.assertEqual([(x["handle"], x["state"]) for x in m["media"]], [(1, "mounted")])
        e = ctl.eject("1")
        self.assertEqual((e["status"], e["handle"]), ("ok", 1))
        self.assertEqual(ctl.media()["media"], [])

    def test_no_confirm_returns_at_ok(self):
        am, host, ctl = rig()
        r = ctl.mount(ISO, confirm=False)
        self.assertEqual(r["status"], "ok")
        self.assertEqual(r["vol"], "")

    def test_mount_unconfirmed_exit5(self):
        am, host, ctl = rig(no_volume=True)
        r = ctl.mount("Work:a b.hfv", "hd", rw=True)
        self.assertEqual((r["status"], r["exit"], r["ro"]), ("unconfirmed", 5, False))

    def test_error_results(self):
        am, host, ctl = rig()
        r = ctl.mount("Nowhere:x.iso")
        self.assertEqual((r["status"], r["error"]["code"], r["exit"]), ("error", "notfound", 1))
        ctl.mount(ISO)
        r = ctl.mount(ISO)
        self.assertEqual(r["error"]["code"], "already")
        r = ctl.eject("99")
        self.assertEqual(r["error"]["code"], "nohandle")
        r = ctl.eject(ISO, force=True)
        self.assertEqual(r["status"], "ok")
        self.assertTrue(r["forced"])

    def test_command_lines(self):
        self.assertEqual(C.build_line("MOUNT", path="a b:c.iso", kind="cd", rw=False), 'MOUNT "a b:c.iso" cd ro')
        self.assertEqual(C.build_line("MOUNT", path="Work:x.hfv"), "MOUNT Work:x.hfv")
        self.assertEqual(C.build_line("EJECT", handle=3, force=True), "EJECT 3 force")
        self.assertEqual(C.build_line("EJECT", path="12"), 'EJECT "12"')
        with self.assertRaises(C.CtlError):
            C.q('bad"name')

    def test_send_atomic_and_append(self):
        am, host, ctl = rig(mac_polling=False)
        ctl.send("MEDIA")
        self.assertEqual(am.files[C.CMD], b"MEDIA\n")
        self.assertNotIn(C.TMP, am.files)
        self.assertTrue(am.calls[-1].startswith("Rename"))
        ctl.send("INFO")
        self.assertEqual(am.files[C.CMD], b"MEDIA\nINFO\n")
        self.assertNotIn(C.TMP, am.files)
        am.files[C.CMD] = b"MEDIA"                      # no trailing newline
        ctl.send("INFO")
        self.assertEqual(am.files[C.CMD], b"MEDIA\nINFO\n")

    def test_mac_not_polling(self):
        am, host, ctl = rig(mac_polling=False)
        with self.assertRaises(C.CtlError) as cm:
            ctl.mount(ISO, timeout=5)
        self.assertEqual(cm.exception.code, C.EXIT_TIMEOUT)
        self.assertIn("not polling", str(cm.exception))
        self.assertNotIn(C.CMD, am.files)               # the stale line was withdrawn

    def test_host_agent_off(self):
        am, host, ctl = rig(agent_on=False)
        with self.assertRaises(C.CtlError) as cm:
            ctl.mount(ISO, timeout=3)
        self.assertEqual(cm.exception.code, C.EXIT_TIMEOUT)
        self.assertIn("host agent is off", str(cm.exception))

    def test_log_recreated_mid_wait(self):
        am, host, ctl = rig(confirm_after=1)
        ctl.media()
        am.files[C.LOG] = am.files[C.LOG] + b"x" * 0
        host.restart(am)                                 # new Amitosh run: log shorter than our offset
        ctl.mark = lambda: setattr(ctl, "off", 10 ** 6)  # pretend the old log was long
        r = ctl.media()
        self.assertEqual(r["status"], "ok")

    def test_identical_media_answer_is_folded(self):
        am, host, ctl = rig()
        ctl.media()
        r = ctl.media()                                   # second "count=0" is folded by the host
        self.assertTrue(r["stale"])
        self.assertEqual(r["media"], [])

    def test_info_bench_fire(self):
        am, host, ctl = rig()
        self.assertEqual(ctl.info()["hostinfo"]["cpu"], 60)
        b = ctl.bench()
        self.assertIn("alu", b["summary"])
        self.assertIn("phase", b["table"])
        self.assertEqual(ctl.fire("quit")["status"], "ok")
        am2, host2, ctl2 = rig(mac_polling=False)
        with self.assertRaises(C.CtlError):
            ctl2.fire("exit", timeout=2)

    def test_status(self):
        am, host, ctl = rig()
        ctl.mount(ISO)
        s = ctl.status()
        self.assertEqual(len(s["media"]), 1)
        self.assertTrue(s["log"]["exists"])
        self.assertEqual(s["command_file"]["pending"], "")

    def test_unreachable(self):
        class Dead(F.FakeAmiga):
            def read_file(self, p):
                raise C.AmigaUnreachable("no route")
        am = Dead(F.FakeHost())
        with self.assertRaises(C.CtlError) as cm:
            C.Ctl(am, sleep=am.sleep, clock=am.clock).mount(ISO)
        self.assertEqual(cm.exception.code, C.EXIT_AMIGA)


class CliTest(unittest.TestCase):
    def run_cli(self, argv, **kw):
        am, host, _ = rig(**kw)
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            code = C.main(argv, amiga=am, sleep=am.sleep, clock=am.clock)
        return code, out.getvalue(), err.getvalue()

    def test_json_mount(self):
        code, out, _ = self.run_cli(["--json", "mount", ISO, "cd"])
        d = json.loads(out)
        self.assertEqual((code, d["ok"], d["handle"], d["vol"], d["verb"]), (0, True, 1, "Disc 4", "mount"))

    def test_text_error_exit(self):
        code, out, err = self.run_cli(["mount", "Nowhere:x.iso"])
        self.assertEqual(code, 1)
        self.assertIn("notfound", err)

    def test_timeout_exit(self):
        code, out, err = self.run_cli(["--timeout", "2", "--json", "media"], mac_polling=False)
        d = json.loads(out)
        self.assertEqual((code, d["status"], d["error"]["code"]), (4, "timeout", "timeout"))

    def test_bad_option(self):
        code, out, err = self.run_cli(["mount", ISO, "bogus"])
        self.assertEqual(code, 2)


if __name__ == "__main__":
    unittest.main()
