#!/usr/bin/env python
"""Draw the console of the settings' 操作类型 page (pad_diagram.c): one sheet with the body, and with every button
once more by itself, white, for the game to colour as it is bound. Drawn here, taken from nowhere: a PCH-1000 in
its own proportions (182.0 x 83.5 mm), without the maker's marks. Its buttons are a little larger than they are, to be
read, and the screen a little smaller, for them to stand clear of it, of the edge and of each other.

  port/app/assets/pad/pad.png   the sheet, one texel a screen pixel
  port/app/src/pad_parts.h      where each part is on the sheet, and on the console

Both are kept with the sources; run this again after a change here. Needs Pillow and numpy.
"""
import os

import numpy as np
from PIL import Image

APP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app")
FINE = 8  # samples a pixel, each way
W, H = 468, 216  # the body and a margin, in the units of what follows
SIZE = 448 / W  # and a unit in screen pixels
X0, X1, Y0, Y1 = 4, 464, 4, 212  # the body
END = 88  # how far its rounded ends go in
RIM = 3.5  # of the metal round the black face
INK, WHITE = (13, 15, 21), (255, 255, 255)
LINE = 1.75

PAD, SIGNS = (53, 76), (W - 53, 76)
STICKS = ((60, 133), (W - 60, 133))
SMALL = {"PS": (60, 172, 12, 5.5), "SELECT": (W - 73, 172, 9.5, 5), "START": (W - 48, 172, 9.5, 5)}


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


def pill(cx, cy, w, h):
    return round_box(cx - w, cy - h, cx + w, cy + h, h)


def apart(a, b):
    return lambda x, y: np.maximum(a(x, y), -b(x, y))


def melted(a, b, soft):
    """Both, with the corner between them filled."""
    def f(x, y):
        p, q = a(x, y), b(x, y)
        t = np.clip(0.5 + (q - p) / (2 * soft), 0, 1)
        return q + (p - q) * t - soft * t * (1 - t)
    return f


def console(x, y):
    """The body: straight above and below, half an ellipse at each end. Near its edge only, as a distance."""
    a, b = END, (Y1 - Y0) / 2
    dx, dy = np.maximum(abs(x - W / 2) - (X1 - X0) / 2 + a, 0), abs(y - H / 2)
    q = np.hypot(dx / a, dy / b)
    return q * (q - 1) / np.maximum(np.hypot(dx / a ** 2, dy / b ** 2), 1e-6)


def notch(x, y):
    """Below 0 in the four corners, which the shoulder buttons and the eyes for the strap take from the face."""
    side, depth = W / 2 - abs(x - W / 2), H / 2 - abs(y - H / 2)
    t = np.clip((side - 57) / 29, 0, 1)
    edge = 33 - 32 * t * t * (3 - 2 * t)
    steep = -32 * 6 * t * (1 - t) / 29
    return (depth - edge) / np.hypot(1, steep)


# ---- colours: one, or one for every point -------------------------------------------------------------------------
def fade(top, bottom, y0, y1, slant=0.0):
    """From one to the other downwards; `slant`: and by so much of that to the right."""
    def f(x, y):
        t = np.clip((y + slant * x - y0) / (y1 - y0), 0, 1)[..., None]
        return np.array(top) * (1 - t) + np.array(bottom) * t
    return f


# ---- painting -----------------------------------------------------------------------------------------------------
def pixels(x0, y0, w, h):
    """The whole pixels a box is within."""
    x, y = int(np.floor(x0 * SIZE + 1e-6)), int(np.floor(y0 * SIZE + 1e-6))
    return x, y, int(np.ceil((x0 + w) * SIZE - 1e-6)) - x, int(np.ceil((y0 + h) * SIZE - 1e-6)) - y


