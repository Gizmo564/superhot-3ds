#!/usr/bin/env python3
"""The animated HOME Menu banner: shatter, freeze, rewind.

    python3 tools/banner.py ROMFS LETTERING.png PYCGFX_DIR OUT_DIR

Writes OUT_DIR/banner.cgfx (for `bannertool makebanner -ci`) and preview.mp4, a drawing of the same
keyframes through the HOME Menu camera. PYCGFX_DIR is github.com/skyfloogle/pycgfx at commit 1f78850.
Only rigid per-node movement is used (no skinning), which is what real HOME Menus are reported to accept.
"""
import io, json, struct, subprocess, sys
import numpy as np
from PIL import Image, ImageDraw

romfs, lettering, pycgfx_dir, out = sys.argv[1:5]
sys.path.append(pycgfx_dir)
import main as pycgfx
from cgfx.sobj import BillboardMode
from cgfx.primitives import DataType
from cgfx import patricia as pycgfx_patricia

# ---------------- the game's enemy and gun ----------------
d = open(romfs + "/enemy.bin", "rb").read()
nv, ns, nc, nf = struct.unpack("<4I", d[4:20]); o = 20
shard = np.frombuffer(d, "<u4", ns * 2, o).reshape(ns, 2); o += ns * 8
clip = [struct.unpack("<IIf", d[o + 12 * i:o + 12 * i + 12]) for i in range(nc)]; o += 12 * nc
hand = np.frombuffer(d, "<f4", nf * 12, o).reshape(nf, 3, 4); o += nf * 48
vt = np.dtype([("p", "<i2", 4), ("n", "i1", 4)])
frame = clip[3][0] + clip[3][1] // 2  # aiming
V = np.frombuffer(d, vt, nv, o + frame * nv * 12)
P = V["p"][:, :3] * 0.001; N = V["n"][:, :3] / 127
g = open(romfs + "/gun.bin", "rb").read(); gn = struct.unpack("<I", g[:4])[0]
G = np.frombuffer(g, np.dtype([("p", "<f4", 3), ("c", "u1", 4)]), gn, 4)
H = hand[frame]; GP = G["p"] @ H[:, :3].T + H[:, 3]; GC = G["c"][:, :3].astype(float)

# 128 shards joined into 48 moving pieces
rng = np.random.default_rng(7)
C = np.array([P[s:s + c].mean(0) for s, c in shard]); K = 48
mid = C[[0]]
for _ in range(K - 1):
    mid = np.vstack([mid, C[((C[:, None] - mid[None]) ** 2).sum(2).min(1).argmax()]])
for _ in range(15):
    lab = ((C[:, None] - mid[None]) ** 2).sum(2).argmin(1)
    mid = np.array([C[lab == k].mean(0) if (lab == k).any() else mid[k] for k in range(K)])
chunk = np.zeros(nv, int)
for i, (s, c) in enumerate(shard):
    chunk[s:s + c] = lab[i]

def norm(v): return v / (np.linalg.norm(v, axis=-1, keepdims=True) + 1e-9)
def rot(ax, a):
    k = np.array([[0, -ax[2], ax[1]], [ax[2], 0, -ax[0]], [-ax[1], ax[0], 0]])
    return np.eye(3) + np.sin(a) * k + (1 - np.cos(a)) * k @ k
def roty(a): return rot(np.array([0, 1.0, 0]), a)
def rotz(a): return rot(np.array([0, 0, 1.0]), a)

