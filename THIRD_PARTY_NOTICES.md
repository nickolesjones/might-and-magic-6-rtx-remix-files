# Third-party notices

MM6 DX9 includes or builds in the following third-party code and data. Their licenses apply to those parts.

## DxWrapper (elishacloud)
`wrapper/third_party/dxwrapper/dxwrapper.dll` and `dxwrapper.ini` are carried inside launch.exe and written next to MM6.exe.
Source: https://github.com/elishacloud/dxwrapper. zlib license: see `wrapper/third_party/dxwrapper/License.txt`.

## xxHash (Yann Collet)
`wrapper/third_party/xxhash/xxhash.h`. BSD 2-Clause license: see `wrapper/third_party/xxhash/LICENSE.txt`.

## Real-ESRGAN (Xintao Wang)
`tools/hd-upscaler/esr_weights.bin` holds the weights of Real-ESRGAN's `realesr-general-x4v3` and
`realesr-general-wdn-x4v3` models, mixed 50/50; they are built into MM6HDUpscaler.exe.
Source: https://github.com/xinntao/Real-ESRGAN

```
BSD 3-Clause License

Copyright (c) 2021, Xintao Wang
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## MMExtension (GrayFace)
`MM6_DX9_Full.zip` contains MMExtension's stand-alone build (`ExeMods`, `Scripts`), made from
https://github.com/GrayFace/MMExtension by `tools/package/mmext_standalone.py` with the same file list as GrayFace's
own `Build()` command. GrayFace's README describes this stand-alone version as the one to distribute with a mod.
It contains flat assembler's `FASM.DLL` (license: `ExeMods/MMExtension/FASM License.TXT`) and Lua 5.1 (`lua51.dll`, MIT
license, Copyright (C) 1994-2012 Lua.org, PUC-Rio). MMExtension is not part of this repository's source.

## Not included (install them yourself)
Might and Magic VI (game files), GrayFace's MM6 patch, DharmaCore's MM6 Graphics Enhancer and NVIDIA RTX Remix are
not part of this repository or its downloads (launch.exe offers to download GrayFace's patch from his official GitHub
release on the first start). MM6 DX9 reads your installed copies at runtime.
launch.exe can change a few lines in the Graphics Enhancer's Lua files on your PC (only on an exact text match; the
original is kept as `*.lua.orig`); the lines it looks for are in `wrapper/launcher/kodex_style.inc` and `launch.cpp`.

Might and Magic is a trademark of its owners. This is an unofficial fan project, not affiliated with or endorsed by
them.
