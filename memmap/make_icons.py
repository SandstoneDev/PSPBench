"""Generates ICON0.PNG (144x80) for MEMMAP and ICON0D.PNG for MEMMAPD (build 3, the dialog test).
Run: python make_icons.py"""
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


def memory_map(d, x, y, w, h):
    # one memory bar cut into blocks of different kinds and sizes, like a memory map:
    # heap (big, blue), partition reserve (grey), volatile (orange), VRAM (purple), scratchpad (cyan)
    kinds = [(0.46, (70, 120, 220)), (0.08, (120, 125, 140)), (0.22, (240, 150, 50)),
             (0.18, (170, 90, 220)), (0.06, (60, 210, 220))]
    cx = x
    for frac, col in kinds:
        bw = w * frac
        d.rectangle([cx + 1, y + 1, cx + bw - 2, y + h - 2], fill=col)
        cx += bw
    d.rectangle([x, y, x + w, y + h], outline=(230, 235, 250), width=2)
    # address ticks under the bar
    for i in range(9):
        tx = x + w * i / 8
        d.line([tx, y + h + 2, tx, y + h + (6 if i % 4 == 0 else 4)], fill=(200, 205, 220), width=1)


def chips(d, x, y):
    # three small stacked "chips" of different colours on the right: more memory found
    for i, col in enumerate([(240, 150, 50), (170, 90, 220), (60, 210, 220)]):
        cx, cy = x + i * 5, y + i * 7
        d.rectangle([cx, cy, cx + 26, cy + 12], fill=col, outline=(20, 25, 40))
        for p in range(4):
            px = cx + 4 + p * 6
            d.line([px, cy + 12, px, cy + 15], fill=(200, 205, 220))


def make(name, title, sub, dialog):
    icon = Image.new("RGB", (144, 80), (16, 20, 32))
    d = ImageDraw.Draw(icon)
    d.text((72, 11), title, font=font(16), fill=(240, 240, 255), anchor="mm")
    memory_map(d, 10, 32, 92, 22)
    chips(d, 106, 30)
    if dialog:
        # a small system-dialog box over the memory bar: what MEMMAPD tests
        d.rectangle([34, 24, 110, 58], fill=(235, 238, 245), outline=(20, 25, 40), width=2)
        d.line([40, 34, 104, 34], fill=(90, 100, 120), width=2)
        d.line([40, 41, 92, 41], fill=(90, 100, 120), width=2)
        d.ellipse([66, 46, 78, 56], outline=(60, 110, 220), width=2)
    d.text((72 if dialog else 56, 70), sub, font=font(10), fill=(180, 190, 215), anchor="mm")
    icon.save(os.path.join(HERE, name))
    print(name, "written")


make("ICON0.PNG", "MEMMAP", "+ every byte", False)
make("ICON0D.PNG", "MEMMAPD", "dialog test", True)
