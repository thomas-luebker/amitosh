#!/usr/bin/env python3
"""Host tests of the remote control verbs of amitoshctl against a fake Amiga."""
import io
import json
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import amitoshctl as C
import fakeagent as F
import remote as R


class Host:
    """Takes the host command file like hostctl_amiga.cpp and answers with a reply file."""

    def __init__(self, answers=None, running=True, answer=True):
        self.answers, self.running, self.answer = answers or {}, running, answer
        self.lines = []

    def poll(self, am):
        data = am.files.pop(R.HOSTCMD, None) if self.running else None
        if data is None:
            return
        for line in data.rstrip(b"\n").split(b"\n"):
            self.lines.append(line)
            ident, verb = line.split(b" ")[:2]
            if self.answer:
                am.files["%s.%s" % (R.REPLY, ident.decode())] = self.answers.get(verb.decode(), b"OK\n")


def run(argv, host):
    am = F.FakeAmiga(host)
    out, err = io.StringIO(), io.StringIO()
    with redirect_stdout(out), redirect_stderr(err):
        code = C.main(argv, amiga=am, sleep=am.sleep, clock=am.clock)
    return code, out.getvalue(), err.getvalue(), am


class RemoteTest(unittest.TestCase):
    def sent(self, argv):
        h = Host()
        code = run(argv, h)[0]
        self.assertEqual(code, 0)
        return h.lines[0].split(b" ", 1)[1]

    def test_request_lines(self):
        self.assertEqual(self.sent(["click", "10", "20"]), b"CLICK 10 20")
        self.assertEqual(self.sent(["click", "10", "20", "0", "2"]), b"CLICK 10 20 0 2")
        self.assertEqual(self.sent(["menu", "File", "New Folder"]), b'MENU File "New Folder"')
        self.assertEqual(self.sent(["text", ""]), b'TEXT ""')
        self.assertEqual(self.sent(["shot"]), b"SHOT RAM:Amitosh-Shot.png")
        # Mac names go as Mac Roman, Amiga names as Latin-1
        self.assertEqual(self.sent(["get", "HD:Grüße", "Work:Grüße"]),
                         b"GET HD:Gr\x9f\xa7e Work:Gr\xfc\xdfe")
        self.assertEqual(self.sent(["put", "RAM:a b", "HD:a b", "--force"]), b'PUT "RAM:a b" "HD:a b" force')

    def test_bad_arguments(self):
        code, _, err, _ = run(["launch", 'HD:a"b'], Host())
        self.assertEqual(code, C.EXIT_USAGE)
        self.assertIn("double quote", err)

    def test_columns_json(self):
        h = Host({"PS": b"OK\nFinder\tFNDR\tMACS\t2048\t512\t1\n"})
        code, out, _, am = run(["--json", "ps"], h)
        res = json.loads(out)
        self.assertEqual((code, res["rows"][0]["name"], res["rows"][0]["front"]), (0, "Finder", "1"))
        self.assertFalse([f for f in am.files if f.startswith(R.REPLY)])      # reply removed

    def test_errors(self):
        h = Host({"SHOT": b"ERR remote_off remote control is off: set the pref\n"})
        code, out, _, _ = run(["--json", "shot"], h)
        self.assertEqual((code, json.loads(out)["error"]["code"]), (C.EXIT_HOST, "remote_off"))
        h = Host({"PS": b"ERR timeout AmitoshAgent did not finish the request\n"})
        self.assertEqual(run(["ps"], h)[0], C.EXIT_TIMEOUT)

    def test_timeouts(self):
        code, _, err, am = run(["rstatus"], Host(running=False))
        self.assertEqual(code, C.EXIT_TIMEOUT)
        self.assertIn("not taken", err)
        self.assertNotIn(R.HOSTCMD, am.files)
        code, _, err, _ = run(["--timeout", "3", "rstatus"], Host(answer=False))
        self.assertEqual(code, C.EXIT_TIMEOUT)
        self.assertIn("no reply", err)

    def test_ui(self):
        h = Host({"UI": b"OK synced=1 windows=1 menus=1\nAPP\tFinder\nW\t0\t1\t2\t3\t4\t1\t1\t8\tHD\n"
                        b"M\t0\t1\t10\t1\t?\nI\t0\t1\t1\t-\tAbout\n"})
        res = json.loads(run(["--json", "ui"], h)[1])
        self.assertEqual(res["fields"]["synced"], "1")
        self.assertEqual(res["ui"]["windows"][0]["title"], "HD")
        self.assertEqual(res["ui"]["menus"][0], {"title": "Apple", "enabled": True,
                                                 "items": [{"text": "About", "enabled": True, "key": ""}]})

    def test_diag_download(self):
        h = Host({"DIAG": b"OK\nscreenshot.png\twidth=640\n../evil\tx\ninfo.txt\tok\n"})
        am = F.FakeAmiga(h)
        am.files["RAM:Amitosh-Diag/screenshot.png"] = b"png"
        am.files["RAM:Amitosh-Diag/info.txt"] = b"mac_started=1\n"
        with tempfile.TemporaryDirectory() as t, redirect_stdout(io.StringIO()):
            code = C.main(["diag", "--out", t], amiga=am, sleep=am.sleep, clock=am.clock)
            self.assertEqual(code, 0)
            self.assertEqual(sorted(os.listdir(t)), ["info.txt", "screenshot.png"])


if __name__ == "__main__":
    unittest.main()
