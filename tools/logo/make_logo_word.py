"""Makes cod4coop/logo-enhanced.tga: the word ENHANCED in the manner of the game's MODERN WARFARE wordmark (pale green letters, a
green glow, the old TV's scan lines), to be laid under the game's logo in the main menu. The picture is the mod's own: the six
letters are drawn here from plain strokes, and nothing of the game's logo is in the file, only numbers measured on it.

What the game's logo looks like (measured 2026-12-23 on its 512 x 128 texture, images/logo_cod2.iwi, rows from the top):
  CALL OF DUTY 4 and MODERN WARFARE both span columns 142..478; MODERN WARFARE's letters stand on rows 97..112 (cap height
  15.5), 6.7 rows under the big line. Its letters are wide: E 18 columns, N and D 20, A and O 21; upright strokes 3.8 columns,
  bars 2.8 rows; the E's middle bar is 0.6 of its width; 6 to 8 columns between two letters.
  Scan lines of period 2 rows: the letters are (224, 233, 210) on even rows and (206, 220, 181) on odd ones. The glow is green,
  about (118, 174, 114): close to the letters on every row, farther out on the odd rows only, and smeared sideways 20 to 30
  columns past the word.

The word here: its ink on the same columns 142..478, its rows a continuation of the logo's (the picture's row 0 is the logo's
row FIRST_ROW, so the scan lines run on), smaller than MODERN WARFARE as a third line.

  python -I tools/logo/make_logo_word.py                        write the file
  python -I tools/logo/make_logo_word.py --preview <logo.png> <out.png>   also the word under the game's logo, for looking only
"""
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "cod4coop", "logo-enhanced.tga")
W, H = 512, 64
FIRST_ROW = 108           # the logo's row that this picture's row 0 lies on (the logo has 128 rows; the menu overlaps the two)
TEXT = "ENHANCED"
LEFT, RIGHT = 142, 478    # the ink's first and last column: those of both lines of the game's logo
TOP = 121.5               # the word's cap top, in the logo's rows (MODERN WARFARE ends at 112.7)
CAP = 13.0                # cap height (MODERN WARFARE: 15.5)
STEM, BAR = 0.280, 0.210  # upright stroke and bar, in cap heights: 3.6 columns and 2.7 rows, nearly MODERN WARFARE's own
                          # 3.8 and 2.8 (scaled with the letters, 3.2 and 2.4, the word came out thin in a 1280 x 720 menu)
WIDTH = {"E": 1.16, "N": 1.29, "H": 1.29, "A": 1.35, "C": 1.29, "D": 1.29}  # letter widths in cap heights (C and H as D and N)
SS = 32                   # the letters are drawn SS times larger and brought down
BRIGHT = np.array([224, 233, 210], dtype=np.float32)  # the face on even rows
DARK = np.array([206, 220, 181], dtype=np.float32)    # and on odd rows
GREEN = np.array([118, 174, 114], dtype=np.float32)   # the glow
# the glow's three parts: blur across, blur down (in rows), gain before the cut at 1, strength
NEAR = (2.4, 2.0, 2.0, 0.70)
FAR = (7.0, 4.5, 3.2, 0.42)
SMEAR = (16.0, 0.8, 1.6, 0.30)
GAP = None                # columns between two letters; None: as many as put the ink on LEFT..RIGHT


def glyph(c, cap):
    """one letter as a mask, cap pixels tall"""
    w = int(round(WIDTH[c] * cap))
    s, b = STEM * cap, BAR * cap
    im = Image.new("L", (w, int(round(cap))), 0)
    d = ImageDraw.Draw(im)
    h = im.height
    r = 0.24 * cap  # the outer corner of the round letters

    def box(x0, y0, x1, y1):
        d.rectangle([x0, y0, x1 - 1, y1 - 1], fill=255)

    if c == "E":
        box(0, 0, s, h)
        box(0, 0, w, b)
        box(0, h - b, w, h)
        box(0, (h - b) / 2, 0.62 * w, (h + b) / 2)
    elif c == "H":
        box(0, 0, s, h)
        box(w - s, 0, w, h)
        box(0, (h - b) / 2, w, (h + b) / 2)
    elif c == "N":
        box(0, 0, s, h)
        box(w - s, 0, w, h)
        t = s * 1.12  # the diagonal's width along a row
        d.polygon([(0, 0), (t, 0), (w, h), (w - t, h)], fill=255)
    elif c == "A":
        top = 0.20 * w  # the flat top
        t = s * 1.10
        x0, x1 = (w - top) / 2, (w + top) / 2
        d.polygon([(0, h), (x0, 0), (x1, 0), (w, h), (w - t, h), (w / 2, b * 1.05), (t, h)], fill=255)
        y = 0.66 * h
        box(t * (1 - 0.66) + (x0 * 0.34), y, w - (t * (1 - 0.66) + (x0 * 0.34)), y + b)
    elif c in "CD":
        d.rounded_rectangle([0, 0, w - 1, h - 1], radius=r, fill=255)
        d.rounded_rectangle([s, b, w - 1 - s, h - 1 - b], radius=max(r - s * 0.8, 1), fill=0)
        if c == "D":
            box(0, 0, w / 2, b)       # the left side is square
            box(0, h - b, w / 2, h)
            box(0, 0, s, h)
        else:
            d.rectangle([w - s - 1, 0.30 * h, w, 0.70 * h], fill=0)  # open on the right, two short ends left
            box(w / 2, 0, w, b)       # the right ends are square
            box(w / 2, h - b, w, h)
            d.rectangle([w - s, b, w, 0.30 * h - 1], fill=255)
            d.rectangle([w - s, 0.70 * h + 1, w, h - b - 1], fill=255)
    return im


