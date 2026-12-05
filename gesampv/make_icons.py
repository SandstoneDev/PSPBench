"""Generates ICON0.PNG (144x80) and PIC1.PNG (480x272) for GESAMPV. Run: python make_icons.py"""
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


# a busy/idle timeline: orange = GE drawing, blue = GE waiting for the CPU, dark = idle
PATTERN = "DDDDWWDDDWIIWDDDDDWWWDDIIIWDDDDDDWWDD"
COLORS = {"D": (255, 160, 40), "W": (70, 150, 255), "I": (40, 46, 70)}


def timeline(d, x, y, w, h):
    step = w / len(PATTERN)
    for i, c in enumerate(PATTERN):
        d.rectangle([x + i * step, y, x + (i + 1) * step - 1, y + h], fill=COLORS[c])
    d.rectangle([x - 1, y - 1, x + w, y + h + 1], outline=(200, 205, 220))


def meter(d, x, y, w, h, frac):
    d.rectangle([x, y, x + w, y + h], outline=(200, 205, 220), fill=(24, 28, 44))
    d.rectangle([x + 2, y + 2, x + 2 + (w - 4) * frac, y + h - 2], fill=(90, 210, 140))


icon = Image.new("RGB", (144, 80), (16, 20, 32))
d = ImageDraw.Draw(icon)
d.text((8, 5), "GESAMPV", font=font(16), fill=(240, 240, 255))
timeline(d, 8, 30, 128, 16)
meter(d, 8, 54, 128, 14, 0.47)
d.text((10, 55), "GE 47%", font=font(11), fill=(16, 20, 32))
icon.save(os.path.join(HERE, "ICON0.PNG"))

pic = Image.new("RGB", (480, 272), (10, 12, 22))
d = ImageDraw.Draw(pic)
for y in range(272):
    c = int(10 + 18 * y / 272)
    d.line([(0, y), (480, y)], fill=(c, c + 2, c + 12))
d.text((24, 22), "GESAMPV", font=font(34), fill=(240, 240, 255))
d.text((24, 64), "How busy is the Graphics Engine?", font=font(16), fill=(190, 200, 225))
timeline(d, 24, 110, 432, 34)
d.text((24, 152), "drawing", font=font(13), fill=COLORS["D"])
d.text((110, 152), "waiting for CPU", font=font(13), fill=COLORS["W"])
d.text((260, 152), "idle", font=font(13), fill=(140, 150, 180))
meter(d, 24, 190, 432, 26, 0.47)
d.text((32, 194), "GE busy 47%", font=font(15), fill=(16, 20, 32))
d.text((250, 194), "frame replay", font=font(15), fill=(190, 200, 225))
d.text((24, 236), "measured against ground truth on a real PSP", font=font(13), fill=(150, 160, 190))
pic.save(os.path.join(HERE, "PIC1.PNG"))
