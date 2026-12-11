#!/usr/bin/env python3
"""Draws cod4coop/fonts/objective.ttf, the font of the Russian game's in-level text (fonts/objectiveFont): level titles,
objectives, "game saved", weapon names.

The English game draws that text with a squarish stroke font that has no Cyrillic. This one is drawn here from nothing but
strokes (no outline of any other font is used), in the same manner: one stroke width, rounded corners, stems that break into
diagonals (A, V, X), serifs on i and l, short descenders. Latin, digits, punctuation and Cyrillic of Windows-1251; a
character that is not here is drawn by the module with its fallback face.

    python make_objective.py <out.ttf>            (needs fontTools)
"""
import math
import os
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spacing

EM = 1000
CAP = 700   # capital height
XH = 478    # x-height
ASC = 715   # b d h k l
DESC = -122  # p q y: short, as in the English font
SB = 110    # room beside a straight stem

# ---- strokes ---------------------------------------------------------------------------------------------------------


def sub(a, b):
    return a[0] - b[0], a[1] - b[1]


def unit(v):
    d = math.hypot(*v)
    return v[0] / d, v[1] / d


def line_cross(p, u, q, v):
    """Where the line through p along u meets the one through q along v."""
    d = u[0] * v[1] - u[1] * v[0]
    t = ((q[0] - p[0]) * v[1] - (q[1] - p[1]) * v[0]) / d
    return p[0] + u[0] * t, p[1] + u[1] * t


def arc(center, radius, a0, a1):
    """Quadratic pieces [(control, end)] of an arc, at most 45 degrees each."""
    n = max(1, math.ceil(abs(a1 - a0) / (math.pi / 4) - 1e-6))
    step = (a1 - a0) / n
    out = []
    for i in range(n):
        e = a0 + step * (i + 1)
        mid = a0 + step * (i + 0.5)
        k = radius / math.cos(step / 2)
        out.append(((center[0] + k * math.cos(mid), center[1] + k * math.sin(mid)),
                    (center[0] + radius * math.cos(e), center[1] + radius * math.sin(e))))
    return out


def offset(points, closed, d):
    """The path moved by d to its left, as [(x, y)] for a line and [(control, end)] pairs for curves.

    points: (x, y) for a sharp corner, (x, y, r) for a corner rounded with radius r on the middle of the stroke."""
    n = len(points)
    seg = []  # what the pen gets: ("l", p) or ("q", c, p)
    for i in range(n):
        p = points[i][:2]
        r = points[i][2] if len(points[i]) > 2 else 0
        prev = points[i - 1][:2] if closed or i else None
        nxt = points[(i + 1) % n][:2] if closed or i < n - 1 else None
        if prev is None:
            u = unit(sub(nxt, p))
            seg.append(("l", (p[0] - u[1] * d, p[1] + u[0] * d)))
            continue
        if nxt is None:
            u = unit(sub(p, prev))
            seg.append(("l", (p[0] - u[1] * d, p[1] + u[0] * d)))
            continue
        u, v = unit(sub(p, prev)), unit(sub(nxt, p))
        turn = math.atan2(u[0] * v[1] - u[1] * v[0], u[0] * v[0] + u[1] * v[1])  # > 0: to the left
        a = (p[0] - u[1] * d, p[1] + u[0] * d)
        b = (p[0] - v[1] * d, p[1] + v[0] * d)
        if abs(turn) < 1e-6:
            seg.append(("l", a))
            continue
        side = 1 if turn > 0 else -1
        radius = r - side * d  # of the moved corner
        if r <= 0 or radius <= 1:
            seg.append(("l", line_cross(a, u, b, v)))
            continue
        t = r * math.tan(abs(turn) / 2)
        start = (p[0] - u[0] * t, p[1] - u[1] * t)
        c = (start[0] - side * u[1] * r, start[1] + side * u[0] * r)
        a0 = math.atan2(start[1] - c[1], start[0] - c[0])
        seg.append(("l", (c[0] + radius * math.cos(a0), c[1] + radius * math.sin(a0))))
        for ctrl, end in arc(c, radius, a0, a0 + turn):
            seg.append(("q", ctrl, end))
    return seg


def reverse(seg):
    """The same outline walked backwards (seg[0] is a line point)."""
    pts = [s[-1] for s in seg]
    out = [("l", pts[-1])]
    for i in range(len(seg) - 1, 0, -1):
        out.append(("q", seg[i][1], pts[i - 1]) if seg[i][0] == "q" else ("l", pts[i - 1]))
    return out


def area(seg):
    pts = [s[-1] for s in seg]
    return sum(pts[i - 1][0] * pts[i][1] - pts[i][0] * pts[i - 1][1] for i in range(len(pts))) / 2


class Glyph:
    """Contours in the glyph's own ink box: x from 0 to w. sv: width of the stems, sh: thickness of the bars."""

    def __init__(self, w, sv=128, sh=116):
        self.w, self.sv, self.sh = w, sv, sh
        self.contours = []

    # the middles of the outermost strokes
    @property
    def xl(self):
        return self.sv / 2

    @property
    def xr(self):
        return self.w - self.sv / 2

    @property
    def cx(self):
        return self.w / 2

    @property
    def hy(self):
        return self.sh / 2

    def add(self, seg, k, clockwise):
        if (area(seg) < 0) != clockwise:
            seg = reverse(seg)
        self.contours.append([tuple((p[0], p[1] / k) if isinstance(p, tuple) else p for p in s) for s in seg])

    def stroke(self, points, closed=False, sv=None, sh=None):
        """A line of the pen. The pen is sv wide and sh high: the path is stretched, stroked evenly and squeezed back."""
        sv, sh = sv or self.sv, sh or self.sh
        k = sv / sh
        pts = [(p[0], p[1] * k) + tuple(p[2:]) for p in points]
        left, right = offset(pts, closed, sv / 2), offset(pts, closed, -sv / 2)
        if closed:
            big, small = (left, right) if abs(area(left)) > abs(area(right)) else (right, left)
            self.add(big, k, True)
            self.add(small, k, False)
        else:
            self.add(left + reverse(right), k, True)
        return self

    def poly(self, *points):
        self.add([("l", p) for p in points], 1, True)
        return self

    def slant(self, x0, y0, x1, y1, width=None):
        """A diagonal cut level at both ends; x0 and x1 are its middle there."""
        width = width or self.sv
        h = width * math.hypot(x1 - x0, y1 - y0) / abs(y1 - y0) / 2
        return self.poly((x0 - h, y0), (x0 + h, y0), (x1 + h, y1), (x1 - h, y1))

    def vbar(self, x, y0, y1, sv=None):
        sv = sv or self.sv
        return self.poly((x - sv / 2, y0), (x + sv / 2, y0), (x + sv / 2, y1), (x - sv / 2, y1))

    def hbar(self, y, x0, x1, sh=None):
        sh = sh or self.sh
        return self.poly((x0, y - sh / 2), (x1, y - sh / 2), (x1, y + sh / 2), (x0, y + sh / 2))

    def dot(self, x, y, size=None):
        size = size or self.sv
        return self.poly((x - size / 2, y), (x + size / 2, y), (x + size / 2, y + size), (x - size / 2, y + size))

    def shift(self, dx, dy=0):
        self.contours = [[tuple((p[0] + dx, p[1] + dy) if isinstance(p, tuple) else p for p in s) for s in c] for c in self.contours]
        return self

    def flip(self):
        """Left to right."""
        self.contours = [reverse([tuple((self.w - p[0], p[1]) if isinstance(p, tuple) else p for p in s) for s in c]) for c in self.contours]
        return self

    def turn(self, h):
        """Upside down in a box of height h."""
        self.contours = [reverse([tuple((p[0], h - p[1]) if isinstance(p, tuple) else p for p in s) for s in c]) for c in self.contours]
        return self