# pose and colours are set in "mockup space" (metres, seen from -z), then mapped to the banner camera
TURN = -1.05
eye = np.array([0, 1.38, -3.0])
LIGHT = np.array([0.303, 0.808, -0.505])
P0 = P @ roty(TURN).T; N0 = N @ roty(TURN).T; GP0 = GP @ roty(TURN).T; mid0 = mid @ roty(TURN).T
view = norm(eye - P0)
deep = np.array([.37, 0, .09]); base = np.array([.80, .02, .02]); rim = np.array([1, .27, .16]); gl = np.array([1, .75, .47])
nl = N0 @ LIGHT; nvw = (N0 * view).sum(1); spec = np.maximum(0, 2 * nvw * nl - view @ LIGHT) ** 8
face = np.minimum(abs(nvw), 1); edge = (1 - face) ** 2
outer = (deep + (.5 + .5 * nl)[:, None] * (base - deep)) * (.7 + .3 * (1 - face))[:, None]
outer = np.minimum(outer + edge[:, None] * (rim - outer) + spec[:, None] * gl, 1)
inner = np.minimum(np.stack([np.ones(nv), .72 + .25 * face, .25 + .6 * face], 1), 1)  # the glow inside, as in the game

S = 13.3  # metres to banner units
def place(p): return np.stack([-S * p[..., 0], S * (p[..., 1] - 1.38) + 2.92, -S * p[..., 2]], -1)
M = np.diag([-1.0, 1.0, -1.0])

# ---------------- the animation ----------------
T, FPS = 4.5, 60
hit = np.array([0.0, 1.35, 0.0])
axes = norm(rng.normal(size=(K, 3))); spins = rng.uniform(2.5, 6, K); jit = rng.uniform(0, 1, K)
out_dir = norm((mid0 - hit) * [3.5, 0.6, 1] + rng.normal(0, .18, (K, 3)))
burst_to = out_dir * rng.uniform(.3, 1.15, K)[:, None] * [1.25, .75, .6] + np.array([.15, 0, 0])
def ease(x): return np.clip(x, 0, 1) ** 2 * (3 - 2 * np.clip(x, 0, 1))
def clock(t):  # how far the shatter has got: bursts, hangs, rewinds
    if t < 0.9: return 0.0
    if t < 2.4: return 0.5 * (1 - np.exp(-(t - 0.9) * 4))
    if t < 3.0: return 0.5 + 0.01 * (t - 2.4)
    return 0.506 * (1 - ease((t - 3.0) / 1.1))
def pieces(s):
    t = np.clip(s * 1.35 - np.linalg.norm(mid0 - hit, axis=1) * 0.35, 0, 1)
    go = 1 - (1 - t) ** 2
    off = burst_to * go[:, None]; off[:, 1] -= 0.2 * t * t
    return off, spins * t, 1 - 0.35 * t

gc = GP0.mean(0)
start = hit + np.array([2.6, 0.15, -0.7])
way = norm(place(hit) - place(start))
aim = np.cross([1, 0, 0], way); aim = rot(norm(aim), np.arccos(np.clip(way[0], -1, 1)))  # +x to the direction of flight
TRAIL = 0.6 * np.linalg.norm(place(hit) - place(start))
tiny = 0.01  # hidden parts: too small to see, without going near zero

def states(t):  # node name -> (position, rotation matrix, scale)
    s = clock(t)
    off, ang, sc = pieces(s)
    out = {"p%02d" % k: (place(mid0[k] + off[k]), M @ rot(axes[k], ang[k]) @ M.T, np.full(3, sc[k])) for k in range(K)}
    gs = s / 0.5
    move = np.array([0.30 * gs, 0.20 * np.sin(min(gs, 1.05) * np.pi * 0.62), -0.05 * gs])
    out["gun"] = (place(gc + move), M @ (roty(0.6 * gs) @ rotz(-4.4 * gs).T) @ M.T, np.ones(3))
    u = (t - 0.4) / 0.5
    head = start + (hit - start) * np.clip(u, 0, 1)
    after = max(0, t - 0.9) / 0.55
    thick = 0 if u <= 0 or after >= 1 else (1 - after) ** 1.5
    length = max(tiny, min(np.clip(u, 0, 1), 0.6) / 0.6)
    out["trail"] = (place(head), aim, np.array([length, max(tiny, thick), max(tiny, thick)]))
    out["bullet"] = (place(head), np.eye(3), np.full(3, 1.0 if 0 < u < 1 else tiny))
    return out

