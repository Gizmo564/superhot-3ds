#!/usr/bin/env python3
"""Turns one SUPERHOT scene into the files the 3DS port loads.

  python3 tools/level.py SCENE [--out DIR] [--check]

SCENE is the name used in GameData.txt, e.g. CageFight. Needs numpy,
fast_simplification and gcc. Levels over the triangle budget are simplified.
Writes level_full.bin, level_ao.bin, coll.bin, doors.bin, spawns.bin, lights.bin
and level.txt (start, enemies with weapons and waves, lying items, moving parts).
--check compares the result with the files in romfs/.
"""
import argparse, glob, os, re, struct, subprocess, sys, tempfile
import numpy as np
import fast_simplification

PORT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = os.path.dirname(PORT)
ASSETS = GAME + '/ExportedProject/Assets'
CODE = GAME + '/Assembly-CSharp'
MAX_CHUNKS, MAX_LIGHTS = 128, 32      # limits in source/main.c
MAX_ENEMIES = 8                       # source/world.h
BUDGET = 30000                        # triangles; CageFight has 23,000 and runs at full speed
AO_LIMIT = 4 << 20                    # bytes of level_ao.bin before the corner shading is cut coarser
WEAPONS = ['fist', 'pistol', 'shotgun', 'rifle', 'random_gun', 'random_attacker',
           'random_attacker_melee', 'random', 'civilian', 'katana', 'melee']  # WeaponSelector.cs
CUBE_P = [[x, y, z] for x in (-.5, .5) for y in (-.5, .5) for z in (-.5, .5)]
CUBE_F = [[0,1,3],[0,3,2],[4,6,7],[4,7,5],[0,4,5],[0,5,1],[2,3,7],[2,7,6],[0,2,6],[0,6,4],[1,5,7],[1,7,3]]
QUAD_P = [[-.5,-.5,0],[.5,-.5,0],[-.5,.5,0],[.5,.5,0]]
QUAD_F = [[0,3,1],[3,0,2]]
MIRROR = np.array([1, 1, -1])         # the game is left-handed, the 3DS right-handed
warnings = []


# ---- reading Unity files ----
def guid_map():
    out = {}
    for meta in glob.glob(ASSETS + '/**/*.meta', recursive=True):
        g = re.search(r'guid: (\w+)', open(meta, errors='ignore').read(400))
        if g:
            out[g.group(1)] = meta[:-5]
    return out


def vec(text, key):
    m = re.search(key + r': \{x: ([^,]+), y: ([^,]+), z: ([^,}]+)(?:, w: ([^}]+))?\}', text)
    return [float(x) for x in m.groups() if x is not None]


def ref(text, key):
    m = re.search(key + r': \{fileID: (-?\d+)', text)
    return m.group(1) if m else '0'


def refs(text):
    return re.findall(r'fileID: (-?\d+)', text)


class Scene:
    def __init__(self, name):
        found = glob.glob(ASSETS + '/Scenes/**/%s.unity' % glob.escape(name), recursive=True)
        if not found:
            sys.exit('no scene called ' + name)
        self.scene_name = name
        self.guid = guid_map()
        self.docs = {}                  # id -> (class id, text), in file order
        for d in re.split(r'^--- !u!', open(found[0], errors='ignore').read(), flags=re.M)[1:]:
            head, body = d.split('\n', 1)
            self.docs[head.split('&')[1].split()[0]] = (int(head.split()[0]), body)
        self.parts = {}                 # game object -> {class id: component id}
        for i, (t, b) in self.docs.items():
            if t in (4, 224, 23, 33, 95, 111):
                self.parts.setdefault(ref(b, 'm_GameObject'), {})[4 if t == 224 else t] = i
        self.cache = {}

    def text(self, i):
        return self.docs[i][1]

    def name(self, go):
        return self.text(go).split('m_Name: ')[1].split('\n')[0]

    def asset(self, guid):
        return os.path.splitext(os.path.basename(self.guid.get(guid, '')))[0]

    def transform(self, go):
        return self.parts.get(go, {}).get(4)

    def chain(self, go):
        """The object and every parent, nearest first."""
        t = self.transform(go)
        while t in self.docs:
            g = ref(self.text(t), 'm_GameObject')
            yield g
            t = ref(self.text(t), 'm_Father')

    def active(self, go):
        return all('m_IsActive: 1' in self.text(g) for g in self.chain(go))

    def world(self, t):
        if t not in self.docs:
            return np.eye(4)
        if t not in self.cache:
            b = self.text(t)
            x, y, z, w = vec(b, 'm_LocalRotation')
            R = np.array([[1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)],
                          [2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)],
                          [2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)]])
            M = np.eye(4)
            M[:3, :3] = R * np.array(vec(b, 'm_LocalScale'))
            M[:3, 3] = vec(b, 'm_LocalPosition')
            self.cache[t] = self.world(ref(b, 'm_Father')) @ M
        return self.cache[t]

    def place(self, go):
        """Position and facing of an object in the port's space."""
        M = self.world(self.transform(go))
        f = M[:3, 2] * MIRROR
        return M[:3, 3] * MIRROR, float(np.arctan2(-f[0], -f[2]))

    def scripts(self):
        """(component id, script name, game object, text) for every script in the scene."""
        for i, (t, b) in self.docs.items():
            m = t == 114 and re.search(r'm_Script: \{fileID: -?\d+, guid: (\w+)', b)
            if m:
                yield i, self.asset(m.group(1)), ref(b, 'm_GameObject'), b


meshes = {}


