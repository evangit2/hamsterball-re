#!/usr/bin/env python3
"""Author keypress.MESHWORLD: placeholder sphere for hub_keypress v02 summon.

Format (per MeshWorldFile reader + cea-spawned-mesh-format reference):
  S1: u32 0 | S2: u32 0 | S3: u32 0 | S4: 6 floats
  S5: u32 vcount + vcount x 32B (pos xyz, norm xyz, uv)
  S6: 6 floats bounds + u32 sub_level_count=0 + u32 geom_count=1
      + geom: name str, material(ambient/diffuse/specular/emissive 4f each,
        power f, has_refl u32, has_tex u32=0), u32 strip_count,
        strips: tri_count u32 + vertex_ref u32
Triangle soup: each triangle = one strip (tri=1, vref=3k).
"""
import struct, math, sys

RADIUS = 30.0
LAT = 8
LON = 12
GEOM_NAME = ""  # v03: unnamed (medalring precedent: MetalRing.MESHWORLD
# carries an empty-string geom; named N: geoms summon but never draw)

def wstr(buf, s):
    data = s.encode("utf-8") + b"\x00"
    buf += struct.pack("<i", len(data))
    buf += data

verts = []  # (px,py,pz, nx,ny,nz, u,v)
tris = []
for i in range(LAT):
    t0 = math.pi * i / LAT
    t1 = math.pi * (i + 1) / LAT
    for j in range(LON):
        p0 = 2 * math.pi * j / LON
        p1 = 2 * math.pi * (j + 1) / LON
        def pt(t, p):
            x = RADIUS * math.sin(t) * math.cos(p)
            y = RADIUS * math.cos(t)
            z = RADIUS * math.sin(t) * math.sin(p)
            n = math.sqrt(x*x + y*y + z*z) or 1.0
            return (x, y, z, x/n, y/n, z/n)
        a = pt(t0, p0); b = pt(t0, p1); c = pt(t1, p0); d = pt(t1, p1)
        if i > 0:
            tris.append((a, c, b))
        if i < LAT - 1:
            tris.append((b, c, d))

buf = bytearray()
buf += struct.pack("<i", 0)  # S1
buf += struct.pack("<i", 0)  # S2
buf += struct.pack("<i", 0)  # S3
buf += struct.pack("<6f", 0.0, 0.0, 0.0, 0.2, 0.2, 0.2)  # S4 bg+ambient
vbase = len(buf) + 4
buf += struct.pack("<i", len(tris) * 3)
for (a, b, c) in tris:
    for v in (a, b, c):
        buf += struct.pack("<8f", v[0], v[1], v[2], v[3], v[4], v[5], 0.0, 0.0)
# S6 bounds (tight)
buf += struct.pack("<6f", -RADIUS, -RADIUS, -RADIUS, RADIUS, RADIUS, RADIUS)
buf += struct.pack("<i", 0)  # sub_level_count = 0 (leaf: collision-capable path)
buf += struct.pack("<i", 1)  # geom_count = 1
wstr(buf, GEOM_NAME)
# material: ambient, diffuse, specular, emissive (4f each) + power + has_refl + has_tex
buf += struct.pack("<4f", 0.25, 0.28, 0.35, 1.0)  # ambient (steel blue-gray)
buf += struct.pack("<4f", 0.45, 0.50, 0.62, 1.0)  # diffuse
buf += struct.pack("<4f", 0.9, 0.9, 0.9, 1.0)     # specular
buf += struct.pack("<4f", 0.0, 0.0, 0.0, 1.0)     # emissive
buf += struct.pack("<f", 20.0)                    # power
buf += struct.pack("<i", 0)                       # has_reflection
buf += struct.pack("<i", 0)                       # has_texture = 0 (no texture file needed)
buf += struct.pack("<i", len(tris))               # strip_count
for k in range(len(tris)):
    buf += struct.pack("<ii", 1, k * 3)           # tri_count=1, vertex_ref=3k

out = sys.argv[1] if len(sys.argv) > 1 else "keypress.MESHWORLD"
with open(out, "wb") as f:
    f.write(buf)
print(f"wrote {out}: {len(buf)} bytes, {len(tris)} tris, {len(tris)*3} verts")
