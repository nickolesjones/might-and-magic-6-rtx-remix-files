#!/bin/sh
# Builds bin/ddraw.dll and bin/launch.exe (32-bit) with MinGW-w64.
# Linux: apt install g++-mingw-w64-i686   Windows: MSYS2 + pacman -S mingw-w64-i686-gcc (MINGW32 shell)
set -e
CXX=${CXX:-i686-w64-mingw32-g++}
WINDRES=${WINDRES:-i686-w64-mingw32-windres}
cd "$(dirname "$0")"
mkdir -p bin
# MM6 DX9's own patch (MM6DX9.dll) first - ddraw.dll and launch.exe both carry it
(cd patch && $WINDRES mm6dx9patch.rc -O coff -o ../bin/mm6dx9patch.res)   # (9.73: GrayFace's engine inside)
$CXX -O2 -std=c++17 -shared -static -static-libgcc -static-libstdc++ -Wall -o bin/MM6DX9.dll patch/mm6dx9patch.cpp bin/mm6dx9patch.res -s
(cd src && $WINDRES ddraw.rc -O coff -o ../bin/ddraw.res)
$CXX -O2 -msse2 -mfpmath=sse -std=c++17 -shared -static -static-libgcc -static-libstdc++ -Wall -Wno-misleading-indentation -Wno-delete-non-virtual-dtor \
  -o bin/ddraw.dll src/main.cpp src/ddraw.cpp src/render.cpp src/pad.cpp src/menu.cpp src/config.cpp src/companion.cpp src/forward.cpp src/display.cpp src/gepresent.cpp src/gpuworld.cpp src/hud.cpp src/regworld.cpp src/widemenu.cpp src/diag.cpp src/crash.cpp src/night.cpp src/sound.cpp src/ddraw.def bin/ddraw.res \
  -ldxguid -luuid -lgdi32 -lmsimg32 -luser32 -lshell32 -lwinmm -lz -lole32 -lwindowscodecs -s
# 8.99: MM6 DX9's own sounds and pictures (assetgen/*.py made them) - carried inside launch.exe
if command -v python3 >/dev/null; then python3 assetgen/pack.py assets/MM6_DX9_Data bin/owndata.pak; fi
(cd launcher && $WINDRES launch.rc -O coff -o ../bin/launch.res)
$CXX -O2 -std=c++17 -mwindows -static -static-libgcc -static-libstdc++ -Wall \
  -o bin/launch.exe launcher/launch.cpp bin/launch.res -lshell32 -lurlmon -lwininet -lz -luuid -lole32 -s
rm -f bin/launch.res bin/ddraw.res
echo "built bin/ddraw.dll, bin/MM6DX9.dll and bin/launch.exe"
