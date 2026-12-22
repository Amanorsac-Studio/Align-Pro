"""Draws installer/art (icon.ico and the wizard bitmaps) from the Align Pro mark.
Same geometry as the store icon (images/apps/alignpro/icon.svg, 24-unit grid).
Run from the repo root: python scripts/make-installer-art.py  (needs Pillow)"""
from PIL import Image, ImageDraw, ImageFont

BLUE, GREEN = (46, 155, 240, 255), (74, 222, 128, 255)
GROUND, TEXT, DIM = (11, 18, 32), (255, 255, 255), (154, 167, 184)

def mark(size, ground=None):
    n = size * 4
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    if ground:
        d.rounded_rectangle((0, 0, n - 1, n - 1), n * 0.2, fill=ground + (255,))
    k = n / 24 * (0.82 if ground else 1.0)
    c = n / 2
    def ring(r, w, col):
        o = (r + w / 2) * k
        d.ellipse((c - o, c - o, c + o, c + o), outline=col, width=max(1, round(w * k)))
    ring(9.2, 1.6, (27, 80, 126, 255))
    ring(4.4, 1.6, BLUE)
    w = 1.7 * k
    for dx, dy in ((0, -1), (0, 1), (-1, 0), (1, 0)):
        a, b = 10.4 * k, 6.2 * k
        d.line((c + dx * a, c + dy * a, c + dx * b, c + dy * b), fill=BLUE, width=round(w))
        for r in (a, b):
            d.ellipse((c + dx * r - w / 2, c + dy * r - w / 2, c + dx * r + w / 2, c + dy * r + w / 2), fill=BLUE)
    r = 1.7 * k
    d.ellipse((c - r, c - r, c + r, c + r), fill=GREEN)
    return img.resize((size, size), Image.LANCZOS)

def font(name, px):
    return ImageFont.truetype(f"C:/Windows/Fonts/{name}", px)

sizes = [16, 24, 32, 48, 64, 128, 256]
mark(256, GROUND).save("installer/art/icon.ico", sizes=[(s, s) for s in sizes],
                       append_images=[mark(s, GROUND) for s in sizes[:-1]])

big = Image.new("RGB", (497, 942), GROUND)
m = mark(210)
big.paste(m, (143, 230), m)
d = ImageDraw.Draw(big)
f = font("segoeuib.ttf", 52)
x = (497 - d.textlength("ALIGN PRO", f)) / 2
d.text((x, 480), "ALIGN ", TEXT, f)
d.text((x + d.textlength("ALIGN ", f), 480), "PRO", BLUE[:3], f)
for y, s, px in ((560, "MIC PHASE & TIME ALIGNMENT", 20), (860, "Amanorsac Studio", 22)):
    f = font("segoeui.ttf", px)
    d.text(((497 - d.textlength(s, f)) / 2, y), s, DIM, f)
big.save("installer/art/wizard-large.bmp")

small = Image.new("RGB", (138, 138), GROUND)
m = mark(100)
small.paste(m, (19, 19), m)
small.save("installer/art/wizard-small.bmp")
