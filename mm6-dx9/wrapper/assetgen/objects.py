#!/usr/bin/env python3
# MM6 DX9 - its own 3D objects (made here, from nothing but geometry; textured with MM6's own pictures by name):
# barrels and kegs standing in for MM6's flat barrel / keg pictures. Written as data tables MM6 DX9 reads
# (MM6_DX9_Data\Objects\MM6DX9_<Kind>3DData.lua):  return { textures = {NAME = {w, h}}, models = { {verts = {x,y,z,...},
# facets = { {v = {1,2,3,...}, bmp = "NAME"}, ... }}}}   - x forward, y left, z up; z = 0 the ground under the object.
import math, os, sys
OUT = sys.argv[1] if len(sys.argv) > 1 else "Objects"
os.makedirs(OUT, exist_ok=True)

class Model:
    def __init__(self): self.v = []; self.f = []
    def vert(self, x, y, z): self.v.append((x, y, z)); return len(self.v)
    def face(self, ids, bmp, **kw): self.f.append((ids, bmp, kw))
    def lua(self):
        vs = ",".join("%g,%g,%g" % (round(x, 2), round(y, 2), round(z, 2)) for x, y, z in self.v)
        fs = []
        for ids, bmp, kw in self.f:
            extra = "".join(", %s = %s" % (k, "true" if v is True else v) for k, v in kw.items())
            fs.append('{v = {%s}, bmp = "%s"%s}' % (",".join(map(str, ids)), bmp, extra))
        return "{verts = {%s},\n facets = {%s}}" % (vs, ",\n  ".join(fs))

def cask(m, length, rmid, rend, seg, rings, side, hoop, lid, axis="z", base=(0, 0, 0)):
    # a cask: staves bulging in the middle, two iron hoops near each end, flat lids
    def P(t, a, r):
        h = t * length
        c, s = math.cos(a) * r, math.sin(a) * r
        if axis == "z": return (base[0] + c, base[1] + s, base[2] + h)
        return (base[0] + h - length / 2, base[1] + c, base[2] + s)     # lying along x
    ring_ids = []
    for j in range(rings + 1):
        t = j / rings
        r = rend + (rmid - rend) * math.sin(math.pi * t)
        ring_ids.append([m.vert(*P(t, 2 * math.pi * i / seg, r)) for i in range(seg)])
    hoopRows = {1, rings - 2} if rings >= 6 else set()
    for j in range(rings):
        for i in range(seg):
            a, b = ring_ids[j][i], ring_ids[j][(i + 1) % seg]
            c, d = ring_ids[j + 1][(i + 1) % seg], ring_ids[j + 1][i]
            m.face([a, b, c, d], hoop if j in hoopRows else side)
    m.face(list(reversed(ring_ids[0])), lid, center=True)
    m.face(ring_ids[-1], lid, center=True)

def box(m, x0, y0, z0, x1, y1, z1, bmp):
    c = [m.vert(x, y, z) for z in (z0, z1) for y in (y0, y1) for x in (x0, x1)]
    for q in ((0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)):
        m.face([c[i] for i in q], bmp)

def ring(m, cx, cy, z, rx, ry, seg, a0=0.0):
    return [m.vert(cx + math.cos(a0 + 2 * math.pi * i / seg) * rx, cy + math.sin(a0 + 2 * math.pi * i / seg) * ry, z) for i in range(seg)]

def loft(m, rings_, bmp, cap0=None, cap1=None):
    # rings of the same size joined in order (a tube / a turned shape); caps: a texture for each closed end
    for a, b in zip(rings_, rings_[1:]):
        n = len(a)
        for i in range(n):
            m.face([a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]], bmp)
    if cap0: m.face(list(reversed(rings_[0])), cap0, center=True)
    if cap1: m.face(rings_[-1], cap1, center=True)

def turned(m, cx, cy, profile, seg, bmp, cap0=None, cap1=None):
    # a shape turned on a lathe: profile = [(radius, z), ...] from the bottom up
    loft(m, [ring(m, cx, cy, z, r, r, seg) for r, z in profile], bmp, cap0, cap1)

