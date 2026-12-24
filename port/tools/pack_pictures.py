#!/usr/bin/env python
"""Pack the staged skin's pictures into one file the console reads without decoding a PNG.

A PS Vita needs several milliseconds to open a file on its memory card and, at 444 MHz, about as long
for a PNG's row filters as for its deflate stream. A screen shows up to a hundred pictures. Here they
are one file: an index, and every picture's RGBA pixels as a raw deflate stream (port/app/src/pack.c).
Nothing is lost: what comes out is what the PNG held.

usage:
  python pack_pictures.py --skin <staged skin> [--lists port/app/assets/screens.txt] --out <pictures.pak>

--lists names the pictures each screen begins with ("<screen> <picture>" a line; the host preview writes
them with OTPV_SCREEN_LISTS=<file>). They become entries "@<screen>", and come first in the file.
"""
import argparse
import hashlib
import os
import struct
import zlib

from PIL import Image

MAGIC, VERSION = b"OTPP", 1


def deflate(data):
    z = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    return z.compress(data) + z.flush()


def pack(skin, lists, out):
    names = []
    for folder, _, files in os.walk(skin):
        for f in files:
            if f.endswith(".png"):
                names.append(os.path.relpath(os.path.join(folder, f), skin).replace(os.sep, "/"))
    names.sort()
    known, screens = set(names), {}
    for line in open(lists, encoding="utf-8") if lists else ():
        words = line.split()
        if len(words) == 2 and words[1] in known:
            screens.setdefault(words[0], []).append(words[1])

    order, seen = [], set()
    for name in [n for s in screens.values() for n in s] + names:
        if name not in seen:
            seen.add(name)
            order.append(name)

    items, body, places = {}, bytearray(), {}

    def add(name, data, w, h):
        z = deflate(data)
        if z not in places:  # some pictures are in the skin twice
            places[z] = len(body)
            body.extend(z)
        items[name] = (places[z], len(z), len(data), w, h)

    for screen, pictures in screens.items():
        add("@" + screen, "\n".join(pictures).encode(), 0, 0)
    pixels = 0
    for name in order:
        im = Image.open(os.path.join(skin, name)).convert("RGBA")
        add(name, im.tobytes(), *im.size)
        pixels += im.size[0] * im.size[1] * 4

    text, table = bytearray(), bytearray()
    ordered = sorted(items, key=lambda n: n.encode())  # as strcmp has them
    start = 20 + 24 * len(ordered) + sum(len(n.encode()) + 1 for n in ordered)
    for name in ordered:
        at, size, raw, w, h = items[name]
        table += struct.pack("<IIIIHHI", len(text), start + at, size, raw, w, h, 0)
        text += name.encode() + b"\0"
    with open(out + ".new", "wb") as f:
        f.write(MAGIC + struct.pack("<IIII", VERSION, len(ordered), len(text), start + len(body)))
        f.write(table + text + body)
    os.replace(out + ".new", out)
    print("pack_pictures: %d pictures, %.1f MB of pixels in %.1f MB" % (len(order), pixels / 1e6, (start + len(body)) / 1e6))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--skin", required=True)
    p.add_argument("--lists")
    p.add_argument("--out", required=True)
    a = p.parse_args()
    # The pictures change far less often than the program: a pack made of the same ones stays.
    made_of = hashlib.sha256()
    for path in sorted([__file__] + ([a.lists] if a.lists else []) +
                       [os.path.join(d, f) for d, _, fs in os.walk(a.skin) for f in fs if f.endswith(".png")]):
        made_of.update(os.path.relpath(path, a.skin).encode() + b"\0")
        with open(path, "rb") as f:
            made_of.update(hashlib.sha256(f.read()).digest())
    key = a.out + ".sha256"
    if os.path.exists(a.out) and os.path.exists(key) and open(key).read() == made_of.hexdigest():
        print("pack_pictures: up to date")
        return
    pack(a.skin, a.lists, a.out)
    with open(key, "w") as f:
        f.write(made_of.hexdigest())


if __name__ == "__main__":
    main()
