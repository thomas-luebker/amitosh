#!/usr/bin/env python3
"""Amitosh icon: a compact vintage computer with a bouncing checkered ball."""
import math, sys
from PIL import Image, ImageDraw

W, H, S = 64, 68, 8                      # final size, supersampling

def box(d, xy, r, fill, outline=None, w=0):
    d.rounded_rectangle([v * S for v in xy], r * S, fill=fill, outline=outline, width=int(w * S))

def ball(img, cx, cy, r, spin):
    px = img.load()
    tilt = math.radians(-17)
    for y in range(int((cy - r) * S), int((cy + r) * S) + 1):
        for x in range(int((cx - r) * S), int((cx + r) * S) + 1):
            u, v = (x / S - cx) / r, (y / S - cy) / r
            if u * u + v * v > 1:
                continue
            z = math.sqrt(1 - u * u - v * v)
            a = u * math.cos(tilt) - v * math.sin(tilt)
            b = u * math.sin(tilt) + v * math.cos(tilt)
            lon = math.atan2(a, z) + spin
            lat = math.asin(max(-1, min(1, b)))
            red = (math.floor(lon / (math.pi / 4)) + math.floor(lat / (math.pi / 4))) & 1
            base = (222, 32, 40) if red else (246, 244, 240)
            light = max(0.0, -0.45 * u - 0.55 * v + 0.7 * z)
            k = 0.55 + 0.55 * light
            spec = max(0.0, -0.35 * u - 0.45 * v + 0.82 * z) ** 30 * 150
            px[x, y] = tuple(min(255, int(c * k + spec)) for c in base) + (255,)

def draw(spin, lift):
    img = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    ink = (58, 50, 40, 255)
    d.ellipse([6 * S, 62 * S, 60 * S, 67 * S], fill=(40, 40, 40, 255))   # shadow
    box(d, (14, 56, 50, 64), 2, (176, 164, 138, 255), ink, 1)             # foot
    box(d, (7, 2, 57, 60), 6, (222, 211, 182, 255), ink, 1.4)             # case
    box(d, (9, 4, 55, 8), 3, (242, 234, 210, 255))                        # top light
    box(d, (12, 8, 52, 40), 4, (150, 139, 116, 255))                      # bezel
    for i in range(28):                                                   # screen glow
        t = i / 27
        d.rectangle([15 * S, (11 + i) * S, 49 * S, (12 + i) * S],
                    fill=(int(30 + 40 * t), int(78 + 90 * t), int(168 + 70 * t), 255))
    for gx in range(19, 49, 6):
        d.line([gx * S, 11 * S, gx * S, 39 * S], fill=(110, 160, 235, 255), width=S // 2)
    for gy in range(15, 39, 6):
        d.line([15 * S, gy * S, 49 * S, gy * S], fill=(110, 160, 235, 255), width=S // 2)
    d.ellipse([26 * S, 34.5 * S, 42 * S, 37.5 * S], fill=(24, 52, 112, 255))
    ball(img, 33, 24.5 - lift, 10.5, spin)
    box(d, (31, 46, 50, 49), 1, (96, 86, 70, 255))                        # disk slot
    box(d, (38, 45.4, 43, 49.6), 1.5, (96, 86, 70, 255))
    d.ellipse([15 * S, 45.5 * S, 20 * S, 50.5 * S], fill=(40, 96, 52, 255))      # power light
    d.ellipse([15.9 * S, 46.4 * S, 18.9 * S, 49.4 * S], fill=(96, 232, 116, 255))
    return img.resize((W, H), Image.LANCZOS)

out = sys.argv[1] if len(sys.argv) > 1 else "."
draw(0.30, 1.5).save(out + "/amitosh.png")
draw(0.70, -2.0).save(out + "/amitosh-selected.png")
draw(0.30, 1.5).resize((W * 6, H * 6), Image.NEAREST).save(out + "/preview.png")