GLYPHS = {}  # character -> (glyph, left bearing, right bearing)


def put(chars, g, lsb=SB, rsb=SB):
    for ch in chars:
        GLYPHS[ch] = (g, lsb, rsb)


# ---- letters: the same shapes serve as capitals (h = CAP) and as small letters (h = XH) ------------------------------
R = 92   # corners of the capitals (on the middle of the stroke)
r_ = 80  # corners of the small letters


def pen(h, w, bars=2):
    """A glyph of a capital or a small letter; bars: how many bars are stacked (three need thinner ones in a small letter)."""
    if h == CAP:
        return Glyph(w, 128, 116)
    return Glyph(w, 124, 100 if bars > 2 else 110)


def corner(h):
    return R if h == CAP else r_


def A(h=CAP, w=518):
    g = pen(h, w)
    ys = 0.60 * h
    g.stroke([(g.xl, 0), (g.xl, ys, 60), (g.cx, h - 0.075 * h + 22, 46), (g.xr, ys, 60), (g.xr, 0)])
    return g.hbar(0.33 * h, g.xl, g.xr)


def V(h=CAP, w=518):
    g = pen(h, w)
    ys = (0.40 if h == CAP else 0.46) * h
    g.stroke([(g.xl, h), (g.xl, ys, 60), (g.cx, 0.075 * h - 22 + (0 if h == CAP else 16), 46), (g.xr, ys, 60), (g.xr, h)])
    return g


def B(h=CAP, w=514):
    g, r = pen(h, w, 3), corner(h) - (0 if h == CAP else 20)
    ym = 0.515 * h
    g.vbar(g.xl, 0, h)
    g.stroke([(g.xl, h - g.hy), (g.xr, h - g.hy, r), (g.xr, ym, r), (g.xl, ym)])
    g.stroke([(g.xl, ym), (g.xr, ym, r), (g.xr, g.hy, r), (g.xl, g.hy)])
    return g


def C(h=CAP, w=514, stop=0.31):
    g, r = pen(h, w), corner(h)
    return g.stroke([(g.xr, h * (1 - stop)), (g.xr, h - g.hy, r), (g.xl, h - g.hy, r), (g.xl, g.hy, r), (g.xr, g.hy, r), (g.xr, h * stop)])


def D(h=CAP, w=516):
    g = pen(h, w)
    return g.stroke([(g.xl, g.hy), (g.xl, h - g.hy), (g.xr, h - g.hy, R + 10), (g.xr, g.hy, R + 10)], True)


def E(h=CAP, w=462, short=58):
    g = pen(h, w, 3)
    g.vbar(g.xl, 0, h)
    g.hbar(h - g.hy, 0, w).hbar(g.hy, 0, w)
    return g.hbar(0.515 * h, 0, w - short)


def F():
    g = pen(CAP, 430)
    g.vbar(g.xl, 0, CAP).hbar(CAP - g.hy, 0, 430)
    return g.hbar(0.49 * CAP, 0, 378)


def G():
    h, w = CAP, 518
    g = pen(h, w)
    return g.stroke([(g.xr, 0.70 * h), (g.xr, h - g.hy, R), (g.xl, h - g.hy, R), (g.xl, g.hy, R), (g.xr, g.hy, R), (g.xr, 0.46 * h), (0.46 * w, 0.46 * h)])


def H(h=CAP, w=518):
    g = pen(h, w)
    g.vbar(g.xl, 0, h).vbar(g.xr, 0, h)
    return g.hbar(0.5 * h, 0, w)


def I():
    g = pen(CAP, 340)
    g.vbar(g.cx, 0, CAP)
    return g.hbar(CAP - g.hy, 0, 340).hbar(g.hy, 0, 340)


def J():
    g = pen(CAP, 470)
    x = 360
    g.stroke([(x, CAP), (x, g.hy, R), (g.xl, g.hy, R), (g.xl, 0.28 * CAP)])
    return g.hbar(CAP - g.hy, 190, 470)


def K(h=CAP, w=524):
    g = pen(h, w)
    t = g.sv
    g.vbar(g.xl, 0, h)
    ym = 0.47 * h
    hx = 78 if h == CAP else 82
    xj = 0.31 * w
    g.slant(xj - 40, ym - 0.10 * h, w - hx, h, t)
    g.slant(w - hx, 0, xj + 30, ym + 0.12 * h, t)
    return g


def L():
    g = pen(CAP, 430)
    return g.vbar(g.xl, 0, CAP).hbar(g.hy, 0, 430)


def M(h=CAP, w=584):
    g = pen(h, w)
    g.vbar(g.xl, 0, h).vbar(g.xr, 0, h)
    top, deep = h - 62, (0.40 if h == CAP else 0.34) * h
    return g.stroke([(g.xl, top), (g.cx, deep), (g.xr, top)], sv=122 if h == CAP else 110, sh=122 if h == CAP else 110)