def rod(m, a, b, r, bmp, seg=6):
    # a round rod (mast, leg, rope) from point a to point b; r = radius or (radius at a, radius at b)
    r0, r1 = (r, r) if isinstance(r, (int, float)) else r
    d = [b[i] - a[i] for i in range(3)]; L = math.sqrt(sum(c * c for c in d)) or 1; d = [c / L for c in d]
    up = (0, 0, 1) if abs(d[2]) < 0.9 else (1, 0, 0)
    u = [d[1] * up[2] - d[2] * up[1], d[2] * up[0] - d[0] * up[2], d[0] * up[1] - d[1] * up[0]]; ul = math.sqrt(sum(c * c for c in u)); u = [c / ul for c in u]
    v = [d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0]]
    rings_ = []
    for p, rr in ((a, r0), (b, r1)):
        rings_.append([m.vert(*[p[k] + (math.cos(2 * math.pi * i / seg) * u[k] + math.sin(2 * math.pi * i / seg) * v[k]) * rr for k in range(3)]) for i in range(seg)])
    loft(m, rings_, bmp, bmp, bmp)

def ship():
    m = Model()
    L = 2300.0; ST = 15
    def beam(t): return 300 * math.sin(math.pi * (0.08 + 0.84 * t)) ** 0.7       # half width, t 0 stern .. 1 bow
    def deck(t): return 230 + 150 * (abs(t - 0.45) / 0.55) ** 2                   # the sheer: rising to bow and stern
    def keel(t): return 170 * math.sin(math.pi * (0.03 + 0.94 * t)) ** 0.5
    secs = []
    for j in range(ST + 1):
        t = j / ST; x = -L / 2 + L * t; b = max(beam(t), 18); h = deck(t); k = keel(t)
        prof = [(0.0, -k), (0.45 * b, -0.85 * k), (0.85 * b, -0.45 * k), (b, 0.15 * h), (0.96 * b, 0.75 * h), (0.92 * b, h)]
        secs.append(([m.vert(x, y, z) for y, z in prof], [m.vert(x, -y, z) for y, z in prof], h, b, x))
    for (l0, r0, _, _, _), (l1, r1, _, _, _) in zip(secs, secs[1:]):
        for side, (a, b) in ((0, (l0, l1)), (1, (r0, r1))):
            for i in range(len(a) - 1):
                q = [a[i], b[i], b[i + 1], a[i + 1]]
                m.face(q if side else list(reversed(q)), "dx9hull")
    l, r, h, b, x = secs[0]; m.face(list(reversed(l)) + r[1:], "dx9hull", center=True)            # the transom
    for (l0, r0, h0, b0, x0), (l1, r1, h1, b1, x1) in zip(secs, secs[1:]):                       # the deck under the rail
        m.face([m.vert(x0, 0.9 * b0, h0 - 40), m.vert(x1, 0.9 * b1, h1 - 40), m.vert(x1, -0.9 * b1, h1 - 40), m.vert(x0, -0.9 * b0, h0 - 40)], "dx9deck")
    def house(x0, x1, w, z0, z1, wall, top):
        c = [m.vert(x, y, z) for z in (z0, z1) for y in (-w, w) for x in (x0, x1)]
        for q in ((4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)):
            m.face([c[i] for i in q], top if q == (4, 5, 7, 6) else wall)
    house(-L / 2 + 20, -L / 2 + 520, 250, deck(0.1) - 60, deck(0.1) + 190, "dx9hull", "dx9deck")    # the stern castle
    house(-L / 2 + 520, -L / 2 + 700, 230, deck(0.25) - 60, deck(0.25) + 70, "dx9wood", "dx9deck")  # its cabin
    house(L / 2 - 560, L / 2 - 200, 200, deck(0.85) - 60, deck(0.85) + 110, "dx9hull", "dx9deck")   # the forecastle
    for mx, top, s in ((-L / 2 + 760, 1250, 0.8), (-40, 1560, 1.0), (L / 2 - 720, 1360, 0.9)):     # mizzen, main, fore
        base = deck(0.5) - 40
        rod(m, (mx, 0, base), (mx, 0, base + top), (22 * s, 12 * s), "dx9wood", 8)
        for zf, span, hgt in ((0.42, 420, 0.30), (0.78, 300, 0.22)):
            yz = base + top * zf
            rod(m, (mx + 10, -span * s, yz), (mx + 10, span * s, yz), 7, "dx9wood", 6)                 # the yard
            rows, cols = 4, 6; grid = []
            for rr in range(rows + 1):                                                                # the sail, full of wind
                row = []
                for cc in range(cols + 1):
                    u = cc / cols; v = rr / rows
                    belly = math.sin(math.pi * u) * math.sin(math.pi * (0.15 + 0.85 * v)) * 70 * s
                    row.append(m.vert(mx + 18 + belly, (-span + 2 * span * u) * s * (1 - 0.08 * v), yz - v * top * hgt))
                grid.append(row)
            for rr in range(rows):
                for cc in range(cols):
                    m.face([grid[rr][cc], grid[rr][cc + 1], grid[rr + 1][cc + 1], grid[rr + 1][cc]], "dx9sail")
        fz = base + top
        m.face([m.vert(mx, 0, fz + 20), m.vert(mx - 180 * s, 0, fz + 10), m.vert(mx - 180 * s, 0, fz - 70), m.vert(mx, 0, fz - 60)], "dx9flag", center=True)
        for side in (-1, 1):                                                                          # the shrouds
            for k in range(3):
                rod(m, (mx - 60 + k * 60, side * 0.95 * beam(0.5), deck(0.5)), (mx, 0, base + top * 0.8), 2.5, "dx9wood", 4)
    rod(m, (L / 2 - 120, 0, deck(1) - 30), (L / 2 + 520, 0, deck(1) + 260), (18, 8), "dx9wood", 8)   # the bowsprit
    rod(m, (L / 2 + 480, 0, deck(1) + 240), (L / 2 - 720, 0, deck(0.5) + 1300), 2.5, "dx9wood", 4)  #   and its stay
    return m

