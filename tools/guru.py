#!/usr/bin/env python3
"""The error screen before the credits: the game's two guru frames as top-screen pictures. Run from port/."""
import numpy as np
from PIL import Image

for k in (1, 2):
    im = Image.open('../ExportedProject/Assets/Texture2D/guru%dSpritesheet1x1.png' % k).convert('RGBA')
    flat = Image.alpha_composite(Image.new('RGBA', im.size, (0, 0, 0, 255)), im)
    top = np.asarray(flat.convert('RGB').resize((400, 400), Image.LANCZOS))[:240]
    # the screen is stored on its side: columns of 240, bottom pixel first, blue first
    np.rot90(top, -1)[:, :, ::-1].tofile('romfs/story/guru%d.bin' % (k - 1))