def N():
    g = pen(CAP, 522)
    g.vbar(g.xl, 0, CAP).vbar(g.xr, 0, CAP)
    return g.stroke([(g.xl, CAP - 72), (g.xr, 0.24 * CAP)])


def O(h=CAP, w=524):
    g, r = pen(h, w), corner(h) + (12 if h == CAP else 0)
    return g.stroke([(g.xl, g.hy, r), (g.xl, h - g.hy, r), (g.xr, h - g.hy, r), (g.xr, g.hy, r)], True)


def P():
    g = pen(CAP, 504)
    g.vbar(g.xl, 0, CAP)
    y = 0.40 * CAP
    return g.stroke([(g.xl, CAP - g.hy), (g.xr, CAP - g.hy, R), (g.xr, y, R), (g.xl, y)])


def Q():
    g = O()
    return g.stroke([(0.50 * g.w, 0.33 * CAP), (g.w + 22, -14)], sv=120, sh=120)


def Rr(h=CAP, w=518):
    g, r = pen(h, w, 3), corner(h) - (0 if h == CAP else 20)
    y = 0.46 * h
    g.vbar(g.xl, 0, h)
    g.stroke([(g.xl, h - g.hy), (g.xr, h - g.hy, r), (g.xr, y, r), (g.xl, y)])
    return g.stroke([(g.cx, y), (g.xr, y, r), (g.xr, 0)])


def S(h=CAP, w=514):
    g, r = pen(h, w, 3), corner(h) - (0 if h == CAP else 16)
    ym = 0.5 * h
    if h == CAP:
        return g.stroke([(g.xr, 0.70 * h), (g.xr, h - g.hy, r), (g.xl, h - g.hy, r), (g.xl, ym, r), (g.xr, ym, r), (g.xr, g.hy, r), (g.xl, g.hy, r), (g.xl, 0.30 * h)])
    return g.stroke([(w - 26, h - g.hy), (g.xl, h - g.hy, r), (g.xl, ym, r), (g.xr, ym, r), (g.xr, g.hy, r), (18, g.hy)])


def T(h=CAP, w=530):
    g = pen(h, w)
    return g.vbar(g.cx, 0, h).hbar(h - g.hy, 0, w)


def U(h=CAP, w=518):
    g, r = pen(h, w), corner(h)
    return g.stroke([(g.xl, h), (g.xl, g.hy, r), (g.xr, g.hy, r), (g.xr, h)])


def W(h=CAP, w=620):
    g = pen(h, w)
    ys, yv = 0.34 * h, 0.085 * h
    g.stroke([(g.xl, h), (g.xl, ys, 50), (0.29 * w, yv, 24), (g.cx, 0.36 * h, 10), (0.71 * w, yv, 24), (g.xr, ys, 50), (g.xr, h)], sv=118, sh=112)
    return g.vbar(g.cx, 0.33 * h, 0.74 * h, 110)


def X(h=CAP, w=518):
    g = pen(h, w)
    a = 0.27 * h
    g.stroke([(g.xl, h), (g.xl, h - a, 60), (g.xr, a, 60), (g.xr, 0)])
    return g.stroke([(g.xr, h), (g.xr, h - a, 60), (g.xl, a, 60), (g.xl, 0)])


def Y():
    g = pen(CAP, 518)
    g.stroke([(g.xl, CAP), (g.xl, 0.67 * CAP, 60), (g.cx, 0.40 * CAP, 30), (g.cx, 0)])
    return g.stroke([(g.xr, CAP), (g.xr, 0.67 * CAP, 60), (g.cx, 0.40 * CAP, 30), (g.cx, 0)])


def Z(h=CAP, w=504):
    g = pen(h, w)
    g.hbar(h - g.hy, 0, w).hbar(g.hy, 0, w)
    hx = 84
    return g.slant(hx, g.hy, w - hx, h - g.hy)


for ch, g in {"A": A(), "B": B(), "C": C(), "D": D(), "E": E(), "F": F(), "G": G(), "H": H(), "I": I(), "J": J(), "K": K(), "L": L(),
              "M": M(), "N": N(), "O": O(), "P": P(), "Q": Q(), "R": Rr(), "S": S(), "T": T(), "U": U(), "V": V(), "W": W(), "X": X(),
              "Y": Y(), "Z": Z()}.items():
    put(ch, g)

# ---- small Latin -------------------------------------------------------------------------------------------------------
LW = 484  # ink width of n, o, u...


def small_a(w=LW):
    g, r = pen(XH, w, 3), r_ - 16
    g.stroke([(34, XH - g.hy), (g.xr, XH - g.hy, r), (g.xr, 0)])
    ym = 0.515 * XH
    return g.stroke([(g.xr, ym), (g.xl, ym, r), (g.xl, g.hy, r), (g.xr, g.hy)])


def bowl(g, x_open, x_round):
    """The bowl of b d p q: from the stem, cut diagonally at its top corner, round at the far side."""
    r = r_
    return g.stroke([(x_open, g.hy), (x_round, g.hy, r), (x_round, XH - g.hy, r), (x_open, XH - g.hy)])


def small_b():
    g = pen(XH, LW)
    g.vbar(g.xl, 0, ASC)
    return bowl(g, g.xl, g.xr)


def small_d():
    g = pen(XH, LW)
    g.vbar(g.xr, 0, ASC)
    return bowl(g, g.xr, g.xl)


def small_p():
    g = pen(XH, LW)
    g.vbar(g.xl, DESC, XH)
    return bowl(g, g.xl, g.xr)


def small_q():
    g = pen(XH, LW)
    g.vbar(g.xr, DESC, XH)
    return bowl(g, g.xr, g.xl)


def small_c():
    g = C(XH, LW - 6, 0.37)
    return g


def small_e(w=LW):
    g, r = pen(XH, w, 3), r_ - 14
    ym = 0.48 * XH
    return g.stroke([(g.xl, ym), (g.xr, ym), (g.xr, XH - g.hy, r), (g.xl, XH - g.hy, r), (g.xl, g.hy, r), (w - 24, g.hy)])


