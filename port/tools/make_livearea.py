# -*- coding: utf-8 -*-
"""Draw the application's pictures from OurTaikoPlay's icon (Assets/OurTaiko/Branding/AppIcon.png):

  port/vita/sce_sys/icon0.png                      128x128  the bubble; the console cuts it round
  port/vita/sce_sys/pic0.png                       960x544  shown while the application starts
  port/vita/sce_sys/livearea/contents/bg.png       840x500  the LiveArea page
  port/vita/sce_sys/livearea/contents/startup.png  280x158  the gate in the middle of that page
  docs/icon.png                                    256x256  the icon in README.md, its corners rounded

They are committed, so a build needs neither this nor the upstream checkout. The console refuses a
package whose pictures are not 8-bit indexed PNGs of these sizes: check_livearea.py, run at the end,
says what it wants. Everything is drawn large and scaled down, in flat colours, so that 256 are enough
without dithering.

The page is laid out as the Swiss International Style has it: three colours, one grotesque set flush left,
and a grid of three columns whose middle one is the gate. Rings run around the gate as around a struck
drum, in the arcs that the icon's mark is made of, each twice as heavy as the one inside it.

usage: python make_livearea.py [--preview <png>]      needs: pip install pillow numpy
       --preview also draws the bubble and the LiveArea page as the console lays them out
"""
import argparse
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import check_livearea
from otpv_paths import GAME, ROOT

ICON = os.path.join(GAME, "Branding", "AppIcon.png")
# Inter Display Bold 4.0 (SIL Open Font License, Inter-LICENSE.txt beside it), its ASCII letters:
#   pyftsubset InterDisplay-Bold.otf --unicodes=U+0020-007E --layout-features=kern
FONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fonts", "InterDisplay-Bold-ascii.otf")
SCE_SYS = os.path.join(ROOT, "port", "vita", "sce_sys")
CONTENTS = os.path.join(SCE_SYS, "livearea", "contents")

NAME, WHAT = "OurTaikoPlayV", "OurTaikoPlay for PS Vita"
ORANGE = (255, 69, 0)  # the icon's ground
PAPER, WHITE, BLACK = (242, 239, 232), (255, 255, 255), (0, 0, 0)
SCALE = 4  # drawn this many times larger

# Where LiveArea style "a1" puts the gate on bg.png, and its "Start" button on the gate.
GATE = (280, 139, 280, 158)
START = (80, 118, 120, 32)

# The rings: from one radius to another, from one angle to another (degrees, clockwise from the right). They
# leave the lower left to the name.
RINGS = [(176, 190, -160, 20, ORANGE), (204, 232, -190, -60, ORANGE), (204, 232, -20, 65, BLACK),
         (260, 316, -175, -120, BLACK), (260, 316, -75, 45, ORANGE),
         (372, 484, -150, -10, ORANGE), (372, 484, 10, 40, BLACK)]

# What of the mark, across and down, lies in the middle of what it stands on. It is heavy at its foot, and
# centred by its edges it looks too low: its centre of gravity is at (0.511, 0.561), that of the smallest
# circle around it at (0.498, 0.522). Halfway between them it rests.
BALANCE = (0.505, 0.542)


def mark():
    """The white mark of the icon as a mask, cut to its edges: green runs from the ground's to white's."""
    green = np.asarray(Image.open(ICON).convert("RGB"))[:, :, 1].astype(float)
    cover = np.clip((green - ORANGE[1]) / (255 - ORANGE[1]), 0, 1)
    mask = Image.fromarray(np.uint8(np.round(cover * 255)))
    return mask.crop(mask.point(lambda v: 255 if v > 8 else 0).getbbox())


class Sheet:
    """A picture of `size`, drawn SCALE times larger; coordinates are the finished picture's."""

    def __init__(self, size, ground):
        self.size = size
        self.image = Image.new("RGB", (size[0] * SCALE, size[1] * SCALE), ground)
        self.draw = ImageDraw.Draw(self.image)

    def ring(self, cx, cy, inner, outer, start, end, colour):
        turn = np.radians(np.linspace(start, end, 400))
        edge = [(r, t) for r, way in ((outer, turn), (inner, turn[::-1])) for t in way]
        self.draw.polygon([((cx + r * np.cos(t)) * SCALE, (cy + r * np.sin(t)) * SCALE) for r, t in edge], fill=colour)

    def rings(self, cx, cy):
        for ring in RINGS:
            self.ring(cx, cy, *ring)

    def mark(self, mask, cx, cy, height, colour):
        h = round(height * SCALE)
        w = round(h * mask.width / mask.height)
        small = mask.resize((w, h), Image.LANCZOS)
        self.image.paste(colour, (round(cx * SCALE - w * BALANCE[0]), round(cy * SCALE - h * BALANCE[1])), small)

    def text(self, left, base, size, colour, text):
        """`left` is where the ink of the first letter begins, so that lines of different sizes align."""
        font = ImageFont.truetype(FONT, size * SCALE)
        self.draw.text((left * SCALE - font.getbbox(text, anchor="ls")[0], base * SCALE), text, colour, font, "ls")

    def finish(self):
        return self.image.resize(self.size, Image.BOX)


