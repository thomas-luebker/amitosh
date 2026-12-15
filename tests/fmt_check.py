#!/usr/bin/env python3
"""fmt_check.py - format strings of the RawDoFmt-backed printf family in Amiga-built code.

In this toolchain the Amiga build links `sprintf` from amiga.lib, not from libnix: it is
a 20-byte wrapper around exec's RawDoFmt (proven by the link map, see docs/BACKLOG.md
"16-bit printf conversions"). RawDoFmt reads %d %u %x %c as 16-bit WORDs unless they
carry an `l`, so an int argument is misread and every following argument shifts; its
return value is not the length either. kprintf, hlog, mlog, vlog, kvlog (src/amiga/kprintf.c),
profile_amiga.cpp's add(), dos.library Printf/FPrintf and MUI_Request/MUIM_SetAsString
format the same way.

This check fails when such a call has
  - a %d %u %x %c without `l` (write %ld %lu %lx %lc and cast the argument to long),
  - a conversion RawDoFmt does not know (%i %X %p %f %o %*, '+', ' ', '#' flags),
  - sprintf's return value used (it is not the length; use strlen).
snprintf, vsprintf, printf and fprintf come from libnix (standard C) and are not checked.
A line can opt out with the comment `fmt-ok` (for a format that is not RawDoFmt's).

Usage: fmt_check.py [--self-test] [files...]   (no files: every Amiga-built source)
"""
import glob
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

# name -> index of the format argument
RAWFMT = {
    'sprintf': 1, 'kprintf': 0, 'bug': 0, 'hlog': 0, 'mlog': 0, 'vlog': 0, 'kvlog': 0,
    'VLOG': 0, 'IDLELOG': 0, 'NLOG': 0, 'ALOG': 0, 'NAT_ERR': 1,
    'Printf': 0, 'FPrintf': 1, 'MUI_Request': 5,
}
PER_FILE = {'profile_amiga.cpp': {'add': 1}, 'report.c': {'rap': 0}, 'video_amiga.cpp': {'fz_add': 1}}
# DoMethod(obj, MUIM_SetAsString, attr, format, ...)
SPEC = re.compile(r'%([-0]*)(\d*|\*)(?:\.(\d+|\*))?(l?)([A-Za-z%])')
GOOD_TYPES = set('dux' 'c' 's' 'b')


def sources():
    pats = ['src/basilisk/*.cpp', 'src/basilisk/include/*.h', 'src/basilisk/native_cpu/*.h',
            'src/basilisk/AmigaOS/*.cpp', 'src/basilisk/AmigaOS/*.h',
            'src/amiga/*.c', 'src/amiga/*.cpp', 'src/amiga/gui/*.c', 'src/amiga/gui/*.h',
            'src/amiga/launcher/*.c', 'tools/*.c']
    out = []
    for p in pats:
        out += sorted(glob.glob(os.path.join(ROOT, p)))
    return out


def lex(text):
    """Tokens (kind, value, line, start, end): id, str, num, punct. Comments dropped; a line with
    'fmt-ok' in a comment is remembered."""
    toks, okl = [], set()
    i, n, line = 0, len(text), 1
    while i < n:
        c = text[i]
        if c == '\n':
            line += 1; i += 1; continue
        if c.isspace():
            i += 1; continue
        if text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
            if 'fmt-ok' in text[i:j]:
                okl.add(line)
            i = j; continue
        if text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            if 'fmt-ok' in text[i:j]:
                okl.add(line)
            line += text.count('\n', i, j); i = j; continue
        if c == '#' and (not toks or toks[-1][2] != line):	# preprocessor line: skip, but keep #define bodies
            j = i
            while True:
                k = text.find('\n', j)
                if k < 0:
                    k = n; break
                if text[k - 1] == '\\':
                    j = k + 1; continue
                break
            body = text[i:k]
            if not re.match(r'#\s*define\b', body):
                line += body.count('\n'); i = k; continue
            # lex the define's body normally (calls in macros are checked too)
            m = re.match(r'#\s*define\s+\w+(\([^)]*\))?', body)
            i += m.end(); continue
        if c == '"' or c == "'":
            j = i + 1
            while j < n and text[j] != c:
                if text[j] == '\\':
                    j += 1
                j += 1
            s = text[i + 1:j]
            toks.append(('str' if c == '"' else 'chr', s, line, i, j + 1))
            i = j + 1; continue
        if c.isalpha() or c == '_':
            m = re.match(r'[A-Za-z_]\w*', text[i:])
            toks.append(('id', m.group(0), line, i, i + m.end())); i += m.end(); continue
        if c.isdigit():
            m = re.match(r'\w+', text[i:])
            toks.append(('num', m.group(0), line, i, i + m.end())); i += m.end(); continue
        two = text[i:i + 2]
        if two in ('->', '+=', '-=', '==', '!=', '<=', '>=', '&&', '||', '::', '<<', '>>'):
            toks.append(('punct', two, line, i, i + 2)); i += 2; continue
        toks.append(('punct', c, line, i, i + 1)); i += 1
    return toks, okl


def split_args(toks, k):
    """toks[k] is '('. Returns (list of token lists, index after ')')."""
    depth, args, cur = 0, [], []
    j = k
    while j < len(toks):
        t = toks[j]
        if t[1] in '([{' and t[0] == 'punct':
            depth += 1
            if depth > 1:
                cur.append(t)
        elif t[1] in ')]}' and t[0] == 'punct':
            depth -= 1
            if depth == 0:
                args.append(cur)
                return args, j + 1
            cur.append(t)
        elif t[1] == ',' and t[0] == 'punct' and depth == 1:
            args.append(cur); cur = []
        else:
            cur.append(t)
        j += 1
    return args, j


_ustr = None


