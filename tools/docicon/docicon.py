#!/usr/bin/env python3
"""Write a classic Workbench project icon (a text page) for a document, so that README.txt
and TESTGUIDE.txt show up in a Workbench window and open in MultiView when double-clicked.

    docicon.py OUT.info [DEFAULT_TOOL]

The icon is a plain OS 1.3 style one (two bitplanes, no GlowIcon part): it needs nothing but
Workbench itself. The layout is the DiskObject / Image structure of workbench/workbench.h.
"""
import struct, sys

W, H, DEPTH = 32, 24, 2
NO_POS = -0x80000000          # NO_ICON_POSITION: Workbench places the icon itself


def art():
    """0 = background, 1 = black, 2 = white, 3 = blue (the standard Workbench palette)"""
    g = [[0] * W for _ in range(H)]
    x0, x1, y0, y1, cut = 5, 26, 1, 21, 6
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            if y - y0 < cut and x - (x1 - cut) > y - y0:
                continue                                  # the top right corner is cut off
            border = y in (y0, y1) or x in (x0, x1) or (y - y0 < cut and x - (x1 - cut) == y - y0)
            g[y][x] = 1 if border else 2
    for i in range(cut):                                  # the turned-down corner
        g[y0 + cut][x1 - cut + i] = 1 if i else g[y0 + cut][x1 - cut + i]
        g[y0 + i][x1 - cut + i] = 1
    for y in range(y0 + 8, y1 - 2, 3):                    # lines of text
        for x in range(x0 + 3, x1 - 2):
            g[y][x] = 3
    return g


def planes(grid):
    words = (W + 15) // 16
    out = []
    for p in range(DEPTH):
        for row in grid:
            bits = [(c >> p) & 1 for c in row] + [0] * (words * 16 - W)
            for w in range(words):
                v = 0
                for b in bits[w * 16:(w + 1) * 16]:
                    v = v << 1 | b
                out.append(struct.pack(">H", v))
    return b"".join(out)


def icon_bytes(default_tool="SYS:Utilities/MultiView"):
    # Gadget: next, left, top, width, height, flags (GADGIMAGE), activation (RELVERIFY|IMMEDIATE),
    # type (BOOLGADGET), render (non-zero: an Image follows), select, text, mutualexclude,
    # specialinfo, id, userdata
    gadget = struct.pack(">I4h3H3IiIHI", 0, 0, 0, W, H, 0x0004, 0x0003, 0x0001, 1, 0, 0, 0, 0, 0, 0)
    assert len(gadget) == 44
    disk = struct.pack(">HH", 0xE310, 1) + gadget
    # type WBPROJECT, default tool (present or not), tool types none, no position, no drawer data
    # or tool window, stack 4096
    disk += struct.pack(">BBIIiiIIi", 4, 0, 1 if default_tool else 0, 0, NO_POS, NO_POS, 0, 0, 4096)
    assert len(disk) == 78
    image = struct.pack(">5hIBBI", 0, 0, W, H, DEPTH, 1, 3, 0, 0)
    assert len(image) == 20
    data = disk + image + planes(art())
    if default_tool:
        tool = default_tool.encode("latin-1") + b"\0"
        data += struct.pack(">I", len(tool)) + tool
    return data


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    open(sys.argv[1], "wb").write(icon_bytes(*sys.argv[2:3]))
