#!/usr/bin/env python3
"""Turn 'BENCH ...' lines from Amitosh Control into rates.

Input: the host log (RAM:Amitosh-Mac.log, lines carry a '[ sss.mmm]' prefix), the
'Amitosh Control Results.txt' file the app writes next to itself (lines end in CR), or
lines typed from a screenshot. Anything that does not contain 'BENCH' is ignored.

    benchparse.py [--json] [FILE ...]        (stdin when no file is given)

Line format (all numbers raw, the Mac does no rate maths):
    BENCH run=N
    BENCH info bufsz=4194304 host=1 fpu=0 runs=3
    BENCH <phase> reps=R ticks=T [us=U] size=S
    BENCH <phase> skipped reason=...
The suite runs several times in one launch: run 1 is discarded (caches, calibration)
and the median of the others is reported.
"""
import json
import re
import statistics
import sys

TICK_HZ = 60.15      # Mac TickCount rate; only used when the host clock (us=) is absent
MB = 1048576.0

# phase -> (kind, work per rep). kind decides the unit.
PHASES = {
    "alu": ("iter", 1),
    "fpu": ("iter", 1),          # one rep = fmul, fdiv, fadd, fsub (a dependent chain)
    "memcpy": ("bytes", None),
    "memset": ("bytes", None),
    "read": ("bytes", None),
    "rect": ("ops", 2),          # one rep = PaintRect + FillRect (200x200)
    "copybits": ("ops", 1),      # 256x128 (256x256 before 0.2.4, clipped away)
    "scroll": ("ops", 1),        # 400x300
    "text": ("ops", 1),          # one DrawString
    "fwrite": ("bytes", None),   # one rep = 4 MB in 64 KB blocks
    "fread": ("bytes", None),
}
UNITS = {"iter": "iter/s", "bytes": "MB/s", "ops": "ops/s"}
ORDER = list(PHASES)


def parse(text):
    """-> {'runs': {n: {phase: {...}}}, 'info': {...}, 'skipped': {phase: reason}}"""
    runs, info, skipped = {}, {}, {}
    run = 1
    for line in re.split(r"[\r\n]+", text):
        i = line.find("BENCH ")
        if i < 0:
            continue
        words = line[i + 6:].split()
        if not words:
            continue
        kv = dict(w.split("=", 1) for w in words[1:] if "=" in w)
        if words[0].startswith("run="):
            run = int(words[0][4:])
            runs.setdefault(run, {})
        elif words[0] == "info":
            info.update({k: int(v) for k, v in kv.items() if v.lstrip("-").isdigit()})
        elif words[0] in PHASES:
            if "skipped" in words:
                skipped[words[0]] = kv.get("reason", "")
            elif "reps" in kv and "ticks" in kv:
                d = {k: int(v) for k, v in kv.items() if v.lstrip("-").isdigit()}
                runs.setdefault(run, {})[words[0]] = d
        elif words[0] in ("hostinfo", "hostcounters"):
            info[words[0]] = {k: int(v) for k, v in kv.items() if v.isdigit()}
    return {"runs": runs, "info": info, "skipped": skipped}


def seconds(d):
    if d.get("us"):
        return d["us"] / 1e6
    return d["ticks"] / TICK_HZ if d["ticks"] else 0.0


def rate(phase, d, bufsz=0):
    kind, per = PHASES[phase]
    sec = seconds(d)
    if sec <= 0:
        return None
    if kind == "bytes":
        size = d.get("size") or bufsz
        return d["reps"] * size / MB / sec
    return d["reps"] * per / sec


def summarize(parsed):
    runs = parsed["runs"]
    bufsz = parsed["info"].get("bufsz", 0)
    keep = [n for n in sorted(runs) if n != min(runs)] if len(runs) > 1 else list(runs)
    out = {}
    for ph in ORDER:
        vals = [r for n in keep if ph in runs[n] for r in [rate(ph, runs[n][ph], bufsz)] if r is not None]
        if vals:
            out[ph] = {"median": statistics.median(vals), "unit": UNITS[PHASES[ph][0]],
                       "runs": len(vals), "min": min(vals), "max": max(vals),
                       "clock": "host" if all(runs[n][ph].get("us") for n in keep if ph in runs[n]) else "ticks"}
    return out


def render(parsed, summary):
    lines = []
    if len(parsed["runs"]) > 1:
        lines.append("%d runs, run %d discarded, median of the rest" % (len(parsed["runs"]), min(parsed["runs"])))
    else:
        lines.append("single run (no run-to-run median)")
    if parsed["info"].get("bufsz"):
        lines.append("buffer size per phase: %d KB" % (parsed["info"]["bufsz"] // 1024))
    lines.append("%-10s %14s %-7s %5s %s" % ("phase", "median", "unit", "runs", "clock"))
    for ph, s in summary.items():
        lines.append("%-10s %14.1f %-7s %5d %s" % (ph, s["median"], s["unit"], s["runs"], s["clock"]))
    for ph, why in parsed["skipped"].items():
        lines.append("%-10s skipped (%s)" % (ph, why))
    return "\n".join(lines)


def main(argv):
    as_json = "--json" in argv
    files = [a for a in argv if not a.startswith("--")]
    text = ""
    if files:
        for f in files:
            with open(f, encoding="latin-1") as fh:
                text += fh.read() + "\n"
    else:
        text = sys.stdin.read()
    parsed = parse(text)
    summary = summarize(parsed)
    print(json.dumps({"info": parsed["info"], "skipped": parsed["skipped"], "summary": summary}, indent=1)
          if as_json else render(parsed, summary))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