def small_f():
    g = Glyph(480, 124, 110)
    x = 180
    g.stroke([(x, 0), (x, CAP - g.hy, r_), (g.xr, CAP - g.hy, r_), (g.xr, CAP - 190)])
    return g.hbar(XH - g.hy - 6, 0, 430)


def small_g():
    g = pen(XH, LW)
    g.stroke([(g.xr, XH), (g.xr, DESC + 2 + 46, r_ - 10), (30, DESC + 2 + 46)], sh=98)
    g.stroke([(g.xr, 70), (g.xl, 70, r_ - 14), (g.xl, XH - g.hy, r_ - 4), (g.xr, XH - g.hy)], sh=100)
    return g


def small_h(asc=ASC):
    g = pen(XH, LW)
    g.vbar(g.xl, 0, asc)
    return g.stroke([(g.xl, XH - g.hy), (g.xr, XH - g.hy, r_), (g.xr, 0)])


def small_i(dot=True):
    g = pen(XH, 328)
    x = 166
    g.vbar(x, 0, XH).hbar(g.hy, 0, 328).hbar(XH - g.hy, 8, x)
    return g.dot(x, ASC - 122, 122) if dot else g


def small_j(dot=True):
    g = pen(XH, 350)
    x = g.xr
    g.stroke([(x - 130, XH - g.hy), (x, XH - g.hy), (x, DESC + 51, r_), (g.xl, DESC + 51, r_), (g.xl, 80)])
    return g.dot(x, ASC - 122, 122) if dot else g


def small_k(asc=ASC, w=LW):
    g = pen(XH, w)
    g.vbar(g.xl, 0, asc)
    hx = 84
    g.slant(0.28 * w, 0.30 * XH, w - hx, XH)
    g.slant(w - hx, 0, 0.36 * w, 0.62 * XH)
    return g


def small_l():
    g = pen(XH, 328)
    x = 166
    return g.vbar(x, 0, CAP).hbar(g.hy, 0, 328).hbar(CAP - g.hy, 0, x)


def small_m():
    w = 690
    g = Glyph(w, 120, 110)
    g.vbar(g.xl, 0, XH)
    g.stroke([(g.xl, XH - g.hy), (g.cx, XH - g.hy, r_ - 10), (g.cx, 0)])
    return g.stroke([(g.xl, XH - g.hy), (g.xr, XH - g.hy, r_), (g.xr, 0)])


def small_r():
    g = pen(XH, 420)
    g.vbar(g.xl, 0, XH)
    return g.stroke([(g.xl, XH - g.hy), (g.xr, XH - g.hy, r_), (g.xr, 0.55 * XH)])


def small_t():
    g = Glyph(490, 124, 110)
    x = 158
    g.stroke([(x, CAP - 10), (x, g.hy, r_), (g.xr, g.hy, r_), (g.xr, 0.36 * XH)])
    return g.hbar(XH - g.hy - 6, 0, 420)


def small_u():
    g = pen(XH, LW)
    g.vbar(g.xr, 0, XH)
    return g.stroke([(g.xl, XH), (g.xl, g.hy, r_), (g.xr, g.hy)])


def small_y(h=XH, w=LW):
    """y and the Cyrillic u: the left arm runs into the right stem, which ends in a hook."""
    g = pen(h, w)
    if h == CAP:
        g.stroke([(g.xr, h), (g.xr, g.hy, R), (40, g.hy)])
        return g.stroke([(g.xl, h), (g.xl, 0.40 * h, R), (g.xr, 0.40 * h)])
    g.stroke([(g.xr, XH), (g.xr, DESC + 48, r_ - 10), (30, DESC + 48)], sh=98)
    return g.stroke([(g.xl, XH), (g.xl, 72, r_), (g.xr, 72)], sh=102)


for ch, g in {"a": small_a(), "b": small_b(), "c": small_c(), "d": small_d(), "e": small_e(), "f": small_f(), "g": small_g(), "h": small_h(),
              "i": small_i(), "j": small_j(), "k": small_k(), "l": small_l(), "m": small_m(), "n": small_h(XH), "o": O(XH, LW), "p": small_p(),
              "q": small_q(), "r": small_r(), "s": S(XH, LW - 6), "t": small_t(), "u": small_u(), "v": V(XH, LW + 8), "w": W(XH, 600),
              "x": X(XH, LW), "y": small_y(), "z": Z(XH, LW - 6)}.items():
    put(ch, g)

# ---- digits --------------------------------------------------------------------------------------------------------------


def one():
    g = pen(CAP, 360)
    x = 190
    g.vbar(x, 0, CAP).hbar(g.hy, 0, 360)
    return g.stroke([(34, CAP - 178), (x, CAP - 62)], sv=114, sh=114)


def two():
    g = pen(CAP, 514)
    g.hbar(g.hy, 0, g.w)
    return g.stroke([(g.xl, 0.70 * CAP), (g.xl, CAP - g.hy, R), (g.xr, CAP - g.hy, R), (g.xr, 0.56 * CAP, R), (g.xl, 0.28 * CAP, 60), (g.xl, 0)])


def three(h=CAP, w=514):
    g, r = pen(h, w, 3), corner(h) - (0 if h == CAP else 20)
    ym = 0.515 * h
    end = 0.27 * h
    if h == CAP:
        g.stroke([(g.xl, h - end + 10), (g.xl, h - g.hy, r), (g.xr, h - g.hy, r), (g.xr, ym, r), (0.36 * w, ym)])
        return g.stroke([(0.36 * w, ym), (g.xr, ym, r), (g.xr, g.hy, r), (g.xl, g.hy, r), (g.xl, end)])
    g.stroke([(22, h - g.hy), (g.xr, h - g.hy, r), (g.xr, ym, r), (0.32 * w, ym)])
    return g.stroke([(0.32 * w, ym), (g.xr, ym, r), (g.xr, g.hy, r), (14, g.hy)])


def four():
    g = pen(CAP, 530)
    x, y = 388, 0.28 * CAP
    g.vbar(x, 0, CAP)
    g.hbar(y, 0, 530)
    return g.stroke([(g.xl - 8, y - 20), (g.xl - 8, y + 60, 30), (x, CAP - 40)], sv=122, sh=122)


def five():
    g = pen(CAP, 514)
    ym = 0.58 * CAP
    g.hbar(CAP - g.hy, 0, g.w - 24)
    return g.stroke([(g.xl, CAP), (g.xl, ym), (g.xr, ym, R), (g.xr, g.hy, R), (g.xl, g.hy, R), (g.xl, 0.26 * CAP)])


