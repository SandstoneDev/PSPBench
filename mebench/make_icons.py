"""Generates ICON0.PNG (144x80) for MEBENCH. Run: python make_icons.py"""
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


def chip(d, x, y, s, body, label, text):
    # a square chip with pins on every side and a short label
    pin = (170, 175, 190)
    for i in range(4):
        o = 6 + i * (s - 12) / 3
        d.rectangle([x + o - 2, y - 5, x + o + 2, y], fill=pin)
        d.rectangle([x + o - 2, y + s, x + o + 2, y + s + 5], fill=pin)
        d.rectangle([x - 5, y + o - 2, x, y + o + 2], fill=pin)
        d.rectangle([x + s, y + o - 2, x + s + 5, y + o + 2], fill=pin)
    d.rectangle([x, y, x + s, y + s], fill=body, outline=(230, 235, 250), width=2)
    d.text((x + s / 2, y + s / 2), label, font=font(13), fill=text, anchor="mm")


icon = Image.new("RGB", (144, 80), (16, 20, 32))
d = ImageDraw.Draw(icon)
d.text((72, 10), "MEBENCH", font=font(14), fill=(240, 240, 255), anchor="mm")
chip(d, 14, 30, 34, (60, 90, 160), "CPU", (240, 240, 255))
chip(d, 96, 30, 34, (190, 110, 50), "ME", (255, 245, 230))
# the handoff between the two cores: two arrows
d.line([56, 41, 88, 41], fill=(110, 220, 150), width=3)
d.polygon([(88, 36), (94, 41), (88, 46)], fill=(110, 220, 150))
d.line([62, 55, 94, 55], fill=(230, 180, 80), width=3)
d.polygon([(62, 50), (56, 55), (62, 60)], fill=(230, 180, 80))
icon.save(os.path.join(HERE, "ICON0.PNG"))
print("ICON0.PNG written")
