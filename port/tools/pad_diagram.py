#!/usr/bin/env python
"""Draw the console of the settings' 操作类型 page (pad_diagram.c): one sheet with the body, and with every button
once more by itself, white, for the game to colour as it is bound. Drawn here, taken from nowhere.

  port/app/assets/pad/pad.png   the sheet, one texel a screen pixel
  port/app/src/pad_parts.h      where each part is on the sheet, and on the console

Both are kept with the sources; run this again after a change here. Needs Pillow and numpy.
"""
import os

import numpy as np
from PIL import Image

APP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app")
FINE = 8  # samples a pixel, each way
W, H = 424, 214  # the body and a margin
X0, X1, Y0, Y1, R = 5, 419, 5, 209, 102  # the body to the outside of its line
INK, WHITE, SHELL, SCREEN = (22, 27, 40), (255, 255, 255), (238, 241, 247), (11, 13, 20)
CAP, WELL, FAINT = (142, 148, 160), (252, 253, 255), (170, 179, 196)
LINE = 2.25

PAD, SIGNS = (58, 76), (W - 58, 76)
STICKS = ((74, 145), (W - 74, 145))
SMALL = {"PS": (63, 181), "SELECT": (W - 81, 181), "START": (W - 59, 181)}


# ---- shapes: how far a point is outside, below 0 inside -----------------------------------------------------------
def circle(cx, cy, r):
    return lambda x, y: np.hypot(x - cx, y - cy) - r


def round_box(x0, y0, x1, y1, r):
    def f(x, y):
        dx, dy = abs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r, abs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r
        return np.hypot(np.maximum(dx, 0), np.maximum(dy, 0)) + np.minimum(np.maximum(dx, dy), 0) - r
    return f


def polygon(points, r):
    """Convex, clockwise on the screen; its corners rounded by r, within its lines: a smaller one grown by r."""
    points = shrink(points, r)

    def f(x, y):
        inside, near, n = np.full_like(x, -1e9), np.full_like(x, 1e9), len(points)
        for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1]):
            length = np.hypot(bx - ax, by - ay)
            ux, uy = (bx - ax) / length, (by - ay) / length
            along, out = (x - ax) * ux + (y - ay) * uy, (x - ax) * uy - (y - ay) * ux
            inside = np.maximum(inside, out)
            near = np.minimum(near, np.hypot(along - np.clip(along, 0, length), out))
        return np.where(inside > 0, near, inside) - r
    return f


def shrink(points, by):
    out = []
    n = len(points)
    for i in range(n):
        (ax, ay), (bx, by_), (cx, cy) = points[i - 1], points[i], points[(i + 1) % n]
        u, v = np.array([bx - ax, by_ - ay], float), np.array([cx - bx, cy - by_], float)
        u, v = u / np.hypot(*u), v / np.hypot(*v)
        # inward normals of the two sides, on whose inner parallels the new corner lies
        p, q = np.array([-u[1], u[0]]), np.array([-v[1], v[0]])
        out.append(tuple(np.array([bx, by_]) + np.linalg.solve(np.array([p, q]), [by, by])))
    return out


def both(a, b):
    return lambda x, y: np.maximum(a(x, y), b(x, y))


def grown(f, by):
    return lambda x, y: f(x, y) - by


def ring(f, thick):
    return lambda x, y: abs(f(x, y)) - thick / 2


