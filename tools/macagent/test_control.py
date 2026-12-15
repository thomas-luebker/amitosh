#!/usr/bin/env python3
"""Source-level checks of control.s (the tabbed Amitosh Control window): things that broke
or that other tools depend on. Needs vasm like test_build.py."""
import os
import re
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build

SRC = os.path.join(build.HERE, "control.s")


def source():
    with open(SRC, "rb") as f:
        raw = f.read()
    return raw, raw.decode("latin-1")


def routine(text, name):
    """The text of one routine: from its label to the next global label."""
    m = re.search(r"^%s:.*?(?=^[A-Za-z_][A-Za-z_0-9]*:)" % re.escape(name), text, re.S | re.M)
    assert m, name
    return m.group(0)


class ControlSourceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw, cls.text = source()
        cls.vars = {m.group(1): -int(m.group(2), 16)
                    for m in re.finditer(r"^(V_[A-Z0-9]+)\s+equ\s+-\$([0-9A-F]+)", cls.text, re.M)}

    def test_ascii_only(self):
        self.assertFalse([b for b in self.raw if b > 127], "keep the source Latin-1 safe: ASCII only")

    def test_variables_fit_below_a5(self):
        low = self.vars["V_LOW"]
        self.assertGreaterEqual(low, -build.BELOW_A5)
        self.assertEqual(low % 2, 0)
        for name, off in self.vars.items():
            self.assertEqual(off % 2, 0, name)
            self.assertGreaterEqual(off, low, name)

    def test_variables_do_not_overlap(self):
        sizes = {"V_EV": 16, "V_PB": 80, "V_REPS": 64, "V_RING": 800, "V_TMP": 256, "V_CMD": 256,
                 "V_LASTC": 48, "V_SKIPR": 24, "V_RATE": 132, "V_SCR": 8, "V_BND": 8, "V_TR": 8,
                 "V_CLIPR": 8, "V_R1": 8, "V_R2": 8, "V_TAIL": 800, "V_LOGP": 96, "V_CMDP": 96}
        long_vars = ("V_WIN V_HOST V_RGN V_T0 V_H0 V_BUFA V_BUFB V_BSZ V_TK V_US V_HVER V_HCPU V_HFAST "
                     "V_HCHIP V_SINK V_FOK V_FBUF V_RES V_RESLEN V_RUN V_PHI V_FPU V_MNT V_MSUM V_MLAST "
                     "V_NPOLL V_NCMD V_LPOLL V_SLEEP V_BT0 V_BTOT V_RW V_PT V_ALAST V_TAILOFS V_TAILSEQ V_MCLKT").split()
        spans = []
        for name, off in self.vars.items():
            if name in ("V_LOW", "V_HIGH"):
                continue
            n = sizes.get(name, 4 if name in long_vars else 2)
            spans.append((off, off + n, name))
        spans.sort()
        for (a0, a1, an), (b0, b1, bn) in zip(spans, spans[1:]):
            self.assertLessEqual(a1, b0, "%s overlaps %s" % (an, bn))

    def test_benchmark_log_format_unchanged(self):
        for s in ("'BENCH '", "' reps='", "' ticks='", "' us='", "' size='", "' skipped reason='",
                  "'BENCH run='", "'BENCH info bufsz='", "' host='", "' fpu='", "' runs='",
                  "'BENCH hostinfo ver='", "' cpu='", "' fastkb='", "' chipkb='",
                  "'BENCH hostcounters frames='", "' idle='", "' irqs='", "'BENCH done'",
                  "'BENCH fileerr '", "' err='", "'nofpu'", "'nomem'", "'nofile'", "'ioerror'"):
            self.assertIn("PS\t<%s>" % s, self.text, s)
        for name in ("alu", "fpu", "memcpy", "memset", "read", "rect", "copybits", "scroll", "text",
                     "fwrite", "fread"):
            self.assertIn("PS\t<'%s'>" % name, self.text)

    def test_host_commands(self):
        for c in ("QUIT", "EXIT", "RUNBENCH", "INFO"):
            self.assertIn("dc.b\t'%s',0" % c, self.text)

    def test_commands_are_polled_between_phases(self):
        run = routine(self.text, "bench_run")
        self.assertIn("bsr\tbench_pump", run)
        pump = routine(self.text, "bench_pump")
        self.assertIn("bsr\tpoll_host", pump)         # QUIT / EXIT / MOUNT / EJECT / MEDIA (host side)
        self.assertIn("bsr\tget_event", pump)         # update events, clicks
        # a run that is already going must not start another one from an event or a command
        self.assertRegex(routine(self.text, "bench_start"), r"tst\.w\s+V_RUNNING\(a5\)")

    def test_window_is_repainted_after_the_graphics_phases(self):
        phase = routine(self.text, "run_phase")
        self.assertIn("bsr\tredraw_window", phase)
        self.assertNotIn("redraw_all", self.text)
        self.assertIn("bsr\tredraw_window", routine(self.text, "bench_run"))
        self.assertIn("bsr\tredraw_window", routine(self.text, "get_event"))   # update events

    def test_known_fixes_kept(self):
        self.assertRegex(self.text, r"move\.l\s+\$8A4\.w,d0")                    # window rect from MainDevice
        ds = routine(self.text, "draw_pstr")
        self.assertIn("move.l\ta0,a2", ds)                                       # a2, not a0, across traps
        self.assertNotIn("a0", ds.split("_MoveTo", 1)[1])                       # nothing reads a0 after a trap
        self.assertIn("pea\t-4(a5)\n\tdc.w\t_InitGraf", self.text)
        self.assertIn("pea\tpat_dim(pc)", self.text)                             # own dim pattern

    def test_tabs_and_buttons(self):
        views = routine(self.text, "views")
        self.assertEqual(views.count("dc.w\ttab_"), 4)
        names = routine(self.text, "tabnames")
        self.assertEqual(names.count("dc.w\ts_tab"), 4)
        for n in ("Info", "Benchmark", "Mount", "Agent"):
            self.assertIn("PS\t<'%s'>" % n, self.text)
        ids = [int(m.group(1)) for m in re.finditer(r"^\s*(?:bt_\w+:)?\s*BTN\s+[^,]+,[^,]+,[^,]+,[^,]+,[^,]+,(\d+),\d", self.text, re.M)]
        self.assertTrue(ids)
        self.assertEqual(sorted(set(ids)), list(range(15)))
        for label in ("bt_info", "bt_bench", "bt_mount", "bt_agent"):
            self.assertIn("%s:" % label, self.text)
        # Run benchmark, Mount, Eject, Refresh, Mount R/W exist
        for n in ("Run benchmark", "Mount", "Mount R/W", "Eject", "Refresh"):
            self.assertIn("PS\t<'%s'>" % n, self.text)
        keys = routine(self.text, "get_event")
        for k in ("'i'", "'b'", "'m'", "'a'", "'q'", "'s'"):
            self.assertIn(k, keys)

    def test_send_report(self):
        # Info tab button 14 and key s call host function 21 (AGENT_FN_REPORT, include/agent.h)
        info = self.text.split("bt_info:", 1)[1].split("bt_bench:", 1)[0]
        self.assertIn("s_breport,14,", info)
        rep = routine(self.text, "send_report")
        self.assertRegex(rep, r"moveq\s+#21,d0")
        self.assertIn("V_HOST(a5)", rep)
        self.assertIn("PS\t<'Send report'>", self.text)

    def test_agent_tab_uses_the_host_log_tail_and_paths(self):
        tail = routine(self.text, "fetch_tail")
        self.assertRegex(tail, r"moveq\s+#12,d0")                # function 12: log tail
        self.assertRegex(tail, r"move\.l\s+#800,d1")             # 10 records of 80 bytes
        self.assertRegex(tail, r"moveq\s+#10,d2")
        self.assertRegex(tail, r"cmp\.l\s+#10,d0")               # an older host answers $FFFFFFFF: no tail
        paths = routine(self.text, "fetch_paths")
        self.assertRegex(paths, r"moveq\s+#13,d0")               # function 13: file paths
        self.assertIn("moveq\t#0,d2", paths)
        self.assertIn("moveq\t#1,d2", paths)
        self.assertGreaterEqual(self.vars["V_TAIL"] + 800, self.vars["V_LOGP"] - 0)   # no overlap with the next one down
        # the tail is refreshed every 1.5 s (90 ticks) while the tab is visible, and drives the redraw
        idle = routine(self.text, "agent_idle")
        self.assertIn("cmp.w\t#3,V_VIEW(a5)", idle)
        self.assertIn("cmp.l\t#90,d1", idle)
        self.assertIn("bsr\tfetch_tail", idle)
        self.assertIn("V_TAILSEQ(a5)", idle)
        dyn = routine(self.text, "agent_dyn")
        self.assertIn("V_TAIL(a5)", dyn)
        self.assertIn("V_RING(a5)", dyn)                          # the Mac-only ring stays as the fallback
        self.assertIn("V_LOGP(a5)", dyn)
        self.assertIn("V_CMDP(a5)", dyn)
        self.assertIn("bsr\tfetch_paths", routine(self.text, "refresh_tab"))

    def test_no_64_bit_math(self):
        # the 68060 has no 64 bit MULU.L / DIVU.L: every divu.l / mulu.l must be the 32 bit form
        for m in re.finditer(r"^\s+(mul|div)[us]l?\.l\s+([^\n;]+)", self.text, re.M):
            self.assertNotIn(":", m.group(2), m.group(0))

    def test_assembles_for_the_test_screen(self):
        self.assertGreater(len(build.assemble(defines=["TEST512"])), 4000)

    def test_code_fits_a_short_segment(self):
        self.assertLess(len(build.assemble()), 30000)       # bsr.w / pc-relative reach is 32 KB


if __name__ == "__main__":
    unittest.main()
