"""Duplicate a single-geom file's geom N times (shared S5, same leaf).
Usage: dup_short.py SRC DST N"""
import struct, sys
src, dst, N = sys.argv[1], sys.argv[2], int(sys.argv[3])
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
nv = ri(f); f.seek(nv * 32, 1)
for _ in range(6): rf(f)
c = ri(f); assert c == 0
gpos = f.tell(); g = ri(f); assert g == 1, g
nlen = struct.unpack('<i', f.read(4))[0]; nm = f.read(nlen)
mstart = f.tell()
for _ in range(16): rf(f)
rf(f); ri(f); ht = ri(f)
tx = b''
if ht: tx = rs(f)
mend = f.tell()
k = ri(f); strips = [(ri(f), ri(f)) for _ in range(k)]
assert f.tell() == len(raw)
name_field = struct.pack('<i', len(nm)) + nm
mat_blob = raw[mstart:mend]
strip_blob = b''.join(struct.pack('<ii', t, v) for t, v in strips)
o = bytearray(raw[:gpos]) + struct.pack('<i', N)
for _ in range(N):
    o += name_field + mat_blob + struct.pack('<i', k) + strip_blob
open(dst, 'wb').write(o)
print('geoms=1 -> %d tris=%d' % (N, sum(t for t, v in strips) * N))
