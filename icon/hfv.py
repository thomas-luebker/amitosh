#!/usr/bin/env python3
"""Project icon for Mac disk images (.hfv): a drive with a small Mac face, on a page."""
from PIL import Image, ImageDraw

W, H, S = 48, 52, 8

def sc(xy):
    return [v * S for v in xy]

img = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
# page with a folded corner
d.polygon(sc([6, 2, 32, 2, 42, 12, 42, 50, 6, 50]), fill=(250, 250, 246, 255), outline=(40, 40, 40, 255), width=S)
d.polygon(sc([32, 2, 32, 12, 42, 12]), fill=(200, 200, 196, 255), outline=(40, 40, 40, 255), width=S)
# drive: grey box, slot, light
d.rounded_rectangle(sc([10, 28, 38, 44]), 2 * S, fill=(176, 178, 186, 255), outline=(40, 40, 40, 255), width=S)
d.rectangle(sc([14, 34, 30, 36]), fill=(60, 60, 66, 255))
d.ellipse(sc([32, 38, 35, 41]), fill=(70, 200, 90, 255))
# a small smiling Mac above the drive
d.rounded_rectangle(sc([15, 8, 29, 25]), 1.5 * S, fill=(232, 226, 206, 255), outline=(40, 40, 40, 255), width=S)
d.rectangle(sc([17, 10, 27, 18]), fill=(120, 160, 220, 255), outline=(40, 40, 40, 255), width=S // 2)
d.point([(20 * S, 13 * S), (24 * S, 13 * S)], fill=(0, 0, 0, 255))
d.ellipse(sc([19.3, 12.3, 20.7, 13.7]), fill=(0, 0, 0, 255))
d.ellipse(sc([23.3, 12.3, 24.7, 13.7]), fill=(0, 0, 0, 255))
d.arc(sc([19.5, 13.5, 24.5, 16.5]), 20, 160, fill=(0, 0, 0, 255), width=S // 2 + 2)
d.rectangle(sc([18, 21, 24, 22]), fill=(60, 60, 66, 255))
img = img.resize((W, H), Image.LANCZOS)
img.save("icon/hfv.png")
