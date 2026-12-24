#!/usr/bin/env python
"""Draw the PS Vita's buttons for the lines that say what they do (port/app/src/hints.c).

Every button is drawn here, at the size the screen shows it (half the design's), so that its texels are the
screen's pixels. Writes <out>/skin/hints/buttons.png and the places in it as port/app/src/hint_cells.h.

usage: python hint_icons.py [--out <staging dir>]      needs: pip install pillow
"""
import argparse
import os

from PIL import Image, ImageDraw, ImageFont

from otpv_paths import APP_SRC, ASSETS, GAME

FONT = os.path.join(GAME, "Fonts", "ResourceHanRoundedCN-Heavy.ttf")
S = 16  # drawn this many times as large, then averaged
SIDE = 22

BODY, EDGE, SHINE = (43, 45, 54), (16, 17, 22), (92, 96, 110)
CIRCLE, CROSS, SQUARE, TRIANGLE = (255, 104, 112), (134, 178, 255), (246, 152, 206), (74, 214, 166)
WHITE, ACTIVE, IDLE = (255, 255, 255), (238, 82, 39), (120, 124, 136)  # ACTIVE: the result's page marker


def canvas(w, h):
    im = Image.new("RGBA", (w * S, h * S))
    return im, ImageDraw.Draw(im)


def scaled(points):
    return [(x * S, y * S) for x, y in points]


def stroke(d, points, width, color, closed=False):
    """A line with round ends and corners."""
    points = scaled(points)
    d.line(points + points[:1] if closed else points, fill=color, width=round(width * S))
    r = width * S / 2
    for x, y in points:
        d.ellipse((x - r, y - r, x + r, y + r), fill=color)


def face(side, symbol, color):
    im, d = canvas(side, side)
    k, m = side / 22, side * S
    d.ellipse((0, 0, m - 1, m - 1), fill=EDGE)
    d.ellipse((1.1 * S * k, 1.1 * S * k, m - 1.1 * S * k, m - 1.1 * S * k), fill=SHINE)
    d.ellipse((1.5 * S * k, 2.1 * S * k, m - 1.5 * S * k, m - 1.2 * S * k), fill=BODY)
    c, w = side / 2, 2.1 * k
    if symbol == "circle":
        r = 5.6 * k
        d.ellipse(((c - r) * S, (c - r) * S, (c + r) * S, (c + r) * S), outline=color, width=round(w * S))
    elif symbol == "cross":
        r = 4.3 * k
        stroke(d, [(c - r, c - r), (c + r, c + r)], w, color)
        stroke(d, [(c - r, c + r), (c + r, c - r)], w, color)
    elif symbol == "square":
        r = 4.2 * k
        stroke(d, [(c - r, c - r), (c + r, c - r), (c + r, c + r), (c - r, c + r)], w, color, True)
    else:
        stroke(d, [(c, c - 5.6 * k), (c + 5.1 * k, c + 3.3 * k), (c - 5.1 * k, c + 3.3 * k)], w, color, True)
    return im


def dpad(active, side=SIDE):
    """The directional buttons, those meant lit."""
    im, d = canvas(side, side)
    k, c = side / 22, side / 2
    half = 4.0 * k
    for inset, color in ((0, EDGE), (1.1, BODY)):
        for x0, y0, x1, y1 in ((0, c - half, side, c + half), (c - half, 0, c + half, side)):
            d.rounded_rectangle(((x0 + inset) * S, (y0 + inset) * S, (x1 - inset) * S, (y1 - inset) * S), 1.8 * k * S, fill=color)
    for name, dx, dy in (("left", -1, 0), ("right", 1, 0), ("up", 0, -1), ("down", 0, 1)):
        x, y, lit = c + dx * 7.0 * k, c + dy * 7.0 * k, name in active
        if lit:
            along, across = 2.9 * k, half - 1.1
            w, h = (along, across) if dx else (across, along)
            d.rounded_rectangle(((x - w) * S, (y - h) * S, (x + w) * S, (y + h) * S), 0.9 * k * S, fill=ACTIVE)
        tip, back, wide = 1.7 * k, 1.3 * k, 2.1 * k
        d.polygon(scaled([(x + dx * tip, y + dy * tip), (x - dx * back - dy * wide, y - dy * back + dx * wide),
                          (x - dx * back + dy * wide, y - dy * back - dx * wide)]), fill=WHITE if lit else IDLE)
    return im