def six():
    g = pen(CAP, 514)
    ym = 0.56 * CAP
    g.stroke([(g.xl, g.hy, R), (g.xl, ym, R), (g.xr, ym, R), (g.xr, g.hy, R)], True)
    return g.stroke([(g.xl, 0.3 * CAP), (g.xl, CAP - g.hy, R + 30), (g.w - 46, CAP - g.hy)])


def seven():
    g = pen(CAP, 506)
    g.hbar(CAP - g.hy, 0, g.w)
    return g.stroke([(g.xr, CAP), (g.xr, 0.74 * CAP, 60), (0.40 * g.w, 0.36 * CAP, 60), (0.40 * g.w, 0)])


def eight():
    g = pen(CAP, 518)
    ym = 0.515 * CAP
    g.stroke([(g.xl, ym, R), (g.xl, CAP - g.hy, R), (g.xr, CAP - g.hy, R), (g.xr, ym, R)], True)
    return g.stroke([(g.xl, g.hy, R), (g.xl, ym, R), (g.xr, ym, R), (g.xr, g.hy, R)], True)


for ch, g in {"0": O(), "1": one(), "2": two(), "3": three(), "4": four(), "5": five(), "6": six(), "7": seven(), "8": eight()}.items():
    put(ch, g)
nine = six()
nine.contours = six().flip().turn(CAP).contours
put("9", nine)

# ---- Cyrillic ------------------------------------------------------------------------------------------------------------


def soft(h, w, left=0):
    """The soft sign's stem and lower bowl; left: where the stem stands."""
    g, r = pen(h, w, 3), corner(h) - (0 if h == CAP else 12)
    x = left + g.sv / 2
    ym = (0.57 if h == CAP else 0.585) * h
    g.vbar(x, 0, h)
    return g.stroke([(x, ym), (g.xr, ym, r), (g.xr, g.hy, r), (x, g.hy)])


def Be():
    g = soft(CAP, 514)
    return g.hbar(CAP - g.hy, 0, 484)


def be():
    g = Glyph(LW, 124, 106)
    r = r_
    g.stroke([(g.xl, g.hy, r), (g.xl, XH - g.hy, r), (g.xr, XH - g.hy, r), (g.xr, g.hy, r)], True)
    return g.stroke([(g.xl, 0.5 * XH), (g.xl, CAP + 6 - g.hy, r + 14), (g.w - 20, CAP + 6 - g.hy)])


def Ge(h=CAP, w=446):
    g = pen(h, w)
    return g.vbar(g.xl, 0, h).hbar(h - g.hy, 0, w)


def house(g, h, x0, x1, foot):
    """The roof of De and El: a left leg that breaks inwards, a flat top, a right stem."""
    top = h - g.hy
    return g.stroke([(x0, foot), (x0, 0.52 * h, 50), (x0 + 0.34 * (x1 - x0) + 14, top, 22), (x1, top), (x1, foot)])


def De(h=CAP, w=620):
    g = pen(h, w)
    inset = 84 if h == CAP else 78
    house(g, h, inset + g.sv / 2 - 8, w - inset - g.sv / 2 + 8, g.hy)
    g.hbar(g.hy, 0, w)
    deep = -112 if h == CAP else -104
    return g.vbar(52, deep, g.sh, 104).vbar(w - 52, deep, g.sh, 104)


def El(h=CAP, w=524):
    g = pen(h, w)
    return house(g, h, g.xl, g.xr, 0)


def Zhe(h=CAP, w=720):
    g = pen(h, w)
    g.vbar(g.cx, 0, h, 116 if h == CAP else 110)
    t = 110 if h == CAP else 102
    hx = 72 if h == CAP else 76
    for s in (1, -1):
        g.slant(g.cx + s * 60, 0.36 * h, g.cx + s * (w / 2 - hx), h, t)
        g.slant(g.cx + s * (w / 2 - hx), 0, g.cx + s * 66, 0.62 * h, t)
    return g.hbar(0.49 * h, g.cx - 110, g.cx + 110, 84)


def I_(h=CAP, w=522):
    g = pen(h, w)
    g.vbar(g.xl, 0, h).vbar(g.xr, 0, h)
    return g.stroke([(g.xl, 0.24 * h), (g.xr, h - (72 if h == CAP else 62))], sv=122 if h == CAP else 112, sh=122 if h == CAP else 112)


def breve(g, top):
    """The short sign over a letter whose top is at `top`."""
    y = top + 92
    return g.stroke([(g.cx - 104, y + 76), (g.cx - 104, y, 62), (g.cx + 104, y, 62), (g.cx + 104, y + 76)], sv=84, sh=76)


def dots(g, top):
    return g.dot(g.cx - 112, top + 62, 112).dot(g.cx + 112, top + 62, 112)


def Pe(h=CAP, w=518):
    g = pen(h, w)
    return g.vbar(g.xl, 0, h).vbar(g.xr, 0, h).hbar(h - g.hy, 0, w)


def Ef():
    w = 680
    g = Glyph(w, 122, 112)
    y0, y1 = 0.15 * CAP + g.hy, CAP - 0.13 * CAP - g.hy
    g.stroke([(g.xl, y0, R), (g.xl, y1, R), (g.xr, y1, R), (g.xr, y0, R)], True)
    return g.vbar(g.cx, -8, CAP + 8)


def ef():
    w = 680
    g = Glyph(w, 118, 106)
    g.stroke([(g.xl, g.hy, r_), (g.xl, XH - g.hy, r_), (g.xr, XH - g.hy, r_), (g.xr, g.hy, r_)], True)
    return g.vbar(g.cx, DESC, XH + 150)


def Tse(h=CAP, w=518):
    g = pen(h, w + 76)
    g.vbar(g.sv / 2, 0, h).vbar(w - g.sv / 2, 0, h).hbar(g.hy, 0, w + 76)
    return g.vbar(w + 76 - 52, -112 if h == CAP else -104, g.sh, 104)


def Che(h=CAP, w=510):
    g, r = pen(h, w), corner(h)
    y = (0.42 if h == CAP else 0.38) * h
    g.vbar(g.xr, 0, h)
    return g.stroke([(g.xl, h), (g.xl, y, r), (g.xr, y)])