def read_mesh(path):
    if path not in meshes:
        s = open(path, errors='ignore').read()
        sub = [(int(a), int(n), int(bv)) for a, n, bv in
               re.findall(r'firstByte: (\d+)\s+indexCount: (\d+)\s+topology: \d+\s+baseVertex: (\d+)', s)]
        wide = re.search(r'm_IndexFormat: (\d)', s).group(1) == '1'
        ib = bytes.fromhex(re.search(r'm_IndexBuffer: ([0-9a-f]*)', s).group(1))
        n = int(re.search(r'm_VertexCount: (\d+)', s).group(1))
        data = bytes.fromhex(re.search(r'_typelessdata: ([0-9a-f]*)', s).group(1))
        channels = [tuple(map(int, c)) for c in
                    re.findall(r'- stream: (\d+)\s+offset: (\d+)\s+format: (\d+)\s+dimension: (\d+)', s)]
        size = {0: 4, 1: 2, 2: 1, 3: 1, 4: 2, 5: 2, 6: 1, 7: 1, 8: 2, 9: 2, 10: 4, 11: 4}
        stride = {}
        for stream, off, fmt, dim in channels:
            if dim & 15:
                stride[stream] = max(stride.get(stream, 0), off + size[fmt] * (dim & 15))
        stream, off, fmt, _ = channels[0]          # positions
        assert fmt == 0
        start = 0
        for k in range(stream):
            start = (start + stride.get(k, 0) * n + 15) // 16 * 16
        step = (stride[stream] + 3) // 4 * 4
        raw = np.frombuffer(data, np.uint8, offset=start)[:step * n].reshape(n, step)
        V = raw[:, off:off + 12].copy().view('<f4').astype(np.float64)
        I = np.frombuffer(ib, '<u4' if wide else '<u2').astype(np.int64)
        meshes[path] = (V, I, sub, 4 if wide else 2)
    return meshes[path]


# ---- geometry ----
def movers(sc):
    """Objects the level script swings or slides (ObjectTransformer): the cage gates."""
    out = []
    for _, script, go, b in sc.scripts():
        if script == 'ObjectTransformer':
            keys = ('rotateX', 'rotateY', 'rotateZ', 'moveX', 'moveY', 'moveZ')
            out.append((go, {k: float(re.search(r'  %s: (\S+)' % k, b).group(1)) for k in keys}))
    code = flow(sc)[2]
    fields = flow(sc)[1]
    for name in re.findall(r'ActivateMoveScript\((\w+)\)', code):       # lift doors: moveObject, in world space
        m = re.search(r'  %s: \{fileID: (-?\d+)' % name, fields)
        for _, script, go, b in sc.scripts():
            if m and script == 'moveObject' and go == m.group(1):
                move = {k: 0.0 for k in ('rotateX', 'rotateY', 'rotateZ')}
                move.update({'move' + a: float(re.search(r'  newPos%s: (\S+)' % a, b).group(1)) for a in 'XYZ'})
                out.append((go, dict(move, world=True)))
    after = code.find('SpawnEnemy(')                  # walls the script takes away part way through: they sink
    for m in re.finditer(r'Deactivate\((\w+)\)', code):
        f = re.search(r'  %s: \{fileID: (-?\d+)' % m.group(1), fields)
        if 0 <= after < m.start() and f and f.group(1) in sc.parts:
            move = {k: 0.0 for k in ('rotateX', 'rotateY', 'rotateZ', 'moveX', 'moveZ')}
            out.append((f.group(1), dict(move, moveY=-4.0, world=True)))
    return [(go, move) for go, move in out if go not in departing(sc)]


def rides(sc):
    """The subway train: its Animation plays TrainRideIn as the level starts. The port moves it itself."""
    return [go for go, c in sc.parts.items() if 111 in c and '60651a10d2b5ada47b5464301d3e9b54' in sc.text(c[111])]


# vehicles that drive in as the level starts (Animator, object name, clip)
DRIVES = {'TirAlley': ('AnimatedTrack', 'TrackAnimation'), 'bunnyJump': ('Prezydent w garazu', 'bunnyJumpMadMax')}
DRIVE_KEYS = 9


def curve(text, section):
    """The keys of a clip's first curve in a section: (times, values)."""
    body = text[text.index('  %s:' % section):]
    body = body[:body.index('    path:')]
    keys = re.findall(r'time: (\S+)\s+value: \{([^}]*)\}', body)
    return (np.array([float(t) for t, _ in keys]),
            np.array([[float(x.split(':')[1]) for x in v.split(',')] for _, v in keys]))


def drive(sc, assets):
    """A vehicle's run as (game object, seconds, [x, z, yaw] relative to where it stops). Stands it where it stops."""
    if sc.scene_name not in DRIVES:
        return None
    name, clip = DRIVES[sc.scene_name]
    go = next(g for g in sc.parts if sc.name(g) == name)
    text = open(os.path.join(assets, 'AnimationClip', clip + '.anim')).read()
    pt, pos = curve(text, 'm_PositionCurves')
    rt, rot = curve(text, 'm_RotationCurves')
    span = pt[-1]
    turn = np.unwrap(2 * np.arctan2(rot[:, 1], rot[:, 3]))
    keys = []
    for t in np.linspace(0, span, DRIVE_KEYS):
        p = np.array([np.interp(t, pt, pos[:, k]) for k in range(3)]) * MIRROR
        keys.append((p[0] - pos[-1, 0], p[2] + pos[-1, 2], -(np.interp(t, rt, turn) - turn[-1])))
    # stand it at the end of its run, so that its mesh and what you bump into are there
    T = sc.transform(go)
    sc.cache.clear()
    y = turn[-1]
    M = np.eye(4)
    M[:3, :3] = np.array([[np.cos(y), 0, np.sin(y)], [0, 1, 0], [-np.sin(y), 0, np.cos(y)]]) \
        * np.array(vec(sc.text(T), 'm_LocalScale'))
    M[:3, 3] = pos[-1]
    sc.cache[T] = M
    return go, float(span), keys


