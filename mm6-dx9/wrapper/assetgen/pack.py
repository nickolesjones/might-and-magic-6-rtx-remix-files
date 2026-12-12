#!/usr/bin/env python3
# Packs MM6_DX9_Data (MM6 DX9's own sounds and pictures) into one file for launch.exe to carry:
# "MM6P", u32 count; per file u16 name length, name (folder\file), u32 size, u32 crc32, u32 packed size, zlib data
import sys, os, struct, zlib
src, out = sys.argv[1], sys.argv[2]
items = []
for root, _, files in os.walk(src):
    for f in sorted(files):
        p = os.path.join(root, f)
        items.append((os.path.relpath(p, src).replace("/", "\\"), open(p, "rb").read()))
with open(out, "wb") as o:
    o.write(b"MM6P" + struct.pack("<I", len(items)))
    for name, data in sorted(items):
        z = zlib.compress(data, 9); n = name.encode()
        o.write(struct.pack("<H", len(n)) + n + struct.pack("<III", len(data), zlib.crc32(data) & 0xFFFFFFFF, len(z)) + z)
print(f"packed {len(items)} files into {out} ({os.path.getsize(out) // 1024} KB)")
