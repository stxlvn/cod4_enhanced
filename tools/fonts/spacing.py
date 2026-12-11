"""Even letter spacing for make_objective.py and make_menu.py.

A letter gets its side bearings from its shape: `room` units beside a straight stem, less where the letter itself leaves white
(round corners, the arms of T). What counts is the mean distance from the letter's outermost
point to its ink over the height of the letters, and no more than `depth` units of it in any row.
"""

ROWS = 64


def flatten(contours):
    """Lines from TrueType contours [(points, on-curve flags)]."""
    out = []
    for points, flags in contours:
        n = len(points)
        full = []  # implied on-curve points put in
        for i in range(n):
            full.append((points[i], flags[i]))
            j = (i + 1) % n
            if not flags[i] and not flags[j]:
                full.append((((points[i][0] + points[j][0]) / 2, (points[i][1] + points[j][1]) / 2), 1))
        k = next(i for i, (_, on) in enumerate(full) if on)
        full = full[k:] + full[:k + 1]
        poly, i = [full[0][0]], 1
        while i < len(full):
            p, on = full[i]
            if on:
                poly.append(p)
                i += 1
            else:
                a, b = poly[-1], full[i + 1][0]
                for s in range(1, 9):
                    t = s / 8
                    poly.append(tuple((1 - t) ** 2 * a[m] + 2 * t * (1 - t) * p[m] + t * t * b[m] for m in (0, 1)))
                i += 2
        out.append(poly)
    return out


def bearings(contours, height, room, depth, least):
    """(left, right, x of the ink's left edge, x of its right edge): the side bearings of a letter `height` units high."""
    polys = flatten(contours)
    left, right = [], []
    for r in range(ROWS):
        y = (r + 0.5) * height / ROWS + 0.01
        xs = [a[0] + (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1])
              for poly in polys for a, b in zip(poly, poly[1:] + poly[:1]) if (a[1] <= y) != (b[1] <= y)]
        left.append(min(xs) if xs else None)
        right.append(max(xs) if xs else None)
    x0 = min(x for x in left if x is not None)
    x1 = max(x for x in right if x is not None)
    white0 = sum(min(depth, x - x0) if x is not None else depth for x in left) / ROWS
    white1 = sum(min(depth, x1 - x) if x is not None else depth for x in right) / ROWS
    ink0 = min(p[0] for poly in polys for p in poly)
    ink1 = max(p[0] for poly in polys for p in poly)
    # the bearings hold at the outermost point in the letters' height; what sticks out above or below gets at least `least`
    return max(room - white0 + (ink0 - x0), least), max(room - white1 + (x1 - ink1), least), ink0, ink1