# ---------------- meshes, each around its node's own origin ----------------
def two_sided(points, colors, inside):  # the outside faces, then the same faces turned inwards
    order = np.arange(len(points)).reshape(-1, 3)[:, [0, 2, 1]].ravel()
    return np.vstack([points, points[order]]), np.vstack([colors, inside[order]])

meshes = {}
for k in range(K):
    m = chunk == k
    pts, col = two_sided((P0[m] - mid0[k]) @ M * S, outer[m], inner[m])
    meshes["p%02d" % k] = [("glass", pts, col, None)]
F = GP0.reshape(-1, 3, 3); fn = norm(np.cross(F[:, 1] - F[:, 0], F[:, 2] - F[:, 0]))
gcol = np.minimum(GC * np.repeat(0.75 + 0.9 * np.abs(fn @ LIGHT) ** 3, 3)[:, None], 255) / 255
meshes["gun"] = [("glass", (GP0 - gc) @ M * S, gcol, None)]

def quad(a, b, c, d): return [a, b, c, a, c, d]
trail_p, trail_c = [], []
for side in (np.array([0, 1.0, 0]), np.array([0, 0, 1.0])):  # two crossed ribbons, fading to the tail
    w_head, w_tail = side * 0.22, side * 0.07
    head, tail = np.zeros(3), np.array([-TRAIL, 0, 0])
    q = quad(tail - w_tail, head - w_head, head + w_head, tail + w_tail)
    a = quad(0, 1, 1, 0)
    for flip in (False, True):
        idx = [0, 2, 1, 3, 5, 4] if flip else range(6)
        trail_p += [q[i] for i in idx]
        trail_c += [[1, 0.09, 0.09, a[i]] for i in idx]
meshes["trail"] = [("trail", np.array(trail_p), np.array(trail_c), None)]
tips = [np.array(v, float) * 0.55 for v in ((1, 0, 0), (0, 1, 0), (0, 0, 1), (-1, 0, 0), (0, -1, 0), (0, 0, -1))]
bul, bc = [], []
for x in (0, 3):
    for y in (1, 4):
        for z in (2, 5):
            f = [tips[x], tips[y], tips[z]]
            if np.dot(np.cross(f[1] - f[0], f[2] - f[0]), sum(f)) < 0:
                f = [f[0], f[2], f[1]]
            shade = 0.18 + 0.25 * (y == 1)
            bul += f; bc += [[shade] * 3] * 3
meshes["bullet"] = [("glass", np.array(bul), np.array(bc), None)]

# the screen-facing node: the lettering on a plain black plate. There is no full-screen backdrop: HOME Menu
# showed that one cut off as an oval, so the pieces float over the menu's own background instead.
def panel(cx, cy, z, w, h):
    return np.array(quad([cx - w / 2, cy - h / 2, z], [cx + w / 2, cy - h / 2, z], [cx + w / 2, cy + h / 2, z], [cx - w / 2, cy + h / 2, z]), float)
