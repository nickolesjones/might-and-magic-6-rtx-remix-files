#!/bin/sh
# Builds MM6TextureSmoother.exe with MinGW-w64 (needs zlib for MinGW)
set -e
CXX=${CXX:-x86_64-w64-mingw32-g++}
cd "$(dirname "$0")"
$CXX -O2 -std=c++17 -static -o MM6TextureSmoother.exe texsmooth.cpp -lz
echo "built MM6TextureSmoother.exe"
