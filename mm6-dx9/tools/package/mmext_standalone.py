#!/usr/bin/env python3
# Makes GrayFace's stand-alone MMExtension (what his Build() command makes for mods to ship) from a clone of
# https://github.com/GrayFace/MMExtension:  python3 mmext_standalone.py <clone> <out folder>
# Same rules as Scripts/General/Build MMExtension.lua: the files marked 1 in "Build Files List.lua", without the
# editor's files; the help pages go into Scripts; Misc/KillObsolete on top; empty Scripts/Global, Modules and Maps.
import os, re, shutil, sys
src, out = sys.argv[1].rstrip('/\\') + '/', sys.argv[2].rstrip('/\\') + '/'
lst = open(src + 'Scripts/Modules/Build Files List.lua', encoding='utf-8', errors='replace').read()
n = 0
for i in re.findall(r'\["([^"]+)"\]\s*=\s*1', lst):
    if re.search(r'/[eE]ditor|MMEditor|Convert Blv', i) or not os.path.exists(src + i):
        continue
    t = out + ('Scripts/' if re.match(r'^MMExtension.+htm$', i) else '') + i
    os.makedirs(os.path.dirname(t), exist_ok=True); shutil.copy2(src + i, t); n += 1
ko = src + 'Misc/KillObsolete'
for root, _, fs in os.walk(ko):
    for f in fs:
        t = out + os.path.relpath(os.path.join(root, f), ko)
        os.makedirs(os.path.dirname(t), exist_ok=True)
        if not os.path.exists(t): shutil.copy2(os.path.join(root, f), t)
for d in ('Scripts/Global', 'Scripts/Modules', 'Scripts/Maps'):
    os.makedirs(out + d, exist_ok=True)
print('MMExtension stand-alone: %d files' % n)