art = Image.open(lettering).convert("RGBA")
art = art.resize((240, round(art.height * 240 / art.width)), Image.LANCZOS)
tex = Image.new("RGBA", (256, 64), (0, 0, 0, 0))
tex.alpha_composite(art, ((256 - art.width) // 2, (64 - art.height) // 2))
uv = np.array(quad([0, 1], [1, 1], [1, 0], [0, 0]), float)
meshes["name"] = [("black", panel(0, -2.4, 7.8, 25.6, 5.4), np.zeros((6, 3)), None),
                  ("letters", panel(0, -2.4, 8, 25.6, 6.4), np.ones((6, 3)), uv)]

# ---------------- keyframes, thinned where straight lines will do ----------------
times = np.arange(int(T * FPS) + 1) / FPS
samples = [states(t % T) for t in times]
def quat(R):
    w = np.sqrt(max(0, 1 + R[0, 0] + R[1, 1] + R[2, 2])) / 2
    x = np.sqrt(max(0, 1 + R[0, 0] - R[1, 1] - R[2, 2])) / 2
    y = np.sqrt(max(0, 1 - R[0, 0] + R[1, 1] - R[2, 2])) / 2
    z = np.sqrt(max(0, 1 - R[0, 0] - R[1, 1] + R[2, 2])) / 2
    big = max((w, 0), (x, 1), (y, 2), (z, 3))[1]
    if big == 0: x, y, z = (R[2, 1] - R[1, 2]) / (4 * w), (R[0, 2] - R[2, 0]) / (4 * w), (R[1, 0] - R[0, 1]) / (4 * w)
    elif big == 1: w, y, z = (R[2, 1] - R[1, 2]) / (4 * x), (R[0, 1] + R[1, 0]) / (4 * x), (R[0, 2] + R[2, 0]) / (4 * x)
    elif big == 2: w, x, z = (R[0, 2] - R[2, 0]) / (4 * y), (R[0, 1] + R[1, 0]) / (4 * y), (R[1, 2] + R[2, 1]) / (4 * y)
    else: w, x, y = (R[1, 0] - R[0, 1]) / (4 * z), (R[0, 2] + R[2, 0]) / (4 * z), (R[1, 2] + R[2, 1]) / (4 * z)
    return np.array([x, y, z, w])

def thin(values, tol):  # indices to keep so that linear interpolation stays within tol of every sample
    keep = {0, len(values) - 1}
    stack = [(0, len(values) - 1)]
    while stack:
        a, b = stack.pop()
        if b - a < 2:
            continue
        f = (np.arange(a, b + 1) - a)[:, None] / (b - a)
        err = np.abs(values[a:b + 1] - (values[a] + (values[b] - values[a]) * f)).max(1)
        if err.max() > tol:
            m = a + int(err.argmax())
            keep.add(m); stack += [(a, m), (m, b)]
    return sorted(keep)

names = ["p%02d" % k for k in range(K)] + ["gun", "trail", "bullet"]
tracks = {}
for n in names:
    pos = np.array([s[n][0] for s in samples]); scl = np.array([s[n][2] for s in samples])
    q = [quat(s[n][1]) for s in samples]
    e = []
    for i in range(len(q)):  # the angles exactly as the converter will derive and unwrap them
        a = pycgfx.quat_to_euler(*[float(v) for v in np.float32(q[i])])
        v = np.array([a.x, a.y, a.z])
        if e:
            v += 2 * np.pi * np.round((e[-1] - v) / (2 * np.pi))
        e.append(v)
    e = np.array(e)
    tracks[n] = {}
    for path, arr, data, tol in (("translation", pos, pos, 0.06), ("rotation", e, np.array(q), 0.025), ("scale", scl, scl, 0.02)):
        idx = thin(arr, tol)
        tracks[n][path] = (times[idx], data[idx], idx, arr[idx])

# ---------------- glTF ----------------
blob = bytearray()
doc = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": []}], "nodes": [], "meshes": [], "accessors": [],
       "bufferViews": [], "materials": [], "images": [], "textures": [], "animations": [{"name": "COMMON", "channels": [], "samplers": []}]}
def view_of(data):
    while len(blob) % 4:
        blob.append(0)
    doc["bufferViews"].append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data)})
    blob.extend(data)
    return len(doc["bufferViews"]) - 1
def acc(arr, kind, ctype=5126):
    arr = np.ascontiguousarray(arr, "<f4" if ctype == 5126 else "<u2")
    a = {"bufferView": view_of(arr.tobytes()), "componentType": ctype, "count": len(arr), "type": kind, "byteOffset": 0}
    if kind in ("SCALAR", "VEC3") and ctype == 5126:
        a["min"] = np.atleast_1d(arr.min(0)).tolist(); a["max"] = np.atleast_1d(arr.max(0)).tolist()
    doc["accessors"].append(a)
    return len(doc["accessors"]) - 1