def paint(x0, y0, w, h, layers):
    """Layers (shape, colour) from below, averaged as light: so the game blends them, too. None is a hole."""
    x, y = np.meshgrid((x0 + (np.arange(w * FINE) + 0.5) / FINE) / SIZE, (y0 + (np.arange(h * FINE) + 0.5) / FINE) / SIZE)
    colour, cover = np.zeros((h * FINE, w * FINE, 3)), np.zeros((h * FINE, w * FINE))
    for shape, c in layers:
        on = shape(x, y) <= 0
        cover[on] = c is not None
        colour[on] = 0 if c is None else ((c(x, y)[on] if callable(c) else np.array(c)) / 255.0) ** 2.2
    mean = lambda a: a.reshape((h, FINE, w, FINE) + a.shape[2:]).mean(axis=(1, 3))
    alpha, light = mean(cover), mean(colour)
    value = np.where(alpha[..., None] > 0, light / np.maximum(alpha, 1e-6)[..., None], 0) ** (1 / 2.2)
    out = np.dstack([value, alpha])
    return Image.fromarray((np.clip(out, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA")


def button(shape, y0, y1, *signs, line=LINE):
    """Lit from above, in the grey that the game's colour is taken down by."""
    return [(shape, INK), (grown(shape, -line), fade(WHITE, (205, 205, 205), y0, y1))] + [(s, INK) for s in signs]


def body():
    face = both(grown(console, -RIM), lambda x, y: -notch(x, y))
    out = [(console, fade((226, 229, 234), (128, 133, 143), Y0, Y1)),
           (grown(console, -1.25), fade((190, 194, 202), (98, 103, 113), Y0, Y1)),
           (grown(face, 1), INK), (face, fade((52, 55, 63), (24, 26, 32), Y0, Y1))]
    # The eyes for a strap, under the lower corners.
    for side in (1, -1):
        eye = [(37, 188.5), (57, 188.5), (72, 201), (63, 202.5)]
        if side < 0:
            eye = [(W - x, y) for x, y in reversed(eye)]
        out += [(polygon(eye, 2), (58, 62, 70)), (polygon(shrink(eye, 1.5), 1), None)]
    # What the cross, the four and the sticks lie in.
    for (ax, ay), (bx, by) in zip((PAD, SIGNS), STICKS):
        well = melted(circle(ax, ay, 33), circle(bx, by, 27), 9)
        out += [(grown(well, 1.25), INK), (well, fade((66, 70, 79), (92, 96, 106), 42, 160))]
    for cx, cy in STICKS:
        out += [(circle(cx, cy, 13), INK), (circle(cx, cy, 12), fade((232, 235, 240), (120, 125, 135), cy - 12, cy + 12)),
                (circle(cx, cy, 10), INK), (circle(cx, cy, 9), fade((104, 108, 118), (48, 51, 59), cy - 9, cy + 9)),
                (circle(cx, cy, 6.75), fade((52, 55, 63), (86, 90, 100), cy - 7, cy + 7))]
    # The screen, on: the caller writes there.
    out += [(round_box(100, 21, W - 100, 173, 2), INK), (round_box(101, 22, W - 101, 172, 1), fade((58, 74, 122), (16, 21, 41), 40, 345, 0.55))]
    for side in (1, -1):  # the speakers
        for i in range(6):
            x, y = 14 + 4.75 * (i % 3) + (1 if i > 2 else 0), 130.5 + 5 * (i // 3)
            out.append((circle(x if side > 0 else W - x, y, 1.5), INK))
    out += [(circle(W - 86, 43, 4.25), INK), (circle(W - 86, 43, 3.25), (58, 62, 71)), (circle(W - 86, 43, 1.75), INK)]  # the camera
    for x, y, w, h in SMALL.values():
        out += [(pill(x, y, w, h), INK), (pill(x, y, w - 1, h - 1), fade((92, 96, 106), (56, 59, 68), y - h, y + h))]
    return out


def parts():
    """(name, x, y, w, h, layers), the box on the console."""
    # The four of a cross, as OTPV_BTN_* has them: left, right, up, down; made as the upper one.
    TURNS = (3, 1, 0, 2)
    at = lambda cx, cy, x0, y0, x1, y1, q: {0: (cx + x0, cy + y0), 1: (cx - y1, cy + x0), 2: (cx - x1, cy - y1), 3: (cx + y0, cy - x1)}[q]
    size = lambda x0, y0, x1, y1, q: (x1 - x0, y1 - y0) if q % 2 == 0 else (y1 - y0, x1 - x0)

    def cross(name, cx, cy, box, layers):
        for side, q in zip(("LEFT", "RIGHT", "UP", "DOWN"), TURNS):
            yield (name + side, *at(cx, cy, *box, q), *size(*box, q), [(turned(s, cx, cy, q), c) for s, c in layers])

    arm = polygon([(-8.75, -25.5), (8.75, -25.5), (8.75, -12), (0, -3.25), (-8.75, -12)], 2.5)
    for part in cross("PAD_", *PAD, (-9, -26, 9, -3), [(arm, None), (polygon([(0, -21.5), (3.75, -15.75), (-3.75, -15.75)], 0.5), INK)]):
        # Lit from above whichever way it points.
        name, x, y, w, h, ((shape, _), sign) = part
        yield (name, x, y, w, h, button(shape, y, y + h) + [sign])

    cx, cy = SIGNS
    for name, dx, dy in (("CIRCLE", 19, 0), ("CROSS", 0, 19), ("SQUARE", -19, 0), ("TRIANGLE", 0, -19)):
        x, y = cx + dx, cy + dy
        sign = {
            "CIRCLE": [ring(circle(x, y, 4.75), 1.75)],
            "CROSS": [stroke(x - 3.5, y - 3.5, x + 3.5, y + 3.5, 1.75), stroke(x - 3.5, y + 3.5, x + 3.5, y - 3.5, 1.75)],
            "SQUARE": [ring(round_box(x - 4, y - 4, x + 4, y + 4, 0.5), 1.75)],
            "TRIANGLE": [ring(polygon([(x, y - 5.75), (x + 5.25, y + 3.25), (x - 5.25, y + 3.25)], 0.5), 1.75)],
        }[name]
        yield (name, x - 11, y - 11, 22, 22, button(circle(x, y, 10.75), y - 11, y + 11, *sign))

    for name in ("L", "R"):
        shoulder = both(both(console, notch), lambda x, y, left=name == "L": x - W / 2 if left else W / 2 - x)
        x, y = 55.5 if name == "L" else W - 55.5, 23.25
        letter = [stroke(x - 2.5, y - 4.25, x - 2.5, y + 4, 2), stroke(x - 2.5, y + 4, x + 3, y + 4, 2)] if name == "L" else \
            [stroke(x - 3, y - 4, x - 3, y + 4.25, 2), stroke(x + 0.5, y + 0.75, x + 3, y + 4.25, 2),
             ring(round_box(x - 3, y - 4, x + 3, y + 0.75, 2.25), 2)]
        yield (name, 18 if name == "L" else W - 92, 3, 74, 36, button(shoulder, 8, 36, *letter))

    for name, (cx, cy) in zip(("LEFT_STICK_", "RIGHT_STICK_"), STICKS):
        head = polygon([(0, -23.5), (6.5, -15), (-6.5, -15)], 0.75)
        for part in cross(name, cx, cy, (-7, -24, 7, -14), [(head, None)]):
            yield (*part[:5], button(part[5][0][0], part[2], part[2] + part[4], line=1.25))
    for name in ("SELECT", "START"):
        x, y, w, h = SMALL[name]
        yield (name, x - w, y - h, 2 * w, 2 * h, button(pill(x, y, w, h), y - h, y + h, line=1.25))


def main():
    _, _, width, height = pixels(0, 0, W, H)
    sheet, x, y, row = Image.new("RGBA", (width, 512)), 0, height + 1, 0
    sheet.paste(paint(0, 0, width, height, body()), (0, 0))
    lines = []
    for name, px, py, w, h, layers in parts():
        px, py, w, h = pixels(px, py, w, h)
        if x + w > width:
            x, y, row = 0, y + row + 1, 0
        sheet.paste(paint(px, py, w, h, layers), (x, y))
        lines.append("  [PAD_PART_%s] = {%d, %d, %d, %d, %d, %d},\n" % (name.replace("PAD_", ""), x, y, w, h, px, py))
        x, row = x + w + 1, max(row, h)
    sheet = sheet.crop((0, 0, width, y + row))
    os.makedirs(os.path.join(APP, "assets", "pad"), exist_ok=True)
    sheet.save(os.path.join(APP, "assets", "pad", "pad.png"), optimize=True)
    names = [line.split("[")[1].split("]")[0] for line in lines]
    with open(os.path.join(APP, "src", "pad_parts.h"), "w", newline="\n", encoding="utf-8") as f:
        f.write("// Written by port/tools/pad_diagram.py, with pad/pad.png: the console of pad_diagram.c, in screen pixels.\n")
        f.write("#ifndef OTPV_PAD_PARTS_H\n#define OTPV_PAD_PARTS_H\n\n#define PAD_W %d\n#define PAD_H %d\n" % (width, height))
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
