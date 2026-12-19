MM6 DX9 v9.88 - Direct3D 9, resolutions, controller & modern menus for Might and Magic VI
=========================================================================================

INSTALL AND PLAY
  1. Copy launch.exe into your Might and Magic 6 folder (next to MM6.exe).
  2. Double-click launch.exe. Make a desktop shortcut to it if you like.

  launch.exe carries the DX9 layer inside it and writes it next to MM6.exe as
  ddraw.dll (only when missing or out of date), then starts the game. Another
  ddraw.dll already there is kept as ddraw.dll.original. Under Program Files,
  Windows asks for permission once. After that, MM6.exe on its own also
  starts with DX9.
  Uninstall: delete ddraw.dll and MM6_DX9.ini.

SETTINGS FILES KEPT IN LINE AUTOMATICALLY (new in 2.7)
  Every start with launch.exe brings all settings files in line with the
  settings you chose in the pause menu, before the game opens:
    * MM6_DX9.ini       - an older file is rewritten once with every new
                          setting and its default (your values stay).
    * MM6DX9Bridge.cfg  - Force Full HD and Full HD resolution are always set.
    * MM6.ini           - window size, BorderlessFullscreen (see above).
    * dxwrapper.ini     - Dd7to9 = 1 and DdrawHookSystem32 = 1 (needed for
                          the Direct3D 9 output).
    * Data\MM6GraphicsEnhancer.ini - with Force Full HD on: NewHUD, FullHD,
                          TexturesHD = 1 and Supersampling = 0, so the game
                          starts straight in the 1080p / 2K world (the
                          renderer you picked is left alone).
  What was changed is listed in MM6_DX9_launch.log.

3D DECORATIONS (new in 2.5)
  launch.exe adds one line to the Graphics Enhancer's Scripts\Modules\
  MM6GE_36_Ships3D.lua (original kept as .orig) so it also uses the extra 3D
  decorations of MM6_3D_Decorations.zip (Scripts\Modules\MM6DX9_3D_Kinds.lua).
  Without that package the line does nothing.

WINDOW / FULL SCREEN, DISPLAY AND RESOLUTION (new in 2.4)
  F10 > Settings > Options (with GrayFace's patch; Display tab without it):
    * Display mode: Window or Full screen. With GrayFace's patch this does what
      its F4 key does (borderless full screen) and is remembered.
    * Display: which screen the game is on (main display, second display...).
      The game moves there when you return to it.
    * Resolution: Desktop (no change) or any resolution + refresh rate the
      chosen display offers, used in full screen. Since 2.5.1 launch.exe sets
      it before the game opens (switching it under the running game flickered
      and could crash) and puts your desktop resolution back when the game
      closes - so it applies from the next start with launch.exe.
  Crash guard (2.5.1): launch.exe stays in the background while you play. If
  the game crashes while 2560x1440 (Full HD resolution) or a custom display
  resolution or Direct3D 9 output is in use, those are set back (1920x1080,
  desktop resolution, DirectDraw output) and a
  message tells you, so the next start works.
    * Window size (2.6): size of the game window, Automatic = the largest of
      1920x1080 / 1600x900 / 1280x720 that fits the chosen display.
    * Aspect ratio (2.9, 3.0): ONE shape for the screen, the window and the
      enhancer's 3D world with its interface - so the interface always lies
      exactly over MM6's click areas and every icon stays clickable.
      Like the screen (default), 4:3, 16:10, 16:9, 21:9, 32:9. A fixed shape
      that differs from your display picks a display mode of that shape
      (written as Resolution); window sizes always have the same shape.
      The world's height is "Full HD resolution", its width follows the shape
      (limit 4096 pixels: 32:9 at 1440/1584 lines becomes 4096x1152).
    * Stretch to fill (2.9): stretches GrayFace's 4:3 picture over the whole
      screen instead of black bars. Not used while the Full HD world is on
      (3.0): the enhancer draws its interface at the 4:3 place, a stretched
      picture moved the click areas away from the icons.
    Both apply from the next start with launch.exe.
  MM6.ini no longer controls the resolution (2.6): before every start
  launch.exe writes these settings into GrayFace's MM6.ini (WindowWidth,
  WindowHeight; BorderlessFullscreen 0 -> 1, so full screen never switches the
  resolution on its own). Your original is kept as MM6.ini.orig. Change them in
  the pause menu, not in MM6.ini.
  Settings are kept in MM6_DX9.ini [Display]: GrayFaceFullscreen (-1 = leave
  as is), Monitor, ResolutionWidth / ResolutionHeight, RefreshRate,
  WindowWidth / WindowHeight.

DIRECT3D 9 OUTPUT WITH GRAYFACE'S PATCH (new in 2.3; off by default with the
Graphics Enhancer since 3.3: the enhancer shows its Full HD frames through its
own OpenGL window / GDI, and DxWrapper's Direct3D 9 output of the same window
made parts of the picture vanish for a frame, flicker or look grainy)
  GrayFace's patch draws through DirectDraw (DirectX 7 era). launch.exe now
  installs DxWrapper (dxwrapper.dll + dxwrapper.ini, by elishacloud, zlib
  license - dxwrapper_License.txt) and ddraw.dll sends all of the patch's
  DirectDraw / Direct3D calls through it, so they run on Direct3D 9
  ("Dd7to9"). Settings > Options > Graphics output: Direct3D 9 (default) or
  DirectDraw (Windows); restart the game to switch. MM6_DX9.log says which
  one is active. If the game misbehaves with Direct3D 9, switch back there
  (or set [General] DirectX9Output=0 in MM6_DX9.ini).
  Note: with the Graphics Enhancer's Full HD + "Graphics card" renderer, the
  3D world is shown by the enhancer's own OpenGL window on top; Direct3D 9
  carries everything that goes through DirectDraw (interface, menus, videos,
  and the whole picture with the software renderer).

FIXED: SUN SHADOWS (8.77)
  - The sun shadows were an outline only: a house's shadow went on through hills and out the other side (hard dark
    shapes on hillsides), and the pictures' blocky outlines lay on the ground. They are depth shadows now: the ground
    is darker only where something really stands between it and the sun, with soft edges (render log: "Sun shadows:
    depth shadows"). A card that cannot do it keeps the old shadows; [Display] DepthShadows=0 / SunShadows=0.
  - RTX Remix's start written to the render log (MM6_DX9.log is off unless MM6_DX9.log.enable exists): whether its
    d3d9.dll loaded and with which error, and when Settings changed the graphics output.

RTX MODE: STARTING STRAIGHT INTO IT (8.76)
  - launch.exe --rtx starts in RTX mode (RTX Remix), launch.exe --normal in the regular Direct3D 9 mode - the
    setting is written before the start. Make a shortcut to launch.exe and add --rtx after its target.
  - MM6_DX9_launch.log now always says which graphics output the start used and from which MM6_DX9.ini; MM6_DX9.log
    says what the game read and when the Graphics output setting was changed and written.

FIXED: THINGS DRAWN OVER WHAT IS IN FRONT OF THEM (8.75)
  - DxWrapper's device had no depth buffer, and the 3D world was then drawn with the depth test switched off -
    everything in the order it was drawn: the town wall over the houses in front of it, the castle over the trees,
    the sun shadows darkening people and benches standing in front. The world now makes its own depth buffer when the
    device has none (render log: "DxWrapper's device has no depth buffer - the world's own made").
  - 8.74's picture resizing (it squeezed the HUD into a third of the screen) is off ([Display] FitPictureToMonitor=1
    turns it on).

FIXED: THE PICTURE ON SEVERAL MONITORS, RTX REMIX, THE ALT-TAB CRASH (8.74)
  - With more than one monitor DxWrapper made its picture the size of the whole Windows desktop (three 2560x1440
    monitors: 7680x1440) for a game window on one of them: the picture was squeezed into the window, things were not
    where they belong on screen, and RTX Remix (which shows its picture 1:1) came out broken. MM6 DX9 now gives
    DxWrapper's device the size of the monitor the game is on (MM6_DX9.log: "DxWrapper asked for a ... picture"),
    and scales DxWrapper's own screen drawing to it.
  - Alt-Tab: after 8.72 let go of all of MM6 DX9's textures, Windows' d3d9.dll still faulted destroying DxWrapper's
    device itself. That step is guarded now: the device is left and the game goes on.

FIXED: BROKEN WALLS AND OBJECTS, RTX REMIX'S PICTURE SIZE (8.73)
  - 8.70 made decorations (the town wall, fences, signs, rocks, statues) and monsters flat pictures and showed every
    decoration from one side only: walls fell into loose pieces and things looked wrongly drawn. That is undone -
    solid shapes and bodies again by default ([Display] DecorShapes, MonsterBodies), each decoration seen from its own
    side. Only plants stay as fixed crossed pictures (Plants standing still). The 80 degree limit on the view across is
    off by default ([Display] ViewCapAcross = 80 / 90 / 100 to use it).
  - launch.exe gave DxWrapper a picture larger than the screen (7680x1440 in the log) from a stored window or
    resolution size; RTX Remix shows its picture 1:1, so it came out broken. The picture is kept within the monitor
    now. In the regular mode DxWrapper is set back to Windows' own Direct3D 9.

FIXED: THE CRASH COMING BACK TO THE GAME; TREES STAND IN THE GROUND (8.72)
  - The crash of 8.71's log was in MM6 DX9's own code letting go of a world texture (ReleaseAll) when DxWrapper let go
    of its device on coming back to the window. The wildlife pictures (birds, ducks, dragonflies, lilies), the sky's
    fade-in and the 3D decorations' batches kept pointers to textures that had been let go of and drew with them -
    they are made again now. On a focus change or a display-mode change (regular Direct3D 9 output) MM6 DX9 lets go of
    its textures itself first, on the game's thread, and they are made again as drawn (from the texture disk cache).
    Should Windows' d3d9.dll still fault on one, the rest are left and the game goes on (MM6_DX9.log says so).
  - The big trees (the Enhancer's tree sizes) stood on their spot's height with their root bulb above the ground -
    trunks seemed to hang from the leaves. Each tree now stands on the lowest ground under its trunk, 4 % of its height
    into it, as the Enhancer sinks its trees' roots.

FIXED: THE CRASH WHEN SWITCHING / LEAVING THE WINDOW; SELECT / BACK SWITCHES AGAIN IN THE REGULAR MODE (8.71)
  - The regular Direct3D 9 mode crashed in Windows' d3d9.dll (writing at 0000000F) whenever DxWrapper let go of its
    device - the window losing focus, switching the graphics output, the game restarting. MM6 DX9's own textures on
    that device (the menus' side art, the painted title sides, the soft picture beside the films, RTX mode's regular
    picture - added in 8.56 - 8.68) were not counted among those to let go of first, so the device was never really
    let go of. All of them are counted and released first now; in the regular mode they are released, not forgotten
    (forgetting is only for RTX Remix's bridge).
  - Select / Back in the regular (Direct3D 9) mode switches again between the graphics card's world and MM6's own
    picture (8.55 had made the regular mode always the graphics card's; in RTX mode Select / Back still switches
    between RTX Remix's picture and the regular one). Switching between the regular mode and RTX mode itself is
    Settings > MM6 DX9 > Graphics output (from the next start).

THINGS STAY STILL - NO BENDING OR RESHAPING WITH DISTANCE AND THE LOOKING ANGLE (8.70)
  - Plants (bushes, flowers, cacti, mushrooms, ferns): three crossed pictures fixed in the world, like a star seen
    from above - from every side the same plant, nothing turning to face you, nothing bending. Settings > Enhancer >
    Plants standing still ([Display] StillPlants).
  - Rocks, statues, signs and the other decorations: flat again, one picture for every direction (no picture swapped
    as you walk round them), instead of the thick shapes cut from their pictures - those changed shape seen from
    different sides and popped from flat to solid as they were made. [Display] SolidDecorations = 1 brings the
    cut-out shapes back. The trees made 3D and the Enhancer's 3D objects stay 3D: they are real models and hold still.
  - Monsters and peasants: flat pictures as MM6 drew them (with MM6's own pictures for each direction), not thick
    bodies that bent seen from the side. [Display] SolidMonsters = 1 for the bodies. Items lying on the ground keep
    their body, flat on the ground.
  - The view across is kept within 80 degrees: past that, a flat picture of the world pulls things out wide towards
    its sides - they seemed to stretch and bend while you turned. On a very wide window or with a wide Field of view
    the focal length is lengthened to fit. Settings > Enhancer > Widest view across ([Display] MaxViewAcross).

THE NEW GAME STORY SCREEN REBUILT (8.69)
  - MM6's new game screen (its story and Create Party / Quick Start) is built anew for the window, any size and
    shape: the title painting over the whole window, softened and darkened as a backdrop; the game's name on a gold
    plate; MM6's own story (from icons.lod) in a dark glass panel with a gold hairline, set in a clear book face at
    the window's resolution, scrolling slowly up and fading at the panel's edges (the mouse wheel scrolls it too);
    Create Party and Quick Start as glass plates with a gold edge that glow under the mouse, each clicking MM6's own.
  - Fixed: that screen was not recognised (it was looked for in the wrong buffer, which still held the title), so it
    stayed MM6's 4:3 picture with the title's painted sides beside it.

FILMS AND CREDITS FILL THE WINDOW; PEASANTS NO LONGER A SWORD; A STEADIER HUD (8.68)
  - MM6's films (the intro, the 3DO logo, the ending), its credits and loading pictures - the last of its own 4:3
    pictures - now fill any window shape: beside the sharp picture, the same picture enlarged over the whole window,
    soft and darker, moving with it (in a film every frame). No bars, nothing stretched or cut from the picture
    itself. [Display] BlurredSides = 0: the made marble sides as before.
  - Right after a map loads, MM6 has not yet put every monster's picture in place for the first second: the GPU world
    took the picture its number still pointed at, and the peasants came as a sword (render log: "drawn as 3LSWORD").
    Each frame's picture is now checked against the frame's own picture name and taken by name when MM6 has not got
    to it yet.
  - The HUD is kept up through a slow moment of the game (up to 4 s without new data, was 2 s) instead of dropping out
    for a moment.

FIXED: THE WHOLE GAME AT 4:3 (8.67)
  - Settings > MM6 DX9 > Aspect ratio had been set to 4:3: launch.exe then switched the display to a 4:3 mode
    (1920x1440 on a 2560x1440 screen) and everything - the world, the HUD, every screen - came out 4:3. That setting
    only ever served the Graphics Enhancer's world; without the Enhancer MM6 DX9 draws everything at the screen's
    own resolution and shape. So without the Enhancer it is now cleared on start (and the display mode it picked,
    and any resolution of another shape than the screen's), and the row is no longer in the settings to be changed
    by accident.

THE TITLE SCREEN DRAWN FOR THE WINDOW - ANY RESOLUTION, ANY SHAPE (8.66)
  - MM6's title screen is no longer MM6's 640x480 picture enlarged (8.64 / 8.65 only put something beside it, and in
    RTX mode it was simply stretched). It is drawn anew for the window, at its own resolution and shape, like the
    game menu, Load / Save, Create Party and the houses: the Enhancer's 16:9 painting behind it, as tall as the
    window, the dragon, logo and riders where MM6 has them; past 16:9 (21:9, 32:9) its painted sides drawn out
    smoothly to the window's edge, narrower (16:10, 4:3) cut round the middle, narrower than 4:3 marble above and
    below. NEW, LOAD, CREDITS and EXIT are new polished ovals drawn at the window's resolution - sharp at any size -
    over the painted ones, each clicking MM6's own button (its keys and the controller work as before).
  - MM6's new game screen (Create Party / Quick Start) the same way, when it shows.
  - Without the Enhancer's paintings: MM6's own title picture in the middle, its edges carried on outwards, the
    same new buttons. [Display] WideTitle = 0: MM6's own title screen.

THE TITLE SCREEN'S PAINTED SIDES AT ANY WINDOW SHAPE (8.65)
  - The Enhancer's 16:9 paintings beside MM6's title and new game screens (8.64) now fit any window shape. Up to
    16:9 (16:10, 5:4...) the painting is shown as it is, cut at the window's edge round MM6's screen in the middle.
    Wider (21:9, 32:9...) each side's painted part reaches the window's edge: next to MM6's screen at its own scale,
    drawn out smoothly towards the edge - no seam, nothing mirrored or repeated.

THE ENHANCER'S PAINTED SPELL BOOK, HUD BUTTONS AND TITLE SCREEN SIDES (8.64)
  - The spell book (MM6 DX9's own, 8.26) shows the Enhancer's redrawn spell pictures (all 99) on its cards, and its
    painted school medallions on the school rows; MM6's own pictures where one is missing.
  - The HUD: the plates under the minimap (quests, notes, maps, calendar, spell book, rest, quick reference...) carry
    the Enhancer's painted button pictures beside their names (lit when the mouse is over them), and the map's zoom
    buttons are its painted magnifiers.
  - MM6's title screen and its new game screen (Create Party / Quick Start): beside MM6's 4:3 screen the Enhancer's
    16:9 paintings of them - the dragon's mountains, the stone wall - carried on to the window's sides, instead of
    the made marble sides. MM6's own screen stays in the middle (its buttons in your game's language). Which screen
    is up is told from MM6's picture itself. Settings > Enhancer > Title screen's painted sides; [Display]
    PaintedMenuSides = 1 / 0.
  - The launcher copies these pictures from the Enhancer's Data folder into MM6_DX9_Assets\Hud and \Menus once,
    on your machine (hard links where the drive allows: no second copy on the disk).
  - Already MM6 DX9's own and kept as they are: the Enhancer's character screen, journal (quests, notes, map,
    calendar), houses, shops, chests, Escape menu, Load / Save and Create Party screens all have MM6 DX9 redraws
    (7.94 - 8.41) in its marble-and-gold style, so its versions of those are not brought over a second time. Its
    16:9 Load and Create Party paintings are not used: those screens are MM6 DX9's own layout, not MM6's 4:3 one.

DECORATIONS STAND ON THEIR FOOT; THE SECOND SPARROW CHIRP (8.63)
  - Sprite feet (the Enhancer's 47_SpriteFeet), without it: MM6 stands a decoration on the middle of its picture, so
    one whose foot is off to the side (a leaning bush, a sign on a post, a statue) circled its spot as you walked
    round it. Now the middle of its lowest visible pixels stands on the spot - for the flat pictures across the view,
    for the solid 3D decorations along their own fixed width. The trees made 3D and the Enhancer's 3D objects are
    built on their spot already and stay as they are. Clicks follow. Settings > Enhancer > Decorations on their foot;
    [Display] SpriteFeet = 1 / 0.
  - The sparrows chirp with both of the Enhancer's recordings in turn (BirdChirp2 and BirdChirp3; the launcher
    copies the second one to MM6_DX9_Assets\Sounds\birdchirp2.wav).

THE ENHANCER'S PAINTED BUFF MEDALLIONS AND CLOCK WINDOW; RTX REMIX RESTS BEHIND THE REGULAR PICTURE (8.62)
  - The party's spells on the HUD (8.59) now use the Enhancer's own painted medallions (fire, cold, electricity,
    magic and poison resistance, feather fall, water walk, fly, guardian angel, wizard eye) with the gold time band
    on their rims, and its small painted pins for the heroes' spells (bless, heroism, haste, shield, stoneskin) and
    torch light. The clock's day / night window is the Enhancer's painted one (a picture for every 15 game minutes).
    The launcher copies these pictures from the Enhancer's Data folder into MM6_DX9_Assets\Hud once, on your
    machine; without them the HUD keeps its own drawn ones.
  - RTX mode: while Select / Back shows the regular picture, RTX Remix is no longer given the world to trace
    underneath it (it was hidden anyway) - the graphics card only draws the regular picture. Back to RTX Remix's
    picture, the world returns from the next frame. Settings > Enhancer > RTX Remix under the regular picture;
    [Display] RegularViewSkipRtx = 1 (paused) / 0 (still traced).
  - An error in MM6 DX9's own script (MM6DX9Bridge.lua) no longer stops the game with MMExtension's error box: it is
    written to MM6_DX9_LuaErrors.txt in the game folder and the game goes on.
  - The Enhancer's deer: it never shipped them (its own deer are switched off and it has no deer pictures), so
    there are none to bring over.

THE FIELD OF VIEW; RTX MODE'S REGULAR PICTURE IN THE SAME VIEW (8.61)
  - The field of view (the Enhancer's 02_FOV), without it: Settings > Enhancer > Field of view - Original, Wide (x1.2
    across), Very wide (x1.4), Extreme (x1.65), at once, round the same centre and horizon. In RTX Remix's picture and
    the regular one alike, the game view over the whole window. Clicks, the crosshair and the right-click
    information land on what is drawn under the cursor: MM6 DX9's picking is drawn with the very same camera.
    [Display] FieldOfView = 0 .. 3.
  - Fixed: RTX mode's regular picture (Select / Back, 8.56) was drawn with MM6's own 640x480 view laid over the
    window instead of the whole-window view RTX Remix's picture uses - the world in it came out a little larger and
    shifted against where the clicks landed. It now uses the same camera.

HIRELINGS ON THE HUD, THE ENHANCER'S TERRAIN FIXES AND FIREPLACE FIRES (8.60)
  - The hirelings (the Enhancer's 34_Hirelings): their portraits in small gold rings on the HUD, between the last
    hero and the gold.
  - The Enhancer's terrain fixes (49_TerrainFixes), without it: two broken spots of MM6's outdoor height maps are
    corrected as the map loads - the needle sticking into the sky beside Castle Ironfist, and the tall cone island in
    New Sorpigal's south-east sea made a low rocky one. The ground, walking and collision alike; only where the map
    still holds MM6's original heights (a map changed by another mod is left alone).
  - Fireplace fires (66_FireplaceFire): in the dungeons whose camp fires stand in a fireplace (d02, d03, d07, d10,
    d17, t7) logs burn on an ash bed instead of the camp fire's ring of stones (the Enhancer's HD pictures), and the
    fires of d02 and t7 that sat a little below their hearth stand on it. Settings > Enhancer > Fireplace fires.
  - The Enhancer's book (quests, notes, maps, calendar) was redrawn by MM6 DX9 already.

THE ENHANCER'S HUD EXTRAS ON MM6 DX9'S OWN HUD: SPELLS, THE DAY / NIGHT DIAL, THE INDOOR MINIMAP (8.59)
  - The party's spells as small ivory medallions hanging at the lower left of the minimap's gold ring (the Enhancer's
    62_PartyBuffs): the party's (resistances, Feather Fall, Water Walk, Fly, Guardian Angel, Wizard Eye, Torch Light)
    and the heroes' (Bless, Heroism, Haste, Shield, Stoneskin - once each, however many heroes have it). A gold band
    round each one runs down with the time left; with the mouse over one its name and time left show beside it.
  - The clock has a day / night window (68_ClockDial): a half round with a gold rim between the 12 and the knob,
    the sun crossing it from 05:00 to 21:00 (highest at noon), the moon and a few stars at night, the sky coloured
    by the hour.
  - Indoors the minimap now shows the dungeon (60_AutomapLevels): the walls MM6 has mapped, each by its height
    against yours - your own floor in gold-white on top, floors above in warm colours, below in cool ones, fainter
    the farther away. Outdoors it is the area map as before.
  - All drawn in code in the HUD's own look (nothing of the Enhancer's artwork is used).

SUN SHADOWS AND SPLASHES ON THE WATER (8.58)
  - Sun shadows in the regular picture (the Enhancer's experimental 46_ModelShadows, rebuilt for the graphics card):
    every frame a shadow picture is made looking straight down the sunlight over 9000 units around you - the
    buildings (the rebuilt ones too), the 3D objects, trees and other decorations by their real outline, monsters
    and people - and laid on the ground. The shadows turn and lengthen with the sun through the day and are soft
    and faint under clouds or in rain; none at night. Only the ground takes them (a house never darkens its own
    sunny side).
  - Splashes on the water (13_WaterSplashes): rings where the raindrops hit the water around you, as many as the
    rain is heavy, and a splash - two rings and a spray of drops - where something falls into the water: an arrow, a
    spell, a dropped item.
  - Settings > Enhancer: "Sun shadows" and "Splashes on the water". Regular picture only (RTX Remix casts its own
    shadows).
  - Of the Enhancer's look, only the deer are left out: their pictures are not in the game's Data folder (put the
    Enhancer's MM6GraphicsEnhancer-Deer.bin there and say so, and they can come in the same way as the others).

THE REST OF THE ENHANCER'S REGULAR-MODE EFFECTS, ON THE GRAPHICS CARD (8.57)
  - The regular picture (the regular mode, and RTX mode's Select / Back picture) now also has the rest of the
    Graphics Enhancer's look, rebuilt for the graphics card:
      * cloud shadows: the shadows of the drifting clouds moving over the land and the buildings on partly cloudy
        days, offset by the sun's slant (none under a full overcast, in rain, or at night)
      * light shafts: streaks of sunlight from the sun, strongest when it shines through trees or past a roof's
        edge (the lens flare's occlusion check tells how much of it is hidden)
      * ambient occlusion: a soft dark band up the foot of every wall standing on the ground, the ground darker
        along the walls, and a soft shadow under each tree
      * morning mist: loose banks of mist lying in layers over lakes, ponds, bays and along the beaches at dawn
        (05:00 - 09:00, thickest about 06:30), slowly turning and drifting; not in rain or a storm
      * light around fires: a warm, flickering glow on the ground around campfires, cook fires, braziers and
        torches and a halo at the flame, stronger the darker it is, and now and then a few sparks rising
  - Each one has its switch in Settings > Enhancer. RTX Remix makes its own light, shadows and fog - in RTX Remix's
    picture these stay off.
  - Of the Enhancer's look, still not rebuilt: the sun shadows of buildings and trees (its experimental 46), splashes
    where things hit the water (13), and the deer (their pictures are not in the game's Data folder).

THE REGULAR PICTURE ON THE GRAPHICS CARD IN RTX MODE TOO; ITS EFFECTS; THE ENHANCER'S TREES (8.56)
  - Select / Back in RTX mode used to switch to MM6's own picture of the world, drawn by hand on the processor in
    pieces. Now it switches to the regular picture drawn by the graphics card: the same 3D world (buildings, 3D
    objects, real trees, grass, reeds, water, sky, wildlife) drawn on MM6 DX9's own Direct3D 9 device the way the
    regular mode draws it - no ray tracing - and laid over RTX Remix's picture under the interface. Clicks, the
    crosshair and the right-click information work as in RTX mode. Press it again for RTX Remix's picture.
    Settings > Enhancer > RTX mode's regular picture sets its size against the window (75 % by default; the picture
    goes to RTX Remix every frame, so 100 % is the sharpest and the slowest).
  - The Enhancer's regular-mode effects, rebuilt for the graphics card (the regular mode and RTX mode's regular
    picture; RTX Remix makes its own light):
      * dust and pollen drifting in the air by day, glinting brighter when you look towards the sun
      * fireflies at night: small groups over the land, wandering near the ground, glowing up and fading
      * the sun's lens flare when it is in view and not hidden behind a hill, a house or a tree
    Settings > Enhancer: "Dust, pollen and fireflies" and "Lens flare" switch them.
  - The Enhancer's trees: its tree proportions (15_TreeProportions) - each kind of tree up to its own real size
    (1.6 to 4 times MM6's), every tree 80-100 % of that by where it stands (always the same), MM6's size within 269
    units of a house or other structure, and beside a cobblestone road only as big as keeps its roots off the road.
    In both modes, on the real 3D trees too. Only the picture: walking and collisions are MM6's. Settings > Enhancer >
    Tree sizes (or [Display] LargeTrees = 0) for MM6's sizes.
  - Wildlife now also shows in the regular picture.

THE SOUNDS FIXED; THE REGULAR MODE ALWAYS ON THE GRAPHICS CARD (8.55)
  - The sounds of 8.46 - 8.54 (rain, thunder, surf, streams, ducks, birds) were badly broken: since Windows Vista a
    waveOut stream's volume is the whole program's, so each of them setting its own volume (and its side) many times
    a second pulled every other one - and MM6's own sounds and music - up and down with it. Now all of MM6 DX9's
    sounds are mixed into one stream (44.1 kHz stereo) whose volume is never touched: each sound has its own volume
    and side inside the mix, eased smoothly (no clicks), any PCM WAV played at its own rate. MM6's own sounds are
    left alone.
  - The regular mode (Mode: Normal - Direct3D 9) is now always drawn by the graphics card (the GPU world): MM6 no
    longer draws the world by hand there, whatever [General] GpuWorld says, and Select / Back no longer switches it
    to MM6's own drawing.

STANDING ALONE: THE ENHANCER'S WILDLIFE (8.54)
  - With the Enhancer off, the 3D world (RTX Remix / the GPU world) now has the Enhancer's wildlife, from its own
    pictures - real pictures standing in the world, lit by RTX Remix:
      * water lilies lying on ponds and lakes near the bank (never on streams or the sea) - always there
      * ducks on fresh water near the bank: drakes and females alone, in pairs and threes, a mother with a line of
        ducklings, now and then a flock of 8-15, each group paddling its own round and turning back at the shore
      * dragonflies at a third of the reed clumps: hovering, then darting to the next spot
      * sparrows pecking on open level ground (away from water, houses and trees), coming up out of view around you;
        walk near and they fly off steeply, away from you, and the place stays empty for 3-5 minutes
      * a small flock crossing the sky now and then
      * in the open sea, now and then, a whale breaching where you look
    The animals are out by day only (06:00-20:00) and not in the rain.
  - Their sounds: the ducks quack near their group, resting sparrows chirp, and a flutter when they take off - from
    the side they are on, following MM6's sound volume.
  - launch.exe takes the Enhancer's pictures into MM6_DX9_Assets\World (Birds.bin, Ducks.bin, Dragonfly.bin,
    Lily.bin, Whale.bin) and its recordings into Sounds (ducks.wav, birdchirp.wav, birdflutter.wav).
  - Settings > Enhancer > Wildlife (or [Display] Wildlife = 0) turns the animals off at once; the lilies stay.

SETTINGS IN THE GAME MENU; A CRASH IN THE SOUND FIXED (8.53)
  - The game menu (Esc) has a new Settings button under the other six. It opens every setting in that menu's own
    look - the marble wall, gold frames, gold lettering, the chosen row lit like the menu's buttons - at the window's
    full size, in RTX Remix too. The tabs, in order:
      * MM6 DX9      mode, display, resolution, frame rate, 3D world, controller cursor, pausing, intro videos ...
      * Enhancer     with the Graphics Enhancer installed: its settings, as before. Without it: the Enhancer's
                     features MM6 DX9 now makes itself - HD textures, 3D objects and buildings, grass distance, 3D
                     reeds, trees in the wind, waves, weather, weather sound, shore sound and the night's look
      * Controller, Combos, Keyboard   as before
    The mouse, the keyboard (arrows, Enter, < >, Tab, Esc) and the controller (D-pad, A, B, LB / RB) all work as on
    the other settings screen; Esc / B goes back to the game menu. Most Enhancer rows act at once (HD textures and
    the weather from the next start - the row says so). F11 / Back still opens the settings screen as before.
  - Fixed: a crash in Windows' sound driver (wdmaud.drv) a moment after a map loaded, from 8.52's shore sound. Each
    sound handed to Windows kept its playing details in a place that could move while it played; now they stay put.
    The thunder of 8.46 had the same flaw (rarely seen) and is fixed with it.

STANDING ALONE: THE SOUND OF THE SHORE (8.52)
  - With the Enhancer off, the world outdoors now sounds like the Enhancer's did near water:
      * the surf near the sea: the waves recording played through, a pause of 3 to 8 seconds, again
      * a stream near flowing water: one endless stream (each copy overlaps the next, so it never breaks)
    Louder the nearer you are (the surf from about 3000 units away, a stream from about 2200), from the side the water
    is on, turning as you turn. They fade in and out smoothly, quieter in heavy rain, silent indoors, on the menus
    and while loading, and they follow MM6's sound volume.
  - What is sea and what is a stream comes from the map itself: the sea is water joined to the map's edge (600 tiles or
    more), a stream is other water at most 3 tiles across. Lakes and ponds are quiet. The render log says how many of
    each the map has.
  - launch.exe takes the Enhancer's two recordings into MM6_DX9_Assets\Sounds as beach.wav and river.wav (put your
    own there under those names). [Display] ShoreSound = 0 turns it off. With the Enhancer installed, its own plays.

STANDING ALONE: THE ENHANCER'S 3D OBJECTS, PART 4 - WALL TORCHES AND THE COOK FIRE (8.51)
  - With the Enhancer off, the 3D world now also draws:
      * the dungeon wall torches: a 3D handle, holder and wall bracket, each turned to the wall behind it and with
        the arm as long as its distance from that wall. The flame stays the burning picture, lifted to where it
        burns on top of the handle.
      * the cook fire: a 3D tripod and kettle (turned with the decoration), its fire the camp fire's flames.
    The flame pictures are the Enhancer's flame-only frames (MM6_DX9_Assets\Textures\hd.sprites.lod). Where they are
    missing, the torch or cook fire stays its old picture.
  - Fixed: 8.50's bridges, docks, piers, wells, direction posts and sign gallows were never drawn - their data was
    read but not accepted (it has its shapes per length / height / layout, not one model). They are drawn now.
  - That completes the Enhancer's 3D objects.

STANDING ALONE: THE ENHANCER'S 3D OBJECTS, PART 3 - BRIDGES, DOCKS, PIERS, WELLS AND SIGNS (8.50)
  - With the Enhancer off, the 3D world now also draws, on every outdoor map where the Enhancer would:
      * the humped stone bridges and the long multi-arch bridges (the arch count follows the bridge's length)
      * the straight boat piers and the big harbour docks (piles that would stand on land are left out)
      * the small wells: new posts and roof in the well's own textures, the stone ring and the water stay
      * the direction posts (new arrow boards in the post's own board and post textures)
      * the hanging sign gallows, stand-alone or on a building (the sign board itself stays)
  - As before, each one is found by the Enhancer's own checks and only the 3D world changes - drinking from a well,
    reading a direction board or a shop sign, walking on a dock all stay MM6's own.

STANDING ALONE: THE ENHANCER'S 3D OBJECTS, PART 2 - NEW SORPIGAL'S REBUILT BUILDINGS (8.49)
  - With the Enhancer off, the 3D world now also draws the Enhancer's rebuilt buildings. Each one is found among the
    map's own buildings by the same checks the Enhancer makes (name, face count, size, the textures of a few known
    faces), so on any other map, or a changed one, nothing is touched:
      * the temple, the entrance gate, the tavern (both halves), the stable, the wall end, the general store
      * the bank, the smithy, the town hall, the castle (with both wings), the training hall, the tower
      * the armour shop, the mercenary guild, the harbour-road planters
      * the fountain basins and the peasant and plaster houses
  - The old parts the Enhancer replaces (roofs, gables, pens, posts) are left out of the 3D world only. MM6 keeps its
    buildings as they are, so doors, signs and their clicks, walls you bump into and the minimap all stay the same.
  - Textures the new parts borrow from MM6 itself are laid at their true size. The render log says how many buildings
    were rebuilt and how many old faces were left out. [Display] Objects3D = 0 turns this off along with part 1.

STANDING ALONE: THE ENHANCER'S 3D OBJECTS, PART 1 - SHIPS, BARRELS, KEGS, THE FOUNTAIN (8.48)
  - With the Enhancer off, MM6 DX9's 3D world (RTX Remix / the GPU world) now draws its 3D objects itself, from the
    Enhancer's own data (MM6_DX9_Assets\Objects, else Scripts\Modules) and textures (MM6_DX9_Assets\Textures, else
    Data). Each sits at its decoration, turned to it, with every face's texture laid the way the Enhancer lays it:
      * ships (on the water, turned to the ship decoration's direction)
      * barrels and kegs
      * New Sorpigal's fountain statue, its water streams flowing
    The decoration's flat picture is not drawn. It is still there for MM6, so clicking a barrel, walking into a ship
    and a decoration's light all stay as before.
  - The render log says which data was read, how many objects were placed, and any texture it could not find (that
    face is then left out). [Display] Objects3D = 0 turns it off. With the Enhancer installed, it places its own as
    before.
  - Next: the wall torches and the cook fire, then the rebuilt buildings, bridges, docks, wells and signposts.

STANDING ALONE: THE ENHANCER'S LOOK IN MM6 DX9'S OWN FOLDER (8.47)
  - launch.exe takes the Graphics Enhancer's look files into MM6_DX9_Assets once, so the game keeps its look with the
    Enhancer removed. It makes a hard link where the drive allows (no second copy on the disk), else a copy, and
    leaves the Enhancer's own files where they are:
      Textures\  its HD texture archives (*.bitmaps.lod), hd.sprites.lod, HDSprites.tsv, TextureToggle.tsv
      World\     Grass.bin, Reeds.bin (the 3D grass and reeds)
      Objects\   the 3D objects' data (*3DData.lua)
      Sounds\    rain.wav, heavyrain.wav, rain_indoor.wav, thunder*.wav
    MM6_DX9_launch.log says how many were taken.
  - MM6 DX9's 3D world (RTX Remix / the GPU world) looks in MM6_DX9_Assets first, then where the Enhancer keeps them.
  - The HD textures are on without the Enhancer: [Display] HDTextures = 1 / 0 decides (the Enhancer's TexturesHD
    setting no longer has to be on).
  - Your own files can go into the same folders (the READ ME there lists the names).

STANDING ALONE: THE WEATHER'S SOUND, AND A FOLDER FOR YOUR ASSETS (8.46)
  - Rain you can hear: the rain loop swells and fades with the rain, heavier rain in a storm, and thunder a moment
    after each lightning flash (louder in a strong storm). From inside it is quieter (or rain_indoor.wav). It follows
    MM6's sound volume, is heard only in the game, and goes quiet on MM6's main menu.
  - MM6 DX9 brings no sound files of its own. launch.exe makes the folder MM6_DX9_Assets\Sounds next to MM6.exe (with
    a READ ME). Put your own there: rain.wav, heavyrain.wav, rain_indoor.wav and any number of thunder*.wav
    (thunder1.wav, thunder2.wav ...), any PCM WAV. Without them, the same names in the game's Data folder are used
    (where the Graphics Enhancer keeps its own). [Display] WeatherSound = 0 turns it off. With the Enhancer
    installed, its own weather sound plays as before.

STANDING ALONE: MM6 DX9'S OWN NIGHT (8.45)
  - Without the Graphics Enhancer's Night System, MM6's own world fell back to MM6's original night: everything
    beyond the party's light at 13 % brightness, cut down to a few colours with a green cast. MM6 DX9 now makes the
    night itself, the same way the Night System did. MM6 darkens its world through each palette's shade rows; as MM6
    builds them they are kept, and by night rewritten into a moonlit version of each colour: slightly desaturated,
    a cool tint, dark tones lifted, rounded instead of cut down. They are blended in with MM6's own dusk (20:00-21:00)
    and dawn (05:00-06:00). By day and indoors MM6's rows are untouched. Every MM6 drawer reads these rows, so it
    costs nothing per frame.
  - [Display] NightLook = 0 MM6's original night, 1 dark, 2 medium (default), 3 bright. This is for MM6's own world;
    the GPU world and RTX Remix have their own night. With the Enhancer installed, its Night System does this as before.
  - Not yet rebuilt from the Night System: the star sky after midnight and the true-colour light around fires.

STANDING ALONE: MM6 DX9'S OWN WEATHER (8.44)
  - Without the Graphics Enhancer nothing decided the weather any more, so the world was always fair. MM6 DX9 now runs
    its own, the same kind of weather the Enhancer's New Weather System had:
      * once per game day and outdoor map it rolls: 6 in 10 days are rain days (snow and desert maps keep MM6's own
        weather)
      * a rain day is one arc in minutes of play: the day's sky, then clouds build, then rain that grows and eases,
        now and then a storm of about a minute with lightning, then it clears and stays fair for the rest of the day
      * it runs only while you play outdoors; resting or travelling past 2 hours ends it
      * the state goes into your savegame, so loading carries on where it was
  - The clouds, grey sky, fog, rain streaks, storm wind and lightning are drawn by MM6 DX9's 3D world (RTX Remix or the
    GPU world). There is no rain or thunder sound yet. [Display] OwnWeather = 0 turns it off. With the Enhancer
    installed, its weather still decides as before.

THE KEYBOARD CONTROLS PAGE IN THE NEW STYLE (8.43)
  - The page Options' Controls button opens (MM6's keyboard controls) is drawn anew on marble in a gold frame at the
    window's size. MM6's own words (each action and its key) and buttons keep their places on the page, scaled up as
    one, in the new fonts. Buttons light up under the mouse, and each one clicks MM6's own: choose an action, press
    its new key, as in MM6.
  - Before, the redrawn Options page stayed up over it: MM6 keeps the same screen number for both pages and only
    opens another dialog for the keyboard page. Which page is open is now told apart by that dialog.

CREATE PARTY FIXED (8.42)
  - The hero cards were too short: Speed, Luck and the skills ran out under them over the Class and Skills panels.
    Everything in a card is now sized from the card's height, so the portrait, name, class, seven statistics and
    four skills all fit inside it.
  - Class and Available Skills buttons took their neighbours' words too ("Knight Pal...", "Spear Leat..."). Each of
    MM6's words now goes to the one button it is centred on, so each button shows its own class or skill.

CREATE PARTY DRAWN ANEW (8.41)
  - Create Party is rebuilt from your recording of it, with nothing left of MM6's old page:
      * four hero cards: the face with arrows on either side, the name (click to rename), the class, the seven
        statistics and the four skills ("(choose a skill)" for an open one); the chosen hero has a gold frame and
        clicking a card chooses that hero
      * Class (Knight, Cleric, Sorcerer, Paladin, Archer, Druid, with the chosen hero's class lit up), Available
        Skills, and Bonus Points with - and + either side, then OK
  - Every word is MM6's own, read as MM6 writes it, and every control clicks MM6's own button for it. A statistic you
    click stays lit, so you can see which one - and + change.
  - Also fixed: the party table (quick reference, 8.34) stayed empty; its words were read but not handed on.

CREATE PARTY RECORDED (8.40)
  - 8.39 meant to record Create Party's buttons and words to MM6_DX9_dialogs.txt, but the game's per-frame events do
    not run before a game is started, so nothing was written. Now MM6's own text drawing triggers the recording, and
    the bridge script catches it from the start. Open Create Party, try a face, a class, a skill and a stat point, and
    the file has the page.

CREATE PARTY IN THE NEW FRAME (8.39)
  - MM6's Create Party page fills the window's height, smoothly enlarged, inside the marble and gold frame of the
    other redrawn screens. It is no longer a small 4:3 picture. Every click, the portraits' arrows, the classes, the
    skills, the bonus points, the names and OK act on MM6's own spot under the cursor.
  - Its buttons and words now also go to MM6_DX9_dialogs.txt, the groundwork for drawing the page completely anew.

JANICE IN THE TOWN HALL, FOR REAL (8.38)
  - From the town hall's dialog dump: Janice the clerk is one of the house's people (not MM6's shop keeper), and she
    is also the house's owner by name. Her name, which MM6 writes under her face, was taken for the page's head, and
    Frank Fairchild's name under his face was taken for a topic. The rows came out as Frank's face plus a "Frank
    Fairchild" topic. A name written right under a person's face is now that face's label only, so the town hall
    shows Frank Fairchild and Janice, each with their own picture. With nobody chosen, the head's portrait is the
    person with the owner's name (Janice).

THE RIGHT NAME AND FACE ON EVERY PERSON'S ROW (8.37)
  - In the town hall, Janice the clerk was missing and Frank Fairchild was shown twice: the rows took the names from
    the house's list of people by their order, and that list did not match what MM6 showed there. Each person's row
    now takes the name MM6 itself writes at that face. The portrait goes with that name: the person of that name, or
    the house's owner picture for the owner. A row never shows someone else's face; if no picture is found, it shows
    none.

NAMING SAVED GAMES (8.36)
  - The Save Game screen has a Name button between Save and Back. Choose a slot, press Name (or click the slot again),
    type the name, and Enter saves it under that name. Esc stops typing. A line above the list says which step you
    are on, and the name shows in the slot as you type. It is MM6's own naming, started for the chosen slot.

EMPTY SLOTS ON THE SAVE SCREEN (8.35)
  - The redrawn Save Game list showed only as many rows as there were saved games, so there was no empty slot to
    save a new game into. On Save, MM6 keeps all 40 slots by number, empty ones included, but its count holds only
    the saved ones. The list now always shows the 40 slots: the saved games under their names and the rest as
    "Empty", each one ready to save into.

DELETE ON THE LOAD SCREEN; OPTIONS AND THE PARTY TABLE REDRAWN (8.34)
  - Load Game: Delete sits in the row with Load and Back, on the same marble plate, with (Del) or (X) under it. It
    is no longer a separate box under the window. Asking "Delete this saved game?" happens on the screen itself
    (the screen dims, Delete / Keep plates). Del, X, Enter / A and Esc / B work as before, and the save still goes
    to the Recycle Bin.
  - Options (the game menu's Controls page) is drawn anew over the whole window, in the style of the game menu:
    Controls, Graphics Detail (Low / Medium / High), Turn Rate (16x / 32x / Smooth), Walk Sound and Show Damage,
    and Sound, Music and Voice volume as ten steps with arrows, plus Resume Game. It shows MM6's own settings, and
    every control clicks MM6's own button for it.
  - The party's quick reference (the table of level, class, HP, SP, AC, attack, damage, skills, condition and
    quick spell for each hero) is drawn anew as a table over the whole window. The words are MM6's own, caught as
    it writes them. Reputation and fame are underneath, with a Back button (Esc).

NO GREY BOX BEHIND THE MESSAGES (8.33)
  - Behind a redrawn message, the picture on the left was MM6's own frame, and MM6 had already drawn its grey box
    with the text in it. The box showed there first and then the text appeared in the right-hand panel. Now the
    left side shows the world as it was just before the message opened, kept from the game view. MM6's frame with
    the box is never used there, even before the words reach the panel. With the GPU world on (RTX Remix), MM6 has
    no picture of the world of its own, so a plain dark backdrop is shown instead.

MM6'S MESSAGES REDRAWN (8.32)
  - MM6's message boxes (screens 19 and 22) are now drawn in the same style as the houses, the rest screen and the
    spell book. MM6's own words go on the panel: the first short line is the title and the rest is the text,
    scrolled with the wheel. Each of the message's buttons is a row labelled with the words MM6 writes on it.
    A message with no button of its own gets "Back", which closes it with Escape as MM6 does. Only the message's own
    buttons are taken, not those of the screens under it.

INDOORS IN FULL RESOLUTION TOO (8.31)
  - Dungeons, caves and castles in MM6's own (regular) world were shown at MM6's 640x480 size, enlarged. Now MM6 draws
    them at the window's resolution and shape the same way as outdoors: in pieces of 640x480, each one a whole render
    of MM6's indoor renderer with its own piece of the projection (its tables hold 480 rows, so each piece gets the
    full 640x480 view). Walls, floors, monsters, items and the light sparks all come out sharp; a wide screen sees
    more to the sides. The number of rows of pieces follows the frame rate as outdoors (8.30), and clicking, the
    right-click information and the crosshair hit what is shown. [Display] RegularWorldHD = 0 turns it off.

THE REGULAR WORLD FASTER: AS MANY PASSES AS THE FRAME RATE ALLOWS (8.30)
  - MM6's own (regular) world at the window's resolution is drawn by MM6 in pieces of 640x480, one whole MM6 render
    each: at 2560x1440 that was 12 a frame - about 12 frames a second outdoors. The picture is now a whole number of
    rows of pieces high (480, 960, 1440) and as wide as the window's shape wants, and the number of rows follows the
    time they take: starting at 2 (6 pieces at 16:9), fewer when the frame rate falls under about 30, more when there
    is time to spare. The window still gets the whole picture, enlarged.
  - [Display] RegularWorldPasses = 1..4 in MM6_DX9.ini fixes the rows instead (4 = the sharpest, the slowest).

THE LEFT STICK SORTS (8.29)
  - Pressing the left stick in on the backpack did not sort it, nor did the right stick identify: the bridge script
    ran those two before it had looked up the hero they were for. Both work now.

A CROSSHAIR AND A LOCKED MOUSE; THE BACKPACK ON THE CONTROLLER (8.28)
  - In the game view the cursor is hidden and kept on the middle, a small crosshair shows there (as in Morrowind),
    and the mouse looks around; with the controller the same - the right stick looks, the cursor stays on the
    crosshair, so A / a click hits what is in the middle. P unlocks the cursor (shown, free) and locks it again (the
    middle mouse button and Caps Lock still do the same).
  - The backpack with the controller: X wears / uses the item, A picks it up to move or mix it (A again puts it down
    or mixes it into the potion under it), the left stick pressed sorts the backpack, the right stick pressed tries to
    identify the item (the hero's Identify Item skill against the item's difficulty).
  - An item's details show what it does in numbers: a weapon's damage (2d4+3), armour's armour class.

CHESTS: CHEST AND BACKPACK SIDE BY SIDE; GOLD TO THE GOLD (8.27)
  - The chest page shows the chest and the hero's backpack side by side. Drag an item from one to the other (or
    within the backpack to move it); a click moves an item across - a chest item into the backpack, a backpack item
    into the chest (the first place it fits). The dragged item follows the mouse.
  - Controller: X on the chest page takes everything ("Take all (X)").
  - Gold taken from a chest (one item or Take all) goes to the party's gold, not into the backpack as an item; the
    same for gold someone gives you in a house (it used to be put away into the pack).

THE SPELL BOOK REDRAWN (8.26)
  - The spell book is drawn anew: the open school's eleven spells on a parchment spread (with the book's fold), each
    with MM6's own spell picture from icons.lod (FIRE001..., AIR..., WTR..., EARTH..., SPRT..., MIND..., BODY...,
    LITE..., DARK...), its name and spell points, the quick spell marked; spells not learnt are a faint empty place.
  - The panel: the schools the hero has spells in, each with its emblem (the open one marked) - a click opens that
    school (the hero's own spell book page) - then "Set as Quick Spell", "Cast Spell" (MM6's own buttons) and Leave.
  - A click on a learnt spell is MM6's click on that spell: choosing it, casting it, as in MM6. The party's cards
    below switch whose book it is.

QUESTS, AUTO NOTES, MAP, CALENDAR REDRAWN (8.25)
  - MM6's Info screen is drawn anew in the same style: the page's name as the title (Current Quests, Auto Notes, the
    map's name, Calendar), the party's cards, gold and food, "Leave".
  - Quests and auto notes: the party's own, read from the game (its quest and note bits and texts), written on a
    parchment page, each with a small gold mark; the mouse wheel scrolls a long list (a bar shows where).
  - Map and calendar: MM6's own map / calendar picture, enlarged and denoised, its buttons where they were.

NO WORLD THROUGH PORTRAITS; WORDS BELOW THE TOPICS; STABLES; REST WITH MOUNTAINS (8.24)
  - The world showed through portraits and pictures on every redrawn screen: RTX mode looks for the menus' see-through
    colour (purple / magenta) in every frame, and a portrait's purple background, a gown, took it. MM6 DX9's own
    redrawn screens are solid now - nothing in them is see-through.
  - What a person says is no longer a box like a button at the top: it sits below the topics, down to the gold line,
    with a thin gold rule above it, and scrolls with the mouse wheel when it is long (a thin gold bar shows where).
  - MM6's grey text box no longer shows on the picture: talking in the street (no clear picture of the place yet),
    the picture above the box is shown, enlarged to fill.
  - Stables and boats: a journey's words ("Travel Cost 25 gold", "2 days to Castle Ironfist") are one row; when the
    owner is the only person there they are only in the head ("Aaron the Stablemaster" under the house's name).
  - Rest as MM6's: a sky by the hour - night with stars, warm dawn and dusk, blue day - the sun or the moon on its arc
    going down behind three ranges of mountains, the time large with the date; it all moves while you rest or wait.
    No stray portrait in its head any more.

TEMPLES: NAMES IN THE HEAD, HEAL AND DONATE AS THEIR OWN ROWS (8.23)
  - The house's name ("New Sorpigal Temple") and its owner's ("Joshua the Healer") were rows: MM6 writes them on its
    panel among its buttons. They are recognised by the game's own house list now and go to the head, as title and
    subtitle; the owner's row is the person with the portrait.
  - Heal had no row (MM6 writes no words on it when nobody needs healing): MM6's house topics are known by their
    action and topic number, so a topic without words gets its own name - Heal and Donate are two separate rows.

REST AND "ENTER ...?" REDRAWN; THE RING GONE EVERYWHERE (8.22)
  - The controller's right stick looks around in the game view: left / right turns the party, up / down tilts the view
    (as the mouse look does), instead of moving the cursor. [Controls] PadLook=0 in MM6_DX9.ini: the cursor again.
  - No more pictures written next to MM6.exe: MM6_DX9_pick1..6.bmp (the picking buffer on every click) and
    MM6_DX9_hud.bmp are gone - they were for finding faults that are fixed. (Old ones can be deleted.)
  - Rest drawn anew: the sky at the hour (night with stars, day blue), the sun or the moon on its arc over the ground,
    the time large with the day, month and year; the panel: Rest & Heal 8 Hours, Wait until Dawn, Wait 1 Hour, Wait 5
    Minutes, Leave - each tied to MM6's own button (its actions 97, 109, 96, 95, 167), the party's cards below.
  - MM6's question at a dungeon or place ("Enter Abandoned Temple?") drawn anew: the place's own picture large, its
    name and description in the panel, "Enter ..." and "Leave" (MM6's actions 411 / 412).
  - MM6's gold ring round the chosen hero's portrait is off on every screen (its size is ignored by MM6 - it came out
    huge over the party, in the spell book too).

THE NEXT SCREENS: WHAT MM6 HAS ON THEM, WRITTEN DOWN (8.21)
  - The screens still MM6's own - Quests / Autonotes / Map / Calendar (3), Rest (5), the spell book (8), MM6's
    questions ("Enter ...?", 18) and messages (19, 22) - have their buttons and words written to MM6_DX9_dialogs.txt
    next to MM6.exe, as the houses' were, so they can be drawn anew from what MM6 really has on them.

SHOPS LOOK LIKE SHOPS; GIFTS GO INTO THE PACK (8.20)
  - Buy is drawn as the shop itself, in code: a wall of dark upright planks; in a weapon shop the weapons lie on a
    long wooden table (long ones turned on their side, a shadow under each); in an armour shop body armour and cloaks
    hang on wooden stands (post, shoulders, foot) with helmets, shields, gloves, boots and the small things on a shelf
    above; other shops put their goods on shelves. The item under the mouse is framed in gold and named under the
    picture; MM6's price shows in the panel; a click buys it as before. The furniture is drawn once and kept.
  - An item a person gives (a quest's reward) landed on MM6's mouse, with nowhere to put it on the redrawn screens: it
    goes into the chosen hero's pack (or whoever has room) after a moment - MM6's own putting away.

PEOPLE'S PORTRAITS BESIDE THEIR NAMES (8.19)
  - The rows of the people in a house (the owner, whom MM6 names by title - "Innkeep" - and the others by name) show
    each person's portrait beside the name.

SHOPS REBUILT: BUY, SELL, IDENTIFY, REPAIR DRAWN BY MM6 DX9 ITSELF (8.18)
  - Buy (standard and special): no picture of MM6's shelves any more - the shop's goods as cards (picture and name),
    read from the game's own shop lists. Each card is tied to the spot MM6 put that item on its shelf (MM6's picking
    buffer holds the shelf slot under each item, read every frame): pointing at a card shows MM6's price in the panel,
    a click buys it through MM6's own buying.
  - Sell, Identify, Repair: the chosen hero's pack as a 14 x 9 grid drawn anew (broken items framed red, unidentified
    ones violet, the item under the mouse named under the grid). Each cell is tied to MM6's own cell: MM6's price in
    the panel, a click sells / identifies / repairs as in MM6. A click on a party card switches whose pack it is.
  - MM6 keeps doing the buying, selling, prices and rules - nothing of them is guessed, so saves stay as MM6 makes them.

HOUSES: NO OTHER PLACES' PEOPLE, NO WORLD BETWEEN PAGES (8.17)
  - The tavern's Andover and Maria showed at the Knife Shoppe: MM6 leaves the last house's people in its list and
    only says how many slots are filled (0x53CB60); only those are read now.
  - On opening a shop its topics (Buy, Sell...) went into the head as small lines for a moment, before MM6's buttons
    were known: the panel waits for the buttons now.
  - MM6 shows its game view for a frame or two between a house's pages and as it opens one: the world flashed
    through. The redrawn picture stays over those frames (up to 0.25 s while the house is still open).
  - A page with no exit of MM6's own found (the shelves of Buy) gets a "Back" row (Escape, as in MM6).

HOUSES: NO OLD SCREENS OR OTHER PLACES' FACES FLASHING UP (8.16)
  - For a moment while a house opened, MM6's own 4:3 house screen (its party band with the faces, the huge ring) went
    to the screen over the world: in RTX mode the frame was handed to DxWrapper as it was. A redrawn screen is now
    always MM6 DX9's own.
  - Going from one place to the next, the last place's people and faces showed in the new one until its words came:
    the panel only shows the words of this house and this page of it (empty for that moment).
  - Switching shop pages (the forge, the shelves, Sell's packs) or heroes showed the last picture a moment before the
    new one: the enlarged picture is shown only when it is of the picture on screen, a plain one until then.
  - When MM6 has no frame ready, the last picture stays instead of MM6's own screen.

HOUSES: THE SOUND NO LONGER BREAKS UP (8.15)
  - The tavern's sound cut in and out: the redrawn house screen held up each of the game's frames - the whole window
    redrawn every frame, and the scene's denoise and enlargement (tens of milliseconds) done on the game's own thread
    whenever the film moved - so MM6 fell behind feeding its sound.
  - The enlargement now runs on a thread of its own (the game's thread only hands the picture over and shows the
    newest finished one), the panel is laid out only when its words change and drawn only when they or the row under
    the mouse change; each frame only the scene is copied in.

HOUSES: THE RING IS GONE FOR GOOD (8.14)
  - The white arc over the scene's bottom left was MM6's gold ring round the chosen hero's portrait, drawn huge. 8.12
    set its size to 0, which MM6's sprite drawer ignored. Now MM6's ring drawing is skipped outright in houses and
    conversations (its jump at 0x435445 made unconditional while such a screen is up, restored after).
  - Choosing whom to talk to shows the owner's portrait in the head.

HOUSES: FILL PACKS BACK, THE GREY BOX GONE FROM THE PICTURE (8.13)
  - "Fill Packs" landed in the head under the innkeeper's name: its line fell between two of MM6's buttons. Every
    line below the first button is a topic now.
  - The picture behind a person's answer kept MM6's grey text box: MM6 draws the box a moment before its words reach
    the panel, and that frame was kept as the "clear" one. A frame counts as clear only after 0.4 s with no words.

HOUSES: EVERY TOPIC ITS OWN ROW, NO RING, ONE SCREEN (8.12)
  - MM6 writes a house's list of topics in one go, blank lines between them; 8.11 made one row of the tavern's four.
    Each topic is its own row now, tied to its own MM6 button in MM6's order (faces of the people first, then the
    topics, the exit as "Leave").
  - MM6's gold ring round the chosen hero's portrait (a portrait the redrawn screen no longer shows) poked through the
    scene as a white arc: it is off in houses and conversations.
  - The old marble layout of 8.05 never shows any more, not even for a moment while a screen's words arrive: the
    redrawn screen stays, with the last words or an empty panel.

HOUSES: THE SCENE UPSCALED AND DENOISED, THE WORDS OFF THE PICTURE (8.11)
  - The house's film or picture is no longer simply stretched: it is smoothed first with an edge-keeping filter (the
    film's block noise and dithering softened, edges kept), then enlarged with a bicubic (Catmull-Rom) filter to the
    window. Redone only when the picture changes.
  - What the person says (a topic's answer, the town hall's news) no longer sits over the picture in MM6's grey box:
    it is in the panel under the person's name, in the character screen's lettering, and the scene behind it shows the
    last clear picture of the place. In shops the shelves stay live (you pick the items there).

HOUSES BUILT ANEW - NOTHING OF MM6'S PANEL OR BAND LEFT (8.10)
  - Nothing of MM6's own house layout is shown any more: no caption pictures, no exit arrow, no party band.
  - Every topic is its own row with MM6's words (8.09 still joined the tavern's four into one and showed MM6's
    caption pictures above them). Rows of people to talk to show their portrait and name.
  - The party under the scene as the character screen's cards: face, name, condition, hit and spell point bars, the
    chosen hero lit in gold; a click on a card chooses who buys, heals, learns (MM6's own choose-a-hero action).
  - Gold and food above "Leave".
  - The shop's scene (the shelves you pick items from) stays: that is the place itself, not MM6's layout.

HOUSES IN THE CHARACTER SCREEN'S STYLE (8.09)
  - Houses, shops and conversations now look like the character screen: black glass edge to edge with the thin gold
    frame and gold corners, the scene and the party band in thin gold frames, the person's portrait in a gold-edged
    card with the house's name in gold italics and the person beside it, a gold rule, then one dark rounded row per
    topic in Palatino - lit and framed in gold under the mouse - and "Leave" at the foot of the column.
  - Cleaned up: every topic gets its own row (8.08 put all four tavern topics in one box and showed MM6's own
    captions again below it), MM6's old exit arrow is a "Leave" row, and a click on a row goes to the exact spot
    of MM6's caption.

HOUSES: THE TOPICS ARE BACK (8.08)
  - 8.07 showed only the house's name and no topics: it counted MM6's open dialogs one short (MM6 keeps the count
    less one), so it found none of the house's buttons, and it read MM6's words 2000 bytes at a time, past their end,
    so all but the first line were lost (and MM6_DX9_dialogs.txt filled with junk). Both fixed: the topics come from
    the house's own dialogs, the words end where MM6's end.
  - If no buttons are found, the panel is MM6's own again (8.05's way) rather than empty.

HOUSES, SHOPS AND CONVERSATIONS: THE RIGHT-HAND PANEL DRAWN ANEW (8.07)
  - The panel of every house, shop, temple, tavern, bank, guild, training hall and conversation is now drawn anew:
    MM6's own words - every topic with its price, the person's name and title, MM6's messages - are caught from MM6's
    text functions as it writes them and set in new gold lettering on new gold-framed plates, the person's portrait
    comes from MM6's icons.lod, and each plate still clicks MM6's own button, so everything works as before.
  - A button with no words (a person's face to choose, a picture button) keeps MM6's own picture on its plate.
  - The house's scene (the shelves, the person) stays large on the left, the party band below.
  - 8.06's record was empty because houses keep their buttons in another dialog than the one it read; fixed. The
    record (MM6_DX9_dialogs.txt) now holds the buttons and words of each new state, for fixing what may still be off.

HOUSES, SHOPS AND CONVERSATIONS: MM6'S OWN DATA WRITTEN DOWN FOR THE REDRAW (8.06)
  - To redraw these screens from MM6's own data (not pieces of its picture), the bridge script writes down what each
    one holds - the house screen, the person and their topics, every button (action, parameter, place, hint) - to
    MM6_DX9_dialogs.txt next to MM6.exe, once per new state.

HOUSES, SHOPS AND CONVERSATIONS LAID OUT ANEW (8.05)
  - The house's picture (the shop's shelves, the person, their words under it, the house's film) is shown large on
    the left at its own shape; MM6's right-hand panel is taken apart: the person's face and name on one plate, then
    every one of its buttons - the topics (Buy, Sell, Learn skills, Beg, Threat...), the people in the house, Exit -
    on its own gold-framed marble plate down the right, as large as the window allows and lit under the mouse; the
    portraits and status line under them. Every part maps back to its own spot of MM6's screen, so buying, selling,
    the topics and the people work exactly as in MM6 (the buttons are found on MM6's screen as it is - nothing guessed).

CHESTS ARE A PAGE OF THE ONE SCREEN (8.04)
  - Opening a chest opens MM6 DX9's screen on a new "Chest" page (MM6's chest screen is closed at once, the game
    paused): the chest's grid at its own size with every item's picture, a details panel (name, value, notes), and
    "Take all". A click (or Enter / A) on an item puts it straight into the chosen hero's backpack (Tab / LT RT picks
    the hero; "No room in the backpack." when it does not fit); the other pages - the backpack, the doll - are there
    too, so taking and wearing are one place. The bridge script moves the items in MM6's own data. Esc closes it and
    the game goes on.

ONE CHARACTER SCREEN - MM6'S IS CLOSED, NOT HIDDEN (8.03)
  - When MM6 opens its character screen (a portrait, the Inventory key, its right-hand panel), MM6 DX9's character
    screen takes over and MM6's own is closed at once - there is nothing of MM6's under it any more. The game is
    paused by the bridge script (MMExtension's own pause) while MM6 DX9's screen is up and goes on when it closes
    (Esc). Everything on it - the hero, wearing, taking off, using, mixing, moving items - is done in MM6's own data
    by the bridge script, so MM6's screen is not needed for any of it.

ONE CHARACTER SCREEN, EDGE TO EDGE (8.02)
  - The character screen is one screen now: it fills the whole window edge to edge (no panel floating over a
    background), and there is no separate classic screen any more - what it was for, moving items in the backpack,
    is done here: right click (or M, or X on the controller) holds an item, a click on an empty spot moves it there
    (a click on a potion mixes a held potion into it). The move is done in MM6's own backpack by the bridge script.
  - launch.exe installs MM6DX9Bridge.lua into Scripts\General itself whenever it starts (when the copy there differs
    from the one inside launch.exe) - nothing to copy by hand.

THE CHARACTER SCREEN REPLACED IN THE GAME ITSELF (8.01)
  - MM6's own drawing of its character screen (MM6.exe 0x4173D0) is no longer done while MM6 DX9's character screen
    is on: the bridge script takes that routine over, MM6 DX9's screen is drawn in its place and takes its mouse.
    MM6 still keeps the screen's state (the game stays paused, the chosen hero and page) and does everything asked
    of it (wear, take off, use, mix) with its own code.

THE REDRAWN CHARACTER SCREEN IS THE ONLY ONE SHOWN (8.00)
  - MM6's own character screen showed while the redrawn one was not ready yet (it waited for the party from the
    bridge script) - so the old one was seen. Now MM6's character screen is never shown while the redrawn one is on:
    until the party data is there (a moment), the marble wall with "Opening the character screen..."; then the
    redrawn screen. The party is asked for the moment MM6 opens its screen. The render log says when it was shown
    or what it waited for ("Character screen: ...").

MM6'S SCREENS REDRAWN - 4: THE CHARACTER SCREEN (7.99)
  - MM6's character screen is replaced by MM6 DX9's own, drawn for the window's shape (its layout spreads over any
    width) into the game's own picture, over the marble: the party down the left (portrait, HP / SP, condition - a
    click picks the hero), and the pages Stats, Skills, Inventory (the backpack's 14 x 9 grid with every item's
    picture and a details panel, the worn items beside it), Equipment (the paper doll dressed exactly as MM6 does)
    and Awards. Wearing, taking off, using (potions, scrolls, books) and mixing go through MM6's own code (the bridge
    script). Esc closes it (and MM6's), Tab / LT RT the hero, PgUp PgDn / LB RB the page; C / Y shows MM6's own screen
    instead (laid out as 7.98).
  - [Display] WideCharacter=0: MM6's own character screen (7.98's layout).

MM6'S SCREENS REDRAWN - 3: CHARACTER PAGES, HOUSES, SHOPS, CONVERSATIONS, CHESTS (7.98)
  - These screens are MM6's own, with everything on them live (the inventory and dragging items, the shelves, the
    topics, the chest's grid), so they are laid out anew for the window instead of redrawn: MM6's screen in two parts
    - its top (the page or the house's picture with its right-hand panel - together almost exactly 16:9) as wide and
    tall as the window allows, and its bottom band (portraits, status line) under it - both at their own shape, new
    marble and gold frames round them. Every point maps back to the same spot of MM6's screen, so everything works
    exactly as in MM6. The render log says how each was laid out ("Wide menus: MM6's screen ...").

THE GAME VIEW'S HUD: MM6'S RIGHT-HAND BUTTONS AND ITS STATUS LINE (7.97)
  - MM6's right-hand panel (its books and round buttons - quests, notes, maps, calendar, cast spell, rest, quick
    reference, ...) is now on MM6 DX9's HUD as a column of gold-framed plates under the minimap. They are found on
    MM6's own panel as it is: each plate carries MM6's own name for the button and does MM6's own action (put into
    MM6's queue), so nothing is guessed and mods' buttons come along. The render log lists them.
  - MM6's status line - the name of what is under the mouse or the crosshair, and its messages ("You found 20 gold")
    - is shown on a plate over the portraits.

MM6'S SCREENS REDRAWN - 2: LOAD GAME AND SAVE GAME (7.96)
  - Load and Save (from the game menu and the title's Load) are redrawn for the whole window: a tall list of every
    saved game on the left (more rows than MM6's page; the mouse wheel and the arrows scroll it), the chosen game's
    picture large on the right (read from its save file) with its name and place under it, and Load / Save and Back
    at the bottom. Choosing a row is MM6's own choosing (the row is put on MM6's page and chosen there): clicking the
    chosen row again loads it (Load) or starts typing its name (Save), as in MM6; the name being typed shows in the
    row. Load / Save and Back are MM6's own tick and cross (found on MM6's screen as it is, not guessed). Keys and the
    controller still work on MM6's list - the redrawn one follows it.

THE REDRAWN GAME MENU'S BUTTONS WORK (7.95)
  - 7.94's buttons did nothing and did not light up: MM6 takes its menus' mouse position from the window's mouse
    messages, and only its GetCursorPos was moved. Now every mouse message over a redrawn screen carries the point of
    MM6's own button under the new one (or a spot with no button), and the hover is followed from the messages as
    well. The render log names each click ("Wide menus: click at ... -> MM6's ...").

MM6'S SCREENS REDRAWN FOR ANY SCREEN SHAPE - 1: THE GAME MENU (7.94)
  - MM6's screens are fixed 640x480 pictures with their buttons where MM6's code has them, so they are being redrawn
    one by one at the window's own size and shape - new artwork in MM6's style (veined grey marble, gold-framed
    plates, gold lettering), made in code - with every new button tied to MM6's own: the mouse over a new button is
    handed to MM6 as the middle of the old one, so MM6 does exactly what it always did (keys and the controller too).
  - First: the game menu (Escape - Resume, Controls, New, Load, Save, Quit), over the whole window. Next: Load /
    Save, the right-hand game buttons, the character pages, houses and shops.
  - [Display] WideMenus=0: MM6's own screens (4:3, with the side artwork).

NEW SIDE ARTWORK FOR MM6'S SCREENS ON A WIDE DISPLAY (7.93)
  - Beside MM6's 4:3 screens (menus, houses, shops, character pages...) the window now shows new artwork in the style
    of MM6's interface: a grey veined marble wall with a fluted marble pillar - capital and base with gold bands - and
    a gold trim along the screen's edge, darker towards the window's edge; the right side is the left one mirrored.
    It is drawn by MM6 DX9 itself (made in code at the window's size - sharp at any resolution, no files added, nothing
    taken from the game).
  - [Display] MenuSides=3 (this, the default), 2 = the screen's own edge mirrored (7.92), 1 = the screen stretched and
    darkened, 0 = black.

MM6'S SCREENS CARRIED ON TO THE WINDOW'S EDGES IN THEIR OWN STYLE (7.92)
  - The sides beside MM6's 4:3 screens are now filled with the screen's own edge - its stone pillars and marble -
    carried on outwards, mirrored strip by strip and a little darker towards the window's edge, so a wide window is
    filled in the screen's own style instead of black bars or a stretched copy. It is made live from the picture the
    game shows (every screen gets its own), so it works for every menu, house, shop and page and with any mod's art;
    no artwork is copied or shipped. The buttons and text stay where MM6 has them, at their own shape.
  - [Display] MenuSides=2 (this, the default), 1 = the screen stretched and darkened (7.91), 0 = black.

MM6'S OWN SCREENS AT THEIR OWN SHAPE ON A WIDE DISPLAY (7.91)
  - Menus, the title, Load / Save, the character pages, houses, shops, conversations and chests are MM6's 640x480
    pictures. Stretched over a 16:9 window their text, faces and pictures came out a third too wide. They are now
    shown at their own 4:3 shape, as tall as the window (any resolution), centred; the sides get the same screen
    stretched and darkened instead of bare black bars. Clicks map to the same spot of the screen; a click on the
    darkened sides does nothing. In RTX mode the path-traced world still fills the whole window behind in-game menus.
    Also with the GPU world off (MM6's own world): its screens now go the same way.
  - [Display] MenuAspect=0 stretches them over the window as before; MenuSides=0 leaves the sides black.

WALLS AND GROUND AT THE RIGHT SCALE IN MM6'S OWN DRAWING (7.90)
  - The Graphics Enhancer's texture archive (Data\zz_MM6GraphicsEnhancer-Test.bitmaps.lod) holds every texture at 4
    times MM6's size, and the enhancer changes MM6's own drawing to match. The game loads that archive whether the
    enhancer runs or not: without it, every wall and ground tile showed a quarter of its 4x picture - blown up and
    glitchy. While the enhancer is off ([General] Enhancer=0) launch.exe now keeps the archive from the game, renamed
    to ...bitmaps.lod.mm6dx9 (nothing deleted; MM6 DX9's GPU / RTX world still reads it from there), so MM6 draws its
    own textures at their own scale. Switched back on, the archive gets its name back.

TREES, PLANTS AND PEOPLE AT MM6'S SIZE IN ITS OWN DRAWING (7.89)
  - The HD sprite archive in Data is loaded by the game too: its pictures are 2 - 4 times MM6's size, and MM6 draws a
    sprite at its picture's size times its frame's scale - trees, flowers and people came out 2 - 4 times too big
    next to the houses. The Graphics Enhancer used to lower those scales; without it nothing did. Each frame's scale
    in the game is now set so the sprite is MM6's own size again (MM6's scale x MM6's picture size / the loaded
    picture's size); the sharper picture stays. The render log says how many ("Sprites in MM6's own drawing: ...").

MM6'S OWN WORLD DRAWN AT THE SCREEN'S RESOLUTION AND SHAPE (7.88)
  - 7.87 only enlarged MM6's small 3D view: blocky, and the top and bottom cut off. MM6's software renderer has its
    640x480 size built into about 130 places, so its buffer cannot simply grow. Outdoors MM6 now draws the world
    several times per frame, each time one 640x480 piece of a big picture the size and shape of the window (its
    focal length made larger and its projection centre moved for each piece), and the pieces are put together:
    2560x1440 is 12 pieces. The picture keeps MM6's own up / down view and widens to the screen's shape, so a wide
    screen sees more to the sides; nothing is stretched or cut, every pixel drawn by MM6 itself. MM6's own picking
    gets the same picture made small, so clicks hit what is under the cursor; the right-click information works.
  - It costs processor time (every piece is a whole MM6 render). [Display] RegularWorldScale=50 (percent) draws the
    picture at half the window's size - a quarter of the pieces; RegularWorldHD=0 turns it off (7.87's enlarged view).
  - Indoors MM6's renderer keeps tables of 480 rows: indoors stays as in 7.87 for now. The render log says what was
    drawn ("Regular world in full resolution ...", with the time it took).

MM6'S OWN WORLD AT THE RIGHT PROPORTIONS ON A WIDE SCREEN (7.87)
  - With the GPU world off (Select / Back), MM6 draws the world itself into a 4:3 box of its 640x480 picture, and that
    picture was stretched over the whole 16:9 screen: people and buildings came out a third too wide. Now MM6's 3D view
    is scaled the same both ways so it covers the whole window - nothing is pulled sideways; a little of its top and
    bottom is left out instead - with MM6 DX9's own HUD over it, as in RTX mode. Clicks are mapped to the same spot of
    MM6's view, so what is under the cursor is what gets clicked. Holding the right button shows MM6's own frame (its
    information boxes) as before. [Display] RegularWorldFill=0 in MM6_DX9.ini goes back to the stretched picture.

CONTROLLER SELECT / BACK SWITCHES RTX AND REGULAR AGAIN (7.86)
  - 7.79 had stopped Select / Back from switching the world when the Graphics Enhancer isn't installed. It switches
    again as before: on = the RTX world over the whole screen, off = MM6's own regular picture (MM6 draws its world
    and does its own mouse picking). The render log says "GPU world: switched on/off with the controller's Select /
    Back".

CLICKS USE THE VIEW ON SCREEN, NOT AN OLD PICTURE (7.85)
  - 7.84's six pictures were all the same view wherever the party stood: GrayFace's patch keeps its own copy of MM6's
    picking buffer and puts it back right after the world is drawn (MM6 at 0x4352A5 outdoors, 0x4371C3 indoors).
    That copy is from the last time MM6 drew the world itself, so every click was looking at that old picture and
    landed on whatever happened to be there. The bridge script now writes ddraw.dll's picking (made for the view on
    screen) back right after GrayFace's copy, at both places. The render log counts it ("picking put back after
    GrayFace's old copy N times"); the pick pictures should now change with the view.

PICKING PICTURE ON EVERY CLICK (7.84)
  - 7.83's pictures show MM6's picking buffer now laid out like the screen (the camera it was made with is the
    screen's own, a few hundredths of a second old). Every click in the game view now saves it, the last six kept as
    MM6_DX9_pick1.bmp ... MM6_DX9_pick6.bmp (the render log says which click wrote which), so a click on a door or a
    person can be checked against a screenshot of the same moment.

WHAT MM6 FINDS UNDER THE MOUSE - SHOWN AS A PICTURE (7.83)
  - 7.82's log: MM6 now finds something under its mouse, but always the same thing - one face of one building
    (model 28, face 4: the crate), wherever the crosshair points. The first click in the game view now saves MM6's
    picking buffer as MM6_DX9_pick.bmp next to MM6.exe (and the second as MM6_DX9_pick2.bmp): every object in its own
    colour, the ground grey by distance, the mouse marked red. The render log says which camera the buffer was made
    with and where the party stands, next to each click.

WHAT MM6 FINDS UNDER THE MOUSE NOW MATCHES THE SCREEN (7.82)
  - 7.81's log: still every click in the middle of the screen came to MM6 as 320,240. GrayFace hands MM6 its mouse its
    own way, stretched over the whole window (window x / 4, y / 3 here) - moving the cursor's point at MM6's imports
    never reached it. So the other side is made to match instead: what MM6 looks up under its mouse (its picking
    buffer, filled by ddraw.dll) is now laid out exactly as GrayFace maps the window to MM6's 640x480 - MM6's point m
    holds whatever is drawn on the screen at the window point GrayFace gives m. Nothing is moved; at any screen size
    and aspect ratio the click finds what is under the cursor (the crosshair in the middle with mouse look).
  - MM6 only acts on clicks inside its own 3D view area of its 640x480 (about the left 73% and top 73% of the screen
    here). Clicks outside it in the game view would press MM6's old interface buttons hidden under the world - they
    are left out. MM6 DX9's HUD takes its own clicks as before.

DOORS, ITEMS AND PEOPLE CLICKABLE IN THE WHOLE-SCREEN VIEW (7.81)
  - The render log of 7.80 showed why nothing in the world could be clicked: a click in the middle of the screen came
    to MM6 as 320,240 - the middle of its 640x480 frame, not of its 3D view (238,180) - so MM6 looked at the wrong
    spot of its picking buffer (the ground below and to the right). MM6 reads its mouse with GetCursorPos (0x45ADF0)
    and calls ScreenToClient only in a window; in full screen GrayFace hands MM6 its 640x480 point straight from
    GetCursorPos, so the move of 7.75 / 7.80 (at ScreenToClient) was never reached.
  - MM6's GetCursorPos import is now taken too: where GrayFace hands back its 640x480 point, it is replaced by the
    point MM6's own 3D view has under the cursor (the game view) or the point of MM6's screen drawn under it (menus,
    character pages, houses shown over the whole screen).

NO MORE SPINNING; MM6'S SCREENS OVER THE WHOLE SCREEN WITH THE CLICKS MATCHING (7.80)
  - The view spinning on its own: GrayFace's own mouse look (MM6.ini MouseLook=1) was still on next to MM6 DX9's
    (both toggled by the middle button and Caps Lock). GrayFace's reads the mouse through the point MM6 DX9 moves for
    the whole-screen view, so it saw the mouse always off centre and kept turning. launch.exe now switches GrayFace's
    mouse look off (MouseLook=0, CapsLockToggleMouseLook=0 in MM6.ini) while MM6 DX9's is on ([Controls] MouseLook).
  - MM6's own screens (inventory, character pages, houses, chests, menus): GrayFace keeps them at 4:3 even with its
    stretch on, so 7.78 still showed them in a 4:3 box. MM6 DX9 now shows them over the whole screen itself and moves
    the mouse from the whole screen to GrayFace's 4:3 box, so clicks land on what is drawn under the cursor. GrayFace's
    box is measured against the point MM6 DX9 hands it. [Display] StretchNoEnhancer = 0: the 4:3 box.
  - The enhancer-era mouse moves (the Load Game inset, the stretch match of 4.60) are left out without the enhancer.
  - Clicks in the game view: the render log now also says what MM6's picking buffer holds under MM6's mouse ("click N:
    under MM6's mouse in its picking buffer ...") - what MM6 will act on.

THE WORLD NO LONGER SWITCHED OFF BY THE CONTROLLER'S SELECT (7.79)
  - The render log of 7.78 showed the GPU world switched off 27 seconds in ("the GPU world is off"): from then on only
    MM6's flat frame came through. The controller's Select / Back button switches the GPU world on and off (5.74) -
    with the Graphics Enhancer that falls back to the enhancer's picture, without it nothing is left to show the
    world. Without the enhancer the button now leaves the GPU world on (the render log notes the press).

MM6'S OWN SCREENS FILL THE SCREEN AT ANY ASPECT RATIO (7.78)
  - Without the Graphics Enhancer, MM6's own screens (menus, character pages, houses, chests) now fill the whole
    screen - its full width and height, whatever its shape (16:9, 16:10, 21:9, ...) - instead of a 4:3 box with bars
    at the sides (7.76). The clicks follow (GrayFace's own stretch, measured by MM6 DX9). The game view itself fills
    the screen with the world at its true shape (7.75). [Display] StretchNoEnhancer = 0: the 4:3 box again.

THE REGULAR DIRECT3D 9 MODE LIKE RTX MODE: WHOLE SCREEN, RIGHT SHAPE (7.77)
  - Until now the regular mode (Graphics output Direct3D 9, not RTX) always ran with the Graphics Enhancer, which
    drew the world inside MM6's 640x480 picture, shown at 4:3 with black bars - the world did not scale to the screen.
  - Now the regular mode works as RTX mode does: without the enhancer ([General] Enhancer = 0, the default), MM6 DX9
    takes DxWrapper's Direct3D 9 device and shows the picture itself, with one fixed picture at the screen's full
    resolution:
      - the game view over the whole screen, the world at the screen's shape with square pixels, MM6 DX9's own HUD
        over it (7.75), clicks on the world landing on what is under the cursor;
      - MM6's own screens (menus, character pages, houses) at their 4:3 shape, as large as the screen allows (7.76);
      - MM6's own drawing of the 3D view skipped indoors and outdoors (7.71 / 7.74).
  - [Display] NoEnhancerWorld = 0: the regular mode as before (DxWrapper shows MM6's frame). [General] Enhancer = 1:
    the Graphics Enhancer back in both modes.

MM6'S OWN SCREENS IN THEIR OWN SHAPE; THE GIANT GOLD RING (7.76)
  - Without the Graphics Enhancer, MM6's own 640x480 pictures (menus, character pages, houses, chests) were
    stretched over the wide screen - pulled out of shape. launch.exe now keeps GrayFace's picture at its 4:3 shape,
    as large as the screen's height allows, without the enhancer ("Stretch to screen" is for the enhancer's screens).
    [Display] StretchNoEnhancer = 1 stretches them again. The game view itself fills the whole screen (7.75).
  - The huge gold ring over the bottom left of the screen: MM6's ring round the chosen hero's portrait ("aframe1"),
    drawn at size 1.0 with the much larger HD ring picture. It is now drawn at the original ring's size (as Create
    Party's since 6.88).
  - If the game view still shows MM6's old interface, the render log now says why ("No Enhancer: game view in MM6's
    own interface ...").

THE GAME VIEW OVER THE WHOLE SCREEN - THE "DRUNK" LOOK GONE (7.75)
  - Why it still looked drunk in 7.73 / 7.74: MM6's 3D view sits left of the middle of its 640x480 picture (its
    buttons are on the right). RTX Remix only takes a camera whose centre is the middle of the screen, so the camera
    was turned about 12 degrees to bring MM6's view centre to the middle. The part of the picture you saw was then
    an off-centre slice of a wide view: its left side stretched far more than its right, and while turning or looking
    up and down everything swam towards one side.
  - Without the Graphics Enhancer (RTX mode) the game view now fills the whole window: the world is centred on the
    screen with square pixels, no turn, nothing leans. MM6's old 640x480 interface is not shown in the game view;
    MM6 DX9's own HUD is drawn over the world instead: the party's portraits with HP / SP along the bottom (click
    one to choose that hero, again for the character screen), food and gold, the minimap with compass and clock top
    right (click it for the map, + / - to zoom), the menu top left.
  - Clicks on the world: MM6 looks up what is under its mouse in its own small 3D view. The whole screen's view is
    laid into that view for MM6, and the mouse is moved to match, so a click anywhere on the world lands on what is
    drawn there.
  - Holding the right mouse button shows MM6's own picture as before, so its information boxes can be read.
  - Mouse look keeps the cursor in the middle of the screen.
  - [Display] FullView = 0 in MM6_DX9.ini: MM6's own interface as in 7.74.
  - Not yet in MM6 DX9's HUD: MM6's status line (names under the cursor, messages) and its right-hand buttons
    (spellbook, quests, notes, rest, time) - their keys still work.

MM6'S INDOOR DRAWING SKIPPED TOO; GAME DATA WITHOUT THE ENHANCER (7.74)
  - Indoors MM6 still drew every wall, floor and sprite of its 3D view on the processor each frame, under RTX Remix's
    picture where it is never seen. Its first step (its camera and what is in view) still runs - the GPU world takes
    its indoor camera from there - the drawing itself is skipped when ddraw.dll filled MM6's picking buffer, as
    outdoors since 7.71. The render log's "MM6's own 3D drawing (outdoors and indoors)" line counts both.
    [Display] SkipMM6World=0 turns both off.
  - Indoors the clicks on the world are now worked out with the same up / down look as the picture (7.73).
  - Without the enhancer the bridge script's game data (the current screen, the weather, character and HUD data)
    was ignored - all of it waited for the enhancer's settings. It is used now: the weather in RTX mode (clouds, rain)
    follows the game again without the enhancer.
  - Videos: the full-screen videos already go through MM6 DX9 without the enhancer (since 4.46).

LOOKING UP AND DOWN WITHOUT THE "DRUNK" LEAN (7.73)
  - 7.72 levelled the horizon, but the world still looked rolled when looking up or down: a real tilt makes upright
    lines (walls, trees) meet far below or above the picture's centre, and RTX Remix's picture centre is not MM6's
    view centre (MM6's 3D view sits left of the middle, its buttons on the right) - so in MM6's view every upright
    line leaned to one side, more the further one looked.
  - Without the Graphics Enhancer, looking up and down is now done as MM6 does it itself outdoors: the horizon moves
    down or up, upright things stay upright. RTX Remix accepts that up / down shift. Outdoors the clicks on the world
    (worked out by ddraw.dll) use the same view.

NO MORE SWAYING VIEW (7.72)
  - Looking up or down tilted the horizon to one side ("like being drunk"). RTX Remix takes no off-centre camera, so
    since 7.61 the camera is turned a little to put MM6's view centre (x 238 of 640) in the middle of the picture.
    That turn was made round the camera's own up direction - level when looking straight ahead, but with the view
    tilted up or down it rolled the world sideways. It is now made round the world's up direction (the party simply
    faces a little to one side), so the horizon stays level at any look angle.

MM6'S OWN 3D DRAWING NOW REALLY SKIPPED (7.71)
  - 7.70's log: the script's hook was in place and MM6 asked to draw its outdoor view 112 - 141 times every 10 s,
    but ddraw.dll refused every time - it waited for [General] FullHDOnGraphicsCard, the Graphics Enhancer's Full HD
    switch, which is 0 in this MM6_DX9.ini. Without the enhancer only the GPU world has to be on now.

LOOKING UP AND DOWN (7.70)
  - The mouse turned the view left and right but not up and down outdoors: MM6 kept the look angle, but the GPU world
    only used it with the Graphics Enhancer's "True perspective" setting - without the enhancer it was dropped. It is
    now always used without the enhancer (indoors it already was).
  - The mouse may look further up and down than MM6's own keys (about 35 degrees instead of 22):
    MM6_DX9.ini [Controls] MouseLookMaxPitch=200 (128 = MM6's own limit).

MM6'S OWN 3D DRAWING - IS IT SKIPPED? (7.69)
  - 7.67's log showed no sign of 7.66's skip working outdoors (still about 12 frames a second outdoors, 30 indoors).
    The render log now says every 10 s whether the script's hook is in place, how often MM6 asked to draw its 3D view
    and how often ddraw.dll did MM6's picking instead ("MM6's own 3D drawing (outdoors): ..."), and if ddraw.dll
    refused, why ("... not done - ...").

SPACE JUMPS (7.68)
  - In the game view Space now jumps (MM6's own jump key is X, which still works too). Space's old job, MM6's "use"
    (open doors, talk to people, open chests, pick things up), moves to E. In dialogs, menus and houses Space works as
    before. MM6_DX9.ini [Controls] SpaceJump=0 puts both back as MM6 has them.

MOUSE LOOK OF ITS OWN (7.67)
  - GrayFace's mouse look no longer turned the view. MM6 DX9 now has its own: in the game view the mouse turns the
    party left / right and looks up / down (Windows' raw mouse movement, so the screen edge never stops it), and the
    cursor stays on the middle of the 3D view - a click hits what is straight ahead.
  - Middle mouse button or Caps Lock: free cursor (for the portraits, buttons, map) and back. Holding the right
    button frees the cursor while held. Off by itself in menus, dialogs, with the controller, and while GrayFace's own
    mouse look has the cursor.
  - MM6_DX9.ini [Controls]: MouseLook=0 (off), MouseLookSpeed=100 (sensitivity, 10 - 400), MouseLookInvert=1,
    MouseLookMaxPitch=200 (how far up / down; MM6's own keys stop at 128).

MM6'S OWN 3D DRAWING SKIPPED WITHOUT THE ENHANCER (7.66)
  - Without the Graphics Enhancer MM6 still drew its whole 3D view on the processor every frame - a picture that is
    covered by RTX Remix's world and never seen. Outdoors in the game view that drawing is now skipped; ddraw.dll
    fills MM6's picking buffer instead (what is under the mouse, which monster is in view), the same way it did for
    the enhancer's Full HD world. Dialogs, loading screens and the first 3 seconds on a map still go MM6's own way.
    [Display] SkipMM6World=0 in MM6_DX9.ini turns it off. With the enhancer installed nothing changes.

THE BUILDINGS BACK (7.65)
  - 7.64's log showed it: without the Graphics Enhancer MM6 fills in the map's buildings (their faces) and loads the
    ground and building pictures a little after the map itself. The GPU world was built once, before that - "85
    models, none readable" - and never again, so the town had no buildings, the bridge was missing and the ground's
    pictures were found by name. Once the GPU world was switched off and on, the same map came out whole (85
    buildings, 2883 faces, every one with its picture). The world is now built again as soon as MM6 has finished
    loading (the buildings' face lists and MM6's count of loaded pictures are watched; a change has to hold 0.4 s).

THE BUILDINGS, TRACED (7.64)
  - 7.63 put the ground right without the enhancer, but the town's buildings are missing from the GPU world. The render
    log now has one line per map ("buildings - ...") saying how many models and facets MM6 has and why facets were
    left out: no picture number, a number past MM6's list of pictures, or a picture that could not be made.

THE GROUND FROM BITMAPS.LOD ITSELF (7.63)
  - 7.62's log showed why the ground was water: without the Graphics Enhancer MM6 loads only the road tiles into its
    list of pictures (drsrCROS, drsrNS ...); every grass, dirt, sand and water tile pointed at the first of them, and
    that number was taken for the map's water - the whole ground became RTX Remix's water. Tiles whose picture MM6 has
    not loaded now take it straight from BITMAPS.LOD by the tile's own name.

THE GROUND'S OWN PICTURES (7.62)
  - Without the Graphics Enhancer the ground came out as water (RTX Remix's translucent water over the town) with
    only a few tiles right. Each ground tile names its picture, and also carries MM6's number of the loaded picture;
    without the enhancer those numbers pointed at other pictures (the water's among them). The tile's own name now
    decides; the render log says how many were taken by name ("ground tiles had another picture's number") and lists
    the ground's pictures ("ground pictures - ...").

WITHOUT THE ENHANCER: THE WORLD IN MM6'S VIEW (7.61)
  - MM6's 3D view showed only a plain blue-grey. RTX Remix's own log said why: "CameraManager: rejected an invalid
    camera". MM6's classic view has its centre left of the screen's middle (x 238 of 640), and RTX Remix takes no
    camera whose picture centre is off to the side - with no camera it path-traces nothing and shows its empty sky.
    The picture centre is now put in the middle and the camera turned by the same amount, so what MM6 has straight
    ahead stays where MM6 has it (a few pixels off at the far edges only). The render log notes the turn
    ("RTX camera: ...").

WITHOUT THE ENHANCER: INTERFACE AND CLICKS (7.60)
  - The game view lost MM6's whole interface: the part of MM6 DX9 that clears the old interface for its own HD HUD
    (made for the enhancer's frames) cleared it on MM6's own frames too, with no HUD drawn in its place. MM6's
    interface now stays round the 3D view.
  - Clicks landed beside the buttons: MM6's frame was stretched over the whole window while GrayFace took the mouse
    in the 4:3 middle. MM6 DX9 now measures where GrayFace takes the mouse (the cursor against MM6's own mouse) and
    shows the frame exactly there; the controller's cursor uses the same box. The render log says which it found.
  - Menus over the world: DxWrapper's own draw of the frame is dropped whenever MM6 DX9 shows the frame itself - drawn
    first, it started RTX Remix's interface layer before the world, so the world under a menu was not path-traced.

MENUS AND THE TITLE WITHOUT THE ENHANCER (7.59)
  - Without the Graphics Enhancer, RTX Remix showed only a plain blue-grey screen: DxWrapper's picture of MM6's
    frames was not taken as the interface. MM6 DX9 now shows every MM6 frame itself - the title screen, menus,
    loading pictures and the game view - the same way it showed the enhancer's frames.
  - An all-black frame (MM6 not drawing into its buffer, e.g. an intro video) is left to DxWrapper as before.
  - The render log names how DxWrapper draws ("DxWrapper draws MM6's frame with ...") and has "No Enhancer:" lines
    for the game view and for menus.

WITHOUT THE GRAPHICS ENHANCER (7.58)
  Your test run showed the way: without the Enhancer, MM6's own 640x480
  frames go to RTX Remix through DxWrapper. MM6 DX9 now takes those frames in
  the game view: MM6's screen picture with its 3D view cut out, the GPU world
  (all of MM6 DX9's world: water, grass, trees, sky, sea life, lighting)
  drawn under it, MM6's interface over it. DxWrapper's own drawing of that
  frame is left out while this is on. Menus, the title screen and videos go
  as before.
  - What under the mouse is: MM6 works it out itself again (no second
    graphics device for it any more).
  - Indoors and outdoors both.
  - launch.exe switches the Enhancer off: its loader
    Scripts\General\MM6GraphicsEnhancer.lua is renamed to .lua.off -
    nothing is deleted. [General] Enhancer = 1 in MM6_DX9.ini switches it
    back on. (Without RTX mode and the GPU world it stays on: then it still
    draws the world.)
  - What you will see now: MM6's own interface (the 640x480 one, scaled up)
    instead of the Enhancer's New HUD, and its HD textures only where MM6
    DX9 makes its own (OwnHD). MM6 DX9's own HD interface is the next step.
  - [Display] NoEnhancerWorld = 0 turns this frame route off.

THE ENHANCER'S MENU WITHOUT ITS DEAD SETTINGS (7.57)
  While MM6 DX9 draws the world, the Graphics Enhancer's own picture of the
  world is replaced, so its settings for that picture did nothing. launch.exe
  now takes them out of the Enhancer's menu (MM6GraphicsEnhancerMenu.lua, a
  backup is kept as .orig):
    Graphics:     Full HD (MM6 DX9 needs it on), Renderer, Texture filter,
                  3D clouds, 2D clouds, View range (kept at maximum),
                  Terrain detail, Edge smoothing, Supersampling
    Features:     Cloud shadows, God rays, Lens flare, Ambient particles,
                  Model shadows, Ambient occlusion, Water reflections, Waves,
                  Morning mist, Wildlife
    Experimental: True perspective, Sky test
  Kept: FOV, HD textures, New HUD, tree proportions, Grass (MM6 DX9's grass
  follows it), Night system, Automap levels, the weather settings and tests,
  Time test, and the Gameplay tab. With the GPU world off they all come back.

STANDING ALONE, STAGE 1: MM6 DX9'S OWN HD PICTURES (7.56)
  The first step to not needing the Graphics Enhancer: MM6 DX9 now makes its
  own HD versions of MM6's textures and sprites. For each picture: the
  dithering (stray single pixels of MM6's 256 colours) is cleaned, it is
  enlarged 2 or 4 times with Lanczos-3 (sharp, no blocks; textures still tile
  without seams, sprites keep a clean edge with no dark fringe), then lightly
  sharpened. Each picture is made once and kept in MM6DX9Cache.
  - Now: every texture and sprite the Enhancer has NO HD version of gets ours
    (before, those were drawn at MM6's original size). Ground tiles keep their
    "real ground" and shore tiles stay exact.
  - [Display] OwnHD = 1 uses ours for everything and ignores the Enhancer's HD
    art completely - the look the game will have without the Enhancer. Try it
    and compare. (OwnHD = 0, the default: the Enhancer's art where it has some.)
  - [Display] OwnUpscale = 0 switches our HD pictures off.

LESS FOR RTX REMIX TO DO EVERY FRAME (7.55)
  - Decorations (bushes, rocks, flowers, statues - hundreds of them, standing
    still) were one draw call each, every frame, and RTX Remix spends
    processor time on every single draw call. All decorations with the same
    picture are now put together, already in place, into one kept buffer: one
    draw per picture instead of one per decoration - hundreds of draw calls
    fewer a frame. Made again only when the decorations of a picture change.
    The same shapes in the same places.
  - The moving water near you (RTX mode): each piece is now cut into 25 small
    triangles instead of 64. It is the largest geometry that changes with
    every update, and RTX Remix rebuilds its ray tracing data for all of it
    each time - now 60% less. Still 7 points along the shortest swell: the
    same smooth waves.

PEOPLE AND MONSTERS SHARP AGAIN (7.54)
  7.51 cleaned the speckle off monster pictures by smoothing all of them - and
  the clean, detailed ones (peasants, townsfolk, guards) lost their faces and
  looked blurred. Now a picture is only touched if it really is speckled
  (many single pixels standing apart from everything round them, as the
  dithered bats); a clean picture is left exactly as it was. And even in a
  speckled one only those odd pixels are replaced - edges, eyes and detail
  stay.

FASTER LOADING (7.53)
  - The texture cache (MM6DX9Cache) is no longer emptied by every new version.
    Each file in it is named by the hash of the exact pixels it was made from,
    so a picture that changed simply gets a new file - an old one can never be
    used in its place. Until now the first load after every update compressed
    every texture again (the 20-second map loads in your logs). It is emptied
    only if its own format changes, and kept under 2 GB (oldest files first).
    The very first start of 7.53 still fills it once.
  - The "real ground" tiles (1 - 2 seconds each to make, several a map) are
    kept in the cache too and read back in milliseconds on the next load.
  - The map's geometry is built once: the private devices (for the mouse and
    the menu picture) copy it from the main one instead of building the whole
    map - shores, sea bed, sea life, smoothed ground - again each (0.1 - 1 s
    each, and the water made again every time).

THE GAME'S OWN WORK LIGHTER (7.52)
  MM6 needs to know what is under the mouse (the monster's name, what a click
  hits): it reads a "picking picture" of the world. With the Graphics
  Enhancer's Full HD this is made on the graphics card, on a second, private
  Direct3D 9 device. In RTX mode that pass drew the whole world in full -
  water, grass, trees, sky - at 1920x1080 every third frame, on the very card
  RTX Remix path-traces with, and then threw that picture away: only the
  picking picture was ever read. Now only the camera and the sprites are
  worked out for it, and the simple picking picture is drawn - the same
  objects under the mouse, a large piece of work less for both the graphics
  card and the processor every third frame.

MONSTERS 3D AGAIN, THEIR PICTURES CLEANED (7.51)
  Monsters have their 3D bodies back (7.50 made them flat). The broken look
  of the bats was in their pictures themselves: MM6's monster sprites are
  dithered - single pixels of unrelated colour scattered over the body, to
  fake shading with only 256 colours - and the Graphics Enhancer's HD copies
  kept that noise, blown up: a snow of blue, red and yellow dots over the
  wings. Each monster picture is now cleaned once when it is loaded: every
  pixel takes the middle value of its neighbourhood (5 x 5 for HD pictures,
  3 x 3 for MM6's own), colour by colour - the dots go, the edges, eyes and
  shapes stay. Decorations, trees and items are not touched.

MONSTERS LIT EVENLY, NO BROKEN PATCHES (7.50)
  Monsters (the bat in the dungeon, for one) were built into a solid slab
  from their picture's outline. A bat's thin wings became a lumpy block lit
  piece by piece - one wing bright orange, the other dark, blotches between -
  and with its front and back almost touching, RTX Remix's light caught
  between them: speckled, broken-looking texture. Monsters are flat again,
  turned to face you and lit evenly, as MM6 draws them. Items lying on the
  ground and spells keep their 3D body. ([Display] Sprites3DAll still
  switches the 3D bodies of items off altogether.)

RTX REMIX'S CACHES, AND MORE WORK ON ALL THE CORES (7.49)
  RTX Remix keeps the ray tracing data of every mesh it draws, but by default
  only for the frame it was drawn in. launch.exe now sets in rtx.conf:
    rtx.numFramesToKeepBLAS = 30     a tree, monster or patch of grass that
                                     leaves the view and comes back (turning
                                     round) is not built again - less stutter
    rtx.staticBlas.enable = True     large meshes that never change (ground,
    rtx.staticBlas.minPrims = 2000   far water, kept grass, trees) get Remix's
                                     compact build-once data (from 2000
                                     triangles, was 10000)
    rtx.sceneKeepAliveFrames = 30    a menu, dialog or loading picture no
                                     longer makes Remix throw the world away and
                                     build it all again afterwards
  Start the game with launch.exe once so they are written.
  And MM6 DX9's own moving waves are now made on all the processor's cores (as
  the grass in 7.47) - the same waves, made several times faster.

  What cannot move: RTX Remix's path tracing itself (the 45 - 60 ms a frame in
  your logs) is graphics card work - it cannot run on the processor. The parts
  of Remix that are processor work (loading textures, shader building) already
  run on their own threads. The one large saving left is Remix's own DLSS
  (ALT+X).

LESS GRAIN ON THE WATER (7.48)
  The shallow water (and the wet strip of sand at its edge) was covered in
  bright and dark dots. That is RTX Remix: for every pixel of see-through
  water it picks EITHER the reflection OR what is seen through the water, and
  it kept picking the reflection at least 30% of the time even where it is
  really only 2 - 6% (looking down into shallow water) - a third of the pixels
  showed sky, the rest the sea bed, and its denoiser cannot smooth that out
  unless DLSS Ray Reconstruction is on. launch.exe now sets in rtx.conf that a
  reflection weaker than 12% is left out (and a weak one is picked less often):
  the shallows are clear and smooth, while the water further away - where the
  reflection is strong - still mirrors the sky and the shores.
    rtx.translucentSpecularLobeSamplingProbabilityZeroThreshold = 0.12
    rtx.minTranslucentSpecularLobeSamplingProbability = 0.1
  Start the game with launch.exe once so they are written.

GRASS: FASTER, AND LESS SHINY (7.47)
  - The grass was the largest part of MM6 DX9's own work each frame (5 - 15
    ms while walking through meadows). It is now made on all the processor's
    cores at once, each tile of ground on its own, then joined in the same
    order - the very same grass, made several times faster. The reused lists
    also mean far fewer memory allocations every frame.
  - The grass gives back less light: its colours are a quarter darker (the
    lighter tips and the odd dry blade kept, only deeper), so in sunlight it
    no longer looks pale and shiny - closer to real grass, which takes in most
    of the light that falls on it.

NO MORE REBUILDING EVERY 2 SECONDS (7.46)
  The small copy of the world (for MM6's menus and saved games) is drawn on a
  second, private graphics device every 2 seconds. The moving water, the far
  water, the water's ripples and the bell buoy kept their geometry for one
  device only - so every 2 seconds all of it was made again (twice: once for
  each device), and the render log showed the buoy being built over and over.
  Each device now keeps its own copy: nothing is rebuilt, the picture is the
  same.

  About 60 frames a second: your logs show RTX Remix itself takes about
  45 - 60 ms of each frame (MM6 DX9's own work is 8 - 20 ms of it). Remix is
  path-tracing every one of the 2560x1440 pixels with no upscaler
  (rtx.upscalerType = 0). 60 FPS needs a frame in 16.7 ms, which Remix cannot
  reach that way on any setting MM6 DX9 controls. Turning on DLSS in Remix's
  own menu (ALT+X - Upscaler: DLSS, Quality) is the step that gets there while
  keeping the look; MM6 DX9 leaves that choice of yours untouched.

WATER IN WELLS, FOUNTAINS AND PONDS (7.45)
  The water in the map's buildings and objects - wells, fountains, pools and
  ponds - had gone missing (you saw the ground through an empty basin). Since
  the sea became one water surface, only the ground's own water was drawn;
  the water faces of 3D objects were left out. They are back, and drawn as the
  same real water as the sea: clear turquoise, moving, and in RTX mode with
  RTX Remix's translucent water material and its reflections.

FEWER HITCHES (7.44)
  From your performance log: the game froze for a moment now and then (frames
  of 1 - 8 seconds, and 55 - 190 ms on average in some stretches). Two causes
  were in MM6 DX9's own drawing:
  - The 3D clouds' pictures: when the hour of the day or the weather changed,
    12 cloud pictures were made at once on the drawing thread. Now at most one
    is made at a time, spread over all the processor's cores, and until a new
    one is ready the clouds keep the picture they had - no freeze.
  - The small copy of the world MM6 keeps for its menus and saved games
    (drawn every 2 seconds, and twice a second in menus) drew the grass,
    reeds, 3D clouds and rain too - none of which can be seen at that size.
    It now leaves them out, so it costs far less. Its line in the performance
    log is now called "menu picture (small copy of the world)" (it was
    "click picture").

NO WATER ON DRY GROUND (7.43)
  On the desert (and other maps with low dirt at the edge) square pools of
  water were drawn on plain ground: the bare dirt at a sea map's edge that is
  made into sea was flooded inland over ground above the water. Now only dirt
  that is flat, no higher than the sea, within 20 tiles of the edge and
  joined to the map's own water at the edge becomes sea; everything else
  stays ground, as in the original game.

FROM THE PERFORMANCE LOG (7.42)
  Your log: about 20 frames a second, 51 ms a frame - our drawing 14 ms of
  it, RTX Remix the other 37 ms; 9 MB of vertices sent from memory to the
  card every frame; 40 000 - 118 000 page faults a second.
  - The things made again only now and then (the swaying grass round you,
    the reeds, the moving waves, the fish - at most 30 times a second since
    7.40) were still sent from memory every frame: now they go into a buffer
    on the card when they are made and are drawn from there, so the 9 MB a
    frame drops to what changes (one copy per update, not per frame). Kept
    per device (the RTX picture and the Full HD one each their own).
  - The waves' working grid is kept instead of made and freed each update
    (fewer page faults).
  - The log now reads RTX Remix's own choices: your user.conf has the
    upscaler off (rtx.upscalerType = 0) - Remix path-traces all 2560x1440
    pixels itself. In ALT+X choose Upscaler: DLSS (Quality): it looks almost
    the same and is usually the largest speed-up there is. (Not changed by
    the launcher - it is your own Remix setting.)

PERFORMANCE LOG (7.41)
  MM6_DX9_perf.log in the game folder, written every 10 s while the 3D world
  is drawn (on by default; the game menu's Experimental page, "Performance
  log" On / Off, or [Display] PerfLog = 0 / 1). Each entry:
  - frames a second, the average and worst frame time;
  - the processor's time in the world's drawing each frame, split by part
    (map / camera setup, sprites gathered, terrain & buildings, water and
    the moving waves in it, sprites / trees / 3D objects, grass, reeds,
    sky / clouds / weather, the Full HD world on the private device, the
    click picture), largest first, with their shares;
  - the graphics card's own time (Direct3D 9 timestamps - in RTX Remix it
    path-traces on its own, so there the log says the rest of the frame is
    Remix's);
  - the limit: the processor, the graphics card or RTX Remix;
  - memory to card each frame: MB of vertices drawn from memory and in how
    many draws, draws from kept buffers on the card, draw calls and
    triangles; textures uploaded (count, MB);
  - processor use (the whole game, how many of the machine's threads busy,
    the drawing thread), memory (working set, private, page faults a
    second), disk reads / writes and the card's free memory;
  - what could be faster without changing the look, from those numbers.

NO NEEDLESS WORK EVERY FRAME (7.40, performance)
  The animated things that were made anew every single frame - the swaying
  grass round you, the reeds and cattails, the moving waves, the fish - are
  now made again at most 30 times a second (smooth to the eye), or at once
  when you turn or move so nothing lags behind the view; in the frames
  between they are drawn as they were made. Everything still (terrain,
  trees, buildings, the far water, the grass beyond the swaying ring) was
  already made once and kept. [Display] AnimRate = 30 (updates a second;
  0 = every frame as before).

FULL STATISTICS; GRASS ONLY NEAR YOU (7.39)
  - The in-game statistics plate is shown whole: it was pushed down twice
    inside its own picture and its lower lines were cut off.
  - Performance: the real grass only near you - out to 2200 units (was the
    enhancer's range, up to 5000, plus a ring of tufts to 16000); beyond
    it the ground's own green grass texture. [Display] GrassRange = 2200
    (larger reaches further, heavier); GrassFarRange = 0 (a number brings
    the far ring of tufts back).

ONLY WHAT YOU SEE IS ANIMATED (7.38, performance)
  The things rebuilt and moved every frame are now only worked on where you
  are looking (inside the view, with a margin so nothing pops in at the
  edges): the swaying grass round you, the reeds and cattails, the moving
  waves and the fish. Behind you and off to the sides nothing is built or
  moved - much less work each frame, more frames a second. (The still
  parts - the far grass, terrain, trees, buildings - are unchanged.)
  [Display] AnimateInViewOnly = 0 to animate everything as before.

BUSHIER GRASS OVER ALL THE GRASS GROUND, BLENDED IN (7.37)
  - More and bushier: more blades a clump (24 / 15 / 8 / 4 by distance),
    spread wider and bending out softly (not straight spikes) - full, soft
    clumps.
  - Covers the grass areas: real blades out to the whole grass range (5000
    with the enhancer's Grass at its highest), the painted tufts only past
    it. [Display] GrassRange = a number to reach further (0 = the
    enhancer's setting).
  - Blended with the ground: the grass ground beneath is a richer, deeper
    green and calmer (no pale, white-streaked look), so the blades grow out
    of it instead of standing on a pale floor.
  Heavier on the graphics card (by request).

BELL BUOY AS ONE BODY; ALL-BLADE LAWN GRASS (7.36)
  - The bell buoy (MM6's "bouy" pictures) is one smooth, round 3D body:
    turned like a lathe from its picture's outline (each row a ring, 24
    sides), wrapped in its own animated picture, closed on top, sitting a
    little in the water - bobbing on the swell and rocking gently. Before it
    was built from crossed slices like other decorations and looked like
    three objects stuck together.
  - Grass as in the lawn picture: the old painted tuft cards, flowers and
    leafy plants are gone near you - the grass there is real blades only,
    many more of them (18 / 12 / 6 a clump by distance), thin, in rich green
    with lighter tips. Painted tufts only stay far off (past 40% of the
    grass range), where single blades would be too fine to see.

GRASS LIKE A REAL LAWN / MEADOW TURF (7.35, real grass)
  As in the picture: dense, short, lush green grass covering the ground.
  Clumps nearly twice as many (300 a tile at full density, was 170) and
  shorter - ankle to shin high (26 - 44, was 40 - 70) - each with more,
  finer blades (10 / 6 / 2 by distance, thinner), in a rich green with
  lighter sunlit tips and only a few dry blades; the tuft pictures denser
  and finer (110 blades) in the same greens; far fewer flowers and leafy
  plants (a lawn, not a flower meadow).

REAL REEF, CATTAILS AND GRASS (7.34)
  - The reef as a real one: corals in a real reef's colours (sandy beige,
    tan brown, dusty purple, sea green - not candy pink, orange and yellow),
    their surface with fine polyp pores and ridged grooves; new shapes -
    table corals (broad, thin, slightly cupped plates with a wavy rim on a
    short stalk, in one to three tiers), wide brain-coral domes, and
    staghorn corals whose branches fork twice.
  - Cattails as real ones: a slim, round, velvety spike (12 sides, rounded
    at both ends, dense chocolate-brown fluff) with the bare stalk going on
    above it as a thin spike - not a flat brown box; the reed leaves a
    cooler blue-green.
  - Grass on the ground softer: its blades read as grass, not as white
    scratches (less contrast, fewer dry tips).

THE SEA BED LOWER; THE WATER AS IN 7.31 (7.33)
  - The water layers back as in 7.31 (no solid layer under the water: see-
    through, coloured by its depth). [Display] RtxWaterFloor = 0.
  - The sea bed itself lower: it sat high under the clear water (a raised
    sand floor by the shore). Now 1.6 times as deep everywhere off the shore
    (by the shore 48 units under the water, was 30; further out 190 / 260 /
    320 and on down), and it drops away from the shore line faster (0.9 a
    unit, was 0.5). [Display] SeaBedDepth = 160 (percent, 50 - 400).

THE DEEP BLUE BACK LOW, A LITTLE SEE-THROUGH (7.32, RTX Remix)
  The deep-teal layer is back where it sat low (45 units under the water,
  as in 7.29) - and now a little see-through itself (75%, blended), so the
  bed under it shows faintly while the water keeps its deep colour.
  [Display] RtxWaterFloor = 45; RtxWaterFloorAlpha = 75 (percent; lower =
  more see-through, 100 = solid as before).

DEEP WATER SEE-THROUGH, BLUE BY ITS DEPTH (7.31, RTX Remix)
  The blue in deep water was a solid layer under the water (7.20 - 7.30,
  made when RTX Remix's water material was not being used): it could not be
  seen through. With the material working now (7.24), it is gone: the bed
  shows through all the water, and the water itself turns it turquoise and
  then blue the deeper it is (the light through more water - colour building
  over 130 units). See-through everywhere, the depth still in its colour.
  [Display] RtxWaterFloor = 0 (a number brings the solid layer back that
  many units down). (The water mod is rewritten - start the game twice.)

THE BLUE MORE SEE-THROUGH, ITS DEPTH KEPT (7.30, RTX Remix)
  The blue layer under the water lies deeper (75 units, was 45), so more
  of the bed shows through; the water itself colours a little more over
  its depth (a slightly deeper turquoise, building over 170 units, was
  260), so deep water still turns blue - the depth is kept.
  [Display] RtxWaterFloor = 75. (The water mod is rewritten - start the
  game twice.)

THE SEA BED BACK AS IT WAS (7.29, RTX Remix)
  7.28 took the blue from under the shallows - the bed there showed right
  up to the surface (a raised sand floor). Back as in 7.27: the blue lies
  45 units under all the water (deep teal), so the bed shows only where it
  is shallow. The clearer water material of 7.28 stays.
  [Display] RtxWaterFloor = 45; RtxWaterFloorDeepOnly = 1 for 7.28's way.

CLEAR WATER, CLEAN SHORES (7.28, RTX Remix)
  As clear shader-pack water: the shallows and shores are clear to the bed
  (its sand and weed seen through light turquoise water), the water
  deepening to blue only where it is really deep.
  - The blue under the water is only under deep water now (more than 180
    units deep), 140 units down - not under the shallows: no blue edge
    along the shore where the ground slopes under the water, the water
    meets the beaches cleanly. [Display] RtxWaterFloor = 140.
  - The water's material clearer and lighter: a light turquoise, building
    its colour over 260 units of water. (The water mod is rewritten - start
    the game twice.)

THE BLUE UNDER THE WATER BACK WHERE IT WAS (7.27, RTX Remix)
  7.25 moved the blue under the water deeper (the sea bed showed more) -
  only the water was meant. It is back at 45 units down, as before; the
  water itself keeps 7.26's look (a little less see-through).
  [Display] RtxWaterFloor = 45.

THE WATER'S SURFACE A LITTLE LESS SEE-THROUGH (7.26, RTX Remix)
  The water's own colour builds up faster (over 120 units of water, was
  190) and its surface is a little more strongly tinted; the blue under it
  stays 80 down. (The water mod is rewritten - start the game twice.)

THE WATER A LITTLE MORE SEE-THROUGH (7.25, RTX Remix)
  The blue under the water lies deeper (80 units down, was 45) and the
  water's own colour builds up over more water (190 units, was 140): more
  of the bed shows through in the shallows and along the shore, the deep
  water still blue. [Display] RtxWaterFloor = 80. (The water mod is
  rewritten - start the game twice.)

IN-GAME STATISTICS; RTX REMIX'S ENHANCED ASSETS ON (7.24)
  - In-game statistics: the game menu's Experimental page, "In-game
    statistics" Off / Compact / Full. A plate under the menu button, every
    half second: frames a second and frame time (Compact); Full adds the
    worst frame, RTX Remix or Direct3D 9 and the picture size, what the 3D
    world draws (triangles, sprites, textures), the game's memory, the
    processor's threads, the map, the party's place and facing, the game
    time and the monsters near. [Display] Stats = 0 / 1 / 2.
  - Your render log showed why the water had no reflections: RTX Remix's
    own saved choices (user.conf) had "enhanced assets" off
    (rtx.enableReplacementAssets = False), so no mod is used - the water's
    material was in place but never applied. The launcher switches that one
    line on. rtx.conf: reflections on the surfaces seen on (rtx.enablePSRR
    was False - nothing could mirror anything) and bloom on (it was off).

THE SHADER-PACK LOOK, FOR REAL (7.23, RTX Remix)
  7.22 changed little: RTX Remix's bloom and local tonemapping were already
  on, and its colour settings are only used when colour grading is switched
  on (checked in RTX Remix's own source). Now:
  - Light like a shader pack: the sun 1.6 times as strong and golden, the
    soft sky light that fills the shade at 60% (was 100%) - bright sunlit
    sides, real shade and shadows instead of the flat, evenly lit look.
    [Display] RtxSkyFill = 60 (percent).
  - Colour: rtx.tonemap.colorGradingEnabled on - saturation 1.25, contrast
    1.08, a little warmer (colour balance 1.04 / 1.0 / 0.94) - and the local
    tonemapper's local contrast boost on (crisper light and depth).
  - The water's reflections (mirroring the hills and sky) come from RTX
    Remix's water material, the mod in rtx-remix\mods\MM6DX9Water: RTX
    Remix keys it to the water picture's hash (XXH3 of its pixels - as in
    RTX Remix's source); it is read when the game starts.

THE SHADER-PACK LOOK (7.22, RTX Remix)
  - A warm, golden, stronger sun (warmer still low in the morning and
    evening), as in shader packs.
  - The water a deep, clear teal: RTX Remix's water material tinted teal and
    the floor under it deep teal, so the smooth surface mirrors the sky,
    hills and shore over a dark, clear body of water.
  - rtx.conf: RTX Remix's bloom (a soft glow round bright light), its local
    tonemapping (bright skies and dark shade both keep their detail) and the
    colours a little richer - rtx.bloom.enable / burnIntensity 1.2,
    rtx.tonemappingMode 1, rtx.tonemap.saturation 1.15,
    rtx.localtonemap.exposure 1.1. Only written when not already there: your
    own values stay; Remix's quality presets untouched.
  (The water mod is rewritten - start the game twice once more.)

SMOOTH, CLEAR WATER WITHOUT SHIMMER (7.21)
  - Smooth: only long, low swells now (1400 / 980 / 700 units long, at most
    about 9 high, was five waves down to 250 long) moving slower; the far
    water barely tilted. The fine, fast slopes were what shimmered as the
    light and RTX Remix's denoising chased them every frame.
  - Clearer: RTX Remix's water material lighter and clearer (a light
    turquoise, colouring over 140 units of water, was 70), the floor under
    it a lighter blue; in Direct3D 9 the shader's fine ripples a third as
    strong.
  (RTX: the water mod is rewritten - start the game twice once more.)

RTX: THE WATER'S COLOUR AT EVERY DISTANCE (7.20)
  The recording showed it: RTX Remix draws the see-through water as nearly
  clear glass, so out there only the brown bed and ground under it were
  seen, and the blue appeared only as you came close (the sea past the
  map's edge, with nothing under it, was blue all along). Now 45 units under
  the water's surface there is a floor in the deep water's colour: wherever
  the water is deeper than that, what is seen through it is the water's
  blue, near and far, at once - nothing fills in as you walk. In the shore's
  shallows the bed itself (above that floor) is still seen. [Display]
  RtxWaterFloor = 45 (units down; 0 = none). Not a distance limit: the water
  and everything else is drawn over the whole map.

RTX: THE WATER SHOWN ALL THE WAY OUT (7.19)
  Past the moving waves the water had no colour in RTX Remix - only the
  sea bed (brown) was seen - and it turned blue as you walked towards it.
  RTX Remix shows see-through water only in small triangles whose points do
  not all face straight up; the far water was the map's big flat tiles. It
  is now cut into small triangles too (about 128 units near, coarser with
  distance), each point tilted a little by the waves' slopes (standing
  still), so every part of the water is shown, coloured, however far. Made
  again as you move (every 1500 units); the moving waves end well inside it.
  Heavier on the graphics card and a short pause every 1500 units walked.

RTX: THE WATER COLOURED NEAR YOU TOO (7.18)
  The near water showed little colour (only the far water was blue): the
  water material took 260 units of water to colour the light, and the near
  water is shallow. It now colours within 70 units, a deeper blue-turquoise,
  and the surface itself is more strongly tinted - the water is blue from
  the shore out. (The mod is rewritten: start the game twice once more.)

RTX: REAL SEE-THROUGH WATER, WAVES FURTHER OUT (7.17)
  The other way from 7.16: the water in RTX Remix is see-through again - but
  now as RTX Remix's own translucent water material instead of plain blending
  (which RTX Remix drew as clear glass: only the bed was seen near you). The
  material refracts the bed below, reflects the sky and shore at a low angle,
  is clear looking straight down, and its colour deepens with the depth of
  water the light goes through (blue-turquoise). It is given by a small mod
  keyed to the water's picture, rtx-remix\mods\MM6DX9Water\mod.usda,
  written when the game starts: RTX Remix reads mods when it starts, so the
  first time START THE GAME ONCE MORE. The whole surface - near, far and the
  waves - is this one material.
  - The moving waves now reach 9000 units out (were 4400), fading to the
    flat surface beyond: more of the water moves (heavier, by request).
    [Display] WaterWaveRange = 9000 (2000 - 30000).
  - [Display] RtxWaterSolid = 1 brings back 7.16's solid water; RtxRealWater
    = 0 removes the mod.

RTX: ALL THE WATER THERE, NEAR AND FAR (7.16)
  In RTX Remix the water near you was see-through, and RTX Remix showed it
  as clear glass: only the sea bed was seen near you (with a dark band where
  it met the far water), the water's surface only further off. The water is
  now solid in RTX Remix everywhere - near, far, the waves - its colour by
  depth only (a lighter, sandy turquoise in the shore's shallows, blue over
  the deep), so the whole surface is shown, all the way across. (Direct3D 9
  keeps its see-through shallows: its shader draws them right.)

REAL WAVES, SHADER-PACK WATER (7.15)
  Water like a shader pack's: near you the water is a fine mesh moving with
  rolling waves - five wind waves of different lengths and directions added
  together, each travelling at the speed a real wave of its length does - so
  the surface rises and falls and is lit by its slopes (light and shade on
  every wave; in RTX Remix its own light, the sky's reflection and the
  refraction off them). In Direct3D 9 the water shader adds fine moving
  ripples, the sky's colour on the waves at a low angle and a small glint of
  the sun. The water is bluer, as in the picture. Calm at the shore, fading to
  the flat surface 3400 - 4400 units off (it meets the far water with no
  seam). 7.14's light lines are off (WaterMotion = 1 brings them back).
  [Display] WaterWaves = 0 for flat water; WaterWaveHeight = 100 (percent,
  0 - 400).

MOVING WATER (7.14)
  The water moves: over the one water surface (with its colours by depth,
  bright turquoise in the shallows to blue over the deep) two layers of
  soft, light ripple lines - the play of light on moving water - drift
  across it in different directions and speeds, over every lake, river
  and the whole sea, near and far. It is moved by the texture's own
  transform each frame, so the water's triangles stay as they are (RTX
  Remix keeps its geometry; nothing rebuilt). No reflections, no particles.
  [Display] WaterMotion = 0 for still water.

THE SAME WATER TO THE HORIZON (7.13)
  The water near you (bright turquoise in the shallows, blue over the deep)
  turned a darker, greyish sea further out - its colour darkened with
  distance, and the solid far water (7.08) showed only its plain colour,
  not what the see-through near water looks like over its sand. Now the
  colour goes by depth only (distance only a touch deeper), and the solid
  far water has the colour the near water shows: the lakes, rivers and sea
  look the same all the way across the map, in RTX Remix and Direct3D 9.
  (The water is one surface over the whole map - since 7.04 - so it is
  drawn to the full distance; the old tile water and its textures are not
  used.)

GRASS: COVERS MORE GROUND, SMALLER CLUMPS (7.12, real grass)
  Twice as many grass clumps, each smaller and thinner: 2 crossed tuft
  cards (was 3), about a fifth smaller, and fewer blades (6 / 4 / 1 by
  distance, was 14 / 8 / 3) spread a little wider - the grass fills the
  ground instead of standing in big separate bunches. Flowers and leafy
  plants as many as before; the far ring as sparse as before.

REALISTIC GROUND, GRASS TO THE DISTANCE (7.11)
  - The ground tiles (grass, sand, dirt, cracked earth, rock, snow) are
    made anew as each map loads: enlarged smoothly (no square texels, 4x
    for MM6's 128 tiles), then given the fine detail of the real thing by
    what the tile is - grass: short blades in every direction, dark at the
    root and lighter at the tip; sand: fine grain and the odd speck; dirt:
    clods, small grey stones and dry cracks; rock: grit and fine cracks;
    snow: a soft crust and sparkle. Gently lit from above, repeating
    seamlessly, keeping each tile's own colours, pattern and brightness;
    shore tiles keep their see-through water edge. [Display] RealGround = 0
    for the tiles as they were.
  - Render distance: the grass no longer stops a little way off (it ended
    at the Graphics Enhancer's grass range, at most 5000 - the bare ground
    beyond looked like the end of the drawing). Past that range a sparse
    ring of grass tufts goes on to 16000 ([Display] GrassFarRange; 0 =
    none). Everything else (terrain, water, trees, buildings, people) was
    already drawn over the whole map.

RENDER DISTANCE: THE WHOLE AREA (7.10)
  - The 3D world on the graphics card (Direct3D 9 and RTX Remix) draws the
    whole map - terrain, water, trees, buildings, people - with no distance
    cut-off, out to 320000 units (the view reached 90000 before 7.06).
  - MM6's own engine (what it sees, lights, lets you click and moves) is set
    to the Graphics Enhancer's widest view, Maximum (31232 units - its
    limit; past 32768 MM6's sums overflow): the launcher writes ViewRange = 2
    into Data\MM6GraphicsEnhancer.ini. MM6_DX9.ini [Display]
    FullViewDistance = 0 leaves the enhancer's own setting.

TREES: ROOTS IN THEIR PLACE, NO GAPS (7.09, the 3D trees)
  - The roots sit where a real tree's do: each grows out of the trunk's
    foot just above the ground (from inside the trunk, so there is no gap
    where it leaves it), arches down to the ground within a trunk's
    width, runs out along the ground half sunk in it, thinning, and dives
    into the ground at its end (a dead tree's lie mostly on top, gnarled).
    Before, they started high on the trunk and floated out from it.
  - The trunk widens into them smoothly, about a trunk's width high,
    instead of a step.
  - No chopped gaps anywhere: every piece of wood (trunk pieces, roots,
    limbs, branches, twigs, stubs, knots) now ends in a rounded cap at both
    ends, so where pieces meet at an angle the joint is filled and round,
    and no open, hollow ends show. The cherry's and dead tree's bending
    trunks bend gently (they jumped sideways a trunk's width before).

THE WHOLE OCEAN SURFACE TO THE HORIZON (7.08, RTX Remix)
  In RTX Remix the far water, though only a little see-through, was taken
  as glass: at a low angle the sea bed showed through it as a band of
  brown sand out to the horizon (only the sea past the map's edge, with
  no bed under it, showed blue). The water is now see-through near you
  only; from 4500 units out it is drawn solid, so the ocean's surface
  shows all the way across. Its colour turns solid before that distance,
  so there is no seam. (The same in Direct3D 9, by the water shader.)

REALISTIC BARK AND ROOTS (7.07)
  The bark of 7.05 looked drawn (even dashes, regular bands, blocky
  strips). Each bark is now made like real wood: a relief built from
  natural noise, lit from above (ridges lit, cracks and furrows in
  shadow), its colour varying over the trunk, at twice the detail
  (256x512):
  - Broadleaf: long furrows that split and join up the trunk, a little
    moss deep in them.
  - Pines: irregular layered scale plates, cracks of varying width,
    warm red-brown inside the cracks and grey-brown on the plates.
  - Cherry: smooth with a soft sheen, scattered horizontal lenticels,
    thin strips of outer bark peeling round the trunk to the coppery bark
    beneath.
  - Dead trees: silver-grey weathered wood with long grain and checks,
    ragged patches of the old dark bark still on, a little pale lichen.
  The roots now curve smoothly into the ground (four or five pieces,
  tapering) instead of bending in one sharp kink.

WATER SEEN FROM ANY DISTANCE (7.06)
  Lakes, rivers and the sea are always visible, however far away:
  - The view now reaches 320000 units (it was 90000, about the width of
    a map), so water on the far side of a map is never cut off.
  - The water ignores fog (rain, snow, sand), so the weather no longer
    hides it; it still turns to a darker ocean blue with distance.
  - Where a side of the map is mostly open sea, the sea carries on past
    the map's edge to the horizon (deep water at the sea's own level),
    instead of stopping at the edge. The render log says which sides
    ("the sea past the map's edge - west south ...").
  - The water is drawn from both sides, so it also shows from below.

TREES: BARK AND SHAPE BY KIND (7.05, the 3D trees)
  Each kind of tree has its own wood now, always in the original tree's
  trunk colour:
  - Broadleaf trees: furrowed bark (deep ridges and furrows), a broad
    buttressed foot with thick surface roots snaking out over the ground,
    and knots and burls on the trunk where old branches were.
  - Pines and spruces: scaly bark (plates and flakes with dark cracks
    between, a little reddish), a narrow flare and many thin, shallow
    roots.
  - Cherry trees: smooth bark with short dark lenticels (breathing pores)
    in rows and bands of bark peeling away round the trunk; a slender
    trunk that twists a little as it rises; a small smooth flare with few
    roots.
  - Dead trees: peeling bark, weathered grey and coming away in long
    strips that show the pale bare wood and its grain beneath; a gnarled,
    kinked trunk with knots and two broken-off branch stubs; roots laid
    bare, long and twisted.

THE WATER: ONE SURFACE, COLOURED BY DEPTH AND DISTANCE, WITH A SHADER (7.04)
  All of a map's water (sea, bays, lakes, rivers) is one surface, made
  once, kept on the graphics card and drawn all at once.
  - Colour by depth and by distance: a dark, see-through teal in the
    shallows, going to a darker ocean blue where the water is deep or far
    away. It is more solid at a low angle (as real water is) and fades
    softly at the shore. You can still see through it.
  - Direct3D 9: a water shader (Shader Model 3) does this per pixel, with
    slowly moving soft shading and a faint play of light in the shallows.
    There are no reflections and no waves. Without a shader compiler on
    the PC, the same colours are drawn without it.
  - RTX: RTX Remix lights the water itself and takes no shaders, so the
    colours come from one picture, by depth and distance at each corner
    (the distances are brought up to date when you have moved 300 units).
  - Removed: the older water drawings (the ring of waves round you, the
    far blocks, the depth bands, the RTX sea meshes, the enhancer's water
    picture), the water life extras, the sky mirror, the lapping at the
    shore and the foam strip. Their MM6_DX9.ini settings (WaterOnePiece,
    WaterReflections, WaterLife) no longer do anything.

THE WATER AS ONE PIECE (7.03)
  All of a map's water (the sea, the bays, lakes and rivers) is now one
  flat surface, made once and kept on the graphics card, with one
  texture laid over all of it: a slightly darker, greener teal, see-
  through, with only very soft large shading, and one picture spread over
  8 x 8 tiles so no tile pattern shows. Before, the water was drawn in
  several pieces (a ring of waves round you, blocks further out, depth
  bands, the water tiles' own layer), and they showed as patches.
  - No waves, and no rising and falling of the water at the shore.
  - No foam strip along the shore (Direct3D 9).
  - The sea bed under it still shows through.
  The same in RTX and Direct3D 9. [Display] WaterOnePiece = 0 brings back
  the old water.

ALL WATER LIKE THE RIVERS (7.02)
  - RTX: the sea's colour went from the clear teal of the shallows to a
    dark navy where it is deep, which showed as a dark band out from the
    shore. Every water (sea, bays, lakes, rivers) now has the rivers'
    clear teal and see-through, however deep. The water's textures are
    not changed (only which of its shades is used), so ALT+X tags stay.
    The sea's surface is also flat to the light now (7.01 missed this
    part), so there are no glints.
  - Direct3D 9: the same teal as the RTX rivers, the same everywhere.
  - The edges are the shore tiles' own soft cut-out edge (sand rim, then
    wet sand), the same for sea and river.
  [Display] WaterDepthTint = 1 brings back the darker deep water.

WATER WITHOUT REFLECTIONS OR THE EXTRA WATER LIFE (7.01)
  - No reflections on the water, in both modes. Direct3D 9: the sky's
    mirror on the water is off and the bright wave crests are toned
    down. RTX: the water's surface is flat to the light (no glints off
    the waves), and RTX Remix's layered water normals are switched off
    in rtx.conf (by launch.exe). The water's colour and see-through stay
    as they are: its textures are not changed, so what you tagged in
    ALT+X still applies.
  - The water life extras are gone: the fish schools, the sea grass and
    shell cards under the water, their faint shapes on the surface, and
    the bright web of light on the sea bed.
  [Display] WaterReflections = 1 and [Display] WaterLife = 1 bring them
  back.

RTX-STYLE WATER WITHOUT RTX (7.00, Direct3D 9 mode)
  The water in Direct3D 9 mode now looks like RTX mode's: a bright, milky
  Caribbean turquoise, clear enough for the sandy bed (and the sea grass)
  to show through, with light ripples and soft white crests drifting.
  It stays turquoise with depth instead of going blue, and the sky's
  reflection on it is a light sheen (about a quarter) instead of the
  strong mirror that hid the colour. The rivers, the sea and running
  water all get it. RTX mode is unchanged.
  [Display] Dx9WaterLook = 0 brings back the old blue water.

FASTER DIRECT3D 9 MODE (6.99)
  Three things the Direct3D 9 output (not RTX) did every frame that it
  no longer needs to:
  - The real grass: the whole meadow (about half a million corners) was
    made anew and sent to the graphics card every frame. It is now kept
    on the card, as RTX mode does. The grass near you (within 2000 units,
    as far as its swaying is seen) is still made each frame and sways as
    before.
  - MM6's picking picture (what is under the mouse) was drawn and read
    back from the graphics card every frame, and each read-back waits
    for the card. It is now done every second frame, and what the mouse
    points at is at most one frame old. [Display] Dx9PickEvery = 1
    brings back every frame.
  - The world picture handed to the Graphics Enhancer is converted to
    its 16-bit form on all processor cores instead of one.
  The picture itself is the same: same resolution, textures, grass and
  effects.

MM6'S OWN LIGHTS AS REAL LIGHTS, FEWER LIGHTS TO TRACE (6.98, RTX mode)
  - MM6's lit places now really light the world in RTX mode. Before,
    only the party's torch (indoors) and the sky did, and the rest was
    only painted brighter. A dungeon's own lights (from the map itself)
    and every burning decoration (torches, camp fires, braziers, fire
    pans, lamps, candles) near the party become warm point lights where
    they stand: up to 5 indoors and 3 outdoors, the nearest ones. They
    are chosen again twice a second and only changed when the set
    changes, and they stand still (no shimmering).
    [Display] RtxMapLights = 0 ... 200 (percent, 100; 0 = off).
  - Less work for the graphics card: the sky's fill light outdoors is 3
    lights instead of 5 (as much light in all, fewer for RTX Remix to
    sample and shadow). The swaying grass made anew each frame reaches
    1000 instead of 1400 units (about half as much); beyond it the
    grass stays as before.
  RTX Remix's own quality settings are not touched.

GROUND AND GRASS: LIT, BUT NO REFLECTIONS (6.97, RTX mode)
  The ground still shone after 6.96. Textures tagged as terrain in RTX
  Remix (ALT+X, "Terrain") are baked into one terrain texture with a
  material of its own (roughness 0.7, metal 0.1), and 6.96's setting did
  not reach it. launch.exe now also makes that terrain material fully
  rough and not metal: roads, earth and meadows take sun, shade and
  light, but reflect nothing. Everything else (grass, walls, wood) is
  rougher too: 0.95 instead of 6.96's 0.88.
  MM6_DX9.ini [Display] RtxGroundRoughness (percent, 100) for the ground,
  [Display] RtxRoughness (percent, 95) for the rest. Lower is shinier.
  Takes effect when the game is started with launch.exe.

NOT EVERY SURFACE A MIRROR (6.96, RTX mode)
  RTX Remix gives every one of MM6's textures its default material:
  roughness 0.7 and a touch of metal (0.1). Every wall, floor and road
  came out glossy, reflecting the world. launch.exe now sets RTX Remix's
  default to rough (0.88) and not metal (0): stone, wood, earth and cloth
  are matte. The water keeps its translucency (nothing about blending is
  touched, and RTX Remix's graphics preset is not touched either). Its
  surface is less of a mirror too, as RTX Remix has no separate
  roughness for water.
  MM6_DX9.ini [Display] RtxRoughness = 0 ... 100 (percent, 95 since 6.97): lower is
  shinier. Takes effect when the game is started with launch.exe. A value
  you set yourself in rtx.conf (without MM6 DX9's note) is kept.

NEWER PROCESSORS' INSTRUCTIONS (6.95)
  MM6 DX9's heavy picture work (texture compression for every new
  texture, the smoothing of every monster / people sprite) is now built
  twice: once for AVX2 / FMA (the 256-bit vector instructions of
  processors since about 2013 / 2015) and once for any SSE2 processor.
  The one that fits your processor is picked when the game starts, and
  it also runs on all cores (6.93). The render log says which:
  "Processor: AVX2 / FMA used". [General] UseAVX2 = 0 forces the plain
  version.
  MM6.exe itself is 1998 machine code and cannot be rebuilt. RTX Remix's
  own renderer already runs as a separate modern 64-bit process.

THE MOST OUT OF THE GRAPHICS CARD AND PROCESSOR (6.94)
  Asked of Windows once when the game starts (each step is in
  MM6_DX9_render.log under "Performance boost"):
  - Graphics card: Windows' own per-program choice (Settings > Display >
    Graphics) is set to "High performance" for MM6.exe, if you have not
    chosen one. On a computer with two graphics chips (most laptops) the
    game then runs on the strong one. It takes effect from the next start.
  - No power throttling: Windows 10 / 11 lower the clocks for programs
    they think are in the background ("efficiency mode"). Off for MM6.
  - The game's process runs above normal priority, and the computer is
    kept awake while playing (no sleep, no display off).
  [General] PerformanceBoost = 0 turns all of it off.
  How much of the graphics card RTX Remix uses is RTX Remix's own (its
  quality and DLSS settings, Alt+X). MM6 DX9 does not change those.

MORE CORES AND MORE GRAPHICS MEMORY (6.93)
  MM6 itself (its game logic and its own drawing) is one 32-bit thread
  and stays so; what MM6 DX9 does beside it now uses more of the computer:
  - Worker threads: one per processor core but one (up to 15), made once
    and kept. Texture compression (every new texture: it was one core)
    and the sky and sea pictures (before: new threads each time) run on
    all of them, at below-normal priority so the game keeps its core.
    Fewer hitches when a map's textures are made the first time.
  - Graphics memory: with a card of 4 GB or more, world textures up to
    2048 pixels (the enhancer's HD textures at full size, before cut to
    1024). [Display] TextureMaxSize = 1024 / 2048.
  - Kept between maps: up to 700 MB of textures (before 300 MB) when MM6
    is Large Address Aware (launch.exe makes it so), so going back to a
    map does not make them all again. [Display] TextureBudgetMB.
  The render log says what was found ("Worker threads: ...", "world
  textures up to ...", "textures kept between maps up to ...").

NUMBER PAD FOR THE BANK (6.92)
  When MM6 asks for an amount (deposit or withdraw at the bank, or any
  other number), a number pad appears under the middle of the screen:
  0 - 9, Del and Enter, with the amount typed so far at its top.
  - Mouse: click the keys.
  - Controller: D-pad or left stick to move, A to press the key, X to
    delete, Y for Enter, B cancels as before.
  - The keyboard works as always.
  It goes away when MM6 stops asking.

B AFTER A HOUSE OR DOOR NO LONGER OPENS THE GAME MENU (6.91, controller)
  B skips MM6's movies (6.64). It took a movie as playing whenever MM6's
  movie object was set, and a house's talking picture leaves it set after
  you leave the house. Back in the game view, B then went through as
  Escape and opened the game menu. B now skips only full-screen movies
  (MM6's movie screen, or one in the main menu). Everywhere else it is
  the plain Cancel: it closes one step on a screen and does nothing in
  the game view.

CREATE PARTY AND LOAD GAME: CLICKS LAND WHERE THEY ARE DRAWN (6.90)
  The render log from 6.88 showed it exactly: with "Stretch to screen",
  GrayFace takes the mouse over the whole window (on a 2560-wide window
  MM6's x was the window's x / 4), while the Graphics Enhancer shows
  Create Party and Load Game in the 4:3 middle of the screen. Every
  click landed further out from the middle than where it was drawn.
  The class list, the skills, the left arrows and the left character
  could not be hit, and clicks picked the wrong things. On those two
  screens the mouse is now moved from where the screen is drawn to
  where GrayFace takes it, so every click hits what is under the cursor.
  (The same applies to Load Game's tick and cross.)
  The gold selection ring: MM6's own came out cut off and too big with
  the enhanced sprites (the log: its picture 138 pixels wide instead of
  69). MM6's is switched off on Create Party and MM6 DX9 draws a gold
  oval ring exactly round the chosen character's portrait oval, with a
  slow glint running round it. [Display] CreatePartyRing = 0 brings
  back MM6's own.

B ONLY CLOSES OR CANCELS, NEVER THE GAME MENU (6.89, controller)
  B decided whether there was something to close from the bridge
  script's copy of the screen, which can be a moment old. In the plain
  game view it then went through as Escape and opened the game (pause)
  menu. It now reads MM6's own screen at the moment of the press. In the
  game view B does nothing, except cancel a spell being aimed. On every
  other screen (houses, people, chests, the character screen, menus...)
  it closes or cancels as before. Start still opens the game menu.

CREATE PARTY: THE SELECTION RING WRAPS THE PORTRAIT AGAIN (6.88)
  MM6 marks the chosen character with an animated gold ring (sprite
  "aframe") around the portrait, at its own place for each of the four
  (from MM6.exe: x 45 / 204 / 362 / 521, foot at y 119). It was drawn 2 to
  4 times too big (MM6 doubles sprites marked as half resolution, and HD
  sprite pictures are larger), so it sat off to the top left and was cut
  off. While Create Party is up, MM6 DX9 now sets the size MM6 draws it at
  to match the original 69-pixel ring. It wraps the chosen portrait, in
  RTX and Direct3D 9 alike. The render log says what it found
  ("Create Party ring: ...").

CREATE PARTY BACK AS IT WAS; CLICKS LOGGED IN FULL (6.87)
  6.86's own picture of Create Party is off again by default: the
  Graphics Enhancer's 16:9 picture is shown, at its scale, as before.
  ([Display] CreatePartyFill = 1 or 2 still turns 6.86's way on.) On the
  controller, A is still only a click there.
  The render log's click lines now carry MM6's own mouse position
  (read straight from the game, also in the main menu, where it said 0,0)
  and which of MM6's buttons is under it (its action and parameter). So a
  click that does the wrong thing shows exactly where MM6 took it.

CREATE PARTY SHOWN AS MM6 DRAWS IT (6.86, RTX mode)
  The Graphics Enhancer shows the main menu's pictures in 16:9 with its
  own additions (extra pillars at the sides). Its Create Party had a
  stray, misplaced ring over the portraits, and clicks did not always do
  what was under them (they changed the chosen character instead). In
  RTX mode Create Party is now MM6's own 640x480 picture, shown in the
  4:3 middle of the screen, full height, exactly where the mouse is
  taken for it. Every click lands on what is drawn under it, with MM6's
  own cursor. On the controller, A is only a click there (not Space as
  well). [Display] CreatePartyFill = 2 stretches it over the whole
  screen instead (the mouse is moved to match);
  0 = the enhancer's picture as before.

TREES AND GRASS SWAY, LIGHT THROUGH THE CROWNS (6.85)
  Trees bend a little from their foot in the wind: a slow lean as gusts
  run over the land and a quicker small rock of their own, each tree at
  its own pace. The trunk stays planted. [Display] TreeSway = 0 ... 200
  (percent, 100; 0 = still).
  The 3D tree crowns have fewer leaf clusters (240 instead of 300), and
  their leaf textures have small gaps between the leaves, so sunlight
  comes through the crowns in specks and the shade beneath is less solid.
  Grass: in RTX mode the meadow had to stand still (made once and kept on
  the graphics card). Now the grass near you (within 1400 units) sways
  with the wind again; it is made anew each frame, a small part of the
  meadow. The rest stays kept on the card as before. Close by, the
  clumps are fuller (14 blades instead of 8), the blades finer, and each
  blade moves a little on its own as well as with the gusts.
  [Display] RtxGrassSway = 0 keeps all the grass still.

BACK / LEAVE NO LONGER TRAVELS (6.84, controller)
  In the game view, A is Space plus a left click (Space works doors,
  levers and talking). On MM6's other screens in the game (houses,
  stables and boats, people, the "travel to ...?" question at a map's
  edge, dungeon entrances) MM6 takes Space as "yes" or "the chosen
  option". Pressing A on Back, Leave or the cross went through as Space
  first, so the party travelled instead of leaving. On those screens A is
  now only the click: what is under the cursor is what happens. In the
  game view A works as before.

INDOOR CAMERA: NO FALLBACK TO THE OUTDOOR VIEW (6.83)
  A render log from 6.81 at the puzzle panel showed the mismatch exactly.
  Indoors the picture was drawn with focal length 1251 (the outdoor
  fallback, a 75 degree view), while MM6 picks with 1152 (its 65 degree
  indoor view, 512 at 640x480, times 2.25 for 1080 rows). The eye was also
  24 units in front of MM6's indoor eye. 6.82 already takes both from MM6's
  own indoor values. 6.83 also never falls back to the outdoor view
  indoors: if MM6's view box cannot be read, it uses the whole 640x480
  view (as with the New HUD).

INDOOR CLICKS LINE UP IN RTX MODE, PROPERLY THIS TIME (6.82)
  6.81 read MM6's indoor camera from a place that the Graphics Enhancer's
  Full HD leaves holding its own last drawing band. 6.81 found those
  values off and quietly kept the outdoor ones, so nothing changed. The
  outdoor focal length is also the one the enhancer's wide view setting
  widens, so the indoor picture in RTX mode was drawn wider than the view
  MM6 picks from. 6.82 works the indoor view out the way MM6.exe does
  each frame: from its 640x480 view box (0x9DE398) and horizon (0x9DE3C8),
  a 65 degree view (focal (width / 2) / tan 32 degrees, 512 for the full
  screen), the eye at the party's eye level, and looking up or down as a
  real tilt. With the Full HD view this is exactly the middle 4:3 of the
  16:9 picture, the part MM6 picks from. The render log has a line every
  15 s ("GPU world: indoor camera - ...") with the values.
  [Display] IndoorCamera = 0 goes back to the old way.

INDOORS: THE PICTURE LINES UP WITH WHAT YOU CLICK (6.81)
  In dungeons and houses MM6 draws (and works out what the mouse is on)
  with an indoor camera of its own: its own eye height, a 65 degree view,
  its own picture centre, and looking up or down as a real tilt. MM6 DX9's
  picture used the outdoor camera's values indoors, which are left over
  from outside. Everything was drawn a little off from where MM6 has it,
  most of all close up and looking down, as on the panel of puzzle buttons:
  the button under the cursor was not the one MM6 pressed. Indoors the
  picture now uses MM6's indoor camera itself. MM6_DX9_render.log shows it
  ("indoor camera used ..."). [Display] IndoorCamera = 0 goes back to the
  old way.

PEOPLE AND MONSTERS THEIR RIGHT SIZE AGAIN (6.80)
  6.78's smoother sprites were drawn 2x or 4x too big: a sprite's size in
  the world is taken from its picture's size, and that was the enlarged
  one. The size now comes from the original picture again; only the
  sharper, smoother picture is new.

PUZZLE BUTTONS LINE UP WITH CLICKS AGAIN (6.79, RTX mode)
  6.76 raised each puzzle button's picture out of the wall and shrank it a
  little. MM6 works out what the mouse is on from its own flat faces, so
  from any angle except straight on, the picture you saw was off to one
  side of where MM6 had the button, and clicks on a panel of buttons hit
  the next one. Each button's picture now sits exactly where MM6 has the
  face, at full size. The 3D look comes from a bevelled rim round the
  button's own edge (it sinks lower when the button is pressed), and lit
  buttons still glow. [Display] Buttons3D = 0 shows the flat faces as before.

SMOOTHER MONSTERS AND PEOPLE (6.78)
  MM6's monsters, people, items and spells are small palette pictures; up
  close every pixel showed as a block, with stairs along every edge. Each
  sprite is now enlarged 2x or 4x (to at most 512) when it is loaded, with
  an edge-following filter that keeps diagonal lines smooth instead of
  blocky. Its colours are softened across what is left of the steps
  (only among the sprite's own pixels, so the background does not bleed
  in), and its outline gets a soft, rounded edge. In RTX mode the body each
  monster frame gets (5.82) is also rounded off, so there are no more
  faceted creases in the light across a goblin. Every animation frame and
  view direction is done, so they still move as before. [Display]
  SmoothSprites = 0 turns the enlarging off. Notes: the first time a
  monster is seen takes a little longer (later visits come from the
  texture cache), and the sprites use more video memory.

DELETE SAVED GAMES (6.77)
  The main menu's Load Game can now delete saved games. Choose one in the
  list, then press X on the controller, the Delete key, or the "Delete save"
  button under the window. A small window asks first: Delete (A / Enter)
  or Keep (B / Esc). A deleted saved game goes to the Windows Recycle Bin,
  so it can still be brought back from there. The list closes up at once.
  Every step is written to MM6_DX9_render.log ("Delete save: ...").

SHADE EVEN LESS DARK IN RTX MODE (6.77)
  The sky's light from 6.74 is about twice as strong by day (0.30) and three
  times at night (0.10), with a smooth twilight in between instead of a jump
  to night at sunset. Four of its five lights now come in lower (35 degrees
  above the horizon instead of 60), so they reach in under the trees'
  crowns from the side, where the forest floor was nearly black. RTX
  Remix's graphics quality settings are not touched. [Display] RtxSkyFill
  (percent, 100) still sets its strength: 150 or 200 for brighter shade,
  0 for none.

3D PUZZLE BUTTONS THAT LIGHT UP (6.76, RTX mode)
  The wall buttons of dungeon puzzles (flat square panels you press) are
  modelled in 3D: a raised button with bevelled sides on its plate. A
  pressed (lit) button sits lower and gives off a warm glow that RTX Remix
  takes as light. [Display] Buttons3D = 0 turns it off.

DOORS: THE PICTURE MOVES WITH THE DOOR (6.75)
  Opening a door in a dungeon, the picture on it rolled across the door
  while it slid. MM6 changes a moving door's texture positions and offsets
  as it moves (for its own way of drawing), and taken as they were the
  picture slid over the door. Now a door that moves as a whole keeps the
  picture it had at rest, stuck to it: the relief on it slides away with the
  door. Faces that stretch with a door (the 4.62 fix) are handled as before.
  Nothing else changed.

SHADE NOT SO DARK IN RTX MODE (6.74)
  RTX Remix gets no light from MM6's sky, so everything the sun did not reach
  - the shade under trees, the far side of a house, a forest floor - was
  nearly black. Outdoors MM6 DX9 now gives it the sky's own light as well:
  five soft lights from the open sky all round (four from high up round the
  compass, one from straight above), sky-blue by day, faint at night, dimmer
  under clouds. Shade is lit softly from the sky as it is outdoors; the sun's
  shadows stay, just not black. They stand still (no shimmering).
  [Display] RtxSkyFill = 100 in MM6_DX9.ini (percent, 0 ... 200; 0 = off,
  as before). Dungeons (the party's torch) are not changed. Nothing else
  changed.

LOAD GAME: THE TICK AND THE CROSS MADE SURE OF (6.73)
  In the main menu's Load Game, a press of the tick or the cross - by mouse
  (a click on them), the controller's A on them, Start / Y (tick) or B
  (cross) - is now made sure of:
    1. it goes into MM6's own action queue, as MM6's buttons do (loading:
       MM6's action 82, back: 113 - what MM6.exe's own dialog code uses);
    2. if MM6 has not acted on it a third of a second later, MM6 DX9 does
       it directly: loading the chosen saved game (MM6's "load" state, only
       when MM6 marks that saved game as loadable), or Esc for back.
  Every step is written to MM6_DX9_render.log ("Load Game: ..."): where a
  click landed in MM6's window, which button that was, what was done. If the
  tick or the cross still do nothing, that log shows why.
  Nothing else changed.

LOAD GAME CLICKS FIT ANY RESOLUTION AND SHAPE (6.72)
  6.71 took the main menu's Load Game window as 3/4 of the screen's height
  (measured on a 2560x1440 screen). Now it is measured on the picture itself:
  MM6 DX9 compares the Graphics Enhancer's frame with MM6's own 640x480
  picture and finds the size and place where it is shown - at any
  resolution, window size and aspect ratio (16:9, 16:10, 21:9, 4:3 ...).
  The mouse, the controller's cursor and its clicks follow that. (Until the
  first frame is measured, a wide window uses 6.71's 3/4.) The render log
  notes what was found ("Load Game: the enhancer shows MM6's window at ...").
  [Display] LoadScreenScale = 100 turns it off. Nothing else changed.

MAIN MENU LOAD GAME: CLICKS WHERE THE BUTTONS ARE DRAWN (6.71)
  With the Graphics Enhancer's 16:9 menu picture, the main menu's Load Game
  window is shown smaller, framed in the middle (3/4 of the screen's height),
  but the mouse was taken as if it filled the whole 4:3 middle of the
  screen: the tick, the cross and the list were hit somewhere else than
  drawn. Now the mouse, the controller's cursor, its jumps from button to
  button and its clicks all go to where the buttons are drawn.
  [Display] LoadScreenScale = 75 (percent) in MM6_DX9.ini - set it to match if
  your screen shows that window at another size; 100 turns this off.
  Nothing else changed.

FLUFFIER STILL, TRUNKS IN THE ORIGINAL TREES' COLOUR (6.70)
  * The sky dome's clouds: heaps of round cotton-ball puffs - more of them,
    smaller ones round the edges, each with a soft but round outline and a
    rounder lit top (6.63's were soft but smeared).
  * RTX mode's 3D cloud sheets: the same - puffier, rounder outlines.
  * Trees: the trunk, roots and branches are the colour of the original
    tree's own trunk (its picture) exactly - the bark's plates that colour,
    its furrows darker, its lit edges lighter. (6.69 kept it to a wood brown.)
  Nothing else changed.

TREES LIKE THE ORIGINAL ONES, WITH REAL BARK AND ROOTS (6.69)
  The 3D trees (RTX mode and the 3D world on the graphics card):
    * Leaves: every leaf clump of a tree's crown now shows that tree's own
      foliage, cut from its original picture - its colour (the red, orange
      and pink trees are red, orange and pink again, not painted blossom or
      generic green) and its real leaf pattern, with the picture's own gaps.
    * Bark: deep, dark furrows winding up the trunk between raised plates of
      wood, the plates' edges catching the light, split across here and
      there - real, deep wood instead of a flat, faintly lined trunk. Its
      colour follows the original tree's trunk (kept to a wood brown).
    * The foot of the tree: the trunk flares out at the ground with thick
      roots reaching into it.
  Pines keep their needles (in the original tree's green). Nothing else
  changed.

MAIN MENU LOAD GAME: THE TICK AND THE CROSS REALLY WORK (6.68)
  6.67 sent MM6 the tick's own button code (164) - but in MM6 that only shows
  the tick pressed in; the loading itself is a second step (MM6's dialog code
  at 0x42FB21: action 82 "load the chosen game", action 113 "close the
  window", what Esc does). Now, in the main menu's Load Game:
    * Start or Y: loads the chosen game (the tick pressed, then loading).
    * B: back to the main menu (the cross).
    * A on the tick or the cross: the same as Start / B. A anywhere else (a
      saved game in the list): a plain short click, as in 6.67.
  Each press is kept until the button is let go. Nothing else changed.

MAIN MENU LOAD GAME: THE TICK AND THE CROSS WITH THE CONTROLLER (6.67)
  In the main menu's Load Game window (MM6's own):
    * A is a plain short click - no Space key sent with it any more. A held
      click plus Space carried over when the window closed (loading, or
      back to the main menu) and the controller acted up after it.
    * B presses the cross (back to the main menu), Start or Y the tick
      (load the chosen game) - pressed as MM6's own buttons, wherever the
      cursor is.
    * Each press is kept until the button is let go, so nothing of it
      reaches the next screen.
  Choosing a saved game: the sticks / D-pad and A as before. Nothing else
  changed.

MORE KEPT ON THE GRAPHICS CARD (6.66)
  Faster in both modes, the same picture - nothing looks different, no
  settings change, nothing of RTX Remix's is touched:
    * Dungeons: all their walls, floors and ceilings are kept on the graphics
      card (a vertex buffer, made again only when something in the dungeon
      changes - a door moving, an animated texture). Until now the whole
      dungeon was sent from the game's memory every frame - in RTX mode
      through RTX Remix's bridge, the most costly way. Outdoor maps were
      already kept like this.
    * The distant islands, their beaches and reefs are kept on the card too
      (they were sent every frame).
  Already in place from before (unchanged): textures stored compressed on
  the graphics card (DXT, a quarter to an eighth of the memory, with all
  their smaller levels), a disk cache of the compressed textures (a map's
  textures load from it instead of being compressed again), the game using
  up to 4 GB instead of 2 GB, outdoor maps, the sea, the shore and the grass
  kept on the card.

REAL 3D REEDS (6.65)
  The reeds on the banks are real 3D geometry now instead of the enhancer's
  two crossed flat pictures: every clump a tuft of stems - each a long blade
  tapering to a point, folded along its midrib (a V cross-section), curving
  out and over under its own weight; some carry a brown cattail head; a few
  broad leaves arch out low. Gusts run over the bank and bend them. Seen
  from any side, and lit and shadowed like the rest of the world in RTX
  mode. Near the party full detail, further off fewer stems.
  [Display] Reeds3D = 0 in MM6_DX9.ini: the enhancer's pictures as before.
  Nothing else changed.

B SKIPS CUT SCENES (6.64)
  Controller: B skips MM6's movies and cut scenes (the death movie, the
  intro, any other) instead of Start. While a movie plays B only skips it -
  nothing else gets the press - and Start does nothing. Nothing else changed.

FLUFFIER CLOUDS (6.63)
  The painted sky dome's clouds and RTX mode's 3D cloud sheets are fluffy
  cumulus now: heaps of soft round puffs on the big cloud masses (no more
  ridged, streaky billows), edges that thin out softly instead of a hard rim,
  and lit like real cloud - each puff's side towards the sun bright, the far
  side and the hollows between puffs a soft grey with a touch of the sky's
  blue, thin edges glowing (a silver lining). Dawn, dusk, night and overcast
  keep their colours. Nothing else changed.

BACK TO 6.59 - 6.60 AND 6.61 UNDONE (6.62)
  Everything of 6.60 and 6.61 is taken out again; MM6 DX9 is 6.59 as it was:
    * no Statistics, no "RTX speed" setting, no every-other-frame sky check;
    * Start skips the death movie and the intro again (as before 6.60);
    * the main menu's Load Game is MM6's own window again.
  RTX Remix's settings that 6.60 / 6.61 changed are put back on the next
  start with launch.exe (once):
    * rtx.conf: the rtx.graphicsPreset, rtx.dlssPreset and rtx.qualityDLSS
      lines are taken out.
    * user.conf (RTX Remix's ALT+X choices): a preset 6.60 had set to Low /
      Medium is set to High (6.60 overwrote what was there before, so the
      original value is not known - pick yours again in ALT+X if it was
      Ultra); DLSS back to "on, automatic".
  The Low / Medium preset 6.60 set is what turned off RTX Remix's
  translucent blending - the sea that was no longer see-through.
  Your controller layout (6.57) and the full release / GitHub setup (6.58,
  6.59) stay.

FULL RELEASE: UNZIP INTO THE GAME FOLDER AND PLAY (6.59)
  MM6_DX9_Full.zip has everything that may be shared, laid out like the game
  folder: launch.exe, MMExtension (GrayFace's stand-alone build, which he lets
  mods ship) and the Graphics Enhancer settings file.
  1. Copy everything in it into your Might and Magic VI folder (next to
     MM6.exe) and let the folders merge.
  2. Start launch.exe.
  On the first start launch.exe checks what is still missing:
    * GrayFace's MM6 patch: it offers to download the patch from GrayFace's
      official GitHub release (MM6 Patch v2.5.7) and runs its installer. If it
      asks for the folder, choose the game folder. "Cancel" stops the question.
    * MMExtension: if the ExeMods / Scripts folders were not copied, it says so.
    * DharmaCore's Graphics Enhancer (optional): one notice that the game runs
      without it, and what it adds. It is not ours to share - install it from
      its own page.
  The game itself is never included: you need your own copy (GOG or Steam).
  Answers are kept in MM6_DX9.ini [Setup].

READY TO SHARE (6.58)
  * launch.exe has its own icon now (a blue shield with "6 DX9") instead of
    the game's dragon, so nothing of the game's own artwork is in the build.
  * The source is set up as a GitHub repository (see README.md there): the
    DX9 wrapper, the HD upscaler, the texture smoother, the 3D decorations
    generator and the settings files, with what you need to install first.
  * The bridge's tests run against the bridge in this source again
    (run_tests.sh); before, they tested an older copy.

YOUR CONTROLLER LAYOUT IS THE DEFAULT (6.57)
  The controller layout from your MM6_DX9_controls.txt is now the default,
  so "Reset to default" and a fresh install give you exactly this:
    A  interact (Space), and also a left click
    B  cancel / close            X  attack
    Y  inventory                 LB run (hold Shift)
    LT always run                RT jump
    L3 jump                      R3 center view
    D-pad up / down  look up / look down
    D-pad left / right  spellbook / rest
    Left stick  move forward, back, turn left, turn right
    RB, Back and Start  nothing
    Hold LB + D-pad  jump the cursor between clickable things
  Stick settings are unchanged (cursor speed 10, deadzone 25, D-pad snap on).
  With nothing on Back or Start, open the controls menu with F11 and the
  game menu with Esc. The keyboard keys were not changed.

A COPY OF ALL YOUR CONTROLS (6.56)
  The game now writes MM6_DX9_controls.txt next to MM6.exe, every time it
  starts and every time you save settings in the Controls menu. It lists
  every controller button (both bindings), the hold-combos, the stick
  settings and every keyboard key, each with its name. Set the controls the
  way you like them, start the game once, then send that file back: those
  controls become the game's default controller controls.

THE ENHANCER'S REEDS IN 3D (6.55)
- GPU world and RTX: the Graphics Enhancer's reeds stand on the banks as 3D clumps. They use its own reed pictures
  (Data\MM6GraphicsEnhancer-Reeds.bin, read from your install) and their eight poses, bending as gusts of wind sweep
  over them. Each clump is two crossed pictures, lit, shadowed and path-traced by RTX Remix like the grass. They are
  placed as the enhancer describes its own: on land of grass, dirt, swamp or jungle beside rivers, ponds and the sea,
  not on steep banks, in stands of one to six clumps with now and then a whole field, rich stretches and bare ones,
  and fewer by the sea. MM6_DX9_render.log says how many there are.
- 6.54's water change is undone: the water is as in 6.53. ([Display] RtxEnhancerWater=1 would use the enhancer's water
  picture.)

THE ENHANCER'S WATER IN RTX, IN 3D (6.54)
- RTX: the water uses the Graphics Enhancer's own water picture, the deep blue water with bright rippling light seen
  without RTX. It is laid over the whole sea as one solid 3D surface, out to the horizon and the sea beyond the map,
  drifting as its ripples do, and lit by RTX Remix like the rest of the world. Being solid, it shows everywhere at all
  times.
- [Display] RtxEnhancerWater=0 in MM6_DX9.ini goes back to 6.48's translucent sea coloured by depth. (6.55: undone,
  off by default.)

SAVED GAMES' PICTURES SHOW THE WORLD (6.53)
- The picture MM6 takes when saving (and when it autosaves as you travel), shown on the Load Game screen, held old
  pieces such as a close-up of the ground. With the world on the graphics card, MM6's own screen no longer holds
  it. MM6 DX9 now puts the GPU world's picture into MM6's screen every few seconds, so a save's picture shows what
  you were looking at:
  - without RTX: the world as you see it;
  - in RTX mode: the same world drawn on MM6 DX9's own device, because RTX Remix's path-traced picture cannot be
    read back.

NO PURPLE FLASH WHEN TRAVELLING (6.52)
- RTX: a purple flash showed when leaving a map (travelling to Castle Ironfist), and on other short in-between frames.
  Those frames are neither a game view nor a menu over the world: a map being left or loaded, or a fade. The
  enhancer's see-through key colour in them showed as it is, bright or darkened purple. On such frames in the game
  it now goes black. The main menu and movies are left as they are.

ANIMATED PORTRAITS, WHOLE FACES, RIGHT STICK, SMOOTH NORMALS CRASH (6.51)
- HUD: the four heroes' faces animate as in MM6: blinking, smiling, wincing when hit, and every other expression the
  game gives them, frame by frame from MM6's own face animation table (dpft.bin). They stood still on their first
  picture before. The faces also show more of the head in the ring, forehead to chin, instead of a close crop.
- Controller, the main menu's Load Game screen: the right stick moves the cursor freely, up and down too. Up / down
  scrolled the list there, as in the game menu.
- RTX: switching on smooth normals in RTX Remix's menu (ALT+X) crashed the game. MM6 DX9's own shapes had triangles of
  no size: the top of the sky dome and of the star layer, and the middle of each distant island. They are left out
  now. If it still crashes, send MM6_DX9_crash.log and the RTX Remix log.
- RTX, before 6.39: a comment had swallowed the line that filled the per-frame sea, so that sea was empty (no
  water). It is fixed, though RTX uses the kept sea mesh since 6.39.

LEFT STICK STEPS FROM BUTTON TO BUTTON IN THE MAIN MENU (6.50)
- Controller, the main menu's screens (Load Game, New Game, Create Party ...): the left stick only steps from one
  button or line to the next, like the D-pad: left / right between the tick and the cross, up / down along the list,
  repeating while held. It went through to the game as arrow keys, which moved the cursor freely over the screen.
  The right stick still moves the cursor freely.

THE GAME MENU'S PICTURE FRAME (6.49)
- RTX, world behind the menus: the game menu's "Saved game" picture frame had a bright magenta line along its
  bottom. That was the see-through key colour, blurred into the frame's edge by the enhancer's scaling and missed by
  the key test. It is now see-through too, so the frame shows the world cleanly:
  - with the GPU world on, RTX Remix's world;
  - with it off, the game's own picture.

THE WATER BACK, ONE TRANSLUCENT LAYER OVER THE WHOLE SEA (6.48)
- RTX: 6.47's RTX Remix water material showed no water at all. It is taken out, and the material file is removed
  ([Display] RtxRealWater=1 puts it back).
- The sea is 6.46's again: one translucent layer over the whole sea, coloured by depth, light aqua in the
  shallows to deep blue over the deeps, with nothing on or under it that could make RTX Remix leave it out further
  off. No need to start the game twice.

REAL WATER: REFLECTIONS, NOT BLACK SHADOWS (6.47)
- RTX: trees and shores cast pitch-black shadows on the water, because a see-through blended surface is lit like
  ground. The sea is now RTX Remix's own water material again, the one layer over the whole sea:
  - it reflects the trees, the shores and the sky;
  - it bends the view of the bed under it;
  - it lets the bed and sea life show through;
  - it turns from clear aqua in the shallows to deep teal-blue over the deeps, by the real depth of water the
    light goes through.
  Shadows on it are no longer black.
- The material file changes (rtx-remix\mods\MM6DX9Water\mod.usda), so start the game once, quit, and start it
  again.

TRANSLUCENT ALL OVER, ONE LAYER (6.46)
- RTX: the sea is translucent everywhere again, so the bed, sea life and depth show through it out to the horizon.
- Why the translucent water used to vanish further off: it always had a second see-through layer just above or
  below it, such as the foam 0.4 units above, 6.44's solid copy 1.5 below, or 6.17's depth sheet 3 below. A ray
  that RTX Remix carries on past the first layer starts a little beyond it, and the further off it is, the further
  beyond. Past some distance it started past the second layer as well and missed it, so the water was left out
  beyond a line that moved with you. The sea is now one layer only: no foam layer on it and no solid copy under it.
- The foam on the open water is gone for now. The surf along the shores stays.

ONE SEA EVERYWHERE, NOTHING UNCOVERED AS YOU MOVE (6.45)
- RTX: 6.44's solid sea under the water started 2500 units from you, so near you there were blocks, a dark edge
  and its shadow, and it moved as you moved. It is now under the whole sea, near you as well. The whole surface
  looks the same as the far sea in 6.44, the same wherever you stand or look:
  - turquoise and aqua over the shallows;
  - deep blue where it is deep;
  - the foam over it.
- It is made once when the map loads and kept on the graphics card, so nothing is made or uncovered around you.
- The sea bed no longer shows through.

6.42'S TRANSLUCENT SEA, WITH THE WHOLE SEA SHOWN AT ALL TIMES (6.44)
- RTX: the translucent sea you liked (6.42) is back: the bed, sea life and depth colour show through it.
- Beyond about 2500 units from you, RTX Remix leaves the translucent water out, so the patch past it came in only
  as you walked towards it. A solid copy of the same sea, in the same colours by depth, now lies just under the
  water's surface from 2500 units out. Where RTX Remix leaves the translucent water out, that sea shows instead:
  the whole surface is drawn at all times, out to the horizon.
- MM6_DX9_render.log now lists RTX Remix's settings (rtx.conf and user.conf, next to MM6.exe), to find out why it
  leaves translucent water out further off.

THE WHOLE SEA SHOWN AT ALL TIMES (6.43)
- RTX: the sea is drawn solid, all of it, out to the edge of the play area and beyond. RTX Remix showed translucent
  water only near you, appearing as you walked towards it, whatever was tried. Solid water it shows everywhere,
  always. Its colour still follows the depth, so it reads as a real sea from a distance:
  - light aqua over the shallows and along the shores;
  - turquoise and teal further out;
  - dark navy over the deeps.
  The foam drifts over all of it.
- The sea bed and sea life no longer show through.

THE WATER SHOWN ALL THE WAY OUT, NOT ONLY NEAR YOU (6.42)
- RTX: the water only showed nearer than a line across the view, a set angle below the horizon, and moving brought
  more of it in. That angle is where the painted sky dome's lower edge was: the dome went on below the horizon,
  behind the sea, as the far ocean. Wherever it was behind the water, RTX Remix left the translucent water out and
  showed the bed. The dome now stops at the horizon, and the sea round the map runs out to the horizon itself, so
  nothing is behind the water and all of it should show at all times.

WATER THAT SHOWS AS WATER FROM AFAR (6.41)
- RTX: the whole sea is drawn at all times. The bare-looking stretch past the water near you was the bed of shallow
  water, seen through water so clear (about 70% see-through) that from a distance it read as dry ground with no water
  on it. The water is now always at least half covered: turquoise over the shallows, as you see from afar, with the
  bed still showing through, darkening to deep blue over deep water.

THE REST OF THE BROWN BAND MADE SEA, AS DEEP AS THE REST (6.40)
- The brown band still showing past the water was more of MM6's flat bare dirt at the sea's edge. 6.20 turned it into
  sea only within 20 tiles of the map's edge, and it went on further (in New Sorpigal, round the river mouth to the
  north). It is now turned into sea out to 32 tiles from the edge, so the water runs on to the far sea, with no dirt
  strip between them.
- RTX: that sea is now as deep as the rest of the sea, darkening further from land, instead of a shallow bank that
  showed its bed through clear water.

THE WATER IS BACK, AS ONE MESH OVER THE WHOLE SEA (6.39)
- RTX: in 6.38 the water did not show at all, only the bed. RTX Remix showed the translucent water when it was made
  of small triangles with gentle slopes (the water around you, with its waves), but not in whole flat 512-unit tiles.
- The whole sea is now one mesh, made once when the map loads and kept on the graphics card:
  - small triangles, each point with its own gentle slope, like a calm sea's surface;
  - its colour and translucency by the depth under it: clear aqua in the shallows, turquoise, teal, then dark aqua
    and navy where the bed is far down, out to 900 units deep;
  - the same everywhere, near and far, so nothing changes as you walk, and cheap to draw.
- The foam drifts over all of it.

THE SAME SEA EVERYWHERE, LIGHT TO DARK WITH DEPTH (6.38)
- RTX: the water around you was made differently from the rest (moving waves in a ring round you), so the sea
  changed as you walked, as if being uncovered. All of it is now made the same way, near and far: the whole sea is
  there at once and nothing changes as you move. The foam drifts over all of it.
- RTX: the sea gets deeper the further it is from land, out to 900 units, and its colour follows:
  - light, clear aqua at the shore;
  - turquoise further out;
  - blue;
  - dark navy far from land.
  The light-to-dark shading shows the depth across the whole sea. The open sea beyond the map is the dark navy of
  the deep water at the map's edge.

NO SOLID WATER, NO SHADOW UNDER IT (6.37)
- RTX: deep water was drawn solid. RTX Remix treats solid water as solid ground for the sun's light, so it cast a
  shadow on the sea bed under the clear water next to it: dark patches and bands under the shallows, and solid,
  non-see-through water over the deeps.
- All of the sea is now translucent, deep water too. RTX Remix casts no sun shadow from translucent surfaces, so
  the bed under the shallows is lit evenly. Deep water is still deep blue but a little see-through.

THE WHOLE SEA AT ONCE, NOTHING MOVING WITH YOU (6.36)
- RTX: the sea's colour and clearness now go by the depth alone, the same wherever you stand. In 6.35 they also
  went by the distance from you, and the clearer water around you showed as a lighter patch that moved as you
  walked, as if uncovering the sea. Shallows are clear wherever they are, near or far, and deep water deep blue.
- All of the sea is drawn the same way, near and far: no ring around you where it changed from translucent to solid.
- The foam is on the whole sea, not only near you.

A REAL TROPICAL SEA: CLEAR SHALLOWS, DEEP BLUE DEPTHS (6.35)
- RTX: the water was too light and clear everywhere, because RTX Remix's own glass-like water only tints, the
  same at every depth. The sea's surface now takes its colour and clearness from the depth under it and the
  distance from you, as a real tropical sea does:
  - clear aqua over the sandy shallows, where the sand ripples, sea life and light on the bed show through;
  - turquoise further out;
  - deep ocean blue, no longer see-through, over deep water and far off.
  It blends smoothly across the sea, with no patches or edges. The sea beyond the map is the far water's colour.
- The sea bed has its natural depth again: it was held at 90 units under the water in 6.25 so deep water would not
  turn dark, and deep water is now meant to be dark blue.
- The white foam stays on the waves near you.
- RTX Remix's water material is no longer drawn, so there is no need to start the game twice.

NO SEAMS, OCEAN TURQUOISE (6.34)
- RTX: the water was nearly clear in 6.33, so the sand looked dry. RTX Remix did not take the ocean textures
  (normal map and tint), and the water lost its tint with them. They are left out. The one translucent water is now
  tinted a strong Bahamas turquoise, so the sand and sea life show through it as through a real tropical sea.
- No seams: the water's pictures (its ripples and the foam) started again at every 512-unit tile, and scaled, they
  broke at each tile's edge in lines and rows. They now run on across the whole sea.
- The foam is larger and sparser, so its repeats no longer line up in rows.
- The material changes, so start the game once, quit, and start it again.

OCEAN SURFACE AND REAL FOAM ON THE ONE TRANSLUCENT WATER (6.33)
- RTX: the one translucent water now has an ocean surface of its own: a normal map of crossing wind ripples and
  swells, so the light bends and glints off it as off a real sea, and a turquoise tint that varies a little across
  it. Both are part of RTX Remix's water material, not another layer:
  rtx-remix\mods\MM6DX9Water\ocean_normal_v1.dds and ocean_tint_v1.dds, written next to mod.usda.
- The white lines are now sea foam: scattered whitecaps of lacy, bubbly foam with holes in them, trailing off
  downwind in thin broken streaks, with clear water between.
- The material changes, so start the game once, quit, and start it again.

ONE TRANSLUCENT WATER (6.32)
- RTX: the water is one translucent water only, RTX Remix's own, tinted turquoise, everywhere out to the map's edge.
  6.31's second layer (the water picture laid over it) is gone. The white lines on the waves near you stay.
- The water's material file changes again, so start the game once, quit, and start it again.

THE WATER'S TURQUOISE AND RIPPLES OVER THE TRANSLUCENT WATER (6.31)
- RTX: 6.30's water was so clear it hardly showed: the sand bed looked dry. The translucent water is now tinted a
  stronger turquoise, and the water picture (its turquoise and ripples) is laid lightly over it, everywhere out to
  the map's edge. It looks like water, with the sand, fish, corals and seaweed still showing through.
- The water's material file changes again, so start the game once, quit, and start it again.

TRANSLUCENT ALL THE WAY ACROSS, LIKE A SHEET OF GLASS (6.30)
- RTX: all of the map's water, near and far, is RTX Remix's own translucent water again, out to the map's edge.
  There are no more rings, no solid stretch and no block where they met.
- The water is now thin-walled: a turquoise-tinted surface, like a sheet of glass, rather than a body of water that
  takes up light the deeper you look into it. That depth effect made deep water and far water dark, and darkened
  the bed under the near water in steps. Now the bed and sea life show through evenly, with the same turquoise
  tint everywhere.
- The water's material file changes (rtx-remix\mods\MM6DX9Water\mod.usda). RTX Remix reads it when the game
  starts, so start the game once, quit, and start it again to see it.

NO SEAM BETWEEN THE TRANSLUCENT AND THE SOLID SEA (6.29)
- RTX: where the translucent water near you met the solid sea further out, a dark band showed. That band was the
  bed seen at a low angle through the edge of the clear water. The near water now becomes less translucent in three
  rings as it goes out:
  - clear up to about 1500 units;
  - less so up to 2600;
  - nearly solid up to 3700, where it meets the solid sea.
  The bed and sea life show plainly near you and fade out with distance, with no band.

TRANSLUCENT NEAR WATER, LESS GLINT AND SHIMMER (6.28)
- RTX: the water near you (about 3700 units) is translucent again, so the sea bed, fish, corals and seaweed show
  through it. It is the same turquoise as the sea further out, which stays solid. This replaces 6.27's faint
  images drawn on the surface.
- RTX: less glinting and shimmering as you move and look around:
  - the near waves' slopes are gentler, so the light flashes off them less;
  - the water picture has fewer bright crests;
  - the white lines are only on the water near you, not on the far water, where they flickered in the distance.

A HINT OF SEA LIFE THROUGH THE SEA (6.27)
- RTX: the sea stays the same solid turquoise surface as in 6.26, but the sea life under it now barely shows
  through: the fish, corals, seaweed and stones near you. A faint turquoise-tinted ghost of each is drawn on the
  surface, about a quarter strength, and the fish swim as they do below.

ONE SEA SURFACE EVERYWHERE (6.26)
- RTX: the water is now one plain sea surface everywhere, near and far. It uses the open sea's bright turquoise,
  with its moving waves near the eye and the white lines all the way out, lit by RTX Remix like the land.
- No more see-through layers. RTX Remix's see-through water and the depth-colour sheet under it came out dark and
  patchy over deep water and in the distance, with the ground showing through, so neither is used in RTX any more.

TRANSLUCENT WATER ALL OVER, NO DARK DEEP PATCHES (6.25)
- RTX: the dark patches were the deep water. RTX Remix's translucent water takes up light on its way down to the
  bed and back, so over a deep bed it came out dark, with the ground dimly showing through. Only the shallows were
  bright turquoise. In RTX the sea bed is now never more than 90 units under the water, like the shallow banks of
  the Bahamas, and the water lets light through over a longer distance. All of it should show as bright translucent
  turquoise, deep enough for the fish.
- The water is translucent out to 14000 units again, in place of 6.24's solid middle stretch, with the far water's
  bright turquoise past that, out to the map's edge. [Display] RtxFarWaterSeeThrough=0 gives 6.24's solid
  turquoise past the waves.

NO SEE-THROUGH PATCH IN THE MIDDLE DISTANCE (6.24)
- RTX: between the waves near the eye and 14000 units out, the translucent water still showed as a big dark patch
  you could see straight through to the bed. Cutting it into small pieces (6.23) did not change how RTX Remix shows
  it. That stretch now uses the far water's bright turquoise with the white lines, the same as past 14000 units,
  which came out right.
- Near the eye (about 3700 units) the water stays translucent, with its waves, sea bed and sea life.
- [Display] RtxFarWaterSeeThrough=1 brings back 6.23's translucent middle stretch.

TRANSLUCENT TURQUOISE OUT TO THE WORLD'S EDGE (6.23)
- RTX: the water further out came out black, while the water near the eye was bright translucent turquoise. RTX
  Remix showed the translucent water black from a low angle when it was drawn in whole 512-unit tiles, and bright
  when it was in small pieces, as the near water is. The water out to 14000 units is now cut into small pieces, with
  the waves' slopes, so it stays translucent turquoise with the white lines on it.
- Past 14000 units, where it is only a thin line at the horizon, it is drawn in the open sea's bright turquoise with
  the white lines, out to the map's edge, then the sea beyond.
- [Display] RtxFarWaterSeeThrough=0 in MM6_DX9.ini draws everything past the waves in the open sea's turquoise
  instead, if the translucent far water still shows dark on your setup.
- The open sea and the far water are a brighter turquoise, closer to the near water.

NO DARK WATER FURTHER OUT (6.22)
- RTX: the water further out came out dark and shimmering, while the water near the eye was bright turquoise. The
  far water was perfectly flat, like a mirror, and RTX Remix showed it dark at a low angle. It now has the waves'
  slopes too, like the near water, though its surface stays flat.
- RTX: past 7000 units the map's water uses the open sea's solid turquoise, as at the horizon.
- The dirt made sea in 6.20 is a shallow sandy bank, about 60 units deep, like the shallows of the Bahamas. It was
  200 deep, which made it dark.

TURQUOISE ALL THE WAY ACROSS, NO SHIMMER FAR OUT (6.21)
- RTX: the water is bright Bahamas turquoise and only a little see-through everywhere: in the shallows, out at sea
  and over the dirt made sea in 6.20, where it is only a few units deep and the brown bed showed through. It fades
  to clear only right at the shore's edge, and deepens to teal-blue in deep water. 6.20's clearer water is undone.
- The white lines on the water stop about 7000 units out. In the distance they shimmered.

THE BROWN EDGE BAND MADE SEA, CLEARER WATER (6.20)
- The brown band beyond the water was MM6's own filler: flat bare dirt bordering the sea maps out to their edge
  (the original game shows it too). On a map whose water reaches its edge, the flat dirt within 20 tiles of the edge
  and joined to it is now water, at its own height. Its ground is taken away and a sandy sea bed laid under it, with
  the same turquoise water, waves and white lines as the rest. Slopes stay as banks, so the land runs down into the
  water. The sea round the map starts at the height of the water at the edge, so the two meet with no step.
  MM6_DX9_render.log says how many tiles were made sea. Maps without sea at their edges (snow, inland) are left alone.
- RTX: the water is clearer, so the sea bed and sea life show through better. The water material lets light
  through over a longer distance, the depth colour is lighter, and the far water turns solid turquoise only
  further out.

BAHAMAS WATER ALL THE WAY OUT, ISLANDS WITH BEACHES AND REEFS (6.19)
- RTX: the map's water now shows all the way to the edge of the map. Only the water near the eye showed before;
  farther out the sea bed showed through as a wide band of brown sand. All of it is now drawn directly.
- RTX: away from the eye the water's surface turns a solid turquoise whatever the depth, as a real sea does when
  seen at a low angle, so it reads as one Bahamas-blue sheet out to the sea beyond the map. Up close it stays clear
  over the sand.
- The open sea round the map is brighter turquoise, to match.
- The distant islands look like Bahamas cays: 10 to 15 of them, mostly low, long and narrow, a few taller hills.
  Each has a white sand beach all round, lush green scrub inland and a ring of bright shallow turquoise water (the
  reef) fading into the deeper sea.

TURQUOISE WATER, SEA MEETING THE SKY, DISTANT ISLANDS (6.18)
- Islands on the horizon: 7 to 11 low green hills with grey rock and ragged coasts stand on the sea well outside
  the map (56 000 - 82 000 units out), so the world no longer ends in a bare sea. They are real 3D ground, so
  RTX Remix lights, shadows and hazes them like everything else. Each map gets its own fixed layout.
- The water is clear Caribbean turquoise. The shallows are bright turquoise, and the colour deepens to teal-blue
  with depth. The open sea and the far ocean painted below the dome's horizon now use the same teal, with a soft
  haze where they meet the sky, so no separate band shows at the horizon.
- RTX: the light patterns on the sea bed (caustics) are about twice as bright by day. The see-through water
  material is tinted more turquoise.

THE SEA BEYOND THE MAP LIKE THE ORIGINAL, DEPTH COLOUR, LOAD GAME WITH THE CONTROLLER (6.17)
- RTX: deep water is deep blue again, as in the enhancer's own picture - a sheet just under the water's surface,
  see-through over the shallows (the sand shows) and blending into a deep blue where the water is deep, smoothly
  across the bay (it picks its colour by the depth at each corner). The flat sand showing at the map's deep edges is
  covered by it.
- The sea round the map goes out in a circle (its square's corners showed as a bent edge at the horizon), and the far
  ocean painted below the horizon is the sea's own blue at the brightness of the hour (it took the sky's pink at
  dusk - the pink band between the sea and the sky).
- The main menu's Load Game screen: the controller's D-pad and sticks worked there as in the in-game menu (its
  panels), so the tick and the cross could not be reached. In the main menu they now go over that screen's own
  buttons, as on MM6's other screens.

REAL WATER IN RTX REMIX, LIKE SHADER-PACK WATER (6.16)
- RTX mode: the map's water gets RTX Remix's own translucent water material - it bends the view of the bed under it
  (refraction), mirrors the sky and the shore when looked at across it and is clear when looked down into (the
  angle decides, as on real water), and its colour deepens with the depth of water the light goes through: clear
  over the sand at the shore, turquoise further out, blue in deep water - one surface, no patches.
- How: RTX Remix gives a texture another material through a mod. MM6 DX9 writes one for its water -
  rtx-remix\mods\MM6DX9Water\mod.usda next to MM6.exe - keyed by the water picture's hash (it is always the same
  picture, so the hash stays). RTX Remix reads mods when it starts: the first time, start the game once more.
  MM6_DX9_render.log says "RTX water: ... in place" once it is set. [Display] RtxRealWater=0 removes the mod.
- Uses xxHash (BSD 2-clause, Yann Collet) to work out the hash - see xxhash_License.txt.

WATER FIXED: ONE CLEAR AQUA, A FAINT PLAY OF LIGHT (6.15)
- 6.13's three depths of water met in hard-edged triangles (RTX Remix leaves out the colours that would blend them):
  violet-blue patches on the bay. The map's water is one clear tropical aqua again (green-blue, not violet over the
  pink sand), the open sea a deep blue.
- The light on the bed was a strong tiled web: now thin, broken, faint lines drifting.

THE HORIZON: OCEAN, NO MORE BLUE STRIPES (6.14)
- At the horizon there was a light blue and a dark blue stripe between the land and the sky: the end of the sea's
  geometry far out and RTX Remix's bare background past it. The sea's geometry now ends just inside the sky dome, and
  the dome goes on below the horizon painted as the far ocean (darker downwards, hazy where it meets the sky, in the
  colours of the hour) - water all the way to the horizon.

WATER LIKE THE BLACK FLAG REMAKE'S (6.13)
- RTX mode: the water by its depth - nearly clear in the shallows (the bed in its own colours under a light aqua
  tint and the ripples' light), bluer and less see-through where it is deeper, a deep blue out at sea.
- Light playing on the bed: a soft web of bright lines drifting over the sand under the water (by day; faint at dawn
  and dusk, none at night).
- The white foam lines on the waves stay (6.12).

BLUER WATER, MORE FOAM, THE SEA TO THE HORIZON (6.12)
- The water is bluer - closer to Black Flag's open-water blue - and a little less see-through, still clear enough to see
  the bed in the shallows.
- More white foam lines on the waves (more of them, less broken up, a little brighter).
- The sea round the map goes on much farther (600 000 units out), right to the horizon - the place where the world
  ended at the horizon is covered. The sky dome now stops at the horizon (it no longer lies over the far sea).

RTX SKY: WHITE 3D CLOUDS, SMOOTHER MOVEMENT (6.11)
- The 3D cloud sheets came out nearly black (teal from the sea in them): RTX Remix took them, blended as see-through
  sheets, for lit glass, dark from below. They are now added on by their see-through-ness, which RTX Remix shows as
  light of their own: white by day, warm at dawn and dusk, faint at night - like the painted sky behind them.
- Smoother: the painted sky turns more calmly (once round in about 10 minutes), and a new painted sky (the hour or
  the weather changing) fades in over the old one in 6 seconds instead of changing at once.

RTX SKY: 3D CLOUDS THAT LOOK LIKE THE PAINTED ONES, A SKY ALWAYS MOVING (6.10)
- The 3D clouds were round blocks. Each is now three soft cloud sheets stacked a little apart - billowing patches,
  see-through at their ragged edges, made the same way as the painted sky's clouds: greyer at the bottom (the belly),
  white on top. RTX Remix lights them with its sun and sees through their edges; they drift with the wind and are
  wider (6 000 - 13 000 units). More and greyer as the weather turns.
- The sky moves all the time, visibly: the painted sky turns round once in about 6 minutes (faster in storms, on a
  smooth clock - no jump every two hours) and the 3D clouds drift about 110 units a second (more in storms).

RTX SKY: THE PAINTED CLOUDS AND THE 3D CLOUDS TOGETHER (6.09)
- The dome in the world shows the painted sky with its clouds again (6.08 took them off when the 3D clouds were on,
  leaving a plain blue): the big painted cloud cover by the time of day and the weather (white by day, warm at dawn
  and dusk, dark with stars at night, grey when it turns), with the 3D clouds drifting in front of it.
- The dome a little brighter by day (60%, [Display] RtxSkyBrightness).

RTX SKY: ROUND SUN AND MOON, WHITE 3D CLOUDS, BRIGHTER NIGHTS (6.08)
- The moon (and the sun) showed as a white square: the dome's pieces are added on as light, which ignores
  see-through-ness - their pictures are now premultiplied (the colour fades to black outside the disc): round.
- The clouds are 3D again (5.98's, whiter): puffs heaped together drifting with the wind, lit by RTX Remix's sun (and
  darker at night), their shadows moving over the land. The painted dome behind them has no clouds of its own then
  ([Display] RtxClouds3D=0: the painted clouds instead).
- The dome is brighter: 50% by day, 2.6x that at night and 1.6x at dawn and dusk (their colours are dark already).

RTX SKY DOME SHOWS AGAIN, STRIPED WALLS FIXED AT THE ROOT, A CRASH FIXED (6.07)
- The render log showed why the sky was missing: the painted sky took 18 seconds to make (on one processor core,
  with slow 32-bit floating point), and every change of the hour or weather started another 18 s without one. It is
  now made on all the processor's cores, and ddraw.dll uses SSE2 floating point - a second or two.
- The dome is a little brighter (40%, [Display] RtxSkyBrightness) and RTX Remix's background behind it 55% (shade
  lighter than 6.05, the dome not drowned as in 6.06).
- Texture tearing: 6.06 remade 33 building faces it took for streaked - faces whose texture is scaled on purpose.
  Back to 6.05's rule (the badly streaked ones only).
- The real cause of the striped walls (top of a wall right, the rest smeared into vertical stripes): the sky is drawn
  with its picture clamped top to bottom, and that setting stayed on for the whole world after it - every wall whose
  texture repeats downwards showed its last row stretched below the first repeat. The world's textures are set to
  repeat again before it is drawn (outdoors and in dungeons).
- Crash when the window lost focus (MM6_DX9_crash.log: a null call inside RTX Remix's d3d9.dll while DxWrapper let go
  of its device and MM6 DX9 released its ~600 textures into it): in RTX mode they are no longer released into RTX
  Remix's bridge then, only forgotten; everything is made anew on DxWrapper's next device.

RTX SKY DOME: NOT WHITE, ALWAYS THERE, DOWN PAST THE HORIZON; SOFTER SHADOWS; STREAKS (6.06)
- The sky dome showed (6.05) but white: RTX Remix gives additive surfaces their light at full strength. The dome's
  picture is the painted sky darkened to 22% now ([Display] RtxSkyBrightness, in percent - higher = brighter sky).
- Changing the time of day (or the weather) left no sky for a moment, then a white one: while the next painted sky
  is made, the last one stays on the dome (no plain stand-in any more).
- The dark blue band between the far end of the sea and the sky: the dome now goes on below the horizon and covers it.
- Shadows were very dark: RTX Remix's background (which also lights the shade) had been dimmed to 30% for the dome;
  80% now.
- Streaked building walls: faces whose texture barely changes along one direction (less than half a texel per unit,
  0.2 before) get that direction made again from their corners - the walls still streaked were stretched a little
  less badly than 6.05 looked for.

RTX: THE SKY AS A REAL DOME IN RTX REMIX'S WORLD, NO OVERLAY (6.05)
- The sky laid over RTX Remix's picture (5.96 - 6.04) is off. The painted sky is now a real dome in the 3D world,
  85 000 units out round the eye (past the whole map), down to the horizon, drawn with additive blending: RTX Remix
  path-traces it as a surface that gives off its own light (its emissive blending) - it is not lit, casts no shadow
  and does not block the sun. The sun and the moon sit on it by the hour; its clouds drift.
- RTX Remix's own background behind it is dimmed (the dome's light is added on top of it).
- If the dome does not show: [Display] RtxSkyOverlay=1 brings back the overlay (and RtxWorldSky=0 takes the dome
  away). If it shows too dark or too bright: rtx.emissiveBlendOverrideEmissiveIntensity in rtx.conf (RTX Remix's
  brightness for everything drawn with additive blending, 0.2 by default) - tell me which, it can be set from here.

NIGHT IS DARK AGAIN IN RTX MODE (6.04)
- Since 5.97 RTX Remix's background was set to the painted sky's colour (so no rim of another colour shows at the
  sky's edges). RTX Remix lights the world with that colour as well - and the painted sky's clouds are much brighter
  than the night itself, so at night the town was lit up as if by day. The background now keeps the sky's hue but
  at the brightness of the hour (dark at night, as before 5.97), and the night sky's clouds are darker.

RTX SKY: FASTER, SHARPER, MATCHING THE WORLD (6.03)
- Frame rate: the sky was made on our own device every frame - the world drawn twice more (once without its sky,
  once the sky alone) and both pictures read back from the graphics card. Now only the check of where the sky shows
  is made there (once, at half size); the sky itself is drawn straight on RTX Remix's device with RTX Remix's own
  camera of that very frame - nothing read back for it, at full sharpness (no half-size blur).
- The grass was still left out of that check in RTX mode (6.02 did not reach it): it is in now, near grass only
  (the grass far off never stands against the sky), so the sky is no longer laid over grass.
- RTX Remix's background behind the sky's edges is the painted sky's colour just above the horizon.

RTX SKY: NO LONGER LAID OVER GRASS AND HILLTOPS (6.02)
- The check for what stands in front of the sky left the grass out (and the rain), so the sky was laid over grass
  blades against the sky and over the tops of grassy hills. The grass is in it now - the very same grass RTX Remix
  shows (still, crossed tufts) - and the rain too.
- The sky no longer leans over the edge of anything: only pixels that are sky get it, those right beside the world
  fade out (RTX Remix's background, in the sky's colour, shows there).

RTX SKY: NO FLICKER, NO WHITE OUTLINES, IN MENUS TOO (6.01)
- Flicker: a frame the sky could not be made for (or the enhancer showing a frame without its world note) showed
  RTX Remix's plain background for that frame - a blue flash. The last sky is kept for half a second instead.
- The white / blue outlines round trees and roofs: the check for what stands in front of the sky was made at a
  quarter of the frame's size - its blocky edge left a rim of RTX Remix's background colour. It is made at half size
  now (the same as the sky), and the sky's edge is softened over a pixel, leaning a little over the world's edge;
  RTX Remix's background is the sky's colour along those edges (not its average), so what rim is left blends in.
- The game menu and other screens over the world (the world dimmed behind their glass) have the sky too - it no
  longer turned blue when a menu opened.

A DRAMATIC SKYRIM-LIKE SKY (6.00)
- The painted sky is new: big billowing heaps of cloud over most of the sky, bright white where the light falls on
  their tops and thin edges, heavy grey-blue bellies, deep blue showing through the gaps - like Skyrim's. The clouds
  are lit as a heaped surface (their slopes towards the light bright, away from it shaded, thick parts darker
  underneath). Warm and glowing at dawn and dusk, dark with stars between them at night, closing in grey when the
  weather turns. Twice as sharp as before (2048 x 1024), and no longer compressed (no blocky banding).
- RTX mode: this sky is the one laid in behind the world (as in 5.97); the 3D clouds of 5.98 - 5.99 are off by
  default now (the painted ones look like the reference) - [Display] RtxClouds3D=1 brings them back.
- MM6_DX9_render.log now says every 10 s why the RTX sky is not laid in, if it is not ("RTX sky: ..." lines).

RTX SKY: THE PAINTED SKY BACK BEHIND ROUNDER 3D CLOUDS (5.99)
- The painted sky is back behind the 3D clouds: its colours by the hour (blue day, warm dawn and dusk, dark night),
  the glow at the horizon, the sun, the moon and the stars - without its painted clouds (the clouds are the 3D
  ones). RTX Remix's own background is the sky's colour, so where the two meet nothing stands out.
- The 3D clouds are rounder: each a body of big puffs with smaller ones heaped on top and round the sides, smooth
  and a little lumpy, flat underneath (cumulus) - no more faceted blocks.
- Why the sky is laid in and not handed to RTX Remix: RTX Remix should take a dome drawn at the far end of the depth
  range as its sky (it does so in its source) - here it has only ever shown the clear colour. MM6_DX9_render.log and
  RTX Remix's own log (rtx-remix\logs\remix-dxvk.log or .trex\logs) would show why.

RTX SKY: REAL 3D CLOUDS, NO OVERLAY (5.98)
- The flat sky picture laid over RTX Remix's view (5.96 - 5.97) is gone (it never matched RTX Remix's own frame
  exactly: it slid and flickered against trees and roofs while looking around). [Display] RtxSkyOverlay=1 brings it back.
- The clouds are now real 3D shapes in the world, 5 000 - 10 000 units up: puffs heaped together, flat underneath,
  drifting with the wind. RTX Remix path-traces them like everything else - lit by its sun, darker underneath, their
  shadows moving over the land - so nothing is laid over the picture and nothing can slide or flicker. Few, white
  clouds in fair weather; more and greyer when cloudy; a low dark ceiling of them in storms; dark at night.
- Behind them RTX Remix's background is the sky's colour for the hour and the weather (blue by day, warm at dawn and
  dusk, dark at night). [Display] RtxClouds3D=0 turns the 3D clouds off.

RTX SKY: SMOOTH AND NO BLUE OUTLINES (5.97)
- The 5.96 sky could be made only every 2nd or 3rd frame on a busy card, so it trailed behind while looking around,
  and its edges were cut hard, leaving a blue line around trees and buildings. Now the check for what stands in front
  of the sky is drawn at a quarter size without the grass, sea life and rain (much quicker), every frame, nothing
  skipped; the sky is laid under the interface as its own picture, smoothly scaled with soft edges; and RTX Remix's own
  background behind it is the painted sky's colour, so no blue shows at the edges any more.

THE PAINTED SKY IN RTX MODE (5.96), STREAKED BUILDING TEXTURES (5.95)
- RTX mode: RTX Remix kept showing a flat blue sky - that blue is only the clear colour; none of the sky draws ever
  reached its picture. The sky is now made on our own Direct3D 9 device every frame at half size: the world without its
  sky (to find where nothing is in front of the sky) and the painted sky alone - clouds, sun, moon, stars, dawn, dusk,
  night and the weather, the same sky as without RTX. It is put into the frame's interface layer where the world
  shows through and nothing stands in front, so RTX Remix lays it over its picture like the HUD. Nothing to set: it is
  on by itself ([Display] RtxSkyOverlay=0 turns it off). On a slow card it is made every 2nd or 3rd frame by itself.
- The 5.94 sky dome inside RTX Remix's world is off now ([Display] RtxWorldSky=1 brings it back).
- Buildings, bridge ramps and other model faces whose stored texture positions did not change along one direction
  (the picture smeared into long stripes) get that direction made again from the face's corners. The log
  (MM6_DX9_render.log) counts how many faces were fixed.

A REAL SKY IN RTX MODE - AS PART OF THE WORLD (5.94)
  * Every way of handing RTX Remix a sky of its own (draw order, depth
    range, sky camera - 5.12 to 5.50) gave a flat colour at best. The sky
    is now real geometry in the world, drawn with the world's own camera:
      - a dome 40 000 units round you with the painted sky - its colours by
        the time of day (night, dawn, day, dusk) and the weather, its
        clouds drifting, the stars at night;
      - the sun and the moon on it, where the hour puts them (the same path
        as the world's lighting), the moon across the sky from the sun.
    It is added on as light of its own (additive): RTX Remix shows it
    unlit, as it is, and it does not block the sun or cast shadows; it lies
    behind everything nearer. RTX Remix's own sky behind it stays a dim
    copy of the colours (for its light from the sky).
  * MM6_DX9.ini [Display] RtxWorldSky=0 goes back to 5.50's way.

REEDS, GRASSES AND FLOWERS AS 3D PLANTS (5.93)
  * GPU world / RTX: thin, airy decorations - reeds, tall grasses, ferns,
    flowers, weeds - were made into a solid "puffed" shape like rocks and
    bushes, which lost their thin blades (a lump, or next to nothing). They
    are 3D plants now: the picture on four upright cards crossing in the
    middle, 45 degrees apart, cut out by the picture - full and leafy from
    every side, casting real shadows in RTX Remix. Bushes, rocks, statues
    and trees stay as they were.

GAME MENU: PAGES OPEN UNDER THE POINTER, LB / RB CHANGE SETTINGS (5.92)
  * The settings pages below SETTINGS (Display & performance, Effects,
    World & nature, Interface & language, Key bindings, Controller,
    Gameplay, Experimental) open as soon as the pointer - or the D-pad - is
    on them, no click needed. Sound & controls (MM6's own window) still
    opens with a click / A. launch.exe changes MM6GE_65_GameMenu.lua
    (backup *.lua.orig, exact match only).
  * Controller in the game menu: the left stick does nothing any more; LB /
    RB change the setting under the cursor one value back / on (held:
    repeats). Scrolling: the D-pad at the last row (5.91). The right stick
    moves the cursor.

GAME MENU: D-PAD ALONG THE PANELS, SCROLLING AT THE END (5.91)
  * Controller in the game menu:
      - D-pad up / down goes along the panel the cursor is in - the pages
        on the left, or the settings on the right - each one lit as the
        cursor is on it;
      - left / right goes over to the other panel, to the row at about the
        same height (in a row of several buttons - the presets - along
        that row first);
      - at the last (or first) row shown, down (up) scrolls the list on and
        the cursor goes to the row that came next.

GAME MENU: THE STICKS SWAPPED (5.90)
  * Controller in the game menu: the left stick now scrolls (up / down)
    and changes the setting under the cursor (left / right); the right
    stick moves the cursor. The D-pad still goes from button to button.

RB ONLY OPENS REST, R3 = RIGHT CLICK, START SKIPS MOVIES, SAND STORM (5.89)
  * Controller:
      - RB in the game view only opens the rest screen - it rested at once
        before (its R key was still held when the screen opened).
      - The right stick pressed in, on every screen other than the game
        view (menus, houses, chests, character pages): a right click, held
        as long as the stick is.
      - B skips MM6's movies (the death movie, the intro) as Escape (Start until 6.63)
        does.
  * RTX mode: MM6's movies (the death movie, the intro, the ending) fill
    the whole screen now, stretched and smoothed - before they were shown
    at their own small size in the middle with black around them.
  * The enhancer's sand storm (an orange veil over the picture, cut off in
    big blocks) is left out while MM6 DX9 draws the weather - its own sand
    storm in the 3D world stays (as for fog and storm mist in 5.52).

Y OPENS THE INVENTORY (5.88)
  * Controller: Y opens the Inventory again (in the game view; on the
    character pages the Inventory, on it the item info) - also in settings
    saved by 5.80 - 5.87, where Y was the game menu. Start stays the game
    menu. Y can be changed again in the game menu > Controller.

TYPING A SAVE NAME: NO OLD NAME BLINKING BACK (5.87)
  * Save page: a name erased with Backspace showed the slot's old name
    again, and with MM6's blinking caret the old name kept flashing back.
    The name being typed now stays exactly as typed - empty too - with a
    steady caret, so a new name can be written in its place. launch.exe
    changes MM6GE_65_GameMenu.lua (backup *.lua.orig, exact match only).

SAVE / LOAD / CANCEL LIGHT UP UNDER THE POINTER (5.86)
  * The game menu's save and load pages: the Save (Load) button was lit all
    the time, Cancel only got a gold rim. Both light up (filled, gold) only
    while the pointer is on them now, as every other button. launch.exe
    changes those two lines of MM6GE_65_GameMenu.lua (backup *.lua.orig,
    only on an exact match).

RB = REST IN THE GAME VIEW (5.85)
  * Controller: RB in the game view opens the rest screen. On the
    character pages LB / RB still switch the pages; elsewhere RB does what
    it did.

ITEMS LIE ON THE GROUND AS 3D OBJECTS (5.84)
  * GPU world: items at rest on the ground - armour, boots, helmets,
    horseshoes, weapons, gold, potions, scrolls - are no longer pictures
    standing up and turning with you: each is a solid 3D body made from
    its picture (5.82), lying flat on the ground, turned its own way, with
    its thickness upwards. Clicking it works where it lies. Items in
    flight (thrown, dropped, spells) stay upright. Needs "3D creatures &
    items" (World & nature) on.

NO MOONWALKING (5.83)
  * GPU world: monsters and people walking across the view looked as if
    they ran backwards - the picture for their view direction was chosen
    the other way round than MM6 does (left and right swapped). It is
    MM6's own choice now: seen from the side, they face where they go.

EVERY SPRITE A 3D BODY (5.82)
  * GPU world: not only the decorations (4.88) - monsters, people, items on
    the ground and spells are solid 3D bodies now too, made from their own
    pictures the same way: the outline puffed up front and back, rounded
    inside. Every animation frame and view direction gets its own body,
    turned to face you as the picture did; a new picture's body is made in
    the background (a few per frame - its first frames can be flat). In
    RTX Remix they cast real shadows and catch light from the sides, and
    each body can be replaced with a model in the RTX Remix toolkit.
  * Game menu > World & nature: "3D decorations" and "3D creatures &
    items" (MM6_DX9.ini [Display] Sprites3D / Sprites3DAll).

Y: ONLY THE GAME MENU (5.81)
  * Controller: Y only ever opens the game menu now - as Start - on every
    screen (on the character pages it no longer opens the Inventory / item
    info; the left stick press is the right click there, 5.67). In the
    game menu's Controller page Start, Y and Select show as fixed.

Y OPENS THE GAME MENU (5.80)
  * Controller: Y's default is now the game menu (as Start) - also in
    settings saved before (Y was the inventory). On the character pages Y
    still opens the Inventory / item info. Another action for Y: game menu
    > Controller > Y.

D-PAD SNAPS TO THE GAME MENU'S BUTTONS AGAIN (5.79)
  * The D-pad found no buttons in the game menu: the character screen's
    click places stay in the enhancer's table after that screen closed and
    were taken for the game menu's (where nothing is snapped to). The game
    menu's own buttons and rows come first now.

RIGHT STICK LEFT / RIGHT CHANGES SETTINGS IN THE GAME MENU (5.78)
  * Controller in the game menu: the right stick right = the setting under
    the cursor's right arrow (next value), left = its left arrow (the one
    before); held, it repeats. Up / down still scrolls (5.75). The left
    stick moves the cursor, the D-pad goes from row to row.

GAME MENU: THE D-PAD ONLY GOES FROM BUTTON TO BUTTON (5.77)
  * Controller in the game menu: the D-pad moves the cursor only onto the
    menu's buttons and settings rows - never freely (before, with nothing
    further in that direction, it moved the cursor a step). At the last one
    in a direction it stays where it is. Free movement is the left stick's.

GAME MENU: D-PAD SNAPS, LEFT STICK MOVES FREELY (5.76)
  * Controller in the game menu (and its save, load and sound & controls
    pages): the D-pad jumps from button to button (always, whatever "D-pad
    snaps in menus" says), the left stick moves the cursor freely - no
    steps, no pulling onto buttons. The right stick scrolls up / down (5.75).

RIGHT STICK SCROLLS IN THE GAME MENU (5.75)
  * Controller: in the game menu (and its save, load and sound & controls
    pages) the right stick up / down scrolls the list, like the mouse
    wheel - faster the further it is pushed. Left / right still moves the
    cursor; elsewhere the right stick is the cursor as before.

START = GAME MENU, SELECT = 3D WORLD ON / OFF (5.74)
  * Controller: Start always opens the game menu (the Graphics Enhancer's).
  * Select switches the 3D world on the graphics card off and on again
    while you play (off: the enhancer's own picture of the world). This
    works when the game was started with "3D world on graphics card" on -
    that is set up at the start; started without it, Select does nothing
    (switch it on in Display & performance and restart).

NO MAGENTA SCREEN WHEN SWITCHING THE 3D WORLD, NO MAGENTA BLOCK (5.73)
  * Switching "3D world on graphics card" (or the Mode) in the game menu
    turned the screen magenta: the running game took it at once, the world
    became the key colour with nothing drawn under it. Both are used from
    the next start only now, as the row says.
  * The magenta block in the game menu's help panel: the floppy disk's
    corner was filled with the key colour, and the enhancer's menu backdrop
    is taken from that picture as it is. The corner now gets the colour
    next to it instead.

NO MAGENTA BLOCK IN THE GAME MENU (5.72)
  * 5.64's floppy disk fix cleared its corner of the picture every frame -
    also over the enhancer's finished game menu, where it showed as a
    magenta block in the help panel. It is cleared only before the menu is
    drawn now.

MM6 DX9'S SETTINGS INSIDE THE GAME MENU (5.71)
  * MM6 DX9's settings are now rows of the Graphics Enhancer's game menu
    itself, on the page where they belong - no separate menu needed:
      Display & performance  Mode (Normal / RTX), Display mode, Display,
                             Resolution, Aspect ratio, Refresh rate,
                             Frame rate, 3D world on graphics card,
                             Enhancer Full HD on graphics card, Restart
      Effects                RTX Remix's effects (RTX mode): volumetric
                             light, fog, bloom, water waves, reflections,
                             motion blur
      Gameplay               Pause while in menus, Intro videos
      Controller (new page)  Controller on / off, cursor speed, stick
                             deadzone, D-pad snapping, cursor magnet, what
                             every button does, the combos
    They look and work like the enhancer's own rows: click (or the right
    arrow) for the next value, the left arrow / right click for the one
    before; the help panel explains the row under the pointer. Changes are
    saved at once.
  * The 5.69 buttons under Experimental are gone again. F10 still opens
    MM6 DX9's own menu (keyboard), e.g. for the keyboard remapping.
  * launch.exe changes MM6GE_65_GameMenu.lua for this (backup *.lua.orig,
    only on an exact match).

MM6 DX9'S MENUS IN THE ENHANCER'S LOOK (5.70)
  * MM6 DX9's own menus (F10, and the buttons under Experimental in the
    game menu) are drawn like the Graphics Enhancer's menus now: black
    panels with a thin gold frame and gold corner pieces, a book serif
    (Palatino) for all text, titles in gold italics, cream text, gold and
    dark bronze for frames, lines and the chosen row, small corners
    instead of round ones - no more blue-grey.

MM6 DX9'S MENUS IN THE GAME MENU (5.69)
  * The Graphics Enhancer's game menu has MM6 DX9's own menus under
    Experimental now (section "MM6 DX9"):
      MM6 DX9 menu            its whole menu (as F10)
      Controller & display    the controller's buttons and combos,
                              resolution, frame rate, RTX Remix
      Graphics (MM6 DX9)      the 3D world on the graphics card, water,
                              sky, weather and more
    Click (or A on the controller) opens it over the game menu; closing it
    goes back to the game menu.
  * launch.exe adds the rows to MM6GE_65_GameMenu.lua (backup *.lua.orig,
    only when the file matches exactly).

SELECT = GAME MENU (5.68)
  * Controller: Select (Back / View) only ever opens the game menu (the
    Graphics Enhancer's), as Start does - whatever it was bound to in the
    controls before.

LEFT STICK PRESS = RIGHT CLICK ON THE CHARACTER SCREEN (5.67)
  * Controller: pressing the left stick in on the character screen (stats,
    skills, inventory, awards) is a right click - item and stat info, held
    as long as the stick is held. Everywhere else it does what it did.

CONTROLLER MENU BUTTON: NO STUTTER (5.66)
  * Two differences to the keyboard's Escape made the controller's menu
    button stutter or fail:
      - its Escape was held 150 ms - still down when the menu had opened,
        so the menu could take it as its own Escape and close again. It is
        as short as a key tap now (40 ms);
      - the first controller press switches the screens' button prompts to
        the controller, and the game menu that was just opening was rebuilt
        for that - a stutter, sometimes no menu. The open menu is left as
        it is now (its prompts change the next time it opens).

CONTROLLER: THE GAME MENU OPENS ON THE FIRST PRESS (5.65)
  * The menu button sometimes did nothing and had to be pressed several
    times:
      - just after the menu was closed, MM6 DX9 still thought the menu was
        up (its copy of the screen is a few frames old) and dropped the
        press - MM6's own screen number is read at the moment now;
      - MM6 sometimes misses the Escape: if the game view is still there
        half a second later it is sent again (twice at most);
      - a second press while the first is on its way is not sent (it
        closed the menu that was just opening).

GAME MENU OPENS AGAIN (5.64)
  * 5.62 broke the Graphics Enhancer's game menu: to hide MM6's old menu it
    cleared MM6's whole picture - but the enhancer builds its menu's
    background from that picture, found nothing and drew no menu at all
    (Escape / the controller's menu button seemed to do nothing, pressing
    again closed the invisible menu). That is undone.
  * The floppy disk is now cleared on its own (only its corner of MM6's
    picture), so it does not end up in the menu's background.
  * The last picture is held at most 3 s while the enhancer's menu comes
    (as in 5.60).

ONLY THE ENHANCER'S GAME MENU (5.62)
  * MM6 DX9's stand-in game menu (5.55 - 5.61) is gone again: Escape and
    the controller (Start, and now Back too) open only the Graphics
    Enhancer's game menu. Until its first picture is drawn the last picture
    stays up, so MM6's old menu does not flash.
  * MM6 DX9's own settings menu is still on F10 (keyboard).
  * 5.63: MM6 DX9's blue game menu can no longer be opened at all.
  * The floppy disk (and the rest of MM6's old menu picture) no longer
    shows: while MM6's menu is up and the enhancer's is not drawn over it,
    MM6's old picture is cleared - the world shows instead.

GAME MENU: NO OLD FLOPPY DISK SCREEN (5.61)
  * With the game menu open and the window in the background (or between
    the Graphics Enhancer's menu pictures) MM6's old menu could show as the
    darkened world with its floppy disk in the corner. The last picture now
    stays up for as long as the enhancer's menu is not drawn.
  * MM6 DX9's stand-in game menu (5.60) no longer opens while the game
    window is in the background.

GAME MENU OPENS AT ONCE (5.60)
  * 5.59: Escape seemed to do nothing for a second (the last picture was
    held while waiting for the Graphics Enhancer's menu, which did not
    come) - pressed again, it closed the menu before it was seen. Now MM6
    DX9's own game menu opens 0.15 s after MM6's whenever the enhancer's
    menu is not on screen. If the enhancer's menu does come, it is used.
    Escape / B closes the menu again and the game resumes.

GAME MENU OPENS WITHOUT A GLITCH (5.59)
  * Opening the game menu (Esc, or Start / the menu button on the
    controller) no longer flashes MM6's old menu or the old interface:
      - while the Graphics Enhancer's own menu is coming, the last picture
        stays up (up to 3 s, every time - before, only once its menu had
        been seen in this game);
      - when the enhancer will not draw its menu (New HUD off, its menu
        module not ready), MM6 DX9's own game menu opens at once.

LT / RT SWITCH HEROES ON EVERY SCREEN (5.58)
  * Controller: LT / RT choose the previous / next hero on every screen
    other than the game view - houses and shops (who talks, buys, trains),
    chests, the character pages and the other menus.

LOOT ALL NOT LIT ALL THE TIME (5.57)
  * The chest window's Loot All button was drawn lit by the Graphics
    Enhancer itself, all the time. launch.exe now changes those two lines
    of MM6GE_64_CharScreen.lua (backup *.lua.orig, only on an exact match)
    so it is drawn like Close; it lights up only under the pointer.

BUTTONS LIT ONLY UNDER THE POINTER (5.56)
  * The Kodex buttons light up only while the pointer is on them: Loot All
    and Close in chest windows, Back / Enter / Travel / Leave in houses and
    on the dungeon and travel screens (Loot All and Enter / Travel were lit
    all the time).

NO OLD GAME MENU IN DIRECT3D 9 / RTX MODE (5.55)
  * MM6's own game menu (Escape: Resume Game, Controls, New / Load / Save
    Game, Quit) came up as the old 640x480 picture with the old interface
    around it (minimap, floppy disk, stone frame) whenever the Graphics
    Enhancer did not draw its own game menu - e.g. with its New HUD off.
  * Now, when MM6's menu is up and no enhancer picture comes, MM6 DX9's own
    game menu opens over it and covers the screen. Its choices work through
    MM6's menu (Save, Load, New game, Quit, Quick save / load); leaving it
    (Resume, Esc, B) resumes the game. "Classic menu" in it leaves MM6's
    own menu up if you want that one.
  * With the enhancer's game menu shown as usual nothing changes.
  * Dungeon / travel screens: "Back" now presses MM6's own cancel button of
    that window (5.53 sent Escape, which could go on and open the game
    menu); "Enter" / "Travel" is lit and does what the picture does.

CHEST WINDOW CLICKS, LT / RT IN CHESTS (5.54)
  * The real cause of the dead chest buttons: MM6 DX9's own HUD (portraits
    at the bottom, the map in the top right corner) kept taking the clicks
    on its places on every screen, also where it is not shown. In the
    chest window that was the Loot All and Close buttons (bottom band) and
    the top right of the chest grid (the map corner) - those clicks never
    reached the game. The HUD now takes clicks only in the game view.
  * Controller: LT / RT in a chest window switch to the previous / next
    hero (and his backpack), as on the character pages.

BACK / ENTER / TRAVEL ON THE DUNGEON AND TRAVEL SCREENS (5.53)
  * On the Graphics Enhancer's Kodex screen for entering a dungeon (and
    for travelling), "Back" did not go back and "Enter" / "Travel" did
    nothing - only a click on the picture worked. Their clicks went to
    fixed places of MM6's old screen where nothing is. Now Back is MM6's
    Escape and Enter / Travel does exactly what the click on the picture
    does.

NO GREY VEIL OVER THE SKY IN STORMS (5.52)
  * With MM6 DX9's weather on (rain, fog and clouds drawn in the 3D world),
    the Graphics Enhancer's own distance fog and storm mist were still
    painted into the picture - from MM6's depth buffer, which does not
    match the world drawn on the graphics card. They came out as a flat
    grey veil over the world and most of the sky, cut off in big blocks.
    Both are left out now while MM6 DX9 draws the weather (its own fog,
    rain and clouds stay).

ROUND SHORE EDGES AGAIN, CHEST LOOT ALL, BUTTON HIGHLIGHT (5.51)
  * The shore's edge is round again. 5.50 traced it in steps of two texels,
    which made it angular; now it is traced texel by texel as before, the
    pieces are joined into lines, smoothed and thinned out (a point every
    40 units) - round, and still as few pieces as in 5.50.
  * Chest window (the Graphics Enhancer's Kodex look) with AutoLoot:
      - "Loot All" works: AutoLoot looked for its button where MM6's old
        chest screen has it, not where the Kodex window draws it.
      - Items in the top right of a big chest can be picked up: AutoLoot's
        old button place lies over those cells, and a click there was taken
        as "Loot All" (the item never reached the game).
      - Controller: X in the chest window = Loot All (the cursor goes onto
        the button and clicks it).
  * The hovered button lights up: Loot All and Close in the chest window,
    Back / Travel / Leave / Enter in houses.
  * RTX Remix's log is not remix-dxvk.log in every Remix version: look in
    the game folder (and its "rtx-remix\logs" folder) for a .log file with
    "remix" or "dxvk" in its name, e.g. d3d9.log or MM6.exe_d3d9.log, or
    in %LOCALAPPDATA%\NVIDIA\RTX Remix. Send it together with
    MM6_DX9_render.log if the sky still does not show.

LIGHTER: SEA LIFE AND SHORES CUT DOWN (5.50)
  * Your render log showed far too much: 1000 - 1300 reefs, 1400 - 1800
    seaweed meadows and 4000 - 5000 schools of fish on one map, a water bed
    of 675 000 triangles, 650 000 foam and almost a million water-edge
    vertices, 5.3 s to build the map. Now:
      - reefs on about one water tile in 125, meadows one in 85, lone fish
        schools one in 330 (a few dozen of each on a map, each as full as
        before, fish round every reef and meadow);
      - the shore edges traced in steps of 32 units (was 16): a quarter of
        the pieces for the bed's edge and the foam;
      - the water-edge skin (switched off since 5.38) no longer made.

THE SKY IN RTX REMIX BY ITS CAMERA TOO (5.49)
  * RTX Remix showed no sky (no clouds, sun or moon) - only its clear colour.
    launch.exe now also sets rtx.skyAutoDetect = 1: the sky dome, its
    clouds, sun, moon and stars are all drawn round their own camera (at
    the world's centre, without depth test, as the frame's first draws),
    the world round the party's - RTX Remix takes the first camera it sees
    as the sky camera. The HUD is a screen-space draw and is not taken for
    sky (the trouble 4.24 had with this mode). The depth range and draw
    order rules stay too. rtx.skyForceAutoDetectedToReproject = False (the
    sky rasterized into RTX Remix's sky, not put into the world).
  * MM6_DX9.ini [Display] RtxSkyAutoDetect = 0 / 1 / 2 to choose (1).

REEFS AND SEAWEED BACK, FASTER WATER (5.48)
  * Reefs and seaweed missing: 5.46 made the 3D shapes of all of a map's
    sea life at once and stopped at its triangle limit after the first
    reefs at the top of the map - most reefs and seaweed never showed. Now
    each piece is only recorded (where, what, how big) and its 3D shape is
    made near the eye: everything within 6000 units, made again when you
    have moved 1500 units. Every reef and meadow shows, and far less memory.
  * Faster water: the map's water is in blocks of 8 x 8 tiles; the blocks
    away from the eye are kept on the graphics card (their lapping by a
    transform), only the blocks near the eye are made every frame with their
    waves. Before, all of the map's water was made and sent every frame
    (and twice, for the white lines).
  * The render log says how much sea life is drawn and how.

THE PAINTED SKY ON THE 3D SKY DOME (5.47)
  * The painted sky - 1024 x 512, made on a worker thread for the time of
    day and the weather: its colours, the glow at the horizon, its clouds,
    the stars - is laid on the 3D sky dome (Direct3D 9 geometry around the
    world) and drifts slowly round, the clouds moving (faster in storms).
    RTX Remix takes the dome as its sky (by its depth range and as the
    frame's first draws, 5.13) - no tagging. Until a painted sky is ready
    the dome shows the plain sky colours. The sun, moon and stars are
    still drawn over it.
  * The painted skies are compressed (DXT1) and kept in the texture cache.

SEA LIFE IN 3D (5.46)
  * Fish are 3D: rounded bodies (each kind its own length, height and
    width - flat tall angelfish, long thin barracudas, stout groupers...),
    coloured skins with a darker back, lighter belly and eyes, an upright
    forked tail fin, and the tail swinging as they swim.
  * Corals are 3D: brain coral domes, low branching clumps and tall
    branching coral trees, in pink, orange, purple and yellow.
  * Stones are lumpy 3D rocks; seaweed is 3 - 5 bending blades standing up
    from the bed (green seaweed or olive kelp).
  * Starfish, shells, urchins and sand dollars stay flat on the bed.
  * Reefs a little rarer (one water tile in eleven) to keep the 3D within
    the game's memory (at most 180 000 triangles a map, kept on the
    graphics card only).

LIFE CLUSTERED IN REEFS AND MEADOWS (5.45)
  * The sea life gathers together: reefs are denser (22 - 41 pieces packed
    into less than a tile - corals, stones, urchins, starfish, shells and
    seaweed), each ringed with seaweed, their fish schools close around
    them; the seaweed meadows are packed tighter too. Few things lie about
    alone any more, and fewer schools wander the open water.

MORE KINDS OF FISH, LARGER (5.44)
  * Eight kinds of fish, each school its own: clownfish, blue tangs, yellow
    tangs, angelfish, parrotfish, groupers, barracudas and sardines - all
    larger than before (12 - 72 units long). Big fish swim alone or in
    small groups on wider circles; sardines in big shoals.

SEAWEED MEADOWS, BIG CORAL REEFS, MORE FISH (5.43)
  * Seaweed meadows: about one water tile in eight starts a large patch
    (14 - 33 tall seaweeds, up to 170 units, over more than a tile), with a
    school of fish in it.
  * Coral reefs twice as often and much larger: 16 - 33 pieces spread over
    about a tile and a half - big corals (up to 200 units), standing coral
    fans, stones, urchins, seaweed - with two or three schools of fish
    (6 - 14 fish each) around every reef.

THE SEA FLOOR IN THE GAME'S GROUND COLOURS (5.42)
  * The sea floor takes the colour of each map's own shore ground: the
    average colour of its beach pictures, brought to the sand's brightness,
    half-way mixed into the sand - the game's ground going on under the
    water.

A REAL SEA FLOOR (5.41)
  * The bed's texture (5.38's web of light lines looked like tiles or cracked
    mud) is a sea floor now: fine, speckled sand in soft, broken ripples,
    lighter and darker drifts of it, patches of sea grass, scattered shell
    grit and pebbles - twice as large (it repeats every 600 units).

SEA LIFE: CORAL, REEFS, ROCKS, SEAWEED, FISH (5.40)
  * The bed is alive: starfish, scallop shells, sea urchins, sand dollars,
    corals and stones lie on it, and seaweed stands up from it (up to just
    under the surface) - each tile's own, the same every visit.
  * Reefs here and there: clusters of corals (lying and standing up),
    stones, urchins and seaweed.
  * Schools of little fish swim round over the deeper parts and around
    every reef.

THE TEXTURE CACHE CLEARED WITH EVERY NEW VERSION (5.39)
  * The MM6DX9Cache folder remembers which MM6 DX9 version filled it
    (version.txt). When a different version starts, the folder is emptied
    first and filled again - nothing old is ever used. The render log
    says when it was cleared.

SURF AT THE SHORE, CARIBBEAN WATER (5.38)
  * The shore is surf now: dense lacy foam over the wet edge and two or
    three thin lines of foam out in the water (the waves before they
    break), washing in and out. The layers of water over the wet edge
    (5.35 - 5.37, they showed as strips) are gone.
  * The water as in Black Flag: bright turquoise and very clear, the sand
    showing through, sparkling crests.
  * The bed: bright, warm sand with soft ripples and the light's caustics as
    an uneven web of thin bright lines - no more tile grid.

LOADING AND SPEED (5.37)
  * The shore foam and the water's skin over the wet edge (5.30 - 5.36)
    were sent from the game's memory every frame - on maps with long
    shores millions of vertices a frame (the skin three times over): the
    game crawled and seemed to load for ever. They are kept on the graphics
    card now, like the bed.
  * The shore pictures' colours carried under their see-through edge in two
    sweeps instead of up to 16 rounds (an HD picture: 15 ms).
  * The render log says how long each outdoor map took to build and how big
    its shore pieces are.

MORE WATER OVER THE LINE (5.36)
  * The water's skin over the wet edge is wider (from 16 units under the
    beach's edge to 19 units out, overlapping the water) and three layers
    thick, so the light bed under it no longer shows through as a line.

WATER OVER THE LAST THIN LINE (5.35)
  * The thin light line of bed between the water and the beach is covered
    by a skin of the same clear water, laid over the bed where the bed is
    still above the water's level - from under the beach's edge out to
    where the bed goes under. The foam lies over it (it was hidden under
    the bed there in 5.34).

NO GAP AND NO LIGHT STRIP: FOAM ON THE WET EDGE (5.34)
  * 5.33 took the bed under the water right at the beach's edge - the gap
    under the edge and its shadow came back. The bed is as in 5.32 again
    (meeting the beach's edge - no gap), and the light strip of bed still
    above the water there is covered by the shore foam instead: the foam
    now lies on the bed where the bed is above the water and on the water
    further out, full and white along the wet edge, then the white
    waterline, then fading outward.

WATER AND FOAM UP TO THE BEACH (5.33)
  * The bed at the beach's edge goes under the water right at the edge (it
    showed as a light strip above the water): the water - and its foam,
    which now starts under the beach's edge - reach the beach itself.

THE SHORE'S EDGE CLEANED UP (5.32)
  * The bend at the beach's edge used each tile's beach picture - it came
    out stretched, bluish, stepped and clipping where tiles met, with grey
    lines and a seam. It is now part of the bed, in the bed's own texture
    (the same everywhere, no seams): hidden just under the beach (0.3 units
    under, 32 units in - no seam line), out of it at the edge, under the
    water 13 units out and into the bed further out.
  * The shore foam starts right at the edge (6 units out), over the wet
    strip.

THE BEACH'S BEND MEETS THE BED, WHITE LINES ON THE WAVES (5.31)
  * The bend of the beach's edge now goes on down into the bed (3 units
    under it, about 50 units out) - its foot no longer hangs over the bed
    with a gap and a shadow under it.
  * White lines on the water: thin, broken streaks of foam over the waves,
    drifting with the wind, show the water moving.

NO OVERHANG LEFT, SHORE FOAM AND A WATERLINE (5.30)
  * The beach's edge ribbon now lies at the very same height as the beach
    from 32 units inside to 10 units outside the traced edge (lit the same
    way), and only then goes down - 6 units (the water) 20 out, 14 units
    34 out. Wherever the beach picture's drawn edge falls, it lies on the
    ribbon: no step under it, no gap, nothing to cast a shadow.
  * Shore foam: a band of lacy white foam on the water all along the
    shores, with a white line at the waterline; it washes up and back and
    drifts along the shore, riding on the water's lapping.

THE BEACH'S EDGE SLOPES FURTHER DOWN, NO SEAM (5.29)
  * The ribbon at the beach's edge now starts 32 units inside the edge
    just UNDER the beach (5.28 started just over it - a thin dark seam line
    and a step) and curves down: 1.5 units down at the edge, 5 down 8 units
    out, 12 down (well under the water) 20 units out. No step, no gap left
    to cast a shadow.

THE BEACH CURVES SMOOTHLY INTO THE WATER (5.28)
  * 5.27's pieces stood off the beach's edge, each on its own (a fence of
    strips). Now the edge is one smooth ribbon of the beach itself:
      - traced where the picture's see-through edge crosses half (between
        texels - it follows the smoothed curve, not texel steps);
      - its pieces joined into one line, one direction at every joint;
      - from 16 units inside the edge (just over the beach - its cut edge
        hidden) it curves down to 1 unit under the water, 8 units out;
      - in the beach's own picture, without the cut-out - the same ground
        going down into the water.

THE BEACH GOES DOWN INTO THE WATER (5.27)
  * The water is 6 units under the ground again (5.26's 1.5 let it stand
    over low ground), lapping a little.
  * The gap between the beach's edge and the water (its dark underside and
    shadow) is closed by the beach itself: along the edge of every shore
    picture the ground continues 7 units down and 5 out, into the water -
    drawn with the same beach picture (read just inside its edge), so it
    is the same ground going down, not another texture. The beach's
    smoothed edge always lies over it.

THE WATER JUST UNDER THE BEACH, A SMOOTH EDGE (5.26)
  * 5.25's bank strip is gone (it showed as a separate light texture).
  * The water stands just under the beach - 1.5 units under the ground at
    its banks (was 6) - so it meets the shore line itself. To keep it from
    coming up through the ground (5.24): no waves within one corner of the
    land (half a corner further out), and no lapping.
  * The bed stays under the water there too.
  * The beach's edge smooth, not ridged: the shore pictures' see-through
    edge is blurred by the picture's size (the HD pictures were hardly
    smoothed before - their edges stayed in steps).

A BANK UNDER THE BEACH'S EDGE (5.25)
  * 5.24 raised the water to 2 units under the ground - its waves came up
    through the ground. The water is 6 under the ground again (as before
    5.24), lapping a little.
  * The overhang: along the edge of every shore picture (traced through
    its texels, 16 units apart) a bank now goes down from the ground into
    the water - 10 units down over 24 out, in the bed's texture - so the
    beach's edge no longer hangs over open water with a dark gap and a
    shadow under it.

THE WATER UP TO THE BEACH, THE BED UNDER IT (5.24)
  * The water stands 2 units under the ground at its banks (was 6): the
    gap - the "overhang" - between the beach's edge and the water is 2
    units now. Its lapping is smaller too (about 1 unit), so it never
    rises over the beach.
  * The bed never rises above the water where there is water (5.21 - 5.23
    let it stand out of it at the shore - light patches, and the water
    seemed to run under the beach). At the beach's edge it is 4 under the
    ground, 2 under the water.

LOADING FIXED, REALLY (5.23)
  * 5.21 / 5.22 laid the bed at the shores 16 x 16 a tile: on a map with a
    lot of water (the main menu's) that is millions of vertices, and the
    game stalled while loading. Back to 8 x 8 a tile (as 5.18 - 5.20, which
    loaded fine) - the beach's edge is still measured exactly (5.21), only
    the bed's points are 64 units apart. The render log says how big the
    bed is ("water bed - ... triangles").

LOADING FIXED (5.22)
  * 5.21 measured the distance to the beach's edge by searching whole
    neighbouring tiles' pictures for every point near the shore - loading
    an outdoor map took minutes and the game seemed frozen. Now only the
    picture's texels within 64 units of the point are searched (81 of
    them), with each tile's kind looked up once: the same result, loaded
    in a moment.

ONLY THE BED SLOPES - TO THE BEACH'S VERY EDGE (5.21)
  * 5.20's sloping land is gone: MM6's shore tiles lie as they always did.
  * Only the bed rises, to the very tip of the beach picture's edge: the
    distance to the nearest solid texel of the shore pictures (32 a tile)
    is measured exactly near the shore, on a lattice of 16 points a tile
    (32 units). At the edge the bed is 1 unit under the ground; from 4
    units out it goes down 0.5 a unit until its usual depth.
  * The bed is kept on the graphics card (it is much finer at the shores).

A BEACH THAT SLOPES INTO THE WATER (5.20)
  * 5.19 left a small ledge, and its flat strip of bed at the water's own
    level poked out of the water and went black in RTX Remix (two surfaces
    at one height). Now the land itself slopes into the water: inside the
    shore tiles the ground starts going down 48 units before the edge of
    the beach picture (0.35 a unit), so the beach's edge lies under the
    water's surface, and the bed follows the very same slope 2 units
    below it. One surface for both - no ledge, no gap, no shadow under the
    edge, nothing flat at the water's level. Where a shore tile meets a
    plain ground tile it keeps MM6's height (no cracks). The shore tiles
    are drawn 8 x 8 finer for it.

NO LEDGE AT THE SHORE (5.19)
  * The beach's edge runs between the points the bed is laid on (8 a tile),
    and 5.18's bed already sloped away from the land at the first point
    past it: a ledge under the edge, and its shadow. The bed now stays
    flat, 5 units under the beach (about the water's level - the water laps
    over it), for one point past the land before it slopes down (0.5 a
    unit) - the beach's edge always lies over it.

THE BED MEETS THE BEACH'S EDGE EXACTLY (5.18)
  * 5.17's bed sloped from tile corner to tile corner - the beach's grey
    edge runs across the shore tiles in its own curves, so between the two
    stayed a gap, and the beach's shadow fell into it (a dark band).
    Now the bed follows the edge itself: where the shore tiles' picture is
    solid land (and on all ground) is found on a lattice of 8 x 8 points a
    tile; the bed rises to just under the ground (3 units) at the land's
    edge and slopes down from it (0.4 units down per unit out) until it
    reaches its usual depth. Those tiles are drawn 8 x 8 finer.

THE BED AS DEEP AS BEFORE, SLOPING UP AT THE SHORE (5.17)
  * Out in the water the bed is back at its old depth (160 - 200 units
    under the surface). Only at the shore does it slope up: 30 units down
    one corner off the land, 120 two corners off, rising across the shore
    tile to meet the grey edge of the beach texture (just under the land).
    5.03 - 5.15 dropped it 120 units right at the shore; 5.16 made the
    whole bed shallow.

THE BED CURVES UP TO THE SHORE (5.16)
  * The water's bed (the rippled, light-lined one) is a shelf now: just
    under the water by the shore, deeper a step at a time going out (10,
    22, 46, 79 ... down to 180 units). Before it dropped 120 - 200 units at
    every water corner right at the shore: a deep, dark band along both
    banks, as if in the beach's shadow.

THE WATER BACK IN ITS BANKS (5.15)
  * 5.14 let the water stand over the beach again, two ways:
      - the smoothed (tessellated) ground could round a beach down under
        the water's level - by the water the ground is now never smoothed
        (MM6's own shape, the water stays below it);
      - shore tiles far from the water tiles got water at the map's usual
        level - they get only the bed under them now (no dark holes, no
        water over the sand).
  * The bed lies right under the beach (4 units below, was 10): it meets
    the shore like a river mouth running into the sand, with no dark,
    shadowed strip beneath the shore line.

TEXTURE CACHE, TESSELLATED GROUND, SHORES THAT MEET (5.14)
  * Texture compression + cache: the GPU world's bitmaps and sprites are
    compressed (DXT1, or DXT5 where see-through) - 4 to 8 times less memory
    in the 32-bit game and on the graphics card. Each is made once and kept
    in the MM6DX9Cache folder next to MM6.exe; later loads read it from
    there. Delete the folder to clear it.
    MM6_DX9.ini [Display]: TextureCompress=1, TextureCache=1.
    (RTX Remix knows textures by their data: anything you tagged in ALT+X
    on a big MM6 bitmap may need tagging again.)
  * Tessellation: every ground triangle split 2 x 2 (Tessellate=1; 2 = 4 x 4,
    3 = 8 x 8, 0 = off) along a smooth surface through MM6's own corner
    heights - rounded hills instead of flat facets, smooth lighting. MM6's
    corners stay put and the ground is never more than 24 units off what
    the party walks on; where it meets the water's bed its edge stays
    straight (no cracks).
  * Shores: the beach and the water's bed (the rippled, light-lined bed)
    meet at the shore line:
      - a shore tile always has water and bed under it (far from the
        water tiles there was nothing: dark holes between beach and bed);
      - the water's pictures on sloping ground became holes too - they are
        the bed now;
      - the shore tiles' cut-out edge is smoothed (enlarged, its edge
        blurred and sharpened again): a curved shore line, not steps.

THE SKY IN RTX REMIX, BY ITSELF (5.13)
  * 5.12's sky showed as one flat blue-grey: that is the frame's clear
    colour, which RTX Remix shows where it has no sky. launch.exe now
    sets, in rtx.conf (each start, nothing to do in ALT+X):
      rtx.skyDrawcallIdThreshold = 5      the sky = the first 5 draws
      rtx.skyUseProbeForPrimaryRays = True  the sky shown by direction
      rtx.fogIgnoreSky = True
    and MM6 DX9 draws the sky as exactly the first 5 draw calls of every
    frame (dome, stars, clouds, sun, moon - see-through stand-ins for
    what is not shown), besides the depth range RTX Remix already used.
  * 64-bit: not possible. MM6.exe, GrayFace's patch, MMExtension and the
    Graphics Enhancer are all 32-bit programs without source code; none
    of them can be rebuilt as 64-bit. RTX Remix's renderer already runs
    in its own 64-bit process; the game keeps its 4 GB (Large Address
    Aware, set by launch.exe).

THE SKY'S COLOURS IN RTX REMIX, MEMORY (5.12)
  * RTX Remix leaves out vertex colours, and 5.09 - 5.11 carried the sky's
    colours (and the clouds' tint) in them: in RTX mode the dome was a
    plain white texture. The colours are now in the textures themselves:
    a small sky gradient for each time of day and weather, and tinted
    copies of the two cloud layers. RTX Remix tells the sky apart by its
    depth range (rtx.skyMinZThreshold) - nothing needs tagging. If you
    tagged textures as Sky in ALT+X for 5.09, that does no harm.
  * Memory: launch.exe already marks MM6.exe "Large Address Aware" - 4 GB,
    the most any 32-bit program can have (MM6 cannot be made 64-bit). The
    render log now says on its first lines whether that is on and how
    much the game may use.

NO CRASH ON QUITTING (5.11)
  * Quitting the game in RTX Remix mode could end in "access violation in
    d3d9.dll": as the window closed, MM6 DX9 handed its ~600 textures back
    to RTX Remix's device while that device was already being taken apart.
    When the game is closing they are now simply left to Windows, which
    frees everything when the game ends anyway.

THE LAG FIXED (5.10)
  * 5.09's memory guard checked every frame: on a map whose own textures
    pass ~300 MB it let them all go and rebuilt the whole world - textures,
    ground and grass - on every frame, making the game crawl. It now checks
    only when you enter a new map (and lets go of the old maps' textures
    then, if they add up past ~300 MB).
  * The sky dome works out its colours once per ring, not per corner.

OUT OF MEMORY FIXED, A SKY RTX REMIX CAN KEEP, CLEAR FOUNTAINS (5.09)
  * "Exception EOutOfMemory in module MM6patch.dll": MM6 is a 32-bit program
    and everything shares its 2 - 4 GB. MM6 DX9 now keeps far less in it:
      - the sky no longer makes a 1024 x 512 picture per time of day and
        weather (two dozen of them, each kept twice), nor big copies for
        the water's mirror;
      - the grass, once on the graphics card, is not kept a second time;
      - when the textures of all the maps visited add up past ~300 MB they
        are let go and only the current map's load again (a short pause).
  * The sky: one fixed set of small textures - the sky's base (its colours
    for the time of day and the weather are carried by the dome itself),
    the stars, the sun, the moon, and two cloud layers (fair and overcast,
    tinted and darkened by the weather, drifting with the wind). They never
    change, so in RTX Remix tag them once: ALT+X > Game Setup > Sky
    Textures - the plain white sky base, the star field, the sun, the moon
    and the two cloud textures. RTX Remix keeps that in rtx.conf.
    rtx.skyAutoDetect is set back to 0 (5.08's 2 gave a broken sky).
  * Fountains: their running water is the clear, see-through teal of the
    rivers and lakes now, still flowing down.
  * A dialog over the game view (leaving a dungeon, a door's question):
    shown as a menu - its darkened world see-through to the 3D world, no
    MM6 DX9 HUD drawn into it (it showed dark purple with pieces of the HUD
    cut out).

A LIVING SKY, RUNNING FOUNTAINS (5.08)
  * The sky dome is now layered: the painted sky (its colours by the time of
    day and the weather), a sun - a bright disc in a soft glow - crossing it
    by the game's clock, the moon (a pale disc with darker seas and a faint
    halo) across the sky from it at night, and a layer of clouds drifting
    across it with the wind: scattered fair-weather clouds when it is clear,
    more and greyer when cloudy, a low grey ceiling when overcast and a dark
    one in storms (they move faster in a storm). The sun and moon fade
    behind thick cloud.
  * RTX Remix sky: launch.exe sets rtx.skyAutoDetect = 2 - RTX Remix tells
    the sky by its own camera (the eye at its centre) and its draws without
    depth test, which the sky dome is. (4.24's mode 1 had taken the HUD for
    sky; the HUD is interface now.)
  * Fountains: their water streams run - their texture flows down, as the
    enhancer's 3D fountain data asks (its "flow" tables are read for every
    3D object with running water).

CLEAR WATER AS IN 4.94 (5.07)
  * The water is the clear, see-through teal of 4.94 again in every mode
    (RTX Remix too): the sandy bed with its light ripples shows through it,
    only a light touch deeper blue further out. The bed is lighter and lies
    closer under the surface (120 - 200 units), so it shows clearly.
  * The little waves of 5.06 stay.

TROPICAL WATER: CLEAR SHALLOWS, DEEP BLUE, LITTLE WAVES (5.06)
  * The water's colour now follows its depth, as in a tropical sea: clear,
    sandy turquoise in the shallows along the banks, blending into deep
    blue further out. The surface itself is a light ripple pattern drifting
    over it; the waves are small and gentle now (a calm bay, not a swell).
  * RTX Remix: the water is solid again (blended, RTX Remix showed it in
    patches - water here, the bed there, black between). The depth colours
    make it look clear and blended all the same; mark the water's ripple
    texture "Animated Water" in ALT+X for RTX Remix's reflections.
  * Without RTX: the shallows are see-through (the sandy bed shows), deeper
    water more solid, with the sky mirrored in it.

NO WATER ON THE SLOPES (5.05)
  * Water lay over hillsides by the river - tiles there were taken for
    water (by their mark or 5.04's picture names). Water is now only a tile
    MM6 marks as water AND that lies flat (its four corners within a step
    of each other); a sloping tile is never water. The picture-name rule of
    5.04 is gone.
  * The riverbed stays just under the ground on the banks (it flickered
    with the ground where both met).

NO WATER ON THE HILLS (5.04)
  * 5.03 counted MM6's tile flags 0x100 / 0x200 as water - they are not: the
    hillsides with those tiles became "water" (see-through water sheets on
    the slopes, holes where their ground was taken out). Water is again a
    tile marked as water (flag 2), or a tile whose picture is named as water
    ("wtr...", "swmtyl") and is not cut out - the river tiles that 5.02 left
    with their ground over the water.

THE WATER ON TOP, AS IN 4.94 (5.03)
  * The texture lying over the rivers was the ground itself: some of the
    river's tiles are MM6's "water edge" kinds (not marked plain water), and
    their ground - 6 units above the water surface - stayed in the terrain,
    covering the new water. Every ground triangle of a water cell goes now,
    whatever its picture, and those water edge kinds count as water.
  * The water is the clear teal water of 4.94 again in every mode (RTX
    Remix included): blended but fairly solid, the bed showing through.
  * The bed lies lower (at least 120 units under the surface in the river)
    and has its light ripples (caustics) again.

THE WATER ON TOP OF THE RIVERBED (5.02)
  * 5.01 took the corners of the water tiles for banks: MM6 keeps the ground
    under its water tiles a little above the water surface, so the riverbed
    was raised to that ground there and lay over the water - a green-brown
    sandy texture where the river should be. The water tiles' corners are
    water now: the bed lies well below the surface everywhere in the river
    and only meets the ground at the real banks.

RIVERS IN THEIR BANKS (5.01)
  * The water had one level for the whole map - but a river runs downhill:
    above that level its banks were flooded (water lying on the ground,
    waves running over it), below it the water sank under the ground. The
    water now takes its level from the map's own water tiles, corner by
    corner (and up to three tiles out along the banks), so every river and
    lake lies at its own height, inside its banks; the ground above the
    water hides it, as a bank does.
  * Waves: calm at the shore, full a couple of tiles out - they no longer
    run up onto the ground.
  * The bed follows each river's own level, falling away gently from its
    banks.
  * RTX Remix: the water's surface shows the map's own (HD) water picture
    again instead of the painted green one laid over it.

RIVERS AND LAKES WITH WATER IN THEM AGAIN (5.00)
  * RTX Remix: the water was blended (see-through) - RTX Remix left it nearly
    invisible: only the bed showed, with white seams along its tiles and a
    white outline along every bank (the surf). With RTX Remix the water is
    now a solid surface and there is no surf; launch.exe adds
    rtx.opaqueMaterial.layeredWaterNormalEnable to rtx.conf - mark the
    water texture "Animated Water" once in ALT+X and it gets moving,
    reflective ripples. (Without RTX: clear water and surf as before.)
  * The bed falls away gently from the banks (no more black pits along the
    shore), and every bit of ground that dips under the water level gets
    water and bed too - no holes between the land's edge and the water.

NO MORE MAGENTA SCREEN (4.99)
  * A game view could come from the enhancer without this frame's "world is
    keyed" note (the enhancer showing a frame again, or keying it a frame
    early). It was then taken for a menu and went out as it was: the whole
    world magenta (the key colour) with the enhancer's own HUD over it. A
    frame whose world is still largely the plain key colour is now always
    drawn as a game view - the 3D world under it, MM6 DX9's HUD over it. The
    render log notes when it happens ("a game view came without its key
    note").

ANY SCREEN SHAPE, HUD BUTTONS WHERE THEY ARE DRAWN, NO WATER FLICKER (4.98)
  * Any aspect ratio, any window or screen size (RTX Remix output): the 3D
    world is drawn over the whole window - its view simply goes on past the
    sides of the enhancer's picture (no black bars, whatever the shape of
    the window or the enhancer's 4:3 / 16:9 picture). MM6 DX9's HUD is laid
    out for the window itself and drawn over it on its own: the portraits,
    bars, minimap, compass, clock and the menu button always fit the window.
  * The HUD's buttons: their places were worked out for the window while
    the HUD was drawn inside the enhancer's picture - with a picture of
    another shape than the window the clicks missed. Drawing and clicking
    now use the same layout.
  * The water flickering back to the old water: the map's water uses more
    than one picture; only one was taken out of the terrain, the others
    stayed at nearly the same height as the new water and the two showed in
    turns. All water tiles' pictures go now.
  * Sky: in clear weather no fog is set any more (RTX Remix turns it into its
    volumetric fog, which washed the view and the sky out to white). If RTX
    Remix still shows no painted sky, mark the sky's texture "Sky Texture"
    in ALT+X once - the sky pictures are always the same, so RTX Remix keeps
    that.

THE LAND MEETS THE WATER, CLEAR WATER, LAPPING SHORES (4.97)
  * One flat water level for the whole map. 4.92 - 4.96 laid the water under
    the shore tiles along the land's slope - sheets of water on the beaches,
    the land seeming to float, the sky showing through gaps beneath it.
  * Under the water a real bed now runs on from the land: at the shore it is
    the land's own height, and it falls away into the deep the further it is
    from land (up to a few metres), lighter sand in the shallows, darker in
    the deep. The land touches down into the water all round every island
    and riverbank - no sky below anywhere.
  * The water is clear again (you see the bed in the shallows) and keeps the
    sky's mirror (without RTX Remix). With RTX Remix: mark the water texture
    "Animated Water" once in ALT+X for its reflections.
  * The shore: the water laps - its level rises and falls a few units, so
    its edge creeps up the beach and back - with only a thin line of foam
    right at the shore riding along with it (blended now, so it also shows
    right in RTX Remix; the big foam sheets are gone).

FLUFFY GREEN TREES (4.96)
  * No more pines: every tree is a regular, full green broadleaf tree (the
    red, pink and orange ones stay cherries in blossom).
  * Fluffier crowns: about 300 small leaf clusters per tree, each two cards
    turned every which way (4.93's three square cards per cluster read as
    cubes), filling soft lumps around the limbs' ends, shaded as one round
    mass, twigs reaching into the lumps. Smaller, denser leaves in the
    clusters; a shorter trunk with the crown starting lower, a little wider.

SHORES WITHOUT PATCHES, SPRUCES EVERYWHERE (4.95)
  * RTX Remix: the white and black patches along the shores were the surf's
    foam - RTX Remix took its moving cut-out for a solid sheet (white where
    the foam is, black where it is see-through). No surf with RTX Remix now;
    without RTX it stays.
  * The bed under the water had light lines that read as a tiled pool floor:
    now a darker, muddier bed with pebbles and weed, and the water is less
    see-through.
  * Trees: the round green trees looked like lumps of cubes - every tree is
    now a tall spruce, except the red, pink and orange ones, which stay
    cherry trees in blossom.

WAVES, THE WORLD PAST THE EDGE, NORTHERN SPRUCES (4.94)
  * Waves: the water near you (about 30 m around) is real moving geometry -
    five overlapping waves, mostly one way like wind, long swells and short
    chop, rising and falling; their slopes catch the light (RTX Remix) and
    bend the sky's mirror (without RTX). Further out the water lies flat;
    the waves fade into it without a step.
  * The bottom of the world: past the map's edge the ground now slopes on
    outward and down under the sea, the sea reaches to the horizon, and the
    sky dome goes on well below the horizon - no more looking into the void
    at the world's edge.
  * Trees: the pines are now tall northern spruces like the ones in
    Skyrim's forests - a long straight trunk, bare below with a few dead
    stubs, reddish bark with dark scaly patches, and a narrow crown in the
    upper half: layers of branches reaching out and drooping at their tips,
    curtains of needle sprays hanging from them. More of MM6's trees become
    spruces (tree02, 05, 06 and the bare 27-29); the cherry blossoms and a
    few broad green trees stay.

REAL WEATHER, CLEAR WATER, PINES AND CHERRY BLOSSOMS, NO LIGHT BLOCKS (4.93)
  * Weather ([Display] RealWeather = 1): the enhancer still decides when it
    clouds over, rains, storms, snows or blows sand (and plays the rain and
    thunder), but all of it is now drawn in the 3D world - RTX Remix sees
    and lights it:
      - the painted sky clouds over (more, greyer clouds; three steps:
        clear, cloudy, overcast), made on a worker thread - no stutter;
      - the sun dims under the clouds (without RTX the world darkens);
      - fog thickens with rain, snow and sand (RTX Remix: its volumetric
        fog - launch.exe adds rtx.volumetrics.enableFogRemap and
        enableFogColorRemap to rtx.conf);
      - rain falls as thin streaks around you, anchored to the world,
        slanting and gusting with the wind, heavier in storms; none under a
        roof; snow drifts down in flakes, sand blows across;
      - lightning lights the whole world for a moment.
    The enhancer's flat picture of the weather (its rain streaks, darkening
    and snow) is left out of the frame. The weather's changes ease in over a
    few seconds. 0 = the enhancer's weather picture as before.
  * The light blocks in the rain (4.89 - 4.92): where the old HUD had been,
    the weather laid over the world was cut away with it; and an unknown New
    HUD setting was taken for MM6's original HUD. Both fixed.
  * RTX Remix sky: where RTX Remix shows no sky, it shows the clear colour -
    that is now the painted sky's own colour for the time of day and the
    clouds instead of a fixed light blue.
  * Water: clearer - a light, partly see-through teal over a sandy, pebbled
    bed with soft light ripples, and more mirror-like (without RTX Remix the
    sky's reflection is stronger still).
  * Trees: only the height comes from MM6 now. Every tree becomes a tall
    dark-green pine (the conifers and tree25), a pink cherry in full blossom
    (the red, pink and orange trees: tree03, tree04, tree34) or a full,
    rounded green tree (all the others, the bare ones too), each with its
    own proportions and a thicker, darker trunk.

REAL TREES, SKYRIM-LIKE GRASS, SURF AND A MIRRORING SEA (4.92)
  * Trees ([Display] RealTrees = 1): MM6's tree pictures are replaced by
    real 3D trees made on the fly - a trunk with furrowed bark, branches and
    leaves or needles. Conifers (fir, tree30/31/33) get whorls of drooping
    needle branches; broadleaf trees a trunk forking into limbs and a lumpy
    crown of leaf clusters; the bare ones (tree27/28/29) a trunk and a
    tangle of bare branches. Each takes its height, crown width, where the
    crown starts, the trunk's thickness and its leaf and bark colours from
    MM6's own picture, so a red maple stays red and a blue spruce blue.
    Every tree of a kind is one mesh, turned and sized a little differently
    (RTX Remix: replace one mesh, all of that kind change). Not Skyrim's own
    trees - those belong to Bethesda - but made in that spirit.
    0 = the pictures as solid shapes (4.88).
  * Grass: most of it is now Skyrim-like tufts - each clump three crossed
    cards of a painted tuft of about 70 thin blades fanning out from the
    root, dark below, light and partly dry at the tips - with a few single
    blades, flowers and leafy plants among them close by.
  * Water: darker and deeper, more mirror-like (without RTX Remix the sky's
    reflection is stronger), and surf along the shores: white, bubbly foam
    that runs up the beach and draws back, in three waves a little apart.

LUSHER GRASS, A PAINTED SKY, REALISTIC WATER (4.91)
  * Grass: bushier and lusher - up to 24 broader blades a clump, more clumps,
    packed closer, and leafy plants (broad leaves fanning out from the root)
    among them.
  * Sky ([Display] RealSky = 1): a painted sky in the manner of Skyrim's - deep
    blue overhead fading to a pale haze at the horizon, big soft layered
    clouds with bright tops and grey-blue undersides, seen in perspective.
    Warm orange dawns and dusks, a dark night sky with stars. It turns
    slowly (once an hour). 0 = the map's own sky picture.
  * Water ([Display] RealWater = 1): deep blue-green water made of many
    overlapping waves (one way mostly, like wind), with lighter crests, still
    drifting. Without RTX Remix the painted sky is mirrored in it. With RTX
    Remix: mark the water texture "Animated Water" once in ALT+X (the
    texture is always the same, so RTX Remix keeps that) for path-traced
    reflections and refraction.

A KNEE-HIGH MEADOW, NO OLD HUD BEHIND THE MENUS (4.90)
  * Real grass is now a knee-high meadow: denser clumps of long, thin,
    leaning blades in five greens (a few dry, straw-coloured ones among
    them), with seed plumes, purple lupine spikes, pink campions, dandelions
    and daisies scattered through it. Close by up to 16 blades a clump,
    fewer further away; flowers in the near and middle distance.
  * RTX Remix: the meadow is built once and kept on the graphics card while
    you stay within the same 128 units, instead of half a million vertices
    sent anew every frame - RTX Remix keeps its geometry, and it costs
    almost nothing while standing or turning.
  * The game menu, the pause screen and the other menus over the game showed
    MM6's original HUD behind them, darkened (the menus take their backdrop
    from MM6's own 640x480 frame). With MM6 DX9's HUD on, that backdrop is
    now the world alone over the whole frame - the old HUD's bottom bar and
    side panel are gone there too.

MM6'S ORIGINAL HUD GONE FOR GOOD, REAL GRASS (4.89)
  * With the Graphics Enhancer's New HUD switched off, the game showed MM6's
    original 640x480 HUD (stone frame, portraits, minimap, buttons) around a
    small 3D view. That HUD is now cleared completely: the world is drawn
    over the whole screen and MM6 DX9's own HUD sits over it. Clicks on the
    places where MM6's hidden old buttons were go nowhere. This works from
    the first frame, even before the bridge script sends its data: the frame
    itself shows which HUD is there. (The 3D view keeps MM6's own centre, so
    the horizon sits where it did in the old view.)
  * Grass: the grass pictures are replaced by real 3D grass - clumps of thin,
    tapering blades that bend and lean, in four shades of green, thinning
    out with distance. In RTX Remix they stand still (each blade is real
    geometry for the path tracer); otherwise they sway a little in the
    wind. [Display] RealGrass = 1 (0 = the enhancer's grass pictures). Works
    without the enhancer's grass file too; the enhancer's Grass setting
    still sets how far it reaches (0 = no grass).
  * The render log now says every 10 s whether MM6 DX9's HUD is drawn and,
    if not, why (Own HUD: ...).

SOLID 3D TREES AND DECORATIONS, STEADY SPRITES, HUD PORTRAITS (4.88)
  * Trees, bushes, rocks, statues and the other decorations were flat
    pictures turned towards the camera: they swung round while looking about
    (in RTX Remix their shadows and lighting swung with them) and had no
    sides. Each one is now a solid shape made from its own picture: the
    outline puffed up front and back (a round crown, a narrow trunk), in three
    such slices 60 degrees apart, standing still in the world at a fixed
    angle. They look solid from every side and no longer move as you turn.
    These are built from MM6's own pictures, not hand-made models.
  * RTX Remix: every decoration of a kind is the same mesh drawn with its own
    position, so in the RTX Remix toolkit you can replace one tree kind with
    a real 3D model and every tree of that kind gets it.
  * Monsters, items and spells stay pictures (they have views from 8 sides)
    but face where you stand rather than where you look: turning the view no
    longer swings them around.
  * [Display] Sprites3D = 1 (0 = flat pictures as before), SteadySprites = 1.
  * HUD portraits: only the face inside MM6's oval frame is used, smoothly
    scaled - no white zigzag over the heads, no black specks.
  * The enhancer's HUD no longer shows for a moment after a menu, while
    loading or when the HUD's data comes late: the last drawn HUD stays.

MM6 DX9'S OWN IN-GAME HUD - NO OLD HUD UNDER IT (4.87)
  * The Graphics Enhancer's New HUD is built on MM6's original one: it draws
    over it and hands its clicks on to MM6's old buttons underneath. In the
    game view MM6 DX9 now uses a HUD of its own instead, drawn into the picture
    itself (part of the frame RTX Remix / Direct3D 9 show, at its
    resolution), and its clicks act directly - MM6's old interface is never
    used for them:
      - bottom: the four heroes as round gold-ringed portraits (MM6's faces)
        with HP and SP bars (numbers in them), a gem for "ready"; food on the
        left, gold on the right. Click a hero: select; again: character screen
      - top right: the minimap (MM6's area map, monsters as dots, your arrow)
        in a gold ring, a compass, + / - to zoom it, a clock. Click the map:
        MM6's map
      - top left: the menu plate - the game menu
    The look follows the enhancer's HUD; it is all drawn by MM6 DX9 (no
    picture of the enhancer's is used).
  * The enhancer's HUD areas are see-through in the game view; its menus,
    character pages, houses etc. stay as they are.
  * MM6_DX9.ini [Display] OwnHud = 0 gives back the enhancer's HUD.

NO OLD ESCAPE MENU (FLOPPY DISK) BEFORE THE NEW GAME MENU (4.86)
  * Opening the game menu showed MM6's old Escape menu - its floppy disk and
    old buttons - for its first frames: the Graphics Enhancer draws its new
    game menu over MM6's own, and until it has, MM6's is in the picture. The
    same for the character screen, spellbook, rest and info pages.
  * Until the new menu / page is drawn, the last picture now stays up (at most
    1.5 s). With the enhancer's New HUD off its old menus are the only ones,
    and nothing is held.
  * launch.exe updates its lines in MM6GE_57_FullHD.lua (backup *.lua.orig).

THE ORIGINAL GAME'S OLD INTERFACE NO LONGER FLASHES UP (4.85)
  * Now and then MM6's own old 640x480 picture (its original interface) showed
    for a moment between two of the Graphics Enhancer's pictures - when the
    enhancer had none of its own for a frame (opening or leaving a screen, a
    house, a dialog, and in the game view) and during map loading.
  * In the game, MM6's old picture is now never put on screen while the
    enhancer draws: the last new picture simply stays up until the next one
    (up to 1.5 s - a screen the enhancer never draws still comes through
    after that), and during a map's loading for as long as it loads.
  * The title screen and main menu (before a game is loaded) are MM6's own
    and stay as they are.
  * launch.exe updates its line in MM6GE_57_FullHD.lua (backup *.lua.orig).

NO MORE DOUBLED, STUTTERING PEOPLE IN RTX (4.84)
  * 4.82 told RTX Remix to keep its scene objects 4 frames (instance /
    acceleration structure caching). For walls and ground that is fine, but
    every moving sprite - a walking peasant, a monster - then showed its places
    of the last frames as well: doubled people that stuttered along.
  * launch.exe sets those two rtx.conf lines back to RTX Remix's own value, 1
    (only lines 4.82 wrote - a value of your own stays). The dungeon caching
    of 4.82 (MM6 DX9's own) stays: it never touched the sprites.

NO LIGHT FLICKER ON THE GRASS TUFTS IN RTX (4.83)
  * The grass tufts were flat pictures that always turned to face the camera,
    and swapped to another wind pose picture every frame. In RTX Remix that
    meant their shadows on each other and on the ground turned while looking
    around, and every tuft got a new material each frame - flickering light
    and dark patches on every bush.
  * In RTX mode they now stand still: each tuft is two crossed pictures at its
    own fixed angle (like real plants, the same from every side), with one
    picture (no wind poses). Shadows and light stay put.
  * MM6_DX9.ini [Display] RtxStillGrass = 0 brings back the turning, swaying
    tufts. (Plain Direct3D 9 output keeps them as before.)

RAIN, CACHING, SMOOTHER LOOKING, CALMER LIGHT IN RTX (4.82)
  * Rain was purple: the enhancer draws its weather (rain, the storm's
    darkening, mist) over the world - over the key colour - so rain drops
    came out as purple streaks and the darkened key as a solid purple screen.
    Each pixel is now taken apart: the key colour's share (at its level this
    frame - the darkening lowers it) becomes see-through, what lies over it
    keeps its colour. Rain falls over RTX Remix's world.
  * Caching: dungeons were built again every frame (twice in RTX mode) - now
    only when something in them changed (a door, an animated texture). RTX
    Remix kept instances 4 frames (taken back in 4.84: doubled sprites).
    Your last log (4.81): about 28 frames a second in the world (was 15).
  * Smoother looking around: the path-traced view eases after MM6's turning
    steps (about 1/30 s; big jumps at once). MM6_DX9.ini [Display]
    LookSmoothing = 0 (off) ... 100 ms, 30 by default. Reflex and DLSS frame
    generation are switched on in rtx.conf (frame generation needs an RTX 40
    or 50 card).
  * Light shimmering: the sun moved every game minute and the party's light
    indoors moved with every step - RTX Remix took each as a new light and
    started its light history again. The sun now moves in 10-minute steps,
    the party's light jumps after 128 units; RTX Remix keeps a longer light
    history (rtx.di.maxHistoryLength = 8).
  * rtx.conf lines are only added when missing - your own values stay.

LESS LAG IN THE WORLD WITH RTX (4.81)
  * Your render log showed the game at about 15 frames a second in the
    world (60 in the menus): every frame the Full HD world was also drawn on
    a second Direct3D 9 device and read back to the CPU for MM6's mouse
    picking - 30 to 50 ms a frame, on the same graphics card RTX Remix
    path-traces with.
  * In RTX mode that picture is never seen (RTX Remix draws the world), so it
    is no longer read back at all, and the picking buffer (what is under the
    mouse) is made every third frame only. The HD buffer is also no longer
    copied every frame just to be put back. Expect roughly 2 - 3 times the
    frame rate in the world.
  * MM6_DX9.ini [Display] RtxPickEvery = 1 ... 8 (3 by default): how often
    the picking is made - 1 is every frame (slower), higher is faster.

A REAL CRASH LOG: MM6_DX9_crash.log (4.80)
  * When the game dies with an error, MM6 DX9 writes MM6_DX9_crash.log next
    to MM6.exe (the one before is kept as MM6_DX9_crash.old.log):
      - the error and exactly where it happened, as module + offset
        (e.g. MM6.exe+0x8A3C1, d3d9.dll+0x1F00, MM6patch.dll+...), and for a
        memory error which address was read or written
      - the registers and the code bytes at that place
      - the call stack: the frame chain and the return addresses found on
        the stack, each as module + offset
      - what the game was doing: MM6's screen, indoors / outdoors / main
        menu, graphics mode and options, controller / interface, how long
        ago the enhancer last showed a picture
      - the last 96 lines MM6 DX9 noted before the crash (also when
        MM6_DX9.log is off)
      - every loaded module with its place in memory
    Then the crash goes on to MMExtension / Windows as before (ErrorLog.txt
    is still written).
  * After a crash launch.exe says so and names the files to send.
  * The render log you sent (4.78) ends with MM6's own 640x480 frames right
    after a menu opened - most likely that crash; the new log will show where.

SMOOTH FADE INTO AND OUT OF THE GAME MENU (4.79)
  * RTX Remix: opening or closing the game menu (and any change of screen -
    character pages, houses, chests) now fades: the last picture of the old
    screen fades out over the new one in about a quarter of a second, instead
    of a hard cut with a flicker.
  * A menu picture with nothing see-through in it (its first frame or two)
    left RTX Remix's picture without the world for that frame - a flash. The
    world is now always drawn under the enhancer's menus.
  * MM6_DX9.ini [Display] SmoothMenus=0 turns the fade off.

NO GLITCH WHEN THE GAME MENU OPENS (4.78)
  * For the first frames of the game menu (and other screens of the
    Graphics Enhancer) the enhancer has no picture of its own yet and let
    GrayFace show MM6's old 640x480 screen for a moment - a flash of the old
    menu / a different picture size. Now the last picture simply stays up
    until the enhancer's own is ready (at most 0.4 s; screens the enhancer
    never draws still show as before).
  * launch.exe adds one line to MM6GE_57_FullHD.lua for this (backup
    MM6GE_57_FullHD.lua.orig).

START ONLY OPENS THE GAME MENU, LEFT STICK OVER ITS BUTTONS (4.77)
  * Start opens the game menu from the game view and does nothing anywhere
    else (it no longer closes the game menu or other screens - B does that).
  * In the game menu (and save / load, houses, chests, conversations) the
    left stick goes over the buttons like the D-pad: up / down through Resume,
    Save game, Load game, New game, Quit game and the settings categories,
    left / right over to the rows and buttons beside them. Held, it repeats.
    In the game view the left stick still walks and turns.

B IN THE GAME VIEW REALLY DOES NOTHING NOW, NO STUTTER BETWEEN PAGES (4.76)
  * 4.75's check for "a spell is waiting for its target" took the enhancer's
    answer as yes whenever it gave back anything but false - so in the game
    view B still sent Escape, and the game menu came up. Only a real yes
    counts now.
  * A second B right after B closed something (a page, a house) is ignored
    for a moment, so it cannot reach the game view as a second Escape.
  * LB / RB (and Y from another page) switching pages: for the few frames
    between closing one page and opening the next, the game view showed - a
    stutter. The last picture of the page now stays up meanwhile, the way the
    enhancer does it for its own chapter icons.

B ONLY CANCELS, START OPENS THE GAME MENU (4.75)
  * B on the controller only cancels / closes: a page, a house, a chest, a
    dialog, the game menu itself, a spell waiting for its target. In the bare
    game view B does nothing - it no longer opens the game menu.
  * The game menu has its own action, "Open / close the game menu", on Start
    by default (MM6 DX9's own pause menu was there: it stays on F10, and can be
    put on any button in Controls & display (Back) > Controller).
  * Settings with B on Escape / Start on the pause menu are switched once.

Y OPENS THE INVENTORY ON THE PAGES TOO (4.74)
  * Y on the character screen's other tabs (Stats, Skills, Awards) goes to the
    Inventory; on the spellbook, quests, notes, map, calendar or rest page it
    closes that page and opens the character screen on its Inventory.
  * On the Inventory itself Y is item info (right click), as before.
  * Next school in the spellbook moved from Y to X (the footer shows it).

Y OPENS THE INVENTORY (4.73)
  * Y in the game view opens the character screen's inventory (GrayFace's
    inventory key, I by default). Quick cast (S) is no longer on Y - it can
    be put on any button again in Controls & display (Back) > Controller.
    Settings that still had Y on quick cast are switched once.
  * On the pages Y stays item info (spellbook: next school).

LEFT STICK LEFT / RIGHT LIKE THE D-PAD ON THE PAGES (4.72)
  * On the character / spellbook / info pages the left stick pushed left or
    right does what the D-pad does: on the character screen Stats - Skills -
    Inventory - Awards, on the other pages a cursor step (held: repeats).
    In the game view the left stick still walks and turns.

SORT BUTTON, LT / RT HEROES, D-PAD TABS ON THE CHARACTER SCREEN (4.71)
  * The backpack has a Sort button (top right of the BACKPACK panel; X on the
    controller): the items are grouped by kind - weapons, armour, ... scrolls,
    potions - the bigger first, packed from the top left. If MM6's grid would
    not take them all back that way, they are packed by size alone; if not
    even that, nothing changes.
  * On the character / spellbook / info pages, with the controller:
      LT / RT          previous / next hero
      D-pad left/right Stats - Skills - Inventory - Awards (character screen)
      A                click   (was: Space)
      Y                item info (right click); in the spellbook: next school
      X                sort the backpack (Inventory)
      LB / RB          pages, B close - as before
    The footer shows LT RT Next hero and D-pad Tabs while the controller is
    used. Everywhere else LT / RT / A / X / Y / the D-pad are unchanged.

LB / RB NEVER OPEN THE GAME MENU (4.70)
  * LB / RB on the pages switched by pressing Escape and then the next page's
    key - an Escape that reached the game view opened MM6's game menu. Now
    the page is switched the way the enhancer's own chapter icons do it: MM6's
    close action of the open page, then the next page's open action once the
    game view is back. No Escape key is used, so the game menu cannot come up.
  * Everything else the bumpers do is unchanged (game view: next character /
    turn-based mode, LB + D-pad snapping; MM6 DX9's menus: tabs).

CONTROLLER OR KEYBOARD & MOUSE INTERFACE - SWITCHES BY ITSELF (4.69)
  * Whatever you used last decides the interface, by itself: touch the
    controller (a button or a stick) and the controller interface shows;
    move the mouse or press a real key and it goes back to keyboard & mouse.
    (The controller's own cursor moves and clicks do not count as mouse.)
  * The controller interface:
      - the enhancer's character / spellbook / info screens show the pad's
        buttons in their footer: B Close, Y Next hero (spellbook: next
        school), LB RB Pages
      - Y on those screens is now next hero / next school (like Tab)
      - the enhancer's game menu (Escape) shows B Resume, A Select, D-pad
        Move, and "B" on its Resume row; its rows and buttons are D-pad stops
        (the cursor jumps to them, no pulling-around)
      - MM6 DX9's own menus (Start / F10) show A / B / LB / RB prompts
  * The keyboard & mouse interface: the same screens show Esc / Tab / Wheel
    as the enhancer made them, MM6 DX9's menus show Enter / Esc / F9.
  * launch.exe adds the prompts to MM6GE_64_CharScreen.lua and
    MM6GE_65_GameMenu.lua (backups *.lua.orig).

NO SNAPPING ON THE ENHANCER'S CHARACTER / INFO SCREENS (4.68)
  * On the Graphics Enhancer's Kodex screens (character pages, spellbook,
    quests, notes, map, calendar, rest, chests) the cursor is never pulled
    onto anything any more: no settling onto a button after the right stick
    lets go, and the D-pad moves the cursor in plain steps (held: repeats).
    The right stick and the mouse move it freely as before.
  * Everywhere else (game view with LB + D-pad, houses, menus) snapping works
    as before.

SEE-THROUGH PANELS, WHITE GRID LINES, STEADY CURSOR ON KODEX SCREENS (4.67)
  * The black panels (backpack, equipment, item, lists) and the backpack /
    chest cells are half see-through now as well (RTX: the world shows
    through them at about 50%; without RTX the glass under them shows).
  * The grid lines are white instead of blue; the inner panel lines and the
    selected tab are grey. The outer trim stays gold.
    (launch.exe starts again from MM6GE_64_CharScreen.lua.orig for this.)
  * The controller cursor jumped around on the character screen: 4.64's
    correction compared the cursor with where MM6 sees its mouse - but on the
    enhancer's Kodex screens the controller's stops are the places as drawn,
    and MM6 sees its mouse in its old layout there, so it "corrected" towards
    the wrong places (also after letting go of the right stick). On those
    screens the cursor is now put exactly on the drawn place and left there.

BLACK GLASS, BUMPERS NO LONGER OPEN SETTINGS (4.66)
  * The see-through background of the enhancer's screens is black instead of
    blue, just as see-through (RTX: the world shows through about half). The
    grid lines, the inner lines and the selected tab stay blue, the trim gold.
    A file changed by 4.65 is updated by launch.exe (only the glass line).
  * LB / RB on the pages sometimes opened MM6's game menu (Settings): the
    next page's key went out on a timer, and when the page took longer to
    close - or the Escape reached the game view as well - the game menu came
    up. Now the page is closed, the game view is waited for, and only then is
    the next page opened; a game menu that comes up anyway is closed again.

THE ENHANCER'S SCREENS IN BLUE GLASS, BLACK PANELS, GOLD TRIM (4.65)
  * The Graphics Enhancer's "Kodex" screens - character pages, spellbook,
    quests, notes, map, calendar, rest, chests - get MM6 DX9's look:
      - the background: blue, see-through glass over the world (in RTX the
        path-traced world shows through it, tinted blue, half see-through)
      - the panels (backpack, equipment, item, lists): black, opaque
      - the backpack / chest grid: black cells with blue grid lines
      - the panels' outer frames: gold trim (brighter than before); the inner
        lines and the selected tab in blue
  * launch.exe changes the colours in Scripts\Modules\MM6GE_64_CharScreen.lua
    (backup MM6GE_64_CharScreen.lua.orig; only where the original lines are
    found, so another version of the enhancer is left alone). Pictures, icons
    and layout are the enhancer's own and unchanged; clicks and controller
    snapping work the same.
  * MM6_DX9.ini [Display] HudStyle=0 gives back the enhancer's own look
    (purple-grey glass, brown panels) at the next start.
  * Without RTX, in Full HD the glass behind the panels is made by the
    enhancer's DLL and stays grey; the panels, grid and trim change.

CONTROLLER SNAPPING LANDS ON WHAT IT AIMS AT (4.64)
  * The Graphics Enhancer moves the mouse on its HD HUD (party, minimap,
    buttons in the side bars and corners) and on its 16:9 screens (character
    screen, spellbook ...) to MM6's 640x480 places - not a straight scaling of
    the window. The D-pad / right-stick snapping put the cursor by straight
    scaling, so it often sat beside the button it meant.
  * Now the cursor is put there and then corrected by what MM6 itself reports
    as its mouse, a few times a second, until MM6 sees it on the button (up to
    five small steps, usually one or two). Moving the stick stops it at once.
  * On the enhancer's screens the next target is chosen from where MM6 sees
    the cursor, so D-pad directions follow the picture.
  * Where no button is known, the D-pad step now moves the cursor a fixed
    step on screen from where it is (before: it could jump on the 16:9
    screens).
  * MM6_DX9.log notes the first few corrections ("snap: MM6 saw ...").

LB / RB SWITCH BETWEEN THE GAME'S PAGES (4.63)
  * On the character screen, spellbook, quests, notes, map, calendar or
    rest screen, LB goes to the previous page and RB to the next, in this
    order (it wraps around): Character - Spells - Quests - Notes - Map -
    Calendar - Rest. In the game view LB and RB keep their own jobs (next
    character / turn-based mode, LB + D-pad snapping).
  * The page is closed and the next opened with its key, following your key
    settings in GrayFace's controls (character screen: InventoryKey, I).
  * A screen the bumpers do not know is named in MM6_DX9.log ("LB/RB on MM6
    screen N") - send it if one of the pages is missed.

DOOR STRETCHING INDOORS, PURPLE MENU BACKGROUND (4.62)
  * Indoors (Castle Goblinwatch and others): with a door open, the ceiling
    and floor around it showed stretched streaks. Faces moved by a door keep
    the texture positions of where their corners used to be; where those no
    longer fit the corners, the texture is now laid out again from the
    corners (MM6's own texture directions, learnt from the faces that fit).
    The render log names the first few faces refitted this way.
  * RTX: the character screen showed a flat purple background. The
    enhancer's glass over the world comes out darker and greyer (about
    38 0E 38) than 4.61 looked for, so only a 3x3 spot was see-through (the
    render log's "see-through box 1383,601 - 1385,603"). That colour is now
    recognised too, so the world shows behind it.

THE WORLD BEHIND MENUS IN RTX, 640x480 SCREENS SCALED UP (4.61)
  * RTX Remix: when the game is paused in a menu (Escape menu, save/load,
    character screen, houses, chests, travel), the path-traced world now
    stays visible behind it instead of the Graphics Enhancer's darkened copy.
    The enhancer's darkened world backdrop is made see-through and the 3D
    world is drawn under it on the graphics card, so RTX Remix lights it.
    MM6_DX9.ini [General] RtxMenuWorld=0 brings back the old backdrop (use it
    if a purple tint shows anywhere instead of the world).
  * MM6's own 640x480 screens (title, screens GrayFace shows itself) are
    scaled to the full picture at the display's resolution. With "Stretch to
    screen" on they now fill the whole screen in RTX mode too (before: a 4:3
    box), and the clicks follow GrayFace's own stretch.
  * The enhancer's interface is drawn at the display's own lines ("Full HD
    resolution: Match the display", up to 1584) and scaled from there.

STRETCH MODE WITH THE ENHANCER'S SCREENS - CLICKS MATCHED (4.60)
  * "Stretch to screen" stays as you set it (4.59 turned it off, which
    squeezed the picture into the middle and cut the enhancer's screens).
  * The cause of the dead clicks (4.58's click trace): GrayFace takes the
    mouse over the whole stretched width, while the Graphics Enhancer
    draws its character screen, houses, chests and menus in the 4:3
    middle. MM6 DX9 now moves every mouse message on those screens before
    GrayFace sees it, so a click reaches what is drawn under the cursor.
    The game view is left as it is (the enhancer handles its HUD there).
  * Controller: the D-pad and the cursor magnet use the same places -
    the 4:3 middle on the enhancer's screens, the whole stretched window
    in the game view. (Before, they used MM6's 3D view rectangle as if it
    were the screen position: the cursor went to the top left corner.)

CLICK TRACE (4.58)
  * The render log (MM6_DX9_render.log) now notes the first 30 left clicks:
    where in the window, GrayFace's 4:3 box and the 640x480 point it
    should give, the point MM6 actually got, the screen, the size of the
    enhancer's frame and the aspect / stretch settings - to find out why
    clicks on the enhancer's screens (character screen, houses) miss.

GRAPHICS SETTINGS CLEANED UP, RTX REMIX EFFECTS (4.57)
  * F10 > Settings > Graphics, with the 3D world on the graphics card:
    the Graphics Enhancer settings that no longer change anything are
    left out - preset, anti-aliasing, supersampling, texture filtering,
    renderer, sky, view distance, terrain detail, cloud shadows, god
    rays, lens flare, particles, model shadows, ambient occlusion, water
    reflections, waves, morning mist, wildlife, true perspective, night.
    Kept: Force Full HD, Full HD resolution, Full HD, New HUD, HD
    textures, field of view, grass (the GPU world's grass uses it).
  * In RTX mode the effects become RTX Remix's own, written into rtx.conf
    next to MM6.exe and used from the next start (or live in ALT+X):
    Volumetric light (god rays), Fog / morning mist, Bloom (lens glow),
    Water waves, Reflections, Motion blur.
  * Less CPU per frame in RTX mode: a pass over every pixel of the
    enhancer's frame that built rectangles nobody used any more is gone.

DUNGEONS IN FULL HD ON THE GRAPHICS CARD (4.56)
  * Indoors, the Graphics Enhancer's Full HD view (MM6's dungeon renderer
    run band by band on the CPU) is now drawn by MM6 DX9 on the graphics
    card too, with MM6's click / pick buffer filled from the card (every
    dungeon face, monster, item and decoration) - as outdoors since 4.29.
    With the 3D world on the graphics card nothing of the enhancer's
    world picture is computed on the CPU any more, in RTX mode as well.
  * launch.exe adds one line to the enhancer's MM6GE_57_FullHD.lua for
    it (original kept as .orig). It is added only when that function
    looks as expected; a newer enhancer whose code differs is left alone
    (dungeons then stay on the CPU there) - so updates of the enhancer do
    not break. The render log says "Full HD on the graphics card
    (indoors)". Off with everything else: F10 > Settings > Options >
    "Enhancer Full HD on graphics card".

OVERLAY INTERFACES REMOVED (4.55)
  The interfaces of 4.48 - 4.53 that lay over the Graphics Enhancer's are
  gone: MM6 DX9's game menu (Esc), graphics menu (F9), character screen
  (stats, skills, inventory, equipment, awards, using / mixing items) and
  HUD (party bar, minimap, clock). Esc, the character screen, the HUD and
  the menus are the Graphics Enhancer's / MM6's own again, as before 4.48.
  The pause hub's "Game menu" opens MM6's / the enhancer's menu again.
  Kept: the D-pad on the enhancer's screens (below), the full-screen
  movies in RTX mode (4.46), the monster and sprite fixes (4.46, 4.47),
  and the Graphics tab in F10 > Settings.

CONTROLLER ON THE GRAPHICS ENHANCER'S OWN SCREENS (4.54)
  * The D-pad now jumps between the buttons of the enhancer's styled
    escape menu (all its plates, also Key Bindings, Graphics Enhancer and
    the language row - before only MM6's own buttons under it).
  * On the enhancer's other screens with few of MM6's own buttons, the
    D-pad also jumps to the buttons of the enhancer panel that is open
    (read from the enhancer's own tables, so it follows its updates).
  * Where no button is known in that direction, the D-pad moves the
    cursor a step that way - so every screen can be used with the
    controller (A clicks, the right stick moves freely). Nothing in the
    enhancer's files is changed.

DEATH MOVIE AND OTHER FULL-SCREEN MOVIES IN RTX MODE - FIXED (4.46)
  * MM6 plays its full-screen movies (the death movie, the intro after
    "New game", the ending) by writing each frame straight onto the screen
    surface, without showing it the normal way. Through DxWrapper into
    RTX Remix nothing came out: about 20 s of a frozen picture with sound.
  * In RTX mode the bridge script now takes each decoded movie frame and
    MM6 DX9 shows it through RTX Remix, centred, 4:3, with black bars.
    Skipping with a key or click is still handled by MM6 itself.
  * The render log says "movie (MM6's full-screen video): ... frames shown".

MONSTERS - BETTER RENDER LOG (4.46)
  * The 4.45 log line counted "hostile" monsters by a flag MM6 only sets on
    monsters turned against the party, so it always said 0. It now says how
    many monsters are within 5000 of the party, and lists the 6 nearest:
    name, distance, height, AI state, and the picture drawn and its size
    (or NOT drawn). Every monster on the maps of your 4.45 log was drawn
    (406 of 406, 181 of 181, 284 of 284), so the 4.46 log is needed to see
    what goes on with the enemies at that bridge.

MONSTERS IN THE GPU WORLD (4.45)
  * A monster whose current animation has no picture is now drawn with
    its standing picture, as MM6 does, instead of being left out.
  * Every 10 s the render log says what became of the map's monsters:
    drawn (hostile of all hostile), removed, invisible, no picture -
    and the first animation without a picture.

WATER IN THE GPU WORLD / RTX REMIX (4.44)
  * White lines across the water - fixed. The water under the shore
    tiles lay 6 units lower than the map's own water tiles, and the
    sky showed through the step between them. All water is now at the
    same height.
  * Dark outline along the shores - fixed. The see-through part of the
    shore tiles was black, and texture filtering blended it in. It is
    water blue now.
  * Moving water: the water texture drifts slowly, like the enhancer's
    waves (a texture transform, which RTX Remix keeps).
  * Reflections: RTX Remix makes water reflective and see-through once
    its texture is marked as water. Do this once:
      ALT+X > texture categorization (Game Setup) > click the water >
      tick "Animated Water" (or "Water").
    RTX Remix saves it in its rtx.conf.

WRONG TEXTURES AFTER TRAVELLING - FIXED (4.43)
  MM6 loads the textures of each map anew, so the same texture number
  is a different texture on the next map. The GPU world kept its
  number -> texture list from the first map, so after travelling the
  hills and roads showed house walls and windows.
  A texture is now reused only while the game still has the same name
  under that number.

GRASS SIZE AND DENSITY (4.42)
  Tufts are about 1.7x the size of 4.39's, which was too small: now
  between 4.38's and 4.39's. There are also about 2.4x as many: a
  meadow rather than single tufts.

3D CRATES / BARRELS TEXTURES - FIXED PROPERLY (4.41)
  The enhancer's 3D objects get texture coordinates made for the sizes
  in its data files. MM6GE_36_*3DData.lua lists them, for example
  GEBrlSide = {256, 128}.
  Their only pictures are HD ones (GEBrlSide is 1024 x 512), and that
  is also the size the game holds in memory. So 4.40 still showed them
  4x too big.
  The sizes are now read from those data files. For all other
  textures, the order is MM6's own file first, then the game's memory.

STRETCHED / SMEARED TEXTURES ON 3D OBJECTS - FIXED (4.40)
  The enhancer's 3D crates, barrels, wells and other objects showed
  stretched or smeared textures in the GPU world.
  MM6's texture coordinates on each surface go with the size the game
  itself has loaded for that texture. The GPU world divided them by the
  size in MM6's original files instead. It now uses the game's own
  size from its memory, for outdoor models and for dungeons.

GRASS COLOUR AND SIZE (4.39)
  The grass pictures store red, green, blue, alpha in that order. 4.38
  read them the other way round, so the grass came out blue-teal. Now
  it is green. Tufts are also less than half as tall as in 4.38: about
  ankle to knee high instead of hip high.

GRASS IN THE GPU WORLD / RTX REMIX (4.38)
  The enhancer's grass was drawn by its GrassNative.dll into the CPU
  picture that the GPU world replaces, so it was missing in Direct3D 9
  and RTX. It is now real geometry on the graphics card, made from the
  enhancer's own grass pictures (Data\MM6GraphicsEnhancer-Grass.bin:
  12 tufts x 17 wind poses).
    * Placed on the same tiles: full grass, jungle, and the grass/dirt
      and jungle edges at half.
    * Not under houses or bridges, and not on trees or rocks.
    * The same tufts every time you pass, swaying with the wind.
    * Cut out by alpha test, so RTX Remix lights and shades it.
  Range follows the enhancer's own Grass setting (1500 / 2500 / 4000 /
  5000 units); Grass Off = no grass.

CYAN SHORES IN THE GPU WORLD / RTX - FIXED (4.37)
  MM6's shore tiles (wtrdr*, the enhancer's HD ge0054 - ge0065) have
  cyan (0, 252, 252) where the water shows through. The GPU world drew
  that cyan, so bright bands ran along every river and coast.
    * The cyan is now see-through (alpha test, as RTX Remix expects for
      cut-out surfaces).
    * The map's water tile is laid just under those tiles.

PURPLE BESIDE MENUS AND CHARACTER PAGES - FIXED (4.36)
  The enhancer's menus, character pages and conversations show the
  last HD world, darkened, beside their 4:3 panels. With the GPU world
  that HD world had been filled with the key colour (magenta) for the
  frame before, and darkened magenta is purple.
  The HD world is now kept and put back right after each frame is
  shown. launch.exe adds one line to MM6GE_57_FullHD.lua for this,
  after the enhancer's FHD_Present.

GRAPHICS ENHANCER PROFILE FOR THE GPU WORLD / RTX REMIX (4.35)
  While "3D world on graphics card" is on, launch.exe switches off the
  enhancer settings that only draw on its hidden CPU picture, or that
  disagree with the Direct3D 9 / RTX world:
    Edge AA, Cloud shadows, God rays, Lens flare, Ambient particles,
    Model shadows, Wildlife, Grass, Ambient occlusion,
    Water reflections, Morning mist, Waves, View shear, Supersampling.
  RTX Remix makes real shadows, light shafts, reflections and AO.
  View shear tilted the enhancer's camera, so clicks missed what the
  GPU world shows.
  Kept: Full HD, New HUD, HD textures, weather, view range, and all
  interface and gameplay options.
  Your own values are kept in MM6_DX9.ini [GraphicsEnhancerSaved] and
  are put back as soon as the GPU world is switched off.

OUT OF MEMORY - FIXED (4.34)
  ErrorLog.txt 11:42 PM: "Not enough memory resources are available to
  process this command" (MM6patch.dll, during RTX Remix's present). MM6
  is a 32-bit program.
  The GPU world mapped every archive it reads whole into the game's
  memory: the enhancer's 207 MB HD texture archive, its 64 MB HD
  sprites, and MM6's own archives - about 300 MB.
  Now only their directories are read, and each picture is read when
  it is needed. Sprite palettes (a few KB) are kept.

ENHANCER FULL HD ON THE GRAPHICS CARD - REBUILT, ALSO WITH RTX (4.33)
  OpenGL is not used anywhere. Everything below is Direct3D 9 on the
  graphics card (NVIDIA or any other).
  * Its own Direct3D 9: Windows' d3d9.dll is loaded from a copy named
    %TEMP%\MM6DX9\mm6dx9_d3d9.dll. Loaded by its own path, Windows had
    handed back RTX Remix's d3d9.dll, which caused the 4.30 hang. Now it
    is a separate Direct3D 9 on the card, working next to RTX Remix. So
    "Enhancer Full HD on graphics card" works in RTX mode too, and is on
    again (switched on once for everyone).
  * Object references follow MM6 exactly (MM6GE_39_ModelLimit's notes):
    (model * 64 + facet) * 8 | 6, models 128-511 as kinds 7 / 4 / 1,
    monsters | 3, decorations | 5, items | 2, depth in the high word,
    sky = depth 0xFFFF.
  * The enhancer's CPU effects (cloud shadows, god rays, haze, AO,
    water ...) are skipped while the GPU world is what is shown. They
    were drawn on the hidden HD picture that is never seen.
  * The textures of this device live on the card only, at most 512
    texels. There is no second copy in the 32-bit game's memory.
  * RTX mode: the game menu's "Saved game" picture and the talk / house
    backdrops are drawn by this device. 4.32 gave a flat blue picture.
  * With the HD world drawn on the card, the enhancer's own 640 copy of
    it is right already, so nothing is pasted over it.
  launch.exe updates its line in MM6GE_57_FullHD.lua (backup: .orig).
  If clicking buildings, people or items outdoors misbehaves:
  Options > "Enhancer Full HD on graphics card" > Off, and send
  MM6_DX9_render.log.

RTX REMIX'S DEVICE NO LONGER TAKEN OVER (4.32)
  The 4.30 render log showed the "Full HD on the graphics card" device
  being created inside RTX Remix (Windows gave back the d3d9.dll that
  was already loaded). MM6 DX9 then took it for RTX Remix's own device
  ("back buffer 16x16"), one frame took 28 s, and the world stopped.
    * The device is never made in RTX mode now.
    * The RTX Remix device hook leaves MM6 DX9's own private device
      alone.

HANG AT THE LOADING SCREEN - FIXED (4.31)
  The game hung at the loading screen in RTX mode. The likely cause is
  4.29's "Enhancer Full HD on graphics card": it opens a second Direct3D
  9 device next to RTX Remix's, the first time the world is drawn.
    * It is now off by default, and switched off once for everyone.
    * It only works in Normal mode (not with RTX Remix).
    * It starts only after the map has been shown for 3 seconds.
  To try it, in Normal mode: Options > "Enhancer Full HD on graphics
  card" > On.

RTX: HUD AND SKY BY RTX REMIX'S OWN RULES (4.30)
  RTX Remix's option list showed why the HUD stayed away:
    * A screen-space (pre-transformed) draw - how the HUD over the world
      is drawn since 4.27 - is interface only with
      rtx.preTransformedVerticesIsUI = True. The default is off.
      launch.exe now sets it in rtx.conf.
    * rtx.skyAutoDetect = 1 (sky by camera position), added in 4.24,
      took the HUD - drawn without a camera - for sky, behind the world.
      launch.exe sets the line it wrote back to 0.
  The sky dome is now drawn at the far end of the depth range (viewport
  depth 1). RTX Remix takes such a draw as sky (rtx.skyMinZThreshold,
  default 1).
  Start once with launch.exe so rtx.conf is updated.

ENHANCER FULL HD WORLD ON THE GRAPHICS CARD - DIRECT3D 9 (4.29)
  With the Graphics Enhancer's Full HD, MM6's own software renderer
  drew the HD world on the CPU every frame. It writes two buffers:
    - the picture,
    - MM6's reference / depth buffer, which is how MM6 knows what is
      under the mouse.
  Now, outdoors, the graphics card draws both through Direct3D 9:
    - It uses a private device: Windows' own d3d9.dll, never RTX
      Remix's.
    - The picture is the same world as the GPU world, at the HD size.
    - A second pass with a small shader writes each pixel's object
      reference (model facets, monsters, decorations, items) and its
      depth.
    - Both are read back into the enhancer's buffers, and MM6's CPU
      render of the HD world is skipped.
  OpenGL is not used.
  Setting: Options > "Enhancer Full HD on graphics card" (on, applies
  at once). It needs "3D world on graphics card". Dungeons stay on the
  CPU: MM6 marks the rooms it draws as seen for the map.
  Experimental: if clicking buildings, people or items outdoors stops
  working, switch it off and send MM6_DX9_render.log.
  launch.exe adds one line to MM6GE_57_FullHD.lua (backup: .orig).

RTX: HUD LAYER PICTURE FOR CHECKING (4.28)
  15 seconds into the world, the interface layer of one frame is saved
  as MM6_DX9_hud.bmp next to MM6.exe. Magenta marks where the 3D world
  shows through. If something such as the minimap is missing on
  screen, this picture shows whether it reached RTX Remix.

RTX: HUD AS A SCREEN-SPACE DRAW (4.27)
  The 4.26 render log showed 402 solid interface rectangles reaching
  RTX Remix and none on screen. With 3D in the frame, Remix does not
  put orthographic draws over its picture.
  The HUD over the world now goes in as a screen-space (pre-transformed)
  alpha-blended draw. Games' own interfaces use this kind of draw, and
  Remix rasterizes it over the path-traced world.
  The render log also says whether rtx.conf has rtx.skyAutoDetect, and
  which sky picture the dome uses.

RTX: PARTY PORTRAITS, MINIMAP AND CLOCK SHOWN (4.26)
  The New HUD's party portraits, minimap and clock float over the 3D
  world. RTX Remix showed neither an alpha-blended nor an alpha-tested
  interface over its path-traced world, so they were missing. The
  interface now goes to RTX Remix as solid rectangles only: runs of
  solid pixels, joined over the rows where they stay the same, drawn
  in one call. No see-through pixels are involved, so nothing is left
  for Remix to drop.

RTX BACK ON, GAME MENU PICTURE, HD TREE SIZES (4.25)
  * RTX: the crash guard switched the GPU world off whenever ErrorLog.txt
    was written. That file also gets a line for a harmless script
    message. Without the GPU world, RTX Remix only had the enhancer's
    flat picture to work with, so there was no path tracing.
      - Now only a real crash counts, and never in RTX mode.
      - RTX mode always has the GPU world.
      - A GPU world the guard had switched off comes back on once.
  * Game menu (Esc): the "Saved game" picture and the backdrop of talk
    and house pages showed streaks. They are taken from MM6's 640x480
    frame, which has no world when the graphics card draws it.
    ddraw.dll now keeps a 640x400 picture of its own world, updated
    twice a second, and pastes it in. launch.exe adds one line to
    MM6GE_26_PauseControlsLoadSave.lua for this (backup: .orig).
  * People and HD trees: sprites are sized from the picture the game
    itself loaded, times its SFT scale. The enhancer loads HD sprites
    and lowers their scale to match. 4.24 drew HD trees at a quarter
    of their size.
  * Memory: HD pictures are kept at most 1024 texels on a side (sprites
    512), so the 32-bit game does not run out of memory.

RTX: HUD, SKY, HD TEXTURES AND HD SPRITES IN THE GPU WORLD (4.24)
  * HUD in RTX mode: the interface around the 3D world is now drawn as
    solid pieces: the top, the bottom HUD and the sides. The single
    see-through frame used before did not show over RTX Remix's world.
    Text and icons over the world are cut out by alpha test.
  * Sky: the GPU world now draws the map's own sky (plansky1, plansky2
    ...) as a slowly drifting dome, HD when the enhancer has an HD
    version. launch.exe adds rtx.skyAutoDetect = 1 to rtx.conf, so RTX
    Remix shows the dome as sky.
  * HD textures: the enhancer's HD texture archives are now used, the
    *.bitmaps.lod files in Data such as
    zz_MM6GraphicsEnhancer-Test.bitmaps.lod, with 256 to 1024 texel
    textures. Repeats stay MM6's own, so nothing gets smaller, only
    sharper.
  * HD sprites: the enhancer's HD sprites are now used (hd.sprites.lod
    with the names in MM6GraphicsEnhancer-HDSprites.tsv, mostly trees),
    at MM6's own size in the world. Sprites use mipmaps now, so they stay
    calm at a distance.
  * The enhancer's "HD textures" switch is followed: off = MM6's own
    textures.
  4K: the 3D world is drawn at the screen's full resolution (4K on a 4K
  screen, in both modes). The enhancer's HUD comes from its Full HD DLL,
  which makes at most 1584 lines; it is scaled up to the screen. MM6's
  own interface logic is 640x480 inside MM6.exe.

RTX FULL SCREEN SHRUNK TO THE DESKTOP AREA - FIXED (4.23)
  4.21 added a check in RTX mode that fits a window to the screen. It
  mistook the game's full screen for a window and shrank it to the work
  area, so the desktop and taskbar showed around it. Full screen is now
  recognised as full screen: no title bar, or a window that covers its
  whole display. It is left alone. Only real windows are fitted.

RTX FULL SCREEN ZOOMED IN / CUT OFF - FIXED (4.22)
  In RTX mode, a Resolution other than the screen's own size made the
  Direct3D 9 picture that size. RTX Remix shows that picture pixel for
  pixel, so a bigger one came out zoomed in, with the right and bottom
  cut off.
  RTX Remix's picture is now always exactly the screen (full screen) or
  the window's inside. Resolution still sets the game's own picture,
  which is scaled into it. How many pixels RTX Remix really renders is
  set in its own menu: ALT+X, then DLSS / upscaler and resolution
  scale.

NO FORCED RESTART, UNLOCKED RESOLUTION, ASPECT RATIO (4.21)
  * The game never restarts by itself any more.
      Normal mode: Window / Full screen, Display and Resolution are used as
      soon as you leave Settings.
      Mode (Normal / RTX), Aspect ratio, Stretch, frame rate, GPU world and
      Full HD size are saved and used from the next start. In RTX mode the
      picture size also waits for the next start: RTX Remix keeps the one
      picture size it started with. "Restart now" in Settings still does
      it at once if you want.
  * Resolution is unlocked: Fit to screen, Stretch to screen, then every
    size your display offers plus 640x480, 1280x720, 1600x900, 1920x1080,
    2560x1440, 3200x1800, 3840x2160, 5120x2880 and 7680x4320. Sizes bigger
    than the screen are drawn at that size and scaled down (sharper).
  * Aspect ratio is back: Like the screen, 4:3, 16:10, 16:9, 21:9, 32:9.
    It sets the shape of the screen, window and 3D world together, so the
    icons stay clickable.
  * RTX title screen shifted down under a black band and cut off - fixed:
      - The game and launch.exe are now DPI aware. At 125% / 150% Windows
        scaling, RTX Remix saw different pixel sizes from the game.
      - The window frame is measured at the real scaling. A fixed 16 x 40
        let the window reach below the screen.
      - In RTX mode the inside of the window is set once to exactly RTX
        Remix's picture shape, and it is kept on the screen.
    The enhancer's 16:9 menus on a 16:10 screen still get thin black bands
    at the top and bottom. Aspect ratio 16:9 removes them.

ONE RESOLUTION SETTING (4.20)
  Options > Resolution is now the only size setting (Window size, Render
  resolution, Aspect ratio and Stretch are gone from the menu):
    Fit to screen       the screen's own size and shape (in a window: the
                        biggest window that fits); 4:3 menus keep their shape
    Stretch to screen   the same, and 4:3 menus / screens fill the screen
    640 x 480   1280 x 720   1920 x 1080   2560 x 1440   3840 x 2160
                        full screen: drawn at that size, scaled to the screen;
                        window: a window of exactly that size (the game takes
                        its shape) - bigger than the screen: the biggest window
                        that fits, drawn at the chosen size
  Display mode (Window / Full screen) stays its own row. The display mode of
  the screen itself is no longer switched (Refresh rate can still raise the
  rate). Older settings: display mode and shape are reset once to the screen's.

WINDOW SIZE: FIT TO SCREEN OR 480p - 4K (4.18)
  Options > Window size works like Render resolution now:
    Fit to screen   the biggest window of the game's shape that fits the
                    screen (exactly, not the next size from a list)
    480p 720p 900p 1080p 1440p (2K) 2160p (4K)   always offered
  A size bigger than the screen (e.g. 4K on a 1200-line display): the window
  is the biggest that fits, and the picture is drawn at the chosen size and
  scaled into it - the GPU world, RTX Remix's picture and (Match the display)
  the enhancer's Full HD world. Render resolution, when set, wins.

RENDER RESOLUTION: FIT TO SCREEN OR 480p - 4K (4.17)
  Options > "Render resolution" (under Resolution):
    Fit to screen   drawn with as many pixels as the screen / window shows
    480p 720p 900p 1080p 1440p (2K) 2160p (4K)
                    drawn at that size and scaled to the screen - higher than
                    the screen = sharper (supersampling), lower = faster
  It sets: the GPU world's size (Normal mode), RTX Remix's picture (RTX mode,
  the width follows the screen / window shape) and, with Full HD resolution
  "Match the display", the enhancer's Full HD world (its limit: 1584 lines).
  "Resolution" still picks the display mode itself; the game restarts to apply
  either. If RTX Remix stays black with a render size other than the window's,
  go back to Fit to screen and send the render log.

RTX LIGHTING (4.16)
  The GPU world was sent to RTX Remix without surface normals and without any
  light - RTX Remix path-traces it, and that comes out black.
  * Every triangle now has its normal: MM6's own facet normals for buildings
    and dungeons (they face the open side - checked on New Sorpigal: floors up,
    ceilings down), terrain normals pointing up, sprites facing the camera.
  * RTX mode gives RTX Remix lights the way Direct3D 9 games do (it turns them
    into its own): outdoors the sun, placed by the game's clock (east in the
    morning, high at noon, west in the evening; dim moonlight at night),
    indoors a torch-like light at the party. The render log says which.
  * The sky is not part of the GPU world yet: RTX Remix shows it black.

OPENGL KEPT OFF FOR REAL (4.15)
  The render log showed the game running (key requests every frame) while no
  frame at all reached Direct3D 9 / RTX Remix: the Graphics Enhancer had
  switched its OpenGL renderer back on (a preset can), and its frames went to
  its own OpenGL window. The bridge script's check that keeps OpenGL off
  shared a counter with the GPU world's Full HD check, which always reset it
  first - so it never ran. It has its own counter now and runs ~3 times a
  second. The render log says PROBLEM when OpenGL is on or when no frame
  reaches Direct3D 9.

RTX MODE: WINDOW LOCK WITHOUT CHANGING THE WINDOW (4.14)
  4.9 took the maximize button and sizing frame away to keep the RTX window at
  its size. That changed the inside of the window by a few pixels after RTX
  Remix had set up its picture for it - and it has been black ever since (the
  4.8 screenshot still showed a picture). The window's style is now left as
  it is; maximize, double-click and dragging the edges are just refused.

RTX MODE: BLACK SCREEN WITH THE GPU WORLD (4.13)
  The render log showed every frame reaching RTX Remix and the GPU world
  drawn every frame - yet the window stayed black. Once a frame holds real 3D
  geometry, RTX Remix path-traces it and treats the pre-transformed quad that
  carried the HUD as part of the scene. The HUD frame is now drawn as an
  orthographic draw, which RTX Remix lays over its picture as interface, and
  launch.exe adds to rtx.conf (only when missing, your values stay):
      rtx.orthographicIsUI = True
      rtx.fallbackLightMode = 1      (a light when the scene has none)
  The render log's header shows what rtx.conf has.

RENDER LOG (4.12)
  MM6_DX9_render.log, next to MM6.exe, is always written (a new one each game
  start, at most 4 MB) - no .enable file needed. It says in plain words:
  * at the top: version, mode (Normal / RTX), GPU world on/off, window or full
    screen, resolution, and whether the files that matter are there
    (dxwrapper.dll, RTX Remix's d3d9.dll and .trex, BITMAPS.LOD, SPRITES.LOD,
    the enhancer's Full HD script, the bridge script), with PROBLEM lines
  * every 2 seconds while something happens:
      - the enhancer's frames that came in, how many were shown with Direct3D
        9 / RTX Remix and how many were left to GDI - with the reason
      - GPU world: key requests from the bridge script, keyed frames, world
        drawn or not - with the reason - triangles, sprites, textures and the
        camera (position, direction, focal length)
      - MM6's own 640x480 frames shown by DxWrapper (RTX mode)
  Send that file when the picture is wrong.

MAGENTA WORLD FIXED (4.11)
  * The world was filled with the key colour (magenta) but the GPU world was
    not drawn under it: the frame was only treated as keyed when it came at
    exactly the HD world's size, and the enhancer shows it at its own output
    size (e.g. the window's). Any keyed frame now gets the GPU world; if the
    world cannot be drawn, the keyed part shows black, never magenta.
    MM6_DX9.log: "GPU world: keyed frame ...".

GPU WORLD AT 1080p (4.10)
  * The 3D world on the graphics card is drawn under the Full HD frame; with
    Full HD off you only saw MM6's own 640x480 CPU picture. While "3D world on
    graphics card" is on, the Full HD world and New HUD now stay on (launch.exe
    and the bridge script), whatever Force Full HD says; the Graphics tab marks
    them "kept on". Full HD resolution only sets the size of the interface
    layer then (640x480 is fine and fastest) - not the world's.
  * Normal mode: the GPU world is drawn at 1080 lines or more - in a smaller
    window or at a low resolution it is drawn at 1080p into its own picture and
    scaled down (MM6_DX9.log: "GPU world: drawn at 1920x1080, scaled to ...").
    At 1080 lines and above it is drawn at the screen's own resolution.
  * RTX mode: RTX Remix draws the world at its picture size - choose a 1080p
    picture (Full screen + Resolution 1920x1080, or Window size 1080).

RTX MODE: NO MORE CUT-OFF CORNER IN A WINDOW (4.9)
  * In RTX mode RTX Remix draws into one picture of exactly the window's size
    at start. A maximized (or dragged-bigger) window got a picture drawn for
    the big window but showed only its top-left part, black elsewhere. The
    window now keeps its size: no maximize button, no sizing frame, maximize /
    double-click / size changes are refused, and a window that starts
    maximized goes back to its own size. MM6_DX9.log: "RTX mode: window size
    locked at ...".
  * For a big RTX picture choose Display mode "Full screen" with Resolution
    1920x1080, or a bigger Window size (e.g. 1080) - the game restarts.

RTX MODE WITH THE FULL HD (1080p) WORLD (4.8)
  * The Full HD frames go into RTX Remix's device the way DxWrapper's own do:
    a dynamic texture refilled every frame (a managed one was not taken up
    by RTX Remix each frame); it is let go of before the device resets.
  * They are shown from the game thread from the first frame on (the
    enhancer's blitter thread is switched off by ddraw.dll right away; before,
    only the bridge script did it, some frames later).
  * A lost / resetting device skips the frame instead of drawing it with GDI
    (which only blanked the window under RTX Remix).
  * MM6_DX9.log says how the Full HD frames go to RTX Remix ("RTX: Full HD
    frame 1920x1080 ... -> RTX Remix's device") or why they don't.
  Resolution 1920x1080 (or Match the display on a 1080p screen) with Full HD
  resolution 1920x1080 gives RTX Remix a 1080p picture.

FULL HD RESOLUTION 640x480 (4.7)
  * Graphics > Full HD resolution: new "640x480 (480 lines)" - the world and
    interface at MM6's own size (the width follows the shape: 854x480 at 16:9),
    with the Full HD world's New HUD and effects. Fastest; the GPU world and
    RTX mode still draw at the screen's resolution. The game restarts to apply.

FULL HD OFF WORKS, NO BLACK SCREEN IN RTX MODE (4.6)
  * Switching Full HD off (the Graphics Enhancer's own switch, or Graphics >
    "Full HD" / "New HUD" off) now stays off: Force Full HD switched it straight
    back on before. It steps back and says so; Graphics > Force Full HD turns
    it on again. (A preset or the enhancer's Defaults button still gets undone.)
  * RTX mode with the 3D world on the graphics card: DxWrapper's device has a
    depth buffer for the world, and its own 2D picture - MM6's 640x480 frames,
    i.e. everything with Full HD off, and the menus - was depth-tested against
    a buffer nobody cleared: black. Depth testing is now off on that device
    except while the world draws (also after a device reset).

640x480 AND OTHER SMALL RESOLUTIONS (4.5)
  * Resolution now lists every mode the graphics card offers, also the ones the
    display's own list leaves out (640x480 on most flat panels) and the ones
    Windows only lists with a scaling setting. Before, 640x480 never showed up.
  * If Windows still refuses to switch the display to it, the desktop mode
    stays and RTX mode draws its picture at the chosen size anyway (RTX Remix
    renders 640x480, the graphics card scales it to the screen); a refresh rate
    the display does not take falls back to its own.
  * Window size also offers 480 and 600 lines.

NORMAL MODE AND RTX MODE, RESTART TO APPLY (4.4)
  * Pause menu > Settings > Options, first row "Mode":
      Normal - Direct3D 9           everything drawn with Direct3D 9
      RTX    - RTX Remix (d3d9.dll) the same into RTX Remix
  * Mode, Display mode (window / full screen), Display, Resolution, Refresh
    rate, Frame rate, Window size, Aspect ratio, Stretch, 3D world on graphics
    card and Graphics > Full HD resolution are now all set up by launch.exe
    before MM6 opens. Change any of them and the game restarts by itself when
    you leave Settings (or use "Restart to apply"); unsaved progress is lost,
    so save first. Setting a value back cancels the restart. The game starts
    straight in a window or full screen (MM6's own "startinwindow" setting).
  * RTX mode at any resolution, in a window too: DxWrapper's back buffer is
    now exactly the size of the picture on screen - the window's inside in a
    window, the display mode in full screen (DdrawOverrideWidth / Height).
    4.3 used the desktop's size, and in a smaller window RTX Remix showed only
    black. MM6_DX9_launch.log names the size ("RTX mode: Direct3D 9 picture").

CRASH FIX (4.3)
  * RTX Remix + 3D world on the graphics card: when DxWrapper let go of its
    Direct3D 9 device (window / mode change, alt-tab, closing), MM6 DX9 freed
    its world textures - and each freed texture came back through the hooked
    device release and freed them all again, until it crashed in DDRAW.dll /
    d3d9.dll (ErrorLog.txt: the same DDRAW.dll / d3d9.dll lines over and over).
    The textures are now taken out of the lists before they are freed, and the
    hook passes its own releases straight through.

ONLY DIRECT3D 9 DRAWS, IN A WINDOW AND IN FULL SCREEN (4.2)
  * Graphics output is Direct3D 9 (DxWrapper) or RTX Remix - the DirectDraw
    choice is gone, and an old DirectDraw setting becomes Direct3D 9.
  * The Graphics Enhancer's OpenGL renderer stays off always ("Renderer" and
    "Texture filtering" show off; the "Enhancer HD world" option is gone).
    Its card-only extras go with it: the 3D cloud sky. The GPU world's own
    texture filtering is on the graphics card through Direct3D 9.
  * The enhancer's frames are taken over within ~20 ms of its DLL loading
    (was ~1 s), so no early frame goes out through GDI.
  * After a crash launch.exe no longer switches to DirectDraw; it turns the
    experimental "3D world on graphics card" off instead.
  * Still not Direct3D 9: MM6 DX9's own pause / settings menu, a separate
    see-through window over the game.

DRAWN AT THE DISPLAY'S RESOLUTION (4.1)
  * Graphics tab > Full HD resolution: new "Match the display" (now the
    default): the world and the interface are drawn with as many lines as the
    picture has on screen - the display mode the game runs in, or the window's
    height in a window. The enhancer's limit is 1584 lines; on taller screens
    (e.g. 4K) it stays at 1584 and is scaled up.
  * The GPU world (Options > 3D world on graphics card) is always drawn at the
    full resolution of the screen or window - 4K included - now with
    anisotropic texture filtering.
  * MM6's own menus are 640x480 pictures; they are scaled up as before.

3D WORLD ON THE GRAPHICS CARD (4.0, experimental)
  Options > "3D world on graphics card" (on by default with Graphics output
  Direct3D 9 or RTX Remix). MM6 draws its world on the CPU; now ddraw.dll draws
  it again as real Direct3D 9 3D geometry - world / view / projection
  matrices, textured triangles, a depth buffer - which is what RTX Remix
  needs to capture and path-trace a scene:
    * outdoors: the 128 x 128 terrain with its tile textures and every model
      (houses, castles, bridges, ships, walls)
    * dungeons and houses: every wall, floor and ceiling (rebuilt each frame,
      so doors move)
    * monsters, NPCs, trees, torches and other decorations, items on the
      ground and spells in flight: upright sprites facing the camera, with
      their animation frame and the picture for the direction they face
  Everything is read from the game's memory, textures from Data\BITMAPS.LOD
  and Data\SPRITES.LOD; the camera is MM6's own. The game still draws its
  world on the CPU too (clicking on things uses it), but in the Full HD frame
  the world part is replaced: the bridge script fills the enhancer's HD world
  with a key colour right before it is shown (one line launch.exe adds to
  MM6GE_57_FullHD.lua), and only the interface is laid over the 3D world.
  Needs: the Full HD world (Force Full HD), Graphics output Direct3D 9 or RTX
  Remix. The enhancer's OpenGL renderer and its effects (3D clouds, god rays,
  fog, water reflections, grass, birds) are not part of this world; spell
  particles are not drawn yet; menus show MM6's own picture as before.
  Turn it off in Options if anything looks wrong, and send MM6_DX9.log.

RTX REMIX FIXES (3.9)
  Graphics output "RTX Remix (d3d9.dll)":
  * One Direct3D 9 device for everything. Remix captures one device; the
    Graphics Enhancer's Full HD frames used to go to a second device (or its
    OpenGL window), so Remix kept showing one old picture. They are now drawn
    into DxWrapper's own device, on the game thread (the enhancer's blitter
    thread is turned off in this mode). The enhancer's OpenGL renderer stays
    off with Remix (Remix cannot see OpenGL), so the card sky is off here.
  * Fixed back buffer at your display's resolution (DxWrapper
    DdrawUseNativeResolution=1, DdrawMaintainAspectRatio=1): no more 640x480
    picture frozen in the middle of the screen.
  * No switching while the game runs: a window / full screen switch (F4)
    rebuilds the device and Remix stays on the old one. F4 is ignored in this
    mode and MM6 DX9 does not switch or resize the window by itself. Choose
    Options > Display mode; it is used from the next start (MM6's own
    "startinwindow" registry setting is set before the game reads it).

SKY (3.8)
  The Graphics Enhancer's sky (3D clouds, storm clouds, sun disc, dawn / dusk
  glow) is drawn on the graphics card. Graphics tab > "Sky":
    3D clouds / 3D clouds + painted sky / Original painted sky / Clear sky.
  Choosing a card sky turns on what it needs: Full HD world, New HUD and the
  Graphics card renderer. The row says "(active)" while the card draws it,
  or what is missing. "Max HD" now includes 3D clouds.
  It needs Options > "Enhancer HD world: Graphics card" (the default since
  3.6); with "Direct3D 9 only" (3.5's behaviour) only MM6's own sky can show.
  The sky shows outdoors only (dungeons have none).

IN-GAME MENUS WITHOUT BLACK BARS (3.7)
  * Direct3D 9 output: after GrayFace showed one of its 4:3 menu pictures, the
    enhancer clears the bars beside it; ddraw.dll then showed its own last
    Direct3D 9 picture (the old HD frame, or black) over the menu. The bar clear
    now only goes into that picture, which the enhancer's next HD frame shows.
  * The Graphics Enhancer shows only some menus over the HD world (character
    screen, chests, houses, save / load ...); the rest came out 4:3 with black
    bars. launch.exe now adds the other in-game menus to its list (quests / map /
    notes, rest, spellbook, inventory in shops and chests, map entrance,
    messages, spell targets, key config, video options, quick reference):
    they lie over the last HD world, darkened, across the whole window. The
    menu itself stays where MM6 expects it, so clicks are unchanged.
    One line in Scripts\Modules\MM6GE_57_FullHD.lua, backup *.lua.orig.
  * Still 4:3 with bars: the main menu, loading screens and videos (MM6 has no
    HD world to put behind them).

SMOOTH AGAIN, FRAME RATE AND REFRESH RATE UNLOCKED (3.6)
  * Pause menu > Options > "Enhancer HD world": Graphics card (default again) or
    Direct3D 9 only. 3.5 turned the enhancer's graphics card renderer off; its
    texture and edge smoothing went with it and its effects moved to the CPU,
    which made moving stutter and look jagged. The card is back on by default.
  * "Frame rate": Unlocked (default) or VSync. Unlocked stops every wait for the
    display: DxWrapper (ForceVsyncMode=1, EnableVSync=0), the enhancer's OpenGL
    renderer (set by the bridge script) and MM6 DX9's own Direct3D 9 output.
  * "Refresh rate": Highest (default) - launch.exe switches the display to the
    highest refresh rate it offers at the game's resolution (e.g. 144 Hz instead
    of 60), also at your desktop resolution; Windows puts it back when the game
    ends. A resolution picked with its own Hz keeps that Hz.
  * The enhancer's Direct3D 9 frames: one present per frame (the black bars
    no longer cause an extra present, which made frame pacing uneven).
  * After a crash, launch.exe also turns "Highest refresh rate" off.

DIRECT3D 9 DOES ALL THE DRAWING (3.5)
  With Graphics output "Direct3D 9" (the default again) or "RTX Remix":
    * GrayFace's DirectDraw output -> DxWrapper -> Direct3D 9 (as before)
    * the Graphics Enhancer's Full HD frames: its DLL showed them with GDI
      (StretchDIBits / SetDIBitsToDevice, PatBlt for the bars); ddraw.dll now
      takes those calls over and shows the frames with Direct3D 9 instead
    * the enhancer's OpenGL renderer ("Graphics card") is kept off, as is its
      texture filter (it needs that renderer) - launch.exe sets Renderer=0 in
      its ini and the Graphics tab shows "(off: Direct3D 9 draws)".
  Only the pause menu overlay is a separate window. MM6_DX9.log names the
  d3d9.dll used for the enhancer's frames. With "DirectDraw (Windows)" all of
  this is off and everything works as before.

RTX REMIX (3.4)
  Options > Graphics output: "RTX Remix (d3d9.dll)" sends GrayFace's DirectDraw
  output through DxWrapper into RTX Remix's d3d9.dll. Install Remix's runtime
  next to MM6.exe (its d3d9.dll and the .trex folder), choose the option and
  restart the game. MM6_DX9.log names the d3d9.dll in use. launch.exe sets
  D3d9HookSystem32 = 0 in dxwrapper.ini, so Windows' own d3d9.dll is never
  used instead. ddraw.dll no longer loads d3d9.dll at start, so Remix stays out
  of the game in the other modes.
  Limit: MM6 draws its 3D world on the CPU (GrayFace's patch and the Graphics
  Enhancer too) - Remix receives finished 2D pictures, not 3D scenes, so it
  cannot path-trace, replace textures or add lights in this game. For a
  picture at all with the Graphics Enhancer, its Full HD and graphics card
  renderer must be off (they show their frames in their own window).

MEMORY LIMIT (new in 2.0)
  MM6.exe is a 32-bit program without the "large address aware" switch, so
  Windows gives it only 2 GB of memory - too little for HD textures and
  sprites. launch.exe now turns that switch on (one bit in MM6.exe's header),
  which gives the game 4 GB on 64-bit Windows. The untouched exe is kept as
  MM6.exe.noLAA.bak. To turn it off: MM6_DX9.ini [General] LargeAddressAware=0
  (launch.exe then clears the bit again).

TWO MODES (chosen automatically)
  Companion mode - when GrayFace's MM6 patch (MM6patch.dll) is in the game
    folder, e.g. with MMExtension and the MM6 Graphics Enhancer. The patch and
    the enhancer keep doing ALL the display work (borderless fullscreen,
    scaling, mouse look, Full HD). ddraw.dll just passes DirectDraw through to
    Windows and hooks nothing in the game. What this adds:
      * controller support, sent to the game as real key/mouse input, so it
        works with every mod. Buttons are translated through the patch's key
        remapping in MM6.ini ([Controls]), so WASD setups just work.
      * right stick = mouse: moves the cursor in menus and turns the view in
        GrayFace's mouse look.
      * the pause menu (Start / F10) and settings (Back) in an overlay above
        the game; the game is paused while they're open.
      * pause tiles for the patch's quick save, quick load and inventory keys.
      * the Keyboard tab edits the patch's own bindings in MM6.ini (they apply
        the next time the game starts).
      * a Graphics tab for the MM6 Graphics Enhancer: quality preset,
        anti-aliasing, supersampling, texture filtering, HD textures, Full HD,
        renderer, New HUD, field of view, view distance, terrain detail, cloud
        shadows, god rays, lens flare, particles, model shadows, ambient
        occlusion, water reflections, waves, mist, grass, wildlife, true
        perspective and night style. Changes are applied live through the
        enhancer's own API by Scripts\General\MM6DX9Bridge.lua (launch.exe
        installs it); with "Pause while in menus" on they apply the moment you
        return to the game.
      * Full HD resolution (Graphics tab): 1920x1080, 2560x1440 (2K) or
        2816x1584 (2.8; the most the enhancer's Full HD DLL accepts: 4096
        pixels per row, 1592 rows - 4K is not possible). The
        enhancer's 3D world and all its effects (shadows, water, grass, god
        rays, particles, edge smoothing...) are drawn at that size; at 2K the
        interface is scaled by exactly 3. launch.exe adds two lines to
        Scripts\Modules\MM6GE_57_FullHD.lua so it reads this choice
        (original kept as MM6GE_57_FullHD.lua.orig). Restart the game after
        changing it. 2K costs about 1.8x the work per frame. If Full HD does
        not come on at 2K, set it back to 1920x1080 (or delete the
        FullHDHeight line in MM6DX9Bridge.cfg).
      * Force Full HD (Graphics tab, on by default): keeps the Full HD world
        (1920x1080), the New HUD, HD textures and the graphics card renderer
        on. Whatever switches them off (the enhancer's Defaults button, a
        preset) is undone within 2 seconds in the game view. If Full HD
        can't start on your PC it stops trying after 3 attempts. Saved in
        MM6DX9Bridge.cfg.
      * Quality preset "Max HD": Full HD plus every effect at its highest
        (view distance, terrain, grass, water, shadows, ambient occlusion,
        god rays...), edge smoothing Normal, texture filter off. Ultra uses
        640x480 supersampling instead, which does nothing in Full HD.
    Higher resolution in this mode: Graphics Enhancer menu > Graphics >
    Full HD (needs its New HUD), and Graphics > Renderer: Graphics card.
    GrayFace's own display options are in MM6.ini (BorderlessFullscreen,
    StretchWidth, ...). F4 toggles window/fullscreen (the patch's key).

  DX9 mode - plain installs without GrayFace's patch. Everything described
    below under RESOLUTION AND IMAGE applies there.

  Force a mode in MM6_DX9.ini: [General] Mode=0 automatic, 1 DX9, 2 companion.

INTRO VIDEOS
  Skipped by default (3DO logo, JVC logo, intro movie) - straight to the main
  menu. Settings > Display > Intro videos turns them back on (next start).
  In-game videos are not affected. Any key, click or controller button still
  skips a video that is playing.

MENUS
  Pause menu  - Start on the controller, or F10.
                Big tiles: Resume, Quests, Map, Spellbook, Rest, Auto notes,
                Calendar, Quick reference, Turn-based mode, Always run,
                Settings, and Game menu (MM6's own save / load / quit).
                The game is truly paused while it is open: no monsters move
                and no game time passes.
  Settings    - Back/View on the controller, the Settings tile, or F11
                (F11 only in DX9 mode - with GrayFace's patch F11 is quick save).
                Tabs: Controller, Keyboard, Display.  Also pauses the game.
  Button prompts at the bottom show controller buttons when a controller is
  connected and keyboard keys otherwise. Mouse works too.

RESOLUTION AND IMAGE
  MM6 itself always draws its picture at 640x480 - its 3D view, interface and
  text are laid out pixel by pixel for that size, so a true higher internal
  resolution would mean rewriting the game's renderer. What this layer does
  is present that picture at your chosen resolution as cleanly as possible:

  Resolution    Monitor native (borderless, instant alt-tab), or any true
                fullscreen mode your monitor offers. After choosing one you
                have 12 seconds to press A / Enter to keep it, otherwise the
                previous one comes back - so a mode your screen can't show
                can never leave you stuck.
  Picture shape Fill screen, Keep 4:3 (black bars), or Sharp 4:3
                (whole-number scaling).
  Image quality Crisp HD (default) - pixels scaled up evenly, no shimmer
                Smooth HD - an edge upscaler (Scale2x/4x) that rounds off
                  jagged edges on text, the interface and sprites
                Sharp pixels / Soft - plain nearest / bilinear
  Mouse cursor  MM6's own cursor drawn scaled with the picture, or the plain
                Windows cursor.
  Also: window mode with 1x-6x size, VSync, Alt+Enter toggles fullscreen.

DEFAULT CONTROLLER LAYOUT
  Left stick ........ move forward / back, turn left / right
  Right stick ....... mouse cursor
  RT / LT ........... left click / right click (hold for info)
  A ................. interact / talk / open (Space)
  B ................. cancel / MM6 game menu (Esc)
  X ................. attack (A)          Y .......... quick cast (S)
  LB ................ next character (Tab) RB ......... turn-based mode (Enter)
  Start ............. pause menu           Back/View .. settings
  L3 ................ jump (X)             R3 ......... center view (End)
  D-pad up / down ... look up / down       D-pad left . spellbook   D-pad right . rest
  Every input can be set to any game command, mouse click/wheel, pause menu,
  settings, nothing, or any keyboard key (Controller tab).

CURSOR SNAPPING (companion mode)
  In menus - character pages, spellbook, rest, shops and houses, chests,
  quests/map/notes, the game menu - the D-pad jumps the cursor to the next
  clickable thing in that direction (hold to keep going). Press RT to click.
  In the game view the D-pad keeps its bindings; hold LB + D-pad to jump
  between the HUD icons (portraits, menu buttons). LB tapped alone still
  selects the next character.
  Cursor magnet: when you let go of the right stick, the cursor settles onto
  a button right next to it.
  The targets come from the screen itself: the Graphics Enhancer's own
  layout where it redraws a screen, MM6's buttons elsewhere. Needs the
  bridge script (installed by launch.exe). If GrayFace's mouse look is on in
  the game view, turn it off (middle mouse / Caps Lock) to use the cursor.
  Settings > Options: "D-pad snaps in menus", "Cursor magnet". The jump
  actions can also be put on any button or combo ("Cursor: jump ...").
  HD HUD (3.1): with the enhancer's New HUD in the Full HD world, the minimap
  cluster, the pulldown menu and the buff medallions are shown at the screen
  edges, outside the 4:3 box. Snapping knows where they are: the D-pad
  (LB + D-pad in the game view) and the right-stick magnet go to the icons
  where they are drawn, at any Full HD size and aspect ratio. No snapping
  while GrayFace's mouse look hides the cursor (it would turn the view).

TWO ACTIONS PER BUTTON AND COMBOS
  Controller tab: every button has Action 1 and Action 2 - one press does
    both (e.g. A = Interact + Left click). A / Enter switches between the two
    fields, Left/Right changes the highlighted one, Space binds a keyboard key.
  Combos tab: 8 slots of "Hold [button] + press [button] = action", e.g.
    Hold LB + press Y = Quick save. A / Enter steps through the three fields,
    Left/Right changes the highlighted one, X / Del clears a slot.
    A button you hold for a combo still does its own action when you tap it
    alone (it fires when you let go). Order matters: hold the first button,
    then press the second.
  Saved in MM6_DX9.ini ([ControllerBindings2], [ControllerCombos]).

KEYBOARD REMAPPING
  Keyboard tab: pick a game command, press your new key. A key already used by
  another command swaps with it. Changed rows show in gold with the original
  key. If typing a save name is awkward because a letter is remapped, turn
  "Keyboard remapping" off in Display, type, then turn it back on.

TROUBLESHOOTING
  * Esc in the settings menu (3.2): Esc goes back (settings -> pause menu ->
    game) and also cancels "press a key" when binding. If the keyboard ever
    does nothing in the menu, close and reopen it (F10 / Start): the keyboard
    hook is renewed every time the menu opens.
  * Camera judders when turning with the right stick: fixed in 2.0.1 (the
    stick is now read every 2 ms with a precise clock, so the game gets small
    even steps every frame). If it still stutters, turn off Windows "Enhance
    pointer precision" (Mouse settings), or set MouseSensitivityDirectMul=1
    in MM6.ini so GrayFace reads raw mouse input.
  * Picture soft/blurry: F10 > Graphics > Anti-aliasing "Off" or "Normal"
    (High smooths the whole picture on the graphics card), and Texture
    filter "Off" if you used MM6HDUpscaler (its textures are already smooth).
  * "Out of memory" or crashes in big outdoor maps: start the game with
    launch.exe once (it sets the 4 GB switch), or run MM6HDUpscaler.exe.
  * Create an empty file named MM6_DX9.log.enable in the game folder to get
    MM6_DX9.log with diagnostic messages (display modes, window sizes, errors).
  * If the game ever ignores input, click its window or alt-tab back to it -
    the layer re-confirms the window as active within a quarter second.
  * Black screen or crash at start: remove any other ddraw.dll/wrapper and
    install the DirectX End-User Runtime from Microsoft.
  * Controller not detected: it must be XInput (Xbox 360/One/Series or
    compatible). PlayStation/Switch pads: use Steam Input or DS4Windows.

BUILDING FROM SOURCE
  MinGW-w64, 32-bit (Linux: apt install g++-mingw-w64-i686; Windows: MSYS2 +
  pacman -S mingw-w64-i686-gcc, MINGW32 shell). Run ./build.sh ->
  bin/ddraw.dll and bin/launch.exe.
    src/ddraw.cpp   DirectDraw v1 emulation and GDI frame capture
    src/render.cpp  Direct3D 9 presenter, upscalers, resolution switching, cursor
    src/main.cpp    window handling, input & clock hooks, pause loop, remapping
    src/pad.cpp     XInput controller
    src/menu.cpp    pause menu and settings overlay
    src/config.cpp  defaults, command list, MM6_DX9.ini
    src/companion.cpp  companion mode: pass-through, input, overlay, enhancer bridge
    src/forward.cpp    pass-through of ddraw.dll's internal exports
    lua/MM6DX9Bridge.lua  MMExtension script for the Graphics tab
    launcher/       launch.exe (embeds bin/ddraw.dll and the bridge script)
==== v9.88 - the right stick checks that it turns ====
- With GrayFace's patch our ddraw.dll writes the stick's turn straight into MM6's facing - that always worked.
  With MM6 DX9's patch it hands the stick to the patch (9.84 - 9.87). Now ddraw checks that it really turns: the
  stick held well over for 500 ms and MM6's facing / look not moved at all -> for the rest of the game the stick
  turns straight into MM6's facing, as with GrayFace's patch, and the render log says so.

==== v9.87 - the right stick is the mouse look ====
- The right stick now goes through the mouse look itself (GrayFace's, in MM6 DX9's patch, from MM6's keys handler):
  the stick's turn for each pass (how far it is pushed x the pass's real time) is added to the mouse's move in the
  same sum - one rest carried between frames, the same up / down limits (MM6.ini MaxMLookAngle / MaxMLookUpAngle),
  the same moment in MM6's frame. With a free cursor the stick still looks around. Tested in MM6 under Wine.

==== v9.86 - the right stick turns from where the mouse look does ====
- Right stick: your 9.85 log shows ddraw.dll handing the stick to the patch, yet the party did not turn. The patch
  turned by it only right before MM6's movement call (0x45C535 / 0x45C569) - if anything else takes those calls
  over, nothing turns. Now it also turns from MM6's keys handler (0x453AD3), where the mouse look runs (and works for
  you). The turn is integrated by real time, so with both places running each frame still turns by its own time.
  Tested in MM6 under Wine with MM6Rebuilt.dll: the stick turns at exactly its set rate.
- MM6_DX9_patch.log: every 10 s while the stick is used, one line - which hook ran, whether the stick's values
  were fresh, how far it turned. The render log says once whether the patch took the stick.
- The patch's other lookups of ddraw.dll (left-stick analog movement, strafing, mouse-look flying) are tried again
  every 2 s until found, not once for the whole game.

==== v9.85 - the right stick looks around again ====
- 9.84 broke the right stick's look: MM6DX9.dll looked ddraw.dll up by name to read the stick, and with DxWrapper
  Windows' own ddraw.dll is loaded too - the name could find that one, the patch found no stick, and ddraw had already
  left the turning to the patch: nothing turned. ddraw.dll now hands its stick values to the patch itself
  (MM6DX9_PadLookAttach), and only leaves the turning to it once the patch has taken them; otherwise it turns as before.
  The 9.84 way stays: once a frame, on MM6's thread, by the frame's own time. The log says "controller look: the right
  stick turns the party on MM6's thread, once a frame".

==== v9.84 - the controller's look turns once a frame, on the game's own thread ====
- The right stick's look stuttered (most of all while walking). MM6 DX9's companion thread read the stick and added
  "tilt x the time since its last pass" to the turn - and that thread runs unevenly (the same thread that held the
  mouse back before 9.83), so how much turn fell into each game frame went up and down: a short step, then a double one.
  Now ddraw.dll only says how far the stick is tilted, and MM6DX9.dll turns the party by it on MM6's own thread, right
  before MM6 moves the party, once a frame, by that frame's real time (the precise clock) - every frame turns by
  exactly its own share, the way modern games do it. Same speeds as before (full tilt ~160 degrees a second, up / down
  to 460). If the stick has not been read for 150 ms nothing turns (never a runaway turn).
- (the left stick's walking was already done per frame on MM6's thread)

==== v9.83 - the mouse no longer waits for MM6 DX9's companion thread ====
- MM6 DX9 watches the mouse with a Windows low-level mouse hook (to switch the interface between controller and
  mouse). Windows holds every mouse movement - the cursor itself - until the thread that put that hook answers, and it
  sat on the companion thread, which does twenty-odd jobs each pass (HUD, menus, display, logs): a slow pass held the
  cursor still, then it jumped. That is the cursor seen moving ~10 times a second, and in mouse look the frames where
  the mouse "had not moved" for MM6 - your motion log: one MM6 frame in four with the facing unchanged while turning,
  that bit of the turn lost (the turn steps around it 165, 156, 151 ... a frame of 0 between). The hook now has a
  thread of its own that does nothing else, at top priority. GrayFace's patch has no such hook - one more reason his
  felt smoother with the same game.
- Crash log: the stack words around the crash and what the memory at the crash address is (free / reserved / hook
  code), so a crash like the one entering the Abandoned Temple names what jumped there. (That crash does not happen
  with MM6DX9.dll 9.82 alone on plain MM6 - the same door, Enter, autosave, into the temple was tested here.)

==== v9.82 - the view walks with the party again (as with GrayFace's patch) ====
- Walking while looking around stuttered, turning while standing did not. With GrayFace's MM6patch.dll running the
  game, this same renderer drew exactly MM6's facing - the direction the party walks - and it felt right; with MM6 DX9's
  own patch it drew the view AHEAD of that facing (the mouse / stick movement MM6 had not taken yet, 9.68 and 9.76):
  the picture turned first and the party's walk followed a frame later, catching up in a jump every MM6 frame - at
  RTX's 13 - 21 frames a second, a jerk you see whenever W is held while turning. The view is MM6's facing again,
  as with his patch. [Display] ViewAhead = 1 in MM6_DX9.ini: the view ahead as in 9.68 - 9.81.

==== v9.81 - room for the rebuilt game code ====
- MM6DX9.dll loads MM6Rebuilt.dll when it is next to MM6.exe (it is not part of this package): MM6's own functions
  rebuilt in C from the decompile, put in place of the game's after all of this patch's fixes are in. First one: the
  party's movement outdoors, with GrayFace's rounding fix, the controller's analog movement and mouse-look flying
  written into it - checked against MM6's own code with those fixes on a snapshot of the running game, 3000 random
  cases, every byte the same. The log says what it replaced ("rebuilt: ..."). MM6_DX9.ini [General] Rebuilt = 0
  keeps MM6's own code. Without the file nothing changes.
- (for it: MM6DX9.dll exports its analog movement, mouse-look flying and movement rounding state)

==== v9.80 - a movement log from the patch itself ====
- MM6_DX9.ini [Controls] PatchMotionLog = 1: MM6_DX9_patchmotion.log - one line each time the game moves the party,
  written by MM6 DX9's patch (works with any renderer): precise time, place, facing, the frame's step. Only while
  moving or turning. Measured with it under Wine: every frame moves the party by its own time (0.75 units a ms,
  the only unevenness the whole-unit positions of MM6's world).

==== v9.79 - MM6 DX9's patch also runs with a plain MM6.exe ====
- A plain MM6.exe (GOG's / the CD's, never patched by GrayFace's installer) has no patch loader: MM6 DX9's patch never
  ran with it. ddraw.dll now loads MM6DX9.dll itself then (found while starting the game under Wine for testing).

==== v9.78 - the performance log names what sends geometry every frame ====
- MM6_DX9_perf.log now lists the biggest senders of vertices from memory each frame by their place in MM6 DX9's
  drawing code ("sent from memory a frame, by source") - your log showed 48 MB a frame that RTX Remix has to take in
  again every frame; this says which part of the world it is, so that part can be kept on the card.

==== v9.77 - the cursor moves with the mouse at full speed ====
- Your video: the cursor moved about 10 times a second, sliding after the mouse. With "Game cursor, scaled" (the
  default) MM6 DX9 drew MM6's cursor into the picture, so it could only move when a new picture was shown. Now MM6's
  cursor is made into a real Windows cursor the size the picture shows it (pixel for pixel, like before) and Windows
  moves it at the mouse's own rate, however few pictures a second the game gets. Changes of MM6's cursor (the target
  cursor for spells) follow at once.

==== v9.76 - more pictures a second again; the mouse view where the hand is ====
- 9.68's "d3d9.maxFrameLatency = 1" (rtx.conf) is taken out again: with one picture in line the processor waited for
  the graphics card every frame - the game's frame, the world's drawing and the card's picture ran one after another
  instead of side by side: fewer pictures a second, everything slow and stuttering while moving. launch.exe removes
  the line when it is exactly the one 9.68 wrote.
- The picture is drawn with the mouse's move since the start of the frame already in (GrayFace's mouse look takes it at
  the start of each pass of the game's loop; at the low frame rates path tracing gives, that was most of a frame
  behind the hand). The next pass takes the same move, so the view never jumps back.
- Your motion logs (GrayFace's and MM6 DX9's alike) show about 13 pictures a second under RTX: at that rate no motion
  is smooth; the card's path tracing is the limit (MM6_DX9_perf.log shows how much).

==== v9.75 - walking smooth: each frame moves the party by that frame's exact time ====
- Pushing W while looking around stuttered, looking around standing still was smooth: MM6 times its frames with
  GetTickCount, which only moves in 15.6 ms steps, and moves the party by whole 1/128 s ticks a frame - at a steady
  frame rate the steps came out 2, 2, 4, 2, 0... ticks long: uneven steps, seen only while moving (9.70 had gone back
  to that timer, as GrayFace's patch leaves it). Now MM6's clock is precise to the microsecond again and every frame
  moves the party (and monsters, missiles) by exactly the time it took; double speed and turn-based speed inside it.
  MM6.ini GrayFaceTiming = 1: MM6's own coarse timer.

==== v9.74 - GrayFace's DLL gone: his mouse look and movement built into MM6 DX9's patch ====
- His MM6patch.dll is no longer carried, put in place or loaded (9.71 - 9.73 undone; a copy 9.73 put next to MM6.exe
  is moved aside to MM6patch.dll.grayface and never loaded). MM6 DX9's own patch runs the game again.
- His mouse look is now in MM6 DX9's patch, all of it and where he runs it: from MM6's main loop at 0x453AD3, right
  before MM6 handles keys and actions, every pass of the loop (his "keys handler" - 9.69 ran it from the movement code,
  9.60 from another thread). Cursor mode (MouseSensitivityDirectMul = 0, yours) and raw mode (> 0) as in his patch;
  MouseSensitivityX / Y x 32, MouseSensitivityAltModeX / Y while MouseLookTempKey is held, his rounding (the part
  below a step kept), his limits (MaxMLookAngle 240 down, MaxMLookUpAngle 300 up), the cursor put back in the middle.
- His movement is built in as before: rounding for the party, monsters and missiles (9.63), timing on MM6's own clock
  with his double speed / turn-based hook (9.70), his turn speeds, strafing and jump, mouse-look flying (9.64).
- Settings > Game patch: MM6 DX9's own / your own copy of GrayFace's (for comparing) - two ways again.

==== v9.73 - GrayFace's patch built into MM6 DX9's ====
- MM6DX9.dll now carries GrayFace's patch inside it (his MM6patch.dll 2.5.7 and his Data\00 add.icons.lod, unchanged,
  GPL-2.0-or-later - source\third_party\grayface: licence, source link). At each start, if his DLL is not next to
  MM6.exe, MM6DX9.dll puts it there (a copy of yours is used first) and runs the game on it: his free mouse look, his
  movement and timing, his fixes - with MM6 DX9's additions on top (moved keys, analog controller movement and look,
  memory, ExeMods, extras). Nothing to download, nothing to keep aside any more.
- Free mouse look is switched on once (MM6.ini MouseLook = 1 - the middle button still toggles it, and if you turn it
  off again in MM6.ini that stays), with strafing on the side keys (AlwaysStrafe).
- Settings > Game patch: GrayFace's engine + MM6 DX9 (default) / MM6 DX9's own alone / GrayFace's alone.

==== v9.72 - GrayFace's engine with all of MM6 DX9 on top ====
- 9.71 ran GrayFace's MM6patch.dll with only the analog controller added. Now everything of MM6 DX9's patch that he
  does not have goes on top of his engine as well: moved keys (MM6.ini [Controls] - your WASD), ExeMods, MMExtension's
  map-script call, the controller's analog movement and right-stick look, more memory (low-fragmentation heaps, kept
  in RAM), chests filled down the columns, sprite frames' own times, house animations kept on topics. What he has
  too - timing, moving, turning, mouse look, his fixes, his keys, right button as Esc - stays his, so the feel is his.
- Settings > Game patch now has three ways: GrayFace's engine + MM6 DX9 (default), MM6 DX9's own alone, GrayFace's
  alone. Each restarts the game.

==== v9.71 - GrayFace's engine runs the game, MM6 DX9 on top ====
- With the same ddraw.dll and the same data, the game feels right with GrayFace's MM6patch.dll and wrong with MM6 DX9's
  patch - even after his timing, movement rounding, mouse look, turn speeds and jump were ported from his source. So
  now his own DLL runs the game: MM6DX9.dll loads his MM6patch.dll first (his patch is GPL-2.0-or-later, Sergey
  Rozhenko, source at github.com/GrayFace/Misc - credit and licence in source\patch\LICENSE-GrayFace.txt) and adds on
  top only what his does not have and that touches none of his places: the controller's analog movement (any
  direction, any speed) and the right-stick look. Everything else - timing, moving, turning, mouse look, his keys
  (quick save, inventory, F2...), his fixes, MM6.ini - is his, exactly as with his patch alone. MM6 DX9's ddraw.dll
  (the renderer, RTX, menus, title, HUD, controller) works with it as it does with his patch.
- Needs his MM6patch.dll: the copy kept from before (MM6patch.dll.grayface) is put back next to MM6.exe at each start.
- MM6_DX9.ini [General] GrayFaceEngine = 0: MM6 DX9's own patch alone, as in 9.70. Settings > Game patch still swaps
  to his patch with nothing of MM6 DX9's on top.

==== v9.70 - MM6's timing exactly as under GrayFace's patch ====
- GrayFace's patch never touches MM6's clock or its frame timer: MM6 times its frames as it always did, and his patch
  only multiplies a frame's time at 0x420EFF for double speed and turn-based speed (his DoubleSpeedHook - ported).
  MM6 DX9 had replaced both MM6's clock (9.38, microsecond time) and its frame timer (every frame its "exact" time) -
  a different rhythm of frames and steps under every move and every turn than the one his patch gives. Taken out:
  with MM6 DX9's patch the game now runs on exactly the timing it runs on under his, with his mouse look (9.69), his
  movement rounding (9.63), his turn speeds and his jump. MM6.ini GrayFaceTiming = 0: MM6 DX9's own clock as before.
- Double speed (F2) and TurnBasedSpeed / TurnBasedPartySpeed now go through his hook (x2 - x4 for F2 as before).

==== v9.69 - GrayFace's mouse look itself, ported from his source code ====
- Your MM6.ini has MouseSensitivityDirectMul=0: in GrayFace's patch that means the mouse look follows the Windows
  cursor (not the raw mouse): once every game frame, on the game's own thread, right before the party moves, he takes
  how far the cursor went (Windows' own pointer speed and precision included), times MouseSensitivityX / Y x 32, turns
  the view by it in 1/2048 turns with the part below a step kept for the next frame (rounded to nearest), and puts the
  cursor back in the middle. That is now exactly what MM6 DX9 does (his ProcessMouseLook, MMCommon\MMHooks.pas, GPL).
  MM6 DX9 read raw mouse counts on a thread of its own and handed them over in pieces - the view moved in uneven
  jumps, like turning with keys.
- MouseSensitivityDirectMul above 0 in MM6.ini (his raw mode), or MM6_DX9.ini [Controls] RawMouseLook = 1: the raw
  mouse as before. MouseLookSpeed / MouseLookInvert / MouseLookMaxPitch in MM6_DX9.ini still apply. Sensitivity changes
  in MM6.ini are picked up within 2 seconds.

==== v9.68 - looking around: the view goes where the mouse is, at once ====
- Your perf log: under RTX Remix ~18 pictures a second (~55 ms each, ~42 ms of it Remix's path tracing), and MM6's
  frame waits for each picture. The view was drawn at MM6's facing, so a mouse move waited for MM6's next frame and
  then a whole picture, and Remix could hold up to three finished pictures in line: the view jumped after the hand in
  steps, like turning with keys. Now:
  - every picture is drawn at the facing the mouse / right stick has reached at that moment (every raw mouse count
    received so far), not MM6's last frame's; the eye turns with it. [Display] LookAhead = 0: the old way.
  - launch.exe adds d3d9.maxFrameLatency = 1 to rtx.conf when the line is not there: at most one picture in line,
    not three (~110 ms less delay when the card is the limit). Not a quality setting; your own value is kept.

==== v9.67 - GrayFace's timer fix, ported from his source code ====
- Map timers (refills, wells, daily and weekly events): visiting a map before a timer's period was over started its
  countdown again from zero, and coming back to a map late in the game let wells be used a huge number of times.
  As in his patch: each map keeps when each kind of periodic timer (yearly, monthly, weekly, daily) last ran, in the
  map's own saved header - so it goes into the save game with no new file - and every timer is set from that; daily
  timers set for an hour run at that hour; a timer that fell far behind runs once and is set from now.
- Old saves: the first visit to each map after this starts its record from the last visit (his "validate" step).
- MM6.ini FixTimers = 0 for MM6's own behaviour. All four places are checked against MM6.exe's bytes, all or none.
- Licence and credit as in 9.63 (GPL-2.0-or-later, Sergey Rozhenko).

==== v9.66 - turn-based speed, GrayFace's own logic ====
- TurnBasedSpeed / TurnBasedPartySpeed now work as in GrayFace's patch (ported from his DoubleSpeedHook): the
  monsters' turn runs TurnBasedSpeed times as fast; in the party's turn, the wait while its arrows and spells are in
  the air and while no character is ready runs TurnBasedPartySpeed times as fast; choosing what to do and walking are
  never sped up. 9.43's version had the phases wrong (it sped up the wrong part of the round).
- Better than his: TurnBasedPartySpeed works on its own (his only did anything when TurnBasedSpeed was above 1), up
  to 10x in MM6.ini, and a change in Settings takes effect within 2 seconds, no restart.

==== v9.65 - the rest of GrayFace's MM6.exe hook fixes, ported from his source code ====
- 36 places from his Hooks.pas, the same addresses and logic, each checked against MM6.exe's bytes first:
  - crashes: facet ray checks reading past a facet's 20 vertexes (14 places); facets with no vertexes; moving between
    maps (the level cleared before its sounds are freed); quitting the game; tiny sprite scales (mm6hd.lua);
    global.txt and intro.str read past their end; the buy dialog with no active character.
  - game: doors told to toggle (state 3) went the wrong way; blasters, Acid Burst, Blades, Flying Fist, Toxic Cloud
    and Shrapmetal could not hit rats and other small monsters; shops bought blasters; travel took the gold before its
    autosave (loading it gave the gold back); the "walk to..." travel dialog came up while flying; Lloyd's Beacon and
    Town Portal autosaved with the spell points and the turn already spent; quick save did not work in the Hive after
    the reactor; Charm at Master had the wrong duration; a beam of Prismatic Light stayed in the middle of the screen.
  - monsters no longer walk off ledges into lava and pits (MM6.ini MonsterJumpDownLimit, 500, his name and default;
    NoMonsterJumpDown = 0 turns it off).
  - better than his: travel's held-back gold is cleared once taken (never taken twice), and the four
    "mov" facet places keep MM6's own move instead of an add.
  - MM6.ini switches: FixDragonTargeting, FixShopsBuyingBlasters, FixTravelGold, FixCharm, NoMonsterJumpDown (all 1).
- Licence and credit as in 9.63 (GPL-2.0-or-later, Sergey Rozhenko).

==== v9.64 - more of GrayFace's patch, ported from his source code ====
- Flying with mouse look (his MouseLookFlyProc): while flying, moving goes where you look - up when looking up, down
  when looking down - instead of only flat; kept under the sky's ceiling, and landing under a ceiling as he has it.
  Works together with the controller's analog movement. (MM6.ini [Settings] MouseLookFly = 0: off.)
- 26 of his small MM6.exe corrections, each checked against MM6.exe's bytes before writing:
  snow no longer pushed sideways hard by strafing; unlimited view distance in dungeons; TFT.bin animations with even
  frames; time no longer resumes when the mouse leaves the window with the right button held; an integer overflow
  crash indoors; DLV / ODM search in games.lod; broken and unidentified items shown in red; evt commands that could not
  touch some skills; out-of-bounds reads in npcdata.txt, trans.txt, scroll.txt, npcnews.txt; the map no longer cleared
  twice when loading; a memory leak; end game and first-start intro movies can be skipped; right-clicking a portrait
  with a scroll picks the target; Town Portal no longer autosaves inside a map; smooth turning by default.
- Licence and credit as in 9.63 (GPL-2.0-or-later, Sergey Rozhenko - source\patch\LICENSE-GrayFace.txt).

==== v9.63 - GrayFace's movement fix, ported from his source code ====
- Ported from GrayFace's own MM6 patch source (github.com/GrayFace/Misc, MMPatches/MM6Patch/Hooks.pas - "Fix movement
  rounding problems"): MM6 moves everything - the party, every monster, every arrow and spell - with multiplies that
  drop what is below a unit each frame, so the world moved in uneven little jerks. GrayFace keeps that remainder for
  every mover (the frame's distance and the four steps of the position: the party, 500 monsters, 1000 objects) and
  rounds three more steps to nearest, and lowers the jump's push to match (it would go higher otherwise). All 38
  places, as he has them. MM6 DX9's own 9.45 version only covered the party's four position steps - not the distance,
  not the monsters, not the objects: the peasants, monsters and missiles still jerked, the whole world stuttered.
  (MM6.ini [Settings] FixMovement = 0: MM6's own.)
- Licence: this part follows GrayFace's code, which is GPL-2.0-or-later (his licence, with his extra clauses, is in
  source\patch\LICENSE-GrayFace.txt). Credit: Sergey Rozhenko (GrayFace).

==== v9.62 - one picture per game frame: the world moves on every picture ====
- From your two recordings, frame by frame (how far the picture turned from one shown picture to the next): with
  GrayFace's patch every picture showed the world moved on - at 20 pictures a second, 7 - 8 steps each, evenly. With
  MM6 DX9 the screen came at 30 pictures a second, but the world moved only on every third one: a step, two still
  pictures, a step - the stutter. MM6 draws its view, its HUD and its other parts onto the screen one after another;
  any of those coming 50 ms after the last picture showed a new picture at once, and with RTX Remix each picture takes
  ~33 ms - so one MM6 frame became three pictures and MM6 itself only ran ~10 frames a second.
- Now, in the game view, a picture is shown only once MM6 has begun a new frame (its frame timer moved on), at the end
  of its loop: every picture is a step further, and MM6 runs as fast as pictures can be made (about three times as
  often as before). Menus, houses, loading and the other screens are as before.
  [Display] OnePicturePerFrame = 0 in MM6_DX9.ini: the old way.

==== v9.61 - the world no longer stops and jumps when you start walking ====
- In MM6 DX9's motion log the picture's eye stood still for 4 frames (130 ms) while the party already walked 72
  units, then jumped after it - at every start of walking - and sat 25 units behind the party when standing but on it
  when walking: a jolt at each start and stop. The eye came from MM6's camera block, which MM6 writes only when it sets
  up its own 3D view - not every frame now that the world is drawn on the graphics card. Now the eye is worked out from
  the party itself every frame (its place, MM6's eye level, MM6's step back along the facing), outdoors and indoors -
  it moves exactly with the party, smoothly from the first frame. [Display] EyeFromCamera = 1: the old way.
- The motion log has the eye's height too.

==== v9.60 - mouse look turns every frame, as with GrayFace's patch ====
- From the two motion logs (MM6 DX9's own and GrayFace's): with GrayFace's patch the facing changed a little every
  frame while the mouse moved; with MM6 DX9's it changed only every 3 - 4 frames, in jumps of 80 - 90 steps, and stood
  still between them - the whole world seemed to stutter when looking around, standing or walking. The mouse moves were
  gathered by the companion thread and handed on once per turn of its loop, which also does the HUD, hints and more.
  Now the raw mouse is read on a thread of its own and each move goes into the look at once; MM6's thread puts it into
  the facing every frame, right before the party moves.

==== v9.59 - the New Game story screen on the marble ====
- The story screen after New Game keeps its layout - the game's name in a gold-framed plate, the story in a dark
  glass panel with a gold hairline scrolling up, Create Party / Quick Start as glass plates with a gold edge - but now
  on MM6 DX9's marble wall in a gold frame, like the game menu and Load / Save (it was the title painting, blurred).
- It is now always drawn this way: the screen is known by MM6's own state (MainMenuCode 1, set by the title's New
  button) - before it was known only by comparing MM6's picture with the Enhancer's painting, and when that did not
  match MM6's old screen showed with painted sides.

==== v9.58 - the motion log names the patch in use ====
- MM6_DX9_motion.log's first line now says which patch ran (MM6 DX9's own or GrayFace's), so two logs can be told
  apart.

==== v9.57 - looking around and walking agree, as with GrayFace's patch ====
- Found in the motion log of GrayFace's patch: there the view drawn is always MM6's own facing of that frame - the
  facing the party walked by. MM6 DX9 (since 9.40) drew the facing with the mouse / stick movement that had come in
  after MM6's frame - the view ran ahead of the walking direction by up to a whole frame (at 13 - 28 frames a second a
  large turn), so turning while walking or strafing felt like looking one way and being pushed another, and turning
  alone felt detached. Now the view is MM6's facing, exactly as with GrayFace's patch.
  ([Display] LookAhead = 1 in MM6_DX9.ini: the 9.40 way.)

==== v9.56 - GrayFace's patch switchable in the game; the view no longer drifts from the walking; a motion log ====
- MM6 DX9's settings (Esc / Start -> Settings, Display page): "Game patch (for comparing)" switches between MM6 DX9's
  own patch and GrayFace's MM6patch.dll and restarts the game at once (save first). GrayFace's DLL is the one kept as
  MM6patch.dll.grayface next to MM6.exe (or an MM6patch.dll there). With GrayFace's, his mouse look does the looking
  (MM6 DX9's steps aside); the rest of MM6 DX9 stays on. [General] PatchChoice in MM6_DX9.ini: 0 own, 1 GrayFace's.
- The view is MM6's own facing again at all times: the 30 ms easing of the RTX view (LookSmoothing) is off. It trailed
  the view behind MM6's facing while walking and turning with keys, and when the mouse or stick had just stopped the
  view swung on from where it had been a moment before - the camera and the walking came apart. ([Display] LookEase =
  ms brings an easing back; LookSmoothing is no longer read.)
- MM6_DX9_motion.log (next to MM6.exe): the first 20 seconds of walking / looking around in each start, one line per
  drawn frame - time, frame time, the party's place, how far it moved, its facing, the view drawn, MM6's own frame
  time. Send it with a report about how moving feels: it shows exactly where the motion is uneven.
  [Display] MotionLog = 0: none.

==== v9.55 - controller movement like a modern game: any direction, any speed ====
- The left stick used to press MM6's arrow keys: four directions (eight with two together), always full speed, on
  or off - moving felt like pressing keys, not like moving the camera through the world. Now, in the game view, the
  stick moves the party in exactly the direction it points, relative to where you look, at the speed of how far it is
  pushed (a little: a slow walk; all the way: MM6's full walk or run). Strafing and diagonals are as smooth as forward.
  How: the stick holds only "forward" so MM6 moves and keeps its own walking / running, collisions, stairs, water,
  flying; MM6 DX9's patch then turns and scales that movement to the stick on MM6's own thread, outdoors and indoors
  (backwards at MM6's own backward rate, sideways at its half speed). Keyboard movement is unchanged.
  [Display] AnalogMove = 0 in MM6_DX9.ini: the stick presses the arrow keys as before.

==== v9.54 - the title picture fills the screen and is sharper; the black line gone; more of GrayFace's patch ====
- Title picture: made for a 16:9 screen at 2560x1440 - it fills the whole window, no blurred bars at the sides (a
  little of its sky and ground left out, drawn a little wider). It is enlarged from its 640x480 original with a
  careful (Lanczos) enlargement and sharpening instead of the soft one on the fly; it cannot be truly sharp - there
  is only 640x480 of picture in it - but it is much crisper. "MM6 Enhanced" and the build at its bottom left.
- The thin black line across the title screen is gone (the first row of the darkened ground was worked out as "not
  a number" and drawn black).
- Your own picture: MM6_DX9_MyTitle.png / .jpg / .bmp in the game's folder (the old MM6_DX9_Title.png is no longer
  looked at - it was the 640x480 copy; it can be deleted).
- GrayFace's patch, rebuilt clean-room (MM6.ini [Settings]):
  FixSFT (1) - sprite animations: each frame gets its own time (the first was a step too long, the last too short).
  FixHouseAnimationRestart (1) - a house's animation keeps playing when a topic is clicked.
  FixBlackPotion (1) - a black potion a character already drank is not used up ("can not be used that way").
  FixDeadPlayerIdentifyItem (1) - asleep, paralyzed, unconscious, dead, stoned or eradicated characters can't
    identify or repair in shops.
  NormalStrafe (0) - in mouse look the arrows always step sideways (Ctrl turns); 1: as AlwaysStrafe says.

==== v9.53 - the new title picture always shows ====
- v9.52 looked for the picture only as a file (MM6_DX9_Assets\Menus\Title.png or MM6_DX9_Title.png); when it was
  not there, or Windows' decoder would not read it, MM6's old title stayed. The picture and its makers now travel
  inside ddraw.dll itself - nothing to copy. A file of yours still comes first (MM6_DX9_Title.png / .jpg / .bmp in
  the game's folder); PNGs are read by MM6 DX9's own reader, other pictures by Windows'. The render log says which
  picture is used and why another was not.

==== v9.52 - the new title picture comes with MM6 DX9; an ART CREDITS page ====
- The title picture (MMGNEXT v5.0, for Alice - its own credit line cleaned off the ground, "MM6 Enhanced" and the
  build drawn there instead) is now part of MM6 DX9: MM6_DX9_Assets\Menus\Title.png, its makers in Title.txt
  beside it. Copy MM6_DX9_Assets into the game's folder as always; no separate file is needed any more
  (MM6_DX9_Title.png in the game's folder still takes its place if you want another picture - its makers in
  MM6_DX9_Title.txt).
- ART CREDITS, a stone plaque at the title screen's top right, opens a page of MM6 DX9's own naming who made the
  title picture, with MM6 Enhanced's build. A click, Enter, Space or Esc goes back. [Display] CreditsPage = 0: no
  button.

==== v9.51 - "MM6 Enhanced" and the build on the title picture ====
- With your own title picture the bottom left of the ground reads "MM6 Enhanced v9.51" (always this build's
  number) in gold, where the picture's own line was; the revision is no longer repeated at the bottom right.

==== v9.50 - the title buttons built into your own title picture ====
- With MM6_DX9_Title.png in the game's folder the title's buttons are part of the picture: NEW GAME, LOAD GAME,
  CREDITS and EXIT on carved dark stone plaques with a bevel, a gold rim and an inner gold line, casting a soft shadow
  on the ground, joined by a gold rail with a gold diamond at each end; the ground under them a little darker. Under
  the mouse a fire glow wakes inside the stone and the lettering turns red-gold. Each still clicks MM6's own button.
  The revision stays at the bottom right.

==== v9.49 - your own title picture; more of GrayFace's patch rebuilt ====
- Title screen: put a picture named MM6_DX9_Title.png (or .jpg / .bmp) in the game's folder and it is used as the
  title screen instead of MM6's - whole, as tall as the window (a 4:3 picture is drawn up to a quarter wider to fill a
  wide window, a soft backdrop beside it past that). The four buttons (New, Load, Credits, Exit) sit in a row near the
  bottom, each still clicking MM6's own. [Display] OwnTitlePicture = 0 in MM6_DX9.ini: MM6's title as before.
  (MM6_DX9_Assets\Menus\Title.png works too.)
- Rebuilt from GrayFace's read-me (clean-room, MM6.exe's own code read, nothing of his), MM6.ini [Settings]:
  KeepCurrentDirectory (0) - the game's folder is made the current folder, so starting it from elsewhere works.
  NoCD (1) - with Anims\Anims2.vid in the game's folder MM6's CD check passes at once.
  DataFiles (1) - a file in DataFiles\ is used instead of icons.lod's (text tables, .evt / .str, other data).
  CheckFreeSpace (1) - saving checks the disk first; with too little room nothing is overwritten and MM6 says so.
  Data\MouseCursorArrow.cur / Data\MouseCursorTarget.cur - used for MM6's cursors if present.
  ExitDialogsWithRightButton (0) - the right button acts as Esc in houses, NPC talks, map entrances and messages
    (not on a shop's item pages).
  DontSkipSimpleMessage (1) - an obelisk's (or other simple) message is no longer closed by just any key.
  FreeTabInInventory (1) - Tab on the character screen reaches unconscious and dead characters too.
  PlaceChestItemsVertically (1) - items put into a chest fill it down the columns.
  PostponeIntro (1) - with NoIntro = 1 the intro movie is shown when New Game is clicked instead.

==== v9.48 - a new loading screen with a load bar ====
- MM6's loading screen is made anew for the window, on the same idea as the original (the sorceress' fireball
  crossing the picture as the game loads): MM6's loading picture fills the window (as the title does), darker toward
  the bottom, and the fireball is now the head of a load bar - a dark glass channel with a gold rim that fills with
  fire as MM6 loads (deep crimson behind, orange, white-hot at the burning ball, embers thrown off it). "Loading" in
  MM6's lettering above it, the share done (0-100%) at its right, MM6 DX9's revision at the bottom right.
- The bar follows MM6's own loading steps (its progress object, MM6.exe 0x438C30 / 0x438D20), so it is exact for
  every load: a saved game, a new game, going to another map. [Display] NewLoadScreen = 0 in MM6_DX9.ini: MM6's own.
- Made in code - nothing new taken from the game's or anyone's files; the picture is the one MM6 itself loads.

==== v9.47 - the title screen made for a wide window; MM6 DX9's revision on it ====
- MM6's own title picture now fills a wide window by itself: a little of its sky at the top and of the snow at the
  bottom is left out (the logo and the figures stay whole) and it is drawn a little wider (x1.19 at 16:9) - no
  mirrored copies, no blur, the whole window the painting. Only windows wider than about 16:9 get the soft backdrop at
  their far sides. The new buttons sit on the painted ones as before.
- The title screen shows MM6 DX9's revision at its bottom right ("MM6 DX9 v9.47").

==== v9.46 - PlaceItemsVertically rebuilt ====
- PlaceItemsVertically (GrayFace's, MM6.ini, 1 by default; from his read-me and MM6.exe): what the game puts into a
  backpack (picked up, bought, given) goes into the first place that fits down the columns, left to right - the
  backpack fills like MM7's and MM8's, small things stacking up in a column - instead of along the rows.

==== v9.45 - FixMovement rebuilt; the title screen without mirrored copies ====
- FixMovement (GrayFace's, MM6.ini, 1 by default; from his read-me and MM6.exe, not his code): each frame MM6 moves
  the party by its direction times the frame's distance, rounded down to whole units per axis - the part below a
  unit was lost every frame (a slower, uneven walk, worse the higher the frame rate) and always rounded towards minus,
  so one direction lost more than the other (strafes drifted). Those four multiplies (indoors and outdoors) now keep
  the part below a unit and hand it on to the next frame: walking and strafing at their real speed, straight.
- The title screen: the Enhancer's 16:9 painting is no longer used - its sides were mirrored copies of the picture
  (an extra "M" and "T" left of the logo, the riders and the gems twice on the right). Now MM6's own title screen is
  in the middle at full height, and beside it the same picture, heavily blurred and darkened, fills the window with a
  soft shadow along the picture's edges - the way modern games show a 4:3 picture wide. ([Display] TitlePainting = 1
  in MM6_DX9.ini: the painting as before.)

==== v9.44 - walking around no longer stutters ====
- What made moving so much worse than standing still, found in the 3D world's grass and moving things:
  - the whole kept meadow (up to a million triangles of grass) was made again and sent to the graphics card whenever
    the NUMBER of decorations near you changed - that happens with nearly every step. Walking through a meadow
    rebuilt it several times a second. It no longer looks at that.
  - and it was made again every 512 units walked (about every 0.7 s running): now every 1536 units, made a step wider
    so it still reaches your full grass distance ahead in between
  - the waves, reeds, fish and the swaying grass near you were made again every frame once you had moved 48 units
    (running moves about 40 a frame): now at 320 - they are made 30 times a second anyway and reach far past that
  Moving should now cost about what standing still does.

==== v9.43 - more of GrayFace's patch rebuilt (from his read-me and MM6.exe, not his code) ====
- BlasterRecovery (MM6.ini, 5 by default): the least recovery of a bow shot and of a blaster attack (MM6 let it
  reach 0 - shooting as fast as the frames came)
- MouseLookFly (MM6.ini, 1): while flying with mouse look, moving forward climbs when you look up and sinks when you
  look down
- NoDeathMovie (0): the death movie left out
- NoIntro (0) / NoIntroLogos (0): the intro movie (and the logos) left out at the start
- WinScreenDelay (500 ms; MM6: 5 seconds): how long the winning screen ignores input
- NoPlayerSwap (1): Ctrl + click on a portrait no longer swaps characters between slots
- ReputationNumber (1): the stats screen shows the reputation's number with its name
- KeepEmptyWands (1): a wand that runs out breaks and stays instead of disappearing
- FixConditionPriorities (1): the faces show the most severe condition (Eradicated, Dead, Stoned, Unconscious,
  Paralyzed, Asleep, Weak, Cursed, diseases and poisons from the worst, Insane, Drunk, Afraid); stats keep MM6's order
- TurnBasedSpeed / TurnBasedPartySpeed (1): in turn-based combat the monsters' turn / the party's walking runs that many
  times as fast
- Load Game: only the marble Delete button - the extra "Delete save (Del)" box under the screen and the "(Del)" under
  the button are gone (the Del key still deletes)
  Each is written in MM6_DX9_patch.log.

==== v9.42 - the party runs again (AlwaysRun) ====
- Walking and strafing were slow because the party never ran. MM6.exe (1.2, as GOG ships it) has Mok's running code
  built in, but it runs only when a switch in MM6.exe's memory is set - and only GrayFace's MM6patch.dll set it. MM6
  DX9's patch now does: AlwaysRun (MM6.ini, 1 by default as in GrayFace's patch) - the party runs, Shift walks;
  strafing is twice as fast with it. CapsLockToggleRun = 1: Caps Lock turns running / walking around (off by default;
  Caps Lock also toggles mouse look unless CapsLockToggleMouseLook = 0).

==== v9.41 - GrayFace's mouse look rebuilt: his sensitivity, his keys, no easing behind the hand ====
- Rebuilt from GrayFace's read-me and MM6.ini descriptions (not his code), on top of v9.40 (the look put into MM6's
  facing on MM6's own thread, nothing lost):
  - his sensitivity: MM6.ini MouseSensitivityX / MouseSensitivityY (35 by default, Y = X when not set, negative Y
    turns up / down round) and MouseSensitivityDirectMul, by his own formula (tied to Valorant's: MouseSensitivityX x
    DirectMul / 64 of MM6's steps per mouse count) - with the default 35 the view turns about 1.7 times as far per
    mouse movement as MM6 DX9's own did (it was slow, which felt held back too). MM6_DX9.ini MouseLookSpeed on top.
  - his keys: MouseLookChangeKey (middle button), MouseLookTempKey (held), MouseLookPermKey, CapsLockToggleMouseLook,
    MouseLookUseAltMode, MouseLookWhileRightClick - all read from MM6.ini as he named them
  - no easing: RTX mode eased the view after the mouse (LookSmoothing, 30 ms) - the view trailed the hand. While the
    mouse or the stick looks around, the view is now exactly where the hand puts it, as in his mouse look.
  The render log names the sensitivity in use ("Mouse look: GrayFace's sensitivity ...").

==== v9.40 - looking around no longer loses part of every mouse / stick movement ====
- The real cause of the stuck, held-back looking around: MM6's party movement reads the party's facing and look angle
  at the start of each frame and writes them back at its end. MM6 DX9's mouse look (and the controller's right stick)
  wrote the facing from its own thread at any moment - every bit of movement that came between MM6's read and MM6's
  write was thrown away by MM6's write. A changing share of each movement was lost, frame by frame: the view lagged,
  stuck and jumped, as if held in place. (GrayFace's mouse look worked inside MM6's own frame, so it never had this.)
  Now the mouse and the stick only hand their movement to MM6 DX9's patch, which puts it into MM6's facing on MM6's
  own thread right before MM6's movement runs: nothing is lost, the part smaller than one of MM6's steps is kept for
  the next frame, and the 3D world shows the exact view. MM6_DX9_patch.log: "mouse / controller look: put into MM6's
  facing on MM6's own thread".

==== v9.39 - looking around freely: a real camera turn up and down, and much further ====
- Looking up and down only slid the picture up and down (the horizon moved, the camera never tilted) and stopped at
  35 degrees - looking around felt held inside a flat picture, not free. Now, in the game view over the whole window,
  looking up and down turns the camera for real (towers lean over you as you look up, you see your feet looking down),
  out to 81 degrees up and down, with the mouse and with the controller's right stick alike. The clicks follow the
  same camera. The controller's look now also gets the finer-than-MM6's view the mouse got in v9.32.
  [Display] RealTilt = 0 in MM6_DX9.ini: the slide as before; [Controls] MouseLookMaxPitch (460 = 81 degrees).

==== v9.38 - smooth motion (what GrayFace's patch did for turning and moving, rebuilt) ====
- MM6 times everything - its frames, turning, walking, monsters - with Windows' GetTickCount, which only moves every
  15.6 ms. MM6 waits for its next tick of that clock between frames, so its frames could only start on those 15.6 ms
  steps, and how far the view turned or the party walked in one frame jumped between one, two or three steps' worth -
  a judder at any frame rate, worst with the controller and the turn keys. GrayFace's patch dealt with MM6's clock and
  turning; MM6 DX9's own patch now does it, written from what MM6 does (not his code):
  - MM6's clock is answered from the precise performance counter (to the microsecond), double speed included
  - MM6's frame timer is written anew: the same whole ticks as MM6's for everything that counts them, and each frame's
    exact time for the party's turning and the monsters' and missiles' moving (a frame of 2.4 ticks was 2, the next 3)
  - TurnSpeedNormal / TurnSpeedDouble (MM6.ini, percent, 100 / 120 as in GrayFace's patch; on the settings page):
    how fast the keys and the controller turn; now really used
  MM6.ini [Settings] SmoothMotion = 0 puts MM6's own frame timer back.

==== v9.37 - what doesn't change is no longer sent to RTX Remix every frame ====
- Your v9.36 MM6_DX9_perf.log: still 45 MB of vertices sent from memory every frame (about 900 MB a second through
  RTX Remix's bridge at 20 frames a second) - buildings, 3D objects and other lists drawn straight from memory, the
  same every frame. Now every list of 3000 vertices or more is fingerprinted each frame and, while it stays the same,
  drawn from a vertex buffer kept on the graphics card; only what really changes from frame to frame is still sent.
  The performance log has a new line counting both. [Display] AutoKeep = 0 in MM6_DX9.ini: as before.

==== v9.36 - looking around no longer rebuilds the waves, reeds, fish and swaying grass every frame ====
- Your MM6_DX9_perf.log: 17 - 26 frames a second, almost all of each frame RTX Remix's, and 40 - 53 MB of new
  geometry handed to it every frame. The moving things - the waves, the reeds, the fish and the swaying grass near you -
  are only made for what is in view, and were made again as soon as the view had turned 2 degrees: while the mouse
  moved, every frame, and RTX Remix had to take all of it in as new geometry each time. Now they are made for a wider
  view than the picture's (about 19 degrees more each side), and made again only 30 times a second or when the view
  has turned past that margin - looking around costs about what standing still does.

==== v9.35 - turning no longer rebuilds the meadow ====
- The real grass far around you (up to a million triangles with Grass distance "Very far") is made once and kept on
  the graphics card - but it was made again whenever the eye crossed a 128-unit line. MM6's eye sits a little behind
  the party, so just turning on the spot swung it over those lines: the whole meadow was rebuilt and sent to the card
  several times a second while looking around, and the game dropped to about 12 - 27 frames a second (your v9.33 render
  log). Now it is made again only when the party has walked 512 units, by where the party stands.

==== v9.34 - no more "GrayFace" in the logs and settings ====
- Your v9.33 logs show MM6 DX9's own patch running as MM6DX9.dll (MM6.exe loads it; no MM6patch.dll used). The render
  log still said things like "GrayFace takes the mouse" and "GrayFace's 4:3 box" - old wording from when GrayFace's
  patch did that job, not his code running. Those lines and the settings pages' texts now name what really does it.

==== v9.33 - MM6DX9.dll put in place by ddraw.dll itself, however the game is started ====
- v9.32 only made MM6DX9.dll when the game was started with launch.exe - started from MM6.exe, GOG Galaxy or a
  shortcut, it never appeared. Now ddraw.dll carries MM6 DX9's patch inside itself and, before MM6.exe's own start
  code runs, writes MM6DX9.dll next to MM6.exe (when it is missing or different), points MM6.exe at it, and moves
  GrayFace's MM6patch.dll aside (MM6patch.dll.grayface - MMExtension would otherwise load it by name and run its
  code). launch.exe does the same at its very start, and also changes MM6.exe's file so it loads MM6DX9.dll.
  MM6_DX9_render.log says what was done ("MM6 DX9 Patch: version 9.33 in use (MM6DX9.dll ...)").
- Start launch.exe once after unpacking (it puts the new ddraw.dll in); after that any way of starting works.

==== v9.32 - no MM6patch.dll at all any more; looking around smooth; more memory; two fixes that never went in ====
- MM6 DX9's own patch was a rebuild, but it still had GrayFace's file name, MM6patch.dll (MM6.exe loads a DLL by
  that name at its start). So deleting "the GrayFace patch" deleted MM6 DX9's own patch, MMExtension and the whole
  MM6 DX9 picture with it - the game came up as the bare 1996 game. Now launch.exe changes MM6.exe to load
  MM6DX9.dll instead (one text in MM6.exe, "MM6patch.dll" -> "MM6DX9.dll"; a copy of MM6.exe is kept once as
  MM6.exe.patchname.bak) and writes MM6 DX9's patch under that name. No file called MM6patch.dll is used or needed:
  GrayFace's is moved aside (MM6patch.dll.grayface - you can delete it), an old MM6 DX9 copy under that name is
  removed. Start the game once with launch.exe; after that MM6.exe finds MM6DX9.dll by itself.
- MM6 itself turns the view in steps: its "turn delta", which it picks by the computer's speed, is 1/32 of a turn
  (about 11 degrees) on any computer today, and it rounds the view to those steps again whenever its options close.
  GrayFace's patch set it to smooth; with MM6 DX9's own patch it was back to the steps - turning with the keys and the
  controller jumped, and mouse look was knocked back to the steps. MM6 DX9's patch now sets it to smooth
  (MM6.ini [Settings] SmoothTurn = 0 gives MM6's own choice back).
- Mouse look: MM6 keeps the view in whole steps of 1/2048 of a turn (up and down the same); small, slow mouse moves
  went in little visible ticks. The 3D world is now drawn at the exact view the mouse asked for (as long as MM6 agrees
  with it to the step).
- More memory, the hacky way (on top of v9.31's 256 MB block and Large Address Aware):
  - Windows' low-fragmentation heap on every heap of the game, and on each one MM6 makes later - fewer holes in MM6's
    memory after hours of loading maps and pictures
  - the first 512 MB of the game's memory are kept in RAM (not paged out when another program wants memory - no hitch
    when you come back to the game or turn to a part of the map you haven't seen for a while). MM6.ini [Settings]
    KeepInRamMB (0 = left to Windows, up to 2048)
  - the 3D world keeps up to 1000 MB of textures between maps (was 700) - fewer textures made again when you enter a
    map you've been to ([Display] TextureBudgetMB)
- Two of the game fixes never went in (your MM6_DX9_patch.log of v9.31 said "left as MM6 has it"): monsters' Paralyze
  on the party (the patch checked MM6's code one byte off) and the turn-based clock (the patch compared MM6's number in
  a way that never matched). Both are in now. The log's Scholar line also read "+5 4.24e-314xperience" - fixed.
- Crashes in code that belongs to no DLL (as your v9.30 crash log, at 002903FE - most likely in code a mod put into
  memory) are now written into MM6_DX9_patch.log too, with the calls that led there and the DLL each belongs to.

==== v9.31 - GrayFace's patch completely off; moved keys and controller buttons work; more memory for MM6 ====
- GrayFace's MM6patch.dll is never used any more. launch.exe always puts MM6 DX9's own MM6patch.dll in; a GrayFace
  MM6patch.dll found in the game folder (a reinstall, a copy put back by hand) is moved aside to MM6patch.dll.grayface
  and never loaded. Gone: the "Patch in use" setting, [General] OwnPatch, the switch back to GrayFace's after a crash,
  and the offer to download GrayFace's patch on a first start. If launch.exe can't write the DLL it now says so in a
  message box (most often an MM6.exe still running - close it in Task Manager).
- Moved keys: the keys you set on MM6 DX9's keyboard page (MM6.ini [Controls], e.g. W A S D for moving) did nothing
  with MM6 DX9's own patch - only GrayFace's patch read them. MM6 DX9's patch now does: the game's held keys (moving,
  turning, running, looking, flying) and its pressed keys (menus, attack, spells...) both follow them. The controller's
  buttons press the moved keys too, so they work again as well. A command's old key keeps working unless you put
  another command on it; typing names is not changed.
- Arrow keys strafe (AlwaysStrafe) now really is on when the settings page shows it on (the patch had it off until it
  was set by hand). The settings page also shows the right quick save key (F11).
- More memory: MM6 keeps its maps, pictures, monsters and sounds in one block of memory it takes at its start - only
  about 25 MB in the original game; when that block is full MM6 stops with "out of memory". MM6 DX9's patch makes it
  256 MB (MM6.ini [Settings] MemoryPoolMB, up to 1024; it takes less by itself if Windows can't give that much in one
  piece). MM6.exe is also still marked "large address aware" by launch.exe (4 GB instead of 2 GB for the whole game).
  Both are written in MM6_DX9_patch.log.

==== v9.30 - MM6 DX9's own patch back on (with all its fixes); one buoy ====
- GrayFace's MM6patch.dll was back in your game: launch.exe puts GrayFace's back by itself when the game crashes with
  MM6 DX9's patch, and one crash at some point (from anything) had done that for good - MM6_DX9_patch.log was left
  from an older run. Now MM6 DX9's patch is switched on again once, and only 3 crashing starts in a row put
  GrayFace's back (each one is noted in MM6_DX9_launch.log; a normal start clears the count). launch.exe also moves an old copy aside
  (MM6patch.dll.old) when it can't simply be overwritten, and says why in MM6_DX9_launch.log if even that fails
  (most often: an MM6.exe still running in the background - close it in Task Manager). The patch now writes its
  version at the top of MM6_DX9_patch.log, and MM6_DX9_render.log says plainly when an old copy is in use.
  Always start the game with launch.exe after updating.
- The buoy: v9.29's new 3D buoy is gone again - MM6 DX9 already draws MM6's bell buoy as a round 3D body from its own
  picture (since 7.36), so there were two.

==== v9.29 - MM6 DX9's own 3D boulders and more props ====
- MM6's 14 flat rock pictures and both sea rocks are real 3D boulders now - each its own lumpy shape (made from its
  own seed, so no two match), sized from its picture, sunk a little into the ground (sea rocks deeper, into the
  water), with a new granite texture with lichen patches.
- More props in 3D: the Corinthian column, the unlit brazier (with embers), the bone cage (an iron cage), the sword in
  the stone (and the stone after the sword is taken), and the buoy (red and white, on the water).
  MM6_DX9.ini [Display] Objects3D = 0: MM6's flat pictures again.

==== v9.28 - MM6 DX9's own 3D props ====
- 17 more of MM6's flat pictures are real 3D objects now, modelled for MM6 DX9 (free to share): the bucket (with
  water in it), the flour sack and both bags, the cauldron on its legs, the three urns, both groups of pottery, the
  basket of apples, the stack of hay bales, both tree stumps (with roots), the food bowl, the goblet and the coil of
  rope. Sized from MM6's own pictures, turned the way the map has them. New textures for them (clay, sackcloth,
  straw, bark, tree rings, wicker, rope) are in MM6_DX9_Data\Textures\mm6dx9.bitmaps.lod.
  MM6_DX9.ini [Display] Objects3D = 0: MM6's flat pictures again (all 3D objects).

==== v9.27 - MM6 DX9's own HD ground and water ====
- New high-resolution ground and water, made for MM6 DX9 (from noise and shapes, nothing taken from anyone's art, so
  it can be shared): 512 x 512 seamless pictures in place of MM6's 128 x 128 tiles, under MM6's own tile names -
  grass (with a few wild flowers), tropical grass, swamp (with mossy wet patches), dirt (with pebbles), cracked
  earth, cobblestones, sand (wind ripples), snow, lava (glowing cracks), volcanic ash, and both kinds of water.
  Each keeps the average colour of the tile it replaces, so every map keeps its look and the minimap still matches.
  The shore and blend tiles stay MM6's own (their cyan marks tell the game where the water is).
  They are in MM6_DX9_Data\Textures\mm6dx9.bitmaps.lod (launch.exe puts it there). MM6_DX9.ini [Display] OwnHD = 1
  goes back to MM6's tiles (upscaled).

==== v9.26 - MM6 DX9's own patch, part 25: turn-based time ====
- A turn-based round moves the clock half as far as before - as far as the same recovery takes in real time. MM6
  keeps recovery in game-time ticks (the delay x 2.13), so a 100-point round is 213 ticks of real-time play, but the
  turn-based round added 427 - twice as much: buffs ran out and days went by twice as fast in turn-based fights.
  MM6.ini [Settings] FixTurnBasedTime = 0: as MM6 had it.
- v9.25's Rest-screen waiting now takes the right amount off recovery (recovery counts game-time ticks, 256 to a
  minute - v9.25 took 60 a minute; any wait still clears an ordinary recovery).
- Looked at and found already right in this MM6.exe (1.2): unconscious (or otherwise unable) characters can't
  identify, repair or sell in shops - MM6's shop item screen (0x4A4CA0) checks first and says the character is in no
  condition to.

==== v9.25 - MM6 DX9's own patch, part 24: waiting lets characters recover ====
- Waiting on the Rest screen (Wait 5 minutes, Wait 1 hour, Wait until dawn) now lets characters recover - MM6 moved
  the clock but left everyone's recovery where it was, so after waiting an hour a character could still be "not
  ready". Each 6-minute step of the wait now takes the time off every character's recovery too. MM6.ini [Settings]
  FixRestWaitRecovery = 0: as MM6 had it.

==== v9.24 - MM6 DX9's own patch, part 23: the item spell screen pauses ====
- The game is paused while the item screen of Enchant Item (and the other spells cast on an item) is open - MM6
  let monsters keep attacking while you chose the item. It resumes when that screen closes. MM6.ini [Settings]
  FixEnchantItemPause = 0: as MM6 had it.
- Looked at and found already right in this MM6.exe (1.2), so nothing changed: Charm's durations (3 / 6 / 12
  minutes per skill point, as Spells.txt says, and the buff is set with exactly that), and the party aiming at
  dying monsters (MM6's target finder 0x42A430 and its "can be hit" check 0x409170 both skip dying, dead and removed
  monsters).

==== v9.23 - MM6 DX9's own patch, part 22: duration text ====
- Durations (spell buffs and the like) read correctly when they're a day or longer. MM6 left minutes out once there
  were days, but put seconds in whenever there were no hours, so "1 day 5 minutes 30 seconds" read "1 day 30
  seconds". Now seconds are left out with days too, as minutes are. MM6.ini [Settings] FixBuffTimeText = 0: as MM6
  had it.

==== v9.22 - MM6 DX9's own patch, part 21: Starburst / Meteor Shower range, skipping movies, shops ====
- Starburst and Meteor Shower no longer come down on a monster beyond arrow range (5120, the distance MM6's own
  attack uses to find a target) - MM6 let them hit anything in view. With a monster that far targeted, the spell
  falls in front of the party, as when nothing is targeted. MM6.ini [Settings] FixStarburst = 0: as MM6 had it.
- Esc skips the ending movies and the intro on the very first start - MM6 ignored Esc until an options flag it sets
  later. FixMovieSkip = 0: as MM6 had it.
- Clicking in a shop's identify / repair / sell screen with no character selected does nothing now - MM6 used a
  character pointer from before the start of its list (an out-of-bounds read). FixShopNoPlayer = 0: as MM6 had it.

==== v9.21 - MM6 DX9's own patch, part 20: dual wielding, Armsmaster / Weaponsmaster ====
- Dual wielding works: a weapon in the second hand no longer slows the character down twice. MM6 took the slower of
  the two weapons and then added the second weapon's recovery again on top, as if it were a shield, so two weapons
  were much slower than one. Now the slower weapon's recovery is the recovery. Shields are unchanged. MM6.ini
  [Settings] FixDualWeaponsRecovery = 0: as MM6 had it.
- The Armsmaster (+2) and Weaponsmaster (+3) followers now speed up attacks too - MM6 added their bonus to weapon
  skill everywhere except the attack delay, which read the bare skill. FixWeaponNPCDelay = 0: as MM6 had it.

==== v9.20 - MM6 DX9's own patch, part 19: the game pauses for the Town Portal list ====
- The game is paused while the Town Portal town list is open - MM6 let monsters keep attacking while you chose.
  It resumes when a town is picked or the list is closed. MM6.ini [Settings] FixTownPortalPause = 0: as MM6 had it.

==== v9.19 - MM6 DX9's own patch, part 18: selection on hits, video volume ====
- A character hit by a monster no longer loses the selection when its Endurance took the hit recovery away
  completely - MM6 moved the selection to the next character on every hit. MM6.ini [Settings] FixHitSwitch = 0: as
  MM6 had it.
- Videos (the intro, the end, the Smacker clips in houses) play at the Sound volume from the options instead of at
  full loudness. FixSmackVolume = 0: as MM6 had it.

==== v9.18 - MM6 DX9's own patch, part 17: chests with no one ready ====
- Chests open when every character is still recovering - MM6 did nothing until someone was ready. Now the first
  character able to act (not asleep, paralyzed, unconscious...) is selected, as if you'd clicked its portrait, and
  opens the chest: it takes the items and faces any trap. It still can't attack or read a scroll until it has
  recovered. MM6.ini [Settings] FixChestNoPlayer = 0: as MM6 had it.

==== v9.17 - MM6 DX9's own patch, part 16: fountains with no one ready ====
- With no character ready (everyone recovering), fountains, wells and other events could be used over and over.
  MM6 picks a random character for such an event, but picked a new one for every step: it asked one character
  whether it had already drunk and gave the drink, and the "has drunk" mark, to another. Now one random character
  is picked for the whole event. MM6.ini [Settings] FixEvtNoPlayer = 0: as MM6 had it.

==== v9.16 - MM6 DX9's own patch, part 15: weapon enchantments meet resistances ====
- A weapon's or arrow's elemental enchantment (of Cold / Frost / Ice, of Sparks / Lightning / Thunderbolts, of Fire /
  Flame / Infernos, of Poison / Venom / Acid, of the Dragon) now goes through the monster's resistance to that
  element. MM6 took the enchantment's damage straight off the monster's hit points, so a fire-proof monster took full
  damage from a Sword of Infernos. Monsters that resist an element now take less from it, and immune ones none; the
  weapon's own physical damage is unchanged. MM6.ini [Settings] FixEnchantResist = 0: as MM6 had it.

==== v9.15 - MM6 DX9's own patch, part 14: monsters' Paralyze, Finger of Death experience ====
- Monsters' Paralyze works now. MM6 had two gaps: a monster "casting" Paralyze did nothing at all (its spell switch
  sent spell 86 nowhere), and the spell's bolt only knew what to do when it hit a monster. Now a monster fires it
  like its other bolt spells, and a character it hits gets MM6's own paralyze effect (the one monsters with a
  paralyzing touch use, with its own chance to resist). MM6.ini [Settings] FixParalyze = 0: as MM6 had it.
- Finger of Death kills give experience. Its kill called MM6's monster death directly and skipped the experience
  every other kill gives; now the same experience (the monster's Monsters.txt value, shared out as MM6 does) is given
  first. FixFingerOfDeath = 0: as MM6 had it.

==== v9.14 - MM6 DX9's own patch, part 13: the Quick Spell key's spell point check ====
- The Quick Spell key checked spell points against the wrong school for the last spell of every school (Incinerate,
  Starburst, Lloyd's Beacon, Mass Distortion, Resurrection, Telekinesis, Power Cure, Divine Intervention, Dark
  Containment): MM6 read the next school's mastery, so the key could refuse one of these spells with enough points,
  or try it without them. Now it checks the spell's own school. MM6.ini [Settings] FixQuickSpellCost = 0: as MM6 had it.
- Looked at and left for now: Charm's durations - MM6.exe sets 3 / 6 / 12 minutes per skill point, as Spells.txt
  says, so whatever was wrong is where the duration is used, not yet found; monsters' Paralyze - the code that puts
  a spell's effect on its target is not yet found.

==== v9.13 - MM6 DX9's own patch, part 12: recovering characters reading scrolls ====
- A character still recovering can't read a scroll any more - MM6 let it read one after another, each a free spell.
  It gets MM6's own "can't do that" sound and the scroll stays on the cursor. Turn-based mode is left as MM6 has it.
  MM6.ini [Settings] FixInfiniteScrolls = 0: as MM6 had it.
- Looked at and left for now (not changed, so nothing about them is different): enchanted weapons and resistances -
  MM6.exe's melee damage (0x47E410) adds no element at all, so the enchantment's damage comes from somewhere not yet
  found; Finger of Death's experience - its kills go through the same code that gives experience for every other
  spell, so what stops it is elsewhere too. Both stay on the list.

==== v9.12 - MM6 DX9's own patch, part 11: "of Recovery", recovering characters attacking ====
- The "of Recovery" enchantment works now - MM6 never looked at it. While a character wears an unbroken "of
  Recovery" item, every recovery it gets (attacking, casting, being hit) is 10 % shorter. MM6.ini [Settings]
  IncreaseRecoveryRateStrength sets the percentage (0 - 100); FixRecoveryEnchant = 0: as MM6 had it.
- A character still recovering can't attack any more. MM6's attack key only asked whether someone was selected, so
  clicking a recovering character's portrait and pressing attack let it hit again at once. Now the next ready
  character is selected and attacks instead; if nobody is ready, nothing happens. Turn-based mode is left as MM6 has
  it. FixInactivePlayersActing = 0: as MM6 had it.

==== v9.11 - MM6 DX9's own patch, part 10: Town Portal, area spells ====
- Town Portal at Master no longer costs the caster's turn when the town list is closed without picking a town: the
  recovery is given when a town is picked (the 20 spell points were already taken only then). The extra save it made
  on the way is gone too (MM6 saved twice when going to another map, and once even for the map the party was on).
  Turn-based mode is left as MM6 has it. MM6.ini [Settings] FixTownPortal = 0: as MM6 had it. MM6_DX9_patch.log
  says "Town Portal: town picked" each time the recovery is given.
- Area spells (Fireball, Meteor Shower, Inferno's blasts...) now hurt paralyzed monsters - MM6 left them unhurt.
  Stoned, dying and dead monsters are still skipped. FixAOEParalyzed = 0: as MM6 had it.

MM6 DX9's own patch now (everything written from scratch, none of GrayFace's code; GrayFace's map-fix archives read):
  keys and features: quick save / load, inventory, character screen, autorun, double speed, mouse wheel fly,
    AlwaysStrafe, music from MP3 / WAV, extra LOD archives (mods, map fixes), ExeMods (MMExtension), no CD check,
    the mouse over the whole window, crash records
  game fixes: Water Walk drain, stronger buffs, the Scholar's bonus, monsters' spell damage kinds, the condition
    cures' time limits, spell costs, Town Portal's turn, area spells on paralyzed monsters, "of Recovery",
    recovering characters attacking - each with its own MM6.ini switch
  map fixes: GrayFace's "00 patch.games.lod" and the other "00 patch" archives
  Still to come: weapon enchantments against resistances, Charm durations, monsters' Paralyze, Finger of Death
    experience, inactive characters using scrolls and fountains - each is new game code rather than a wrong
    number in MM6.exe, and each will come with its own switch and log line.

==== v9.10 - MM6 DX9's own patch, part 9: spell costs from Spells.txt ====
- Spells cost what MM6.exe's own table says, not Data\Spells.txt - the two differ for Static Charge alone (2 points
  at Expert in MM6.exe, 1 in Spells.txt). Once the game has read Spells.txt its costs are the ones used, so Static
  Charge costs 1 at Expert, and a mod's Spells.txt changes costs as it means to. MM6.ini [Settings]
  SpellCostsFromTxt = 0: as MM6 had it. MM6_DX9_patch.log says how many costs changed (1 with the game's own file).

MM6 DX9's own patch now (everything written from scratch, none of GrayFace's code; GrayFace's map-fix archives read):
  keys and features: quick save / load, inventory, character screen, autorun, double speed, mouse wheel fly,
    AlwaysStrafe, music from MP3 / WAV, extra LOD archives (mods, map fixes), ExeMods (MMExtension), no CD check,
    the mouse over the whole window, crash records
  game fixes: Water Walk drain, stronger buffs, the Scholar's bonus, monsters' spell damage kinds, the condition
    cures' time limits, spell costs - each with its own MM6.ini switch
  map fixes: GrayFace's "00 patch.games.lod" and the other "00 patch" archives
  not (yet) rebuilt: GrayFace's other code fixes (about 130 - dual-wield recovery, monsters' Paralyze, Finger of
    Death's experience, shops and blasters, turn-based timing and the rest)

==== v9.09 - MM6 DX9's own patch, part 8: the condition cures ====
- Resurrection, Cure Paralysis, Cure Insanity, Cure Weakness, Cure Poison and Cure Disease cured a condition up to
  3 hours old per skill point at Expert and 3 days at Master - three times what MM6's other cures (Stone to Flesh,
  Remove Curse, Raise Dead) allow and their descriptions say. Now 1 hour / 1 day per skill point; Normal unchanged.
  MM6.ini [Settings] FixConditionSpells = 0: as MM6 had it.

==== v9.08 - MM6 DX9's own patch, part 7: monsters' spells ====
- Every spell a monster cast at the party did Fire damage: where MM6 picks the kind of a monster's hit it gave its
  spell the attack's number, 2 - Fire. A monster's spell now does its own kind of damage (Spells.txt: Lightning Bolt
  electric, Ice Bolt cold, Poison Spray poison, Mind Blast magic ...), so the matching resistances protect against it.
  MM6.ini [Settings] FixMonsterSpells = 0: as MM6 had it.

==== v9.07 - RTX Remix install: the right build, right next to MM6.exe ====
- launch.exe takes RTX Remix's build "for x86 games" (MM6 is a 32-bit game) - the release, never the debug, arm64 or
  x64 builds NVIDIA publishes beside it - and puts it right next to MM6.exe: its d3d9.dll beside MM6.exe and its
  .trex folder (the bridge and the runtime) there too.
- A game in a protected folder (Program Files - GOG, Steam): Windows asks once for administrator rights, for the
  RTX Remix copy alone; the files then land next to MM6.exe all the same.
- "Installed" now means the whole of it is there (d3d9.dll and the .trex runtime) - a lone d3d9.dll without .trex
  (as on a fresh GOG install) is completed.
- MM6 DX9's own DLLs - ddraw.dll, dxwrapper.dll (Direct3D 9) and MM6patch.dll - are written next to MM6.exe on every
  start, as before.

==== v9.06 - MM6 DX9's own patch, part 6: more game fixes ====
- A stronger buff could not be cast while a weaker one lasting longer was on (Bless, Stoneskin, resistances ...):
  MM6 kept whichever ran out later. Now the more powerful one takes its place (a weaker, shorter one is still not
  cast over a stronger one). MM6.ini [Settings] FixStrongerBuffs = 0: as MM6 had it.
- A Scholar in the party gave no experience bonus - MM6 never asked for him when sharing out kill experience. Now
  +5 %, with the other teachers' bonuses as before. FixScholar = 0: as MM6 had it.

==== v9.05 - MM6 DX9's own patch, part 5: game fixes begin ====
- Water Walk took its caster's spell point every 5 minutes instead of every 20 (MM6's regeneration runs every 5
  minutes and charged it each time). Now every 20. MM6.ini [Settings] FixWaterWalkManaDrain = 0: as MM6 had it.
- Map fixes: GrayFace's "00 patch.games.lod" (chests, doors, events of many maps) is read by MM6 DX9's own patch
  since 9.00 - those fixes are in.

==== v9.04 - MM6 DX9's own look, part 4: wall torches ====
- The wall torches in dungeons and castles as MM6 DX9's own 3D models: an iron plate on the wall, a bracket with its
  brace out to an iron ring, the torch's wooden handle leaning out a little and its pitch-soaked wrap - the bracket as
  long as the torch stands off its wall (MM6's 0 - 40), turned to face out of the wall.
- Their flames: ten flickering flame pictures of MM6 DX9's own (MM6 has none of a torch's flame alone), burning on
  the wrap in step with MM6's torch animation. MM6's unlit torches keep their picture.

==== v9.03 - MM6 DX9's own look, part 3: ships, fountains, cook fires; own textures ====
All made for MM6 DX9 (assetgen\objects.py, assetgen\textures.py) - free to share; MM6_DX9_Data\Objects and Textures.
- The ships in the harbours: a three-masted sailing ship (round hull of dark planks, a deck, stern castle and cabin,
  forecastle, masts with yards and six sails full of wind, a bowsprit and its stay, shrouds, a flag on each mast),
  MM6's size for them (about 2300 long), turned as MM6 turns them, sitting on the water.
- The fountain statues (New Sorpigal's square): a two-bowl marble fountain on a plinth, water standing in both bowls
  and eight streams falling from the lower bowl's lips (the water drawn moving).
- The cook fires: a ring of fieldstones, a wooden tripod, an iron kettle on its chain - MM6's own flame burning in it.
- Barrels and kegs at MM6's own sizes now (the barrel 90 x 117, the keg 65 x 89 with a tap), with iron hoops.
- MM6 DX9's own textures (MM6_DX9_Data\Textures\mm6dx9.bitmaps.lod): hull and deck planks, sail canvas, a flag,
  iron, fieldstones, marble, wood - 512 x 512, made from noise and shapes.

==== v9.02 - MM6 DX9's own look, part 2: real roofs on every building, barrels and kegs ====
- Every outdoor building's roofs (all towns, all maps) are made real from MM6's own geometry - no Enhancer files:
  the eaves carried out past the walls (the same shingles running on; hip corners and round roofs meet without gaps),
  thickness with a timber underside you see from below, fascia boards round the open edges, a rounded cap along each
  ridge. [Display] RemodelRoofs = 0: MM6's roofs; RoofOverhang = 40, RoofThickness = 10 (world units).
- Fixed: without the Enhancer's files, parts of 16 New Sorpigal buildings (roofs, posts, porches - 1041 faces) were
  left out with nothing in their place. Faces are now only left out when a 3D model really stands there.
- Barrels and kegs as MM6 DX9's own 3D models (staves bulging in the middle, iron hoops, lids; the keg on a trestle),
  in MM6's own wood pictures - MM6_DX9_Data\Objects (made by assetgen\objects.py).

==== v9.01 - RTX Remix installs itself ====
- When RTX Remix's files are not next to MM6.exe (its d3d9.dll and the .trex folder), launch.exe fetches NVIDIA's
  newest RTX Remix runtime from GitHub (github.com/NVIDIAGameWorks/rtx-remix) and puts it in - a small window shows
  the download. Another d3d9.dll there is kept as d3d9.dll.before-remix; rtx.conf, dxvk.conf and user.conf are never
  replaced. Then choose RTX in the settings. MM6_DX9_launch.log says what was done.
  MM6_DX9.ini [General] AutoInstallRemix = 0: never. A failed try is tried again the next day.
- A game in Program Files (GOG, Steam) may need launch.exe run as administrator once for this.

==== v9.00 - MM6 DX9's own patch, part 4: music, extra archives, always strafe ====
MM6 DX9's own MM6patch.dll (written from scratch, none of GrayFace's code) now does the rest of what a game needs
from GrayFace's patch day to day. It reads the same MM6.ini [Settings] lines:
- Music from files: MM6 plays its music from the CD; now track N comes from Music\N.mp3 (or .wav) or Sounds\N.mp3
  (the GOG copy), played through MM6's own sound driver at MM6's music volume. LoudMusic = 1: twice as loud.
  MusicLoopsCount (0 = for ever). PlayMP3 = 0: the CD as before.
- Extra archives: Data\*.games.lod, *.icons.lod, *.bitmaps.lod, *.sprites.lod are looked in before the game's own
  (GrayFace's map fixes "00 patch.games.lod" and the rest, and mods), the later name first.
- AlwaysStrafe = 1: left / right step sideways, Ctrl with them turns.
- Already there: quick save / load, inventory and character screen keys, autorun, double speed, mouse wheel fly,
  ExeMods (MMExtension), no CD check, the mouse over the whole window.
MM6_DX9_patch.log lists what was done (each music track and each extra archive).
MM6 DX9's own patch is tried once more by itself on the next start.

==== v8.99 - MM6 DX9's own look, part 1: sounds, HUD pictures, 3D wildlife ====
Everything here is made for MM6 DX9 itself (from code - assetgen\*.py in the source), nothing taken from the
Graphics Enhancer or the game, so it can be shared freely. launch.exe carries it and writes it to MM6_DX9_Data
next to MM6.exe; it is used before the Enhancer's copies. MM6_DX9.ini [General] EnhancerLook = 1: the Enhancer's
copies (MM6_DX9_Assets) first again.
- Sounds: rain, heavy rain, rain heard indoors (light and heavy), 6 thunder claps, the surf, a river, ducks, two
  bird songs and wing flutters - all made from noise and tones (no recordings). The loops repeat without a seam.
- HUD: new button icons (quests scroll, notes book and quill, map, calendar, campfire, help, quick spell, attack,
  spellbook, helm) with a lit version for the pointer, new minimap magnifiers, and the clock's day / night window
  painted for every 15 minutes (sky colours, sun, moon, stars, clouds, hills) at four times the old detail.
- Wildlife as real 3D models instead of flat pictures: ducks (drake, female, ducklings, bobbing), sparrows (wings
  beating in flight, pecking on the ground), dragonflies (four beating wings), the whale breaching and water lilies
  (some flowering). [Display] Wildlife3D = 0: the old pictures, if the Enhancer's files are there.
- The quick keys from 8.98 as before.

==== v8.98 - quick save / quick load with either patch ====
- Quick save and quick load now work with GrayFace's patch as well as with MM6 DX9's own (the game had gone back to
  GrayFace's patch, where the 8.97 keys were not listened to).
- Quick save: F11, and also MM6.ini's QuickSavesKey (116 = F5). Quick load: QuickLoadKey (119 = F8).
- Every press is written to MM6_DX9_render.log ("MM6 DX9 quick keys: ...") with the screen and the patch in use.
- MM6 DX9's own patch is tried once more by itself on the next start.

==== v8.97 - MM6 DX9's own patch, part 3: quick save and quick load ====
- The quick save key (MM6.ini QuickSavesKey, F11 if not set) saves the game in the game view as "Quicksave hh:mm".
  It only ever uses a save slot that is empty or already holds a quick save - never one of your own saved games.
  Up to QuickSavesCount quick saves are kept (empty slots from the last one down); after that the oldest one is
  written again. If all 40 slots hold your own saves, nothing is saved (noted in MM6_DX9_render.log).
- The quick load key (QuickLoadKey, F8 if not set) loads the newest quick save through MM6's own Load Game.

==== v8.96 - MM6 DX9's own patch, part 2: GrayFace's keys ====
- With MM6 DX9's own patch these now work (the keys as set on the settings' Game tab):
  - Inventory key (I): the current hero's inventory - from the game view or the character screen.
  - Character screen key (~): opens and closes the character screen.
  - Autorun (F3): walks on by itself until you press forward / back, a screen opens or you
    switch to another program.
  - Double speed (F2): the game runs twice as fast, F2 again for normal - no jump either way.
  - Mouse wheel flying: while flying, the wheel takes you up and down (Game tab: Mouse wheel flies).
- Still to come: quick save / quick load (F11 / F8) and several quick saves. MM6 saves into the
  same slots as your own saves, so they come in their own part, made so they can never
  overwrite one of your saves. Until then save with the game's Save menu.
- Switched on by itself once more for the test; a crash still puts GrayFace's back.

==== v8.95 - MM6 DX9's own patch: the crash a few seconds into the game fixed ====
- The crash record showed it: MMExtension expects a proper call at the start of MM6's
  map-script runner (GrayFace's patch has one there); without it only the call's first byte
  was written over MM6's own instruction, and the game jumped into the middle of MM6's
  bounce code when a map's scripts first ran. MM6 DX9's own patch now puts a proper call
  there (which simply does MM6's own first step) before MMExtension loads.
- Switched on by itself once more for the test; a crash still puts GrayFace's back.

==== v8.94 - MM6 DX9's own patch: a precise crash record ====
- With MM6 DX9's own patch the menus and loading work; a few seconds into the game MM6 crashed
  in its own code where thrown items and missiles bounce off building walls (GrayFace's patch
  keeps the game from getting there). The crash logs could not show why. MM6 DX9's own patch
  now writes everything about such a crash into MM6_DX9_patch.log: registers, stack, the
  code and memory involved and MM6's bounce state - enough to make the fix.
- Switched on by itself once more for that; launch.exe still switches back to GrayFace's
  after a crash.

==== v8.93 - MM6 DX9's own patch: the mouse better than GrayFace's ====
- Exact on every screen: a click goes to what is drawn under the cursor - on MM6 DX9's
  redrawn wide screens too (title, game menu, load / save, houses), not GrayFace's plain
  4:3 box mapped over them. The pointer's position and the clicks use the same mapping, so
  hovering and clicking always agree; rounded to the nearest of MM6's points.
- The cursor stays on the game's window while the game is in front - with several monitors
  it no longer slides onto the next screen. Free again as soon as another program is in
  front, the game is minimised or MM6 DX9's menus are open. [Controls]
  KeepCursorInWindow=0 turns it off.

==== v8.92 - MM6 DX9's own patch: the mouse works in MM6's menus ====
- GrayFace's patch handed MM6 its mouse as MM6's own 640x480 points; without it MM6 got the
  screen's points (2560x1440) and every click fell outside its screen - the title menu could
  not be clicked. MM6 DX9 now hands MM6 its 640x480 points itself (window messages and
  GetCursorPos) while its own patch runs. With GrayFace's patch nothing changes.

==== v8.91 - MM6 DX9's own patch: no more "Please insert disk 2" ====
- MM6 itself checks for its second CD at start unless mm6.ini [Settings] use_cd = 0 (GrayFace's
  patch skipped the check). With MM6 DX9's own patch launch.exe sets use_cd = 0 when
  Anims\Anims2.vid is in the game folder - MM6 then plays its videos from there.
- Switched on by itself once more for the test (its last start stopped at the CD question).

==== v8.90 - MM6 DX9's own patch switched on by itself for its first test ====
- The next start uses MM6 DX9's own MM6patch.dll without any setting (once; GrayFace's
  kept as MM6patch.dll.grayface). If that start crashes or MMExtension does not load,
  launch.exe puts GrayFace's back by itself. The Game tab's "Patch in use" switches
  either way afterwards.
- MM6_DX9_launch.log now always says which patch the start used.
- While it is in use GrayFace's keys (F11 quick save, F2, F3...) are not there yet -
  save with the game's Save menu.

==== v8.89 - fix: MM6 DX9's own patch was switched back before it ever ran ====
- Switched on in the settings during a game, it was judged when that game ended (which
  still ran with GrayFace's patch): "it did not run" - and switched back. Now only a game
  that started with MM6 DX9's own patch is checked afterwards.

==== v8.88 - MM6 DX9's own patch: switched in the settings, safe by itself ====
- Game tab, first row "Patch in use": GrayFace's / MM6 DX9's own (testing). No editing of
  MM6_DX9.ini needed; launch.exe swaps the DLL at the next start.
- Automatic safety: if the game crashes with MM6 DX9's own patch, or it could not load
  MMExtension, launch.exe switches back to GrayFace's by itself (noted in
  MM6_DX9_launch.log) - the next start just works again.

==== v8.87 - MM6 DX9's own patch, phase 1 (replacing GrayFace's MM6patch.dll) ====
- MM6 DX9 Patch: MM6 DX9's own MM6patch.dll, written from scratch (none of GrayFace's
  code). Off by default - [General] OwnPatch=1 in MM6_DX9.ini switches to it: launch.exe
  puts GrayFace's aside as MM6patch.dll.grayface and installs MM6 DX9's. OwnPatch=0 puts
  GrayFace's back. Nothing is lost either way.
- Phase 1 does: loading ExeMods (MMExtension, which MM6 DX9's bridge script runs in), and
  DxWrapper's borderless full screen in place of GrayFace's window. MM6_DX9_patch.log says
  what it did.
- Still GrayFace-only (coming in the next phases): quick save / quick load keys and several
  quick saves, double speed, autorun, inventory and character screen keys, always strafe,
  mouse wheel flying, extra LOD archives (Data\*.lod, e.g. GrayFace's own map fixes), MP3
  music, turn-based speed, and the game-rule and bug fixes.
- Phase 1 is for testing: switch it on, play a little, send MM6_DX9_patch.log,
  MM6_DX9_render.log and MM6_DX9_launch.log, then switch back to GrayFace's for playing.

==== v8.86 - GrayFace's patch settings in the settings ====
- New "Game" tab in the marble settings (after World & effects): GrayFace's patch's own
  options from MM6.ini, changed there instead of by hand:
  - Keys (Enter, then press the new key): quick save, quick load, inventory, character
    screen, autorun, double speed.
  - Quick saves kept, arrow keys strafe, mouse wheel flies, turning speed (normal / double
    speed), monsters' and party's speed in turn-based mode, least recovery of blasters and
    bows, shooter mode, paper doll with chests, item info of unconscious heroes, right
    button closes dialogs, location music loops, loud CD music.
  - Del puts a row back to GrayFace's default. Each row explains itself at the bottom.
- The patch reads MM6.ini when the game starts: changes are used from the next start.
- Not on the tab: what MM6 DX9 sets in MM6.ini itself before every start (window and full
  screen, stretching, mouse look and Caps Lock, the intro) - those are on the MM6 DX9 tab.

==== v8.85 - the Graphics Enhancer retired ====
- At the next start launch.exe makes MM6 DX9 stand alone:
  - Everything of the Enhancer MM6 DX9 uses is in MM6_DX9_Assets: HD textures and sprites
    (Textures), grass, reeds and wildlife (World), the 3D buildings and objects (Objects),
    weather and shore sounds (Sounds), HUD and menu pictures (Hud, Menus); every other
    file of its Data folder in MM6_DX9_Assets\Enhancer. Hard links where the drive allows
    (no second copy on the disk).
  - Then the Enhancer's scripts (its loader, menu, title overlay and all MM6GE_ modules),
    its Data files, HD archives and weather files are moved out of the game into
    MM6_DX9_Enhancer_Backup (same folders inside). Nothing is deleted. A file is only moved
    when MM6 DX9's copy of it is there.
  - MM6_DX9_launch.log says how many files were moved / kept.
- Its art and models are DharmaCore's work: they stay on your PC only, in MM6 DX9's folder;
  the MM6 DX9 download does not contain them.
- [General] RestoreEnhancer=1 in MM6_DX9.ini puts every file back (once);
  RemoveEnhancer=0 keeps the Enhancer where it is.
- GrayFace's patch, MMExtension and the separate geometry-fix / limit scripts stay.

==== v8.84 - snowfall and sand storms without the Enhancer ====
- Compared every Graphics Enhancer module with MM6 DX9. The one feature still missing
  without it: weather on the snow and desert maps (they had none - MM6 DX9's own weather
  only made rain, and only on the other maps).
- Snow maps: snow days (about 45 % of days), building up, falling, easing off, now and then
  a blizzard with thick white haze. Desert maps: sand storms (about 30 % of days) - blowing
  sand, the air turning sandy brown, the sky clear above. Same day's course as the rain;
  saved with the game; [Display] OwnWeather=0 turns all weather off.
- No rain sound or rain rings on the water in snow or sand.

==== v8.83 - every menu in the marble look, the missing settings added ====
- World & effects tab now also has:
  - RTX Remix's effects (RTX mode only): volumetric light, fog / mist, bloom, water waves,
    reflections, motion blur (rtx.conf - from the next start, or live in ALT+X).
  - In-game statistics (Off / Compact / Full) and the Performance log - before only in the
    Enhancer's old game menu.
- Combined: "Decorations as solid shapes" is now also the old "3D decorations" switch, and
  "Monsters and items as solid bodies" the old "3D creatures & items" - one setting each.
- F11 / the controller's menu button and the pause menu's Settings tile open the marble
  settings (filling the window, the game paused) - not the old plain page.
- The F10 pause menu is redrawn in the marble look: marble, gold-framed tiles, gold
  lettering; same tiles, keys and places.
- The old graphics screen is retired: opening it brings up the World & effects tab.

==== v8.82 - settings that do nothing taken out ====
- MM6 DX9 tab: "Enhancer HD world" is gone with the Enhancer off (it only drew the
  Enhancer's Full HD world, which isn't there then). "Aspect ratio" was already hidden.
- World & effects tab: "RTX mode's regular picture" and "RTX Remix under the regular
  picture" only show in RTX mode - in Normal mode they did nothing.
- "HD textures": just Off / On ("Automatic (on)" was the same as On).
- The Enhancer's old settings list is no longer shown with it off (8.78).

==== v8.81 - settings in the marble look again ====
- The settings page is back to the marble wall with gold frames and dark lettering (as
  before 8.78). Everything else from 8.78-8.80 stays: the one "World & effects" list, and
  Settings from the game menu opening without the freeze. [Display] ModernSettings=1 in
  MM6_DX9.ini gives the dark glass look instead.
- It fits the window's size like the game menu: the panels stretch across the whole width
  (on 16:9 no more empty marble down both sides), the height fills the window.

==== v8.80 - Settings from the game menu works ====
- The game menu's Settings button opens MM6 DX9's settings in the new look, drawn into the
  game's own picture. Opening it also paused MM6, and a paused MM6 stops drawing - so the
  picture froze and the settings never appeared. The game menu has the game stopped already;
  no pause there now. Closing the settings goes back to the game menu.
- The settings' backdrop is made on its own, sharing nothing with the title and new game
  screens (those were changed from two threads at once before - a possible crash).

==== v8.79 - clicking Settings no longer freezes and crashes ====
- Opening a menu pauses MM6 by telling it its window went to the background. In Direct3D 9
  mode that message also reached DxWrapper, which threw away its Direct3D device exactly as on
  Alt-Tab, and MM6 DX9 let go of all its textures with it: the game froze, then crashed.
  The pause message now goes to MM6 alone, and only a real switch to another program lets go
  of the textures.

==== v8.78 - settings pages: one Enhancer list, new look ====
- The "World & effects" tab (was "Enhancer") now lists MM6 DX9's own working versions of the
  Graphics Enhancer's features whenever the Enhancer is switched off ([General] Enhancer=0),
  even with its files still in the folder. Before, it showed the Enhancer's old settings, which
  did nothing with it off, and hid the working ones. One list now; the old one is gone.
- The settings page has the new look of the new game screen: the title painting softened and
  darkened behind, dark glass panels with a thin gold line, cream and gold lettering, changed
  values in warm orange. [Display] ModernSettings=0 in MM6_DX9.ini brings back the marble.