def cookfire():
    m = Model()
    for i in range(12):                                          # a ring of fieldstones round the fire
        a = 2 * math.pi * i / 12; r = 66
        turned(m, math.cos(a) * r, math.sin(a) * r, [(10, 0), (17, 7), (14, 16), (5, 21)], 7, "dx9stone", None, "dx9stone")
    for i in range(3):                                           # the tripod
        a = 2 * math.pi * i / 3 + 0.4
        rod(m, (math.cos(a) * 88, math.sin(a) * 88, 0), (0, 0, 205), (5, 3.5), "dx9wood", 6)
    rod(m, (0, 0, 200), (0, 0, 132), 1.4, "dx9iron", 4)          # the chain and the kettle on it
    turned(m, 0, 0, [(10, 62), (26, 68), (34, 86), (33, 108), (28, 122), (30, 126)], 14, "dx9iron", "dx9iron")
    rod(m, (-30, 0, 126), (0, 0, 134), 1.6, "dx9iron", 4); rod(m, (30, 0, 126), (0, 0, 134), 1.6, "dx9iron", 4)
    return m

def fountain():
    m = Model()
    turned(m, 0, 0, [(78, 0), (78, 26), (62, 34), (58, 40)], 16, "dx9marbl", None, "dx9marbl")          # the plinth
    turned(m, 0, 0, [(24, 40), (20, 70), (18, 112), (26, 124)], 12, "dx9marbl")                          # the shaft
    turned(m, 0, 0, [(26, 124), (66, 134), (94, 146), (98, 156)], 18, "dx9marbl")                       # the lower bowl
    m.face(ring(m, 0, 0, 150, 90, 90, 18), "WtrTyl", center=True)                                        #   its water
    turned(m, 0, 0, [(14, 150), (12, 200), (18, 206)], 10, "dx9marbl")
    turned(m, 0, 0, [(18, 206), (40, 214), (52, 224), (54, 230)], 14, "dx9marbl")                       # the upper bowl
    m.face(ring(m, 0, 0, 226, 50, 50, 14), "WtrTyl", center=True)
    turned(m, 0, 0, [(10, 226), (12, 238), (16, 250), (10, 262), (2, 268)], 10, "dx9marbl")             # the finial
    for i in range(8):                                                                                  # streams falling from the bowl's lips
        a = 2 * math.pi * i / 8 + math.pi / 8; c, sn = math.cos(a), math.sin(a)
        rod(m, (c * 99, sn * 99, 152), (c * 106, sn * 106, 120), (5, 6), "WtrTyl", 6)
        rod(m, (c * 106, sn * 106, 120), (c * 110, sn * 110, 38), (6, 8), "WtrTyl", 6)
    return m

