#!/usr/bin/env python3
"""Look up every name in every DICT of a CGFX the way a reader does; report the ones that miss."""
import struct, sys
d = open(sys.argv[1], "rb").read()
def cstr(o): return d[o:d.index(b"\0", o)]
def bit(name, b): return (name[b // 8] >> (b & 7)) & 1 if 0 <= b and b // 8 < len(name) else 0
total = bad = 0
o = d.find(b"DICT")
while o >= 0:
    size, n = struct.unpack_from("<II", d, o + 4)
    if size == 12 + 16 * (n + 1):
        nodes = []
        for i in range(n + 1):
            p = o + 12 + 16 * i
            ref, l, r, nm, data = struct.unpack_from("<IHHii", d, p)
            nodes.append((ref, l, r, cstr(p + 8 + nm) if i else b""))
        miss = []
        for i in range(1, n + 1):
            name = nodes[i][3]; cur = 0; nxt = nodes[0][1]; curref = 1 << 40
            while curref > nodes[nxt][0]:
                cur, curref = nxt, nodes[nxt][0]
                nxt = nodes[cur][2] if bit(name, curref) else nodes[cur][1]
            total += 1
            if nodes[nxt][3] != name: miss.append((name.decode(), nodes[nxt][3].decode()))
        bad += len(miss)
        if miss: print("DICT at %d (%d entries): %d wrong, e.g. %s" % (o, n, len(miss), miss[:6]))
    o = d.find(b"DICT", o + 4)
print(sys.argv[1], "lookups:", total, "wrong:", bad)
