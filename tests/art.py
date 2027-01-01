import glob, os, sys
import numpy as np
from PIL import Image
src, out = sys.argv[1], sys.argv[2]
for f in sorted(glob.glob(src + "/*.0.rgb")):
    name = os.path.basename(f)[:-6]
    black = np.fromfile(f, np.uint8).reshape(2048, 2048, 3).astype(float)
    white = np.fromfile(f[:-5] + "1.rgb", np.uint8).reshape(2048, 2048, 3).astype(float)
    alpha = np.clip(1 - (white - black).mean(2) / 255, 0, 1)
    # shrink to half size (colours already carry their transparency), which smooths the edges
    small = lambda x: (x[0::2, 0::2] + x[1::2, 0::2] + x[0::2, 1::2] + x[1::2, 1::2]) / 4
    rgb, alpha = small(black), small(alpha)
    rgb = np.clip(rgb / np.maximum(alpha, 1e-3)[:, :, None], 0, 255)
    im = Image.fromarray(np.dstack([rgb, alpha * 255]).round().astype(np.uint8), "RGBA")
    if name != "level":
        im = im.crop(im.getbbox())
    im.save(f"{out}/{name}.png")
names = sorted(glob.glob(out + "/*.png"))
sheet = Image.new("RGB", (6 * 220, (len(names) + 5) // 6 * 240), (150, 150, 150))
from PIL import ImageDraw
d = ImageDraw.Draw(sheet)
for i, f in enumerate(names):
    im = Image.open(f).convert("RGBA"); im.thumbnail((200, 200))
    x, y = i % 6 * 220, i // 6 * 240
    sheet.paste(im, (x + 10, y + 10), im)
    d.text((x + 10, y + 218), os.path.basename(f), fill=(0, 0, 0))
sheet.save(src + "/sheet.png")