def Sha(h=CAP, w=690):
    g = pen(h, w)
    return g.vbar(g.xl, 0, h).vbar(g.cx, 0, h).vbar(g.xr, 0, h).hbar(g.hy, 0, w)


def Shcha(h=CAP, w=690):
    g = pen(h, w + 76)
    g.vbar(g.sv / 2, 0, h).vbar(w / 2, 0, h).vbar(w - g.sv / 2, 0, h).hbar(g.hy, 0, w + 76)
    return g.vbar(w + 76 - 52, -112 if h == CAP else -104, g.sh, 104)


def Hard(h=CAP, w=620):
    g = soft(h, w, 122)
    return g.hbar(h - g.hy, 0, 180)


def Yery(h=CAP, w=680):
    g = soft(h, w - 190)
    g.w = w
    return g.vbar(g.xr, 0, h)


def Eh(h=CAP, w=514):
    g, r = pen(h, w, 3), corner(h) - (0 if h == CAP else 14)
    stop = 0.31 if h == CAP else 0.37
    if h == CAP:
        g.stroke([(g.xl, h * (1 - stop)), (g.xl, h - g.hy, r), (g.xr, h - g.hy, r), (g.xr, g.hy, r), (g.xl, g.hy, r), (g.xl, h * stop)])
    else:
        g.stroke([(22, h - g.hy), (g.xr, h - g.hy, r), (g.xr, g.hy, r), (14, g.hy)])
    return g.hbar(0.5 * h, 0.30 * w, g.xr)


def Yu(h=CAP, w=710):
    g, r = pen(h, w), corner(h)
    g.vbar(g.xl, 0, h)
    x = 0.36 * w
    g.hbar(0.5 * h, g.xl, x)
    return g.stroke([(x, g.hy, r), (x, h - g.hy, r), (g.xr, h - g.hy, r), (g.xr, g.hy, r)], True)


def Ya(h=CAP, w=518):
    return Rr(h, w).flip()


# capitals
for ch, g in {"А": A(), "Б": Be(), "В": B(), "Г": Ge(), "Д": De(), "Е": E(), "Ж": Zhe(), "З": three(), "И": I_(), "К": K(), "Л": El(), "М": M(),
              "Н": H(), "О": O(), "П": Pe(), "Р": P(), "С": C(), "Т": T(), "У": small_y(CAP, 518), "Ф": Ef(), "Х": X(), "Ц": Tse(), "Ч": Che(),
              "Ш": Sha(), "Щ": Shcha(), "Ъ": Hard(), "Ы": Yery(), "Ь": soft(CAP, 514), "Э": Eh(), "Ю": Yu(), "Я": Ya(),
              "Й": breve(I_(), CAP), "Ё": dots(E(), CAP), "Ї": dots(I(), CAP), "І": I(), "Є": Eh().flip(), "Ў": breve(small_y(CAP, 518), CAP),
              "Ј": J(), "Ѕ": S()}.items():
    put(ch, g)
gg = Ge()
put("Ґ", gg.vbar(gg.w - 52, CAP - 55, CAP + 110, 104))
# small letters
for ch, g in {"а": small_a(), "б": be(), "в": B(XH, LW), "г": Ge(XH, 416), "д": De(XH, 560), "е": small_e(), "ж": Zhe(XH, 670), "з": three(XH, LW - 8),
              "и": I_(XH, 492), "к": small_k(XH), "л": El(XH, LW + 8), "м": M(XH, 574), "н": H(XH, LW), "о": O(XH, LW), "п": Pe(XH, LW), "р": small_p(),
              "с": small_c(), "т": T(XH, 490), "у": small_y(), "ф": ef(), "х": X(XH, LW), "ц": Tse(XH, LW), "ч": Che(XH, LW - 6), "ш": Sha(XH, 660),
              "щ": Shcha(XH, 660), "ъ": Hard(XH, 580), "ы": Yery(XH, 650), "ь": soft(XH, LW - 6), "э": Eh(XH, LW - 6), "ю": Yu(XH, 660), "я": Ya(XH, LW),
              "й": breve(I_(XH, 492), XH), "ё": dots(small_e(), XH), "ї": dots(small_i(False), XH), "і": small_i(), "є": Eh(XH, LW - 6).flip(),
              "ў": breve(small_y(), XH), "ј": small_j(), "ѕ": S(XH, LW - 6)}.items():
    put(ch, g)
gg = Ge(XH, 416)
put("ґ", gg.vbar(gg.w - 50, XH - 51, XH + 100, 100))

# ---- punctuation ---------------------------------------------------------------------------------------------------------
P_ = 132  # a point


def mark(w):
    return Glyph(w, 128, 114)


def comma(g, x, y=0):
    """A point with a tail; y: the point's bottom."""
    return g.poly((x - P_ / 2, y + P_), (x + P_ / 2, y + P_), (x + P_ / 2, y + 20), (x - 6, y - 104), (x - P_ / 2 - 4, y - 104), (x - 10, y), (x - P_ / 2, y))


def quote(g, x, top=CAP + 15):
    return g.vbar(x, top - 226, top, 96)


def curly(g, x, up):
    """A raised comma (up: turned, the opening one)."""
    q = comma(mark(P_), P_ / 2)
    if up:
        q.turn(CAP + P_ - 120).flip()
        q.shift(x - P_ / 2, 0)
    else:
        q.shift(x - P_ / 2, CAP - P_ + 10)
    g.contours += q.contours
    return g


