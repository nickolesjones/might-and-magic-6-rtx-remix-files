#!/usr/bin/env python3
# MM6 DX9 - its own HD textures (made here from noise and shapes, no outside art) for its 3D objects: ship hull and deck
# planks, sail canvas, a flag, dark iron, fieldstones, marble. Written as MM6's own bitmap archive (LOD) so the GPU world
# finds them by name: MM6_DX9_Data\Textures\mm6dx9.bitmaps.lod.  Run: python3 textures.py <out dir> [--preview png]
import sys, os, struct, zlib
import numpy as np
from PIL import Image

OUT = sys.argv[1] if len(sys.argv) > 1 else "Textures"
os.makedirs(OUT, exist_ok=True)
N = 512
rng = np.random.default_rng(7)


def noise(n, scale, seed, octaves=4):
    """tileable value noise 0..1"""
    r = np.random.default_rng(seed)
    out = np.zeros((n, n)); amp = 1; tot = 0
    for o in range(octaves):
        g = max(2, int(scale * 2 ** o))
        grid = r.random((g, g))
        x = np.linspace(0, g, n, endpoint=False)
        i0 = np.floor(x).astype(int); f = x - i0; f = f * f * (3 - 2 * f); i1 = (i0 + 1) % g
        a = grid[np.ix_(i0, i0)]; b = grid[np.ix_(i0, i1)]; c = grid[np.ix_(i1, i0)]; d = grid[np.ix_(i1, i1)]
        fy = f[:, None]; fx = f[None, :]
        out += amp * ((a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy); tot += amp; amp *= 0.5
    return out / tot


def colorize(v, c0, c1):
    v = np.clip(v, 0, 1)[..., None]
    return np.array(c0) * (1 - v) + np.array(c1) * v


def planks(n, rows, c0, c1, seed, grain=40):
    y = np.arange(n)[:, None].repeat(n, 1); x = np.arange(n)[None, :].repeat(n, 0)
    row = (y * rows // n)
    r = np.random.default_rng(seed); tint = r.uniform(0.82, 1.12, rows)[row]
    off = r.uniform(0, 1, rows)[row]
    g = noise(n, 2, seed + 1, 3)
    streak = 0.5 + 0.5 * np.sin((x / n * grain + g * 6 + off * 20) * 2 * np.pi / 3)          # the grain along the plank
    v = 0.35 + 0.35 * streak + 0.3 * noise(n, 16, seed + 2, 3)
    img = colorize(v, c0, c1) * tint[..., None]
    seam = ((y * rows) % n) < max(2, n // (rows * 14))                                        # dark joint between planks
    img[seam] *= 0.35
    butt = ((x + (off * n).astype(int)) % (n // 2)) < 2                                        # plank ends
    img[butt & ~seam] *= 0.45
    return img


def canvas(n, seed):
    x = np.arange(n)[None, :].repeat(n, 0); y = np.arange(n)[:, None].repeat(n, 1)
    weave = 0.5 + 0.25 * np.sin(x * np.pi / 2) * np.sin(y * np.pi / 2)
    v = 0.78 + 0.08 * weave + 0.14 * (noise(n, 6, seed, 4) - 0.5)
    img = colorize(v, (150, 138, 112), (250, 244, 226))
    seam = (x % (n // 4)) < 3                                                                   # sewn panels
    img[seam] *= 0.82
    return img


def stones(n, seed, c0, c1, cells=9):
    r = np.random.default_rng(seed)
    pts = r.random((cells * cells, 2)) * n
    pts = np.concatenate([pts + [dx * n, dy * n] for dx in (-1, 0, 1) for dy in (-1, 0, 1)])
    y, x = np.mgrid[0:n, 0:n]
    d = np.full((n, n), 1e9); d2 = np.full((n, n), 1e9); idx = np.zeros((n, n), int)
    for i, (px, py) in enumerate(pts):
        dd = (x - px) ** 2 + (y - py) ** 2
        m = dd < d; d2 = np.where(m, d, np.minimum(d2, dd)); idx = np.where(m, i % (cells * cells), idx); d = np.minimum(d, dd)
    edge = np.sqrt(d2) - np.sqrt(d)                                                             # distance to the gap between stones
    tint = r.uniform(0.75, 1.15, cells * cells)[idx]
    v = 0.45 + 0.35 * noise(n, 12, seed + 1, 4)
    img = colorize(v, c0, c1) * tint[..., None]
    shade = np.clip(edge / (n / cells * 0.18), 0, 1) ** 0.6
    return img * (0.25 + 0.75 * shade)[..., None]


def marble(n, seed):
    x = np.arange(n)[None, :].repeat(n, 0) / n
    t = noise(n, 3, seed, 5)
    vein = np.abs(np.sin((x * 3 + t * 4) * np.pi))
    v = 0.82 + 0.12 * noise(n, 10, seed + 3, 3) - 0.35 * (1 - vein) ** 12
    return colorize(v, (120, 118, 116), (246, 244, 238))


def iron(n, seed):
    v = 0.3 + 0.4 * noise(n, 8, seed, 5)
    img = colorize(v, (22, 22, 24), (92, 88, 84))
    rust = noise(n, 5, seed + 9, 4) > 0.68
    img[rust] = img[rust] * 0.6 + np.array([120, 62, 30]) * 0.4
    return img


def flag(n, seed):
    img = np.zeros((n, n, 3)); img[:] = (150, 24, 28)
    y, x = np.mgrid[0:n, 0:n]
    band = (np.abs(y - n / 2) < n * 0.08)
    img[band] = (214, 172, 64)
    cx, cy = n * 0.3, n * 0.5
    star = ((x - cx) ** 2 + (y - cy) ** 2) < (n * 0.14) ** 2
    img[star] = (214, 172, 64)
    return img * (0.85 + 0.15 * noise(n, 6, seed, 3))[..., None]


def clay(n, seed, c0=(120, 58, 34), c1=(196, 116, 72)):
    y = np.arange(n)[:, None].repeat(n, 1)
    v = 0.5 + 0.3 * noise(n, 6, seed, 4) + 0.06 * np.sin(y / n * 2 * np.pi * 24)      # wheel lines round the pot
    return colorize(v, c0, c1)


def burlap(n, seed):
    x = np.arange(n)[None, :].repeat(n, 0); y = np.arange(n)[:, None].repeat(n, 1)
    weave = 0.5 + 0.5 * np.sin(x * np.pi / 3) * np.sin(y * np.pi / 3)
    v = 0.55 + 0.18 * weave + 0.25 * (noise(n, 8, seed, 4) - 0.5)
    return colorize(v, (96, 74, 46), (206, 180, 132))


def straw(n, seed):
    r = np.random.default_rng(seed)
    img = colorize(noise(n, 4, seed, 3), (150, 120, 50), (210, 180, 90))
    for _ in range(2600):                                                  # stalks lying mostly one way
        x, y = r.integers(0, n, 2); L = r.integers(10, 40); dx = r.normal(1, 0.25); dy = r.normal(0, 0.25)
        c = np.array((226, 196, 110)) * r.uniform(0.7, 1.1)
        for t in range(L):
            img[int(y + dy * t) % n, int(x + dx * t) % n] = c
    return img


def bark(n, seed):
    x = np.arange(n)[None, :].repeat(n, 0) / n
    t = noise(n, 4, seed, 4)
    ridge = np.abs(np.sin((x * 9 + t * 1.5) * np.pi)) ** 0.5
    v = 0.25 + 0.55 * ridge + 0.2 * noise(n, 16, seed + 1, 3)
    return colorize(v, (34, 24, 16), (118, 92, 66))


def rings(n, seed):
    y, x = np.mgrid[0:n, 0:n]; d = np.hypot(x - n / 2, y - n / 2) / (n / 2)
    t = noise(n, 4, seed, 3)
    v = 0.55 + 0.25 * np.sin((d * 14 + t * 1.2) * 2 * np.pi) + 0.15 * noise(n, 16, seed + 1, 2)
    img = colorize(v, (150, 108, 66), (222, 184, 130))
    img[d > 0.92] = (70, 48, 30)
    return img


def wicker(n, seed):
    x = np.arange(n)[None, :].repeat(n, 0); y = np.arange(n)[:, None].repeat(n, 1)
    k = 16
    over = ((x // k + y // (k // 2)) % 2 == 0)
    v = np.where(over, 0.5 + 0.4 * np.sin((y % (k // 2)) / (k // 2) * np.pi), 0.4 + 0.35 * np.sin((x % k) / k * np.pi))
    v = v + 0.12 * (noise(n, 8, seed, 3) - 0.5)
    return colorize(v, (86, 58, 28), (204, 160, 96))


def brew(n, seed):
    v = noise(n, 6, seed, 5)
    img = colorize(v, (34, 60, 20), (110, 150, 50))
    bub = noise(n, 24, seed + 1, 2) > 0.72
    img[bub] = img[bub] * 0.6 + np.array((190, 220, 120)) * 0.4
    return img


def rope(n, seed):
    x = np.arange(n)[None, :].repeat(n, 0); y = np.arange(n)[:, None].repeat(n, 1)
    v = 0.5 + 0.4 * np.sin((x + y * 0.6) / n * 2 * np.pi * 24) + 0.15 * (noise(n, 12, seed, 3) - 0.5)
    return colorize(v, (98, 76, 44), (200, 170, 112))



def granite(n, seed):
    v = noise(n, 4, seed, 6, ) * 0.6 + noise(n, 24, seed + 1, 3) * 0.4
    img = colorize(v, (78, 72, 66), (168, 160, 148))
    speck = np.random.default_rng(seed).random((n, n)) > 0.97
    img[speck] *= 0.6
    lichen = noise(n, 6, seed + 2, 4) > 0.66
    img[lichen] = img[lichen] * 0.55 + np.array((118, 128, 70)) * 0.45
    return img


def coals(n, seed):
    v = noise(n, 12, seed, 4)
    img = colorize(v, (14, 12, 12), (60, 52, 48))
    hot = noise(n, 20, seed + 1, 2) > 0.7
    img[hot] = img[hot] * 0.4 + np.array((200, 70, 20)) * 0.6
    return img


def buoypaint(n, seed):
    y = np.arange(n)[:, None].repeat(n, 1)
    img = np.where(((y * 4 // n) % 2 == 0)[..., None], np.array((190, 40, 30), float), np.array((230, 226, 214), float))
    return img * (0.85 + 0.15 * noise(n, 8, seed, 3))[..., None]


TEX = {
    "dx9hull": lambda: planks(N, 8, (34, 22, 14), (112, 74, 42), 11),
    "dx9deck": lambda: planks(N, 6, (92, 66, 40), (190, 150, 104), 12, grain=30),
    "dx9sail": lambda: canvas(N, 13),
    "dx9flag": lambda: flag(256, 14),
    "dx9iron": lambda: iron(256, 15),
    "dx9stone": lambda: stones(N, 16, (70, 66, 60), (170, 162, 148)),
    "dx9marbl": lambda: marble(N, 17),
    "dx9wood": lambda: planks(N, 4, (60, 38, 22), (150, 104, 62), 18, grain=24),
    "dx9clay": lambda: clay(256, 19),
    "dx9clay2": lambda: clay(256, 20, (70, 56, 46), (150, 128, 104)),
    "dx9sack": lambda: burlap(256, 21),
    "dx9straw": lambda: straw(256, 22),
    "dx9bark": lambda: bark(256, 23),
    "dx9rings": lambda: rings(256, 24),
    "dx9wickr": lambda: wicker(256, 25),
    "dx9brew": lambda: brew(128, 26),
    "dx9rope": lambda: rope(128, 27),
    "dx9rock": lambda: granite(N, 28),
    "dx9coals": lambda: coals(128, 29),
    "dx9buoy": lambda: buoypaint(128, 30),
}


def flame(i, w=64, h=128):
    # a torch flame, frame i of 10: a flickering tongue - white-yellow at its root, orange, red at its edges;
    #  returns (rgb, mask) - mask False = see-through (colour 0 in the picture)
    r = np.random.default_rng(100 + i)
    y, x = np.mgrid[0:h, 0:w].astype(float)
    t = 1 - y / h                                                      # 0 bottom .. 1 top
    sway = 4 * np.sin(t * 5 + i * 0.63) * t + 3 * np.sin(t * 11 + i * 1.7) * t * t
    width = (w * 0.30) * np.sin(np.pi * np.clip(t * 1.05, 0, 1)) ** 0.8 * (1 - t) ** 0.35 + 1
    nz = noise(w, 4, 200 + i, 3); nz = np.array(Image.fromarray((nz * 255).astype(np.uint8)).resize((w, h))) / 255.0
    d = np.abs(x - w / 2 - sway) / width + (nz - 0.5) * 0.5 * t
    heat = np.clip(1 - d, 0, 1) * np.clip(1.15 - t * 0.9, 0, 1)
    rgb = np.zeros((h, w, 3))
    rgb[..., 0] = np.clip(140 + 160 * heat, 0, 255); rgb[..., 1] = np.clip(255 * heat ** 1.3 + 30 * heat, 0, 255); rgb[..., 2] = np.clip(255 * heat ** 4, 0, 255)
    mask = (d < 1) & (t > 0.03) & (heat > 0.08)
    return rgb, mask


def bitmap_record(name, rgb, mask=None):
    img = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8))
    w, h = img.size
    if mask is not None:                                                  # colour 0 kept for see-through
        q0 = img.quantize(255, method=Image.MEDIANCUT, dither=Image.NONE)
        idx = np.array(q0).astype(np.uint8) + 1; idx[~mask] = 0
        pal = (b"\0\0\0" + bytes(q0.getpalette()[:765])).ljust(768, b"\0")
        q = Image.fromarray(idx, "P")
    else:
        q = img.quantize(256, method=Image.MEDIANCUT, dither=Image.NONE)
        pal = bytes(q.getpalette()[:768]).ljust(768, b"\0")
    levels = [np.array(q)]
    for k in range(1, 4):                                        # MM6's three smaller copies after the picture
        levels.append(np.array(q.resize((max(1, w >> k), max(1, h >> k)), Image.NEAREST)))
    raw = b"".join(l.astype(np.uint8).tobytes() for l in levels)
    z = zlib.compress(raw, 9)
    lg = lambda v: v.bit_length() - 1
    hdr = name.encode()[:15].ljust(16, b"\0") + struct.pack("<IIHHHHHHHHII", w * h, len(z), w, h, lg(w), lg(h), w - 1, h - 1, 0, 0, len(raw), 0)
    return hdr + z + pal


def write_lod(path, records):
    names = sorted(records, key=lambda s: s.lower())
    head = bytearray(0x100); head[0:4] = b"LOD\0"; head[4:9] = b"MMVI\0"; head[0x10:0x10 + 22] = b"MM6 DX9's own textures"
    count = len(names); base = 0x120
    dirent = bytearray(0x20); dirent[0:8] = b"bitmaps\0"
    entries = bytearray(); data = bytearray(); off = count * 32
    for n in names:
        r = records[n]
        entries += n.encode()[:15].ljust(16, b"\0") + struct.pack("<IIII", off + len(data), len(r), 0, 0)
        data += r
    struct.pack_into("<IIII", dirent, 0x10, base, len(entries) + len(data), 0, count)
    with open(path, "wb") as f:
        f.write(bytes(head) + bytes(dirent) + bytes(entries) + bytes(data))
    print(path, count, "textures", os.path.getsize(path) // 1024, "KB")


if __name__ == "__main__":
    recs = {}; imgs = {}
    for n, fn in TEX.items():
        rgb = fn(); imgs[n] = rgb; recs[n] = bitmap_record(n, rgb)
    for i in range(1, 11):                                                # the torch flames dx9tfl01 - 10 (MM6's torch01 - 10)
        rgb, mask = flame(i); recs["dx9tfl%02d" % i] = bitmap_record("dx9tfl%02d" % i, rgb, mask)
        if i <= 4: imgs["flame%d" % i] = rgb * mask[..., None]
    import ground                                                         # (9.27: HD ground and water under MM6's tile names)
    for n, rgb in ground.make_all().items():
        recs[n] = bitmap_record(n, rgb)
        if "--preview" in sys.argv and len(imgs) < 12: imgs[n] = rgb
    write_lod(os.path.join(OUT, "mm6dx9.bitmaps.lod"), recs)
    if "--preview" in sys.argv:
        sheet = Image.new("RGB", (256 * 4, 256 * 3))
        for i, (n, rgb) in enumerate(imgs.items()):
            sheet.paste(Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)).resize((256, 256)), ((i % 4) * 256, (i // 4) * 256))
        sheet.save(sys.argv[sys.argv.index("--preview") + 1])
