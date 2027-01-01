#!/usr/bin/env python3
"""Put the converted levels into romfs/levels in story order. Run from port/ after level.py."""
import functools, os, re, shutil, struct, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import level
level.guid_map = functools.lru_cache(level.guid_map)
RES = '../ExportedProject/Assets/Resources/'


def people(sc, out):
    """Where you start and who is there, from the scene; anyone with no floor under him is left out."""
    coll = open(out + '/coll.bin', 'rb').read()
    total, = struct.unpack_from('<I', coll)
    T = np.frombuffer(coll, '<f4', total * 9, 8).reshape(total, 3, 3).astype(float)
    N = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])
    up = N[:, 1] > 0.6 * np.linalg.norm(N, axis=1)
    A, U, V = T[up, 0], T[up, 1] - T[up, 0], T[up, 2] - T[up, 0]
    den = U[:, 0] * V[:, 2] - V[:, 0] * U[:, 2]

    def floor(p):
        d = p - A
        u = (d[:, 0] * V[:, 2] - V[:, 0] * d[:, 2]) / den
        v = (U[:, 0] * d[:, 2] - d[:, 0] * U[:, 2]) / den
        y = A[:, 1] + u * U[:, 1] + v * V[:, 1]
        hit = (u >= 0) & (v >= 0) & (u + v <= 1) & (y < p[1] + 0.4) & (y > p[1] - 12)
        return float(p[1] - y[hit].max()) if hit.any() else 99.0

    start, yaw = level.start_of(sc)
    for name in ('level_full.bin', 'level_ao.bin'):
        with open(out + '/' + name, 'r+b') as o:
            o.seek(8)
            o.write(struct.pack('<4f', *start, yaw))
    _, fields, code = level.flow(sc)
    found = level.enemies(sc, fields, code)
    foes = [f for f in found if floor(f[2]) < 5 and abs(f[2][0]) + abs(f[2][2]) > 0.01]  # exactly at the origin: never placed
    for k, (wave, weapon, pos, facing, pace, wide, ai, flags) in enumerate(foes):
        for (x, z), to in MOVED.get(scene, {}).items():
            if abs(pos[0] - x) + abs(pos[2] - z) < 0.5:
                foes[k] = (wave, weapon, np.array(to), facing, pace, wide, ai, flags)
    if scene in START_AS_ENEMY:
        body = min((f for f in foes if f[0] == 0), key=lambda f: np.linalg.norm(f[2] - start))
        foes.remove(body)
        ahead = np.mean([f[2] for f in foes], axis=0) - body[2]
        start, yaw = body[2] + [0, 1.6, 0], float(np.arctan2(-ahead[0], -ahead[2]))
        for name in ('level_full.bin', 'level_ao.bin'):
            with open(out + '/' + name, 'r+b') as o:
                o.seek(8)
                o.write(struct.pack('<4f', *start, yaw))
    with open(out + '/spawns.bin', 'wb') as o:
        o.write(struct.pack('<I', len(foes)))
        for wave, _, pos, facing, *_ in foes:
            o.write(struct.pack('<I4f', wave, *pos, facing))
    lines = [l for l in open(out + '/level.txt') if not l.startswith(('start ', 'enemy ', 'camp '))]
    lines += ['start %.3f %.3f %.3f %.3f\n' % (*start, yaw)]
    lines += ['enemy %d %s %.3f %.3f %.3f %.3f %.2f %.2f %d %d\n' % (w, weapon, *pos, f, pace, wide, ai, flags) for w, weapon, pos, f, pace, wide, ai, flags in foes]
    lines += ['camp %.3f %.3f %.3f\n' % tuple(p) for p in level.camps(sc)]
    open(out + '/level.txt', 'w').write(''.join(lines))
    print('%s: %d enemies, %d left out (no floor), start %s' % (scene, len(foes), len(found) - len(foes), 'ok' if floor(start - [0, 1.6, 0]) < 2 else 'NO FLOOR'))


# enemies the port cannot get at where the game puts them: moved to where you can
MOVED = {'TheyAreYourTools_C_2': {(22.9, -28.9): (23.2, -2.75, -26.4)},    # behind a wire fence drawn solid here
         'TrainFight': {(5.6, -2.8): (5.6, -7.05, -2.8)}}                   # on the carriage roof
# the port has no body swapping, so where the game makes you swap to get inside, you start as that enemy
START_AS_ENEMY = {'CezaryFall_P2'}


def gates(scene, out):
    """slide.bin, and coll.bin with the triangles of things that never open put among the solid ones."""
    sc = level.Scene(scene)
    people(sc, out)
    moving = level.movers(sc)
    doors = open(out + '/doors.bin', 'rb').read()
    at, slides, opening = 0, [], []
    while at < len(doors):
        hinge = np.frombuffer(doors, '<f4', 3, at)
        nv, ni = struct.unpack_from('<2I', doors, at + 32)
        verts = np.frombuffer(doors, '<f4', nv * 4, at + 40).reshape(nv, 4)[:, :3]
        at += 40 + nv * 16 + (ni * 2 + 3 & ~3)
        go, move = min(moving, key=lambda m: np.abs(sc.place(m[0])[0] - hinge).sum())
        R = sc.world(sc.transform(go))[:3, :3]
        if move.get('world'):
            R = np.eye(3)
        shift = R / np.linalg.norm(R, axis=0) @ [move['moveX'], move['moveY'], move['moveZ']] * level.MIRROR
        if np.linalg.norm(shift) > 5:           # a tunnel or a passing train, not a door
            shift = shift * 0
        slides.append(shift)
        if move['rotateY'] or np.any(shift):
            opening.append({v.tobytes() for v in verts})
    coll = open(out + '/coll.bin', 'rb').read()
    total, static = struct.unpack_from('<2I', coll)
    tris = np.frombuffer(coll, '<f4', total * 9, 8).reshape(total, 3, 3)
    opens = np.array([i >= static and any(all(v.tobytes() in d for v in t) for d in opening)
                      for i, t in enumerate(tris)])
    with open(out + '/coll.bin', 'wb') as o:
        o.write(struct.pack('<2I', total, int((~opens).sum())) + tris[~opens].tobytes() + tris[opens].tobytes())
    with open(out + '/slide.bin', 'wb') as o:
        o.write(np.array(slides, '<f4').tobytes())
FILES = ['glass.bin', 'level_full.bin', 'level_ao.bin', 'coll.bin', 'doors.bin', 'spawns.bin', 'lights.bin', 'level.txt']
game = open(RES + 'GameData.txt', encoding='utf-8-sig').read()
words = open(RES + 'Language.en-US.en-us', encoding='utf-8-sig').read()
names = []
for m in re.finditer(r'<Level\s+scene\s*=\s*"([^"]*)"\s+name\s*=\s*"([^"]*)"', game):
    scene, key = m.group(1), m.group(2)
    src = '../build/levels/' + re.sub(r'\W+', '_', scene)
    if not os.path.isdir(src) or any(scene == s for s, _ in names):
        continue
    found = re.search(r'<data name="%s"[^>]*>\s*<value>(.*?)</value>' % re.escape(key), words, re.S)
    out = 'romfs/levels/%02d' % len(names)
    os.makedirs(out, exist_ok=True)
    for f in FILES:
        shutil.copy(src + '/' + f, out)
    gates(scene, out)
    names.append((scene, found.group(1)))
open('romfs/levels/list.txt', 'w').write(''.join(n + '\n' for _, n in names))
for i, (s, n) in enumerate(names):
    print(i, n, s)
import subprocess, sys
subprocess.run([sys.executable, 'tools/nav.py'], check=True)   # the walkable floor