def crash_box(sc, go, square=False):
    """What kills you on a driving vehicle: the box colliders on its rigidbody (crashOnCollision, CrashPlayer),
    as (hinge x, z, then lows and highs) around them all, where the vehicle stops. Call after drive().
    square: for a vehicle that stops at an angle, turn the box to fit it and add that angle at the end."""
    points = []
    for _, script, g, b in sc.scripts():
        if script == 'crashOnCollision' and go in sc.chain(g) and 'CrashPlayer: 1' in b:
            for d in sc.docs.values():
                if d[0] == 65 and 'm_GameObject: {fileID: %s}' % g in d[1] and 'm_Enabled: 1' in d[1]:
                    c, size = vec(d[1], 'm_Center'), np.array(vec(d[1], 'm_Size'))
                    M = sc.world(sc.transform(g))
                    points += [(M @ np.append(np.array(c) + size / 2 * np.array([i, j, k]), 1))[:3] * MIRROR
                               for i in (-1, 1) for j in (-1, 1) for k in (-1, 1)]
    if not points:
        return None
    p, hinge = np.array(points), sc.place(go)[0]

    def turned(a):
        q, c, s = p - hinge, np.cos(a), np.sin(a)
        return hinge + np.stack([c * q[:, 0] - s * q[:, 2], q[:, 1], s * q[:, 0] + c * q[:, 2]], 1)

    yaw = min(np.radians(np.arange(-45, 45, 0.5)), key=lambda a: np.ptp(turned(a)[:, 0]) * np.ptp(turned(a)[:, 2])) if square else 0.0
    q = turned(yaw)
    return [hinge[0], hinge[2], *q.min(0), *q.max(0)] + ([yaw] if square else [])


def departing(sc):
    """Things that set off by themselves as the level starts and do not come back: trains."""
    out = set()
    for _, script, go, b in sc.scripts():
        if script == 'ObjectTransformer' and 'AnimateOnStart: 1' in b and 'm_Enabled: 1' in b:
            if max(abs(float(v)) for v in re.findall(r'  move[XYZ]: (\S+)', b)) > 5:
                out.add(go)
    return out


def panes_of(sc):
    """Breakable glass: game object -> the id of its BreakGlass script."""
    return {go: i for i, script, go, _ in sc.scripts() if script == 'BreakGlass' and sc.active(go)}


def broken_at_start(sc, fields, code):
    """Panes the level script breaks itself: by name, or by firing a bullet through them."""
    panes = panes_of(sc)
    out = set()
    for name in re.findall(r'(\w+)\.Break\(\)', code):
        m = re.search(r'  %s: \{fileID: (-?\d+)' % name, fields)
        out |= {go for go, i in panes.items() if m and m.group(1) in (go, i)}
    shots = re.findall(r'(\w+)\.LaunchInDirectionWithSpeed\(new Vector3\(([-\d.]+)f, ([-\d.]+)f, ([-\d.]+)f\)', code)
    for name, *way in shots:
        m = re.search(r'  %s: \{fileID: (-?\d+)' % name, fields)
        if not m or m.group(1) not in sc.docs:
            continue
        i = m.group(1)
        go = i if sc.docs[i][0] == 1 else ref(sc.text(i), 'm_GameObject')
        o = sc.world(sc.transform(go))[:3, 3]
        d = np.array([float(v) for v in way])
        d /= np.linalg.norm(d)
        along = o + d * np.arange(0, 40, 0.05)[:, None]
        for pane in panes:
            P = pane_points(sc, pane)
            if P is not None and ((along >= P.min(0) - 0.15) & (along <= P.max(0) + 0.15)).all(1).any():
                out.add(pane)
    return out


def pane_points(sc, go):
    for P, _, _, _ in geometry(sc, [], only=go)[0]:
        return P


# Things the general simplifier ruins, in the two tower scenes: they get their own shape and their own
# triangles, outside the level's budget.
CARE = ('TowerCorridor', 'TowerTop3', 'newStaircase', 'CezaryTower00b_2_P')
FIXED = {}                                      # id of a part's triangle list -> the list (kept alive)


def spindle(P, sides=10, segments=5):
    """A straight round thing along any axis (the hanging muscle cables): rings that follow its width,
    every other corner pulled in so the ridges draw as separate strands."""
    mid = P.mean(0)
    axis = np.linalg.svd(P - mid, full_matrices=False)[2]
    a, u, v = axis[0], axis[1], axis[2]
    t = (P - mid) @ a
    r = np.linalg.norm(P - mid - np.outer(t, a), axis=1)
    cuts = np.linspace(t.min(), t.max(), segments + 1)
    half = (cuts[1] - cuts[0]) / 2
    V, F = [], []
    for k, x in enumerate(cuts):
        near = abs(t - x) <= half
        wide = np.percentile(r[near], 90) if near.any() else 0.05
        for q in range(sides):
            ang = 2 * np.pi * q / sides
            V.append(mid + a * x + (u * np.cos(ang) + v * np.sin(ang)) * wide * (1 if q % 2 == 0 else 0.72))
        if k:
            for q in range(sides):
                i, j = (k - 1) * sides + q, (k - 1) * sides + (q + 1) % sides
                F += [(i, j, j + sides), (i, j + sides, i + sides)]
    V, F = np.array(V), np.array(F)
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    out = V[F].mean(1) - mid
    out -= np.outer(out @ a, a)
    if (n * out).sum() < 0:
        F = F[:, ::-1]
    return V, F


def careful(name, P, F):
    """The part's own stand-in, or None to simplify it like everything else."""
    if 'muscle-cable' in name:
        return spindle(P)
    if 'step-ladder' in name:                   # thin rails and rungs: half the triangles is the floor
        if len(F) <= 900:
            return P, F
        Q, G = weld(P, F, 0.004)
        Q, G = fast_simplification.simplify(Q.astype(np.float32), G.astype(np.int32), target_count=900, agg=3)
        return Q.astype(np.float64), G.astype(np.int64)
    if 'monorail-train' in name:                # long flat panels: join near corners first, then thin
        Q, G = weld(P, F, 0.06)
        if len(G) > 3000:
            Q, G = fast_simplification.simplify(Q.astype(np.float32), G.astype(np.int32), target_count=3000, agg=5)
        return Q.astype(np.float64), G.astype(np.int64)
    if 'Amiga monitor' in name:                 # already light
        return P, F
    if 'konsoleta-pulpit' in name:              # the control desks and their screens
        Q, G = weld(P, F, 0.012)
        if len(G) > 450:
            Q, G = fast_simplification.simplify(Q.astype(np.float32), G.astype(np.int32), target_count=450, agg=3)
        return Q.astype(np.float64), G.astype(np.int64)
    return None