def torch(arm):
    # a wall torch: an iron plate on the wall (arm units behind the torch), a bracket out to a ring holding the torch,
    #  its handle of wood and a pitch-soaked wrap at the top (the flame: MM6 DX9's own flame pictures dx9tfl01 - 10)
    m = Model(); a = max(arm, 10)
    box(m, -a - 1, -8, 22, -a + 3, 8, 62, "dx9iron")                                 # the wall plate
    rod(m, (-a + 3, 0, 44), (0, 0, 44), 2.6, "dx9iron", 6)                            # the arm
    rod(m, (-a + 3, 0, 26), (-a * 0.35, 0, 43), 2.2, "dx9iron", 6)                    # its brace
    turned(m, 0, 0, [(7.5, 38), (8.5, 42), (8.5, 47), (7.5, 50)], 10, "dx9iron")         # the ring
    rod(m, (1.5, 0, 12), (-1.0, 0, 64), (3.2, 4.8), "dx9wood", 8)                     # the handle, leaning out a little
    turned(m, -1.2, 0, [(4.6, 58), (6.4, 61), (6.8, 68), (5.6, 72), (3.5, 74)], 8, "dx9iron", None, "dx9iron")   # the wrap
    return m

# ---- 9.28: MM6's small props (sizes from their pictures: about 0.8 of a picture's pixels in game units) ----------

def torus(m, cx, cy, z, R, r, seg, side, bmp):
    rings_ = []
    for i in range(seg + 1):
        a = 2 * math.pi * i / seg; c, s_ = math.cos(a), math.sin(a)
        rings_.append([m.vert(cx + c * (R + r * math.cos(2 * math.pi * j / side)), cy + s_ * (R + r * math.cos(2 * math.pi * j / side)), z + r * math.sin(2 * math.pi * j / side)) for j in range(side)])
    loft(m, rings_, bmp)

def bucket():
    m = Model()
    turned(m, 0, 0, [(21, 0), (22, 4), (25, 40), (26, 46)], 16, "dx9wood", "dx9wood")
    turned(m, 0, 0, [(21.6, 6), (22.4, 9)], 16, "dx9iron"); turned(m, 0, 0, [(24.6, 34), (25.4, 37)], 16, "dx9iron")
    turned(m, 0, 0, [(26, 46), (23.5, 46), (22.5, 10)], 16, "dx9wood")                 # the inside of the rim
    m.face(ring(m, 0, 0, 38, 24.2, 24.2, 16), "WtrTyl", center=True)                    # water in it
    pts = [(-27, 0, 42)] + [(-27 * math.cos(t), 0, 42 + 22 * math.sin(t)) for t in [i * math.pi / 8 for i in range(1, 8)]] + [(27, 0, 42)]
    for a, b in zip(pts, pts[1:]): rod(m, a, b, 1.2, "dx9iron", 4)                      # the handle
    return m

def sack(h, r, seed=0, tie=True):
    m = Model(); prof = [(r * 0.7, 0), (r * 0.98, h * 0.08), (r * 1.06, h * 0.3), (r, h * 0.55), (r * 0.78, h * 0.75), (r * 0.42, h * 0.86)]
    rs = []
    for k, (rr, z) in enumerate(prof):                                                  # lumpy - a little squashed and dented
        rs.append([m.vert(math.cos(2 * math.pi * i / 14) * rr * (1 + 0.07 * math.sin(3 * i + k + seed)) * 1.08,
                          math.sin(2 * math.pi * i / 14) * rr * (1 + 0.07 * math.cos(2 * i + k * 2 + seed)) * 0.94, z) for i in range(14)])
    loft(m, rs, "dx9sack", "dx9sack")
    if tie:
        turned(m, 0, 0, [(r * 0.42, h * 0.86), (r * 0.2, h * 0.9), (r * 0.22, h * 0.94)], 10, "dx9sack")
        turned(m, 0, 0, [(r * 0.24, h * 0.885), (r * 0.25, h * 0.91)], 10, "dx9rope")
        turned(m, 0, 0, [(r * 0.22, h * 0.94), (r * 0.42, h), (r * 0.1, h * 1.03)], 10, "dx9sack", None, "dx9sack")
    else:
        m.face(rs[-1], "dx9sack", center=True)
    return m

