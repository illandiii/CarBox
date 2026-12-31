"""Draws the CarBox logo from its geometry: SVG sources, the PNG files the app shows and the round tile.

    python tools/make_logo.py

Every shape is a list of polygons. The first is the outline, the others are cut out of it.
Change a letter or a colour here and run it again, nothing else has to be edited.
"""
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

ASSETS = Path(__file__).resolve().parent.parent / "package/carbox/assets"
YELLOW, RIDGE, INK, WHITE = "#F2B705", "#DBA400", "#15181B", "#FFFFFF"
STEEL, GLASS = "#5A626A", "#3A434B"


def rect(x0, y0, x1, y1, c=0):
    if not c:
        return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    return [(x0 + c, y0), (x1 - c, y0), (x1, y0 + c), (x1, y1 - c), (x1 - c, y1), (x0 + c, y1), (x0, y1 - c), (x0, y0 + c)]


# Letters 100 high, cut like the stencils on a container: straight, heavy, corners taken off.
LETTERS = {
    "B": (80, [[(0, 0), (62, 0), (77, 15), (77, 38), (67, 49), (80, 62), (80, 84), (64, 100), (0, 100)],
               rect(27, 23, 51, 39, 3), rect(27, 60, 54, 77, 3)]),
    "O": (82, [rect(0, 0, 82, 100, 17), rect(28, 25, 54, 75, 5)]),
    "X": (88, [[(0, 0), (31, 0), (44, 27), (57, 0), (88, 0), (61, 50), (88, 100), (57, 100), (44, 73), (31, 100),
                (0, 100), (27, 50)]]),
    "C": (78, [[(17, 0), (78, 0), (78, 26), (33, 26), (28, 31), (28, 69), (33, 74), (78, 74), (78, 100), (17, 100),
                (0, 83), (0, 17)]]),
    "A": (84, [[(0, 100), (0, 20), (20, 0), (64, 0), (84, 20), (84, 100), (56, 100), (56, 77), (28, 77), (28, 100)],
               rect(28, 25, 56, 54, 4)]),
    "R": (82, [[(0, 0), (64, 0), (79, 15), (79, 47), (65, 60), (82, 100), (52, 100), (38, 65), (28, 65), (28, 100),
                (0, 100)], rect(28, 24, 52, 43, 3)]),
}


def move(polys, dx, dy, k=1.0):
    return [[(x * k + dx, y * k + dy) for x, y in p] for p in polys]


def word(text, x, y, gap=11):
    out = []
    for ch in text:
        wide, polys = LETTERS[ch]
        out.append(move(polys, x, y))
        x += wide + gap
    return out, x - gap


def wordmark(box, inside, rest):
    """CAR in front of BOX, which is a container. Returns (width, height, shapes)."""
    letters, end = word("CAR", 0, 26)
    shapes = [(rest, p) for p in letters]
    left = end + 16
    letters, end = word("BOX", left + 24, 26)
    right = end + 24
    shapes += [(box, [rect(left, 0, right, 152, 10)])]
    # The four corner fittings.
    shapes += [(inside, [rect(x, y, x + 20, y + 7, 2)]) for x in (left + 12, right - 32) for y in (8, 137)]
    shapes += [(inside, p) for p in letters]
    return right, 152, shapes


def mark():
    """The tile: a car that comes out of a container, in a circle."""
    s = [("circle", YELLOW, (128, 128, 128))]
    s += [(RIDGE, [rect(x, 0, x + 9, 256)]) for x in range(8, 256, 22)]
    s += [(INK, [rect(52, 50, 204, 214, 12)])]
    s += [(YELLOW, [rect(64, 62, 192, 202, 6)]), (INK, [rect(70, 68, 186, 202)])]
    car = [
        (WHITE, [[(96, 104), (160, 104), (176, 138), (80, 138)]]),
        (GLASS, [[(102, 111), (154, 111), (166, 137), (90, 137)]]),
        (STEEL, [rect(70, 172, 96, 204, 6)]), (STEEL, [rect(160, 172, 186, 204, 6)]),
        (WHITE, [[(76, 134), (180, 134), (194, 148), (194, 178), (186, 186), (70, 186), (62, 178), (62, 148)]]),
        (YELLOW, [[(72, 146), (102, 150), (102, 160), (72, 158)]]),
        (YELLOW, [[(184, 146), (154, 150), (154, 160), (184, 158)]]),
        (INK, [rect(108, 160, 148, 176, 5)]),
    ]
    return 256, 256, s + car


def svg(path, w, h, shapes, round_cut=False):
    rows = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w:g} {h:g}">']
    if round_cut:
        rows.append('<clipPath id="c"><circle cx="128" cy="128" r="128"/></clipPath><g clip-path="url(#c)">')
    for s in shapes:
        if s[0] == "circle":
            x, y, r = s[2]
            rows.append(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{s[1]}"/>')
            continue
        d = "".join("M" + "L".join(f"{x:g} {y:g}" for x, y in p) + "Z" for p in s[1])
        rows.append(f'<path fill="{s[0]}" fill-rule="evenodd" d="{d}"/>')
    rows += ["</g></svg>" if round_cut else "</svg>"]
    path.write_text("\n".join(rows) + "\n", encoding="utf-8")


def png(path, w, h, shapes, high, round_cut=False, around=None):
    k, over = high / h, 6
    size = (round(w * k), high)
    big = (size[0] * over, size[1] * over)
    f = k * over
    im = Image.new("RGBA", big, (0, 0, 0, 0))
    for s in shapes:
        mask = Image.new("L", big, 0)
        d = ImageDraw.Draw(mask)
        if s[0] == "circle":
            x, y, r = (v * f for v in s[2])
            d.ellipse([x - r, y - r, x + r, y + r], fill=255)
            fill = s[1]
        else:
            fill = s[0]
            for i, p in enumerate(s[1]):
                d.polygon([(x * f, y * f) for x, y in p], fill=0 if i else 255)
        im.paste(Image.new("RGBA", big, fill), (0, 0), mask)
    if round_cut:
        mask = Image.new("L", big, 0)
        ImageDraw.Draw(mask).ellipse([1, 1, big[0] - 2, big[1] - 2], fill=255)
        im.putalpha(ImageChops.multiply(im.getchannel("A"), mask))
    # Scale colour and cover apart, so that no dark edge appears around the shapes.
    alpha = im.getchannel("A").resize(size, Image.LANCZOS)
    solid = im.convert("RGBa").resize(size, Image.LANCZOS).convert("RGBA")
    if around:
        ground = Image.new("RGBA", size, around)
        ground.paste(solid, (0, 0), alpha)
        solid = ground
    solid.putalpha(alpha)
    solid.save(path, optimize=True)
    print(path.name, size)


if __name__ == "__main__":
    logos = {
        # On the dark pages and the opening screen, and on the yellow head of a page.
        "logo": wordmark(YELLOW, INK, WHITE),
        "logo-ink": wordmark(INK, YELLOW, INK),
    }
    for name, (w, h, shapes) in logos.items():
        svg(ASSETS / f"{name}.svg", w, h, shapes)
        png(ASSETS / f"{name}.png", w, h, shapes, 152, around=INK if name == "logo-ink" else WHITE)
    w, h, shapes = mark()
    svg(ASSETS / "icon.svg", w, h, shapes, True)
    png(ASSETS / "icon.png", w, h, shapes, 256, True, around=YELLOW)
