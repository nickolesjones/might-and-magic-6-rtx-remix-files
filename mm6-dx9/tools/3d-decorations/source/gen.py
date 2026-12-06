# Builds lathe (surface of revolution) 3D models for round MM6 decorations from their own sprites, in the
# MM6 Graphics Enhancer's 3D decoration format (36_Ships3D), plus their textures in a bitmaps LOD.
import sys, os, struct, zlib, math, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sprite import load_lod, decode_sprite

# Your own game's Data folder (with the Graphics Enhancer installed): set MM6_DATA, e.g.
#   MM6_DATA="C:/GOG Games/Might and Magic 6/Data" python run.py
DATA = os.environ.get('MM6_DATA', 'Data')
def _pick(*names):
    for n in names:
        if os.path.exists(os.path.join(DATA, n)): return os.path.join(DATA, n)
    return os.path.join(DATA, names[0])
SPR = load_lod(_pick('hd.sprites.lod.orig', 'hd.sprites.lod'))
BMP = load_lod(_pick('BITMAPS.LOD', 'bitmaps.lod'))
ICN = load_lod(_pick('icons.lod', 'ICONS.LOD'))
def unz(r):
    ds, = struct.unpack_from('<I', r, 20); up, = struct.unpack_from('<I', r, 40)
    return zlib.decompress(r[48:48 + ds]) if up and up != ds else r[48:48 + ds]
DEC = unz(ICN['ddeclist.bin']); SFT = unz(ICN['dsft.bin'])
def dec_sprite(decname):
    n = struct.unpack_from('<i', DEC, 0)[0]
    for i in range(n):
        o = 4 + i * 80
        if DEC[o:o + 32].split(b'\0')[0].decode('latin1').lower() == decname:
            sft = struct.unpack_from('<H', DEC, o + 72)[0]; fo = 8 + sft * 56
            return SFT[fo + 12:fo + 24].split(b'\0')[0].decode('latin1').lower(), struct.unpack_from('<i', SFT, fo + 40)[0] / 65536
    raise KeyError(decname)
def palette(pid): return np.frombuffer(BMP['pal%03d' % pid][48:48 + 768], np.uint8).reshape(256, 3)

