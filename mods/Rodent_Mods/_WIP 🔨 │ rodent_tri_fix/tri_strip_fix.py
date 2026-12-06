#!/usr/bin/env python3
"""Subdivide long triangle strips so every strip holds <= MAXTRI triangles.

Keeps S1-S4 byte-identical. S5 gains appended duplicate verts (2 per extra
piece, copied from the piece's first two verts). S6 strips are rewritten;
leaf bounds / names / materials untouched. Cuts happen only at EVEN triangle
offsets so strip winding is preserved exactly.
Usage: tri_strip_fix.py SRC DST MAXTRI
"""
import struct, sys

def rs(f):
    n = struct.unpack('<i', f.read(4))[0]
    return f.read(n)

def rf(f): return struct.unpack('<f', f.read(4))[0]
def ri(f): return struct.unpack('<i', f.read(4))[0]

src, dst, maxtri = sys.argv[1], sys.argv[2], int(sys.argv[3])
raw = open(src, 'rb').read()
f = open(src, 'rb')
pre_s5 = f.tell()
n = ri(f)
for _ in range(n):
    rs(f); x = rf(f); z = rf(f); y = rf(f); rx = rf(f); rz = rf(f); ry = rf(f); hm = ri(f)
    if hm & 0xFF:
        for _ in range(16): rf(f)
        rf(f); ri(f); ht = ri(f)
        if ht: rs(f)
ns = ri(f)
for _ in range(ns):
    rs(f); c = ri(f); f.seek(c * 12, 1)
nl = ri(f)
for _ in range(nl):
    t = ri(f)
    if t == 0:
        for _ in range(9): rf(f)
for _ in range(6): rf(f)
s5pos = f.tell(); nv = ri(f)
verts = [f.read(32) for _ in range(nv)]
s6_start = f.tell()

leaf_bounds = []; geoms = []  # (name_blob, mat_blob, [(tri,vref)])
def node(f):
    b = f.read(24)
    c = ri(f)
    if c == 0:
        g = ri(f)
        for _ in range(g):
            nlen = f.read(4); nln = struct.unpack('<i', nlen)[0]
            nm = f.read(nln)
            mstart = f.tell()
            for _ in range(16): rf(f)
            rf(f); ri(f); ht = ri(f)
            tx = b''
            if ht: tx = rs(f)
            mend = f.tell()
            k = ri(f); s = [(ri(f), ri(f)) for _ in range(k)]
            geoms.append((nlen + nm, raw[mstart:mend], s))
        return ('leaf', b, len(geoms) - g, len(geoms))
    kids = [node(f) for _ in range(c)]
    return ('branch', b, kids)

tree = node(f)
assert f.tell() == len(raw), 'trailing %d' % (len(raw) - f.tell())

extra = []  # appended S5 verts
new_geoms = []
for nb, mb, strips in geoms:
    out = []
    for t, v in strips:
        s = 0
        first = True
        while s < t:
            L = min(maxtri, t - s)
            if s + L < t and (L % 2 == 1):
                L -= 1  # cut only at even offsets (winding)
            if first:
                out.append((L, v + s)); first = False
            else:
                base = nv + len(extra)
                extra.append(verts[v + s]); extra.append(verts[v + s + 1])
                out.append((L, base))
            s += L
    new_geoms.append((nb, mb, out))

o = bytearray(raw[:s5pos]) + struct.pack('<i', nv + len(extra))
for vb in verts: o += vb
for vb in extra: o += vb
o += raw[s6_start:]

# rewrite strip sections in place (same order as parsed)
# locate each geom's strip_count field by re-walking with a writer cursor
class W:
    def __init__(self): self.p = len(o)
    def skip(self, n): self.p += n
    def wi(self, v):
        struct.pack_into('<i', o, self.p, v); self.p += 4
    def wf(self, v):
        struct.pack_into('<f', o, self.p, v); self.p += 4
    def wb(self, b):
        o[self.p:self.p + len(b)] = b; self.p += len(b)

# rebuild S6: group subdivided geoms into leaves of <= MAXGEOMS (per-leaf
# geom cap), leaves under one branch reusing the root bounds (loose but safe)
MAXGEOMS = int(sys.argv[4]) if len(sys.argv) > 4 else 10 ** 9
MAXTRI = int(sys.argv[5]) if len(sys.argv) > 5 else 10 ** 9
MAXSTRIPS = int(sys.argv[6]) if len(sys.argv) > 6 else 10 ** 9
assert len(new_geoms) == 1, 'bowl-only tool: single-geom input required'
nb0, mb0, strips0 = new_geoms[0]
# re-chunk subdivided strips across geoms (<= MAXTRI tris, <= MAXSTRIPS strips)
reg = []; cur = []; tot = 0
for t, v in strips0:
    if cur and (tot + t > MAXTRI or len(cur) + 1 > MAXSTRIPS):
        reg.append((nb0, mb0, cur)); cur = []; tot = 0
    cur.append((t, v)); tot += t
if cur: reg.append((nb0, mb0, cur))
new_geoms = reg
root_b = raw[s6_start:s6_start + 24]
s6 = bytearray()
leaves = [new_geoms[i:i + MAXGEOMS] for i in range(0, len(new_geoms), MAXGEOMS)]
if len(leaves) == 1:
    s6.extend(root_b); s6.extend(struct.pack('<i', 0))
    s6.extend(struct.pack('<i', len(new_geoms)))
    for nb, mb, strips in new_geoms:
        s6.extend(nb); s6.extend(mb)
        s6.extend(struct.pack('<i', len(strips)))
        for a, b in strips: s6.extend(struct.pack('<ii', a, b))
else:
    s6.extend(root_b); s6.extend(struct.pack('<i', len(leaves)))
    for leaf in leaves:
        s6.extend(root_b); s6.extend(struct.pack('<i', 0))
        s6.extend(struct.pack('<i', len(leaf)))
        for nb, mb, strips in leaf:
            s6.extend(nb); s6.extend(mb)
            s6.extend(struct.pack('<i', len(strips)))
            for a, b in strips: s6.extend(struct.pack('<ii', a, b))
print('leaves=%d' % len(leaves))
new_s6_start = s5pos + 4 + (nv + len(extra)) * 32
o = o[:new_s6_start] + s6
open(dst, 'wb').write(o)
tot = sum(a for _, _, s in new_geoms for a, _ in s)
print('geoms=%d strips=%d tris=%d s5=%d(+%d)' % (
    len(new_geoms), sum(len(s) for _, _, s in new_geoms), tot,
    nv, len(extra)))