def cauldron():
    m = Model()
    for i in range(3):
        a = 2 * math.pi * i / 3; rod(m, (math.cos(a) * 26, math.sin(a) * 26, 18), (math.cos(a) * 32, math.sin(a) * 32, 0), (4, 3), "dx9iron", 5)
    turned(m, 0, 0, [(6, 10), (26, 14), (38, 30), (40, 46), (36, 60), (38, 64)], 18, "dx9iron", "dx9iron")
    turned(m, 0, 0, [(38, 64), (34, 64), (33, 58)], 18, "dx9iron")
    m.face(ring(m, 0, 0, 58, 33.5, 33.5, 18), "dx9brew", center=True)
    torus(m, 41, 0, 58, 6, 1.5, 8, 5, "dx9iron"); torus(m, -41, 0, 58, 6, 1.5, 8, 5, "dx9iron")
    return m

def urn(h, r, neck, bmp):
    m = Model()
    turned(m, 0, 0, [(r * 0.55, 0), (r * 0.8, h * 0.08), (r, h * 0.35), (r * 0.95, h * 0.55), (r * 0.55, h * 0.78),
                     (neck, h * 0.86), (neck * 1.35, h * 0.97), (neck * 1.25, h)], 16, bmp, bmp)
    m.face(ring(m, 0, 0, h * 0.9, neck * 0.9, neck * 0.9, 16), "dx9iron", center=True)   # dark inside the mouth
    return m

def pottery(seed):
    m = Model(); r = [(0, 0, 1.0), (30, 14, 0.75), (-6, -28, 0.6)] if seed == 1 else [(0, 0, 0.9), (-26, 18, 0.8), (22, -20, 0.55)]
    for x, y, k in r:
        h = 58 * k; rr = 22 * k
        turned(m, x, y, [(rr * 0.6, 0), (rr, h * 0.4), (rr * 0.8, h * 0.72), (rr * 0.45, h * 0.86), (rr * 0.6, h)], 14, "dx9clay", "dx9clay")
        m.face(ring(m, x, y, h * 0.92, rr * 0.4, rr * 0.4, 14), "dx9iron", center=True)
    return m

def basket():
    m = Model()
    turned(m, 0, 0, [(24, 0), (28, 4), (34, 40), (35, 46)], 18, "dx9wickr", "dx9wickr")
    turned(m, 0, 0, [(35, 46), (32, 46), (31, 12)], 18, "dx9wickr")
    torus(m, 0, 0, 46, 34, 2.4, 18, 5, "dx9wickr")
    for x, y in [(-12, -8), (10, 6), (-2, 14), (14, -12), (0, -4), (-16, 10)]:          # apples
        turned(m, x, y, [(1, 30), (6, 33), (7.5, 38), (6, 43), (2, 45)], 8, "dx9clay", None, "dx9clay")
    pts = [(-34 * math.cos(t), 0, 46 + 40 * math.sin(t)) for t in [i * math.pi / 10 for i in range(11)]]
    for a, b in zip(pts, pts[1:]): rod(m, a, b, 2.6, "dx9wickr", 5)
    return m

def haybales():
    m = Model()
    for x0, y0, z0 in [(-80, -30, 0), (2, -30, 0), (-40, -30, 56)]:                       # three bales stacked, a fourth beside
        box(m, x0, y0, z0, x0 + 78, y0 + 50, z0 + 54, "dx9straw")
        for bx in (x0 + 18, x0 + 58): box(m, bx, y0 - 0.6, z0 - 0.4, bx + 3, y0 + 50.6, z0 + 54.4, "dx9rope")
    box(m, -60, 24, 0, -2, 70, 50, "dx9straw")
    return m

