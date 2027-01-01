# the game's own terminal font and SUPERHOT lettering -> source/font.h
import os
from PIL import Image, ImageDraw, ImageFont
A = "../ExportedProject/Assets/"
font = ImageFont.truetype(A + "Font/clacon.ttf", 20)  # 8 pixels wide, 16 a line
rows = []
for code in range(32, 127):
    im = Image.new("1", (8, 16), 0)
    d = ImageDraw.Draw(im); d.fontmode = "1"
    d.text((0, 0), chr(code), font=font, fill=1)
    rows.append([sum(1 << (7 - x) for x in range(8) if im.getpixel((x, y))) for y in range(16)])
art = open(A + "Resources/ascii/superhot.txt", encoding="utf-8-sig").read().split("\n")[7:14]
art = [r.rstrip("\r").replace("\u2591", " ").ljust(80)[:80] for r in art]
used = [any(r[x] != " " for r in art) for x in range(80)] + [False]
spans, x = [], 0
while x < 80:
    if used[x]:
        a = x
        while used[x]:
            x += 1
        spans.append((a, x))
    x += 1
assert len(spans) == 8, spans
with open("source/font.h", "w") as o:
    o.write("// made by tools/font.py from the game's clacon.ttf and superhot.txt\n")
    o.write("static const unsigned char FONT[95][16] = {\n")
    for r in rows:
        o.write("\t{" + ",".join(map(str, r)) + "},\n")
    o.write("};\n#define ART_ROWS 7\n")
    o.write("static const char *const ART[ART_ROWS] = {\n")
    for r in art:
        o.write('\t"' + "".join("#" if c != " " else " " for c in r) + '",\n')
    o.write("};\n")
    o.write("#define ART_SPLIT %d // first column of HOT\n#define ART_LEFT %d\n#define ART_RIGHT %d\n" % (spans[5][0], spans[0][0], spans[7][1]))
