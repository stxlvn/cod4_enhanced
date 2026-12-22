#!/usr/bin/env python3
"""Draws cod4coop/splash.bmp, the picture in the small window shown while the game starts (in place of IW3SP-MOD's
iw3sp_data/assets/splash_logo.bmp, which is a picture of the game's box art with the words IW3SP-MOD).

Everything in it is drawn here from numbers: a made-up piece of terrain as a briefing screen shows it (contour lines of smoothed
noise, relief shading, a map grid), two players' markers on their way to one objective, and the mod's name in the mod's own
fonts (cod4coop/fonts: objective.ttf is drawn by tools/fonts/make_objective.py, default.otf is h1-mod's, both OFL). No picture
of the game is in it. The same seed gives the same picture.

    python -I make_splash.py <out.bmp> [<preview.png>]      (needs numpy, scipy, Pillow)

The size is the game's own splash's (cod.bmp, 768 x 480): the window takes the bitmap's size.
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy.ndimage import gaussian_filter

W, H = 768, 480
S = 3  # drawn at S times the size and scaled down: smooth lines without an anti-aliasing rasterizer
SEED = 1911  # (chosen by eye among a few)
FONTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "cod4coop", "fonts")

GREEN = (96, 232, 150)      # the lines of the map
BRIGHT = (206, 255, 220)    # the players, the name
AMBER = (255, 190, 84)      # the objective
OBJ = (548, 150)            # the objective's place
P1 = (236, 232)             # the two players' places
P2 = (640, 296)


def terrain(rng):
    """The height of the ground, 0..1, at the drawing size."""
    hs, ws = H * S, W * S
    h = np.zeros((hs, ws))
    for sigma, amp in ((120, 1.0), (56, 0.55), (26, 0.26), (12, 0.11)):
        n = gaussian_filter(rng.standard_normal((hs, ws)), sigma * S, mode="reflect")
        h += amp * n / n.std()
    y, x = np.mgrid[0:hs, 0:ws] / S
    # the objective sits on a hill, and a valley runs between the two players' ways
    h += 1.5 * np.exp(-(((x - OBJ[0]) / 95) ** 2 + ((y - OBJ[1]) / 80) ** 2))
    h -= 0.9 * np.exp(-(((x - 395) / 130) ** 2 + ((y - 330) / 70) ** 2))
    h = (h - h.min()) / (h.max() - h.min())
    return h, x, y


def contour_alpha(h, step, width, every=1, offset=0):
    """Lines of equal height, step apart, width pixels wide (of the final picture), as an alpha of 0..1."""
    gy, gx = np.gradient(h)
    grad = np.sqrt(gx * gx + gy * gy) + 1e-9
    v = h / step
    k = np.round(v)
    dist = np.abs(v - k) * step / grad  # in drawing pixels
    a = np.clip(0.5 + width * S / 2 - dist, 0, 1)
    if every > 1:
        a = a * ((k.astype(int) - offset) % every == 0)
    return a


def font(name, px):
    return ImageFont.truetype(os.path.join(FONTS, name), int(round(px * S)))


def text(draw, xy, s, f, fill, tracking=0.0, anchor="l"):
    """A line of text with the letters tracking pixels apart; xy is its left (or right, or middle) end on the baseline."""
    widths = [draw.textlength(c, font=f) for c in s]
    total = sum(widths) + tracking * S * (len(s) - 1)
    x = xy[0] * S - (total if anchor == "r" else total / 2 if anchor == "m" else 0)
    for c, w in zip(s, widths):
        draw.text((x, xy[1] * S), c, font=f, fill=fill, anchor="ls")
        x += w + tracking * S
    return total / S


def bezier(p0, p1, p2, p3, n=160):
    t = np.linspace(0, 1, n)[:, None]
    p0, p1, p2, p3 = (np.array(p, dtype=float) for p in (p0, p1, p2, p3))
    return (1 - t) ** 3 * p0 + 3 * (1 - t) ** 2 * t * p1 + 3 * (1 - t) * t * t * p2 + t ** 3 * p3


def dashed(draw, pts, fill, width, dash, gap):
    """A broken line along the points, dash and gap in final pixels."""
    seg = np.sqrt(((pts[1:] - pts[:-1]) ** 2).sum(axis=1))
    along = np.concatenate(([0], np.cumsum(seg)))
    pos = 0.0
    while pos < along[-1]:
        end = min(pos + dash, along[-1])
        idx = np.where((along >= pos) & (along <= end))[0]
        line = [tuple(np.array([np.interp(pos, along, pts[:, 0]), np.interp(pos, along, pts[:, 1])]) * S)]
        line += [tuple(pts[i] * S) for i in idx]
        line.append(tuple(np.array([np.interp(end, along, pts[:, 0]), np.interp(end, along, pts[:, 1])]) * S))
        draw.line(line, fill=fill, width=max(1, int(round(width * S))), joint="curve")
        pos = end + gap


def player(draw, at, heading, label, label_side):
    """A player on the map: an arrow in a ring and a tag with the player's number."""
    x, y = at[0] * S, at[1] * S
    r = 12.5 * S
    draw.ellipse((x - r, y - r, x + r, y + r), outline=BRIGHT + (235,), width=int(1.6 * S))
    r2 = 19 * S
    for a0 in (20, 110, 200, 290):  # the ring's four marks
        draw.arc((x - r2, y - r2, x + r2, y + r2), a0, a0 + 50, fill=BRIGHT + (120,), width=int(1.0 * S))
    c, s_ = math.cos(heading), math.sin(heading)

    def rot(px, py):
        return (x + (px * c - py * s_) * S, y + (px * s_ + py * c) * S)

    draw.polygon([rot(8.5, 0), rot(-6, -6.2), rot(-2.6, 0), rot(-6, 6.2)], fill=BRIGHT + (255,))
    # the tag
    f = font("defaultBold.otf", 13)
    w = draw.textlength(label, font=f) + 12 * S
    lx = x + (24 * S if label_side > 0 else -24 * S - w)
    ly = y - 27 * S
    draw.line([(x + label_side * 10 * S, y - 9 * S), (x + label_side * 20 * S, ly + 17 * S), (lx + (0 if label_side > 0 else w), ly + 17 * S)],
              fill=BRIGHT + (170,), width=int(1.0 * S))
    draw.rectangle((lx, ly, lx + w, ly + 17 * S), fill=(8, 22, 15, 215), outline=BRIGHT + (200,), width=int(1.0 * S))
    draw.text((lx + 6 * S, ly + 13.2 * S), label, font=f, fill=BRIGHT + (255,), anchor="ls")


