#!/usr/bin/env python3
"""The two walks through cyberspace (piCyberSpace: 23CBRSPA and 33CBRSPA) into romfs/levels/30 and 31.
Run from port/. Both use the one scene; the cage door, the back of the cage and the pillars of light are kept
apart, because the game shows and hides them."""
import functools, os, struct, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import level as L
L.guid_map = functools.lru_cache(L.guid_map)


def main():
    sc = L.Scene('piCyberSpace#1_E')
    named = {}
    for go in sc.parts:
        named.setdefault(sc.name(go), go)
    apart = {'door': named['ExitDoor'], 'back': named['CageBack'], 'light': named['EndingPillars']}
    active = sc.active
    sc.active = lambda go: True if apart['back'] in list(sc.chain(go)) else active(go)
    groups = {k: [] for k in ('base', 'door', 'back', 'light')}
    for go in sc.parts:
        chain = list(sc.chain(go))
        group = next((k for k, root in apart.items() if root in chain), 'base')
        groups[group] += [(P, f, -1, glows) for P, f, _, glows in L.geometry(sc, [], only=go)[0]]
    mesh = {}
    for k, parts in groups.items():
        V, F, _ = L.merge(parts)
        edge = np.max([np.linalg.norm(V[F[:, i]] - V[F[:, i - 1]], axis=1) for i in range(3)], axis=0)
        if k == 'base':
            F = F[edge < 100]   # the sky-sized curtains the game draws with its own shader
        mesh[k] = (V, F, L.shade_of(V, F))
        print(k, len(F), 'triangles')
    V, F, shade = mesh['base']
    chunks = L.chunked(V, F, shade)
    for n, start in ((30, (-16, 1.6, 64)), (31, (-16, 1.6, -205.8))):
        out = 'romfs/levels/%02d' % n
        os.makedirs(out, exist_ok=True)
        level = struct.pack('<4sI4f', b'LVL1', len(chunks), *start, 0) + b''.join(chunks)
        open(out + '/level_full.bin', 'wb').write(level)
        open(out + '/level_ao.bin', 'wb').write(level)
        door = mesh['door'][0][mesh['door'][1]]
        solid = V[F]
        with open(out + '/coll.bin', 'wb') as o:
            o.write(struct.pack('<II', len(solid) + len(door), len(solid)))
            o.write(np.vstack([solid, door]).astype('<f4').tobytes())
        for name in ('glass', 'lights'):
            open(out + '/%s.bin' % name, 'wb').write(struct.pack('<I', 0))
        open(out + '/doors.bin', 'wb').write(b'')
        # the parts that come and go: door, back of the cage, pillars of light
        open(out + '/extra.bin', 'wb').write(b''.join(L.pack(mesh[k][0], mesh[k][1], mesh[k][2]) for k in ('door', 'back', 'light')))
        print(out, len(chunks), 'chunks')


if __name__ == '__main__':
    main()
