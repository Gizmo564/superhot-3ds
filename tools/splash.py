# The picture shown while the game starts. Made from the Homebrew logo that makerom puts in a .cia: same
# layout, black background, bubbles gone, and the "homebrew" lettering replaced (or left empty).
#   python3 tools/splash.py some.cia            writes cia/logo-rocket.bin and cia/logo-blank.bin
import struct, sys, os, numpy as np
d = open(sys.argv[1], 'rb').read()
base = d.find(b'NCCH') - 0x100
off, size = struct.unpack_from('<II', d, base + 0x198)
packed = d[base + off * 0x200:base + (off + size) * 0x200]

def unlz11(d):
    assert d[0] == 0x11
    n = int.from_bytes(d[1:4], 'little'); i = 4; o = bytearray()
    while len(o) < n:
        f = d[i]; i += 1
        for b in range(8):
            if len(o) >= n: break
            if not f & (128 >> b): o.append(d[i]); i += 1; continue
            x = d[i] >> 4
            if x == 0: l = ((d[i] & 15) << 4 | d[i+1] >> 4) + 0x11; p = ((d[i+1] & 15) << 8 | d[i+2]) + 1; i += 3
            elif x == 1: l = ((d[i] & 15) << 12 | d[i+1] << 4 | d[i+2] >> 4) + 0x111; p = ((d[i+2] & 15) << 8 | d[i+3]) + 1; i += 4
            else: l = x + 1; p = ((d[i] & 15) << 8 | d[i+1]) + 1; i += 2
            for _ in range(l): o.append(o[-p])
    return bytes(o)

def lz11(s):
    o = bytearray([0x11]) + len(s).to_bytes(3, 'little'); i = 0; seen = {}
    def note(j): seen.setdefault(s[j:j+3], []).append(j)
    while i < len(s):
        flag = len(o); o.append(0)
        for b in range(8):
            if i >= len(s): break
            best, at = 0, 0
            for j in reversed(seen.get(s[i:i+3], [])[-200:]):
                if i - j > 4096: break
                l = 0
                while i + l < len(s) and l < 0x10110 and s[j+l] == s[i+l]: l += 1
                if l > best: best, at = l, j
            if best < 3: o.append(s[i]); note(i); i += 1; continue
            o[flag] |= 128 >> b; p = i - at - 1
            if best <= 16: o += bytes([(best - 1) << 4 | p >> 8, p & 255])
            elif best <= 0x110: l = best - 0x11; o += bytes([l >> 4, (l & 15) << 4 | p >> 8, p & 255])
            else: l = best - 0x111; o += bytes([0x10 | l >> 12, l >> 4 & 255, (l & 15) << 4 | p >> 8, p & 255])
            for j in range(i, i + best): note(j)
            i += best
    return bytes(o)

# ETC1 for a black and white picture: every block gets the base and table that fit it best
MOD = [(2, 8), (5, 17), (9, 29), (13, 42), (18, 60), (24, 80), (33, 106), (47, 183)]
def sub_block(px):   # 8 values -> (error, base, table, picks)
    best = None
    for base in range(16):
        for t, (a, b) in enumerate(MOD):
            vals = np.clip(base * 17 + np.array([a, b, -a, -b]), 0, 255)
            e = (px[:, None] - vals[None, :]) ** 2; pick = e.argmin(1); err = e.min(1).sum()
            if best is None or err < best[0]: best = (err, base, t, pick)
    return best
cache = {}
def block(px):       # 4x4 array
    key = px.tobytes()
    if key not in cache:
        choices = []
        for flip in (0, 1):
            a = px[:2, :] if flip else px[:, :2]; b = px[2:, :] if flip else px[:, 2:]
            A, B = sub_block(a.ravel().astype(int)), sub_block(b.ravel().astype(int))
            choices.append((A[0] + B[0], flip, A, B))
        _, flip, A, B = min(choices, key=lambda c: c[0])
        picks = np.zeros((4, 4), int)
        if flip: picks[:2, :] = A[3].reshape(2, 4); picks[2:, :] = B[3].reshape(2, 4)
        else: picks[:, :2] = A[3].reshape(4, 2); picks[:, 2:] = B[3].reshape(4, 2)
        q = (A[1] << 60 | B[1] << 56 | A[1] << 52 | B[1] << 48 | A[1] << 44 | B[1] << 40 | A[2] << 37 | B[2] << 34 | flip << 32)
        for x in range(4):
            for y in range(4):
                p = int(picks[y, x]); q |= (p & 1) << (x * 4 + y) | (p >> 1) << (16 + x * 4 + y)
        cache[key] = q.to_bytes(8, 'little')
    return cache[key]
def etc1(im):
    H, W = im.shape
    return b''.join(block(im[ty+sy:ty+sy+4, tx+sx:tx+sx+4]) for ty in range(0, H, 8) for tx in range(0, W, 8)
                    for sy in (0, 4) for sx in (0, 4))

def files(a):        # the darc's file table: name -> (start, length)
    tab = struct.unpack_from('<I', a, 16)[0]; n = struct.unpack_from('<I', a, tab + 8)[0]; out = {}
    for k in range(n):
        no, start, length = struct.unpack_from('<III', a, tab + k * 12)
        p = tab + n * 12 + (no & 0xFFFFFF); e = p
        while a[e:e+2] != b'\0\0': e += 2
        if not no >> 24: out[a[p:e].decode('utf-16le')] = (start, length)
    return out

def splash(words):
    a = bytearray(unlz11(packed)); F = files(a)
    for name, W, H, words_here in (('bubbles.bclim', 256, 256, None), ('logo.bclim', 256, 64, words)):
        s = F[name][0]; im = np.zeros((H, W), np.uint8)
        if words_here:   # the game's terminal font at twice its size, in the 225 x 40 that gets shown
            x0, y0 = (225 - 16 * len(words_here)) // 2, 4
            for i, c in enumerate(words_here):
                for y in range(16):
                    for x in range(8):
                        if FONT[ord(c) - 32][y] & (128 >> x): im[y0+2*y:y0+2*y+2, x0+16*i+2*x:x0+16*i+2*x+2] = 255
        data = etc1(im); a[s:s+len(data)] = data
    for name in ('NintendoLogo_D_00.bclyt', 'NintendoLogo_U_00.bclyt'):
        i = F[name][0] + 0x14; end = F[name][0] + F[name][1]
        while i < end:
            kind, length = struct.unpack_from('<4sI', a, i)
            if kind == b'pic1':
                pane = bytes(a[i+12:i+36]).split(b'\0')[0]
                if pane == b'waves_00': a[i+76:i+92] = b'\0\0\0\xff' * 4
                if pane.startswith(b'bubbles'): a[i+10] = 0; a[i+76:i+92] = b'\xff\xff\xff\0' * 4
            i += length
    out = lz11(bytes(a))
    assert unlz11(out) == bytes(a) and len(out) <= 0x2000, len(out)
    return out + bytes(0x2000 - len(out)), len(out)

import re
text = open(os.path.join(os.path.dirname(__file__), '../source/font.h')).read()
rows = re.findall(r'\{([^{}]*)\}', text[text.index('FONT'):])
FONT = [[int(v, 0) for v in r.replace(' ', '').split(',') if v] for r in rows[:95]]
for name, words in (('rocket', 'TEAM ROCKET'), ('blank', None)):
    data, used = splash(words)
    open(os.path.join(os.path.dirname(__file__), '../cia/logo-%s.bin' % name), 'wb').write(data)
    print(name, used, 'of 8192 bytes')
