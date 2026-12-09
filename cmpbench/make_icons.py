"""Generates ICON0.PNG (144x80) for CMPBENCH, in the style of the other PSPBench icons. Run: python make_icons.py"""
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


def block(d, x, y, w, h, col, rows):
    # a data block: a coloured box with byte rows inside
    d.rectangle([x, y, x + w, y + h], fill=col, outline=(230, 235, 250), width=2)
    for i in range(rows):
        ry = y + 5 + i * (h - 8) / rows
        d.line([x + 4, ry, x + w - 4 - (i * 7) % 12, ry], fill=(20, 24, 40), width=2)


icon = Image.new("RGB", (144, 80), (16, 20, 32))
d = ImageDraw.Draw(icon)
d.text((72, 11), "CMPBENCH", font=font(16), fill=(240, 240, 255), anchor="mm")
# big raw block -> arrows -> small packed block, the other way back (decompress)
block(d, 10, 26, 40, 42, (70, 120, 220), 6)
block(d, 96, 38, 22, 18, (90, 210, 140), 3)
for y, col, left in ((38, (240, 150, 50), False), (54, (60, 210, 220), True)):
    if left:
        d.line([86, y, 58, y], fill=col, width=3)
        d.polygon([(56, y), (64, y - 5), (64, y + 5)], fill=col)
    else:
        d.line([58, y, 86, y], fill=col, width=3)
        d.polygon([(90, y), (82, y - 5), (82, y + 5)], fill=col)
# speed bars on the right
for i, v in enumerate((0.35, 0.6, 0.85)):
    bh = 26 * v
    d.rectangle([124 + i * 6, 68 - bh, 128 + i * 6, 68], fill=(240, 200, 80))
d.text((72, 74), "decompress", font=font(9), fill=(180, 190, 215), anchor="mm")
icon.save(os.path.join(HERE, "ICON0.PNG"))
print("ICON0.PNG written")