def stump(h, r, roots):
    m = Model()
    turned(m, 0, 0, [(r * 1.25, 0), (r * 1.05, h * 0.15), (r, h * 0.5), (r * 0.96, h)], 14, "dx9bark")
    m.face(ring(m, 0, 0, h, r * 0.96, r * 0.96, 14), "dx9rings", center=True)
    for i in range(roots):
        a = 2 * math.pi * i / roots + 0.3
        rod(m, (math.cos(a) * r * 0.9, math.sin(a) * r * 0.9, h * 0.22), (math.cos(a) * r * 1.55, math.sin(a) * r * 1.55, -3), (r * 0.36, r * 0.16), "dx9bark", 6)
    return m

def foodbowl():
    m = Model()
    turned(m, 0, 0, [(12, 0), (18, 4), (22, 14), (23, 18)], 16, "dx9wood", "dx9wood")
    turned(m, 0, 0, [(23, 18), (20.5, 18), (19, 14)], 16, "dx9wood")
    turned(m, 0, 0, [(19.5, 13), (14, 17), (6, 19.5), (1, 20)], 12, "dx9clay")              # stew
    return m

def goblet():
    m = Model()
    turned(m, 0, 0, [(10, 0), (9, 1.5), (2.4, 4), (2, 14), (4, 17), (9, 22), (11, 29), (11.5, 30)], 14, "dx9iron", "dx9iron")
    m.face(ring(m, 0, 0, 27, 10, 10, 14), "dx9clay", center=True)
    return m

def ropecoil():
    m = Model()
    for k, (R, z) in enumerate([(26, 3), (20, 3), (14, 3), (23, 8.5), (17, 8.5)]): torus(m, 0, 0, z, R, 3, 20, 6, "dx9rope")
    return m

# ---- 9.29: boulders and more props ---------------------------------------------------------------------------------

def boulder(w, h, seed, depth=0.8, bury=8):
    import random
    rnd = random.Random(seed); m = Model()
    ph = [rnd.uniform(0, 6.3) for _ in range(9)]; fr = [rnd.randint(1, 4) for _ in range(9)]
    def bump(a, b):
        return 1 + sum(0.17 / (1 + k * 0.5) * math.sin(fr[k] * a + ph[k]) * math.cos(fr[(k + 3) % 9] * b + ph[(k + 5) % 9]) for k in range(9))
    rows = 6; seg = 11; rx, ry, rz = w / 2, w / 2 * depth, h + bury
    rs = []
    for j in range(rows + 1):
        b = -0.15 + 1.4 * j / rows                                       # from just under the ground up to the shoulder
        row = []
        for i in range(seg):
            a = 2 * math.pi * (i + 0.3 * rnd.random()) / seg; k = bump(a, b)
            top = 1.0
            row.append(m.vert(math.cos(a) * math.cos(b) * rx * k, math.sin(a) * math.cos(b) * ry * k, max(-bury, math.sin(b) * rz * k * top - bury)))
        rs.append(row)
    loft(m, rs, "dx9rock", "dx9rock", "dx9rock")
    return m

def column():
    m = Model()
    box(m, -26, -26, 0, 26, 26, 12, "dx9marbl")
    turned(m, 0, 0, [(24, 12), (22, 18), (19, 22)], 16, "dx9marbl")
    rs = []                                                              # the shaft, fluted
    for z in (22, 120, 176):
        rr = 18 if z < 120 else 16.5
        rs.append([m.vert(math.cos(2 * math.pi * i / 32) * rr * (0.93 if i % 2 else 1), math.sin(2 * math.pi * i / 32) * rr * (0.93 if i % 2 else 1), z) for i in range(32)])
    loft(m, rs, "dx9marbl")
    turned(m, 0, 0, [(16.5, 176), (19, 182), (24, 190), (27, 194)], 16, "dx9marbl")       # the capital
    box(m, -30, -30, 194, 30, 30, 202, "dx9marbl")
    return m

