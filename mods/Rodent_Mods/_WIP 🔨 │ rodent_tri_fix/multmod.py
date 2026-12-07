"""Multi-geom strip ops: --capN (split every strip to <=N tris w/ dup verts),
--half (drop every other strip). Usage: multmod.py SRC DST OP"""
import struct, sys
src, dst, OP = sys.argv[1], sys.argv[2], sys.argv[3]
CAP = int(OP[5:]) if OP.startswith('--cap') else 2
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
s5pos = f.tell(); nv = ri(f)
verts = f.read(nv * 32)
s6pos = f.tell()
bbox = f.read(24); sub = ri(f); assert sub == 0, sub
gpos = f.tell(); g = ri(f)
geoms = []
for _ in range(g):
    gs = f.tell(); rs(f)
    for _ in range(16): rf(f)
    rf(f); ri(f); ht = ri(f)
    tx = b''
    if ht: tx = rs(f)
    mend = f.tell()
    k = ri(f); strips = [(ri(f), ri(f)) for _ in range(k)]
    geoms.append((raw[gs:mend], strips))
assert f.tell() == len(raw)
extra = bytearray()
out_geoms = []
tot = ns2 = 0
for head, strips in geoms:
    if OP == '--half':
        strips = strips[::2]
    newstrips = []
    for t, v in strips:
        if OP.startswith('--cap'):
            j = 0
            while j < t:
                c = min(CAP, t - j)
                if j == 0:
                    newstrips.append((c, v + j))
                else:
                    base = nv + len(extra) // 32
                    extra += verts[(v + j) * 32:(v + j + c + 2) * 32]
                    newstrips.append((c, base))
                j += c
        else:
            newstrips.append((t, v))
    out_geoms.append((head, newstrips))
    tot += sum(t for t, v in newstrips); ns2 += len(newstrips)
o = bytearray(raw[:s5pos]) + struct.pack('<i', nv + len(extra) // 32) + verts + bytes(extra)
o += raw[s6pos:gpos] + struct.pack('<i', g)
for head, newstrips in out_geoms:
    o += head + struct.pack('<i', len(newstrips))
    for t, v in newstrips:
        o += struct.pack('<ii', t, v)
open(dst, 'wb').write(o)
print('%s: tris=%d strips=%d s5=%d' % (OP, tot, ns2, nv + len(extra) // 32))
