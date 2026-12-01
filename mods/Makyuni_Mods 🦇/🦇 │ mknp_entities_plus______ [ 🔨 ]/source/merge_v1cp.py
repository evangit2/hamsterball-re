import struct, zipfile
z=zipfile.ZipFile('/home/evan/hamsterball-re/mods/Makyuni_Mods 🦇/🦇 │ mknp_entities_plus______ [ 🔨 ]/mknp_entities_plus_v1av.zip')
d=bytearray(z.read('mknp_entities_plus.dll'))
e=struct.unpack_from('<I',d[0x3C:0x40])[0]
coff=e+4
nsec=struct.unpack_from('<H',d[coff+2:coff+4])[0]
so=coff+20+struct.unpack_from('<H',d[coff+16:coff+18])[0]
def sec(i):
    f=struct.unpack('<8sIIIIIIHHI',d[so+i*40:so+i*40+40])
    return [f[0],f[1],f[2],f[3],f[4],f[5],f[6],f[7],f[8],f[9]]
S=[sec(i) for i in range(nsec)]
EF=0x161D0
assert d[EF:EF+10]==bytes.fromhex('5557565381EC9C000000')
d[0x1ADC:0x1ADC+10]=bytes.fromhex('C783EC1000000000803F')
vo=d.find(b'v1av'); d[vo:vo+4]=b'v1cq'
d[EF:EF+10]=bytes([0xE9])+struct.pack('<i',0x1005D328-0x10016DD5)+bytes([0x90]*5)
binf=open('/tmp/carry3.bin','rb').read()
assert len(binf)<=0xE00, hex(len(binf))
d[S[1][4]+S[1][1]:S[1][4]+S[1][1]]=binf+b'\x00'*(0x1000-len(binf))
for i in (2,3,4,5,6): S[i][4]+=0x1000
S[1][1]=0x40328+len(binf); S[1][3]=0x41400; S[1][9]=0xE0000040
assert S[1][2]+S[1][1]<=0x5E000
assert d[0x9A06:0x9A06+15]==bytes.fromhex('89F18DB548FEFFFFB890514000FFD0')
assert d[0x9536:0x9536+8]==bytes.fromhex('F30F5C0570100610')
d[0x953A:0x953A+4]=struct.pack('<I',0x1005E158)
assert d[0x35E2:0x35E2+4]==bytes.fromhex('660FEFC9')
assert d[0x35F6:0x35F6+2]==bytes.fromhex('29C1')
assert d[0x35F8:0x35F8+4]==bytes.fromhex('F30F2AC9')
d[0x35E2:0x35E2+22]=bytes.fromhex('B908000000')+b'\x90'*17
for i in range(nsec):
    d[so+i*40:so+i*40+40]=struct.pack('8sIIIIIIHHI',*S[i])
print('part1 ok, len',hex(len(d)))
pe=open('/tmp/carry.pe','rb').read()
print('pe len',hex(len(pe)))
pe_e=struct.unpack_from('<I',pe[0x3C:0x40])[0]
pe_coff=pe_e+4
pe_n=struct.unpack_from('<H',pe[pe_coff+2:pe_coff+4])[0]
pe_so=pe_coff+20+struct.unpack_from('<H',pe[pe_coff+16:pe_coff+18])[0]
myblock=None
for i in range(pe_n):
    f=struct.unpack('<8sIIIIIIHHI',pe[pe_so+i*40:pe_so+i*40+40])
    if f[0].startswith(b'.reloc'):
        print('pe reloc rawptr',hex(f[4]),'rawsz',hex(f[3]))
        off=f[4]; end=off+f[3]
        while off<end:
            pva,sz=struct.unpack_from('<II',pe[off:off+8])
            if sz==0 or sz>0x1000 or off+sz>len(pe): break
            if pva==0x5D000: myblock=bytearray(pe[off:off+sz])
            off+=sz
assert myblock, 'no myblock'
print('myblock entries',(len(myblock)-8)//2)
myblock+=bytes([0,0])*((0x200-len(myblock))//2)
struct.pack_into('<II',myblock,0,0x5D000,0x200)
blocks=[]; off=S[6][4]; end=off+S[6][3]
print('tgt walk',hex(off),hex(end),'lend',hex(len(d)))
while off<end:
    pva,sz=struct.unpack_from('<II',d[off:off+8])
    if sz==0: break
    assert sz<=0x1000 and off+sz<=len(d)
    blocks.append(bytearray(d[off:off+sz])); off+=sz
print('tgt blocks',len(blocks))
blocks.append(myblock)
blocks.sort(key=lambda b: struct.unpack_from('<I',b,0)[0])
pages=[struct.unpack_from('<I',b,0)[0] for b in blocks]
assert pages==sorted(pages) and len(set(pages))==len(pages)
newrel=b''.join(blocks); assert len(newrel)<=0x1C00
newrel+=b'\x00'*(0x1C00-len(newrel))
d[S[6][4]:S[6][4]+0x1C00]=newrel
S[6][1]=len(newrel.rstrip(b'\x00')); S[6][3]=0x1C00
opt=e+4+20
struct.pack_into('<II',d,opt+96+40,0x65000,0x1ADC)
for i in range(nsec):
    d[so+i*40:so+i*40+40]=struct.pack('8sIIIIIIHHI',*S[i])
open('/tmp/mknp_entities_plus.dll','wb').write(d)
assert 0x10016DD5+struct.unpack_from('<i',d[EF+1:EF+5])[0]==0x1005D328
assert d[0x7640:0x7640+5]==bytes([0x57,0x8D,0x7C,0x24,0x08])
assert d.find(b'v1cq')>0
print('v1c7 merged OK',hex(len(d)))
