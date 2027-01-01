#!/usr/bin/env python3
# a clean square pyramid for the level-ending pickup, as source/pyramid.h
#   python3 tools/pyramid.py    (run from port/)
# (the game's "Throwable Piramida" mesh is a cut-off chunk that read as a blob on the small screen)
H, S = 0.17, 0.15  # half the height, half the side of the base, metres
top = (0, H, 0)
b = [(-S, -H, -S), (S, -H, -S), (S, -H, S), (-S, -H, S)]
faces = [(top, b[1], b[0]), (top, b[2], b[1]), (top, b[3], b[2]), (top, b[0], b[3]), (b[0], b[1], b[2]), (b[0], b[2], b[3])]
with open("source/pyramid.h", "w") as out:
    out.write("// made by tools/pyramid.py; corners run anticlockwise seen from outside\n")
    out.write("static const float PYRAMID[][3] = {\n")
    for f in faces:
        for p in f:
            out.write("{%.4ff,%.4ff,%.4ff},\n" % p)
    out.write("};\n")