def objective(draw, at):
    x, y = at[0] * S, at[1] * S
    for r, a in ((34, 150), (58, 85), (84, 45)):
        rr = r * S
        draw.ellipse((x - rr, y - rr, x + rr, y + rr), outline=AMBER + (a,), width=int(1.0 * S))
    d = 9 * S
    draw.polygon([(x, y - d), (x + d, y), (x, y + d), (x - d, y)], outline=AMBER + (255,), width=int(1.8 * S))
    d = 3.2 * S
    draw.polygon([(x, y - d), (x + d, y), (x, y + d), (x - d, y)], fill=AMBER + (255,))
    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):  # the cross's four arms, outside the diamond
        draw.line([(x + dx * 14 * S, y + dy * 14 * S), (x + dx * 26 * S, y + dy * 26 * S)], fill=AMBER + (230,), width=int(1.4 * S))
    b = 21 * S
    q = 7 * S
    for sx in (-1, 1):  # the box's four corners
        for sy in (-1, 1):
            draw.line([(x + sx * b, y + sy * (b - q)), (x + sx * b, y + sy * b), (x + sx * (b - q), y + sy * b)], fill=AMBER + (200,), width=int(1.2 * S))


def main():
    out = sys.argv[1]
    rng = np.random.default_rng(SEED)
    h, x, y = terrain(rng)
    hs, ws = h.shape

    # the ground: darker low, lighter high, lit from the upper left
    gy, gx = np.gradient(gaussian_filter(h, 3 * S))
    shade = -(gx * 0.7 + gy * 0.7)
    shade = np.clip(shade / np.percentile(np.abs(shade), 99), -1, 1)
    lo, hi = np.array([3.0, 8.0, 6.0]), np.array([13.0, 37.0, 25.0])
    img = lo + (hi - lo) * (h[..., None] ** 1.3) + shade[..., None] * np.array([5.0, 15.0, 10.0])

    # where the eye goes: the map is lit around the objective and the two players, dim at the edges and under the name
    focus = np.exp(-(((x - 470) / 330) ** 2 + ((y - 190) / 190) ** 2))
    band = np.clip((y - 296) / 120, 0, 1) ** 1.2  # the strip of the name, at the bottom
    img *= (0.42 + 0.78 * focus)[..., None]

    lines = 0.30 * contour_alpha(h, 1 / 26, 0.85) + 0.42 * contour_alpha(h, 1 / 26, 1.25, every=5)
    lines *= 0.30 + 0.90 * focus
    grid = np.zeros_like(h)
    cell = 48
    gxm = np.abs((x + cell / 2) % cell - cell / 2)
    gym = np.abs((y + cell / 2) % cell - cell / 2)
    grid += 0.085 * (np.clip(0.75 - gxm, 0, 1) + np.clip(0.75 - gym, 0, 1))
    cross = (np.clip(0.9 - gxm, 0, 1) * (gym < 5) + np.clip(0.9 - gym, 0, 1) * (gxm < 5))
    grid += 0.34 * np.clip(cross, 0, 1)
    lines = np.clip(lines + grid * (0.35 + 0.65 * focus), 0, 1)
    img += lines[..., None] * np.array(GREEN, dtype=float) * 0.92

    # a sweep around the objective, as a radar's: a wedge that fades behind its leading edge
    ang = (np.degrees(np.arctan2(y - OBJ[1], x - OBJ[0])) - 28) % 360
    dist = np.sqrt((x - OBJ[0]) ** 2 + (y - OBJ[1]) ** 2)
    sweep = np.clip(1 - ang / 62, 0, 1) ** 2.2 * np.clip(1 - dist / 230, 0, 1) * (dist > 9)
    img += sweep[..., None] * np.array(GREEN, dtype=float) * 0.20

    img *= (1 - 0.80 * band)[..., None]
    base = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGB").convert("RGBA")

    # the marks: drawn on their own layer, which also gives their glow
    layer = Image.new("RGBA", (ws, hs), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    way1 = bezier((-10, 150), (90, 150), (150, 262), P1)
    way2 = bezier((778, 388), (720, 370), (690, 330), P2)
    for way in (way1, way2):
        d.line([tuple(p * S) for p in way], fill=BRIGHT + (150,), width=int(1.5 * S), joint="curve")
    dashed(d, bezier(P1, (330, 196), (420, 236), (OBJ[0] - 30, OBJ[1] + 16))[10:], BRIGHT + (165,), 1.4, 7, 6)
    dashed(d, bezier(P2, (600, 262), (610, 210), (OBJ[0] + 22, OBJ[1] + 26))[14:], BRIGHT + (165,), 1.4, 7, 6)
    objective(d, OBJ)
    player(d, P1, math.atan2(-0.42, 1.0), "P1", -1)
    player(d, P2, math.atan2(-1.0, -0.62), "P2", 1)

    # the grid's letters and numbers along the top and the left
    f = font("default.otf", 8.5)
    for i in range(W // cell):
        text(d, (i * cell + cell / 2, 13), chr(ord("A") + i), f, GREEN + (120,), anchor="m")
    for j in range(1, H // cell - 3):
        text(d, (9, j * cell + cell / 2 + 3), "%02d" % j, f, GREEN + (120,))
    f = font("default.otf", 9.5)
    text(d, (OBJ[0] + 30, OBJ[1] - 27), "OBJECTIVE", f, AMBER + (235,), tracking=1.6)

    # the corners of the frame
    m, q = 7, 20
    for sx, sy in ((0, 0), (1, 0), (0, 1), (1, 1)):
        cx, cy = (W - m if sx else m) * S, (H - m if sy else m) * S
        d.line([(cx, cy + (-q if sy else q) * S), (cx, cy), (cx + (-q if sx else q) * S, cy)], fill=GREEN + (150,), width=int(1.3 * S))

    # the name
    f1 = font("default.otf", 15)
    text(d, (40, 360), "CALL OF DUTY 4: MODERN WARFARE", f1, (214, 232, 220, 235), tracking=4.1)
    name = Image.new("RGBA", (ws, hs), (0, 0, 0, 0))
    dn = ImageDraw.Draw(name)
    f2 = font("objective.ttf", 104)
    wn = text(dn, (37, 437), "ENHANCED", f2, BRIGHT + (255,), tracking=5.5)
    f3 = font("defaultBold.otf", 12.5)
    d.line([(40 * S, 448.5 * S), ((37 + wn) * S, 448.5 * S)], fill=GREEN + (120,), width=int(1.0 * S))
    text(d, (40, 465), "CO-OP FOR TWO", f3, AMBER + (255,), tracking=2.6)
    f4 = font("default.otf", 12.5)
    text(d, (176, 465), "ONLINE  /  SPLIT SCREEN", f4, (214, 232, 220, 215), tracking=2.2)
    text(d, (W - 40, 465), "BUILT ON IW3SP-MOD", font("default.otf", 10), (214, 232, 220, 130), tracking=1.8, anchor="r")

    # the glow: the marks' and the name's own light, blurred, under them (the game's objective text glows the same way)
    glow = Image.alpha_composite(layer, name)
    r_, g_, b_, a_ = glow.split()
    soft = Image.merge("RGBA", (r_, g_, b_, a_.filter(ImageFilter.GaussianBlur(5.5 * S)).point(lambda v: int(v * 0.55))))
    wide = Image.merge("RGBA", (r_, g_, b_, a_.filter(ImageFilter.GaussianBlur(16 * S)).point(lambda v: int(v * 0.35))))
    name_glow = name.split()[3].filter(ImageFilter.GaussianBlur(9 * S)).point(lambda v: int(v * 0.85))
    green = Image.new("RGBA", (ws, hs), (40, 255, 120, 0))
    green.putalpha(name_glow)
    for part in (wide, soft, green, layer, name):
        base = Image.alpha_composite(base, part)

    small = np.asarray(base.convert("RGB").resize((W, H), Image.LANCZOS), dtype=float)
    yy, xx = np.mgrid[0:H, 0:W]
    small *= np.where(yy % 2 == 1, 0.905, 1.0)[..., None]  # a screen's lines
    r = np.sqrt(((xx - W / 2) / (W / 2)) ** 2 + ((yy - H / 2) / (H / 2)) ** 2)
    small *= (1 - 0.38 * np.clip(r - 0.35, 0, 2) ** 1.8)[..., None]  # darker corners
    small += rng.standard_normal((H, W, 1)) * 2.2  # grain
    final = Image.fromarray(np.clip(small, 0, 255).astype(np.uint8), "RGB")
    final.save(out, "BMP")
    if len(sys.argv) > 2:
        final.save(sys.argv[2], "PNG")
    print("wrote %s (%d x %d, 24-bit)" % (out, W, H))


if __name__ == "__main__":
    main()
