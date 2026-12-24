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
FONT = os.path.join(GAME, "Fonts", "ResourceHanRoundedCN-Heavy.ttf")  # the face of upstream's title card
SCE_SYS = os.path.join(ROOT, "port", "vita", "sce_sys")
CONTENTS = os.path.join(SCE_SYS, "livearea", "contents")

NAME = "OurTaikoPlayV"
ORANGE, RAY = (255, 69, 0), (255, 86, 18)  # the icon's ground, and a little lighter
WHITE, BLACK = (255, 255, 255), (0, 0, 0)
SCALE = 4  # drawn this many times larger

# Where LiveArea style "a1" puts the gate on bg.png, and its "Start" button on the gate.
GATE = (280, 139, 280, 158)
START = (80, 118, 120, 32)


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

    def rays(self, cx, cy, count, colour):
        """`count` rays from (cx, cy) past the edges, as wide as the gaps between them."""
        reach = 2 * max(self.image.size)
        for i in range(count):
            a, b = ((2 * i + side) * np.pi / count for side in (-0.5, 0.5))
            self.draw.polygon([(cx * SCALE, cy * SCALE)] + [
                (cx * SCALE + reach * np.cos(t), cy * SCALE + reach * np.sin(t)) for t in (a, b)], fill=colour)

    def mark(self, mask, cx, cy, height, colour):
        h = round(height * SCALE)
        w = round(h * mask.width / mask.height)
        small = mask.resize((w, h), Image.LANCZOS)
        self.image.paste(colour, (round(cx * SCALE - w / 2), round(cy * SCALE - h / 2)), small)

    def name(self, cx, cy, size, colour):
        self.draw.text((cx * SCALE, cy * SCALE), NAME, colour, ImageFont.truetype(FONT, size * SCALE), "mm")

    def finish(self):
        return self.image.resize(self.size, Image.BOX)


def icon(mask, size):
    # Upstream's own size (0.78) brings the mark's corners to 85% of the way to the edge of the circle;
    # a little smaller keeps them clear of the bubble's rim.
    sheet = Sheet((size, size), ORANGE)
    sheet.mark(mask, size / 2, size / 2, size * 0.72, WHITE)
    return sheet.finish()


def startup(mask):
    # The console draws "Start" over the lower part, so the mark stands above it. The name is on the page.
    sheet = Sheet((280, 158), WHITE)
    sheet.mark(mask, 140, 61, 92, ORANGE)
    return sheet.finish()


def background(mask):
    sheet = Sheet((840, 500), ORANGE)
    sheet.rays(GATE[0] + GATE[2] / 2, GATE[1] + GATE[3] / 2, 16, RAY)
    sheet.name(420, 400, 72, WHITE)
    return sheet.finish()


def splash(mask):
    # White on black like the title card (PresentedScene) that fades in after it.
    sheet = Sheet((960, 544), BLACK)
    sheet.mark(mask, 480, 236, 236, WHITE)
    sheet.name(480, 416, 40, WHITE)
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
    save(background(mask), os.path.join(CONTENTS, "bg.png"))
    save(startup(mask), os.path.join(CONTENTS, "startup.png"))
    page_icon = icon(mask, 256)
    page_icon.putalpha(rounded(page_icon.size, 56))
    page_icon.save(os.path.join(ROOT, "docs", "icon.png"), optimize=True)
    if args.preview:
        preview(args.preview)
    return check_livearea.main([SCE_SYS])


if __name__ == "__main__":
    sys.exit(main())
