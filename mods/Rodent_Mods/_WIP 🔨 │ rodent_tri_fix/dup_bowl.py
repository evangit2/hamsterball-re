"""Duplicate a single-geom bowl file: same geometry twice (second copy's vrefs
offset by +nv). Modes: --single (one geom, doubled strips) or --double
(two geoms). S5 doubled in both."""
import struct, sys
src, dst, mode = sys.argv[1], sys.argv[2], sys.argv[3]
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
s6start = f.tell()
# single leaf, single geom expected
b = f.read(24); sub = ri(f); assert sub == 0
gpos = f.tell(); g = ri(f); assert g == 1, g
nlen = struct.unpack('<i', f.read(4))[0]; nm = f.read(nlen)
mstart = f.tell()
for _ in range(16): rf(f)
rf(f); ri(f); ht = ri(f)
tx = b''
if ht: tx = rs(f)
mend = f.tell()
k = ri(f); strips = [(ri(f), ri(f)) for _ in range(k)]
assert f.tell() == len(raw), 'trailing %d' % (len(raw) - f.tell())
name_field = struct.pack('<i', len(nm)) + nm
mat_blob = raw[mstart:mend]
o = bytearray(raw[:s5pos]) + struct.pack('<i', nv * 2) + verts + verts
o += raw[s6start:gpos]
if mode == '--single':
    o += struct.pack('<i', 1) + name_field + mat_blob
    o += struct.pack('<i', k * 2)
    for t, v in strips: o += struct.pack('<ii', t, v)
    for t, v in strips: o += struct.pack('<ii', t, v + nv)
elif mode == '--double':
    o += struct.pack('<i', 2) + name_field + mat_blob
    o += struct.pack('<i', k)
    for t, v in strips: o += struct.pack('<ii', t, v)
    o += name_field + mat_blob
    o += struct.pack('<i', k)
    for t, v in strips: o += struct.pack('<ii', t, v + nv)
else:
    raise SystemExit('mode?')
open(dst, 'wb').write(o)
tot = sum(t for t, v in strips) * 2
print(mode, 'tris=%d s5=%d' % (tot, nv * 2))
