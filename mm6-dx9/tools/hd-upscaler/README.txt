MM6 HD Upscaler - smooth HD textures and sprites + 4 GB memory for Might and Magic VI
====================================================================================
Needs: GrayFace's MM6 patch, MMExtension and DharmaCore's MM6 Graphics Enhancer
(Full HD), as you have installed. Replaces MM6TextureSmoother (it does the
same for textures, plus more).

USE
  1. Close the game.
  2. Copy MM6HDUpscaler.exe into the Might and Magic 6 folder (next to MM6.exe).
  3. Right-click it > Run as administrator (the game is in Program Files).
  4. Wait. The AI texture step takes about 10-30 minutes on a modern
     8-core CPU (longer on older ones); the window shows the progress.
     A message says what was done.
  5. Start the game with launch.exe. Keep HD textures / the Graphics Enhancer on.

WHAT IT DOES
  1. Textures (walls, floors, terrain): the enhancer's 4x textures that are
     only blocky copies of the 640x480-era originals (about 1,560) are
     rebuilt with an AI upscaler (Real-ESRGAN "general x4v3", built into
     the tool, runs on the CPU): it draws real detail - stone edges, wood
     grain, cracks - instead of only smoothing. Textures stay seamless
     (tiles wrap), see-through parts keep their exact shape, no dithering.
     4x is the most the enhancer's renderer handles (its texture maths is
     fixed at 4x, and 8x would make the texture file bigger than the 2 GB
     MM6 can read).
     Old smooth upscale instead: MM6HDUpscaler.exe all --cubic Repainted
     HD textures are not touched.
  2. Sprites (monsters, NPCs, items on the ground, spell effects, most
     decorations - 3,939 images): upscaled 2x with smooth, rounded outlines
     instead of stair steps. Their 2,440 entries in the game's sprite frame
     table are added to the enhancer's HD sprite list
     (Data\MM6GraphicsEnhancer-HDSprites.tsv) with factor 0.5, so they are
     drawn at their normal size with twice the detail. Walking and standing
     animations (8 views each, e.g. gobwaa0..7 under the name "gobwaa") are
     handled as a whole; a sprite whose size can't be controlled this way is
     not upscaled at all.
     Left alone: the enhancer's own HD sprites (trees, rocks, ship, fires...),
     the sprites it sizes itself (all trees, flowers) and the patch's fixes.
  3. Memory: sets MM6.exe's "large address aware" switch: 2 GB -> 4 GB.
     launch.exe v2.0 does this too, every time it starts the game.

WHAT CANNOT BE HIGHER RESOLUTION
  The interface (menus, character screen, portraits, item icons, the book
  pages) is drawn by MM6 into a fixed 640x480 picture; GrayFace's patch and
  the enhancer scale that picture up to your screen. Bigger images there
  would not be shown bigger or sharper, so they are not changed. The 3D view
  (textures and sprites above) is what renders at 1920x1080.

UPDATING FROM AN EARLIER VERSION (people too big, fuzzy or shimmering)
  Just run the new MM6HDUpscaler.exe again (as administrator). It rebuilds
  everything from the backups made on the first run.

UNDO
  Run from a command prompt in the game folder:  MM6HDUpscaler.exe restore
  It copies back the backups made on the first run:
    Data\zz_MM6GraphicsEnhancer-Test.bitmaps.lod.orig
    Data\hd.sprites.lod.orig
    Data\MM6GraphicsEnhancer-HDSprites.tsv.orig
  (The memory switch stays; it is harmless. MM6.exe.noLAA.bak is the original.)
  Running the tool again is safe: it always starts from the backups.
  Only parts:  MM6HDUpscaler.exe textures | sprites | memory

NOTES
  * Disk space: about 600 MB more (textures 0.6 GB, sprites 0.17 GB).
  * If you update or reinstall the Graphics Enhancer, delete the three .orig
    files first, then run the tool again.
  * If a sprite ever looks too big or too small in the game, its line is at
    the end of Data\MM6GraphicsEnhancer-HDSprites.tsv (below the
    "MM6 HD Upscaler" marker); "restore" undoes all of them.

CREDITS
  AI upscaler: Real-ESRGAN by Xintao Wang et al. (BSD-3-Clause),
  model realesr-general-x4v3 (+ its no-denoise twin, mixed 50/50).
