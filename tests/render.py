# draws the dumped scenes the way the 3DS does: 400x240, depth buffer, vertex colours, no smoothing
import numpy as np, os, struct, sys
from PIL import Image
base = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'romfs') + '/'
W, H, T = 400, 240, np.tan(np.radians(30))
VT = np.dtype([('p', '<f4', 3), ('c', 'u1', 4)])

def chunk(f):
    f.read(16); nv, ni = struct.unpack('<2I', f.read(8))
    v = np.frombuffer(f.read(nv * 16), VT); i = np.frombuffer(f.read((ni * 2 + 3) & ~3), '<u2')[:ni]
    return v[i]

f = open(base + 'level_full.bin', 'rb'); f.read(4); n = struct.unpack('<I', f.read(4))[0]; f.read(16)
level = np.concatenate([chunk(f) for _ in range(n)])
f = open(base + 'doors.bin', 'rb'); doors = []
for _ in range(2): hinge = struct.unpack('<4f', f.read(16)); doors.append((hinge, chunk(f)))
f = open(base + 'enemy.bin', 'rb'); _, nv, ns, nc, nf = struct.unpack('<4sIIII', f.read(20)); f.read(ns * 8 + nc * 12 + nf * 12)
poses = np.frombuffer(f.read(), np.dtype([('p', '<i2', 4), ('c', 'u1', 4)])).reshape(nf, nv)
hand = np.frombuffer(open(base + 'fpshand.bin', 'rb').read()[4:], VT)

def turn(p, yaw): 
    c, s = np.cos(yaw), np.sin(yaw)
    return np.stack([c * p[:, 0] + s * p[:, 2], p[:, 1], -s * p[:, 0] + c * p[:, 2]], 1)

def draw(img, z, cam_pts, col, cull=False, write=True):
    for t in range(len(cam_pts) // 3):
        P = cam_pts[t*3:t*3+3]; C = col[t*3:t*3+3].astype(float)
        if (P[:, 2] >= -0.1).all(): continue
        poly = []  # clip against the near plane
        for i in range(3):
            a, b, ca, cb = P[i], P[(i+1) % 3], C[i], C[(i+1) % 3]
            if a[2] < -0.1: poly.append((a, ca))
            if (a[2] < -0.1) != (b[2] < -0.1):
                k = (-0.1 - a[2]) / (b[2] - a[2]); poly.append((a + (b - a) * k, ca + (cb - ca) * k))
        scr = [(W/2 + p[0] / -p[2] / T * H/2, H/2 - p[1] / -p[2] / T * H/2, 1 / -p[2], c) for p, c in poly]
        for j in range(1, len(scr) - 1):
            a, b, c = scr[0], scr[j], scr[j+1]
            area = (b[0]-a[0]) * (c[1]-a[1]) - (b[1]-a[1]) * (c[0]-a[0])
            if abs(area) < 1e-9 or (cull and area > 0): continue  # screen y runs down
            x0 = max(int(min(a[0], b[0], c[0])), 0); x1 = min(int(max(a[0], b[0], c[0])) + 1, W)
            y0 = max(int(min(a[1], b[1], c[1])), 0); y1 = min(int(max(a[1], b[1], c[1])) + 1, H)
            if x0 >= x1 or y0 >= y1: continue
            X, Y = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
            w0 = ((b[0]-X) * (c[1]-Y) - (b[1]-Y) * (c[0]-X)) / area
            w1 = ((c[0]-X) * (a[1]-Y) - (c[1]-Y) * (a[0]-X)) / area
            w2 = 1 - w0 - w1
            iz = w0*a[2] + w1*b[2] + w2*c[2]
            sub = z[y0:y1, x0:x1]; m = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6) & (iz > sub)
            if not m.any(): continue
            col4 = (w0[..., None]*a[3]*a[2] + w1[..., None]*b[3]*b[2] + w2[..., None]*c[3]*c[2])[m] / iz[m][:, None]
            al = col4[:, 3:] / 255
            view = img[y0:y1, x0:x1]; view[m] = col4[:, :3] * al + view[m] * (1 - al)
            if write: sub[m] = iz[m]

d = open(sys.argv[1], 'rb'); shots = []
while True:
    head = d.read(24)
    if not head: break
    cx, cy, cz, yaw, pitch, opened = struct.unpack('<6f', head)
    enemies = [struct.unpack('<I4f', d.read(20)) for _ in range(struct.unpack('<I', d.read(4))[0])]
    nd, clear = struct.unpack('<2i', d.read(8)); dyn = np.frombuffer(d.read(nd * 16), VT)
    cam = np.array([cx, cy, cz])
    fw = np.array([-np.sin(yaw)*np.cos(pitch), np.sin(pitch), -np.cos(yaw)*np.cos(pitch)])
    r = np.array([np.cos(yaw), 0, -np.sin(yaw)]); u = np.cross(r, fw)
    R = np.stack([r, u, -fw])
    view = lambda p: (p - cam) @ R.T
    img = np.full((H, W, 3), 216.0); z = np.zeros((H, W))
    draw(img, z, view(level['p']), level['c'], cull=True)
    for (hx, _, hz, ang), v in doors:
        a = ang * opened; h = np.array([[hx, 0, hz]])
        draw(img, z, view(turn(v['p'] - h, a) + h), v['c'])
    for frame, x, y, zz, eyaw in enemies:
        p = poses[frame]
        draw(img, z, view(turn(p['p'][:, :3] * 0.001, eyaw) + [x, y, zz]), p['c'])
    if nd - clear: draw(img, z, view(dyn['p'][:nd-clear]), dyn['c'][:nd-clear])
    if clear: draw(img, z, view(dyn['p'][nd-clear:]), dyn['c'][nd-clear:], write=False)
    draw(img, np.zeros((H, W)), hand['p'], hand['c'])
    for k in range(2, 6):  # crosshair
        for o in (0, 1):
            s = int(k * 1.2)
            img[H//2 - 1 + o, W//2 - s] = img[H//2 - 1 + o, W//2 + s - 1] = 20
            img[H//2 - s, W//2 - 1 + o] = img[H//2 + s - 1, W//2 - 1 + o] = 20
    shots.append(Image.fromarray(img.clip(0, 255).astype(np.uint8)))
for i, s in enumerate(shots, 1):
    s.resize((W*2, H*2), Image.NEAREST).save(os.path.join(os.path.dirname(os.path.abspath(__file__)), f'shot{i}.png'))
print(len(shots), 'shots')
