#!/usr/bin/env python3
"""The game's walls are boxes you can stand on, but their drawn meshes often have no top face, and the port
collides with what is drawn. This adds the top of every solid box collider to coll.bin, so that the ways
over the walls (to the terminals) work. Run from port/ after converting; running it twice is harmless."""
import functools, struct, sys
import numpy as np
sys.path.insert(0, 'tools')
import level as L

L.guid_map = functools.lru_cache(L.guid_map)
LEVELS = [int(a) for a in sys.argv[1:]] or [1, 2, 5, 9, 10, 20, 23, 27, 28]  # where a terminal could not be reached


def core(folder):
    """The final level's core: you fall into it from above, so nothing may be added over it."""
    try:
        for line in open(folder + '/finale.txt'):
            if line.startswith('core '):
                return [float(v) for v in line.split()[1:]]
    except FileNotFoundError:
        return None


def tops(sc):
    skip = set(L.panes_of(sc)) | {g for g, _ in L.movers(sc)}
    for t, b in sc.docs.values():
        if t != 65 or 'm_IsTrigger: 1' in b or 'm_Enabled: 0' in b:
            continue
        go = L.ref(b, 'm_GameObject')
        if sc.transform(go) is None or not sc.active(go) or any(g in skip for g in sc.chain(go)):
            continue
        W = sc.world(sc.transform(go))
        P = (np.array(L.CUBE_P) * L.vec(b, 'm_Size') + L.vec(b, 'm_Center')) @ W[:3, :3].T + W[:3, 3]
        P = P * L.MIRROR
        for f in np.array(L.CUBE_F):
            n = np.cross(P[f[1]] - P[f[0]], P[f[2]] - P[f[0]])
            mid = P[f].mean(0) - P.mean(0)
            if np.linalg.norm(n) > 1e-6 and abs(n[1]) / np.linalg.norm(n) > 0.9 and mid[1] > 0:
                yield P[f]


for num in LEVELS:
    folder = 'romfs/levels/%02d' % num
    sc = L.Scene(open(folder + '/level.txt').readline().split(' ', 1)[1].strip())
    data = open(folder + '/coll.bin', 'rb').read()
    total, solid = struct.unpack_from('<II', data)
    T = np.frombuffer(data, '<f4', offset=8).reshape(-1, 3, 3)
    have = {t.tobytes() for t in T}
    c = core(folder)
    new = [t for t in np.array(list(tops(sc)), '<f4') if t.tobytes() not in have and
           not (c and np.hypot(*(np.clip((c[0], c[2]), t.min(0)[[0, 2]], t.max(0)[[0, 2]]) - (c[0], c[2]))) < c[3])]
    if new:
        T = np.concatenate([T[:solid], np.array(new, '<f4'), T[solid:]])
        open(folder + '/coll.bin', 'wb').write(struct.pack('<II', len(T), solid + len(new)) + T.tobytes())
    print('%02d: %d faces added' % (num, len(new)))