def see_through(sc):
    """Boxes round what is drawn on the Obstruction layer: the swap's ray does not stop there (TeleportPower.cs)."""
    out = []
    for go, c in sc.parts.items():
        if 23 in c and 33 in c and sc.active(go) and re.search(r'm_Layer: 21\b', sc.text(go)):
            for p in geometry(sc, [], only=go)[0]:
                q = p[0] * MIRROR
                out.append('see ' + ' '.join('%.3f' % v for v in [*(q.min(0) - 0.1), *(q.max(0) + 0.1)]))
    return out


def carried(sc, panes, moving):
    """Glass that is part of a moving door: (pane as the game numbers it, which door), to travel with it."""
    mover_of = {go: k for k, (go, _) in enumerate(moving)}
    out, n = [], 0
    for go in panes:
        if not geometry(sc, [], (go,), only=go)[0]:
            continue                                   # no shape: it got no number
        door = next((mover_of[g] for g in sc.chain(go) if g in mover_of), -1)
        if door >= 0:
            out.append((n, door))
        n += 1
    return out, n


def geometry(sc, moving, panes=(), gone=(), only=None):
    """Every drawn mesh as (positions, triangles, mover index or -1, glows), in game space."""
    parts, skipped = [], {}
    mover_of = {go: k for k, (go, _) in enumerate(moving)}

    def skip(why):
        skipped[why] = skipped.get(why, 0) + 1

    pane_of = {go: 100 + k for k, go in enumerate(panes)}
    for go, c in sc.parts.items():
        if 23 not in c or 33 not in c or only not in (None, go) or any(g in gone for g in sc.chain(go)):
            continue
        renderer, flt = sc.text(c[23]), sc.text(c[33])
        if not sc.active(go):
            skip('inactive')
            continue
        names = [sc.name(g) for g in sc.chain(go)]
        if names[0].startswith('EnemyFactory') or '_Camera' in names:
            skip('spawn marker or camera')       # the game's scripts hide these
            continue
        if 'm_Enabled: 1' not in renderer:
            skip('hidden')
            continue
        if '43689a95147b19b4ba39819d7d606cea' in renderer:
            skip('trigger box')                   # drawn with the Trigger material, which is never seen
            continue
        W = sc.world(c[4])
        builtin = re.search(r'm_Mesh: \{fileID: (10202|10210), guid: 0000000000000000e', flt)
        if builtin:
            P, F = (QUAD_P, QUAD_F) if builtin.group(1) == '10210' else (CUBE_P, CUBE_F)
            P, F = np.array(P), np.array(F)
        else:
            m = re.search(r'm_Mesh: \{fileID: -?\d+, guid: (\w+)', flt)
            if not m or not sc.guid.get(m.group(1), '').endswith('.asset'):
                skip('built-in or missing mesh')
                continue
            try:
                V, I, sub, width = read_mesh(sc.guid[m.group(1)])
                first = int(re.search(r'firstSubMesh: (\d+)', renderer).group(1))
                count = int(re.search(r'subMeshCount: (\d+)', renderer).group(1))
                if count:   # Unity merged the static meshes: take only this object's share
                    W, sub = sc.world(ref(renderer, 'm_StaticBatchRoot')), sub[first:first + count]
                F = np.concatenate([I[fb // width:fb // width + n] + bv for fb, n, bv in sub]).reshape(-1, 3)
            except Exception as e:
                skip('unreadable mesh (%s)' % type(e).__name__)
                continue
            used, F = np.unique(F, return_inverse=True)
            P, F = V[used], F.reshape(-1, 3)
        P = P @ W[:3, :3].T + W[:3, 3]
        if np.linalg.det(W[:3, :3]) < 0:
            F = F[:, ::-1]
        mats = re.findall(r'guid: (\w+)', renderer.split('m_Materials:')[1].split('m_StaticBatch')[0])
        glows = any('white emission' in sc.asset(g) for g in mats)
        mover = pane_of.get(go, next((mover_of[g] for g in sc.chain(go) if g in mover_of), -1))
        if sc.scene_name in CARE and mover < 0:
            own = careful(sc.name(go), P, F)
            if own is not None:
                P, F = own
                FIXED[id(F)] = F
        parts.append((P, F, mover, glows))
    return parts, skipped


# ---- fewer triangles ----
def weld(P, F, cell):
    """Corners in the same cell become one (an original vertex); flattened triangles go."""
    _, first, inv = np.unique(np.round(P / cell).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    F = inv.ravel()[F]
    return P[first], F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 0] != F[:, 2])]


def area(P, F):
    return np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1).sum() / 2


