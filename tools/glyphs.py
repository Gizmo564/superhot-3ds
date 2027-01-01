#!/usr/bin/env python3
# the game's Roboto (the two weights of SUPER HOT) as rectangles per letter: source/glyphs.h
#   python3 tools/glyphs.py      (run from port/; needs Pillow)
from PIL import Image, ImageDraw, ImageFont

F = "../ExportedProject/Assets/Resources/fonts/"
EM = 72


def rects(mask, w, h):
    """runs of lit pixels, joined downwards"""
    open_, done = {}, []
    for y in range(h + 1):
        runs, x = [], 0
        while y < h and x < w:
            if mask[x, y]:
                end = x
                while end < w and mask[end, y]:
                    end += 1
                runs.append((x, end - x))
                x = end
            x += 1
        for key in [k for k in open_ if k not in runs]:
            done.append((key[0], open_[key], key[1], y - open_[key]))
            del open_[key]
        for key in runs:
            open_.setdefault(key, y)
    return done


with open("source/glyphs.h", "w") as out:
    out.write("// made by tools/glyphs.py from the game's Roboto fonts: x, y, width, height in a %d px line\n" % EM)
    out.write("#define GLYPH_EM %d\n" % EM)
    out.write("typedef struct { unsigned char x, y, w, h; } GlyphRect;\n")
    out.write("typedef struct { unsigned short first, n; unsigned char advance; } Glyph;\n")
    every, table = [], []
    for face in ("Thin", "Bold"):             # Thin like SUPER; Bold like HOT, for a word that starts with /
        font = ImageFont.truetype(F + "Roboto-%s.ttf" % face, EM)
        for code in range(32, 127):
            im = Image.new("1", (EM * 2, EM * 2), 0)
            d = ImageDraw.Draw(im)
            d.fontmode = "1"
            d.text((0, 0), chr(code), font=font, fill=1)
            r = rects(im.load(), EM * 2, EM * 2)
            assert all(max(v) < 256 for v in r)
            table.append((len(every), len(r), round(font.getlength(chr(code)))))
            every += r
    out.write("static const GlyphRect GLYPH_RECT[] = {\n")
    for i in range(0, len(every), 8):
        out.write("".join("{%d,%d,%d,%d}," % r for r in every[i:i + 8]) + "\n")
    out.write("};\nstatic const Glyph GLYPH[2][95] = {\n")
    for f in range(2):
        out.write("{" + "".join("{%d,%d,%d}," % g for g in table[f * 95:(f + 1) * 95]) + "},\n")
    out.write("};\n")
    print(len(every), "rectangles")