def stroke(ax, ay, bx, by, thick):
    def f(x, y):
        t = np.clip(((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / ((bx - ax) ** 2 + (by - ay) ** 2), 0, 1)
        return np.hypot(x - ax - t * (bx - ax), y - ay - t * (by - ay)) - thick / 2
    return f


def turned(f, cx, cy, quarters):
    def g(x, y):
        x, y = x - cx, y - cy
        for _ in range(quarters % 4):
            x, y = y, -x
        return f(x, y)
    return g


# ---- painting -----------------------------------------------------------------------------------------------------
def paint(x0, y0, w, h, layers):
    """Layers (shape, colour) from below, averaged as light: so the game blends them, too."""
    x, y = np.meshgrid(x0 + (np.arange(w * FINE) + 0.5) / FINE, y0 + (np.arange(h * FINE) + 0.5) / FINE)
    colour, cover = np.zeros((h * FINE, w * FINE, 3)), np.zeros((h * FINE, w * FINE))
    for shape, c in layers:
        on = shape(x, y) <= 0
        colour[on] = (np.array(c) / 255.0) ** 2.2
        cover[on] = 1
    mean = lambda a: a.reshape((h, FINE, w, FINE) + a.shape[2:]).mean(axis=(1, 3))
    alpha, light = mean(cover), mean(colour)
    value = np.where(alpha[..., None] > 0, light / np.maximum(alpha, 1e-6)[..., None], 0) ** (1 / 2.2)
    out = np.dstack([value, alpha])
    return Image.fromarray((np.clip(out, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA")


def button(shape, *signs, line=LINE):
    return [(shape, INK), (grown(shape, -line), WHITE)] + [(s, INK) for s in signs]


BODY = round_box(X0, Y0, X1, Y1, R)


def body():
    out = [(grown(BODY, 2), WHITE), (BODY, INK), (grown(BODY, -2.75), SHELL), (round_box(113, 40, W - 113, 172, 5), INK),
           (round_box(115, 42, W - 115, 170, 3), SCREEN)]
    for cx, cy in STICKS:
        out += [(circle(cx, cy, 16.5), INK), (circle(cx, cy, 14.25), WELL), (circle(cx, cy, 11), CAP)]
    return out + [(ring(circle(cx, cy, 5.5), 1.5), FAINT) for cx, cy in SMALL.values()]


def parts():
    """(name, x, y, w, h, layers), the box in whole pixels of the console."""
    # The four of a cross, as OTPV_BTN_* has them: left, right, up, down; made as the upper one.
    TURNS = (3, 1, 0, 2)
    at = lambda cx, cy, x0, y0, x1, y1, q: {0: (cx + x0, cy + y0), 1: (cx - y1, cy + x0), 2: (cx - x1, cy - y1), 3: (cx + y0, cy - x1)}[q]
    size = lambda x0, y0, x1, y1, q: (x1 - x0, y1 - y0) if q % 2 == 0 else (y1 - y0, x1 - x0)

    def cross(name, cx, cy, box, layers):
        for side, q in zip(("LEFT", "RIGHT", "UP", "DOWN"), TURNS):
            yield (name + side, *at(cx, cy, *box, q), *size(*box, q), [(turned(s, cx, cy, q), c) for s, c in layers])

    arm = polygon([(-12.5, -38), (12.5, -38), (12.5, -15.5), (0, -3), (-12.5, -15.5)], 3.5)
    yield from cross("PAD_", *PAD, (-13, -39, 13, -2), button(arm, polygon([(0, -31), (4.5, -24.5), (-4.5, -24.5)], 0.75)))

    cx, cy = SIGNS
    for name, dx, dy in (("CIRCLE", 24, 0), ("CROSS", 0, 24), ("SQUARE", -24, 0), ("TRIANGLE", 0, -24)):
        x, y = cx + dx, cy + dy
        sign = {
            "CIRCLE": [ring(circle(x, y, 6.25), 2)],
            "CROSS": [stroke(x - 5, y - 5, x + 5, y + 5, 2), stroke(x - 5, y + 5, x + 5, y - 5, 2)],
            "SQUARE": [ring(round_box(x - 5.5, y - 5.5, x + 5.5, y + 5.5, 0.5), 2)],
            "TRIANGLE": [ring(polygon([(x, y - 7.5), (x + 6.75, y + 4.5), (x - 6.75, y + 4.5)], 0.5), 2)],
        }[name]
        yield (name, x - 15, y - 15, 30, 30, button(circle(x, y, 14), *sign))

    for name, cx in (("L", 43), ("R", W - 43)):
        # What the shoulder button leaves to be seen from the front: the body's corner, to its line.
        cut = both(BODY, circle(cx, -16, 51))
        yield (name, 28 if name == "L" else W - 98, 3, 70, 42,
               [(cut, INK), (both(grown(BODY, -2.75), circle(cx, -16, 51 - LINE)), WHITE)])

    for name, (cx, cy) in zip(("LEFT_STICK_", "RIGHT_STICK_"), STICKS):
        head = polygon([(0, -32.5), (10, -18), (-10, -18)], 1)
        yield from cross(name, cx, cy, (-10, -33, 10, -17), button(head, line=1.75))
    for name in ("SELECT", "START"):
        x, y = SMALL[name]
        yield (name, x - 8, y - 8, 16, 16, button(circle(x, y, 7)))


def main():
    sheet, x, y, row = Image.new("RGBA", (W, 512)), 0, H + 1, 0
    sheet.paste(paint(0, 0, W, H, body()), (0, 0))
    lines = []
    for name, px, py, w, h, layers in parts():
        if x + w > W:
            x, y, row = 0, y + row + 1, 0
        sheet.paste(paint(px, py, w, h, layers), (x, y))
        lines.append("  [PAD_PART_%s] = {%d, %d, %d, %d, %d, %d},\n" % (name.replace("PAD_", ""), x, y, w, h, px, py))
        x, row = x + w + 1, max(row, h)
    sheet = sheet.crop((0, 0, W, y + row))
    os.makedirs(os.path.join(APP, "assets", "pad"), exist_ok=True)
    sheet.save(os.path.join(APP, "assets", "pad", "pad.png"), optimize=True)
    names = [line.split("[")[1].split("]")[0] for line in lines]
    with open(os.path.join(APP, "src", "pad_parts.h"), "w", newline="\n", encoding="utf-8") as f:
        f.write("// Written by port/tools/pad_diagram.py, with pad/pad.png: the console of pad_diagram.c, in screen pixels.\n")
        f.write("#ifndef OTPV_PAD_PARTS_H\n#define OTPV_PAD_PARTS_H\n\n#define PAD_W %d\n#define PAD_H %d\n" % (W, H))
        f.write("// The parts in the order of OTPV_BTN_*: a part's number is its button's bit.\nenum {\n")
        order = ["LEFT", "RIGHT", "UP", "DOWN", "CIRCLE", "CROSS", "SQUARE", "TRIANGLE", "L", "R", "START", "SELECT"] + \
            [s + d for s in ("LEFT_STICK_", "RIGHT_STICK_") for d in ("LEFT", "RIGHT", "UP", "DOWN")]
        assert sorted(names) == sorted("PAD_PART_" + n for n in order)
        f.write("".join("  PAD_PART_%s,\n" % n for n in order) + "  PAD_PARTS\n};\n\n")
        f.write("// Where it is on the sheet and how large, and where on the console.\n")
        f.write("static const struct { short sx, sy, w, h, x, y; } PAD_PLACES[PAD_PARTS] = {\n" + "".join(lines) + "};\n\n")
        f.write("#endif  // OTPV_PAD_PARTS_H\n")
    print("pad_diagram: %d parts on %dx%d" % (len(lines), *sheet.size))


if __name__ == "__main__":
    main()
