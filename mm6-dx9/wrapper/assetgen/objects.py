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

TEX = '{CEDFNCDK = {128, 128}, WOOD012 = {128, 128}, Bemdk1 = {128, 128}, Cedsqrdk = {128, 128}}'

def write(name, models):
    with open(os.path.join(OUT, "MM6DX9_%s3DData.lua" % name), "w") as f:
        f.write("-- MM6 DX9's own model (assetgen/objects.py) - free to share\nreturn {\n textures = %s,\n models = {\n%s\n }\n}\n" % (TEX, ",\n".join(m.lua() for m in models)))
    print(name, sum(len(m.f) for m in models), "faces")

b = Model(); cask(b, 84, 31, 25, 18, 8, "CEDFNCDK", "WOOD012", "Bemdk1")
write("Barrel", [b])
k = Model()
cask(k, 70, 26, 21, 16, 8, "CEDFNCDK", "WOOD012", "Bemdk1", axis="x", base=(0, 0, 42))
for x in (-22, 22):                                                    # the trestle under it
    box(k, x - 4, -24, 0, x + 4, -16, 30, "Cedsqrdk"); box(k, x - 4, 16, 0, x + 4, 24, 30, "Cedsqrdk")
    box(k, x - 4, -24, 14, x + 4, 24, 20, "Cedsqrdk")
write("Keg", [k])
