#!/usr/bin/env python3
"""Checks of the Mac C code build (macbuild.py): the hunk converter, the loader, the
AmitoshAgent resource fork, and no instructions the 68060 does not have."""
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import macbuild
import test_build

OBJDUMP = os.path.join(macbuild.TOOLCHAIN, "bin/m68k-amigaos-objdump")
LOADER_APP = 4          # segment header


def split(code, app):
    """loader, image, relocation offsets"""
    body = code[LOADER_APP:] if app else code
    start = body.index(bytes.fromhex("4ef9"), 0x30)    # the image begins with a jmp
    length = struct.unpack(">I", body[start - 4:start])[0]
    image = body[start:start + length]
    table = body[start + length:]
    n = struct.unpack(">I", table[:4])[0]
    return body[:start], image, struct.unpack(">%dI" % n, table[4:4 + 4 * n])


class MacBuildTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fork, cls.finf = macbuild.agent_files()
        cls.res = test_build.parse_fork(cls.fork)
        cls.blob = macbuild.control_blob()

    def test_hunk_relocation(self):
        # two hunks; the long in hunk 0 points 4 bytes into hunk 1
        lf = struct.pack(">IIIII II", 0x3F3, 0, 2, 0, 1, 2, 2)[:28]
        lf += struct.pack(">II II", 0x3E9, 2, 4, 0x11111111)
        lf += struct.pack(">IIIII", 0x3EC, 1, 1, 0, 0) + struct.pack(">I", 0x3F2)
        lf += struct.pack(">II II I", 0x3EA, 2, 7, 8, 0x3F2)
        image, offsets = macbuild.parse_hunks(lf)
        self.assertEqual(offsets, [0])
        self.assertEqual(struct.unpack(">4I", image), (8 + 4, 0x11111111, 7, 8))

    def test_loaders(self):
        for code, app in ((self.res[(b"CODE", 1)][1], True), (self.blob, False)):
            loader, image, offsets = split(code, app)
            self.assertTrue(offsets)
            for off in offsets:
                self.assertLess(off, len(image) - 3)
                self.assertEqual(off % 2, 0)
                self.assertLess(struct.unpack(">I", image[off:off + 4])[0], len(image) + 0x8000)
            self.assertIn(bytes.fromhex("a198"), loader)            # cache flush
            self.assertEqual(image[:2], bytes.fromhex("4ef9"))      # jmp to the entry function

    def test_agent_resources(self):
        flags, pref, minimum = struct.unpack(">HII", self.res[(b"SIZE", -1)][1])
        self.assertTrue(flags & 0x0400, "faceless background application")
        self.assertTrue(flags & 0x0040, "must receive the quit Apple event at shutdown")
        self.assertGreaterEqual(pref, minimum)
        self.assertTrue(self.res[(b"CODE", 1)][0] & 0x10, "CODE 1 locked: it relocates itself")
        self.assertEqual(self.finf[:8], b"APPLAMRA")

    def test_no_64_bit_math(self):
        with tempfile.TemporaryDirectory() as t:
            for code in (self.res[(b"CODE", 1)][1], self.blob):
                path = os.path.join(t, "c.bin")
                with open(path, "wb") as f:
                    f.write(code)
                dis = subprocess.run([OBJDUMP, "-D", "-b", "binary", "-m", "m68k:68020", path],
                                     check=True, capture_output=True, text=True).stdout
                self.assertFalse(re.findall(r"(?:mul|div)[su]l? [^\n]*%?d\d:%?d\d", dis))

    def test_control_startup_runs_no_c_code(self):
        with open(os.path.join(macbuild.HERE, "control.s"), encoding="latin-1") as f:
            text = f.read()
        startup = text[text.index("\nmain:"):text.index("\nhost_hello:")]
        query = text[text.index("\nremote_query:"):text.index("\nsetup_call:")]
        self.assertNotIn("setup_call", startup + query)

    def test_control_obeys_the_quit_event(self):
        import build
        self.assertTrue(build.SIZE_FLAGS & 0x0040)
        with open(os.path.join(macbuild.HERE, "control.s"), encoding="latin-1") as f:
            self.assertIn("cmp.l\t#'quit',V_EV+10(a5)", f.read())

    def test_control_does_not_carry_the_agent(self):
        import build
        fork, _ = build.build_files()
        self.assertNotIn(b"AmitoshAgent " + build.VERSION, fork)


if __name__ == "__main__":
    unittest.main()
