# MM6 DX9

An unofficial fan project for **Might and Magic VI: The Mandate of Heaven**. It adds Direct3D 9 rendering, a 3D world drawn on the graphics card, RTX Remix (path tracing) support, controller play and modern menus.

One `launch.exe` contains everything: the `ddraw.dll` layer, the Lua bridge to the Graphics Enhancer, and DxWrapper. On every start it writes these next to `MM6.exe` (only when they are missing or out of date), brings the settings files in line, and starts the game.

## What it does
- **Rendering**
  - Direct3D 9 output, any resolution or refresh rate, window or full screen, a choice of aspect ratio.
  - The outdoor world drawn in 3D on the graphics card: 3D sprites, grass, reeds and flowers, trees, sky, water, weather.
  - RTX Remix mode: the game path-traced through NVIDIA RTX Remix.
- **Controller**
  - Full controller support: a remappable layout, hold-combos, cursor snapping between buttons, and the stick in menus.
  - Keyboard remapping.
- **Interface:** new in-game settings menus (F11), a new HUD with animated portraits, and smoother menus.
- **Tools**
  - **HD Upscaler:** AI (Real-ESRGAN) 4x textures and 2x sprites for the Graphics Enhancer.
  - **3D Decorations:** round decorations as real 3D models.

The full manual and change history is in [`wrapper/README.txt`](wrapper/README.txt).

## Install (players): unzip and play
You need your own copy of Might and Magic VI (GOG or Steam). The game itself is never included.

1. Download **MM6_DX9_Full.zip** from the [Releases](../../releases) page.
2. Copy everything in it into your Might and Magic VI folder (next to `MM6.exe`), and let the folders merge.
3. Start `launch.exe`.

On the first start, `launch.exe` checks what is still missing:
- **GrayFace's MM6 patch:** launch.exe offers to download it from [GrayFace's official GitHub release](https://github.com/GrayFace/Misc/releases) and runs its installer. If the installer asks for a folder, choose the game folder.
- **DharmaCore's MM6 Graphics Enhancer** *(optional)*: it adds the Full HD world, HD textures and 3D ships. It isn't ours to share, so install it from its own page. The game runs without it.
- **NVIDIA RTX Remix** *(optional, for RTX mode)*: https://github.com/NVIDIAGameWorks/rtx-remix

The full zip already contains MMExtension: [GrayFace's](https://github.com/GrayFace/MMExtension) stand-alone build, which his README says to ship with mods.

| Other downloads | |
|---|---|
| MM6_DX9.zip | only `launch.exe` and the manual, for updating |
| MM6_HD_Upscaler.zip | the HD upscaler (needs the Graphics Enhancer) and the older texture smoother |
| MM6_Extras.zip | Graphics Enhancer settings, the default controller layout |

The 3D decorations are made from your own game files: see [`tools/3d-decorations/README.txt`](tools/3d-decorations/README.txt).

In game:
- **F11** opens MM6 DX9's settings.
- **F10** opens the pause menu.

Uninstall: delete `ddraw.dll` and `MM6_DX9.ini`.

## Build
You need MinGW-w64 (32-bit for the game parts, 64-bit for the upscaler) and zlib for MinGW. On Ubuntu 24.04:

```sh
sudo apt install g++-mingw-w64-i686 g++-mingw-w64-x86-64 libz-mingw-w64-dev luajit zip git python3
./make_release.sh          # builds everything, zips in release/
./wrapper/run_tests.sh     # tests the Lua bridge (LuaJIT)
```

On Windows, use MSYS2 with `mingw-w64-i686-gcc`, `mingw-w64-x86_64-gcc` and the zlib packages.

GitHub Actions (`.github/workflows/build.yml`) builds and tests every push. When you publish a GitHub release, it attaches the zips to that release.

## Repository layout
```
wrapper/                 the DX9 layer and launcher
  src/                   ddraw.dll (C++): renderer, GPU world, HUD, menus, controller, config
  launcher/              launch.exe (installs ddraw.dll, syncs settings, crash guard)
  lua/MM6DX9Bridge.lua   bridge between the game (MMExtension) and ddraw.dll, embedded in launch.exe
  test/                  LuaJIT tests for the bridge, small viewers
  third_party/           DxWrapper (zlib), xxHash (BSD-2)
  README.txt             the full manual and change log
tools/
  hd-upscaler/           MM6HDUpscaler (C++, Real-ESRGAN weights)
  texture-smoother/      MM6TextureSmoother (older, cubic; replaced by the upscaler)
  3d-decorations/        generator for 3D decoration models (Python)
  package/               full-release packing (MMExtension stand-alone build, READ ME FIRST)
config/                  Graphics Enhancer settings, default controller layout, dxwrapper.ini
make_release.sh          build + package
```

## Credits and licenses
- Third-party parts and their licenses: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
- This project does not contain or redistribute any game files, nor the GrayFace patch, MMExtension, the Graphics Enhancer or RTX Remix. It reads your installed copies at runtime.
- Might and Magic is a trademark of its owners. This project is not affiliated with them.
