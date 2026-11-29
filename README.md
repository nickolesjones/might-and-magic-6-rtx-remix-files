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

## What you need first
None of these are part of this repository. Install them into your Might and Magic VI folder:

| Needed | Where to get it |
|---|---|
| Might and Magic VI (GOG or Steam) | your store |
| GrayFace's MM6 patch | https://grayface.github.io/mm/ (releases: https://github.com/GrayFace/Misc/releases) |
| MMExtension | https://github.com/GrayFace/MMExtension |
| DharmaCore's MM6 Graphics Enhancer (Full HD) | its own release page |
| *Optional:* NVIDIA RTX Remix runtime, for RTX mode | https://github.com/NVIDIAGameWorks/rtx-remix |

If MMExtension shows `unexpected symbol near '|'`, part of it is an older version. Install the whole current MMExtension release over it.

## Install (players)
Download the zips from the [Releases](../../releases) page.

1. **MM6_DX9.zip:** copy `launch.exe` next to `MM6.exe` and start the game with `launch.exe`. Make a shortcut to it if you like. Uninstall: delete `ddraw.dll` and `MM6_DX9.ini`.
2. *Optional,* **MM6_HD_Upscaler.zip:** copy `MM6HDUpscaler.exe` next to `MM6.exe` and run it once as administrator (see its README). `MM6HDUpscaler.exe restore` undoes it.
3. *Optional,* **MM6_Extras.zip:**
   - `Graphics_Enhancer_Settings/data/MM6GraphicsEnhancer.ini` turns on the enhancer's anti-aliasing, texture filtering and Full HD.
   - `Controller_Layout` holds the default controller layout as a text file. The game writes your own layout to `MM6_DX9_controls.txt` too.
4. *Optional,* **3D decorations:** see [`tools/3d-decorations/README.txt`](tools/3d-decorations/README.txt). Their textures are made from your own game files, so you build them yourself with the Python script.

In game:
- **F11** (or a controller button you bind) opens MM6 DX9's settings.
- **F10** opens the pause menu.

## Build
You need MinGW-w64 (32-bit for the game parts, 64-bit for the upscaler) and zlib for MinGW. On Ubuntu 24.04:

```sh
sudo apt install g++-mingw-w64-i686 g++-mingw-w64-x86-64 libz-mingw-w64-dev luajit zip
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
config/                  Graphics Enhancer settings, default controller layout, dxwrapper.ini
make_release.sh          build + package
```

## Credits and licenses
- Third-party parts and their licenses: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
- This project does not contain or redistribute any game files, nor the GrayFace patch, MMExtension, the Graphics Enhancer or RTX Remix. It reads your installed copies at runtime.
- Might and Magic is a trademark of its owners. This project is not affiliated with them.
