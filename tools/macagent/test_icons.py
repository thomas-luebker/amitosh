#!/usr/bin/env python3
"""Host-side check of the Finder icon: mkicons.py artwork and the BNDL/FREF/icon resources in build.py."""
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build
import mkicons
from test_build import parse_fork

LENGTHS = {b"ICN#": 256, b"icl4": 512, b"icl8": 1024, b"ics#": 64, b"ics4": 128, b"ics8": 256}


def parse_map(fork):
    """Full resource-map walk: returns a list of (type, id, attrs, data offset, name offset)."""
    data_off, map_off, data_len, map_len = struct.unpack(">IIII", fork[:16])
    tl = map_off + struct.unpack(">H", fork[map_off + 24:map_off + 26])[0]
    ntypes = struct.unpack(">H", fork[tl:tl + 2])[0] + 1
    out = []
    for i in range(ntypes):
        t, n, ref_off = struct.unpack(">4sHH", fork[tl + 2 + 8 * i:tl + 10 + 8 * i])
        for j in range(n + 1):
            r = tl + ref_off + 12 * j
            rid, name, ao = struct.unpack(">hHI", fork[r:r + 8])
            out.append((t, rid, ao >> 24, ao & 0xFFFFFF, name))
    return out, (data_off, map_off, data_len, map_len)


class IconTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fork, cls.finf = build.build_files()
        cls.res = parse_fork(cls.fork)
        cls.icons = mkicons.icon_resources()

    def body(self, t, i):
        return self.res[(t, i)][1]

    # ---- the family in the fork ------------------------------------------------
    def test_lengths(self):
        for t, n in LENGTHS.items():
            self.assertEqual(len(self.icons[t.decode("latin-1")]), n, t)
            self.assertEqual(len(self.body(t, 128)), n, t)
            self.assertEqual(self.body(t, 128), self.icons[t.decode("latin-1")], t)

    def test_signature_resource(self):
        import build
        text = b"Amitosh Control " + build.VERSION
        self.assertEqual(self.body(b"AMAG", 0), bytes([len(text)]) + text)

    def test_bndl(self):
        b = self.body(b"BNDL", 128)
        sig, ver, ntypes_m1 = struct.unpack(">4sHH", b[:8])
        self.assertEqual((sig, ver, ntypes_m1), (b"AMAG", 0, 1))
        p, seen = 8, {}
        for _ in range(ntypes_m1 + 1):
            t, n_m1 = struct.unpack(">4sH", b[p:p + 6])
            p += 6
            seen[t] = [struct.unpack(">HH", b[p + 4 * k:p + 4 * k + 4]) for k in range(n_m1 + 1)]
            p += 4 * (n_m1 + 1)
        self.assertEqual(p, len(b), "no trailing bytes")
        self.assertEqual(seen, {b"ICN#": [(0, 128)], b"FREF": [(0, 128)]})
        # every referenced resource exists
        for t, pairs in seen.items():
            for _local, rid in pairs:
                self.assertIn((t, rid), self.res)

    def test_fref(self):
        f = self.body(b"FREF", 128)
        ftype, local = struct.unpack(">4sH", f[:6])
        self.assertEqual((ftype, local), (b"APPL", 0))
        self.assertEqual(f[6:], b"\x00", "empty Pascal name")
        # the FREF local icon id is the one BNDL maps to the ICN# resource
        self.assertIn((b"ICN#", 128), self.res)
        self.assertEqual(self.finf[:4], ftype)

    def test_finder_flags(self):
        flags = struct.unpack(">H", self.finf[8:10])[0]
        self.assertEqual(flags, 0x2100)
        self.assertEqual(self.finf[4:8], b"AMAG")

    # ---- the artwork ------------------------------------------------------------
    def test_mask_is_silhouette(self):
        for size, mono in ((32, "ICN#"), (16, "ics#")):
            bits, mask = mkicons.decode_mono(self.icons[mono], size)
            sil = mkicons.silhouette(size)
            self.assertEqual([[bool(m) for m in r] for r in mask], sil, mono)
            for y in range(size):
                for x in range(size):
                    if bits[y][x]:
                        self.assertTrue(mask[y][x], "%s: black pixel outside mask at %d,%d" % (mono, x, y))
                row = [mask[y][x] for x in range(size)]
                if any(row):
                    first, last = row.index(1), size - 1 - row[::-1].index(1)
                    self.assertTrue(all(row[first:last + 1]), "%s row %d has a hole in the mask" % (mono, y))
            self.assertGreater(sum(map(sum, mask)), size * size // 2)

    def test_color_matches_art_and_palette(self):
        c8 = mkicons.clut8()
        for size, c4n, c8n in ((32, "icl4", "icl8"), (16, "ics4", "ics8")):
            art = mkicons.rows_of(size)
            rows8 = mkicons.decode_indexed(self.icons[c8n], size, c8, 8)
            rows4 = mkicons.decode_indexed(self.icons[c4n], size, mkicons.CLUT4, 4)
            for y in range(size):
                for x in range(size):
                    c = art[y][x]
                    if c == ".":
                        continue
                    self.assertEqual(rows8[y][x], mkicons.P8[c], (c8n, x, y))
                    self.assertEqual(rows4[y][x], mkicons.P4[c], (c4n, x, y))

    def test_palettes(self):
        c8 = mkicons.clut8()
        self.assertEqual((c8[0], c8[1], c8[215], c8[255]), ((255, 255, 255), (255, 255, 204), (0xEE, 0, 0), (0, 0, 0)))
        self.assertEqual(len(set(c8)), 256)
        self.assertEqual(len(set(mkicons.CLUT4)), 16)
        for rgb in mkicons.P8.values():
            self.assertIn(rgb, c8)
        for rgb in mkicons.P4.values():
            self.assertIn(rgb, mkicons.CLUT4)

    def test_art_uses_known_roles(self):
        for size in (32, 16):
            chars = {c for r in mkicons.rows_of(size) for c in r} - {"."}
            self.assertLessEqual(chars, set(mkicons.P8))
            for need in "KbSrWg":
                self.assertIn(need, chars)

    # ---- resource map -----------------------------------------------------------
    def test_map_consistency(self):
        entries, (data_off, map_off, data_len, map_len) = parse_map(self.fork)
        self.assertEqual(data_off, 256)
        ids = [(t, i) for t, i, *_ in entries]
        self.assertEqual(len(ids), len(set(ids)), "duplicate (type, id)")
        self.assertEqual(set(ids), set(self.res))
        # each data block is length-prefixed, contiguous, in map order, and fills the data area
        offs = sorted(e[3] for e in entries)
        self.assertEqual(len(offs), len(set(offs)))
        pos = 0
        for e in sorted(entries, key=lambda e: e[3]):
            self.assertEqual(e[3], pos)
            pos += 4 + len(self.res[(e[0], e[1])][1])
        self.assertEqual(pos, data_len)
        # types are grouped and counted correctly
        types = []
        for t, *_ in entries:
            if t not in types:
                types.append(t)
        self.assertEqual(len(types), 12)         # CODE SIZE vers AMAG BNDL FREF + six icon types
        for t in types:
            self.assertEqual(sum(1 for e in entries if e[0] == t), sum(1 for k in self.res if k[0] == t))
        for t, i, attrs, *_ in entries:
            self.assertEqual(attrs & 0x01, 0)
            self.assertEqual(attrs & 0xC0, 0, "no system-heap/locked bits for %r %d" % (t, i))
        self.assertEqual(self.res[(b"CODE", 1)][0], 0x20)
        # name list offset is the end of the map (no names)
        nl = struct.unpack(">H", self.fork[map_off + 26:map_off + 28])[0]
        self.assertEqual(nl, map_len, "name list offset = end of map")


if __name__ == "__main__":
    unittest.main()
