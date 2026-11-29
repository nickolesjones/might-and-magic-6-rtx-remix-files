import sys, math, struct, zlib, pickle, numpy as np
from PIL import Image
models, recs = pickle.load(open('deco.pkl', 'rb'))
def tex(name):
    r = recs[name]; w, h = struct.unpack_from('<HH', r, 24); ds, = struct.unpack_from('<I', r, 20)
    pix = zlib.decompress(r[48:48 + ds]); pal = np.frombuffer(r[48 + ds:48 + ds + 768], np.uint8).reshape(256, 3)
    return pal[np.frombuffer(pix[:w * h], np.uint8).reshape(h, w)]
def newell(vs):
    n = np.zeros(3)
    for i in range(len(vs)):
        a, b = vs[i], vs[(i + 1) % len(vs)]
        n += [(a[1] - b[1]) * (a[2] + b[2]), (a[2] - b[2]) * (a[0] + b[0]), (a[0] - b[0]) * (a[1] + b[1])]
    return n / np.linalg.norm(n)
def uvdir(n):
    if abs(n[2]) < 0.002: h = math.hypot(n[0], n[1]); return np.array([-n[1] / h, n[0] / h, 0]), np.array([0, 0, -1.0])
    if abs(n[2]) >= 0xE6CA / 0x10000: return np.array([1.0, 0, 0]), np.array([0, -1.0, 0])
    q = 1 / math.hypot(n[0], n[1]); return np.array([-n[1] * q, n[0] * q, 0]), np.array([0, 0, -1.0])
def render(m, yaw, elev=20, size=300):
    V = np.array(m['verts']).reshape(-1, 3).round()
    H = m['H']; R = max(r for _, r in m['rings'])
    cam_d = max(H, 2 * R) * 2.2
    cy, sy, ce, se = math.cos(yaw), math.sin(yaw), math.cos(math.radians(elev)), math.sin(math.radians(elev))
    fwd = np.array([-ce * cy, -ce * sy, -se]); eye = -fwd * cam_d + np.array([0, 0, H / 2])
    right = np.cross(fwd, [0, 0, 1]); right /= np.linalg.norm(right); up = np.cross(right, fwd)
    img = np.full((size, size, 3), 90, np.uint8); zb = np.full((size, size), np.inf)
    f = size * 0.9 / (max(H, 2 * R) / cam_d)
    for fd in m['facets']:
        vs = V[[i - 1 for i in fd['v']]]
        n = newell(vs)
        if np.dot(n, eye - vs.mean(0)) <= 0: continue
        ud, vd = uvdir(n); tw, th = m['textures'][fd['bmp']]; T = tex(fd['bmp'])
        us = vs @ ud; ws = vs @ vd
        if fd.get('center'): bu = -(us.min() + us.max()) / 2 + tw / 2; bv = -(ws.min() + ws.max()) / 2 + th / 2
        else:
            o = fd['uorg']; u0 = ud[0] * o[0] + ud[1] * o[1]; u1 = ud[0] * o[2] + ud[1] * o[3]
            bu = (1 if u1 >= u0 else -1) * fd['uarc'] - u0; bv = fd['valign']
        shade = 0.55 + 0.45 * max(0, np.dot(n, [0.5, -0.3, 0.8]) / np.linalg.norm([0.5, -0.3, 0.8]))
        for t in range(1, len(vs) - 1):
            a, b, c = vs[0], vs[t], vs[t + 1]
            k = 140
            for i in range(k + 1):
                for j in range(k + 1 - i):
                    p = a + (b - a) * i / k + (c - a) * j / k
                    d = p - eye; z = d @ fwd
                    x = int(size / 2 + f * (d @ right) / z); y = int(size / 2 - f * (d @ up) / z)
                    if 0 <= x < size and 0 <= y < size and z < zb[y, x]:
                        u = (p @ ud + bu) % tw; v = (p @ vd + bv) % th
                        zb[y, x] = z; img[y, x] = np.clip(T[int(v * 4) % T.shape[0], int(u * 4) % T.shape[1]] * shade, 0, 255)
    return img
rows = []
for m in models:
    rows.append(np.concatenate([render(m, a) for a in (0.3, 1.9, 3.5)], 1))
cols = [np.concatenate(rows[i:i + 5], 0) for i in range(0, len(rows), 5)]
hmax = max(c.shape[0] for c in cols)
g = np.concatenate([np.pad(c, ((0, hmax - c.shape[0]), (0, 8), (0, 0)), constant_values=255) for c in cols], 1)
Image.fromarray(g).save('preview.png'); print(g.shape)
