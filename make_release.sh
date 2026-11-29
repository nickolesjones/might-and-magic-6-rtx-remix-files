#!/bin/sh
# Builds everything and packs the zips people download, into release/:
#   MM6_DX9_Full.zip      unzip into the game folder and play: launch.exe, MMExtension (GrayFace's stand-alone build,
#                         cloned from github.com/GrayFace/MMExtension), Graphics Enhancer settings, HD Upscaler
#   MM6_DX9.zip           launch.exe + README (the DX9 wrapper; launch.exe carries ddraw.dll, the bridge and DxWrapper)
#   MM6_HD_Upscaler.zip   MM6HDUpscaler.exe + README
#   MM6_Extras.zip        the Graphics Enhancer settings and the controller layout
# (The 3D decorations are not packed: their textures are made from your own game files - tools/3d-decorations.)
# Needs MinGW-w64 (i686 and x86_64) with zlib, git, python3: apt install g++-mingw-w64-i686 g++-mingw-w64-x86-64 libz-mingw-w64-dev zip git python3
set -e
cd "$(dirname "$0")"
ROOT=$(pwd); OUT=$ROOT/release; T=$OUT/tmp
rm -rf "$OUT"; mkdir -p "$T"
./wrapper/build.sh
./tools/hd-upscaler/build.sh
./tools/texture-smoother/build.sh

mkdir -p "$T/MM6_DX9"
cp wrapper/bin/launch.exe wrapper/README.txt "$T/MM6_DX9/"
cp wrapper/third_party/dxwrapper/License.txt "$T/MM6_DX9/dxwrapper_License.txt"
cp wrapper/third_party/xxhash/LICENSE.txt "$T/MM6_DX9/xxhash_License.txt"
cp THIRD_PARTY_NOTICES.md "$T/MM6_DX9/"
[ -f LICENSE ] && cp LICENSE "$T/MM6_DX9/"

mkdir -p "$T/MM6_HD_Upscaler"
mv tools/hd-upscaler/MM6HDUpscaler.exe "$T/MM6_HD_Upscaler/"
mv tools/texture-smoother/MM6TextureSmoother.exe "$T/MM6_HD_Upscaler/"
cp tools/hd-upscaler/README.txt "$T/MM6_HD_Upscaler/"
cp tools/texture-smoother/README.txt "$T/MM6_HD_Upscaler/README_TextureSmoother.txt"
cp THIRD_PARTY_NOTICES.md "$T/MM6_HD_Upscaler/"

mkdir -p "$T/MM6_Extras/Graphics_Enhancer_Settings/data" "$T/MM6_Extras/Controller_Layout"
cp config/data/MM6GraphicsEnhancer.ini "$T/MM6_Extras/Graphics_Enhancer_Settings/data/"
cp config/GraphicsEnhancer_settings.txt "$T/MM6_Extras/Graphics_Enhancer_Settings/READ_ME_FIRST.txt"
cp config/MM6_DX9_controls.txt "$T/MM6_Extras/Controller_Layout/"

# the full release, laid out like the game folder
F="$T/MM6_DX9_Full"; mkdir -p "$F/data" "$F/_Optional" "$F/Licenses"
git clone -q --depth 1 https://github.com/GrayFace/MMExtension "$T/mmext_src"
python3 tools/package/mmext_standalone.py "$T/mmext_src" "$F"
cp "$F/ExeMods/MMExtension/FASM License.TXT" "$F/Licenses/FASM_License.txt"
cp "$T/MM6_DX9/launch.exe" "$T/MM6_DX9/README.txt" "tools/package/READ ME FIRST.txt" "$F/"
cp "$T/MM6_DX9/dxwrapper_License.txt" "$T/MM6_DX9/xxhash_License.txt" THIRD_PARTY_NOTICES.md "$F/Licenses/"
cp config/data/MM6GraphicsEnhancer.ini "$F/data/"
cp "$T/MM6_HD_Upscaler/MM6HDUpscaler.exe" "$F/_Optional/"
cp "$T/MM6_HD_Upscaler/README.txt" "$F/_Optional/HD_Upscaler_README.txt"
rm -rf "$T/mmext_src"

(cd "$T" && zip -qr ../MM6_DX9_Full.zip MM6_DX9_Full && zip -qr ../MM6_DX9.zip MM6_DX9 && zip -qr ../MM6_HD_Upscaler.zip MM6_HD_Upscaler && zip -qr ../MM6_Extras.zip MM6_Extras)
rm -rf "$T" wrapper/bin
ls -la "$OUT"
