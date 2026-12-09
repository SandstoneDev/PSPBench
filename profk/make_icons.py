"""Generates ICON0_K1.PNG and ICON0_K2A.PNG (144x80) for PROFK. Run: python make_icons.py"""
from PIL import Image, ImageDraw, ImageFont
import os

HERE = os.path.dirname(os.path.abspath(__file__))


def font(size):
    for name in ("consolab.ttf", "arialbd.ttf", "DejaVuSans-Bold.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def chip(d, x, y):
    # a CPU die with pins: the kernel side of the profiler
    d.rectangle([x, y, x + 30, y + 30], fill=(60, 70, 100), outline=(200, 210, 235), width=2)
    d.rectangle([x + 9, y + 9, x + 21, y + 21], fill=(240, 150, 50))
    for i in range(4):
        p = x + 5 + i * 7
        d.line([p, y - 4, p, y], fill=(200, 210, 235), width=2)
        d.line([p, y + 30, p, y + 34], fill=(200, 210, 235), width=2)
        q = y + 5 + i * 7
        d.line([x - 4, q, x, q], fill=(200, 210, 235), width=2)
        d.line([x + 30, q, x + 34, q], fill=(200, 210, 235), width=2)


def counters(d, x, y):
    # a row of counter bars
    for i, h in enumerate([18, 9, 26, 6, 14, 22, 4, 11]):
        d.rectangle([x + i * 9, y - h, x + i * 9 + 6, y], fill=(90, 200, 140))


def frame(d, x, y):
    # a stack of saved words with one highlighted: the saved PC
    for i in range(6):
        col = (240, 150, 50) if i == 3 else (90, 120, 200)
        d.rectangle([x, y + i * 6, x + 60, y + i * 6 + 4], fill=col)


for name, sub, art in (("K1", "kernel counters", counters), ("K2A", "kernel frame read", frame)):
    icon = Image.new("RGB", (144, 80), (16, 20, 32))
    d = ImageDraw.Draw(icon)
    d.text((72, 10), "PROF" + name, font=font(16), fill=(240, 240, 255), anchor="mm")
    chip(d, 16, 26)
    if art is counters:
        art(d, 66, 58)
    else:
        art(d, 66, 26)
    d.text((72, 73), sub, font=font(9), fill=(180, 190, 215), anchor="mm")
    icon.save(os.path.join(HERE, "ICON0_%s.PNG" % name))
    print("ICON0_%s.PNG written" % name)
