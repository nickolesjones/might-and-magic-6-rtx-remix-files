import struct,zlib
def entries(path):
    d=open(path,'rb').read()
    assert d[:4]==b'LOD\0',d[:4]
    # header 0x100, then dir 0x20 entries: name16, off u32, size u32, ?, count
    name,off,size,_,cnt=struct.unpack_from('<16sIIIi',d,0x100)
    base=off; out={}
    for i in range(cnt):
        n,o,sz,_,_=struct.unpack_from('<16sIIIi',d,base+i*0x20)
        out[n.split(b'\0')[0].decode('latin-1').lower()]=d[base+o:base+o+sz]
    return out
def odm(raw):
    # MM6: u32 packed size, u32 unpacked size, zlib
    ps,us=struct.unpack_from('<II',raw,0)
    if ps+8<=len(raw):
        try:
            u=zlib.decompress(raw[8:8+ps])
            if len(u)==us: return u
        except Exception: pass
    for k in range(0,64,4):
        try: return zlib.decompress(raw[k:])
        except Exception: pass
    return raw
