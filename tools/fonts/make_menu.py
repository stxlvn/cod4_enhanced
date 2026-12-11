#!/usr/bin/env python3
"""Shapes h1-mod's H*-Mod Mix Medium into the menu and subtitle fonts of cod4coop/fonts: default.otf (the English game's
letters) and defaultBold.otf (its bold).

    python tools/fonts/make_menu.py <h1-mod's default.otf> <folder for default.otf and defaultBold.otf>     (needs fontTools)

The font is cut to Windows-1251 (subset_win1251.py), every outline is moved outwards by `weight` units, which makes the strokes
as heavy as the English game's, and scaled back to its old capital height, and the letters are spaced anew (spacing.py). The name
records, the licence lines among them, are kept; the description says what was done (SIL Open Font License 1.1, no Reserved
Font Name is declared).
"""
import math
import os
import sys
import tempfile

from fontTools.ttLib import TTFont
from fontTools.ttLib.tables._g_l_y_f import Glyph, GlyphCoordinates
from fontTools.ttLib.tables.ttProgram import Program

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spacing
import subset_win1251

STYLES = {
    # file: (weight, room beside a stem, style name, OS/2 weight)
    "default.otf": (6, 66, None, None),
    "defaultBold.otf": (32, 66, "Bold", 700),
}


def moved(points, d):
    """The contour's points (control points too), each moved d outwards (TrueType: the outline runs clockwise round ink)."""
    n = len(points)
    out = []
    for i, p in enumerate(points):
        a = next((points[(i - k) % n] for k in range(1, n) if points[(i - k) % n] != p), None)
        b = next((points[(i + k) % n] for k in range(1, n) if points[(i + k) % n] != p), None)
        if a is None or b is None:
            out.append(p)
            continue
        u = (p[0] - a[0], p[1] - a[1])
        v = (b[0] - p[0], b[1] - p[1])
        lu, lv = math.hypot(*u), math.hypot(*v)
        u, v = (u[0] / lu, u[1] / lu), (v[0] / lv, v[1] / lv)
        dot = u[0] * v[0] + u[1] * v[1]
        if dot > -0.94:
            k = d / (1 + dot)
            out.append((p[0] - (u[1] + v[1]) * k, p[1] + (u[0] + v[0]) * k))
        else:
            out.append(p)
    return out


def shape(src, dst, weight, room, style, os2_weight):
    font = TTFont(src)
    glyf, hmtx, cmap = font["glyf"], font["hmtx"], font.getBestCmap()

    def top(ch):
        return max(y for _, y in glyf[cmap[ord(ch)]].getCoordinates(glyf)[0])

    cap, xh = top("H"), top("x")
    sy = cap / (cap + 2 * weight)
    letters = {name: (xh if chr(cp).islower() else cap) for cp, name in cmap.items() if chr(cp).isalpha() and chr(cp) not in "ªº"}
    made = {}
    for name in font.getGlyphOrder():
        old = glyf[name]
        width = hmtx[name][0] + 2 * weight if hmtx[name][0] else 0
        glyph = Glyph()
        glyph.numberOfContours = 0
        if old.numberOfContours:
            points, ends, flags = old.getCoordinates(glyf)  # components are resolved here
            points, rings, start = list(points), [], 0
            for end in ends:
                rings.append(([(x, (y + weight) * sy) for x, y in moved(points[start:end + 1], weight)], [f & 1 for f in flags[start:end + 1]]))
                start = end + 1
            dx = weight
            if name in letters:
                lsb, rsb, x0, x1 = spacing.bearings(rings, letters[name], room, 0.11 * letters[name], 10)
                dx, width = lsb - x0, lsb + rsb + x1 - x0
            glyph.coordinates = GlyphCoordinates([(round(x + dx), round(y)) for ring, _ in rings for x, y in ring])
            glyph.endPtsOfContours, glyph.flags = list(ends), flags
            glyph.numberOfContours = len(ends)
            glyph.program = Program()
            glyph.program.fromBytecode(b"")
        made[name] = (glyph, round(width))
    for name, (glyph, width) in made.items():
        glyf[name] = glyph
        glyph.recalcBounds(glyf)
        hmtx[name] = (width, glyph.xMin if glyph.numberOfContours else 0)
    # the hints and the pair tables belong to the old outlines
    for tag in ("GPOS", "GSUB", "GDEF", "kern", "fpgm", "prep", "cvt ", "gasp", "hdmx", "VDMX", "LTSH", "DSIG"):
        if tag in font:
            del font[tag]
    for rec in font["name"].names:
        if rec.nameID == 10:
            rec.string = str(rec) + "\n+ CoD4 Enhanced: cut to Windows-1251, strokes moved by %d, spaced anew" % weight
        elif style and rec.nameID in (2, 17):
            rec.string = style
        elif style and rec.nameID in (4, 6):
            rec.string = str(rec).replace("Medium", style)
    if os2_weight:
        font["OS/2"].usWeightClass = os2_weight
    font.recalcTimestamp = False
    font.save(dst)


def main(src, folder):
    cut = os.path.join(tempfile.mkdtemp(), "cut.otf")
    subset_win1251.main(src, cut)
    for name, (weight, room, style, os2_weight) in STYLES.items():
        shape(cut, os.path.join(folder, name), weight, room, style, os2_weight)
        print(name, os.path.getsize(os.path.join(folder, name)), "bytes")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