png = io.BytesIO(); tex.save(png, "PNG")
doc["images"] = [{"name": "letters", "bufferView": view_of(png.getvalue()), "mimeType": "image/png"}]
doc["textures"] = [{"source": 0}]
mats = ["glass", "trail", "black", "letters"]
for m in mats:
    mat = {"name": m, "pbrMetallicRoughness": {}}
    if m == "trail":
        mat["alphaMode"] = "BLEND"
    if m == "letters":
        mat["alphaMode"], mat["alphaCutoff"] = "MASK", 0.5  # cut out around the lettering
        mat["pbrMetallicRoughness"]["baseColorTexture"] = {"index": 0}
    doc["materials"].append(mat)
for n in ["name"] + names:
    prims = []
    for mat, pts, col, tc in meshes[n]:
        att = {"POSITION": acc(pts, "VEC3"), "COLOR_0": acc(np.c_[col[:, :3], col[:, 3] if col.shape[1] == 4 else np.ones(len(col))], "VEC4")}
        if tc is not None:
            att["TEXCOORD_0"] = acc(tc, "VEC2")
        prims.append({"attributes": att, "indices": acc(np.arange(len(pts)), "SCALAR", 5123), "material": mats.index(mat)})
    doc["meshes"].append({"name": "m_" + n, "primitives": prims})
    node = {"name": n, "mesh": len(doc["meshes"]) - 1}
    if n != "name":
        pos, R, sc = samples[0][n]
        node.update(translation=pos.tolist(), rotation=quat(R).tolist(), scale=sc.tolist())
    doc["nodes"].append(node)
world = {"name": "world", "children": list(range(1, len(doc["nodes"])))}
doc["nodes"].append(world)
doc["scenes"][0]["nodes"] = [len(doc["nodes"]) - 1, 0]
anim = doc["animations"][0]
for i, n in enumerate(names):
    for path, (ts, data, _, _) in tracks[n].items():
        anim["samplers"].append({"input": acc(ts, "SCALAR"), "output": acc(data, "VEC4" if path == "rotation" else "VEC3"), "interpolation": "LINEAR"})
        anim["channels"].append({"sampler": len(anim["samplers"]) - 1, "target": {"node": i + 1, "path": path}})
doc["buffers"] = [{"byteLength": len(blob)}]
j = json.dumps(doc).encode(); j += b" " * (-len(j) % 4)
blob += b"\0" * (-len(blob) % 4)
with open(out + "/banner.glb", "wb") as f:
    f.write(struct.pack("<4sII", b"glTF", 2, 28 + len(j) + len(blob)))
    f.write(struct.pack("<I4s", len(j), b"JSON") + j + struct.pack("<I4s", len(blob), b"BIN\0") + blob)

# ---------------- CGFX, then the things glTF cannot say ----------------
import gltflib
cgfx = pycgfx.convert_gltf(gltflib.GLTF.load(out + "/banner.glb", load_file_resources=True))
model = cgfx.data.models["COMMON"]
for m in model.materials:  # plain vertex colours: no lighting, so the colours are the ones chosen above
    mtob = model.materials[m]
    mtob.flags = type(mtob.flags)(0)
    for i in (1, 2):
        mtob.fragment_shader.texture_combiners[i] = type(mtob.fragment_shader.texture_combiners[i])(i)
# pycgfx reorders the bones (see-through ones last) without rebuilding their name lookup table.
# HOME Menu finds bones by name, and crashed on the stale table.
model.skeleton.bones.dict.regenerate()
for bone in list(model.skeleton.bones):
    t = model.skeleton.bones.dict
    tree = pycgfx_patricia.generate([n.get_name() for n in t.nodes[1:]])
    assert tree[bone].name.rstrip("\0") == bone and tree[bone].idx_entry == t.get_index(bone), "bone lookup broken: " + bone
