"""Generates ICON0.PNG (144x80) for POWERBENCH. Run: python make_icons.py"""
from PIL import Image, ImageDraw, ImageFont
import math
import os

HERE = os.path.dirname(os.path.abspath(__file__))


def font(size):
    for name in ("consolab.ttf", "arialbd.ttf", "DejaVuSans-Bold.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def battery(d, x, y, w, h):
    # body, terminal, three charge cells and a lightning bolt on top
    d.rectangle([x, y, x + w, y + h], outline=(230, 235, 250), width=2)
    d.rectangle([x + w, y + h * 0.3, x + w + 4, y + h * 0.7], fill=(230, 235, 250))
    cell = (w - 8) / 3
    for i in range(3):
        cx = x + 4 + i * cell
        d.rectangle([cx + 1, y + 4, cx + cell - 2, y + h - 4], fill=(70, 190, 110))
    mx, my = x + w / 2, y + h / 2
    bolt = [(mx + 3, y - 3), (mx - 7, my + 1), (mx - 1, my + 1), (mx - 4, y + h + 3), (mx + 7, my - 2), (mx + 1, my - 2)]
    d.polygon(bolt, fill=(255, 215, 60), outline=(40, 30, 10))


def dial(d, cx, cy, r):
    # a clock / speed dial with ticks and a needle near the top of its range
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(30, 40, 70), outline=(230, 235, 250), width=2)
    for i in range(7):
        a = math.radians(210 - i * 40)
        c = (230, 90, 70) if i >= 5 else (200, 205, 220)
        d.line([cx + math.cos(a) * (r - 6), cy - math.sin(a) * (r - 6), cx + math.cos(a) * (r - 2), cy - math.sin(a) * (r - 2)],
               fill=c, width=2)
    a = math.radians(210 - 5.3 * 40)
    d.line([cx, cy, cx + math.cos(a) * (r - 7), cy - math.sin(a) * (r - 7)], fill=(255, 110, 80), width=3)
    d.ellipse([cx - 3, cy - 3, cx + 3, cy + 3], fill=(230, 235, 250))


icon = Image.new("RGB", (144, 80), (16, 20, 32))
d = ImageDraw.Draw(icon)
d.text((72, 10), "POWERBENCH", font=font(14), fill=(240, 240, 255), anchor="mm")
battery(d, 14, 36, 54, 26)
dial(d, 108, 50, 22)
icon.save(os.path.join(HERE, "ICON0.PNG"))
print("ICON0.PNG written")