def brazier():
    m = Model()
    for i in range(3):
        a = 2 * math.pi * i / 3
        rod(m, (math.cos(a) * 16, math.sin(a) * 16, 0), (math.cos(a) * 7, math.sin(a) * 7, 70), (2.6, 2), "dx9iron", 5)
    turned(m, 0, 0, [(6, 66), (8, 72), (6, 78)], 10, "dx9iron")
    rod(m, (0, 0, 78), (0, 0, 92), 4, "dx9iron", 8)
    turned(m, 0, 0, [(6, 92), (20, 96), (28, 108), (30, 114)], 14, "dx9iron", "dx9iron")
    turned(m, 0, 0, [(30, 114), (27, 114), (25, 104)], 14, "dx9iron")
    turned(m, 0, 0, [(26, 104), (16, 109), (4, 112)], 12, "dx9coals", None, "dx9coals")
    return m

def cage():
    m = Model(); R = 52; H = 190
    turned(m, 0, 0, [(R + 4, 0), (R + 4, 8)], 14, "dx9iron", "dx9iron", "dx9iron")
    turned(m, 0, 0, [(R + 3, H - 6), (R + 3, H)], 14, "dx9iron", None, None)
    turned(m, 0, 0, [(R + 3, H), (R * 0.5, H + 26), (5, H + 34)], 14, "dx9iron", None, "dx9iron")
    for i in range(14):
        a = 2 * math.pi * i / 14; rod(m, (math.cos(a) * R, math.sin(a) * R, 8), (math.cos(a) * R, math.sin(a) * R, H - 6), 1.8, "dx9iron", 4)
    torus(m, 0, 0, H / 2, R, 2, 14, 4, "dx9iron")
    torus(m, 0, 0, H + 40, 9, 2.2, 10, 4, "dx9iron")
    return m

def swordstone(sword=True):
    m = boulder(100, 64, 77, 0.75, 6)
    if sword:
        rod(m, (0, 0, 40), (0, 0, 104), (4.5, 3.2), "dx9iron", 4)                  # the blade, sunk in the stone
        box(m, -2.5, -18, 104, 2.5, 18, 110, "dx9iron")                             # the guard
        rod(m, (0, 0, 110), (0, 0, 132), 2.6, "dx9wood", 6)                         # the grip
        turned(m, 0, 0, [(2, 131), (5, 134), (4.5, 139), (1, 141)], 8, "dx9iron", None, "dx9iron")
    return m

def buoy():
    m = Model()
    turned(m, 0, 0, [(4, -30), (20, -18), (24, 0), (22, 14), (14, 40), (6, 56), (2, 62)], 12, "dx9buoy", "dx9buoy", "dx9buoy")
    rod(m, (0, 0, 60), (0, 0, 76), 1.6, "dx9iron", 4)
    turned(m, 0, 0, [(1, 74), (5, 76), (6, 80), (1, 84)], 8, "dx9iron")
    return m

TEX = ('{CEDFNCDK = {128, 128}, WOOD012 = {128, 128}, Bemdk1 = {128, 128}, Cedsqrdk = {128, 128}, dx9hull = {256, 256}, dx9deck = {256, 256}, '
       'dx9sail = {256, 256}, dx9flag = {180, 90}, dx9iron = {64, 64}, dx9stone = {96, 96}, dx9marbl = {128, 128}, dx9wood = {128, 128}, WtrTyl = {128, 128}, '
       'dx9clay = {128, 128}, dx9clay2 = {128, 128}, dx9sack = {128, 128}, dx9straw = {128, 128}, dx9bark = {128, 128}, dx9rings = {64, 64}, '
       'dx9wickr = {96, 96}, dx9brew = {64, 64}, dx9rope = {64, 64}, dx9rock = {256, 256}, dx9coals = {64, 64}, dx9buoy = {64, 64}}')

def write(name, models, extra=""):
    with open(os.path.join(OUT, "MM6DX9_%s3DData.lua" % name), "w") as f:
        f.write("-- MM6 DX9's own model (assetgen/objects.py) - free to share\nreturn {\n textures = %s,%s\n models = {\n%s\n }\n}\n" % (TEX, extra, ",\n".join(m.lua() for m in models)))
    print(name, sum(len(m.f) for m in models), "faces")

