#!/usr/bin/env python3
"""TowerTop3 draws its "you can hotswitch" trigger box with the editor's Trigger material, which the game never
shows; converted as a wall it shuts the corridor and the last level cannot be started. This takes it out of
level 28's collision and meshes. Run from port/ after converting."""
import struct

FOLDER = 'romfs/levels/28/'
LO, HI = (5.29, -3.46, -21.46), (8.11, 0.01, -20.44)


def inside(points):
    return all(LO[k] <= p[k] <= HI[k] for p in points for k in range(3))


data = open(FOLDER + 'coll.bin', 'rb').read()
total, solid = struct.unpack_from('<II', data)
keep = [data[8 + 36 * i: 44 + 36 * i] for i in range(total)]
out = [(i, t) for i, t in enumerate(keep) if not inside([struct.unpack_from('<3f', t, 12 * v) for v in range(3)])]
gone = total - len(out)
open(FOLDER + 'coll.bin', 'wb').write(struct.pack('<II', len(out), sum(1 for i, _ in out if i < solid)) + b''.join(t for _, t in out))
print('coll.bin: %d triangles out' % gone)

for name in ('level_full.bin', 'level_ao.bin'):
    d = bytearray(open(FOLDER + name, 'rb').read())
    p, gone = 24, 0
    while p + 24 <= len(d):
        nv, ni = struct.unpack_from('<2I', d, p + 16)
        p += 24
        V = [struct.unpack_from('<3f', d, p + 16 * k) for k in range(nv)]
        p += 16 * nv
        for k in range(0, ni, 3):
            at = p + 2 * k
            abc = struct.unpack_from('<3H', d, at)
            if len(set(abc)) > 1 and inside([V[j] for j in abc]):
                struct.pack_into('<3H', d, at, abc[0], abc[0], abc[0])
                gone += 1
        p += (2 * ni + 3) // 4 * 4
    open(FOLDER + name, 'wb').write(d)
    print('%s: %d triangles out (%d bytes left over)' % (name, gone, len(d) - p))
