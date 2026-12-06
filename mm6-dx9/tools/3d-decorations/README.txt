MM6 3D Decorations - 13 round decorations as real 3D models
===========================================================
Needs: MM6 Graphics Enhancer (with its 3D decorations module) and launch.exe v2.5 or newer.

MAKE THE FILES (from your own copy of the game)
  The models' textures are wrapped from the game's own sprites, so they are not
  shared here; you make them from your installed game (Python 3 with numpy and Pillow):
    cd source
    MM6_DATA="C:/GOG Games/Might and Magic 6/Data" python run.py
  (on Windows cmd: set MM6_DATA=C:\GOG Games\Might and Magic 6\Data  then  python run.py)
  It writes source/out/Data/zz_MM6DX9-3D.bitmaps.lod and source/out/Scripts/Modules/*.lua.
  The Data folder needs the Graphics Enhancer installed (hd.sprites.lod) and GrayFace's
  patch (00 patch.bitmaps.lod).

INSTALL
  1. Close the game.
  2. Copy the "Data" and "Scripts" folders from source/out into your Might and Magic 6
     folder (next to MM6.exe) and let them merge. Nothing is overwritten.
  3. Start the game with launch.exe (v2.5+). It adds one line to the Graphics
     Enhancer's MM6GE_36_Ships3D.lua so it reads the new list (original kept as .orig).

WHAT YOU GET
  Bucket, Corinthian column, two pots, beehive basket, three urns / vases, goblet,
  food bowl, tree stump and two sacks: outdoors and in dungeons they become real 3D
  models you can walk around (the same system the enhancer uses for its barrels,
  kegs and ships). Each one is a surface of revolution: its outline comes from the
  original sprite and the sprite's own artwork is wrapped around it. Clicks on them
  still work (events move to the model). If a map runs out of room for models, the
  rest simply stay sprites.

  Not converted (not possible in MM6): monsters, NPCs, items on the ground, spell
  effects - the engine has no animated 3D models. Also left as sprites: trees and
  plants, the cauldron (animated fire), hay bales (too wide for one texture) and
  lumpy, non-round things.

UNDO
  Delete Scripts\Modules\MM6DX9_3D_Kinds.lua (or single lines in it to keep those
  as sprites). The other files then do nothing; you can delete them too:
  Scripts\Modules\MM6DX9_3D_*.lua and Data\zz_MM6DX9-3D.bitmaps.lod.

FILES
  Data\zz_MM6DX9-3D.bitmaps.lod      the wrapped textures (stored at the enhancer's 4x size)
  Scripts\Modules\MM6DX9_3D_*.lua    geometry, one file per decoration
  Scripts\Modules\MM6DX9_3D_Kinds.lua the list the enhancer reads
  source\                            the generator (Python: run.py, gen.py, sprite.py) and the preview renderer