# ---------------------------------------------------------------- profile
def profile(img):
    h, w = img.shape; op = img != 0
    rows = []
    for y in range(h):
        xs = np.nonzero(op[y])[0]
        rows.append((xs[0], xs[-1]) if len(xs) else None)
    ys = [y for y in range(h) if rows[y]]
    mid = ys[len(ys) // 5: len(ys) - len(ys) // 5] or ys
    cx = float(np.median([(rows[y][0] + rows[y][1] + 1) / 2 for y in mid]))
    r = np.zeros(h)
    for y in range(h):
        if rows[y]: r[y] = max(0.0, min(cx - rows[y][0], rows[y][1] + 1 - cx))
    top = ys[0]; bot = ys[-1]
    # light smoothing (3-row median) against jaggies
    rs = r.copy()
    for y in range(top + 1, bot): rs[y] = sorted(r[y - 1:y + 2])[1]
    return cx, top, bot, rs

def simplify(pts, tol, maxn):
    # Douglas-Peucker on (z, r), keeping the ends; then cap the count
    keep = {0, len(pts) - 1}
    def rec(a, b):
        if b <= a + 1: return
        (z0, r0), (z1, r1) = pts[a], pts[b]
        best, bi = 0, -1
        for i in range(a + 1, b):
            z, r = pts[i]; t = (z - z0) / (z1 - z0) if z1 != z0 else 0
            d = abs(r - (r0 + t * (r1 - r0)))
            if d > best: best, bi = d, i
        if best > tol: keep.add(bi); rec(a, bi); rec(bi, b)
    rec(0, len(pts) - 1)
    idx = sorted(keep)
    while len(idx) > maxn + 1:                      # drop the point whose removal hurts least
        errs = []
        for j in range(1, len(idx) - 1):
            (z0, r0), (z1, r1), (z, r) = pts[idx[j - 1]], pts[idx[j + 1]], pts[idx[j]]
            t = (z - z0) / (z1 - z0) if z1 != z0 else 0
            errs.append((abs(r - (r0 + t * (r1 - r0))), j))
        idx.pop(min(errs)[1])
    return [pts[i] for i in idx]

# ---------------------------------------------------------------- textures
class PalMap:
    def __init__(self, pal):
        self.pal = pal.astype(np.float32)
    def map(self, rgb):            # rgb: (...,3) float -> indices 1..255
        flat = rgb.reshape(-1, 3)
        out = np.empty(len(flat), np.uint8)
        P = self.pal[1:]; wgt = np.array([0.30, 0.59, 0.11], np.float32)
        for s in range(0, len(flat), 65536):
            c = flat[s:s + 65536]
            d = (((c[:, None, :] - P[None]) ** 2) * wgt).sum(-1)
            out[s:s + 65536] = d.argmin(1) + 1
        return out.reshape(rgb.shape[:-1])

def sample(spr_rgb, op, x, y):
    # bilinear over opaque pixels only; falls back to the nearest opaque pixel in the row
    h, w = op.shape
    x0 = np.floor(x - 0.5).astype(int); y0 = np.floor(y - 0.5).astype(int)
    fx = (x - 0.5) - x0; fy = (y - 0.5) - y0
    acc = np.zeros(x.shape + (3,), np.float32); ws = np.zeros(x.shape, np.float32)
    for dy, wy in ((0, 1 - fy), (1, fy)):
        for dx, wx in ((0, 1 - fx), (1, fx)):
            xx = np.clip(x0 + dx, 0, w - 1); yy = np.clip(y0 + dy, 0, h - 1)
            m = op[yy, xx] * wx * wy
            acc += spr_rgb[yy, xx] * m[..., None]; ws += m
    out = acc / np.maximum(ws, 1e-6)[..., None]
    bad = ws < 1e-3
    if bad.any():
        for i in zip(*np.nonzero(bad)):
            yy = int(np.clip(y[i], 0, h - 1)); xs = np.nonzero(op[yy])[0]
            if len(xs) == 0:
                ys_, xs_ = np.nonzero(op); k = np.argmin(np.abs(ys_ - yy)); out[i] = spr_rgb[ys_[k], xs_[k]]
            else: out[i] = spr_rgb[yy, xs[np.argmin(np.abs(xs - x[i]))]]
    return out

def pow2(n, lo=16, hi=512):
    p = lo
    while p < n and p < hi: p *= 2
    return p

def bitmap_record(name, rgb4, pid, pal):
    # rgb4: (4H, 4W, 3) float at the stored (4x) size; 4 levels (MM6 mips), palette pal###
    pm = PalMap(pal); H, W = rgb4.shape[:2]
    levels = []; img = rgb4
    for _ in range(4):
        levels.append(pm.map(img).astype(np.uint8))
        img = img.reshape(img.shape[0] // 2, 2, img.shape[1] // 2, 2, 3).mean((1, 3))
    pix = b''.join(l.tobytes() for l in levels)
    z = zlib.compress(pix, 9)
    hdr = bytearray(48)
    hdr[0:len(name)] = name.encode()
    struct.pack_into('<IIHHHHHHHHII', hdr, 16, W * H, len(z), W, H, int(math.log2(W)), int(math.log2(H)), W - 1, H - 1, pid, 0, len(pix), 0x13)
    return bytes(hdr) + z + pal.tobytes()

# ---------------------------------------------------------------- one decoration
def build(key, decname, tex_name, N=None, maxbands=5, tol=1.2):
    sname, scale = dec_sprite(decname)
    img, pid = decode_sprite(SPR[sname]); pal = palette(pid)
    h, w = img.shape; rgb = pal[img].astype(np.float32); op = img != 0
    cx, top, bot, rpx = profile(img)
    S = scale
    Hw = (bot + 1 - top) * S                          # model height (world)
    pts = [((bot + 0.5 - y) * S, max(rpx[y], 0.0) * S) for y in range(bot, top - 1, -1)]
    pts[0] = (0.0, pts[0][1]); pts[-1] = (Hw, pts[-1][1])
    rmax0 = max(r for _, r in pts)
    if N is None: N = int(min(12, max(10, round(2 * math.pi * rmax0 / 10))))
    maxbands = min(maxbands, (64 - 1) // N)          # MM6: at most 64 facets per model (side bands + lid)
    rings = simplify(pts, tol, maxbands)
    rings = [(z, max(r, 1.5)) for z, r in rings]
    ang = [2 * math.pi * k / N for k in range(N)]
    verts = []
    for z, r in rings:
        for a in ang: verts += [r * math.cos(a), r * math.sin(a), z]
    def vid(i, k): return i * N + (k % N) + 1
    th = pow2(Hw); 
    chords = []
    for b in range(len(rings) - 1):
        rr = (rings[b][1] + rings[b + 1][1]) / 2
        chords.append(2 * rr * math.sin(math.pi / N))
    C = [N * c for c in chords]
    tw = pow2(max(C), 32, 512)
    assert max(C) <= 512, (key, max(C))
    facets = []
    for b in range(len(rings) - 1):
        rr = (rings[b][1] + rings[b + 1][1]) / 2
        for k in range(N):
            a0, a1 = ang[k], ang[(k + 1) % N] if k + 1 < N else 2 * math.pi
            facets.append({'v': [vid(b, k), vid(b, k + 1), vid(b + 1, k + 1), vid(b + 1, k)], 'bmp': tex_name, 'valign': round(Hw),
                           'uorg': [round(rr * math.cos(a0), 2), round(rr * math.sin(a0), 2), round(rr * math.cos(a1), 2), round(rr * math.sin(a1), 2)],
                           'uarc': round(k * chords[b], 2)})
    # integer vertices (as written to the data file); drop collapsed corners and facets without area
    verts = [float(round(q)) for q in verts]
    V = np.array(verts).reshape(-1, 3)
    good = []
    for fdd in facets:
        ids = []
        for i in fdd['v']:
            if not ids or not np.array_equal(V[i - 1], V[ids[-1] - 1]): ids.append(i)
        if len(ids) > 1 and np.array_equal(V[ids[0] - 1], V[ids[-1] - 1]): ids.pop()
        if len(ids) < 3: continue
        P = V[[i - 1 for i in ids]]
        a = np.zeros(3)
        for i in range(len(P)): a += np.cross(P[i], P[(i + 1) % len(P)])
        if np.linalg.norm(a) / 2 < 2: continue
        fdd['v'] = ids; good.append(fdd)
    facets = good
    zt, rt = rings[-1]
    lid = None
    if rt > 3:
        L = len(rings) - 1
        facets.append({'v': [vid(L, k) for k in range(N)], 'bmp': tex_name + 'L', 'center': True})
        lid = pow2(2 * rt + 2, 16, 256)
    # side texture, stored 4x: texel (u, v) -> z = Hw - v, theta = 2 pi u / C_band
    W4, H4 = tw * 4, th * 4
    v = (np.arange(H4) + 0.5) / 4; z = np.clip(Hw - v, 0, Hw)
    zr = np.array([q[0] for q in rings]); rr_ = np.array([q[1] for q in rings])
    band = np.clip(np.searchsorted(zr, z, side='right') - 1, 0, len(rings) - 2)
    rz = np.interp(z, zr, rr_)
    u = (np.arange(W4) + 0.5) / 4
    Cb = np.array(C)[band]
    theta = (u[None, :] / Cb[:, None]) * 2 * math.pi
    xs = cx + (rz[:, None] / S) * np.sin(theta)
    ys = np.broadcast_to((bot + 1 - z / S)[:, None], xs.shape)
    side = sample(rgb, op, xs, ys)
    recs = {tex_name: bitmap_record(tex_name, side, pid, pal)}
    if lid:
        L4 = lid * 4
        g = (np.arange(L4) + 0.5) / 4 - lid / 2
        dx, dy = np.meshgrid(g, g)
        rr2 = np.sqrt(dx ** 2 + dy ** 2) / max(rt, 1)
        # the top of the sprite seen from slightly above: centre of the top rows, darker towards the middle (opening)
        ytop = top + np.clip(rr2, 0, 1) * 0 + 1.5 + (1 - np.clip(rr2, 0, 1)) * min(6, (bot - top) * 0.08)
        xs2 = cx + dx / S
        lidrgb = sample(rgb, op, xs2, ytop) * (0.65 + 0.35 * np.clip(rr2, 0, 1))[..., None]
        recs[tex_name + 'L'] = bitmap_record(tex_name + 'L', lidrgb, pid, pal)
    textures = {tex_name: (tw, th)}
    if lid: textures[tex_name + 'L'] = (lid, lid)
    return {'key': key, 'dec': decname, 'sprite': sname, 'textures': textures, 'verts': verts, 'facets': facets,
            'rings': rings, 'N': N, 'H': Hw}, recs

def lua_data(m, modname):
    L = ['-- MM6 DX9: 3D model of the "%s" decoration, a surface of revolution built from its sprite "%s"' % (m['dec'], m['sprite']),
         '-- (generated by deco3d/gen.py for the MM6 Graphics Enhancer\'s 3D decorations, module 36_Ships3D; do not edit)',
         '-- Local coordinates: z = 0 is the ground under the decoration.', 'return {', '  version = 1,', '  textures = {']
    for t, (w, h) in m['textures'].items(): L.append('    %s = {%d, %d},' % (t, w, h))
    L += ['  },', '  models = {', '    {', '      name = "%s",' % modname[:30]]
    L.append('      verts = {' + ', '.join('%d' % round(v) for v in m['verts']) + '},')
    L.append('      facets = {')
    for f in m['facets']:
        if f.get('center'):
            L.append('        {v = {%s}, bmp = "%s", center = true},' % (', '.join(map(str, f['v'])), f['bmp']))
        else:
            L.append('        {v = {%s}, bmp = "%s", valign = %d, uorg = {%s}, uarc = %s},' % (
                ', '.join(map(str, f['v'])), f['bmp'], f['valign'], ', '.join('%g' % q for q in f['uorg']), '%g' % f['uarc']))
    L += ['      },', '    },', '  },', '}', '']
    return '\n'.join(L)

def write_lod(path, recs, template=None):
    head = bytearray(open(template or _pick('00 patch.bitmaps.lod'), 'rb').read(0x120))
    names = sorted(recs, key=lambda n: n.lower())
    base = 0x120; dirsz = 32 * len(names)
    dirb = bytearray(); body = bytearray(); off = dirsz
    for n in names:
        e = bytearray(32); e[0:len(n)] = n.encode(); struct.pack_into('<II', e, 16, off, len(recs[n]))
        dirb += e; body += recs[n]; off += len(recs[n])
    struct.pack_into('<IIII', head, 0x110, base, off, 0, len(names))
    open(path, 'wb').write(bytes(head) + bytes(dirb) + bytes(body))
