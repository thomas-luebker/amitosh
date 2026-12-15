#!/usr/bin/env python3
"""Build 'Amitosh Control' (classic Mac application, APPL 'AMAG') into a shared drawer.

    python3 tools/macagent/build.py <drawer>

Creates the three files Amitosh's extfs presents to the Mac as one real application:
    <drawer>/Amitosh Control            empty data fork
    <drawer>/.rsrc/Amitosh Control      resource fork: CODE 0, CODE 1, SIZE -1, vers 1, 'AMAG' 0,
                                        BNDL/FREF 128 and the icon family 128 (see mkicons.py)
    <drawer>/.finf/Amitosh Control      16-byte FInfo: 'APPL' 'AMAG', flags 0x2100 (has bundle)
The program source is control.s (68k assembly, vasm Motorola syntax).
"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
APP_NAME = "Amitosh Control"
CREATOR = b"AMAG"
VASM = os.environ.get("VASM", os.path.expanduser("~/opt/amiga/bin/vasmm68k_mot"))


def _release_version():
    """AMITOSH_VERSION from main_amiga.cpp: the Mac helpers carry the release version."""
    import re
    path = os.path.join(HERE, "..", "..", "src", "basilisk", "AmigaOS", "main_amiga.cpp")
    with open(path, encoding="latin-1") as f:
        return re.search(r'#define AMITOSH_VERSION "([0-9.]+)"', f.read()).group(1).encode()


VERSION = _release_version()       # e.g. b"0.2.2"


def vers_numeric():
    """The first 4 bytes of a 'vers' resource: major (BCD), minor.bugfix (BCD), final, 0."""
    major, minor, bug = (int(x) for x in (VERSION.split(b".") + [b"0", b"0"])[:3])
    return bytes([((major // 10) << 4) | (major % 10), (minor << 4) | bug, 0x80, 0])

BELOW_A5 = 0x1400          # QuickDraw globals (206 bytes) + our variables (control.s: down to -$1378, see test_control.py)
JT_ENTRY_SIZE = 8
# 32-bit compatible | isHighLevelEventAware: without the second AESend fails (noPortErr), which
# Remove Agent needs; control.s then has to obey the quit Apple event itself
SIZE_FLAGS = 0x0080 | 0x0040
SIZE_PREFERRED = 10 * 1024 * 1024
SIZE_MINIMUM = 2 * 1024 * 1024


def assemble(src=None, out=None, defines=()):
    """Assemble control.s (with the C actions of mac/setup.c) to a flat binary and return its bytes."""
    import macbuild
    src = src or os.path.join(HERE, "control.s")
    with tempfile.TemporaryDirectory() as tmp:
        with open(os.path.join(tmp, "setup.bin"), "wb") as f:
            f.write(macbuild.control_blob())
        out = out or os.path.join(tmp, "control.bin")
        subprocess.run([VASM, "-Fbin", "-m68020", "-m68881", "-pic", "-quiet", "-I" + tmp]
                       + ["-D%s=1" % d for d in defines] + ["-o", out, src], check=True)
        with open(out, "rb") as f:
            return f.read()


def code0(jt_entries=1):
    """CODE 0: A5 world header and the (unloaded) jump table."""
    jt_len = JT_ENTRY_SIZE * jt_entries
    data = struct.pack(">IIII", 32 + jt_len, BELOW_A5, jt_len, 32)
    # entry: offset of the routine in CODE 1 (4 = just behind the 4 byte segment header),
    # MOVE.W #1,-(SP) ; _LoadSeg
    data += struct.pack(">HHHH", 4, 0x3F3C, 1, 0xA9F0)
    return data


def vers_resource():
    short = VERSION
    long_ = b"Amitosh Control " + VERSION + b" - benchmark and host tools for Amitosh"
    return (vers_numeric() + struct.pack(">H", 0)
            + bytes([len(short)]) + short + bytes([len(long_)]) + long_)


def size_resource():
    return struct.pack(">HII", SIZE_FLAGS, SIZE_PREFERRED, SIZE_MINIMUM)


ICON_ID = 128                  # BNDL / FREF / the icon family all use ID 128
FLAGS_BUNDLE = 0x2000          # kHasBundle: the Finder reads BNDL/FREF/icons from this file
FLAGS_INITED = 0x0100          # kHasBeenInited
SIGNATURE_TEXT = b"Amitosh Control " + VERSION


def signature_resource():
    """The 'AMAG' resource, ID 0: owner/version string (a Pascal string)."""
    return bytes([len(SIGNATURE_TEXT)]) + SIGNATURE_TEXT


def bndl_resource():
    """BNDL 128: signature, version 0, two type blocks (ICN# and FREF), each 'local ID -> resource ID'."""
    return (CREATOR + struct.pack(">HH", 0, 2 - 1)
            + b"ICN#" + struct.pack(">HHH", 1 - 1, 0, ICON_ID)
            + b"FREF" + struct.pack(">HHH", 1 - 1, 0, ICON_ID))


def fref_resource():
    """FREF 128: file type APPL uses local icon 0; empty file name."""
    return b"APPL" + struct.pack(">H", 0) + bytes([0])


def icon_resources():
    import mkicons
    return mkicons.icon_resources()


def make_resource_fork(resources):
    """resources: list of (type bytes, id, attrs, data). Returns the fork bytes."""
    data_area = b""
    entries = []                       # (type, id, attrs, offset)
    for rtype, rid, attrs, data in resources:
        entries.append((rtype, rid, attrs, len(data_area)))
        data_area += struct.pack(">I", len(data)) + data
    types = []
    for rtype, *_ in entries:
        if rtype not in types:
            types.append(rtype)
    type_list_size = 2 + 8 * len(types)
    ref_offset = {}
    refs = b""
    for t in types:
        ref_offset[t] = type_list_size + len(refs)
        for rtype, rid, attrs, off in entries:
            if rtype == t:
                refs += struct.pack(">hHI", rid, 0xFFFF, (attrs << 24) | off) + b"\0\0\0\0"
    type_list = struct.pack(">H", len(types) - 1)
    for t in types:
        n = sum(1 for e in entries if e[0] == t)
        type_list += t + struct.pack(">HH", n - 1, ref_offset[t])
    type_list += refs
    map_header_len = 28
    map_len = map_header_len + len(type_list)
    data_off = 256
    map_off = data_off + len(data_area)
    header = struct.pack(">IIII", data_off, map_off, len(data_area), map_len)
    rmap = header + struct.pack(">IHHHH", 0, 0, 0, map_header_len, map_len) + type_list
    return header + bytes(240) + data_area + rmap


def build_files():
    code1 = assemble()
    fork = make_resource_fork([
        (b"CODE", 0, 0x00, code0()),
        (b"CODE", 1, 0x20, code1),
        (b"SIZE", -1, 0x00, size_resource()),
        (b"vers", 1, 0x20, vers_resource()),
        (CREATOR, 0, 0x00, signature_resource()),
        (b"BNDL", ICON_ID, 0x00, bndl_resource()),
        (b"FREF", ICON_ID, 0x00, fref_resource()),
    ] + [(t.encode("ascii"), ICON_ID, 0x20, d) for t, d in sorted(icon_resources().items())])
    # FInfo: type, creator, flags (kHasBeenInited | kHasBundle), location (-1,-1), folder
    finf = b"APPL" + CREATOR + struct.pack(">HhhH", FLAGS_INITED | FLAGS_BUNDLE, -1, -1, 0)
    return fork, finf


def install(drawer):
    fork, finf = build_files()
    for sub in ("", ".rsrc", ".finf"):
        os.makedirs(os.path.join(drawer, sub), exist_ok=True)
    open(os.path.join(drawer, APP_NAME), "wb").close()
    with open(os.path.join(drawer, ".rsrc", APP_NAME), "wb") as f:
        f.write(fork)
    with open(os.path.join(drawer, ".finf", APP_NAME), "wb") as f:
        f.write(finf)
    return fork, finf


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    fork, finf = install(sys.argv[1])
    print("Amitosh Control installed in %s (resource fork %d bytes)" % (sys.argv[1], len(fork)))