put(".", mark(P_).dot(P_ / 2, 0, P_))
put(",", comma(mark(P_), P_ / 2))
put(":", mark(P_).dot(P_ / 2, 0, P_).dot(P_ / 2, XH - P_ - 20, P_))
put(";", comma(mark(P_), P_ / 2).dot(P_ / 2, XH - P_ - 20, P_))
put("!", mark(P_).dot(P_ / 2, 0, P_).vbar(P_ / 2, 190, CAP + 10, 118))
g = mark(470)
g.dot(0.47 * 470, 0, P_).stroke([(g.xl, 0.72 * CAP), (g.xl, CAP - g.hy, R), (g.xr, CAP - g.hy, R), (g.xr, 0.52 * CAP, 70), (0.47 * 470, 0.40 * CAP, 40), (0.47 * 470, 180)])
put("?", g)
put("…", mark(P_ * 3 + 200).dot(P_ / 2, 0, P_).dot(P_ * 1.5 + 100, 0, P_).dot(P_ * 2.5 + 200, 0, P_))
put("'", quote(mark(96), 48))
put('"', quote(quote(mark(276), 48), 228))
put("’", curly(mark(P_), P_ / 2, False))
put("‘", curly(mark(P_), P_ / 2, True))
put("”", curly(curly(mark(P_ + 190), P_ / 2, False), P_ / 2 + 190, False))
put("“", curly(curly(mark(P_ + 190), P_ / 2, True), P_ / 2 + 190, True))
put("‚", comma(mark(P_), P_ / 2))
put("„", comma(comma(mark(P_ + 190), P_ / 2), P_ / 2 + 190))
put("-", mark(380).hbar(0.40 * CAP, 0, 380))
put("–", mark(480).hbar(0.40 * CAP, 0, 480))
put("—", mark(720).hbar(0.40 * CAP, 0, 720))
put("_", mark(560).hbar(-80, 0, 560), 20, 20)
put("+", mark(470).hbar(0.40 * CAP, 0, 470).vbar(235, 0.40 * CAP - 235, 0.40 * CAP + 235))
put("±", mark(470).hbar(0.50 * CAP, 0, 470).vbar(235, 0.50 * CAP - 215, 0.50 * CAP + 215).hbar(52, 0, 470))
put("=", mark(470).hbar(0.40 * CAP + 105, 0, 470).hbar(0.40 * CAP - 105, 0, 470))
put("*", mark(400).stroke([(200, CAP - 400), (200, CAP)], sv=88, sh=88).stroke([(30, CAP - 300), (370, CAP - 100)], sv=88, sh=88).stroke([(30, CAP - 100), (370, CAP - 300)], sv=88, sh=88))
put("/", mark(500).slant(60, -90, 440, CAP + 90, 104), 30, 30)
put("\\", mark(500).slant(440, -90, 60, CAP + 90, 104), 30, 30)
put("|", mark(104).vbar(52, -120, CAP + 80, 104))
put("¦", mark(104).vbar(52, -120, 210, 104).vbar(52, 370, CAP + 80, 104))


def paren():
    g = Glyph(330, 116, 108)
    return g.stroke([(330, CAP + 60 - g.hy), (g.xl, CAP + 60 - g.hy, 118), (g.xl, -120 + g.hy, 118), (330, -120 + g.hy)])


def bracket():
    g = Glyph(290, 116, 104)
    return g.stroke([(290, CAP + 60 - g.hy), (g.xl, CAP + 60 - g.hy), (g.xl, -120 + g.hy), (290, -120 + g.hy)])


def brace():
    g = Glyph(370, 112, 100)
    x, ym, t, b = 180, 290, CAP + 60 - g.hy, -120 + g.hy
    g.stroke([(370, t), (x, t, 80), (x, ym, 50), (0, ym)])
    return g.stroke([(370, b), (x, b, 80), (x, ym, 50), (0, ym)])


for make, left, right in ((paren, "(", ")"), (bracket, "[", "]"), (brace, "{", "}")):
    put(left, make(), SB, SB - 34)
    put(right, make().flip(), SB - 34, SB)


def angle(w=400):
    g = Glyph(w, 108, 108)
    y = 0.40 * CAP
    return g.stroke([(w, y + 250), (64, y), (w, y - 250)])


put("<", angle())
put(">", angle().flip())


def guillemet(double):
    w = 440 if double else 240
    g = Glyph(w, 96, 96)
    y = XH / 2
    for x in ((0, 200) if double else (0,)):
        g.stroke([(x + 220, y + 190), (x + 60, y), (x + 220, y - 190)], sv=94, sh=94)
    return g


put("«", guillemet(True))
put("»", guillemet(True).flip())
put("‹", guillemet(False))
put("›", guillemet(False).flip())
put("•", mark(230).dot(115, 190, 230))
put("·", mark(P_).dot(P_ / 2, 230, P_))
g = Glyph(290, 88, 84)
put("°", g.stroke([(g.xl, CAP - 290 + 42, 60), (g.xl, CAP - 42, 60), (g.xr, CAP - 42, 60), (g.xr, CAP - 290 + 42, 60)], True))


def percent():
    g = Glyph(690, 100, 96)
    for x, y in ((0, CAP - 330), (390, 0)):
        g.stroke([(x + 50, y + 48, 62), (x + 50, y + 282, 62), (x + 250, y + 282, 62), (x + 250, y + 48, 62)], True)
    return g.slant(150, -20, 540, CAP + 20, 92)


put("%", percent())


def number_sign():
    g = Glyph(560, 96, 92)
    for x in (130, 350):
        g.slant(x, 0, x + 80, CAP, 94)
    return g.hbar(0.33 * CAP, 0, 540).hbar(0.66 * CAP, 20, 560)


put("#", number_sign(), SB - 30, SB - 30)


def dollar():
    g = S()
    return g.vbar(g.cx, -90, CAP + 90, 96)


put("$", dollar())


def at():
    g = Glyph(700, 100, 96)
    g.stroke([(560, g.hy - 60), (g.xl, g.hy - 60, 130), (g.xl, CAP - g.hy, 130), (g.xr, CAP - g.hy, 130), (g.xr, 0.22 * CAP), (0.52 * 700, 0.22 * CAP, 70), (0.36 * 700, 0.22 * CAP, 70), (0.36 * 700, 0.70 * CAP, 70), (g.xr, 0.70 * CAP)])
    return g


put("@", at())


def ampersand():
    g = Glyph(600, 112, 106)
    g.stroke([(g.xl + 400, 0.40 * CAP), (g.xl + 400, g.hy, R), (g.xl, g.hy, R), (g.xl, 0.50 * CAP, 70), (g.xl + 60, 0.53 * CAP), ])
    g.stroke([(0.30 * 600, 0.55 * CAP), (g.xl + 40, 0.60 * CAP, 40), (g.xl + 40, CAP - g.hy, R - 10), (g.xl + 330, CAP - g.hy, R - 10), (g.xl + 330, CAP - 200)])
    return g.stroke([(0.22 * 600, 0.60 * CAP), (590, -10)], sv=108, sh=108)


put("&", ampersand())


