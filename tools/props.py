#!/usr/bin/env python3
"""The loose objects tools/items.py has no model for, from the game's own meshes: throwables into
romfs/props.bin, the golf club and pipe as two more kinds in romfs/items.bin. Rewrites the
"item other" lines of each level.txt, takes the baked-in copy of everything you can pick up out of the
level files, and adds the secret terminals' models. Run from port/, after tools/level.py and tools/items.py."""
import re, struct
import numpy as np
import fast_simplification
import level

PICKUPS = ('GunPickup', 'ThrowableItem', 'KatanaPickup', 'SimpleMeleeWeaponPickup', 'ActivatorPickup',
           'DetachGunPickup', 'HandGrenadePickup', 'ShatterGunPickup')

PROP_TRIS, CLUB_TRIS = 220, 400


def intact(sc, go):
    """The object's own mesh (not the shards it breaks into), in port space about its position."""
    at, _ = sc.place(go)
    V, F, n = [], [], 0
    for g, c in sc.parts.items():
        if 23 not in c or 33 not in c or go not in sc.chain(g):
            continue
        name = sc.name(g).lower()
        if 'shard' in name or name.startswith('hand'):
            continue
        for P, f, _, _ in level.geometry(sc, [], only=g)[0]:
            V.append(P * level.MIRROR - at)
            F.append(f[:, ::-1] + n)
            n += len(P)
    return (np.concatenate(V), np.concatenate(F)) if V else None


def fewer(V, F, count):
    V, F = level.weld(V, F, 0.004)
    if len(F) > count:
        V, F = fast_simplification.simplify(V.astype(np.float32), F.astype(np.int32), target_count=count, agg=7)
    return V[F]


def mesh(t):
    """count, then x y z and a colour per corner: dark, as the game draws what you can pick up"""
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    n /= np.linalg.norm(n, axis=1)[:, None] + 1e-12
    light = np.array([-0.35, 0.8, 0.48])
    shade = (8 + 54 * np.clip(np.abs(n @ (light / np.linalg.norm(light))), 0, 1) ** 1.5).astype(int)
    out = [struct.pack('<I', len(t) * 3)]
    for tri, s in zip(t, shade):
        for p in tri:
            out.append(struct.pack('<3f4B', *p, s, s, s + 3, 255))
    return b''.join(out)


def read_items(path):
    f = open(path, 'rb')
    tag, kinds = struct.unpack('<4sI', f.read(8))
    out = []
    for _ in range(kinds):
        three = []
        for _ in range(3):
            n = struct.unpack('<I', f.read(4))[0]
            three.append(f.read(n * 16))
        out.append(three)
    return out


def corners(data):
    return np.frombuffer(data, np.float32).reshape(-1, 4)[:, :3].astype(float)


CELL = 0.025  # metres: a point is "on" a surface if its cell, or the next one, holds some of it


def keys(p):
    c = np.floor(p / CELL).astype(np.int64) + 40000
    return (c[..., 0] << 34) + (c[..., 1] << 17) + c[..., 2]


def surface(V, F, step=0.012):
    """the cells a mesh passes through, and their neighbours"""
    out = [V]
    for a, b, c in V[F]:
        n = min(60, int(max(np.linalg.norm(b - a), np.linalg.norm(c - a), np.linalg.norm(c - b)) / step) + 1)
        u, v = np.mgrid[0:n + 1, 0:n + 1].reshape(2, -1) / n
        m = u + v <= 1
        out.append(a + np.outer(u[m], b - a) + np.outer(v[m], c - a))
    own = np.unique(keys(np.concatenate(out)))
    near = [own + (x << 34) + (y << 17) + z for x in (-1, 0, 1) for y in (-1, 0, 1) for z in (-1, 0, 1)]
    return np.unique(np.concatenate(near))


