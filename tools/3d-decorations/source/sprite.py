import struct, zlib, numpy as np
def load_lod(p):
    f = open(p, 'rb'); h = f.read(0x120); base, size, unk, cnt = struct.unpack_from('<IIII', h, 0x110)
    f.seek(base); d = f.read(cnt * 32); out = {}
    for i in range(cnt):
        n = d[i*32:i*32+16].split(b'\0')[0].decode('latin1'); off, sz = struct.unpack_from('<II', d, i*32+16)
        f.seek(base + off); out[n.lower()] = f.read(sz)
    return out
def decode_sprite(r):
    dataSize, w, h, pal, u1, yskip, u2, unpacked = struct.unpack_from('<IhhhhhhI', r, 12)
    data = r[32 + 8*h: 32 + 8*h + dataSize]
    if unpacked != dataSize: data = zlib.decompress(data)
    img = np.zeros((h, w), np.uint8)
    for y in range(h):
        b, e, o = struct.unpack_from('<hhI', r, 32 + 8*y)
        if b >= 0 and e >= b: img[y, b:e+1] = np.frombuffer(data[o:o + e - b + 1], np.uint8)
    return img, pal
def upscale2(img, pal):
    h, w = img.shape; S = 2
    op = (img != 0).astype(float); rgb = pal[img].astype(float)
    oy = (np.arange(h*S) + 0.5) / S - 0.5; ox = (np.arange(w*S) + 0.5) / S - 0.5
    # outline: bilinear coverage of the opaque mask, cut at 0.5 -> rounded instead of stair-stepped
    y0 = np.clip(np.floor(oy).astype(int), 0, h-1); y1 = np.clip(y0 + 1, 0, h-1); fy = np.clip(oy - np.floor(oy), 0, 1)
    x0 = np.clip(np.floor(ox).astype(int), 0, w-1); x1 = np.clip(x0 + 1, 0, w-1); fx = np.clip(ox - np.floor(ox), 0, 1)
    cov = (op[y0][:, x0] * (1-fy)[:, None] * (1-fx)[None] + op[y0][:, x1] * (1-fy)[:, None] * fx[None]
         + op[y1][:, x0] * fy[:, None] * (1-fx)[None] + op[y1][:, x1] * fy[:, None] * fx[None])
    solid = cov > 0.5
    # colour: cubic over opaque neighbours only (no wrap)
    def cw(t):
        t2, t3 = t*t, t*t*t
        return np.stack([-0.5*t3 + t2 - 0.5*t, 1.5*t3 - 2.5*t2 + 1, -1.5*t3 + 2*t2 + 0.5*t, 0.5*t3 - 0.5*t2], -1)
    iy, ix = np.floor(oy).astype(int), np.floor(ox).astype(int); wy, wx = cw(oy - iy), cw(ox - ix)
    acc = np.zeros((h*S, w*S, 3)); ws = np.zeros((h*S, w*S))
    for a in range(4):
        ry = np.clip(iy - 1 + a, 0, h - 1)
        for b in range(4):
            rx = np.clip(ix - 1 + b, 0, w - 1)
            wgt = wy[:, a][:, None] * wx[:, b][None] * op[ry][:, rx]
            acc += wgt[..., None] * rgb[ry][:, rx]; ws += wgt
    near = rgb[np.clip(np.round(oy).astype(int), 0, h-1)][:, np.clip(np.round(ox).astype(int), 0, w-1)]
    col = np.where((np.abs(ws) > 0.05)[..., None], acc / np.where(np.abs(ws) > 0.05, ws, 1)[..., None], near)
    return np.clip(col, 0, 255), solid