def icon(mask, size):
    # Upstream's own size (0.78) brings the mark's corners close to the edge of the circle; a smaller one
    # keeps them clear of the bubble's rim.
    sheet = Sheet((size, size), ORANGE)
    sheet.mark(mask, size / 2, size / 2, size * 0.7, WHITE)
    return sheet.finish()


def startup(mask):
    # The console draws "Start" over the lower part, so the mark stands above it. The name is on the page.
    sheet = Sheet((280, 158), ORANGE)
    sheet.mark(mask, 140, 62, 88, WHITE)
    return sheet.finish()


def background():
    sheet = Sheet((840, 500), PAPER)
    sheet.rings(GATE[0] + GATE[2] / 2, GATE[1] + GATE[3] / 2)
    sheet.text(40, 384, 20, BLACK, WHAT)
    sheet.text(40, 452, 60, BLACK, NAME)
    return sheet.finish()


def splash(mask):
    # The gate grows, and just before it fills the screen this cuts in: the page again as a poster, with the
    # icon for the gate. The program's own first frame is this picture too, and fades from it.
    sheet = Sheet((960, 544), PAPER)
    sheet.rings(600, 218)
    sheet.ring(600, 218, 0, 150, 0, 360, ORANGE)
    sheet.mark(mask, 600, 218, 196, WHITE)
    sheet.text(46, 424, 24, BLACK, WHAT)
    sheet.text(46, 500, 76, BLACK, NAME)
    return sheet.finish()


def indexed(image):
    """The pixels as indices into 256 colours, and those colours: exact when there are no more."""
    pixels = np.asarray(image.convert("RGB"))
    colours, index = np.unique(pixels.reshape(-1, 3), axis=0, return_inverse=True)
    if len(colours) > 256:
        small = image.convert("RGB").quantize(256, Image.MEDIANCUT, kmeans=3, dither=Image.NONE)
        colours, index = np.array(small.getpalette()[:768]).reshape(-1, 3), np.asarray(small)
    index = np.uint8(index).reshape(pixels.shape[:2])
    worst = int(np.abs(colours[index].astype(int) - pixels).max())
    palette = np.zeros((256, 3), np.uint8)  # filled up: some hold that pic0.png must have all 256
    palette[:len(colours)] = colours
    return index, palette, worst


def save(image, path):
    """Only the chunks a PNG needs; Pillow would shorten the palette and may use fewer than 8 bits."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    index, palette, worst = indexed(image)
    h, w = index.shape
    rows = b"".join(b"\0" + row.tobytes() for row in index)
    data = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
            + chunk(b"PLTE", palette.tobytes()) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    print("%-48s %dx%d %6d bytes, off by at most %d of 255"
          % (os.path.relpath(path, ROOT), w, h, len(data), worst))


def rounded(size, radius):
    mask = Image.new("L", (size[0] * SCALE, size[1] * SCALE))
    ImageDraw.Draw(mask).rounded_rectangle(
        (0, 0, size[0] * SCALE - 1, size[1] * SCALE - 1), radius * SCALE, 255)
    return mask.resize(size, Image.BOX)


def preview(path):
    """The finished files as the console shows them: the bubble, the page with its gate, the splash."""
    def load(*name):
        return Image.open(os.path.join(SCE_SYS, *name)).convert("RGB")
    sheet = Image.new("RGB", (1360, 1150), (58, 74, 104))
    bubble = load("icon0.png")
    for scale, y in ((1, 60), (2, 230)):
        size = (128 * scale, 128 * scale)
        sheet.paste(bubble.resize(size, Image.LANCZOS), (180 - size[0] // 2, y), rounded(size, size[0] // 2))
    page, gate = load("livearea", "contents", "bg.png"), load("livearea", "contents", "startup.png")
    draw = ImageDraw.Draw(gate)
    draw.rounded_rectangle((START[0], START[1], START[0] + START[2], START[1] + START[3]), 10, (20, 168, 222))
    draw.text((140, 134), "Start", WHITE, ImageFont.truetype(FONT, 15), "mm")
    page.paste(gate, GATE[:2], rounded(gate.size, 10))
    ImageDraw.Draw(page).rounded_rectangle(
        (GATE[0], GATE[1], GATE[0] + GATE[2], GATE[1] + GATE[3]), 10, outline=(192, 192, 192), width=3)
    sheet.paste(page, (360, 40))
    sheet.paste(load("pic0.png"), (360, 570))
    sheet.paste(load("livearea", "contents", "startup.png"), (40, 570))
    sheet.save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--preview", metavar="PNG")
    args = parser.parse_args()
    mask = mark()
    save(icon(mask, 128), os.path.join(SCE_SYS, "icon0.png"))
    save(splash(mask), os.path.join(SCE_SYS, "pic0.png"))
    save(background(), os.path.join(CONTENTS, "bg.png"))
    save(startup(mask), os.path.join(CONTENTS, "startup.png"))
    page_icon = icon(mask, 256)
    page_icon.putalpha(rounded(page_icon.size, 56))
    page_icon.save(os.path.join(ROOT, "docs", "icon.png"), optimize=True)
    if args.preview:
        preview(args.preview)
    return check_livearea.main([SCE_SYS])


if __name__ == "__main__":
    sys.exit(main())
