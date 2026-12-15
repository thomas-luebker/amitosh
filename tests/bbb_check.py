#!/usr/bin/env python3
"""bbb_check.py - guard against bebbo's peephole pass "e" losing a zero extension.

bebbo's amiga-gcc 6.5 runs its own optimiser after GCC's (-fbbb=, default
abcefhilmnprsz0). Its pass "e" (dead assignments + redundant loads) removed the
"clr.l d0" in front of a 16-bit load in the 68020 build of set_gamma_table() although
"moveq #-50,d0" had just been put there: the size of the gamma table became -65268 and
the memcpy (CopyMem) behind it overwrote all of memory. Mac OS 7.5.5 hung in the video
driver's SetGamma call (docs/BACKLOG.md, 68020 boot hang). The Makefile leaves "e" out.

This check compiles tests/bbb_repro.cpp (the same shape) with the Makefile's compiler and
flags for 68020, 68040 and 68060 and fails if a move.w/move.b into a data register is
then used as a long while the last write of that register before it, in the same
straight-line code, was a moveq with a negative value. As a self-test the 68020 build
is also made with -fbbb=+ (the toolchain default), which must show the fault; if it
does not, the toolchain has changed and this is reported (not failed).

Usage: bbb_check.py CXX [flags...]   (the Makefile passes $(CXX) $(OPT) $(BBB))
Skipped when the cross compiler is not installed.
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, 'bbb_repro.cpp')


def split_args(a):
    out, depth, cur = [], 0, ''
    for ch in a:
        if ch in '([':
            depth += 1
        elif ch in ')]':
            depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def parse(text):
    lines = []
    for raw in text.splitlines():
        s = raw.rstrip()
        if re.match(r'^[\w.$]+:', s):
            lines.append(('LABEL', s.split(':')[0]))
            continue
        m = re.match(r'\s+([a-z][\w.]*)\s*(.*)', s)
        if m and not m.group(1).startswith('.'):
            lines.append((m.group(1), m.group(2)))
    return lines


def writes(mn, args, reg):
    a = split_args(args)
    if mn in ('jsr', 'jbsr', 'bsr'):
        return reg in ('d0', 'd1')
    if mn.startswith(('cmp', 'tst', 'btst', 'pea', 'link', 'unlk', 'rts')) or re.match(r'j[a-z]+$', mn):
        return False
    return bool(a) and a[-1] == reg


def long_use(mn, args, reg):
    a = split_args(args)
    if re.search(r'\b' + reg + r'\.l\b', args):
        return True
    if mn.endswith('.l') or mn in ('lea', 'movea.l', 'move.l'):
        return reg in a[:-1] or (mn.endswith('.l') and not mn.startswith('move') and reg in a)
    return False


def faults(asm):
    """(load, previous write) pairs where a sign-extended moveq leaks into a long use."""
    L = parse(asm)
    found = []
    for i, (mn, args) in enumerate(L):
        if mn not in ('move.w', 'move.b'):
            continue
        a = split_args(args)
        if len(a) != 2 or not re.match(r'd\d$', a[1]) or a[1] in a[0]:
            continue
        reg = a[1]
        used = False
        for mn2, args2 in L[i + 1:i + 20]:
            if mn2 == 'LABEL':
                break
            if long_use(mn2, args2, reg):
                used = True
                break
            if writes(mn2, args2, reg):
                break
        if not used:
            continue
        for mn2, args2 in reversed(L[:i]):
            if mn2 == 'LABEL':
                break
            if writes(mn2, args2, reg):
                b = split_args(args2)
                if mn2 == 'moveq' and int(b[0].lstrip('#'), 0) < 0:
                    found.append('%s %s  after  %s %s' % (mn, args, mn2, args2))
                break
    return found


def compile_asm(cxx, flags):
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, 'r.s')
        subprocess.check_call([cxx] + flags + ['-fno-exceptions', '-S', '-o', out, SRC])
        with open(out, encoding='latin-1') as f:
            return f.read()


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    cxx, flags = argv[1], argv[2:]
    try:
        subprocess.run([cxx, '--version'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    except (OSError, subprocess.CalledProcessError):
        print('bbb_check: %s not found, skipped' % cxx)
        return 0
    bad = 0
    for cpu in ('68020', '68040', '68060'):
        f = faults(compile_asm(cxx, flags + ['-m' + cpu, '-msoft-float']))
        for x in f:
            print('bbb_check: FAIL %s: %s' % (cpu, x))
        bad += len(f)
    base = [x for x in flags if not x.startswith('-fbbb=')]
    if faults(compile_asm(cxx, base + ['-fbbb=+', '-m68020', '-msoft-float'])):
        print('bbb_check: self-test ok (the default -fbbb=+ shows the fault)')
    else:
        print('bbb_check: note: the default -fbbb=+ no longer shows the fault (toolchain changed?)')
    if bad:
        return 1
    print('bbb_check: ok')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