def word_mask(top_in_picture):
    """the word's coverage, W x H, the ink on columns LEFT..RIGHT"""
    cap = CAP * SS
    glyphs = [glyph(c, cap) for c in TEXT]
    total = sum(g.width for g in glyphs)
    gap = ((RIGHT + 1 - LEFT) * SS - total) / (len(TEXT) - 1) if GAP is None else GAP * SS
    big = Image.new("L", (W * SS, H * SS), 0)
    x = LEFT * SS
    for g in glyphs:
        big.paste(g, (int(round(x)), int(round(top_in_picture * SS))))
        x += g.width + gap
    small = big.resize((W, H), Image.BOX)
    print("ENHANCED: cap %.1f rows, %.1f columns between letters, letters %s columns" % (CAP, gap / SS,
        "/".join("%.0f" % (g.width / SS) for g in glyphs[:6])))
    return small.filter(ImageFilter.GaussianBlur(0.45))  # the game's letters are this soft


def blur_xy(a, sx, sy):
    """a Gaussian blur with its own width each way"""
    def kernel(s):
        n = max(1, int(s * 3.5))
        k = np.exp(-0.5 * (np.arange(-n, n + 1) / s) ** 2)
        return k / k.sum()
    kx, ky = kernel(sx), kernel(sy)
    a = np.apply_along_axis(lambda r: np.convolve(r, kx, mode="same"), 1, a)
    return np.apply_along_axis(lambda c: np.convolve(c, ky, mode="same"), 0, a)


def build():
    mask = word_mask(TOP - FIRST_ROW)
    m = np.array(mask, dtype=np.float32) / 255.0
    rows = (np.arange(H) + FIRST_ROW) % 2            # the logo's row parity
    odd = rows[:, None].astype(np.float32)
    face = np.where(odd[:, :, None] > 0, DARK, BRIGHT)
    stripe = 0.15 + 0.85 * odd
    near = np.clip(blur_xy(m, NEAR[0], NEAR[1]) * NEAR[2], 0, 1) * NEAR[3]             # the halo close to the letters, on every row
    far = np.clip(blur_xy(m, FAR[0], FAR[1]) * FAR[2], 0, 1) * FAR[3] * stripe          # the glow farther out, on the odd rows
    smear = np.clip(blur_xy(m, SMEAR[0], SMEAR[1]) * SMEAR[2], 0, 1) * SMEAR[3] * stripe  # and its sideways smear
    ga = 1 - (1 - near) * (1 - far) * (1 - smear)
    # nothing at the picture's edges: the glow fades out over the last columns and the first rows
    fade_x = np.clip(np.minimum(np.arange(W), W - 1 - np.arange(W)) / 14.0, 0, 1)
    fade_y = np.clip(np.minimum(np.arange(H), H - 1 - np.arange(H)) / 8.0, 0, 1)
    ga = ga * fade_x[None, :] * fade_y[:, None]
    num = face * m[:, :, None] + GREEN * (ga * (1 - m))[:, :, None]
    a = np.clip(m + ga * (1 - m), 0, 1)
    rgb = num / np.maximum(a, 1e-4)[:, :, None]
    return Image.fromarray(np.dstack([rgb, a * 255]).clip(0, 255).astype(np.uint8), "RGBA")


def write_tga(img, path):
    bgra = np.array(img)[:, :, [2, 1, 0, 3]]
    with open(path, "wb") as f:
        f.write(struct.pack("<BBBHHBHHHHBB", 0, 0, 2, 0, 0, 0, 0, 0, W, H, 32, 8 | 0x20))  # uncompressed, 32 bits, top-left origin
        f.write(bgra.tobytes())


def main():
    img = build()
    write_tga(img, OUT)
    print("wrote", os.path.normpath(OUT))
    if "--preview" in sys.argv:
        at = sys.argv.index("--preview")
        logo = Image.open(sys.argv[at + 1]).convert("RGBA")
        both = Image.new("RGBA", (W, FIRST_ROW + H), (0, 0, 0, 0))
        both.alpha_composite(logo)
        both.alpha_composite(img, (0, FIRST_ROW))
        bg = Image.new("RGBA", both.size, (14, 16, 14, 255))
        bg.alpha_composite(both)
        bg.convert("RGB").save(sys.argv[at + 2])
    return 0


if __name__ == "__main__":
    sys.exit(main())
