"""Makes a picture of the menu from what tests/host_test.c drew. Usage: picture.py <commands> <out.png> [font]. The letters are not the game's."""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT = sys.argv[3] if len(sys.argv) > 3 else "/usr/share/fonts/opentype/inter/Inter-Medium.otf"
S = 2  # drawn twice as big, for smooth edges
colour = lambda v: tuple(int(v) >> k & 255 for k in (0, 8, 16, 24))
out, under = Image.new("RGB", (1920 * S, 1080 * S), (30, 33, 36)), None


def room():
    """Something for the menu to stand over, in place of the game's bridge."""
    im = Image.new("RGB", (192, 108), (26, 26, 26))
    d = ImageDraw.Draw(im)
    for x in range(10, 192, 36):
        d.rectangle((x, 38, x + 26, 62), (62, 62, 62))
        d.rectangle((x + 4, 70, x + 20, 90), (38, 38, 38))
    d.rectangle((0, 8, 192, 12), (56, 56, 56))
    return im.filter(ImageFilter.GaussianBlur(4)).resize(out.size, Image.BICUBIC)


for line in Path(sys.argv[1]).read_text().splitlines():
    what, *w = line.split(" ")
    d = ImageDraw.Draw(out, "RGBA")
    f = lambda a, b: [float(v) * S for v in w[a:b]]
    if what == "backdrop":
        out = room()
    elif what == "clip":
        under, box = out.copy(), tuple(round(v) for v in f(0, 4))
    elif what == "unclip":
        under.paste(out.crop(box), box[:2])
        out = under
    elif what == "rect":
        if colour(w[4])[3]:
            d.rectangle(f(0, 4), colour(w[4]))
        if colour(w[5])[3]:
            d.rectangle(f(0, 4), None, colour(w[5]), round(float(w[6]) * S))
    elif what == "lines":
        d.line(f(2, None), colour(w[0]), round(float(w[1]) * S))
    elif what == "polygon":
        d.polygon(f(1, None), colour(w[0]))
    elif what == "circle":
        x, y, r = f(0, 3)
        d.ellipse((x - r, y - r, x + r, y + r), colour(w[3]) if colour(w[3])[3] else None, colour(w[4]), round(float(w[5]) * S))
    elif what == "text":
        x, y, size = f(0, 3)
        font = ImageFont.truetype(FONT, size * 0.98)
        d.text((x, y + size * 0.36), " ".join(w[6:]), colour(w[5]), font, {"0": "ls", "1": "ms", "2": "rs"}[w[4]], stroke_width=1 if w[3] == "1" else 0)
    elif what == "image":
        x0, y0, x1, y1 = (round(v) for v in f(0, 4))
        im = Image.open(Path(" ".join(w[4:]) or ".") / "preview.png").convert("RGBA").resize((x1 - x0, y1 - y0), Image.LANCZOS)
        out.paste(im, (x0, y0), im)
out.resize((1920, 1080), Image.LANCZOS).save(sys.argv[2])
