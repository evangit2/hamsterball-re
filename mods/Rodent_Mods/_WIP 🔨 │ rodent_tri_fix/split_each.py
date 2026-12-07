"""Split every geom of a single-leaf file so no geom exceeds MAXTRI tris.
Usage: split_each.py SRC DST MAXTRI"""
import struct, sys
src, dst, MAXTRI = sys.argv[1], sys.argv[2], int(sys.argv[3])
raw = open(src, 'rb').read()
f = open(src, 'rb')
def rs(f):
    n = struct.unpack('<i', f.read(4))[0]
    return f.read(n)
def rf(f): return struct.unpack('<f', f.read(4))[0]
def ri(f): return struct.unpack('<i', f.read(4))[0]
n = ri(f)
for _ in range(n):
    rs(f); rf(f); rf(f); rf(f); rf(f); rf(f); rf(f); hm = ri(f)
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
s5pos = f.tell(); nv = ri(f); f.seek(nv * 32, 1)
s6pos = f.tell()
bbox = f.read(24); sub = ri(f); assert sub == 0, sub
gpos = f.tell(); g = ri(f)
out_geoms = []
tot = ns2 = 0
for _ in range(g):
    gs = f.tell(); rs(f)
    for _ in range(16): rf(f)
    rf(f); ri(f); ht = ri(f)
    tx = b''
    if ht: tx = rs(f)
    mend = f.tell()
    head = raw[gs:mend]
    k = ri(f); strips = [(ri(f), ri(f)) for _ in range(k)]
    cur = []; curt = 0
    for t, v in strips:
        if curt + t > MAXTRI and cur:
            out_geoms.append((head, cur)); cur = []; curt = 0
        cur.append((t, v)); curt += t
    if cur:
        out_geoms.append((head, cur))
assert f.tell() == len(raw)
o = bytearray(raw[:gpos]) + struct.pack('<i', len(out_geoms))
for head, ss in out_geoms:
    o += head + struct.pack('<i', len(ss))
    for t, v in ss:
        o += struct.pack('<ii', t, v)
        tot += t; ns2 += 1
open(dst, 'wb').write(o)
print('geoms %d -> %d tris=%d strips=%d' % (g, len(out_geoms), tot, ns2))
