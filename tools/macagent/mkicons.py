#!/usr/bin/env python3
"""Icons for 'Amitosh Control' on the Mac: ICN#/icl4/icl8 (32x32) and ics#/ics4/ics8 (16x16).

A compact Mac, beige case and dark screen, showing a red/white Boing ball with a shaded
side and a green heartbeat line under it (the agent's pulse). The artwork is hand-placed
pixels (ART32 / ART16 below); there is no drawing code.  Resource ID 128 for all six.

Usage: python3 mkicons.py [outdir]   writes PNG previews (default /tmp/macicons);
build.py uses icon_resources() for the raw resource data.

Legend (one character per pixel, '.' = outside the silhouette, so the ICN# mask is
simply "every pixel that is not '.'"):
  K outline  w highlight  b body  s body shade  D screen recess shadow  l recess light
  S screen   r red  d red in shadow  W white  e white in shadow  g green (pulse, LED)
"""
import os
import sys

# ---- the artwork: 32x32 and 16x16, one character per pixel -------------------
ART32 = (
    "................................",  # 0
    ".......KKKKKKKKKKKKKKKKKK.......",  # 1
    "......KwwwwwwwwwwwwwwwwwwK......",  # 2
    ".....KwbbbbbbbbbbbbbbbbbbsK.....",  # 3
    ".....KwbDDDDDDDDDDDDDDDDbsK.....",  # 4
    ".....KwbDSSSSSSSSSSSSSSlbsK.....",  # 5
    ".....KwbDSSSSSWWWWSSSSSlbsK.....",  # 6
    ".....KwbDSSSrrWWWWrrSSSlbsK.....",  # 7
    ".....KwbDSSrrrWWWWrrrSSlbsK.....",  # 8
    ".....KwbDSSWWWrrrrWWeSSlbsK.....",  # 9
    ".....KwbDSSWWWrrrrWeeSSlbsK.....",  # 10
    ".....KwbDSSWWWrrrreeeSSlbsK.....",  # 11
    ".....KwbDSSWWWrrrdeeeSSlbsK.....",  # 12
    ".....KwbDSSrrrWWeedddSSlbsK.....",  # 13
    ".....KwbDSSSrrWeeeddSSSlbsK.....",  # 14
    ".....KwbDSSSSSeeeeSSSSSlbsK.....",  # 15
    ".....KwbDSSSSSSSSSSSSSSlbsK.....",  # 16
    ".....KwbDSSSSSSSSSgSSSSlbsK.....",  # 17
    ".....KwbDSSSSgSSSgSgSSSlbsK.....",  # 18
    ".....KwbDSgggSggggSgggSlbsK.....",  # 19
    ".....KwbDSSSSSSSSSSgSSSlbsK.....",  # 20
    ".....KwbDSSSSSSSSSSSSSSlbsK.....",  # 21
    ".....KwbDlllllllllllllllbsK.....",  # 22
    ".....KwbbbbbbbbbbbbbbbbbbsK.....",  # 23
    ".....KwbbbKKKKKKKKKKKKbbbsK.....",  # 24
    ".....KwbbbbbbbbbbbbbbbbbbsK.....",  # 25
    ".....KwbbbbbbbbbbbbbbbbggsK.....",  # 26
    ".....KwbbbbbbbbbbbbbbbbbbsK.....",  # 27
    "...KKKKKKKKKKKKKKKKKKKKKKKKKK...",  # 28
    "...KwbbbbbbbbbbbbbbbbbbbbbbsK...",  # 29
    "....KKKKKKKKKKKKKKKKKKKKKKKK....",  # 30
    "................................",  # 31
)
ART16 = (
    "...KKKKKKKKKK...",  # 0
    "..KwwwwwwwwwwK..",  # 1
    ".KwKKKKKKKKKKsK.",  # 2
    ".KwKSSrrWSSSKsK.",  # 3
    ".KwKSrrrWWSSKsK.",  # 4
    ".KwKSrrrWeSSKsK.",  # 5
    ".KwKSWWWddSSKsK.",  # 6
    ".KwKSSWedSSSKsK.",  # 7
    ".KwKSSSSSSgSKsK.",  # 8
    ".KwKggggggSgKsK.",  # 9
    ".KwKSSSSSSSSKsK.",  # 10
    ".KwKKKKKKKKKKsK.",  # 11
    ".KwbbKKKKKKbbsK.",  # 12
    "KKKKKKKKKKKKKKKK",  # 13
    "KwbbbbbbbbbbbbsK",  # 14
    ".KKKKKKKKKKKKKK.",  # 15
)