def stick(side=SIDE):
    """Either stick, seen from above, with the four ways it goes."""
    im, d = canvas(side, side)
    c = side / 2
    for r, dy, color in ((11, 0, EDGE), (9.9, 0, BODY), (6.1, 0, EDGE), (5.2, 0, SHINE), (3.6, 0.3, BODY)):
        d.ellipse(((c - r) * S, (c + dy - r) * S, (c + r) * S, (c + dy + r) * S), fill=color)
    for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1)):
        x, y = c + dx * 8.0, c + dy * 8.0
        d.polygon(scaled([(x + dx * 1.6, y + dy * 1.6), (x - dx * 1.2 - dy * 2.3, y - dy * 1.2 + dx * 2.3),
                          (x - dx * 1.2 + dy * 2.3, y - dy * 1.2 - dx * 2.3)]), fill=ACTIVE)
    return im


def label(w, h, top, text, size, corners):
    """A button with its name on it, `h` tall about the middle of the line."""
    im, d = canvas(w, SIDE)
    y0 = (SIDE - h) / 2
    for inset, color in ((0, EDGE), (1.1, SHINE), (1.1, BODY)):
        down = 0.6 if color == BODY else 0
        d.rounded_rectangle((inset * S, (y0 + inset + down) * S, (w - inset) * S, (y0 + h - inset) * S),
                            (top - inset) * S, fill=color, corners=corners)
    font = ImageFont.truetype(FONT, round(size * S))
    x0, t0, x1, t1 = font.getbbox(text)
    d.text((w * S / 2 - (x0 + x1) / 2, (SIDE + 0.4) * S / 2 - (t0 + t1) / 2), text, font=font, fill=WHITE)
    return im


TOP, ROUND = (True, True, False, False), (True,) * 4  # clockwise from the top left
ICONS = [
    ("CIRCLE", lambda: face(SIDE, "circle", CIRCLE)),
    ("CROSS", lambda: face(SIDE, "cross", CROSS)),
    ("SQUARE", lambda: face(SIDE, "square", SQUARE)),
    ("TRIANGLE", lambda: face(SIDE, "triangle", TRIANGLE)),
    ("DPAD", lambda: dpad(("left", "right", "up", "down"))),
    ("LEFT_RIGHT", lambda: dpad(("left", "right"))),
    ("UP_DOWN", lambda: dpad(("up", "down"))),
    ("LEFT", lambda: dpad(("left",))),
    ("RIGHT", lambda: dpad(("right",))),
    ("L", lambda: label(28, 18, 7, "L", 14, TOP)),
    ("R", lambda: label(28, 18, 7, "R", 14, TOP)),
    ("START", lambda: label(42, 16, 8, "START", 10, ROUND)),
    ("SELECT", lambda: label(48, 16, 8, "SELECT", 10, ROUND)),
    ("LEFT_SMALL", lambda: dpad(("left",), 18)),  # within the result's page switch
    ("RIGHT_SMALL", lambda: dpad(("right",), 18)),
    ("CIRCLE_LARGE", lambda: face(30, "circle", CIRCLE)),  # beside Entry's 56 px words
    ("STICK", stick),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=ASSETS)
    a = ap.parse_args()
    cells = [(name, im.resize((im.width // S, im.height // S), Image.BOX)) for name, im in ((n, f()) for n, f in ICONS)]
    width = 192
    x = y = 1
    row, places = 0, []
    for name, im in cells:  # a clear border keeps the filter off the neighbours
        if x + im.width + 1 > width:
            x, y, row = 1, y + row + 2, 0
        places.append((name, x, y, im.width, im.height))
        x, row = x + im.width + 2, max(row, im.height)
    sheet = Image.new("RGBA", (width, y + row + 1))
    for (_, im), (_, x, y, _, _) in zip(cells, places):
        sheet.paste(im, (x, y))
    folder = os.path.join(a.out, "skin", "hints")
    os.makedirs(folder, exist_ok=True)
    sheet.save(os.path.join(folder, "buttons.png"), format="PNG", optimize=True)

    lines = ["// Generated by port/tools/hint_icons.py -- do not edit.", "#ifndef OTPV_HINT_CELLS_H", "#define OTPV_HINT_CELLS_H", "",
             "// Where each HintIcon stands in hints/buttons.png: x, y, w, h, a texel to a pixel of the screen.", "typedef enum {", "  HINT_NONE,"]
    lines += ["  HINT_%s," % name for name, *_ in places]
    lines += ["  HINT_ICONS", "} HintIcon;", "", "static const unsigned char otpv_hint_cells[HINT_ICONS][4] = {", "    {0, 0, 0, 0},"]
    lines += ["    {%d, %d, %d, %d}," % p[1:] for p in places]
    lines += ["};", "", "#endif  // OTPV_HINT_CELLS_H"]
    text = "\n".join(lines) + "\n"
    header = os.path.join(APP_SRC, "hint_cells.h")
    if not os.path.exists(header) or open(header, encoding="utf-8").read() != text:  # its users are not compiled again for nothing
        with open(header, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    print("hint_icons: %d buttons, %dx%d" % (len(places), *sheet.size))


if __name__ == "__main__":
    main()
