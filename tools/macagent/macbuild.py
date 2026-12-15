#!/usr/bin/env python3
"""Compile the C parts that run inside the Mac (tools/macagent/mac) with the Amiga
cross compiler and turn the linked hunk file into position independent code:
a small loader (start.s) that relocates the image where the Mac loaded it.

    python3 tools/macagent/macbuild.py <folder>     # builds AmitoshAgent into <folder>

AmitoshAgent is optional and shipped on its own; build.py (Amitosh Control) does not
install it.
"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
MAC = os.path.join(HERE, "mac")
TOOLCHAIN = os.path.expanduser(os.environ.get("TOOLCHAIN", "~/opt/amiga"))
CC = os.path.join(TOOLCHAIN, "bin/m68k-amigaos-gcc")
VASM = os.environ.get("VASM", os.path.join(TOOLCHAIN, "bin/vasmm68k_mot"))
# 68060: no 64 bit multiply or divide (the 060 does not have them).
CFLAGS = ["-Os", "-m68060", "-msoft-float", "-noixemul", "-ffreestanding", "-fno-builtin",
          "-fomit-frame-pointer", "-fno-toplevel-reorder", "-fno-strict-aliasing",
          "-fno-tree-loop-distribute-patterns", "-Wall", "-Wno-multichar"]

APP_NAME = "AmitoshAgent"
CREATOR = b"AMRA"
# canBackground | onlyBackground | is32BitCompatible | isHighLevelEventAware
SIZE_FLAGS = 0x1000 | 0x0400 | 0x0080 | 0x0040
SIZE_PREFERRED = 384 * 1024
SIZE_MINIMUM = 192 * 1024


def parse_hunks(data):
    """An AmigaDOS load file -> (image bytes, sorted relocation offsets)."""
    pos = [0]

    def u32():
        v = struct.unpack(">I", data[pos[0]:pos[0] + 4])[0]
        pos[0] += 4
        return v

    def u16():
        v = struct.unpack(">H", data[pos[0]:pos[0] + 2])[0]
        pos[0] += 2
        return v

    def take(n):
        v = data[pos[0]:pos[0] + n]
        pos[0] += n
        return v

    if u32() != 0x3F3 or u32() != 0:
        raise ValueError("not a load file")
    u32()
    first, last = u32(), u32()
    sizes = [(u32() & 0x3FFFFFFF) * 4 for _ in range(last - first + 1)]
    base, total = [], 0
    for s in sizes:
        base.append(total)
        total += s
    image = bytearray(total)
    relocs = []                              # (hunk, offset, target hunk)
    hunk = 0
    while pos[0] < len(data):
        kind = u32() & 0x3FFFFFFF
        if kind in (0x3E9, 0x3EA):           # code, data
            body = take(u32() * 4)
            image[base[hunk]:base[hunk] + len(body)] = body
        elif kind == 0x3EB:                  # bss
            u32()
        elif kind == 0x3EC:                  # reloc32
            while True:
                n = u32()
                if not n:
                    break
                target = u32()
                relocs += [(hunk, u32(), target) for _ in range(n)]
        elif kind in (0x3F7, 0x3FC):         # reloc32 short
            start = pos[0]
            while True:
                n = u16()
                if not n:
                    break
                target = u16()
                relocs += [(hunk, u16(), target) for _ in range(n)]
            if (pos[0] - start) % 4:
                pos[0] += 2
        elif kind == 0x3F0:                  # symbols
            while True:
                n = u32()
                if not n:
                    break
                take((n & 0xFFFFFF) * 4 + 4)
        elif kind == 0x3F1:                  # debug
            take(u32() * 4)
        elif kind == 0x3F2:
            hunk += 1
        else:
            raise ValueError("unknown hunk %#x" % kind)
    offsets = []
    for h, off, target in relocs:
        at = base[h] + off
        value = struct.unpack(">I", image[at:at + 4])[0]
        image[at:at + 4] = struct.pack(">I", (value + base[target]) & 0xFFFFFFFF)
        offsets.append(at)
    return bytes(image), sorted(offsets)


def compile_objects(tmp, entry, sources):
    """entry: the C function the image starts with."""
    objs = []
    head = os.path.join(tmp, "entry.s")
    with open(head, "w") as f:
        f.write('\txref\t_%s\n\tsection\t".text",code\n\tjmp\t_%s\n' % (entry, entry))
    for src in [head, os.path.join(MAC, "traps.s")]:
        obj = os.path.join(tmp, os.path.basename(src) + ".o")
        subprocess.run([VASM, "-Fhunk", "-m68020", "-quiet", "-o", obj, src], check=True)
        objs.append(obj)
    for name in sources:
        obj = os.path.join(tmp, name + ".o")
        subprocess.run([CC] + CFLAGS + ["-c", "-o", obj, os.path.join(MAC, name)], check=True)
        objs.append(obj)
    return objs


def link(entry, sources, app):
    """Returns loader + image + relocation table."""
    with tempfile.TemporaryDirectory() as tmp:
        objs = compile_objects(tmp, entry, sources)
        exe = os.path.join(tmp, "image")
        subprocess.run([CC, "-nostdlib", "-noixemul", "-s", "-o", exe] + objs, check=True)
        with open(exe, "rb") as f:
            image, offsets = parse_hunks(f.read())
        stub = os.path.join(tmp, "start.bin")
        args = [VASM, "-Fbin", "-m68020", "-pic", "-quiet", "-o", stub, os.path.join(MAC, "start.s")]
        if app:
            args.insert(1, "-DAPP=1")
        subprocess.run(args, check=True)
        with open(stub, "rb") as f:
            loader = f.read()
    if len(image) & 1:
        image += b"\0"
    loader = loader[:-4] + struct.pack(">I", len(image))   # relocofs, the last long before image
    return loader + image + struct.pack(">I%dI" % len(offsets), len(offsets), *offsets)


def control_blob():
    """setup.c: linked into Amitosh Control (control.s: incbin)."""
    return link("setup_action", ["setup.c", "common.c", "macos.c"], app=False)


def agent_files():
    import build
    code1 = link("agent_main", ["agent.c", "common.c", "macos.c"], app=True)
    short = build.VERSION
    long_ = b"AmitoshAgent " + build.VERSION + b" - optional remote control helper for Amitosh"
    vers = (build.vers_numeric() + struct.pack(">H", 0)
            + bytes([len(short)]) + short + bytes([len(long_)]) + long_)
    fork = build.make_resource_fork([
        (b"CODE", 0, 0x00, build.code0()),
        (b"CODE", 1, 0x14, code1),           # preloaded and locked: it relocates itself
        (b"SIZE", -1, 0x00, struct.pack(">HII", SIZE_FLAGS, SIZE_PREFERRED, SIZE_MINIMUM)),
        (b"vers", 1, 0x20, vers),
    ])
    finf = b"APPL" + CREATOR + struct.pack(">HhhH", 0, 0, 0, 0)
    return fork, finf


def install(folder):
    fork, finf = agent_files()
    for sub in ("", ".rsrc", ".finf"):
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    open(os.path.join(folder, APP_NAME), "wb").close()
    with open(os.path.join(folder, ".rsrc", APP_NAME), "wb") as f:
        f.write(fork)
    with open(os.path.join(folder, ".finf", APP_NAME), "wb") as f:
        f.write(finf)
    return fork, finf


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.path.insert(0, HERE)
    fork, _ = install(sys.argv[1])
    print("AmitoshAgent written to %s (resource fork %d bytes)" % (sys.argv[1], len(fork)))
