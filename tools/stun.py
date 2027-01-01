#!/usr/bin/env python3
"""The three flinches of a stunned enemy (standing-stun-*.anim), posed the way the other clips were and
appended to romfs/enemy.bin and romfs/lod.bin. Run from port/, after aimwalk.py; running it again redoes them."""
import os, re, struct
import numpy as np

SCRIPTS = os.path.abspath('../build/work-scripts')
BASE, FRAMES = 8, 6     # clips before these ones; poses kept of each flinch
CLIPS = ['zeta_rig|standing-stun-0-epsilon', 'zeta_rig|standing-stun-1-epsilon.00', 'zeta_rig|standing-stun-brzuch-0-epsilon']

# the posing code of the script that baked the other clips, without the part that writes files
src = open(SCRIPTS + '/enemy.py').read()
src = src[:src.index('# name, source clip, frames')].replace("'~/work/mesh.py'", repr(SCRIPTS + '/mesh.py'))
mesh_src = open(SCRIPTS + '/mesh.py').read().replace("'~/work/pf.py'", repr(SCRIPTS + '/pf.py'))
g = {}
exec(src.replace("exec(open(__import__('os').path.expanduser(%r)).read())" % (SCRIPTS + '/mesh.py'), mesh_src), g)

V = np.dtype([('p', '<i2', 4), ('c', 'i1', 4)])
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
own = max(first + n for first, n, _ in clips[:BASE])

lod = open('romfs/lod.bin', 'rb').read()
levels = struct.unpack_from('<I', lod, 4)[0]
counts = struct.unpack_from('<%dI' % levels, lod, 8)
at, lods = 8 + 4 * levels, []
for n in counts:
    lods.append(np.frombuffer(lod, V, nframes * n, at).reshape(nframes, n))
    at += nframes * n * V.itemsize

def record(verts, normals):
    rec = np.zeros(verts.shape[:-1], V)
    rec['p'][..., :3] = np.round(verts * 1000)
    rec['c'][..., :3] = np.round(normals * 127)
    return rec

rest = g['pose'](None, 0)(g['hips'])[:3, 3].copy()
def bake(name, t):
    c = g['clip'](name)
    h = g['pose'](c, t)(g['hips'])[:3, 3]
    return g['frame'](c, t, np.array([h[0] - rest[0], 0, h[2] - rest[2]]))

# the posing must give back what is already in the file, or the vertex order is not the same
check = record(*bake('zeta_rig|fullbody-idle-0', 0)[::2])
assert len(check) == nv and np.abs(check['p'][:, :3].astype(int) - pose[0]['p'][:, :3]).max() <= 2, 'idle pose differs'

# which full vertex each vertex of the distant shapes is, found by where it is in every pose
# (the walking-while-aiming poses after the sixth clip were blended per shape, so they do not count)
base = max(first + n for first, n, _ in clips[:6])
key = {pose[:base]['p'][:, i, :3].tobytes(): i for i in range(nv)}
pick = [np.array([key[m[:base]['p'][:, i, :3].tobytes()] for i in range(m.shape[1])]) for m in lods]

new, hands, table = [], [], clips[:BASE]
for name in CLIPS:
    length = g['clip'](name)['len']
    table.append((own + len(new), FRAMES, length))
    for k in range(FRAMES):
        verts, h, normals = bake(name, length * k / (FRAMES - 1))
        new.append(record(verts, normals))
        hands.append(h.reshape(12))
new = np.array(new)

with open('romfs/enemy.bin', 'wb') as o:
    o.write(struct.pack('<4s4I', b'ENM1', nv, nshards, len(table), own + len(new)) + shard)
    o.write(b''.join(struct.pack('<IIf', *c) for c in table))
    o.write(np.vstack([hand[:own], hands]).astype('<f4').tobytes())
    o.write(np.concatenate([pose[:own], new]).tobytes())
with open('romfs/lod.bin', 'wb') as o:
    o.write(struct.pack('<4sI%dI' % levels, b'LOD1', levels, *counts))
    for m, idx in zip(lods, pick):
        tri = new['p'][:, idx, :3].astype(float).reshape(len(new), -1, 3, 3)
        n = np.cross(tri[:, :, 1] - tri[:, :, 0], tri[:, :, 2] - tri[:, :, 0])
        n /= np.linalg.norm(n, axis=2)[..., None] + 1e-9
        # which way round the shape is wound, read off the poses already there
        old = m[0]['p'][:, :3].astype(float).reshape(-1, 3, 3)
        face = np.cross(old[:, 1] - old[:, 0], old[:, 2] - old[:, 0])
        sign = np.sign((face * m[0]['c'][:, :3].reshape(-1, 3, 3)[:, 0]).sum())
        out = new[:, idx].copy()
        out['c'][..., :3] = np.repeat(np.round(n * sign * 127), 3, axis=1)
        o.write(np.concatenate([m[:own], out]).tobytes())
print('frames', own, '->', own + len(new), 'clips', len(table))
