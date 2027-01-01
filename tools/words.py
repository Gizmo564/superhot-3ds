#!/usr/bin/env python3
# draws SUPER and HOT with the game's own fonts into lists of rectangles: source/words.h
#   python3 tools/words.py      (run from port/; needs Pillow)
from PIL import Image, ImageDraw, ImageFont

F = "../ExportedProject/Assets/Resources/fonts/"

def rects(text, face, size):
    font = ImageFont.truetype(F + face, size * 4)
    big = Image.new("L", (1600, 960))
    ImageDraw.Draw(big).text((800, 480), text, 255, font, anchor="mm")
    img = big.resize((400, 240), Image.BOX)
    open_, done = {}, []
    for y in range(241):  # runs of equal brightness, joined downwards
        runs, x = [], 0
        row = [(img.getpixel((i, y)) + 42) // 85 for i in range(400)] if y < 240 else [0] * 400
        while x < 400:
            end = x
            while end < 400 and row[end] == row[x]:
                end += 1
            if row[x]:
                runs.append((x, end - x, row[x] * 85))
            x = end
        for key in [k for k in open_ if k not in runs]:
            done.append((key[0], open_[key], key[1], y - open_[key], key[2]))
            del open_[key]
        for key in runs:
            open_.setdefault(key, y)
    return done

with open("source/words.h", "w") as out:
    out.write("// made by tools/words.py: x, y, width, height, alpha on the 400 x 240 screen\ntypedef struct { short x, y, w, h, a; } WordRect;\n")
    for name, text, face, size in (("super", "SUPER", "Roboto-Thin.ttf", 112), ("hot", "HOT", "Roboto-Bold.ttf", 124)):
        r = rects(text, face, size)
        out.write(f"static const WordRect word_{name}[] = {{\n" + "".join("{%d,%d,%d,%d,%d},\n" % t for t in r) + "};\n")
        print(name, len(r), "rectangles")