def user_strings():
    """STR_X -> text, from the user_strings tables (formats handed over by GetString)."""
    global _ustr
    if _ustr is None:
        _ustr = {}
        for p in ('src/basilisk/user_strings.cpp', 'src/basilisk/AmigaOS/user_strings_amiga.cpp'):
            with open(os.path.join(ROOT, p), 'rb') as f:
                text = f.read().decode('latin-1')
            for m in re.finditer(r'\{\s*(STR_\w+)\s*,\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\}', text):
                _ustr[m.group(1)] = ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(2)))
    return _ustr


def check_format(fmt):
    bad = []
    for m in SPEC.finditer(fmt):
        flags, width, prec, l, typ = m.groups()
        whole = m.group(0)
        if typ == '%':
            continue
        if width == '*' or prec == '*':
            bad.append('%s: RawDoFmt has no "*"' % whole)
        elif typ not in GOOD_TYPES:
            bad.append('%s: RawDoFmt has no %%%s' % (whole, typ))
        elif typ in 'duxc' and not l:
            bad.append('%s is 16 bit in RawDoFmt: use %%%sl%s and a (long) cast' % (whole, flags + width + ('.' + prec if prec else ''), typ))
    for m in re.finditer(r'%[-0]*[+ #]', fmt.replace('%%', '')):
        bad.append('%s: RawDoFmt has no "+", " " or "#" flag' % m.group(0))
    return bad


def check_file(path, text=None):
    if text is None:
        with open(path, 'rb') as f:
            text = f.read().decode('latin-1')
    toks, okl = lex(text)
    funcs = dict(RAWFMT)
    funcs.update(PER_FILE.get(os.path.basename(path), {}))
    errs = []
    for k, t in enumerate(toks):
        if t[0] != 'id' or k + 1 >= len(toks) or toks[k + 1][1] != '(':
            continue
        prev = toks[k - 1] if k else ('punct', ';', 0)
        if prev[1] in ('.', '->', '::'):
            continue
        name = t[1]
        if name == 'DoMethod':
            args, _ = split_args(toks, k + 1)
            if len(args) > 3 and args[1] and args[1][0][1] == 'MUIM_SetAsString':
                fidx = 3
            else:
                continue
        elif name in funcs:
            fidx = funcs[name]
            args, _ = split_args(toks, k + 1)
        else:
            continue
        # a declaration or definition: a type word before the name
        if prev[0] == 'id' and prev[1] not in ('return', 'else', 'do'):
            continue
        if prev[1] == '*' and k > 1 and toks[k - 2][0] == 'id' and toks[k - 2][1] in ('void', 'char', 'int'):
            continue
        line = t[2]
        if line in okl:
            continue
        if name == 'sprintf' and prev[1] not in (';', '{', '}', ')', ':', 'else', 'do'):
            errs.append((line, 'sprintf return value used: amiga.lib\'s sprintf returns no length (use strlen)'))
        if fidx >= len(args):
            continue
        parts = args[fidx]
        strs = [a[1] for a in parts if a[0] == 'str']
        if not strs and len(parts) >= 4 and parts[0][1] == 'GetString' and parts[2][1] in user_strings():
            strs = [user_strings()[parts[2][1]]]	# GetString(STR_X): the table's text is the format
        if not strs:
            continue	# format not a literal: the callee's problem (wrappers pass theirs on)
        fmt = ''.join(strs)
        for b in check_format(fmt):
            errs.append((line, '%s("%s"): %s' % (name, fmt[:60], b)))
    return errs


def self_test():
    cases = [
        ('void f(){ sprintf(b, "scsi%d", n); }', 1),
        ('void f(){ sprintf(b, "scsi%ld", (long)n); }', 0),
        ('void f(){ kprintf("x %04x y %s\\n", a, s); }', 1),
        ('void f(){ hlog("a %lu b %lx c %lc %% %s", 1, 2, 3, s); }', 0),
        ('void f(){ n = sprintf(b, "%ld", 1L); }', 1),
        ('void f(){ snprintf(b, 4, "%d", 1); printf("%d", 2); }', 0),
        ('void f(){ mlog("%i %X %p", 1, 2, p); }', 3),
        ('extern "C" void kprintf(const char *, ...);', 0),
        ('void kprintf(const char *format, ...) { }', 0),
        ('void f(){ D(bug("v %d\\n", 1)); }', 1),
        ('void f(){ sprintf(b, "%d", 1); /* fmt-ok */ }', 0),
        ('void f(){ DoMethod(o, MUIM_SetAsString, MUIA_String_Contents, "%d", n); }', 1),
        ('void f(){ sprintf(b, "a" VERSION "%5ld", 1L); }', 0),
        ('void f(){ hlog("%-8s %08lx %+ld", s, 1L, 2L); }', 1),
        ('void f(){ sprintf(s, GetString(STR_SCSI_BUFFER_ERR), (long)n); }', 0),
        ('void f(){ sprintf(s, GetString(STR_NO_SUCH_STRING), n); }', 0),
    ]
    bad = 0
    for src, want in cases:
        got = len(check_file('x.cpp', src))
        if got != want:
            print('self-test FAILED: %r: %d errors, want %d: %s' % (src, got, want, check_file('x.cpp', src)))
            bad += 1
    return bad


def main(argv):
    if '--self-test' in argv:
        argv = [a for a in argv if a != '--self-test']
    if self_test():
        return 1
    files = argv or sources()
    total = 0
    for p in files:
        for line, msg in check_file(p):
            print('%s:%d: %s' % (os.path.relpath(p, ROOT), line, msg))
            total += 1
    if total:
        print('fmt_check: %d RawDoFmt format problem(s) in Amiga-built code' % total)
        return 1
    print('fmt_check: %d files, no 16-bit conversions in RawDoFmt formats' % len(files))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
