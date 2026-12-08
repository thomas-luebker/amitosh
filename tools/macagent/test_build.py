#!/usr/bin/env python3
"""Host-side check of build.py: parse the generated resource fork back."""
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build


def parse_fork(fork):
    data_off, map_off, data_len, map_len = struct.unpack(">IIII", fork[:16])
    assert data_off + data_len == map_off, "data area must end where the map starts"
    assert map_off + map_len == len(fork), "map must end the fork"
    assert fork[map_off:map_off + 16] == fork[:16], "map starts with a copy of the header"
    type_list_off, name_list_off = struct.unpack(">HH", fork[map_off + 24:map_off + 28])
    assert type_list_off == 28
    tl = map_off + type_list_off
    ntypes = struct.unpack(">H", fork[tl:tl + 2])[0] + 1
    res = {}
    for i in range(ntypes):
        t, n, ref_off = struct.unpack(">4sHH", fork[tl + 2 + 8 * i:tl + 10 + 8 * i])
        for j in range(n + 1):
            r = tl + ref_off + 12 * j
            rid, name, ao = struct.unpack(">hHI", fork[r:r + 8])
            attrs, off = ao >> 24, ao & 0xFFFFFF
            ln = struct.unpack(">I", fork[data_off + off:data_off + off + 4])[0]
            body = fork[data_off + off + 4:data_off + off + 4 + ln]
            res[(t, rid)] = (attrs, body)
    return res


class BuildTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fork, cls.finf = build.build_files()
        cls.res = parse_fork(cls.fork)

    def test_resources_present(self):
        self.assertEqual(set(self.res), {(b"CODE", 0), (b"CODE", 1), (b"SIZE", -1), (b"vers", 1),
                                         (b"AMAG", 0), (b"BNDL", 128), (b"FREF", 128),
                                         (b"ICN#", 128), (b"icl4", 128), (b"icl8", 128),
                                         (b"ics#", 128), (b"ics4", 128), (b"ics8", 128)})

    def test_code0(self):
        above, below, jtlen, jtoff = struct.unpack(">IIII", self.res[(b"CODE", 0)][1][:16])
        self.assertEqual((above, jtlen, jtoff), (40, 8, 32))
        self.assertGreaterEqual(below, 206 + 0xE30 - 206)      # QuickDraw globals + our variables
        off, mv, seg, trap = struct.unpack(">HHHH", self.res[(b"CODE", 0)][1][16:24])
        self.assertEqual((off, mv, seg, trap), (4, 0x3F3C, 1, 0xA9F0))

    def test_code1(self):
        code = self.res[(b"CODE", 1)][1]
        self.assertEqual(struct.unpack(">HH", code[:4]), (0, 1))
        self.assertGreater(len(code), 2000)
        self.assertEqual(code[4:8], bytes.fromhex("486dfffc"))   # pea -4(a5) ; InitGraf
        self.assertIn(bytes.fromhex("7139"), code)               # host opcode present

    def test_size(self):
        flags, pref, mn = struct.unpack(">HII", self.res[(b"SIZE", -1)][1])
        self.assertGreaterEqual(pref, mn)
        self.assertEqual(flags & 0x0080, 0x0080)

    def test_finf(self):
        self.assertEqual(len(self.finf), 16)
        self.assertEqual(self.finf[:8], b"APPLAMAG")
        flags = struct.unpack(">H", self.finf[8:10])[0]
        self.assertEqual(flags & 0x2000, 0x2000)       # kHasBundle
        self.assertEqual(flags & 0x0100, 0x0100)       # kHasBeenInited

    def test_install(self):
        with tempfile.TemporaryDirectory() as d:
            build.install(d)
            self.assertEqual(os.path.getsize(os.path.join(d, build.APP_NAME)), 0)
            self.assertEqual(len(open(os.path.join(d, ".finf", build.APP_NAME), "rb").read()), 16)
            self.assertEqual(parse_fork(open(os.path.join(d, ".rsrc", build.APP_NAME), "rb").read()).keys(),
                             self.res.keys())


if __name__ == "__main__":
    unittest.main()
