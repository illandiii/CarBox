"""Draws the tile of the app and cuts the photo of a car for its card.

    python tools/make_art.py icon
    python tools/make_art.py photo <picture> <model> [left top right bottom]
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ASSETS = Path(__file__).resolve().parent.parent / "package/carbox/assets"
YELLOW, RIDGE, DARK, INK = (242, 183, 5), (214, 158, 0), (168, 120, 0), (21, 24, 27)


def icon(size=256, k=4):
    s = size * k
    im = Image.new("RGB", (s, s), INK)
    d = ImageDraw.Draw(im)
    u = s / 256
    box = lambda x0, y0, x1, y1, c, r=0: d.rounded_rectangle([x0 * u, y0 * u, x1 * u, y1 * u], r * u, fill=c)
    # A container seen from its open end, a car in it.
    box(26, 44, 230, 212, YELLOW, 10)
    for x in range(40, 226, 18):
        box(x, 50, x + 6, 206, RIDGE)
    box(52, 68, 204, 212, DARK, 4)
    box(58, 74, 198, 212, INK)
    # The car from the front: roof, body, lights, wheels.
    d.polygon([(x * u, y * u) for x, y in ((98, 124), (158, 124), (172, 152), (84, 152))], fill=(255, 255, 255))
    d.polygon([(x * u, y * u) for x, y in ((103, 130), (153, 130), (163, 151), (93, 151))], fill=(58, 67, 75))
    box(72, 148, 184, 186, (255, 255, 255), 9)
    box(80, 158, 104, 168, YELLOW, 4)
    box(152, 158, 176, 168, YELLOW, 4)
    box(112, 164, 144, 178, INK, 3)
    box(76, 180, 98, 204, (90, 98, 106), 5)
    box(158, 180, 180, 204, (90, 98, 106), 5)
    box(26, 206, 230, 218, YELLOW, 4)
    im.resize((size, size), Image.LANCZOS).save(ASSETS / "icon.png", optimize=True)


def photo(path, model, crop=None):
    im = Image.open(path).convert("RGB")
    if crop:
        im = im.crop(tuple(map(int, crop)))
    im.thumbnail((1024, 1024), Image.LANCZOS)
    (ASSETS / "cars").mkdir(parents=True, exist_ok=True)
    im.save(ASSETS / "cars" / f"{model}.jpg", quality=90, optimize=True)
    print(im.size)


if __name__ == "__main__":
    icon() if sys.argv[1] == "icon" else photo(sys.argv[2], sys.argv[3], sys.argv[4:] or None)
