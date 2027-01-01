#!/usr/bin/env python3
"""Two more enemy animations, made from the ones there are: walking and running with the body still
aiming (the legs from the stride, everything above the hips from the aim pose). Appends them to
romfs/enemy.bin and romfs/lod.bin; running it again redoes them. Run from port/."""
import struct
import numpy as np

CLIPS, WALK, RUN, AIM = 6, 1, 2, 3
V = np.dtype([('p', '<i2', 4), ('n', 'i1', 4)])

f = open('romfs/enemy.bin', 'rb').read()
nv, nshards, nclips, nframes = struct.unpack_from('<4I', f, 4)
at = 20
shard = f[at:at + nshards * 8]
at += nshards * 8
clips = [struct.unpack_from('<IIf', f, at + 12 * k) for k in range(nclips)]
at += nclips * 12
hand = np.frombuffer(f, '<f4', nframes * 12, at).reshape(-1, 12)
at += nframes * 48
pose = np.frombuffer(f, V, nframes * nv, at).reshape(nframes, nv)
own = max(first + n for first, n, _ in clips[:CLIPS])

g = open('romfs/lod.bin', 'rb').read()
levels = struct.unpack_from('<I', g, 4)[0]
counts = struct.unpack_from('<%dI' % levels, g, 8)
at, lods = 8 + 4 * levels, []
for n in counts:
    lods.append(np.frombuffer(g, V, nframes * n, at).reshape(nframes, n))
    at += nframes * n * V.itemsize


def blend(frames):
    """the new frames for one mesh, and how far each moves the body up from the aim pose (metres)"""
    aim = frames[clips[AIM][0]]
    a = aim['p'][:, :3].astype(float)
    w = np.clip((a[:, 1] - 920) / 220, 0, 1)[:, None]
    hips = (a[:, 1] > 920) & (a[:, 1] < 1150) & (np.abs(a[:, 0]) < 250)
    out, moved = [], []
    for clip in (WALK, RUN):
        first, n, _ = clips[clip]
        for walk in frames[first:first + n]:
            b = walk['p'][:, :3].astype(float)
            d = (b[hips] - a[hips]).mean(0)
            new = walk.copy()
            new['p'][:, :3] = np.round(b * (1 - w) + (a + d) * w)
            new['n'][:, :3] = np.round(walk['n'][:, :3] * (1 - w) + aim['n'][:, :3] * w)
            out.append(new)
            moved.append(d / 1000)
    return np.array(out), moved


body, moved = blend(pose[:own])
extra_hand = np.tile(hand[clips[AIM][0]], (len(body), 1))
extra_hand[:, [3, 7, 11]] += np.array(moved)
table = clips[:CLIPS]
first = own
for clip in (WALK, RUN):
    table.append((first, clips[clip][1], clips[clip][2]))
    first += clips[clip][1]

with open('romfs/enemy.bin', 'wb') as o:
    o.write(struct.pack('<4s4I', b'ENM1', nv, nshards, len(table), own + len(body)) + shard)
    o.write(b''.join(struct.pack('<IIf', *c) for c in table))
    o.write(np.vstack([hand[:own], extra_hand]).astype('<f4').tobytes())
    o.write(np.concatenate([pose[:own], body]).tobytes())
with open('romfs/lod.bin', 'wb') as o:
    o.write(struct.pack('<4sI%dI' % levels, b'LOD1', levels, *counts))
    for frames in lods:
        o.write(np.concatenate([frames[:own], blend(frames[:own])[0]]).tobytes())
print('frames', own, '->', own + len(body))
