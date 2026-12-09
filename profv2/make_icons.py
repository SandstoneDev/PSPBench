"""Generates ICON0.PNG (144x80) for PROFV2. Run: python make_icons.py"""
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


def flame(d, x, y, w):
    # a small flame graph: nested zones, the profiler's view of a frame
    rows = [
        [(0.00, 1.00, (90, 120, 200))],
        [(0.00, 0.55, (240, 150, 50)), (0.57, 0.92, (90, 200, 140))],
        [(0.02, 0.40, (230, 90, 80)), (0.60, 0.75, (200, 200, 90))],
        [(0.05, 0.22, (170, 90, 220))],
    ]
    h = 8
    for r, row in enumerate(rows):
        yy = y - r * (h + 1)
        for a, b, col in row:
            d.rectangle([x + w * a, yy, x + w * b - 1, yy + h], fill=col)


def calipers(d, x, y):
    # a measuring bracket with ticks under the graph: calibration
    d.line([x, y, x + 120, y], fill=(230, 235, 250), width=2)
    d.line([x, y - 4, x, y + 4], fill=(230, 235, 250), width=2)
    d.line([x + 120, y - 4, x + 120, y + 4], fill=(230, 235, 250), width=2)
    for i in range(1, 12):
        tx = x + i * 10
        d.line([tx, y, tx, y + (3 if i % 5 else 5)], fill=(200, 205, 220), width=1)


icon = Image.new("RGB", (144, 80), (16, 20, 32))
d = ImageDraw.Draw(icon)
d.text((72, 10), "PROFV2", font=font(16), fill=(240, 240, 255), anchor="mm")
flame(d, 12, 50, 120)
calipers(d, 12, 63)
# a verdict badge: the profiler names the wall
d.rounded_rectangle([104, 18, 138, 32], radius=4, fill=(90, 200, 140))
d.text((121, 25), "CPU", font=font(10), fill=(16, 20, 32), anchor="mm")
d.text((72, 73), "profiler v2 prototype", font=font(9), fill=(180, 190, 215), anchor="mm")
icon.save(os.path.join(HERE, "ICON0.PNG"))
print("ICON0.PNG written")
