#!/usr/bin/env python3
"""Things that turn in the game (ObjectRotator): lifted out of the drawn rooms into romfs/levels/NN/spin.bin.
Run from port/ after pack.py. It shrinks those triangles away in level_full.bin and level_ao.bin, so the
unturned copy goes; collision is left as it was."""
import functools, itertools, os, re, struct, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import level as L
L.guid_map = functools.lru_cache(L.guid_map)

SHARE = 12000   # triangles a level's turning things split between them
CELL = 0.06


def cells(p):
    return np.floor(p / CELL).astype(int)


def surface(V, F):
    """The cells a mesh's surface passes through, and their neighbours."""
    near = set()
    for a, b, c in V[F]:
        n = int(max(np.linalg.norm(b - a), np.linalg.norm(c - a)) / (CELL / 2)) + 2
        u, v = np.meshgrid(np.linspace(0, 1, n), np.linspace(0, 1, n))
        keep = u + v <= 1
        pts = a + u[keep][:, None] * (b - a) + v[keep][:, None] * (c - a)
        near.update(map(tuple, cells(pts)))
    return {(x + i, y + j, z + k) for x, y, z in near for i, j, k in itertools.product((-1, 0, 1), repeat=3)}


def spinners(sc):
    for _, script, go, b in sc.scripts():
        if script != 'ObjectRotator' or not sc.active(go) or 'm_Enabled: 1' not in b:
            continue
        speed = np.array([float(re.search(r'\n  rotation%s: (\S+)' % k, b).group(1)) for k in 'XYZ'])
        if np.abs(speed).max() < 10:
            continue    # clock hands creeping round
        parts = [p for g in sc.parts if go in sc.chain(g) for p in L.geometry(sc, [], only=g)[0]]
        if not parts:
            continue
        V, F, _ = L.merge([(P, f, -1, glows) for P, f, _, glows in parts])
        W = sc.world(sc.transform(go))
        k = int(np.abs(speed).argmax())
        axis = W[:3, k] / np.linalg.norm(W[:3, k]) * L.MIRROR
        # a mirror turns every rotation the other way
        yield W[:3, 3] * L.MIRROR, axis, -np.radians(speed[k]), V, F


def shrink(path, near):
    d = bytearray(open(path, 'rb').read())
    n, = struct.unpack_from('<I', d, 4)
    at, gone = 24, 0
    for _ in range(n):
        nv, ni = struct.unpack_from('<2I', d, at + 16)
        P = np.frombuffer(bytes(d[at + 24:at + 24 + nv * 16]), '<f4').reshape(nv, 4)[:, :3]
        iat = at + 24 + nv * 16
        I = np.frombuffer(bytes(d[iat:iat + ni * 2]), '<u2').reshape(-1, 3).copy()
        on = np.array([tuple(c) in near for c in cells(P)])
        mid = np.array([tuple(c) in near for c in cells(P[I].mean(1))])
        bad = on[I].all(1) & mid & (I[:, 0] != I[:, 1])
        I[bad] = I[bad][:, :1]
        gone += int(bad.sum())
        d[iat:iat + ni * 2] = I.tobytes()
        at = iat + (ni * 2 + 3 & ~3)
    open(path, 'wb').write(d)
    return gone


if __name__ == '__main__':
    game = open(L.ASSETS + '/Resources/GameData.txt', encoding='utf-8-sig').read()
    names = []
    for s in re.findall(r'<Level\s+scene\s*=\s*"([^"]*)"', game):
        if os.path.isdir('../build/levels/' + re.sub(r'\W+', '_', s)) and s not in names:
            names.append(s)
    for lv, name in enumerate(names):
        if sys.argv[1:] and str(lv) not in sys.argv[1:]:
            continue
        out = 'romfs/levels/%02d' % lv
        found = list(spinners(L.Scene(name)))
        if not found:
            continue
        data, near = [struct.pack('<I', len(found))], set()
        for pivot, axis, speed, V, F in found:
            near |= surface(V, F)
            most = max(40, min(1200, SHARE // len(found)))
            if len(F) > most:   # a dense model: the same sharing out as the rooms get
                [(P, f, _, _)] = L.simplify([(V, F, -1, False)], most)
                V, F = P, f
            data.append(struct.pack('<7f', *pivot, *axis, speed) + L.pack(V, F, L.shade_of(V, F)))
        open(out + '/spin.bin', 'wb').write(b''.join(data))
        a, b = (shrink('%s/%s' % (out, f), near) for f in ('level_full.bin', 'level_ao.bin'))
        print(lv, name, len(found), 'turning,', a, b, 'triangles lifted out', flush=True)