def lathe(P):
    """An upright round thing (bottle, keg, barrel, post): rings that keep its width, shoulder and neck."""
    lo, hi = P.min(0), P.max(0)
    x, h, z = hi - lo
    wide_side = max(x, z)
    if not (0.15 <= h <= 2.5 and 0.5 * wide_side <= h <= 8 * wide_side and wide_side < 1.15 * min(x, z)):
        return None
    mid = (lo + hi) / 2
    r = np.hypot(P[:, 0] - mid[0], P[:, 2] - mid[2])
    if r.max() > 0.56 * wide_side:                           # a box's corners stick out further than a circle
        return None
    wide = P[r >= 0.8 * r.max(), 1].max()                    # the shoulder
    neck = wide + 0.3 * (hi[1] - wide)
    above = P[:, 1] > neck + 0.01 * h
    thin = r[above].max() if above.any() else r.max()
    rings = [(lo[1], r.max()), (wide, r.max()), (neck, thin), (hi[1], thin)]
    n = 6 if wide_side < 0.3 else 10
    a = np.arange(n) * 2 * np.pi / n
    V = np.array([(mid[0] + q * np.cos(t), y, mid[2] + q * np.sin(t)) for y, q in rings for t in a])
    F = [t for k in range(3) if rings[k + 1][0] - rings[k][0] > 0.005 or abs(rings[k + 1][1] - rings[k][1]) > 0.005
         for i in range(n) for j in [(i + 1) % n]
         for t in ([k*n+i, k*n+n+i, k*n+n+j], [k*n+i, k*n+n+j, k*n+j])]
    F += [[3*n, 3*n + i + 1, 3*n + i] for i in range(1, n - 1)]    # the top
    return V, np.array(F)


def reduce(P, F, cap, ladder=(1, 2, 4)):
    """About cap triangles, without the object changing its outline or its surface much.
    A round or thin thing may take up to four times its share rather than turn into shards."""
    if len(F) <= cap:
        return P, F
    round_one = lathe(P)
    if round_one and len(F) > len(round_one[1]) and cap < 2 * len(round_one[1]):
        return round_one
    lo, hi = P.min(0), P.max(0)
    size = (hi - lo).max()
    surface = area(P, F)
    if size >= 2 and len(F) <= 150:            # walls and pillars: moving one corner shows
        return P, F
    slack = min(max(0.1, size * 0.1), 0.2)

    def good(Q, G):
        return (len(G) and np.abs(np.r_[Q.min(0) - lo, Q.max(0) - hi]).max() < slack
                and 0.75 * surface <= area(Q, G) <= 1.25 * surface)

    for more in ladder:
        if len(F) <= 1.5 * cap * more:
            return P, F
        Q, G = fast_simplification.simplify(P.astype(np.float32), F.astype(np.int32), target_count=int(cap * more), agg=5)
        if len(G) <= 1.5 * cap * more and good(Q, G):
            return Q.astype(np.float64), G.astype(np.int64)
    best = rough = (P, F)
    for k in (64, 32, 16, 10, 6, 4, 3):        # coarser and coarser grids
        Q, G = weld(P, F, max(size / k, 1e-3))
        if len(G) and len(G) < len(rough[1]):
            rough = (Q, G)
        if len(G) and len(G) < len(best[1]) and good(Q, G):
            best = (Q, G)
        if len(best[1]) <= 6 * cap:
            return best
    x, y, z = hi - lo                          # a small, dense, stubborn thing (radiator fins) can be its bounding
    if size < 1 or (size < 3 and surface >= 2 * (x*y + y*z + z*x)):   # box; an open frame must not be: it would shut a way
        return np.array([np.where(np.array(c) < 0, lo, hi) for c in CUBE_P]), np.array(CUBE_F)
    return rough if len(best[1]) > 8 * cap and good(*rough) else best     # big and stubborn: a rough copy will do


