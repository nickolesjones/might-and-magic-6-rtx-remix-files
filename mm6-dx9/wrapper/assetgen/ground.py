#!/usr/bin/env python3
# MM6 DX9 - its own HD ground and water (512 x 512, seamless, made here from noise and shapes, no outside art) under
# MM6's own tile names, so the GPU world uses them in place of MM6's 128 x 128 tiles: grass, tropical grass, swamp,
# dirt, cracked earth, cobblestones, sand, snow, lava, volcanic ash, water. Each keeps the average colour of the tile
# it stands for (measured once, written below) so maps keep their look and the minimap matches.
# The shore and blend tiles (WtrdrN ..., TropN ...) are left alone: their cyan marks say where the water is.
import numpy as np
from PIL import Image, ImageDraw

N = 512


def noise(n, scale, seed, octaves=4, persist=0.5):
    """tileable value noise 0..1"""
    r = np.random.default_rng(seed)
    out = np.zeros((n, n)); amp = 1.0; tot = 0.0
    for o in range(octaves):
        g = max(2, int(scale * 2 ** o))
        grid = r.random((g, g))
        x = np.linspace(0, g, n, endpoint=False)
        i0 = np.floor(x).astype(int); f = x - i0; f = f * f * (3 - 2 * f); i1 = (i0 + 1) % g
        a = grid[np.ix_(i0, i0)]; b = grid[np.ix_(i0, i1)]; c = grid[np.ix_(i1, i0)]; d = grid[np.ix_(i1, i1)]
        fy = f[:, None]; fx = f[None, :]
        out += amp * ((a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy); tot += amp; amp *= persist
    return out / tot


def voronoi(n, cells, seed, jitter=1.0):
    """seamless Voronoi: (F1, F2 - F1, cell id) per texel, distances in texels"""
    r = np.random.default_rng(seed)
    g = int(round(np.sqrt(cells)))
    pts = (np.stack(np.meshgrid(np.arange(g), np.arange(g)), -1).reshape(-1, 2) + 0.5 + (r.random((g * g, 2)) - 0.5) * jitter) / g * n
    ids = np.arange(len(pts))
    off = np.array([(dx, dy) for dx in (-n, 0, n) for dy in (-n, 0, n)], float)
    allp = (pts[None, :, :] + off[:, None, :]).reshape(-1, 2).astype(np.float32); allid = np.tile(ids, 9)
    f1 = np.empty((n, n), np.float32); f2 = np.empty((n, n), np.float32); cid = np.empty((n, n), np.int32)
    xs = np.arange(n, dtype=np.float32)
    for y0 in range(0, n, 32):
        ys = np.arange(y0, y0 + 32, dtype=np.float32)
        X, Y = np.meshgrid(xs, ys)
        d = (X[..., None] - allp[:, 0]) ** 2 + (Y[..., None] - allp[:, 1]) ** 2
        part = np.argpartition(d, 1, axis=2)[..., :2]
        da = np.take_along_axis(d, part, 2)
        o = np.argsort(da, 2); part = np.take_along_axis(part, o, 2); da = np.sqrt(np.take_along_axis(da, o, 2))
        f1[y0:y0 + 32] = da[..., 0]; f2[y0:y0 + 32] = da[..., 1]; cid[y0:y0 + 32] = allid[part[..., 0]]
    return f1, f2 - f1, cid


def ramp(v, stops):
    """v 0..1 through colour stops [(t, (r, g, b)), ...]"""
    v = np.clip(v, 0, 1); out = np.zeros(v.shape + (3,))
    ts = [s[0] for s in stops]; cs = [np.array(s[1], float) for s in stops]
    for i in range(len(stops) - 1):
        m = (v >= ts[i]) & (v <= ts[i + 1]); k = ((v - ts[i]) / max(1e-6, ts[i + 1] - ts[i]))[m][:, None]
        out[m] = cs[i] * (1 - k) + cs[i + 1] * k
    return out


def strokes(n, count, seed, length, width, colors, angle=None, ss=2):
    """short wrapped strokes (grass blades, straw) drawn 2x big then shrunk - returns rgb, coverage"""
    r = np.random.default_rng(seed); S = n * ss
    img = Image.new("RGB", (S, S)); cov = Image.new("L", (S, S))
    di = ImageDraw.Draw(img); dc = ImageDraw.Draw(cov)
    for i in range(count):
        x, y = r.random(2) * S
        a = r.normal(-np.pi / 2, 0.45) if angle is None else angle + r.normal(0, 0.3)
        L = length * ss * r.uniform(0.5, 1.2)
        bend = r.normal(0, 0.35)
        c = tuple(int(v) for v in colors[r.integers(len(colors))] * r.uniform(0.8, 1.15))
        pts = []
        for t in np.linspace(0, 1, 5):
            aa = a + bend * t
            pts.append((x + np.cos(aa) * L * t, y + np.sin(aa) * L * t))
        w = max(1, int(width * ss * r.uniform(0.7, 1.3)))
        for dx in (-S, 0, S):
            for dy in (-S, 0, S):
                p = [(px + dx, py + dy) for px, py in pts]
                if max(px for px, _ in p) < 0 or min(px for px, _ in p) > S or max(py for _, py in p) < 0 or min(py for _, py in p) > S: continue
                di.line(p, fill=c, width=w); dc.line(p, fill=255, width=w)
    img = img.resize((n, n), Image.LANCZOS); cov = cov.resize((n, n), Image.LANCZOS)
    return np.asarray(img, float), np.asarray(cov, float) / 255


def match_mean(rgb, mean, strength=1.0):
    m = rgb.reshape(-1, 3).mean(0)
    k = np.array(mean, float) / np.maximum(m, 1)
    return np.clip(rgb * (1 + (k - 1) * strength), 0, 255)


def shade(rgb, height, k=1.6):
    """light from the upper left over a height field - gives stones and clods some relief"""
    gy, gx = np.gradient(height)
    gx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 0.5; gy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * 0.5
    l = 1 + k * (-gx - gy)
    return rgb * np.clip(l, 0.55, 1.45)[..., None]


# ---- the tiles --------------------------------------------------------------------------------------------------

def grass(mean, dark, light, seed, blades=26000, flowers=0, mossy=False):
    base = noise(N, 4, seed, 5)
    soil = ramp(base, [(0, np.array(dark) * 0.75), (1, dark)])
    under = ramp(noise(N, 8, seed + 1, 4), [(0, dark), (0.5, mean), (1, light)])
    img = soil * 0.35 + under * 0.65
    cols = [np.array(dark), np.array(mean), np.array(light), np.array(light) * 1.08, (np.array(mean) + np.array(light)) / 2]
    s, c = strokes(N, blades, seed + 2, 14, 1.4, cols)
    img = img * (1 - c[..., None] * 0.9) + s * 0.9
    s2, c2 = strokes(N, blades // 3, seed + 3, 9, 1.2, [np.array(light) * 1.15, np.array(light)])
    img = img * (1 - c2[..., None] * 0.7) + s2 * 0.7
    patch = noise(N, 3, seed + 4, 3)
    img *= (0.88 + 0.24 * patch)[..., None]
    if mossy:
        wet = noise(N, 5, seed + 5, 4) > 0.58
        img[wet] = img[wet] * 0.6 + np.array((40, 58, 44)) * 0.4
    if flowers:
        r = np.random.default_rng(seed + 6)
        for _ in range(flowers):
            x, y = r.integers(0, N, 2); col = np.array([(235, 230, 120), (240, 240, 240), (200, 150, 220)][r.integers(3)], float)
            for dx in range(-1, 2):
                for dy in range(-1, 2):
                    if abs(dx) + abs(dy) < 2: img[(y + dy) % N, (x + dx) % N] = col
    return match_mean(img, mean)


def dirt(mean, dark, light, seed):
    h = noise(N, 6, seed, 6, 0.55)
    img = ramp(h, [(0, dark), (0.55, mean), (1, light)])
    f1, edge, cid = voronoi(N, 900, seed + 1)
    pebble = f1 < 5.5 * (0.6 + 0.8 * (np.random.default_rng(seed).random(cid.max() + 1)[cid]))
    pr = np.random.default_rng(seed + 2).uniform(0.75, 1.35, cid.max() + 1)[cid]
    ph = np.where(pebble, 1 - f1 / 8, 0)
    img = np.where(pebble[..., None], img * pr[..., None] * 1.1, img)
    img = shade(img, h * 6 + ph * 3, 1.2)
    img *= (0.9 + 0.2 * noise(N, 24, seed + 3, 2))[..., None]
    return match_mean(img, mean)


def cracked(mean, dark, light, seed):
    f1, edge, cid = voronoi(N, 64, seed, 0.9)
    plate = ramp(noise(N, 5, seed + 1, 5), [(0, mean), (1, light)])
    plate *= np.random.default_rng(seed + 2).uniform(0.88, 1.1, cid.max() + 1)[cid][..., None]
    crack = np.clip(1 - edge / (2.2 + 2.5 * noise(N, 10, seed + 3, 3)), 0, 1)
    img = plate * (1 - crack[..., None]) + np.array(dark) * 0.7 * crack[..., None]
    h = np.clip(edge / 12, 0, 1) - crack * 0.5
    img = shade(img, h * 4, 1.0)
    return match_mean(img, mean)


def cobbles(mean, dark, light, seed):
    f1, edge, cid = voronoi(N, 144, seed, 0.75)
    r = np.random.default_rng(seed + 1)
    tone = r.uniform(0.82, 1.18, cid.max() + 1)[cid]
    stone = ramp(noise(N, 10, seed + 2, 4), [(0, dark), (0.5, mean), (1, light)]) * tone[..., None]
    gap = np.clip((3.2 - edge) / 2.2, 0, 1)
    dome = np.sqrt(np.clip(edge / 14, 0, 1))
    img = stone * (1 - gap[..., None]) + np.array(dark) * 0.55 * gap[..., None]
    img = shade(img, dome * 5, 0.9)
    return match_mean(img, mean)


def sand(mean, dark, light, seed):
    w = noise(N, 2, seed, 3)
    y = np.arange(N)[:, None] / N; x = np.arange(N)[None, :] / N
    ripple = 0.5 + 0.5 * np.sin(2 * np.pi * (6 * y + 1 * x + 0.8 * w))
    img = ramp(0.35 + 0.35 * ripple + 0.3 * noise(N, 16, seed + 1, 3), [(0, dark), (0.6, mean), (1, light)])
    grain = np.random.default_rng(seed + 2).normal(0, 9, (N, N, 1))
    img = shade(img + grain, ripple * 3, 0.5)
    return match_mean(img, mean)


def snow(mean, dark, light, seed):
    h = noise(N, 4, seed, 6, 0.55)
    img = ramp(h, [(0, dark), (1, light)])
    img = shade(img, h * 10, 0.8)
    r = np.random.default_rng(seed + 1); sp = r.random((N, N)) > 0.9985
    img[sp] = 255
    img = img * 0.985 + np.array((200, 215, 240)) * 0.015
    return match_mean(img, mean)


def lava(mean, dark, light, seed):
    f1, edge, cid = voronoi(N, 49, seed, 0.9)
    crust = ramp(noise(N, 8, seed + 1, 4), [(0, (20, 8, 6)), (1, (70, 30, 20))])
    glow = np.clip(1 - edge / (9 + 8 * noise(N, 6, seed + 2, 3)), 0, 1) ** 1.6
    hot = ramp(glow, [(0, (120, 10, 0)), (0.5, (230, 80, 5)), (1, (255, 210, 90))])
    img = crust * (1 - glow[..., None]) + hot * glow[..., None]
    img = shade(img, np.clip(edge / 20, 0, 1) * 3, 0.6)
    return match_mean(img, mean, 0.6)


def ash(mean, dark, light, seed):
    h = noise(N, 6, seed, 6, 0.6)
    img = ramp(h, [(0, (18, 17, 18)), (0.5, mean), (1, light)])
    f1, edge, cid = voronoi(N, 400, seed + 1)
    rock = f1 < 7 * np.random.default_rng(seed + 2).uniform(0.3, 1.3, cid.max() + 1)[cid]
    img = np.where(rock[..., None], img * 0.55, img)
    img = shade(img, h * 6 + np.where(rock, 1 - f1 / 9, 0) * 2, 1.1)
    return match_mean(img, mean)


def water(mean, dark, light, seed):
    y = np.arange(N)[:, None] / N; x = np.arange(N)[None, :] / N
    r = np.random.default_rng(seed); h = np.zeros((N, N))
    for k in range(14):                                                    # waves on whole wavelengths - seamless
        fx, fy = r.integers(-7, 8), r.integers(-7, 8)
        if fx == 0 and fy == 0: continue
        h += np.sin(2 * np.pi * (fx * x + fy * y) + r.random() * 6.3) / np.hypot(fx, fy)
    h += 1.5 * (noise(N, 8, seed + 1, 4) - 0.5)
    h = (h - h.min()) / (h.max() - h.min())
    h = 0.5 + (h - 0.5) * 0.7
    img = ramp(h, [(0, dark), (0.5, mean), (1, light)])
    img = shade(img, h * 6, 0.7)
    spec = np.clip((h - 0.8) / 0.05, 0, 1) ** 2
    img = img * (1 - spec[..., None] * 0.25) + 220 * spec[..., None] * 0.25
    return match_mean(img, mean)


# name: (maker, mean, dark, light) - the colours measured from MM6's own 128 x 128 tile of that name
GROUND = {
    "Grastyl":  (lambda m, d, l: grass(m, d, l, 101, flowers=60), (71, 94, 52), (55, 79, 39), (87, 108, 66)),
    "Troptyl":  (lambda m, d, l: grass(m, d, l, 102, blades=30000, flowers=90), (103, 127, 59), (65, 88, 39), (141, 159, 94)),
    "swmtyl":   (lambda m, d, l: grass(m, d, l, 103, blades=18000, mossy=True), (61, 87, 51), (32, 61, 28), (105, 121, 73)),
    "DirtTyl":  (lambda m, d, l: dirt(m, d, l, 104), (106, 65, 47), (71, 36, 22), (133, 91, 73)),
    "CrkTyl":   (lambda m, d, l: cracked(m, d, l, 105), (146, 107, 79), (101, 75, 54), (175, 127, 96)),
    "csTYL":    (lambda m, d, l: cobbles(m, d, l, 106), (116, 116, 118), (85, 86, 86), (149, 148, 149)),
    "Sandtyl":  (lambda m, d, l: sand(m, d, l, 107), (211, 173, 99), (196, 152, 80), (224, 189, 116)),
    "Snotyl":   (lambda m, d, l: snow(m, d, l, 108), (240, 246, 248), (219, 237, 240), (250, 254, 254)),
    "LAVATYL":  (lambda m, d, l: lava(m, d, l, 109), (151, 17, 3), (67, 1, 0), (235, 94, 12)),
    "VolTyl":   (lambda m, d, l: ash(m, d, l, 110), (47, 45, 47), (10, 10, 10), (109, 107, 109)),
    "WtrTyl":   (lambda m, d, l: water(m, d, l, 111), (39, 78, 103), (6, 35, 75), (103, 159, 137)),
    "orWtrTyl": (lambda m, d, l: water(m, d, l, 112), (69, 103, 122), (33, 62, 97), (131, 176, 151)),
}


def make_all():
    return {n: fn(m, d, l) for n, (fn, m, d, l) in GROUND.items()}


if __name__ == "__main__":
    import sys
    imgs = make_all()
    sheet = Image.new("RGB", (256 * 4, 256 * 3))
    for i, (n, rgb) in enumerate(imgs.items()):
        im = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)).resize((128, 128), Image.LANCZOS)
        tiled = Image.new("RGB", (256, 256))
        for a in (0, 128):
            for b in (0, 128): tiled.paste(im, (a, b))
        sheet.paste(tiled, ((i % 4) * 256, (i // 4) * 256))
    sheet.save(sys.argv[1] if len(sys.argv) > 1 else "/tmp/ground.png")