model.skeleton.bones["name"].billboard_mode = BillboardMode.YAxial
for shape in model.shapes.data.contents:  # store corners as 16-bit and colours as bytes: the menu allows 512 KB
    for vs in shape.vertex_attributes.data.contents:
        kind = vs.usage.name
        a = np.frombuffer(vs.vertex_stream_data, "<f4")
        if kind == "Position":
            vs.vertex_stream_data = np.round(a * 500).astype("<i2").tobytes()
            vs.format_type, vs.scale = DataType(5122), 1 / 500
        elif kind == "Color":
            vs.vertex_stream_data = np.round(np.clip(a, 0, 1) * 255).astype("u1").tobytes()
            vs.format_type, vs.scale = DataType(5121), 1 / 255
anim_out = cgfx.data.skeletal_animations["COMMON"]
anim_out.frame_size = int(T * FPS)
data = pycgfx.write(cgfx)
assert len(data) <= 0x80000, len(data)
open(out + "/banner.cgfx", "wb").write(data)
print("banner.cgfx %d bytes, %d keys" % (len(data), sum(len(v[0]) for t in tracks.values() for v in t.values())))

# ---------------- preview: the thinned keys through the HOME Menu camera ----------------
def euler_matrix(e): return rotz(e[2]) @ roty(e[1]) @ rot(np.array([1.0, 0, 0]), e[0])
def sample(tr, t):
    ts, _, _, val = tr
    return np.array([np.interp(t, ts, val[:, i]) for i in range(val.shape[1])])
W, Hh = 800, 480
f = (Hh / 2) / np.tan(np.radians(15))
def project(p):
    z = 44.786 - p[:, 2]
    return np.stack([W / 2 + p[:, 0] / z * f, Hh / 2 - (p[:, 1] - 1) / z * f], 1), z
def frame_image(t):
    im = Image.new("RGB", (W, Hh), (214, 214, 214)); dr = ImageDraw.Draw(im, "RGBA")
    tris = []
    for n in names:
        R = euler_matrix(sample(tracks[n]["rotation"], t)); pos = sample(tracks[n]["translation"], t); sc = sample(tracks[n]["scale"], t)
        for mat, pts, col, _ in meshes[n]:
            w = (pts * sc) @ R.T + pos
            xy, z = project(w)
            for a in range(0, len(pts), 3):
                x0, x1, x2 = xy[a:a + 3]
                if (x1[0] - x0[0]) * (x2[1] - x0[1]) - (x1[1] - x0[1]) * (x2[0] - x0[0]) >= 0:
                    continue  # facing away (y points down here)
                c = col[a:a + 3].mean(0)
                rgba = tuple(int(v * 255) for v in c[:3]) + (int(c[3] * 255) if len(c) == 4 else 255,)
                tris.append((z[a:a + 3].mean(), [tuple(x0), tuple(x1), tuple(x2)], rgba))
    for _, pts, c in sorted(tris, key=lambda i: -i[0]):
        dr.polygon(pts, fill=c)
    plate, _ = project(panel(0, -2.4, 7.8, 25.6, 5.4))
    dr.rectangle([*plate.min(0), *plate.max(0)], fill=(0, 0, 0))
    corners, _ = project(panel(0, -2.4, 8, 25.6, 6.4))
    (x0, y0), (x1, y1) = corners.min(0), corners.max(0)
    cut = tex.resize((int(x1 - x0), int(y1 - y0)), Image.LANCZOS)
    im.paste(cut, (int(x0), int(y0)), cut.getchannel("A").point(lambda v: 255 * (v >= 128)))
    return im
p = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, Hh), "-r", "30", "-i", "-",
                      "-c:v", "libx264", "-crf", "19", "-pix_fmt", "yuv420p", "-movflags", "+faststart", out + "/preview.mp4"], stdin=subprocess.PIPE)
frames = [frame_image(i / 30) for i in range(int(T * 30))]
for im in frames * 2:
    p.stdin.write(im.tobytes())
p.stdin.close(); p.wait()
sheet = Image.new("RGB", (W * 2, Hh * 2), (255, 0, 255))
for n, t in enumerate((0.0, 0.75, 1.0, 2.0)):
    sheet.paste(frame_image(t), ((n % 2) * W, (n // 2) * Hh))
sheet.resize((1200, 720)).save(out + "/sheet.png")
