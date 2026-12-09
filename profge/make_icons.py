"""Generates ICON0.PNG (144x80) for PROFGE. Run: python make_icons.py"""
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


# one GE frame cut into three passes; each pass split into its vertex part (dark) and fill part (light)
PASSES = [  # (share of the frame, vertex share of the pass, colour)
    (0.48, 0.06, (255, 160, 40)),   # fill-bound quads
    (0.30, 0.70, (90, 210, 140)),   # small strips: mostly vertex work
    (0.22, 0.30, (70, 150, 255)),   # sprites
]


def frame_bar(d, x, y, w, h):
    cx = x
    for share, vtx, col in PASSES:
        pw = w * share
        dark = tuple(int(c * 0.45) for c in col)
        d.rectangle([cx, y, cx + pw * vtx, y + h], fill=dark)
        d.rectangle([cx + pw * vtx, y, cx + pw - 1, y + h], fill=col)
        cx += pw
    d.rectangle([x - 1, y - 1, x + w, y + h + 1], outline=(200, 205, 220))


def markers(d, x, y, w, h):
    cx = x
    for share, _, _ in PASSES:
        d.polygon([(cx - 3, y), (cx + 3, y), (cx, y + h)], fill=(240, 240, 255))
        cx += w * share


icon = Image.new("RGB", (144, 80), (16, 20, 32))
d = ImageDraw.Draw(icon)
d.text((8, 5), "PROFGE", font=font(16), fill=(240, 240, 255))
d.text((84, 9), "pass", font=font(11), fill=(150, 160, 190))
markers(d, 8, 30, 128, 6)
frame_bar(d, 8, 38, 128, 16)
d.text((8, 60), "vtx | fill  per pass", font=font(10), fill=(190, 200, 225))
icon.save(os.path.join(HERE, "ICON0.PNG"))
