#!/usr/bin/env python3
"""30GATE: the general simplifier leaves the walls and floors bent and the chain-link fences, cables, trucks,
wheels and control desks as loose shards. This rebuilds level 25's rooms from the original shapes: small
objects and large plain ones untouched, stand-ins for the rest. Run from port/ after converting, then
tools/ao.c on the level."""
import functools, struct, sys
import numpy as np
import fast_simplification as fs
sys.path.insert(0, 'tools')
import level as L

L.guid_map = functools.lru_cache(L.guid_map)
FOLDER = 'romfs/levels/25/'


def fence(P):
    """A panel of chain link: its rails and posts, and one wire in every 0.7 m each way."""
    lo, hi = P.min(0), P.max(0)
    u = int(np.argmax([hi[0] - lo[0], 0, hi[2] - lo[2]]))        # along the panel
    mid = (lo + hi) / 2
    V, F = [], []

    def bar(a, b, wide):
        a, b = np.array(a, float), np.array(b, float)
        d = (b - a) / np.linalg.norm(b - a)
        side = np.array((-d[1], d[0])) * wide / 2
        n = len(V)
        for q in (a - side, b - side, b + side, a + side):
            p = mid.copy()
            p[u], p[1] = q
            V.append(p)
        F.extend(((n, n + 1, n + 2), (n, n + 2, n + 3), (n, n + 2, n + 1), (n, n + 3, n + 2)))

    x0, x1, y0, y1 = lo[u], hi[u], lo[1], hi[1]
    bar((x0, y1 - 0.15), (x1, y1 - 0.15), 0.3)
    bar((x0, y0 + 0.04), (x1, y0 + 0.04), 0.08)
    bar((x0 + 0.04, y0), (x0 + 0.04, y1), 0.08)
    bar((x1 - 0.04, y0), (x1 - 0.04, y1), 0.08)
    top, step = y1 - 0.3, 0.7
    for sign in (1, -1):                       # wires at 45 degrees, clipped to the panel
        for c in np.arange(x0 - (top - y0), x1 + (top - y0), step):
            ends = []
            for s in (0.0, top - y0):
                ends.append((c + sign * s, y0 + s))
            (ax, ay), (bx, by) = ends
            t0, t1 = sorted(((x0 - ax) / (bx - ax), (x1 - ax) / (bx - ax)))
            t0, t1 = max(t0, 0), min(t1, 1)
            if t1 - t0 > 0.05:
                bar((ax + (bx - ax) * t0, ay + (by - ay) * t0), (ax + (bx - ax) * t1, ay + (by - ay) * t1), 0.025)
    return np.array(V), np.array(F)


def cable(P, sides=6, segments=4):
    """L.spindle, but each ring sits where the cable is there, so the bent ones stay bent."""
    mid = P.mean(0)
    a = np.linalg.svd(P - mid, full_matrices=False)[2][0]
    t = (P - mid) @ a
    cuts = np.linspace(t.min(), t.max(), segments + 1)
    half = (cuts[1] - cuts[0]) / 2
    u = np.cross(a, (0.0, 1.0, 0.0) if abs(a[1]) < 0.9 else (1.0, 0.0, 0.0))
    u /= np.linalg.norm(u)
    v = np.cross(a, u)
    V, F = [], []
    for k, x in enumerate(cuts):
        near = P[abs(t - x) <= half]
        if not len(near):
            near = P[np.argsort(abs(t - x))[:8]]
        off = near - mid - np.outer((near - mid) @ a, a)
        centre = (off.min(0) + off.max(0)) / 2
        wide = np.percentile(np.linalg.norm(off - centre, axis=1), 90)
        for q in range(sides):
            ang = 2 * np.pi * q / sides
            V.append(mid + a * x + centre + (u * np.cos(ang) + v * np.sin(ang)) * wide * (1 if q % 2 == 0 else 0.72))
        if k:
            for q in range(sides):
                i, j = (k - 1) * sides + q, (k - 1) * sides + (q + 1) % sides
                F += [(i, j, j + sides), (i, j + sides, i + sides)]
    return np.array(V), np.array(F)


def wheel(P, sides=6):
    lo, hi = P.min(0), P.max(0)
    ax = int(np.argmin(hi - lo))
    i, j = [k for k in range(3) if k != ax]
    mid, V, F = (lo + hi) / 2, [], []
    for end in (lo[ax], hi[ax]):
        for q in range(sides):
            p = mid.copy()
            p[ax] = end
            p[i] += np.cos(2 * np.pi * q / sides) * (hi - lo)[i] / 2
            p[j] += np.sin(2 * np.pi * q / sides) * (hi - lo)[j] / 2
            V.append(p)
    for q in range(sides):
        r = (q + 1) % sides
        F += [(q, r, r + sides), (q, r + sides, q + sides)]
    for q in range(1, sides - 1):
        F += [(0, q + 1, q), (sides, sides + q, sides + q + 1)]
    return np.array(V), np.array(F)


