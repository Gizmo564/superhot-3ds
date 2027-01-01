#!/usr/bin/env python3
# the game's own walkable floor (Unity NavMesh), per level: romfs/levels/NN/nav.bin
#   python3 tools/nav.py      (run from port/)
# nav.bin: u32 polygons; each: u32 corners, u32 links, corners x (x, y, z), links x (u32 to, ax, az, bx, bz)
import glob, os, re, struct

ASSETS = '../ExportedProject/Assets'


def polygons(asset):
    """[[corners], [(neighbour, a, b)]] for every floor polygon, with z mirrored as the port does"""
    polys, borders = [], []
    for tile in re.findall(r'm_MeshData: ([0-9a-f]+)', open(asset).read()):
        b = bytes.fromhex(tile)
        assert b[:4] == b'VAND' and struct.unpack_from('<i', b, 4)[0] == 16
        npoly, nvert = struct.unpack_from('<2i', b, 20)
        verts = [struct.unpack_from('<3f', b, 72 + 12 * i) for i in range(nvert)]
        verts = [(x, y, -z) for x, y, z in verts]
        first, at = len(polys), 72 + 12 * nvert
        for k in range(npoly):
            o = at + 32 * k
            n = struct.unpack_from('<I', b, o + 28)[0]
            v = struct.unpack_from('<6H', b, o)[:n]
            nei = struct.unpack_from('<6H', b, o + 12)[:n]
            corners = [verts[i] for i in v]
            polys.append([corners, []])
            for e in range(n):
                p, q = corners[e], corners[(e + 1) % n]
                if nei[e] & 0x8000:
                    borders.append((first + k, p, q))
                elif nei[e]:
                    polys[first + k][1].append((first + nei[e] - 1, p, q))
    # tiles meet along straight lines: join the edges that overlap
    for i, p, q in borders:
        for axis in (0, 2):
            other = 2 - axis
            if abs(p[axis] - q[axis]) > 0.01:
                continue
            for j, r, s in borders:
                if i == j or abs(r[axis] - p[axis]) > 0.01 or abs(s[axis] - p[axis]) > 0.01:
                    continue
                lo, hi = max(min(p[other], q[other]), min(r[other], s[other])), min(max(p[other], q[other]), max(r[other], s[other]))
                if hi - lo < 0.05 or abs((p[1] + q[1]) - (r[1] + s[1])) / 2 > 0.6:
                    continue
                a, c = list(p), list(q)
                a[axis] = c[axis] = p[axis]
                a[other], c[other] = lo, hi
                polys[i][1].append((j, tuple(a), tuple(c)))
    return polys


def navmesh_of(scene):
    found = glob.glob(ASSETS + '/Scenes/**/%s.unity' % glob.escape(scene), recursive=True)
    guid = found and re.search(r'm_NavMeshData: \{fileID: \d+, guid: ([0-9a-f]+)', open(found[0]).read())
    for meta in glob.glob(ASSETS + '/NavMeshData/*.meta') if guid else []:
        if 'guid: ' + guid.group(1) in open(meta).read():
            return meta[:-5]


if __name__ == '__main__':
    for level in sorted(glob.glob('romfs/levels/[0-9]*')):
        scene = re.search(r'^scene (\S+)', open(level + '/level.txt').read(), re.M).group(1)
        asset = navmesh_of(scene)
        polys = polygons(asset) if asset else []
        with open(level + '/nav.bin', 'wb') as f:
            f.write(struct.pack('<I', len(polys)))
            for corners, links in polys:
                f.write(struct.pack('<2I', len(corners), len(links)))
                for c in corners:
                    f.write(struct.pack('<3f', *c))
                for to, a, b in links:
                    f.write(struct.pack('<I4f', to, a[0], a[2], b[0], b[2]))
        print(os.path.basename(level), scene, len(polys), 'polygons' if asset else 'NO NAVMESH')