if __name__ == "__main__":
    b = Model(); cask(b, 116, 45, 37, 20, 8, "CEDFNCDK", "dx9iron", "Bemdk1")          # MM6's big barrel: 89 wide, 117 high
    write("Barrel", [b])
    k = Model(); cask(k, 86, 32, 26, 16, 8, "CEDFNCDK", "dx9iron", "Bemdk1")           # the keg (MM6's small barrel): 65 x 89
    rod(k, (30, 0, 22), (44, 0, 22), 3.5, "dx9iron", 6)                                 #   its tap
    write("Keg", [k])
    write("Ship", [ship()])
    write("CookFire", [cookfire()], '\n flameFrames = {from = "ckfyr", to = "cmpfyr", count = 6, scale = 0.8},')
    write("Fountain", [fountain()], '\n flow = {bmps = {WtrTyl = true}, speed = 40},')
    arms = ",\n".join("   [%d] = {%s}" % (arm, torch(arm).lua()) for arm in [0] + list(range(10, 42, 2)))
    with open(os.path.join(OUT, "MM6DX9_Torch3DData.lua"), "w") as f:
        f.write("-- MM6 DX9's own model (assetgen/objects.py) - free to share\nreturn {\n textures = %s,\n flameFrames = {from = \"torch\", to = \"dx9tfl\", count = 11, scale = 1},\n lods = {full = {arms = {\n%s\n }}}\n}\n" % (TEX, arms))
    print("Torch", 17, "arms")
    for name, mk in [("Bucket", bucket), ("FlourSack", lambda: sack(66, 34, 1)), ("Bag01", lambda: sack(74, 26, 2)), ("Bag02", lambda: sack(62, 32, 3, False)),
                     ("Cauldron", cauldron), ("Urn", lambda: urn(63, 18, 7, "dx9clay")), ("Urn2", lambda: urn(61, 19, 8, "dx9clay2")),
                     ("TcUrn", lambda: urn(51, 13, 5, "dx9marbl")), ("Pottery1", lambda: pottery(1)), ("Pottery2", lambda: pottery(2)),
                     ("Basket", basket), ("HayBales", haybales), ("Stump3", lambda: stump(62, 24, 5)), ("Stump5", lambda: stump(36, 34, 6)),
                     ("FoodBowl", foodbowl), ("Goblet", goblet), ("RopeCoil", ropecoil)]:
        write(name, [mk()])
    write("Rock01", [boulder(123*0.8, 99*0.8, 101, 0.75)])
    write("Rock02", [boulder(175*0.8, 116*0.8, 102, 0.80)])
    write("Rock03", [boulder(162*0.8, 53*0.8, 103, 0.85)])
    write("Rock04", [boulder(169*0.8, 111*0.8, 104, 0.90)])
    write("Rock05", [boulder(209*0.8, 107*0.8, 105, 0.70)])
    write("Rock06", [boulder(128*0.8, 92*0.8, 106, 0.75)])
    write("Rock07", [boulder(156*0.8, 113*0.8, 107, 0.80)])
    write("Rock08", [boulder(128*0.8, 85*0.8, 108, 0.85)])
    write("Rock09", [boulder(126*0.8, 63*0.8, 109, 0.90)])
    write("Rock10", [boulder(126*0.8, 89*0.8, 110, 0.70)])
    write("Rock11", [boulder(111*0.8, 56*0.8, 111, 0.75)])
    write("Rock12", [boulder(111*0.8, 87*0.8, 112, 0.80)])
    write("Rock13", [boulder(124*0.8, 52*0.8, 113, 0.85)])
    write("Rock14", [boulder(140*0.8, 107*0.8, 114, 0.90)])
    write("SeaRockA", [boulder(128 * 0.8, 67 * 0.8, 131, 0.8, 30)]); write("SeaRockB", [boulder(128 * 0.8, 89 * 0.8, 132, 0.8, 30)])
    write("Column", [column()]); write("Brazier", [brazier()]); write("Cage", [cage()])
    write("SwordStone", [swordstone(True)]); write("SwordStoneX", [swordstone(False)]); write("Buoy", [buoy()])