def lying_on(tri, clouds):
    """which triangles (n, 3, 3) lie wholly on one of these surfaces"""
    probes = keys(np.concatenate([tri, tri.mean(1)[:, None], (tri + tri[:, [1, 2, 0]]) / 2], axis=1))
    gone = np.zeros(len(tri), bool)
    for cloud in clouds:
        gone |= np.isin(probes, cloud).all(1)
    return gone


def strip_lvl(path, clouds):
    data = open(path, 'rb').read()
    count = struct.unpack_from('<I', data, 4)[0]
    out, at, taken = [data[:24]], 24, 0
    for _ in range(count):
        ball = data[at:at + 16]
        nv, ni = struct.unpack_from('<II', data, at + 16)
        verts = data[at + 24:at + 24 + nv * 16]
        start = at + 24 + nv * 16
        idx = np.frombuffer(data, '<u2', ni, start).reshape(-1, 3)
        at = start + (ni * 2 + 3) // 4 * 4
        gone = lying_on(corners(verts)[idx], clouds)
        taken += int(gone.sum())
        ind = idx[~gone].tobytes()
        out.append(ball + struct.pack('<II', nv, len(ind) // 2) + verts + ind + b'\0' * (-len(ind) % 4))
    open(path, 'wb').write(b''.join(out))
    return taken


def strip_coll(folder, clouds):
    data = open(folder + '/coll.bin', 'rb').read()
    total, solid = struct.unpack_from('<II', data)
    tri = np.frombuffer(data, '<f4', total * 9, 8).reshape(-1, 3, 3)
    glass = open(folder + '/glass.bin', 'rb').read()
    panes, at, first = struct.unpack_from('<I', glass)[0], 4, 0
    for _ in range(panes):  # range, then one chunk; the panes come first in coll.bin
        _, n = struct.unpack_from('<II', glass, at)
        first += n
        nv, ni = struct.unpack_from('<II', glass, at + 8 + 16)
        at += 8 + 24 + nv * 16 + (ni * 2 + 3) // 4 * 4
    gone = np.zeros(total, bool)
    gone[first:solid] = lying_on(tri[first:solid], clouds)
    n = int(gone.sum())
    open(folder + '/coll.bin', 'wb').write(struct.pack('<II', total - n, solid - n) + tri[~gone].astype('<f4').tobytes())
    return n


def club_kind(items, t):
    """world (grip at 0, pointing +z), in an enemy's hand, and in yours: posed as the bat is"""
    P = t.reshape(-1, 3) - t.reshape(-1, 3).mean(0)
    axis = np.linalg.svd(P, full_matrices=False)[2]
    P = P @ axis[[1, 2, 0]].T
    if np.linalg.det(axis[[1, 2, 0]]) < 0:
        P[:, 0] = -P[:, 0]
    spread = lambda m: np.ptp(P[m][:, :2], axis=0).max()
    z = P[:, 2]
    if spread(z < z.min() + 0.15 * np.ptp(z)) > spread(z > z.max() - 0.15 * np.ptp(z)):
        P *= [-1, 1, -1]  # the thick end is the far one
    P[:, 2] -= P[:, 2].min() + 0.1 * np.ptp(P[:, 2])
    length = np.ptp(P[:, 2])
    world = P.reshape(-1, 3, 3)
    # held by an enemy: the same move that takes the bat from the ground into his hand
    bat_world, bat_held, bat_view = corners(items[5][0]), corners(items[5][1]), corners(items[5][2])
    move = np.linalg.lstsq(np.c_[bat_world, np.ones(len(bat_world))], bat_held, rcond=None)[0]
    held = (np.c_[P, np.ones(len(P))] @ move).reshape(-1, 3, 3)
    # in your hand: the bat's hands and handle, and this along the line of the bat
    cut = [int(x) for x in re.search(r'bat_verts\[5\] = \{([\d,]+)\}', open('source/anim.h').read()).group(1).split(',')]
    stub, head = bat_view[:cut[0]], bat_view[cut[-2]:cut[-1]]
    a, b = stub[len(stub) // 2:].mean(0), head.mean(0)
    along = (b - a) / np.linalg.norm(b - a)
    side = np.cross(along, [0, 0, 1.0])
    side /= np.linalg.norm(side)
    turn = np.array([side, np.cross(along, side), along])
    reach = np.linalg.norm(b - a) * 1.25
    view = (P * (reach / length)) @ turn + a
    stub_t = stub.reshape(-1, 3, 3)
    return [mesh(world), mesh(held), mesh(np.concatenate([stub_t, view.reshape(-1, 3, 3)]))]


if __name__ == '__main__':
    models, known, clubs = [], {}, {}
    for i in range(29):
        path = 'romfs/levels/%02d/level.txt' % i
        lines = open(path).read().split('\n')
        want, secret = {}, None
        for k, line in enumerate(lines):
            w = line.split(' ', 6)
            if line.startswith('item other '):
                p, name = w[2:5], line.split(' ', 5)[5]
            elif line.startswith('secret '):
                secret = k
                continue
            elif w[0] == 'item' and w[1] in ('prop', 'club', 'pipe'):
                p, name = w[2:5], w[6]
            else:
                continue
            want[(name, tuple(p))] = k
        sc = level.Scene(lines[0].split(' ', 1)[1].strip())
        baked = []
        for _, script, go, _ in sc.scripts():
            if script not in PICKUPS or not sc.active(go):
                continue
            got = intact(sc, go)
            if got is not None:
                baked.append(surface(got[0] + sc.place(go)[0], got[1]))
                if script == 'ActivatorPickup' and secret is not None:
                    w = lines[secret].split()
                    lines[secret] = 'secret %s %s %s %d' % (*w[1:4], len(models))
                    models.append(mesh(fewer(*got, CLUB_TRIS)))
            name = sc.name(go)
            key = (name, tuple('%.3f' % v for v in sc.place(go)[0]))
            if key not in want:
                continue
            k = want.pop(key)
            if got is None:
                print('no mesh', i, name)
                continue
            kind = 'club' if 'golfcul' in name.lower() else 'pipe' if 'gazrurka' in name.lower() else 'prop'
            t = fewer(*got, PROP_TRIS if kind == 'prop' else CLUB_TRIS)
            model = 0
            if kind == 'prop':
                same = (re.sub(r'[ _\d()]+$', '', name.lower()), len(t), tuple(np.round(np.ptp(t.reshape(-1, 3), axis=0), 2)),
                        tuple(np.round(t[0, 0], 2)))
                if same not in known:
                    known[same] = len(models)
                    models.append(mesh(t))
                model = known[same]
            else:
                clubs.setdefault(kind, t)
            lines[k] = 'item %s %s %s %s %d %s' % (kind, *key[1], model, name)
        for name, p in want:
            print('not found', i, name, p)
        open(path, 'w').write('\n'.join(lines))
        folder = path[:-len('/level.txt')]
        print(i, len(models), 'out of the level:', strip_lvl(folder + '/level_full.bin', baked),
              strip_lvl(folder + '/level_ao.bin', baked), strip_coll(folder, baked), flush=True)
        if any(l.startswith('enemy ') and l.split()[2] == 'other' for l in lines):
            level.enemies(sc, *level.flow(sc)[1:])
            print([w for w in level.warnings if 'no model' in w])
    with open('romfs/props.bin', 'wb') as o:
        o.write(struct.pack('<4sI', b'PRP1', len(models)) + b''.join(models))
    items = read_items('romfs/items.bin')[:8]
    items += [club_kind(items, clubs[k]) for k in ('club', 'pipe')]
    with open('romfs/items.bin', 'wb') as o:
        o.write(struct.pack('<4sI', b'ITM1', len(items)))
        for k, three in enumerate(items):
            for m in three:  # the first eight were read without their counts; the new ones have them
                o.write(struct.pack('<I', len(m) // 16) + m if k < 8 else m)
    print('props', len(models), 'bytes', sum(map(len, models)))
