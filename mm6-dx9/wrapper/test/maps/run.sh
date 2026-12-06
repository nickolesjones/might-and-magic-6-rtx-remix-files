#!/bin/sh
# 8.56: runs maps_test on all of MM6's outdoor maps (Linux, g++, python3).
#   run.sh <MM6 folder>   the maps come from Data/Games.lod (Data/00 patch.games.lod over it), the 3D objects' data from
#                         MM6_DX9_Assets/Objects (else Scripts/Modules). Nothing is written outside test/maps/work.
set -e
cd "$(dirname "$0")"
GAME="$1"; [ -n "$GAME" ] || { echo "usage: run.sh <MM6 folder>"; exit 2; }
rm -rf work && mkdir -p work/maps work/game
python3 - "$GAME" <<'PY'
import sys, os, glob, shutil
sys.path.insert(0, '.'); import lod
game = sys.argv[1]
src = open('../../src/gpuworld.cpp', encoding='latin-1').read().split('\n')
a = next(i for i, l in enumerate(src) if l.strip() == 'namespace o3 {')
b = next(i for i, l in enumerate(src) if l.startswith('// the SFT frame of a group'))
open('work/o3_region.inc', 'w').write('\n'.join(src[a:b]) + '\n')
def find(d, *parts):          # (the game's folders and files, whatever their case)
    for p in parts:
        m = [q for q in glob.glob(os.path.join(d, '*')) if os.path.basename(q).lower() == p.lower()]
        if not m: return None
        d = m[0]
    return d
games = find(game, 'data', 'games.lod'); patch = find(game, 'data', '00 patch.games.lod')
if not games: sys.exit('no Data/Games.lod in ' + game)
e = lod.entries(games); pt = lod.entries(patch) if patch else {}
for k in sorted(x for x in e if x.endswith('.odm')):
    open('work/maps/' + k, 'wb').write(lod.odm(pt.get(k, e[k])))
objs = find(game, 'MM6_DX9_Assets', 'Objects') or find(game, 'Scripts', 'Modules')
n = 0
for f in glob.glob(os.path.join(objs or '.', 'MM6GE_36_*3DData.lua')):
    shutil.copy(f, os.path.join('work/game', 'MM6_DX9_Assets\\Objects\\' + os.path.basename(f))); n += 1
print('%d maps, %d data files' % (len([x for x in e if x.endswith('.odm')]), n))
PY
g++ -std=c++17 -O1 -w -o work/maps_test maps_test.cpp
./work/maps_test work/game/ work/maps/*.odm
