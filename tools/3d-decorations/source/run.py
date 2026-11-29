import sys, math, struct, zlib, numpy as np
sys.path.insert(0, '.')
from gen import *
from PIL import Image
KINDS = [('d9bucket', 'bucket', 'D9BUCKET'), ('d9column', 'collumn01', 'D9COLUMN'), ('d9pot1', 'potery1', 'D9POT1'),
         ('d9pot2', 'potery2', 'D9POT2'), ('d9basket', 'basket1', 'D9BASKET'), ('d9tcurn', 'tcurn', 'D9TCURN'),
         ('d9urn', 'urn', 'D9URN'), ('d9urn2', 'urn2', 'D9URN2'), ('d9goblet', 'goblet', 'D9GOBLET'),
         ('d9bowl', 'foodbowl', 'D9BOWL'), ('d9stump', 'cstump3a', 'D9STUMP'), ('d9bag1', 'bag01', 'D9BAG1'), ('d9bag2', 'bag02', 'D9BAG2')]
models = []; recs = {}
for key, dec, tex in KINDS:
    m, r = build(key, dec, tex)
    models.append(m); recs.update(r)
    print('%-9s %-10s H=%5.1f rings=%d N=%d facets=%d tex=%s' % (key, dec, m['H'], len(m['rings']), m['N'], len(m['facets']), m['textures']))
import pickle; pickle.dump((models, recs), open('deco.pkl', 'wb'))
# the mod's files, ready to copy into the game folder: out/Data and out/Scripts/Modules
import os, shutil
os.makedirs('out/Data', exist_ok=True); os.makedirs('out/Scripts/Modules', exist_ok=True)
for m, (key, dec, tex) in zip(models, KINDS):
    name = key[2:]
    open('out/Scripts/Modules/MM6DX9_3D_%s.lua' % name, 'w', newline='\r\n').write(lua_data(m, 'D9%s3D' % name.capitalize()))
kinds = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Scripts', 'Modules', 'MM6DX9_3D_Kinds.lua')
shutil.copy(kinds, 'out/Scripts/Modules/')
write_lod('out/Data/zz_MM6DX9-3D.bitmaps.lod', recs)
print('written: out/Data/zz_MM6DX9-3D.bitmaps.lod and out/Scripts/Modules/*.lua')