# ---- Mac system palettes (exact entries) ------------------------------------
def clut8():
    """The standard Mac 8-bit system palette (index 0 = white ... 255 = black)."""
    levels = [0xFF, 0xCC, 0x99, 0x66, 0x33, 0x00]
    pal = [(r, g, b) for r in levels for g in levels for b in levels][:215]
    ramp = [0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11]
    pal += [(v, 0, 0) for v in ramp] + [(0, v, 0) for v in ramp]
    pal += [(0, 0, v) for v in ramp] + [(v, v, v) for v in ramp]
    pal.append((0, 0, 0))
    assert len(pal) == 256
    return pal

CLUT4 = [(0xFF, 0xFF, 0xFF), (0xFC, 0xF3, 0x05), (0xFF, 0x64, 0x02), (0xDD, 0x08, 0x06),
         (0xF2, 0x08, 0x84), (0x46, 0x00, 0xA5), (0x00, 0x00, 0xD4), (0x02, 0xAB, 0xEA),
         (0x1F, 0xB7, 0x14), (0x00, 0x64, 0x12), (0x56, 0x2C, 0x05), (0x90, 0x71, 0x3A),
         (0xC0, 0xC0, 0xC0), (0x80, 0x80, 0x80), (0x40, 0x40, 0x40), (0x00, 0x00, 0x00)]

# role -> colour; every colour is an exact entry of the palette it is used with
P8 = {"K": (0x00, 0x00, 0x00), "w": (0xFF, 0xFF, 0xFF), "b": (0xFF, 0xFF, 0xCC),
      "s": (0xCC, 0xCC, 0x99), "D": (0x66, 0x66, 0x66), "l": (0xFF, 0xFF, 0xFF),
      "S": (0x00, 0x00, 0x33), "r": (0xDD, 0x00, 0x00), "d": (0x88, 0x00, 0x00),
      "W": (0xFF, 0xFF, 0xFF), "e": (0xAA, 0xAA, 0xAA), "g": (0x33, 0xFF, 0x33)}
P4 = {"K": (0x00, 0x00, 0x00), "w": (0xFF, 0xFF, 0xFF), "b": (0xC0, 0xC0, 0xC0),
      "s": (0x80, 0x80, 0x80), "D": (0x40, 0x40, 0x40), "l": (0xFF, 0xFF, 0xFF),
      "S": (0x00, 0x00, 0x00), "r": (0xDD, 0x08, 0x06), "d": (0x56, 0x2C, 0x05),
      "W": (0xFF, 0xFF, 0xFF), "e": (0xC0, 0xC0, 0xC0), "g": (0x1F, 0xB7, 0x14)}

def bw_pixel(c, x, y):
    """1 = black.  Colour roles become black, white or a 50% dither."""
    if c in "KSDd":
        return 1
    if c == "r":
        return (x + y) & 1                    # mid-tone checks
    if c == "e":
        return 0
    return 0                                  # w b s l W: paper

def rows_of(size):
    art = ART32 if size == 32 else ART16
    assert len(art) == size and all(len(r) == size for r in art), "art must be %dx%d" % (size, size)
    return art

def silhouette(size):
    return [[c != "." for c in r] for r in rows_of(size)]

