#!/usr/bin/env python3
"""Temp-splice a KEYPRESS(E) S1 ref into rig Level1.MESHWORLD (in-memory
verify-before-write + parse-to-EOF check). Clones the START1-1 entry's exact
byte layout (name len + 6 floats + has_mat word + optional material) so axis
order/material convention always match the file. Usage:
  splice_keypress.py <level.MESHWORLD> <dx> <dy> <dz> [--restore]
Restore = rename KEYPRESS(E) back is NOT possible (insertion); instead the
caller keeps an md5-verified backup and copies it back. This script only
inserts; use --check to verify a file parses to EOF.
"""
import struct, sys, hashlib

def rd_str(buf, off):
    ln = struct.unpack_from('<i', buf, off)[0]
    assert 0 < ln <= 256, f"bad strlen {ln} at {off}"
    name = buf[off+4:off+4+ln]
    assert name[-1:] == b'\x00'
    return ln, name[:-1].decode('utf-8', errors='replace'), off + 4 + ln

def entry_len(buf, off):
    """Byte length of one S1 entry starting at off (name already counted)."""
    ln, _, o = rd_str(buf, off)
    o += 24  # pos xyz + rot xyz floats
    hmb = buf[o]
    o += 4
    total = (o - off)
    if hmb != 0:
        assert len(buf) >= o + 64 + 4 + 4 + 4
        ht = struct.unpack_from('<I', buf, o + 64 + 4 + 4)[0]
        o += 64 + 4 + 4 + 4
        total += 64 + 4 + 4 + 4
        if ht == 1:
            tl = struct.unpack_from('<i', buf, o)[0]
            assert 0 < tl <= 256
            o += 4 + tl
            total += 4 + tl
    assert o - off == total
    return total

def parse_eof_check(path):
    """Full parse; assert cursor ends exactly at EOF."""
    with open(path, 'rb') as f:
        buf = f.read()
    off = 0
    rpc = struct.unpack_from('<i', buf, off)[0]; off += 4
    assert 0 <= rpc <= 5000, rpc
    names = []
    for _ in range(rpc):
        ln, nm, off2 = rd_str(buf, off)
        names.append(nm)
        off = off2
        assert off + 28 <= len(buf)
        off += 28  # 6 floats + has_mat word
        if buf[off-4] != 0:
            e = entry_len(buf, off - 28 - (4 + ln))
            off = off - 28 - (4 + ln) + e
    # S2
    sc = struct.unpack_from('<i', buf, off)[0]; off += 4
    assert 0 <= sc <= 10000
    for _ in range(sc):
        dl = struct.unpack_from('<i', buf, off)[0]; off += 4
        off += dl
        pc = struct.unpack_from('<i', buf, off)[0]; off += 4
        assert 0 <= pc <= 100000
        off += pc * 12
    # S3
    lc = struct.unpack_from('<i', buf, off)[0]; off += 4
    assert 0 <= lc <= 10000
    for _ in range(lc):
        lt = struct.unpack_from('<i', buf, off)[0]; off += 4
        if lt == 0:
            off += 36
    # S4
    off += 24
    # S5
    vc = struct.unpack_from('<i', buf, off)[0]; off += 4
    assert 0 <= vc <= 2000000
    off += vc * 32
    # S6 recursive
    def octree(o, depth=0):
        assert depth < 32
        o += 24
        sub = struct.unpack_from('<i', buf, o)[0]; o += 4
        assert -1 <= sub <= 1000
        if sub < 1:
            mbc = struct.unpack_from('<i', buf, o)[0]; o += 4
            assert 0 <= mbc <= 10000
            for _ in range(mbc):
                ln, _, o = rd_str(buf, o)
                assert o + 64 + 4 + 4 + 4 <= len(buf)
                o += 64 + 4 + 4
                ht = struct.unpack_from('<I', buf, o)[0]; o += 4
                if ht == 1:
                    tl = struct.unpack_from('<i', buf, o)[0]; o += 4
                    assert 0 < tl <= 256
                    o += tl
                sct = struct.unpack_from('<i', buf, o)[0]; o += 4
                assert 0 <= sct <= 100000
                o += sct * 8
        else:
            for _ in range(sub):
                o = octree(o, depth + 1)
        return o
    off = octree(off)
    return names, off, len(buf)

def main():
    path = sys.argv[1]
    if '--check' in sys.argv:
        names, off, size = parse_eof_check(path)
        print(f"OK size={size} cursor={off} eof_exact={off==size} S1={len(names)}")
        print("KEYPRESS refs:", [n for n in names if 'KEYPRESS' in n.upper()])
        return
    dx, dy, dz = float(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4])
    with open(path, 'rb') as f:
        buf = bytearray(f.read())
    names0, off0, size0 = parse_eof_check(path)
    assert off0 == size0, "baseline must parse to EOF"
    assert not any('KEYPRESS' in n.upper() for n in names0), "KEYPRESS already present"
    # locate START1-1 entry
    off = 4
    rpc = struct.unpack_from('<i', buf, 0)[0]
    ins_at = None
    for _ in range(rpc):
        eoff = off
        ln, nm, off = rd_str(buf, off)
        elen = entry_len(buf, eoff)
        if nm == 'START1-1':
            ins_at = eoff + elen
            # anchor position: floats at eoff+4+ln .. +24 (x,z,y file order)
            fx = struct.unpack_from('<f', buf, eoff+4+ln)[0]
            fz = struct.unpack_from('<f', buf, eoff+4+ln+4)[0]
            fy = struct.unpack_from('<f', buf, eoff+4+ln+8)[0]
            template = bytes(buf[eoff:eoff+elen])
            tln = ln
        off = eoff + elen
    assert ins_at is not None, "START1-1 not found"
    # build new entry: same layout as template, but name_len grows
    # (sequential format: growth shifts downstream harmlessly).
    # newe = len(12) + name + newpos(x,z,y file order) + template rot+mat
    hdr = 4 + tln
    newe = bytearray()
    newe += struct.pack('<i', 12)
    newe += b'KEYPRESS(E)\x00'
    newe += struct.pack('<3f', fx + dx, fz + dz, fy + dy)
    newe += template[hdr+12:]  # rot xyz + has_mat word [+ material]
    # splice: bump count, insert bytes
    struct.pack_into('<i', buf, 0, rpc + 1)
    buf[ins_at:ins_at] = newe
    with open(path, 'wb') as f:
        f.write(buf)
    names1, off1, size1 = parse_eof_check(path)
    assert off1 == size1, "spliced file must parse to EOF"
    assert len(names1) == rpc + 1
    kp = [n for n in names1 if 'KEYPRESS' in n.upper()]
    assert kp == ['KEYPRESS(E)'], kp
    print(f"spliced OK: size {size0}->{size1}, S1 {rpc}->{len(names1)}")
    print(f"anchor START1-1 file-xyz=({fx},{fz},{fy}) +d=({dx},{dz},{dy})")

if __name__ == '__main__':
    main()
