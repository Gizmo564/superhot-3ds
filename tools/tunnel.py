#!/usr/bin/env python3
"""The tunnel fly-through (APPtunnelsgeneric): the part of the game's TunnelsSlow recording it plays,
as romfs/story/tunnel.bin, one grey level per cell of 64 x 24. Run from port/."""
import re

FIRST, LAST = 874, 1394  # covers frames 0.565 to 0.9 of the 1547
GREY = {c: round(255 * n * 0.062) for n, c in enumerate('0123456789')}
GREY.update({c: round(255 * (0.62 + n * 0.062)) for n, c in enumerate('ABCDE')})
GREY['F'] = 255

text = open('../ExportedProject/Assets/MonoBehaviour/TunnelsSlow.asset').read()
frames = re.findall(r'^  - (.*(?:\n    .*)*)', text[text.index('\n  color:'):], re.M)
assert len(frames) == 1547
out = bytearray()
for f in frames[FIRST:LAST]:
    cells = re.sub(r"[\s']", '', f)
    assert len(cells) == 64 * 24, len(cells)
    out += bytes(GREY[c] for c in cells)
open('romfs/story/tunnel.bin', 'wb').write(out)
print(len(out) // 1536, 'frames')
