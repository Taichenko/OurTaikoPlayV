# -*- coding: utf-8 -*-
"""Make the fonts the port loads from the ones in OurTaikoPlay's Fonts folder:

  ui.ttf     ResourceHanRoundedCN-Heavy.ttf, copied
  title.ttf  the Edo title font, a CFF .otf whose cubic outlines become TrueType quadratics
             (stb_truetype and the Vita build both read the same .ttf)
  zh.ttf     FZPangWa GBK, copied: UiFontSet.asset's first face for Chinese
  faces.bin  a byte for each character of the BMP, from which ui_font.c picks a text's face:
             bits 0-1 its script in HanScripts.txt (1 Japanese, 2 Simplified, 3 Traditional),
             bits 2, 3, 4 whether ui.ttf, title.ttf, zh.ttf have it

usage: python make_fonts.py [--out <folder>]      needs: pip install fonttools
"""
import argparse
import os
import shutil

from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont, newTable

from otpv_paths import GAME, ROOT

FONTS = os.path.join(GAME, "Fonts")
UI = "ResourceHanRoundedCN-Heavy.ttf"
TITLE = "\u5927\u6c5f\u6237\u52d8\u4ead\u6d41.otf"
ZH = "\u65b9\u6b63\u80d6\u5a03GBK.ttf"
SCRIPTS = os.path.join(GAME, "Resources", "UiFonts", "HanScripts.txt")
MAX_ERR_EM = 1.0 / 1000  # outline tolerance, as a fraction of the em


def otf_to_ttf(src, dst):
    font = TTFont(src)
    order = font.getGlyphOrder()
    glyph_set = font.getGlyphSet()
    max_err = font["head"].unitsPerEm * MAX_ERR_EM
    glyphs = {}
    for name in order:
        pen = TTGlyphPen(None)
        glyph_set[name].draw(Cu2QuPen(pen, max_err, reverse_direction=True))
        glyphs[name] = pen.glyph()

    font["loca"] = newTable("loca")
    glyf = font["glyf"] = newTable("glyf")
    glyf.glyphOrder = order
    glyf.glyphs = glyphs
    for name in order:
        glyphs[name].recalcBounds(glyf)
    hmtx = font["hmtx"]
    for name in order:
        hmtx[name] = (hmtx[name][0], getattr(glyphs[name], "xMin", 0))

    maxp = font["maxp"]
    maxp.tableVersion = 0x00010000
    for field in ("maxPoints", "maxContours", "maxCompositePoints", "maxCompositeContours",
                  "maxTwilightPoints", "maxStorage", "maxFunctionDefs", "maxInstructionDefs",
                  "maxStackElements", "maxSizeOfInstructions", "maxComponentElements",
                  "maxComponentDepth"):
        setattr(maxp, field, 0)
    maxp.maxZones = 1
    maxp.recalc(font)

    font["post"].formatType = 3.0  # glyph names are not needed
    for tag in ("CFF ", "CFF2", "VORG"):
        if tag in font:
            del font[tag]
    font.sfntVersion = "\x00\x01\x00\x00"
    font.save(dst)
    return len(order)


def face_table(paths):
    table = bytearray(0x10000)
    with open(SCRIPTS, encoding="utf-8") as f:
        sets = f.read().split("\n")
    for script, line in ((3, sets[2]), (2, sets[1]), (1, sets[0])):  # TextScripts.Classify asks in reverse
        for c in line:
            table[ord(c)] = script
    kana = [*range(0x3041, 0x30FB), *range(0x30FC, 0x3100), *range(0x31F0, 0x3200), 0x3005, *range(0xFF66, 0xFF9E)]
    for c in kana:
        table[c] = 1
    for i, path in enumerate(paths):
        has = TTFont(path).getBestCmap()
        for c in range(0x10000):
            if c < 0x20 or c in has or chr(c).isspace():
                table[c] |= 4 << i
    return table


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "fonts"))
    out = ap.parse_args().out
    os.makedirs(out, exist_ok=True)
    shutil.copyfile(os.path.join(FONTS, UI), os.path.join(out, "ui.ttf"))
    n = otf_to_ttf(os.path.join(FONTS, TITLE), os.path.join(out, "title.ttf"))
    shutil.copyfile(os.path.join(FONTS, ZH), os.path.join(out, "zh.ttf"))
    with open(os.path.join(out, "faces.bin"), "wb") as f:
        f.write(face_table([os.path.join(out, name) for name in ("ui.ttf", "title.ttf", "zh.ttf")]))
    print("wrote ui.ttf, title.ttf (%d glyphs), zh.ttf and faces.bin to %s" % (n, out))


if __name__ == "__main__":
    main()