def numero():
    g = Glyph(900, 112, 106)
    g.vbar(56, 0, CAP, 112).vbar(400, 0, CAP, 112)
    g.stroke([(56, CAP - 72), (400, 0.24 * CAP)], sv=108, sh=108)
    x0, x1 = 570, 850
    g.stroke([(x0, CAP - 390, 70), (x0, CAP - 50, 70), (x1, CAP - 50, 70), (x1, CAP - 390, 70)], True, sv=96, sh=92)
    return g.hbar(150, 530, 890, 92)


put("№", numero())
put("^", Glyph(440, 100, 100).stroke([(50, CAP - 270), (220, CAP - 80), (390, CAP - 270)]))
put("~", Glyph(470, 104, 100).stroke([(52, 200), (52, 300, 60), (235, 300, 60), (235, 220, 60), (418, 220, 60), (418, 340)], sv=96, sh=92))
put("`", mark(200).poly((0, CAP + 15), (120, CAP + 15), (200, CAP - 130), (110, CAP - 130)))


def euro():
    g = C(CAP, 500)
    g.shift(50)
    g.w = 550
    return g.hbar(0.58 * CAP, 0, 400, 86).hbar(0.42 * CAP, 0, 400, 86)


put("€", euro())


def section():
    g = Glyph(440, 104, 92)
    t = CAP + 10
    g.stroke([(g.xr, t - 150), (g.xr, t - 46, 70), (g.xl, t - 46, 70), (g.xl, 0.60 * CAP, 70), (g.xr, 0.60 * CAP - 0, 70), (g.xr, 0.32 * CAP + 60)])
    return g.stroke([(g.xl, 60), (g.xl, -44, 70), (g.xr, -44, 70), (g.xr, 0.26 * CAP, 70), (g.xl, 0.26 * CAP, 70), (g.xl, 0.60 * CAP)])


put("§", section())


def ring(letter):
    g = Glyph(760, 76, 76)
    g.stroke([(38, 38, 190), (38, CAP - 38, 190), (722, CAP - 38, 190), (722, 38, 190)], True)
    src = C(CAP, 484) if letter == "C" else Rr()
    k = 0.52
    for c in src.contours:
        g.contours.append([tuple((p[0] * k + 254, p[1] * k + 168) if isinstance(p, tuple) else p for p in s) for s in c])
    return g


put("©", ring("C"))
put("®", ring("R"))
put("¬", mark(470).hbar(0.5 * CAP, 0, 470).vbar(470 - 59, 0.25 * CAP, 0.5 * CAP + 55))
g = small_u()
put("µ", g.vbar(g.xl, DESC, XH))
put("¤", mark(470).stroke([(75, 175, 80), (75, 485, 80), (395, 485, 80), (395, 175, 80)], True, sv=88, sh=84))
put("†", mark(420).vbar(210, -80, CAP, 104).hbar(0.66 * CAP, 0, 420, 100))

SPACES = {" ": 415, " ": 415}


# ---- the file ------------------------------------------------------------------------------------------------------------
def glyph_name(ch):
    return "uni%04X" % ord(ch)


def build(path):
    cmap, metrics, glyphs, order = {}, {}, {}, [".notdef"]
    box = Glyph(400, 60, 60)
    box.stroke([(30, 30), (30, CAP - 30), (370, CAP - 30), (370, 30)], True)

    def draw(g, dx):
        p = TTGlyphPen(None)
        for c in g.contours:
            pt = [(round(s[-1][0] + dx), round(s[-1][1])) for s in c]
            p.moveTo(pt[0])
            for s, e in zip(c[1:], pt[1:]):
                if s[0] == "q":
                    p.qCurveTo((round(s[1][0] + dx), round(s[1][1])), e)
                else:
                    p.lineTo(e)
            p.closePath()
        return p.glyph()

    glyphs[".notdef"], metrics[".notdef"] = draw(box, 60), (520, 60)
    for ch in sorted(set(GLYPHS) | set(SPACES)):
        n = glyph_name(ch)
        order.append(n)
        cmap[ord(ch)] = n
        if ch in SPACES:
            glyphs[n], metrics[n] = TTGlyphPen(None).glyph(), (SPACES[ch], 0)
            continue
        g, lsb, rsb = GLYPHS[ch]
        left, width = lsb, g.w + lsb + rsb
        if ch.isalpha():
            # a letter: as far from its neighbours as its shape asks for (spacing.py)
            parts = [([s[k] for s in c for k in range(1, len(s))], [f for s in c for f in ((1,) if s[0] == "l" else (0, 1))]) for c in g.contours]
            height = XH if ch.islower() else CAP
            lsb, rsb, x0, x1 = spacing.bearings(parts, height, SB, 0.08 * height, 40)
            left, width = lsb - x0, lsb + rsb + x1 - x0
        glyphs[n] = draw(g, left)
        metrics[n] = (round(width), 0)
    fb = FontBuilder(EM, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs)
    gl = fb.font["glyf"]
    for n in order:
        gl[n].recalcBounds(gl)
        x = getattr(gl[n], "xMin", 0) if gl[n].numberOfContours else 0
        metrics[n] = (metrics[n][0], x)
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=900, descent=-220)
    fb.setupNameTable({"familyName": "CoD4 Enhanced Objective", "styleName": "Regular", "uniqueFontIdentifier": "CoD4EnhancedObjective-1.0",
                       "fullName": "CoD4 Enhanced Objective", "version": "Version 1.0", "psName": "CoD4EnhancedObjective-Regular",
                       "copyright": "Copyright 2026 The CoD4 Enhanced authors (https://github.com/stxlvn/cod4_enhanced)",
                       "licenseDescription": "This Font Software is licensed under the SIL Open Font License, Version 1.1. This license is available with a FAQ at: https://openfontlicense.org",
                       "licenseInfoURL": "https://openfontlicense.org"})
    fb.setupOS2(sTypoAscender=900, sTypoDescender=-220, usWinAscent=920, usWinDescent=240, sxHeight=XH, sCapHeight=CAP, usWeightClass=500)
    fb.setupPost()
    fb.font["head"].created = fb.font["head"].modified = 3848000000  # the same file every time
    fb.font.recalcTimestamp = False
    fb.save(path)
    return len(cmap)


if __name__ == "__main__":
    print("%d characters" % build(sys.argv[1]))
