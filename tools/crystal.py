#!/usr/bin/env python3
"""32CORE's core: the converter lost most of two sides of the big pyramid, and in the game it is red crystal
while it can be entered (HotswitchableObject.Enterable), which is all of each fight. This swaps the converted
faces in level 28 for the original ones, in red. Run from port/ after converting."""
import functools, struct, sys
import numpy as np
sys.path.append('tools')                          # appended: tools/secrets.py must not hide Python's own
import level as L

L.guid_map = functools.lru_cache(L.guid_map)
FOLDER = 'romfs/levels/28/'

sc = L.Scene('TowerTop3')
for go in sc.parts:
    if sc.name(go).startswith('piramida-krysztalowa'):
        parts, _ = L.geometry(sc, [], [], set(), only=go)
        if parts:                                 # the other copies are switched off
            break
P, F = parts[0][0] * L.MIRROR, parts[0][1][:, ::-1]
LO, HI = P.min(0) - 0.1, P.max(0) + 0.1


def normals(T):
    n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])
    return n / (np.linalg.norm(n, axis=1)[:, None] + 1e-12)


real = P[F]
faces = normals(real)


def old_face(tri):
    """A converted triangle lying on one of the pyramid's own faces."""
    if not ((tri >= LO) & (tri <= HI)).all():
        return False
    n = normals(tri[None])[0]
    near = (np.abs(faces @ n) > 0.95) & (np.abs(((tri.mean(0) - real[:, 0]) * faces).sum(1)) < 0.15)
    return bool(near.any())


for name in ('level_full.bin', 'level_ao.bin'):
    data = open(FOLDER + name, 'rb').read()
    chunks, p, out, gone = struct.unpack_from('<I', data, 4)[0], 24, [], 0
    for _ in range(chunks):
        nv, ni = struct.unpack_from('<2I', data, p + 16)
        size = 24 + 16 * nv + (2 * ni + 3) // 4 * 4
        chunk = bytearray(data[p:p + size])
        V = np.frombuffer(data, '<f4', nv * 4, p + 24).reshape(nv, 4)[:, :3]
        for k in range(0, ni, 3):
            at = 24 + 16 * nv + 2 * k
            abc = struct.unpack_from('<3H', chunk, at)
            if len(set(abc)) > 1 and old_face(V[list(abc)]):
                struct.pack_into('<3H', chunk, at, abc[0], abc[0], abc[0])
                gone += 1
        out.append(bytes(chunk))
        p += size
    # the faces again, each one shade of red by the way it looks
    shade = np.clip(150 + 90 * (faces @ np.array((0.35, 0.85, 0.4))), 110, 240).astype(int)
    verts = b''.join(struct.pack('<3f4B', *v, int(s), int(s) // 10, int(s) // 10, 255)
                     for t, s in zip(real, shade) for v in t)
    centre = (P.min(0) + P.max(0)) / 2
    index = np.arange(3 * len(F), dtype='<u2').tobytes()
    index += b'\0' * (-len(index) % 4)
    out.append(struct.pack('<4f2I', *centre, np.linalg.norm(P - centre, axis=1).max(), 3 * len(F), 3 * len(F)) + verts + index)
    assert len(out) <= 128
    open(FOLDER + name, 'wb').write(data[:4] + struct.pack('<I', len(out)) + data[8:24] + b''.join(out))
    print('%s: %d faces replaced by %d' % (name, gone, len(F)))
