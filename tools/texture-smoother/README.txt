MM6 Texture Smoother
====================

Removes the blocky "jaggies" from the MM6 Graphics Enhancer's HD textures.

The enhancer stores every wall, floor and building texture at 4x size in
Data\zz_MM6GraphicsEnhancer-Test.bitmaps.lod. Most of them (1563 in your
install) are still plain 4x copies of MM6's 1990s pixels - every pixel a
4x4 block. This tool rebuilds exactly those from the original pixels with a
smooth upscale:
  * tiles wrap around, so repeating walls and floors don't get seams
  * a light sharpening keeps the detail
  * each texture keeps its own 256-colour palette (the game needs that),
    with a fine dither so gradients don't band
  * the see-through colour of grates and fences keeps its exact shape
  * smaller mip levels are rebuilt from the smooth image
The enhancer author's hand-painted textures (129) and the enhancer's own new
textures (555) are copied unchanged. See before_after.png (left: now, right:
after).

HOW TO USE
  1. Close the game.
  2. Copy MM6TextureSmoother.exe into your Might and Magic VI folder
     (next to MM6.exe) and double-click it. Allow the administrator prompt if
     the game is under Program Files (or right-click > Run as administrator).
     It takes about a minute.
  3. Start the game. "HD textures" must be on (Graphics Enhancer menu >
     Graphics, or the Graphics tab of the MM6 DX9 settings). With texture
     filtering on as well, the result is smoothest.

  A backup is made the first time (...Test.bitmaps.lod.orig). The tool always
  works from that backup, so running it again is safe.
  To undo: open a command prompt in the game folder and run
      MM6TextureSmoother.exe restore
  or delete the .lod and rename the .lod.orig back.

NOTES
  * The texture file grows from about 200 MB to about 600 MB (smooth images
    compress less than solid blocks). Memory use in the game doesn't change.
  * If you update the Graphics Enhancer, delete the .orig backup, then run
    the tool again so it starts from the new version.
  * 64-bit Windows.
