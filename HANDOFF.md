# MM6 DX9: handoff between Claude chats

This repo is the one shared copy of the project. More than one Claude chat (in different accounts) works on it, and
they cannot see each other, so this file is how they hand work over.

**Every chat, at the start:** read this file, then work from the latest commit here, not from zips in the chat.
**Every chat, before finishing:** add an entry at the top of "Log", update "Current state" and "Next", and push (or
give the person a zip to upload). Bump the version in `wrapper/src/main.cpp`, `wrapper/launcher/launch.rc` and the
first line of `wrapper/README.txt`, and add the version's section at the top of `wrapper/README.txt`'s change list.

## Current state

- Version **8.57** (on branch `claude/v8.56`; `main` is 8.55). Everything is in `mm6-dx9/` (see `mm6-dx9/README.md`); the wrapper's change list is
  `mm6-dx9/wrapper/README.txt`.
- **Builds on GitHub:** `.github/workflows/build.yml` (top of the repo) runs `mm6-dx9/make_release.sh` and the Lua
  tests on every push. The zips (`MM6_DX9.zip` with `launch.exe`, `MM6_DX9_Full.zip`, ...) are the run's
  `MM6_DX9_release` download in the Actions tab. Before 8.56 the workflow sat in `mm6-dx9/.github/`, where GitHub
  never runs it.
- The Enhancer's 3D objects (with the Enhancer off, drawn in the 3D world) are complete: ships and statue (8.48),
  New Sorpigal's buildings (8.49), bridges/docks/piers/wells/posts/sign gallows (8.50, drawn since 8.51), wall torches
  and the cook fire (8.51). Since then: the shore's sound (8.52), settings in the game menu (8.53), the wildlife
  (8.54), one sound mixer, and the regular mode always on the graphics card (8.55).

## Next

- **Do not merge `claude/v8.56` into `main` until the person has tried it in the game and says so.** Work on top of
  `claude/v8.56` meanwhile.
1. ~~Check that the first GitHub build passes.~~ Done: run 47705144980 passed (build and Lua tests).
2. The person tries the build in the game: New Sorpigal (the 3D objects, the sounds of 8.55). Then merge.
3. 8.57's frame rate: the regular mode sat at 15 - 20 FPS. Cause found: launch.exe passed GpuWorld (0 after its crash
   guard) to the bridge script, which then let MM6 hand-draw the world in 640x480 tiles under the GPU picture; ddraw.dll
   had ignored GpuWorld since 8.55. launch.exe now always passes GpuWorld=1 in the regular mode. Also: WaitMessage wait
   50 -> 4 ms. To be tried in the game.

## Tests

- `mm6-dx9/wrapper/run_tests.sh`: the Lua bridge (LuaJIT); it runs in the GitHub build.
- `mm6-dx9/wrapper/test/maps/run.sh <MM6 folder>`: the 3D objects' code on all 15 outdoor maps of your own
  Games.lod (Linux; needs the game files, so it does not run on GitHub). 8.56 result: archbridge 24, stonebridge 3,
  pier 4, bigdock 7, well 18, waypost 12, signpost 45, New Sorpigal's 40 buildings, 65,056 triangles, problems 0.
  An independent port of the same Enhancer rules (made in another chat) gave exactly the same result.

## Where things come from

- The Enhancer's rules: its `Scripts/Modules/MM6GE_36_Ships3D.lua` (`MODEL_KINDS` and the `collect*` functions) and
  data files `MM6GE_36_*3DData.lua` (installed in `MM6_DX9_Assets/Objects`). Ported in `gpuworld.cpp`
  (`namespace o3`: `PlanMapModels` and the collectors above it).

## Log

### 2026-12-06: 8.57 (chat in the second account)
- The regular mode at 15 - 20 FPS: MM6 still hand-drew the world under the GPU picture (launch.exe passed GpuWorld=0
  to the bridge script; ddraw.dll ignored it since 8.55). launch.exe now always passes GpuWorld=1 in the regular mode
  and the crash guard no longer turns it off. `Hk_WaitMessage` waits 4 ms, not 50. Not yet tried in the game.

### 2026-12-06: 8.56 (chat in the second account)
- Fixed: a rebuilt building whose data file was missing vanished from the 3D world (its old faces were left out
  before `Place` checked the data). `HideList`/`HideRange`/`HideAll` now wait in `pending` until the model is placed.
  Checked on oute3 with the temple's data removed: 1,176 faces left out before, 1,120 now (the temple stays).
- Moved the build workflow to the repo's top so GitHub runs it (`working-directory: mm6-dx9`).
- Added `wrapper/test/maps` (the real-map test) and this file.
