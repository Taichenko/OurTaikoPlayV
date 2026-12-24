# -*- coding: utf-8 -*-
"""Check the LiveArea images the VPK carries against what a real PS Vita installs.

The Vita's package installer rejects a VPK with error 0x8010113D (usually at 99%) unless
sce_sys/icon0.png is 128x128, sce_sys/pic0.png 960x544 (optional to the console, but ours has
one) and sce_sys/livearea/contents/bg.png 840x500, all as 8-bit indexed PNGs (colour type 3)
with no transparency; startup.png is 280x158, also 8-bit indexed (it may carry transparency).
Vita3K does not check any of this. make_livearea.py draws them.

usage: python check_livearea.py [folder holding icon0.png, livearea/contents/...]
       (default: port/vita/sce_sys next to this script)
"""
import os
import struct
import sys

SPECS = [
    ("icon0.png", 128, 128, False),
    ("pic0.png", 960, 544, False),
    ("livearea/contents/bg.png", 840, 500, False),
    ("livearea/contents/startup.png", 280, 158, True),
]


def has_transparency(data):
    off = 8
    while off + 8 <= len(data):
        ln, kind = struct.unpack(">I4s", data[off:off + 8])
        if kind == b"tRNS":
            return True
        if kind == b"IEND":
            break
        off += 12 + ln
    return False


def main(args):
    base = args[0] if args else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "vita", "sce_sys")
    bad = 0
    for rel, want_w, want_h, allow_alpha in SPECS:
        path = os.path.join(base, rel)
        if not os.path.isfile(path):
            print("missing", rel)
            bad += 1
            continue
        data = open(path, "rb").read()
        if data[:8] != b"\x89PNG\r\n\x1a\n":
            print(rel, "is not a PNG")
            bad += 1
            continue
        w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", data[16:29])
        trns = has_transparency(data)
        ok = (w == want_w and h == want_h and depth == 8 and ctype == 3 and interlace == 0
              and (allow_alpha or not trns))
        print("%-34s %dx%d bit=%d colour=%d tRNS=%s  %s"
              % (rel, w, h, depth, ctype, trns, "OK" if ok else
                 "BAD (want %dx%d 8-bit indexed%s)" % (want_w, want_h,
                                                       ", alpha allowed" if allow_alpha else
                                                       ", no alpha")))
        if not ok:
            bad += 1
    # The frame XML itself: SceShell rejects a <livearea> without these attributes with
    # 0x80104004 (SCE_LIVEAREA_ERROR_XML_FORMAT); 'version="1.00"' is not the same thing.
    xml = os.path.join(base, "livearea", "contents", "template.xml")
    if not os.path.isfile(xml):
        print("missing livearea/contents/template.xml")
        bad += 1
    else:
        text = open(xml, encoding="utf-8").read()
        ok = ('format-ver="01.00"' in text and "content-rev=" in text and "<livearea" in text)
        print("%-34s %s" % ("livearea/contents/template.xml", "OK" if ok else
                            "BAD (livearea needs format-ver=\"01.00\" content-rev=...)"))
        if not ok:
            bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