def pack_bits(bitrows, size):
    out = bytearray()
    for r in bitrows:
        v = 0
        for b in r:
            v = (v << 1) | (1 if b else 0)
        out += v.to_bytes(size // 8, "big")
    return bytes(out)

def mono_data(size):
    art = rows_of(size)
    bits = [[(bw_pixel(c, x, y) if c != "." else 0) for x, c in enumerate(r)] for y, r in enumerate(art)]
    return pack_bits(bits, size) + pack_bits(silhouette(size), size)

def indexed_data(size, pal, roles, bpp):
    index = {rgb: i for i, rgb in reversed(list(enumerate(pal)))}   # first match wins
    white = index[(0xFF, 0xFF, 0xFF)]
    out = bytearray()
    for r in rows_of(size):
        acc = 0
        for c in r:
            acc = (acc << bpp) | (white if c == "." else index[roles[c]])   # KeyError = colour not in palette
        out += acc.to_bytes(size * bpp // 8, "big")
    return bytes(out)

def icon_resources():
    """{'ICN#','icl4','icl8','ics#','ics4','ics8'} -> raw resource bytes."""
    c8 = clut8()
    res = {}
    for size, (mono, c4, c8t) in ((32, ("ICN#", "icl4", "icl8")), (16, ("ics#", "ics4", "ics8"))):
        res[mono] = mono_data(size)
        res[c4] = indexed_data(size, CLUT4, P4, 4)
        res[c8t] = indexed_data(size, c8, P8, 8)
    return res

# ---- decoding (for previews and tests) ---------------------------------------
def decode_indexed(data, size, pal, bpp):
    """-> rows of RGB tuples"""
    rb = size * bpp // 8
    rows = []
    for y in range(size):
        v = int.from_bytes(data[y * rb:(y + 1) * rb], "big")
        n = size
        rows.append([pal[(v >> ((n - 1 - x) * bpp)) & ((1 << bpp) - 1)] for x in range(n)])
    return rows

def decode_mono(data, size):
    """-> (bits rows, mask rows) of 0/1"""
    rb = size // 8
    def plane(off):
        return [[(int.from_bytes(data[off + y * rb:off + (y + 1) * rb], "big") >> (size - 1 - x)) & 1
                 for x in range(size)] for y in range(size)]
    return plane(0), plane(size * rb)

def render(rows_rgb, mask, bg, scale):
    from PIL import Image
    size = len(rows_rgb)
    im = Image.new("RGB", (size, size), bg)
    for y in range(size):
        for x in range(size):
            if mask[y][x]:
                im.putpixel((x, y), rows_rgb[y][x])
    return im.resize((size * scale, size * scale), Image.NEAREST)

def preview(outdir):
    from PIL import Image
    os.makedirs(outdir, exist_ok=True)
    res = icon_resources()
    c8 = clut8()
    grey, white, blue = (0xCC, 0xCC, 0xCC), (0xFF, 0xFF, 0xFF), (0x66, 0x66, 0x99)
    variants = []          # (label, size, rgb rows, mask)
    for size, (mono, c4, c8t) in ((32, ("ICN#", "icl4", "icl8")), (16, ("ics#", "ics4", "ics8"))):
        bits, mask = decode_mono(res[mono], size)
        bw = [[((0, 0, 0) if b else (255, 255, 255)) for b in r] for r in bits]
        variants.append((8, size, decode_indexed(res[c8t], size, c8, 8), mask))
        variants.append((4, size, decode_indexed(res[c4], size, CLUT4, 4), mask))
        variants.append((1, size, bw, mask))
    # individual 8x previews on grey
    render(variants[0][2], variants[0][3], grey, 8).save(os.path.join(outdir, "macicon32.png"))
    render(variants[3][2], variants[3][3], grey, 8).save(os.path.join(outdir, "macicon16.png"))
    render(variants[2][2], variants[2][3], grey, 8).save(os.path.join(outdir, "macicon32_bw.png"))
    # sheet: one row per variant (icl8, icl4, ICN#; 32 then 16), columns: 1x grey, 2x grey, 8x grey,
    # 8x white, 1x desktop blue, 8x mask
    pad = 8
    cols = [(1, grey), (2, grey), (8, grey), (8, white), (1, blue)]
    cellh = 32 * 8 + pad
    W = pad + sum(32 * s + pad for s, _ in cols) + 32 * 8 + pad
    sheet = Image.new("RGB", (W, pad + cellh * 6), (0xEE, 0xEE, 0xEE))
    for i, (label, size, rows, mask) in enumerate(variants):
        x, y0 = pad, pad + cellh * i
        for scale, bg in cols:
            sheet.paste(render(rows, mask, bg, scale), (x, y0))
            x += 32 * scale + pad
        mk = [[(0, 0, 0)] * size for _ in range(size)]
        sheet.paste(render(mk, mask, (255, 255, 255), 8), (x, y0))
    sheet.save(os.path.join(outdir, "sheet.png"))
    assert len(res["ICN#"]) == 256 and len(res["icl4"]) == 512 and len(res["icl8"]) == 1024
    assert len(res["ics#"]) == 64 and len(res["ics4"]) == 128 and len(res["ics8"]) == 256

if __name__ == "__main__":
    preview(sys.argv[1] if len(sys.argv) > 1 else "/tmp/macicons")
    print("ok")
