#!/usr/bin/env python3
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import benchparse as bp

SAMPLE = """[    1.250] BENCH run=1
[    1.251] BENCH info bufsz=4194304 host=1 fpu=0 runs=3
[    9.000] BENCH alu reps=1048576 ticks=214 us=3567000 size=0
[   12.000] BENCH memcpy reps=64 ticks=130 us=2160000 size=4194304
[   14.000] BENCH fpu skipped reason=nofpu
[   15.000] BENCH run=2
[   19.000] BENCH alu reps=1048576 ticks=120 us=2000000 size=0
[   21.000] BENCH memcpy reps=64 ticks=121 us=2000000 size=4194304
[   22.000] BENCH run=3
[   25.000] BENCH alu reps=1048576 ticks=122 us=2100000 size=0
[   27.000] BENCH memcpy reps=64 ticks=121 us=1600000 size=4194304
"""


class ParseTest(unittest.TestCase):
    def test_median_discards_first_run(self):
        p = bp.parse(SAMPLE)
        s = bp.summarize(p)
        # runs 2 and 3: 1048576/2.0 and 1048576/2.1 -> median is their mean
        self.assertAlmostEqual(s["alu"]["median"], (1048576 / 2.0 + 1048576 / 2.1) / 2, places=3)
        self.assertEqual(s["alu"]["runs"], 2)
        self.assertEqual(s["alu"]["unit"], "iter/s")
        self.assertEqual(s["alu"]["clock"], "host")

    def test_memcpy_mb_per_s(self):
        s = bp.summarize(bp.parse(SAMPLE))
        # 64 passes x 4 MB / 2.0 s = 128 MB/s ; 64 x 4 / 1.6 = 160 -> median 144
        self.assertAlmostEqual(s["memcpy"]["median"], 144.0, places=6)

    def test_skipped(self):
        p = bp.parse(SAMPLE)
        self.assertEqual(p["skipped"], {"fpu": "nofpu"})
        self.assertNotIn("fpu", bp.summarize(p))

    def test_ticks_fallback_and_cr_lines(self):
        text = "BENCH info bufsz=1048576 host=0 fpu=0 runs=1\rBENCH read reps=40 ticks=120 size=1048576\r"
        s = bp.summarize(bp.parse(text))
        self.assertAlmostEqual(s["read"]["median"], 40 / (120 / bp.TICK_HZ), places=6)
        self.assertEqual(s["read"]["clock"], "ticks")

    def test_ops_and_garbage(self):
        text = "noise\nBENCH rect reps=1000 ticks=60 us=1000000 size=40000\nBENCH done\n"
        s = bp.summarize(bp.parse(text))
        self.assertAlmostEqual(s["rect"]["median"], 2000.0)      # two ops per rep

    def test_render(self):
        p = bp.parse(SAMPLE)
        out = bp.render(p, bp.summarize(p))
        self.assertIn("run 1 discarded", out)
        self.assertIn("memcpy", out)


if __name__ == "__main__":
    unittest.main()