def thinned(P, F, cell, count):
    Q, G = L.weld(P, F, cell)
    if len(G) > count:
        Q, G = fs.simplify(Q.astype(np.float32), G.astype(np.int32), target_count=count, agg=3)
    return np.array(Q, float), np.array(G)


def stand_in(name, P, F):
    if 'siatka' in name:
        return fence(P)
    if 'muscle-cable' in name:
        return cable(P)
    if name.startswith('Cylinder_00') and len(F) > 400:
        return wheel(P)
    if name.split(' (')[0] in ('Cube', 'Cube_002') and len(F) > 1500:      # the trucks
        return L.reduce(*L.weld(P, F, 0.005), 420)
    if name.startswith('duzyFiat'):
        return thinned(P, F, 0.02, 600)
    if 'konsoleta-pulpit' in name:
        return thinned(P, F, 0.035, 220)
    return None


def shape(name, P, F):
    made = stand_in(name, P, F)
    if made is not None:
        return made
    size = np.ptp(P, axis=0).max()
    if len(F) <= 200 or (size >= 4 and len(F) <= 600):
        return P, F
    return L.reduce(*L.weld(P, F, 0.005), 120)


sc = L.Scene('TowerBorder')
moving = L.movers(sc)
script, fields, code = L.flow(sc)
gone = L.broken_at_start(sc, fields, code) | L.departing(sc)
panes = [g for g in L.panes_of(sc) if g not in gone]
verts, tris, walls, n = [], [], [], 0
for go in sc.parts:
    for P, F, mover, glows in L.geometry(sc, moving, panes, gone, only=go)[0]:
        if mover >= 0:                          # glass and doors are files of their own
            continue
        V, T = shape(sc.name(go), P, F)
        V, T = np.round(V, 3) * L.MIRROR, np.asarray(T)[:, ::-1]
        shade = L.shade_of(V, T)
        if glows:
            shade[:] = 255
        verts.append(V)
        tris.append((T + n, shade))
        n += len(V)
        if 'siatka' in sc.name(go):             # solid as a whole: nobody squeezes between the wires
            lo, hi = V.min(0), V.max(0)
            thin = 0 if hi[0] - lo[0] < hi[2] - lo[2] else 2
            lo[thin] = hi[thin] = (lo[thin] + hi[thin]) / 2
            c, d = np.array((lo[0], hi[1], lo[2])), np.array((hi[0], lo[1], hi[2]))
            walls += [(lo, c, hi), (lo, hi, d)]
V = np.concatenate(verts)
F = np.concatenate([t for t, _ in tris])
shade = np.concatenate([s for _, s in tris])

# chunks: halve the widest group until there are enough of them for the sorting and culling to help
groups, mid = [np.arange(len(F))], V[F].mean(1)
while len(groups) < 96:
    k = max(range(len(groups)), key=lambda i: len(groups[i]) * np.ptp(mid[groups[i]], axis=0).max())
    g = groups.pop(k)
    axis = int(np.argmax(np.ptp(mid[g], axis=0)))
    g = g[np.argsort(mid[g, axis])]
    groups += [g[:len(g) // 2], g[len(g) // 2:]]
chunks = [L.pack(V, F[g], shade[g]) for g in groups]
data = open(FOLDER + 'level_full.bin', 'rb').read()
open(FOLDER + 'level_full.bin', 'wb').write(data[:4] + struct.pack('<I', len(chunks)) + data[8:24] + b''.join(chunks))

# collision: the panes of glass stay first and the doors last, the solid rooms between are the new ones
glass = open(FOLDER + 'glass.bin', 'rb').read()
panes_n, p, glass_tris = struct.unpack_from('<I', glass)[0], 4, 0
for _ in range(panes_n):
    first, count = struct.unpack_from('<II', glass, p)
    nv, ni = struct.unpack_from('<2I', glass, p + 24)
    p += 8 + 24 + 16 * nv + (2 * ni + 3) // 4 * 4
    glass_tris += count
coll = open(FOLDER + 'coll.bin', 'rb').read()
total, solid = struct.unpack_from('<II', coll)
T = np.frombuffer(coll, '<f4', total * 9, 8).reshape(total, 3, 3)
new = np.concatenate([T[:glass_tris], V[F].astype('<f4'), np.array(walls, '<f4')])
open(FOLDER + 'coll.bin', 'wb').write(struct.pack('<II', len(new) + total - solid, len(new))
                                       + new.astype('<f4').tobytes() + T[solid:].astype('<f4').tobytes())
print('%d triangles, %d chunks, glass %d, doors %d, collision %d' % (
    len(F), len(chunks), glass_tris, total - solid, len(new) + total - solid))
