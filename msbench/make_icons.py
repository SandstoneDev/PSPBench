"""Generates ICON0.PNG (144x80) and PIC1.PNG (480x272) for MSBENCH. Run: python make_icons.py"""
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

def stick(d, x, y, w, h):
    # a Memory Stick Duo silhouette: body, notch, contacts
    d.rounded_rectangle([x, y, x + w, y + h], radius=4, fill=(40, 60, 110), outline=(150, 180, 240), width=2)
    d.polygon([(x + w - 10, y), (x + w, y), (x + w, y + 10)], fill=(20, 24, 40))
    for i in range(6):
        cx = x + 6 + i * (w - 12) / 6
        d.rectangle([cx, y + h - 12, cx + (w - 12) / 6 - 3, y + h - 4], fill=(220, 190, 80))

def bars(d, x, y, w, h, n=7):
    vals = [0.25, 0.4, 0.55, 0.72, 0.85, 0.93, 0.97][:n]
    bw = w / n
    for i, v in enumerate(vals):
        bh = h * v
        d.rectangle([x + i * bw + 2, y + h - bh, x + (i + 1) * bw - 2, y + h], fill=(90, 210, 140))

icon = Image.new("RGB", (144, 80), (16, 20, 32))
d = ImageDraw.Draw(icon)
stick(d, 8, 12, 36, 56)
bars(d, 54, 30, 82, 38)
d.text((54, 6), "MSBENCH", font=font(15), fill=(240, 240, 255))
icon.save(os.path.join(HERE, "ICON0.PNG"))

pic = Image.new("RGB", (480, 272), (10, 12, 22))
d = ImageDraw.Draw(pic)
for y in range(272):
    c = int(10 + 18 * y / 272)
    d.line([(0, y), (480, y)], fill=(c, c + 2, c + 14))
stick(d, 40, 70, 90, 140)
bars(d, 170, 120, 270, 110)
d.text((170, 60), "Memory Stick I/O", font=font(26), fill=(230, 235, 255))
d.text((170, 92), "open / seek / read / write", font=font(15), fill=(160, 170, 200))
pic.save(os.path.join(HERE, "PIC1.PNG"))
print("ok")
