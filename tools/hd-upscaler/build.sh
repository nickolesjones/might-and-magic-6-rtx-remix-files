#!/bin/sh
# Builds MM6HDUpscaler.exe (64-bit) with MinGW-w64: apt install g++-mingw-w64-x86-64 (or MSYS2 MINGW64)
set -e
CXX=${CXX:-x86_64-w64-mingw32-g++}
cd "$(dirname "$0")"
mkdir -p obj
$CXX -O3 -c esr_sse.cpp -o obj/esr_sse.o
$CXX -O3 -mavx2 -mfma -Wa,-muse-unaligned-vector-move -c esr_avx2.cpp -o obj/esr_avx2.o
$CXX -O3 -c esr.cpp -o obj/esr.o
$CXX -O2 -std=c++17 -c hdup.cpp -o obj/hdup.o
$CXX -static -o MM6HDUpscaler.exe obj/hdup.o obj/esr_sse.o obj/esr_avx2.o obj/esr.o -lz
rm -rf obj
echo "built MM6HDUpscaler.exe"