def simplify(parts, budget):
    """Shares the budget out by surface area, so dense little props give up the most."""
    kept = [part for part in parts if id(part[1]) in FIXED]
    if kept:
        share = max(budget - sum(len(F) for _, F, _, _ in kept) // 2, budget // 2)
        return simplify([part for part in parts if id(part[1]) not in FIXED], share) + kept
    if sum(len(F) for _, F, _, _ in parts) <= budget:
        return parts
    welded = []
    for P, F, mover, glows in parts:
        P, F = weld(P, F, 0.005)
        if len(F) and (np.ptp(P, axis=0).max() >= 0.15 or glows or mover >= 0):
            welded.append((P, F, mover, glows))
    n = np.array([len(F) for _, F, _, _ in welded])
    a = np.array([area(P, F) for P, F, _, _ in welded])
    floor = np.minimum(n, 8)
    share, tries = budget, []
    for ladder in ((1, 2, 4), (1, 2, 4), (1, 2, 4), (1, 2), (1, 2), (1,)):   # ask for less, then allow less
        low, high = 0.0, 1e7
        for _ in range(60):
            mid = (low + high) / 2
            if np.clip(a * mid, floor, n).sum() > share:
                high = mid
            else:
                low = mid
        caps = np.clip(a * low, floor, n)
        out = [(*reduce(P, F, int(cap), ladder), mover, glows) for (P, F, mover, glows), cap in zip(welded, caps)]
        total = sum(len(F) for _, F, _, _ in out)
        tries.append((total, out))
        if 0.9 * budget <= total <= 1.15 * budget:
            break
        share *= budget / total
    fits = [t for t in tries if t[0] <= 1.15 * budget]
    return (max(fits, key=lambda t: t[0]) if fits else min(tries, key=lambda t: t[0]))[1]


def merge(parts):
    """One vertex and triangle list in port space, rounded to a millimetre."""
    V, F, D, n = [], [], [], 0
    for P, f, mover, _ in parts:
        V += [[float('%.3f' % x) for x in p] for p in P]
        F += [f + n]
        D += [mover] * len(f)
        n += len(P)
    return np.array(V) * MIRROR, np.concatenate(F)[:, ::-1], np.array(D)


def shade_of(V, F):
    light = np.array([0.35, 0.85, 0.4])
    light /= np.linalg.norm(light)
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    n /= np.linalg.norm(n, axis=1)[:, None] + 1e-12
    return (np.round((170 + 75 * (n @ light)) / 8) * 8).clip(0, 255).astype(int)


def pack(V, F, shade, alpha=255):
    """One chunk: bounding ball, counts, vertices with colour, 16-bit indices."""
    verts, ind = {}, []
    for t in range(len(F)):
        for k in F[t]:
            ind.append(verts.setdefault((k, shade[t]), len(verts)))
    assert len(verts) < 65536
    P = np.array([V[k] for k, _ in verts])
    centre = (P.min(0) + P.max(0)) / 2
    radius = np.linalg.norm(P - centre, axis=1).max()
    data = b''.join(struct.pack('<3f4B', *V[k], s, s, s, alpha) for k, s in verts)
    idx = np.array(ind, '<u2').tobytes()
    idx += b'\0' * (-len(idx) % 4)
    return struct.pack('<4f2I', *centre, radius, len(verts), len(ind)) + data + idx


def chunked(V, F, shade):
    """Chunks on a grid of 8 m or more; a cell too full for 16-bit indices is split."""
    side = 8.0
    while True:                       # bigger cells for sprawling levels
        cell = np.floor(V[F].mean(1) / side).astype(int)
        if len(np.unique(cell, axis=0)) <= MAX_CHUNKS:
            break
        side *= 1.25
    out = []
    for c in np.unique(cell, axis=0):
        here = np.flatnonzero((cell == c).all(1))
        for part in np.array_split(here, len(here) // 20000 + 1):
            out.append(pack(V, F[part], shade[part]))
    return out


# ---- what the level script does ----
def story_flow(scene):
    """The flow control the story's first visit asks for (GameData.txt), if it names one."""
    game = open(ASSETS + '/Resources/GameData.txt', encoding='utf-8-sig').read()
    for m in re.finditer(r'<Level\b([^>]*?)/?>', game[game.index('<Story>'):game.index('</Story>')]):
        attr = dict(re.findall(r'(\w+)\s*=\s*"([^"]*)"', m.group(1)))
        if attr['scene'] == scene:
            return attr.get('flowControl')


def flow(sc):
    """The level's own flow-control script: its fields in the scene and its code."""
    want = story_flow(sc.scene_name)
    for _, script, go, b in sc.scripts():
        path = '%s/%s.cs' % (CODE, script)
        if 'FlowControl' in script and script not in ('LevelFlowControl', 'FadingFlowControl') and os.path.exists(path):
            # LevelSetup switches on the child named after the story's flowControl, otherwise the active one runs
            if want and sc.name(go) != want:
                continue
            return script, b, open(path, errors='ignore').read()
    warnings.append('no level script found')
    return None, '', ''


def waves(sc, fields, code):
    """(spawner -> wave from a list field, object -> wave from a call)."""
    listed, called = {}, {}
    if 'secondWaveSpawners:' in fields:       # CageFight: they wait behind the gates
        for i in refs(fields.split('secondWaveSpawners:')[1].split('secondWaveEnemies')[0]):
            listed[i] = 1
    n = 0
    for field in re.findall(r'\b(?:SpawnEnemy|Activate)\((\w+)\)', code):
        m = re.search(r'  %s: \{fileID: (-?\d+)' % field, fields)
        if m and m.group(1) in sc.docs and sc.docs[m.group(1)][0] == 1:
            found = any(s == 'PejAiFactory' and m.group(1) in sc.chain(go) for _, s, go, _ in sc.scripts())
            if found:
                n += 1
                called[m.group(1)] = n
    return listed, called


def children(sc, go):
    return [g for g in sc.parts if list(sc.chain(g))[1:2] == [go]]


def spawners(sc, called):
    """PejAiSpawner: sends copies of its factories, a few at a time, to the places under its Points."""
    out = []
    for _, script, go, b in sc.scripts():
        if script != 'PejAiSpawner' or 'Endless: 1' in b:
            continue
        if not sc.active(go) and not any(g in called for g in sc.chain(go)):
            continue
        points = [p for c in children(sc, go) if sc.name(c) == 'Points' for p in children(sc, c)]
        if points:
            left, most = (int(re.search(k + r': (\d+)', b).group(1)) for k in ('EnemiesLeft', 'MaxEnemiesOnScene'))
            out.append((go, points, min(left, SPAWNER_CAP), most))
    return out


SWITCHED_ON = ('CageFight', 'hallOfFame')


def camps(sc):
    return [sc.place(go)[0] for _, s, go, _ in sc.scripts() if s == 'PejAiCampingPoint']


def enemies(sc, fields, code):
    listed, called = waves(sc, fields, code)
    initers = {go: b for _, s, go, b in sc.scripts() if s == 'PejAiIniter'}
    senders = spawners(sc, called)
    templates = {go: [] for go, *_ in senders}
    every_sender = {go for _, script, go, _ in sc.scripts() if script == 'PejAiSpawner'}
    out, left = [], 0
    for i, script, go, b in sc.scripts():
        if script != 'PejAiFactory':
            continue
        sender = next((g for g in sc.chain(go) if g in every_sender), None)
        wave = listed.get(i)
        if wave is None:
            wave = next((called[g] for g in sc.chain(go) if g in called), None)
        groups = [sc.name(g) for g in sc.chain(go)]
        # the endless, ultra and unused variants are other modes of the level, not the story
        if any('Endless' in n or 'not-used' in n or n == 'UltraEnemies' for n in groups):
            continue
        if sender is not None and sender not in templates:
            continue
        if wave is None:
            wave = next((int(n[0]) - 1 for n in groups if re.match(r'[123](st|nd|rd)Wave', n)), None)
        if wave is None and sender is None:
            # the story variant's root is switched on by the game when the level starts
            if not all('m_IsActive: 1' in sc.text(g) for g in sc.chain(go) if sc.name(g) != 'LevelFlowControlNormal'):
                left += 1                      # switched off and nothing switches it on
                continue
            wave = 0
        init = initers.get(ref(b, 'Initer'), '')           # a game object holding the settings
        m = re.search(r'  Weapon: (\d+)', init)
        if not m:
            warnings.append('an enemy with no weapon setting; assumed pistol')
        weapon = WEAPONS[int(m.group(1))] if m else 'pistol'
        if weapon == 'melee':
            g = re.search(r'  MeleeWeapon: \{fileID: -?\d+, guid: (\w+)', init)
            weapon = kind_of(sc.asset(g.group(1))) if g else 'fist'
        # how fast he handles his weapon, where the spawner's settings say so
        m = re.search(r'  weaponSpeedMultiplier: ([\d.]+)', init)
        pace = float(m.group(1)) if m and 'overrideWeaponSpeedMultiplier: 1' in init else 1.0
        m = re.search(r'  spread: ([\d.]+)', init)
        wide = float(m.group(1)) if m and 'overrideSpread: 1' in init else 1.0
        m = re.search(r'  AIArchetype: (\d+)', init)
        ai = int(m.group(1)) if m else 0
        if ai == 6 and sc.scene_name in SWITCHED_ON:    # the level's script makes its idlers offensive later
            ai = 0
        flags = ('DontAllowWeaponPickup: 1' in init) + 2 * ('standStillWhileShooting: 1' in init)
        if sender is not None:
            templates[sender].append((weapon, pace, wide, ai, flags))
            continue
        pos, yaw = sc.place(go)
        out.append(((wave, 0), weapon, pos, yaw, pace, wide, ai, flags))
    for go, points, count, most in senders:
        wave = next((called[g] for g in sc.chain(go) if g in called), 0)
        for n in range(count if templates[go] else 0):
            pos, yaw = sc.place(points[n % len(points)])
            weapon, pace, wide, ai, flags = templates[go][n % len(templates[go])]
            out.append(((wave, 1 + n // max(1, most)), weapon, pos, yaw, pace, wide, ai, flags))
    order = sorted({e[0] for e in out})
    out = [(order.index(e[0]), *e[1:]) for e in out]
    if left:
        warnings.append('%d switched-off spawner(s) that the level script never names were left out' % left)
    return sorted(out, key=lambda e: e[0])


MAX_PANES = 96
SPAWNER_CAP = 10           # some never run out in the game (one says 666)


def kind_of(name):
    n = name.lower()
    for word, kind in (('baseball', 'bat'), ('katana', 'katana'), ('shotgun', 'shotgun'), ('machine', 'rifle'),
                       ('rifle', 'rifle'), ('pistol', 'pistol'), ('butelka', 'bottle'), ('bottle', 'bottle'),
                       ('vase', 'vase'), ('wazon', 'vase'), ('golfcul', 'club'), ('gazrurka', 'pipe'), ('shovel', 'pipe')):
        if word in n:
            return kind
    warnings.append('no model in the port yet for: ' + name)
    return 'other'


def items(sc):
    out = []
    for _, script, go, _ in sc.scripts():
        if script in ('GunPickup', 'ThrowableItem', 'KatanaPickup', 'SimpleMeleeWeaponPickup') and sc.active(go):
            name = sc.name(go)
            out.append((kind_of(name), sc.place(go)[0], name))
    return out


def start_of(sc):
    cams = [i for i, (t, b) in sc.docs.items() if t == 1 and 'm_TagString: MainCamera' in b]
    # the player's own camera, not the ones for screenshots or the endless mode's summary
    cams.sort(key=lambda i: (sc.name(i) != 'StandardCamera', 'm_IsActive: 0' in sc.text(i)))
    return sc.place(cams[0])


# ---- writing ----
def convert(name, out, bake=True):
    sc = Scene(name)
    os.makedirs(out, exist_ok=True)
    ride = rides(sc)
    run = drive(sc, ASSETS)
    moving = movers(sc) + [(go, {'rotateY': 0.0}) for go in ride + ([run[0]] if run else [])]
    riding = [k for k, (go, _) in enumerate(moving) if go in ride]
    driving = [k for k, (go, _) in enumerate(moving) if run and go == run[0]]
    script, fields, code = flow(sc)
    gone = broken_at_start(sc, fields, code) | departing(sc)
    panes = [go for go in panes_of(sc) if go not in gone]
    parts, skipped = geometry(sc, moving, panes, gone)
    raw = sum(len(F) for _, F, _, _ in parts)
    parts = simplify(parts, BUDGET)
    V, F, D = merge(parts)
    start, yaw = start_of(sc)

    static = F[D < 0]
    glass = [F[D == 100 + k] for k in range(len(panes)) if (D == 100 + k).any()]
    if len(glass) > MAX_PANES:
        warnings.append('%d panes of glass; the game holds %d' % (len(glass), MAX_PANES))
        glass = glass[:MAX_PANES]
    parked = F[np.isin(D, driving)]                            # solid where it pulls up
    doors = F[(D >= 0) & (D < 100) & ~np.isin(D, riding + driving)]  # nothing bumps into a passing train
    shade = shade_of(V, static)
    centre = V[static].mean(1)
    lights = []
    for P, _, _, glows in parts:
        if glows:
            a, b = P.min(0) * MIRROR, P.max(0) * MIRROR
            lo, hi = np.minimum(a, b), np.maximum(a, b)
            lights.append((lo + hi) / 2)
            shade[((centre >= lo - 0.01) & (centre <= hi + 0.01)).all(1)] = 255

    chunks = chunked(V, static, shade)
    with open(out + '/level_full.bin', 'wb') as o:
        o.write(struct.pack('<4sI4f', b'LVL1', len(chunks), *start, yaw) + b''.join(chunks))
    with open(out + '/coll.bin', 'wb') as o:
        # glass, then everything solid, then the doors
        solid = sum(len(g) for g in glass) + len(static) + len(parked)
        o.write(struct.pack('<II', solid + len(doors), solid))
        o.write(V[np.vstack([*glass, static, parked, doors])].astype('<f4').tobytes())
    with open(out + '/glass.bin', 'wb') as o:
        o.write(struct.pack('<I', len(glass)))
        first = 0
        for g in glass:
            o.write(struct.pack('<II', first, len(g)) + pack(V, g, shade_of(V, g), 90))
            first += len(g)
    with open(out + '/doors.bin', 'wb') as o:       # hinge, swing (mirroring reverses it), one mesh
        for k, (go, move) in enumerate(moving):
            if not (D == k).any():
                warnings.append('moving part %s has no mesh' % sc.name(go))
                continue
            o.write(struct.pack('<4f', *sc.place(go)[0], -np.radians(move['rotateY'])))
            o.write(pack(V, F[D == k], shade_of(V, F[D == k])))
            if any(v for key, v in move.items() if key not in ('rotateY', 'world')):
                warnings.append('moving part %s also slides or tilts, which the port cannot do yet' % sc.name(go))

    foes = enemies(sc, fields, code)
    with open(out + '/spawns.bin', 'wb') as o:
        o.write(struct.pack('<I', len(foes)))
        for wave, _, pos, facing, *_ in foes:
            o.write(struct.pack('<I4f', wave, *pos, facing))
    kept = lights[:MAX_LIGHTS]
    with open(out + '/lights.bin', 'wb') as o:
        o.write(struct.pack('<I', len(kept)) + b''.join(struct.pack('<3f', *p) for p in kept))

    lying = items(sc)
    give = re.search(r'  (?:giveWeapon|WeaponToGivePrefab): \{fileID: -?\d+, guid: (\w+)', fields)
    with open(out + '/level.txt', 'w') as o:
        o.write('scene %s\nscript %s\n' % (name, script))
        o.write('start %.3f %.3f %.3f %.3f\n' % (*start, yaw))
        if give:
            o.write('give %s\n' % kind_of(sc.asset(give.group(1))))
        for wave, weapon, pos, facing, pace, wide, ai, flags in foes:
            o.write('enemy %d %s %.3f %.3f %.3f %.3f %.2f %.2f %d %d\n' % (wave, weapon, *pos, facing, pace, wide, ai, flags))
        for pos in camps(sc):
            o.write('camp %.3f %.3f %.3f\n' % tuple(pos))
        for kind, pos, obj in lying:
            o.write('item %s %.3f %.3f %.3f %s\n' % (kind, *pos, obj))
        for k in riding:
            o.write('ride %d\n' % sum((D == j).any() for j in range(k)))
        for k in driving:
            o.write('drive %d %.3f %s\n' % (sum((D == j).any() for j in range(k)), run[1],
                                            ' '.join('%.2f %.2f %.3f' % key for key in run[2])))
        box = crash_box(sc, run[0], sc.scene_name == 'TirAlley') if driving else None
        if box:
            o.write('crash %s\n' % ' '.join('%.3f' % v for v in box))
        for line in see_through(sc):
            o.write(line + '\n')
        for pane, k in carried(sc, panes, moving)[0]:      # glass that goes with its door
            if (D == k).any():
                o.write('carry %d %d\n' % (pane, sum((D == j).any() for j in range(k))))
        for go, move in moving:
            o.write('mover %s %g\n' % (sc.name(go), move['rotateY']))
        if any(move.get('world') for _, move in moving):
            o.write('gated\n')       # stays shut until the second wave

    if bake:
        with tempfile.TemporaryDirectory() as tmp:         # baked corner shading: level_ao.bin
            subprocess.run(['gcc', '-O2', '-I' + PORT + '/source', PORT + '/tools/ao.c', PORT + '/source/world.c',
                            PORT + '/source/sound.c', PORT + '/source/nav.c', '-lm', '-o', tmp + '/ao'], check=True, stderr=subprocess.DEVNULL)
            # 0.45 m is what CageFight uses; bigger levels start coarser so the bake stays short
            surface = area(V, static)
            first = 0.45 if surface <= 14000 else 1.5 if surface <= 20000 else 4.0
            for edge in [e for e in (0.45, 1.5, 4.0, 8.0) if e >= first]:
                try:
                    subprocess.run([tmp + '/ao', out, str(edge)], check=True, timeout=100)
                except subprocess.TimeoutExpired:
                    continue
                if os.path.getsize(out + '/level_ao.bin') <= AO_LIMIT:
                    break
            else:
                warnings.append('corner shading did not finish or is over the size limit')

    if len(chunks) > MAX_CHUNKS:
        warnings.append('%d chunks; the game allows %d' % (len(chunks), MAX_CHUNKS))
    if len(foes) > MAX_ENEMIES:
        warnings.append('%d enemies; the game holds %d at once' % (len(foes), MAX_ENEMIES))
    if len(F) > BUDGET * 1.25:
        warnings.append('still %d triangles after simplifying (budget %d)' % (len(F), BUDGET))
    if len(lights) > MAX_LIGHTS:
        warnings.append('%d glowing things; only the first %d get a soft light' % (len(lights), MAX_LIGHTS))
    print('%s: %d triangles in the game files' % (name, raw))
    print('%s: %d meshes, %d triangles, %d chunks, %d enemies, %d items, %d moving parts'
          % (name, len(parts), len(F), len(chunks), len(foes), len(lying), len(moving)))
    print('  left out:', skipped)
    for w in dict.fromkeys(warnings):
        print('  WARNING', w)


def check(out):
    bad = 0
    for f in ('level_full', 'level_ao', 'coll', 'doors', 'spawns', 'lights'):
        same = open('%s/%s.bin' % (out, f), 'rb').read() == open('%s/romfs/%s.bin' % (PORT, f), 'rb').read()
        bad += not same
        print('  %-11s %s' % (f, 'identical to romfs' if same else 'DIFFERS from romfs'))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description='Convert a SUPERHOT scene for the 3DS port.')
    ap.add_argument('scene')
    ap.add_argument('--out', help='default: ../build/levels/SCENE')
    ap.add_argument('--check', action='store_true', help='compare with romfs/')
    ap.add_argument('--no-ao', action='store_true', help='skip the slow corner shading (level_ao.bin)')
    a = ap.parse_args()
    folder = a.out or '%s/build/levels/%s' % (GAME, re.sub(r'\W+', '_', a.scene))
    convert(a.scene, folder, not a.no_ao)
    if a.check:
        check(folder)
