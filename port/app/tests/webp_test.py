#!/usr/bin/env python3
"""Compares the port's WebP decoder with libwebp (through Pillow), byte for byte.

  c++ -std=c++17 -g -O1 -fsanitize=address -I../src webp_test.cpp ../src/webp.cpp -o webp_test
  python webp_test.py ./webp_test [more.webp ...]
"""
import os, random, subprocess, sys, tempfile
from PIL import Image, ImageDraw


def picture(w, h, kind, seed):
    r = random.Random(seed)
    im = Image.new("RGBA", (w, h))
    if kind == "noise":
        im.putdata([(r.randrange(256), r.randrange(256), r.randrange(256), 255) for _ in range(w * h)])
    elif kind == "slope":
        im.putdata([(x * 255 // w, y * 255 // h, (x + y) & 255, 255) for y in range(h) for x in range(w)])
    elif kind == "clear":
        im.putdata([(x & 255, y & 255, 90, (x * 7 + y * 3) & 255) for y in range(h) for x in range(w)])
    else:  # a few flat colours: the lossless form's palettes
        d = ImageDraw.Draw(im)
        for _ in range(12):
            x, y = r.randrange(w), r.randrange(h)
            d.rectangle([x, y, x + r.randrange(1, w + 1), y + r.randrange(1, h + 1)],
                        fill=(r.choice((0, 90, 255)), r.choice((0, 200)), 40, 255))
    return im


def main():
    program, given = sys.argv[1], sys.argv[2:]
    failed = compared = 0
    with tempfile.TemporaryDirectory() as folder:
        made = []
        for n, (w, h) in enumerate([(1, 1), (16, 16), (17, 33), (130, 71), (256, 200)]):
            for kind in ("noise", "slope", "clear", "flat"):
                for name, how in (("q10", {"quality": 10}), ("q90", {"quality": 90, "method": 6}),
                                  ("lossless", {"lossless": True, "method": 5})):
                    path = os.path.join(folder, f"{kind}_{w}x{h}_{name}.webp")
                    picture(w, h, kind, n).save(path, **how)
                    made.append(path)
        raw = os.path.join(folder, "raw")
        for path in made + given:
            right = Image.open(path).convert("RGBA").tobytes()
            code = subprocess.run([program, path, raw]).returncode
            compared += 1
            if code or open(raw, "rb").read() != right:
                failed += 1
                print("FAIL", os.path.basename(path), "exit", code)
        code = subprocess.run([program, "--broken", "200"] + made[3:40:5], stdout=subprocess.DEVNULL).returncode
        if code:
            failed += 1
            print("FAIL broken copies: exit", code)
    print(f"{compared} pictures, {failed} failed")
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
