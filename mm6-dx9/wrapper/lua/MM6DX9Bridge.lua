-- MM6 DX9 bridge (installed by launch.exe)
-- Lets the Graphics tab of the MM6 DX9 settings menu (controller / F10 pause menu) change
-- MM6 Graphics Enhancer settings live. Commands come from MM6 DX9's ddraw.dll through a block
-- of shared integers; they are applied with the enhancer's own public API, and the enhancer's
-- real values are written back so the menu always shows the truth.
-- Does nothing if the Graphics Enhancer or MM6 DX9's ddraw.dll isn't there.

local i4 = mem.i4
local MAGIC = 0x4D364458

local shared        -- address of the block, false = not available (retried now and then)
local ddrawDll      -- MM6 DX9's ddraw.dll (MMExtension's view of it)
local retry = 0
local function Shared()
	if shared == false then
		retry = retry + 1
		if retry < 120 then return false end
		retry = 0; shared = nil
	end
	if shared == nil then
		shared = false
		local ok, p = pcall(function()
			local dll = mem.LoadDll(AppPath .. "ddraw.dll")   -- full path: the system ddraw.dll is loaded too
			ddrawDll = dll
			local f = dll and dll.MM6DX9_Shared
			return f and f()
		end)
		if ok and type(p) == "number" and p ~= 0 and i4[p] == MAGIC then shared = p end
	end
	return shared
end
-- 4.78: (MM6GE_57_FullHD.lua, one line added by launch.exe) the enhancer has no picture of its own for a frame of a
-- screen (the first frames of the game menu): true = nothing is shown, the last picture stays up - instead of MM6's
-- old 640x480 screen for a moment. Only right after an enhancer picture (0.4 s): screens it never draws still show.
local function holdFrame(loading)
	-- 4.85: MM6's own 640x480 picture never shows in the game while the enhancer draws it: in the game view too (a frame
	-- between two of its pictures), up to 1.5 s - and during a map's loading (no input then) as long as it loads. Only a
	-- screen the enhancer never draws comes through, after 1.5 s. The title / main menus are MM6's own: always shown.
	if mem.i4[0x5F811C] ~= -1 then return false end
	local p = Shared()
	if not p then return false end
	local age = i4[p + 3240]
	if age < 0 then return false end
	if loading then return age < 30000 end
	return age < 1500
end

-- 4.86: (MM6GE_57_FullHD.lua, before the enhancer shows a menu frame) MM6's own Escape menu (with its floppy disk) or
-- character screen is in the frame until the enhancer's new one is drawn over it - its first frames: true = the last
-- picture stays up instead. Only once the new one has been seen drawn in this game (if it is off, nothing is held),
-- and at most 1.5 s.
local seenMenu65, seenKodex = false, false
local function holdMenu()
	if mem.i4[0x5F811C] ~= -1 then return false end
	local p = Shared()
	if not p then return false end
	local age = i4[p + 3240]
	local sc = Game.CurrentScreen
	-- 5.59: the game menu - up to 3 s, seen before or not (ddraw.dll's own menu covers it when the enhancer's does not come)
	-- (5.61: the game menu as long as the enhancer's is not drawn - also while the window is in the background, where
	--  MM6's old menu showed as the dark world with its floppy disk)
	if age < 0 or age >= (sc == 1 and 3000 or 1500) then return false end
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local lc = type(ge) == "table" and ge.liveCompare
	if type(lc) ~= "table" then return false end
	local newHud = type(ge.settings) == "table" and ge.settings.newHUD == true and rawget(_G, "ffi") ~= false
	if newHud then seenMenu65 = seenMenu65 or lc.gameMenu65 ~= nil; seenKodex = seenKodex or lc.charScreen64 ~= nil end
	local gm = lc.gameMenu65
	if type(gm) == "table" then
		local up = gm.session and gm.frame and type(gm.isActive) == "function" and gm.isActive()
		if up then seenMenu65 = true end
		if sc == 1 and not up then return true end
	end
	local K = lc.charScreen64
	if type(K) == "table" then
		if K.session then seenKodex = true end
		if (sc == 7 or sc == 8 or sc == 5 or sc == 3) and seenKodex and K.on and not K.session and not K.switching then return true end
	end
	return false
end

local function b(v) return v and 1 or 0 end

-- ids must match the Graphics tab in MM6 DX9's menu.cpp
local PRESETS = {[0] = "low", "medium", "high", "ultra"}   -- 4 = "Max 1080p" (this script, see applyMax)

-- ---- Force 1080p: keeps the Full HD world (1920x1080), the New HUD, HD textures and the graphics card renderer
-- on, and turns them back on whenever something switches them off (the enhancer's Defaults button, a preset,
-- a failed start). Saved in MM6DX9Bridge.cfg next to MM6.exe; on unless switched off in the menu.
local CFG = AppPath .. "MM6DX9Bridge.cfg"
local force1080 = true
local noGpu = false            -- launch.exe: Direct3D 9 does all drawing, the enhancer's OpenGL renderer stays off
local vsync = false            -- launch.exe: VSync on (frame rate capped to the refresh rate); off = unlocked
local remix = false            -- launch.exe: RTX Remix output - the enhancer's frames on the game thread (no blitter thread)
local gpuWorld = false         -- launch.exe: the 3D world is drawn on the graphics card by ddraw.dll (Direct3D 9)
local worldWidthLine           -- kept when the file is written again
local worldHeight             -- the height launch.exe gave the 3D world for this start (aspect ratio limits)
local fhdHeight = 1080         -- Full HD world size, read by the enhancer's 57_FullHD at start (launch.exe adds that)
do
	local f = io.open(CFG, "r")
	if f then
		local t = f:read("*a") or ""; f:close()
		if t:match("Force1080p%s*=%s*0") then force1080 = false end
		local h = tonumber(t:match("FullHDHeight%s*=%s*(%d+)"))
		if h == 1440 or h == 1584 or h == 0 or h == 480 then fhdHeight = h end     -- 0: match the display (launch.exe works it out)
		worldHeight = tonumber(t:match("WorldHeight%s*=%s*(%d+)"))
		noGpu = t:match("NoGpuRenderer%s*=%s*1") ~= nil
		vsync = t:match("VSync%s*=%s*1") ~= nil
		remix = t:match("Remix%s*=%s*1") ~= nil
		gpuWorld = t:match("GpuWorld%s*=%s*1") ~= nil
		local ww = tonumber(t:match("WorldWidth%s*=%s*(%d+)"))
		if ww and worldHeight then worldWidthLine = "WorldWidth=" .. ww .. "\nWorldHeight=" .. worldHeight .. "\n" end
	end
end
local function saveCfg()
	local f = io.open(CFG, "w")
	if f then
		f:write("Force1080p=", force1080 and "1" or "0", "\nFullHDHeight=", fhdHeight, "\n")
		if worldWidthLine then f:write(worldWidthLine) end
		if noGpu then f:write("NoGpuRenderer=1\n") end
		f:write("VSync=", vsync and "1" or "0", "\n")
		if remix then f:write("Remix=1\n") end
		if gpuWorld then f:write("GpuWorld=1\n") end
		f:close()
	end
end
-- the height the enhancer's Full HD world really has right now (0 = not drawing in HD)
local function activeHeight()
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local fr = type(ge) == "table" and type(ge.frame) == "table" and ge.frame
	return fr and fr.hd and tonumber(fr.height) or 0
end
-- the sky on the graphics card (the enhancer's 58_GpuEffects): 0 = 3D clouds over a clear sky, 1 = 3D clouds over the
-- painted sky, 2 = MM6's painted sky only, 3 = a clear sky
local function skyOf(s)
	local c3, c2 = s.Clouds3D ~= false, s.Clouds2D == true
	if c3 then return c2 and 1 or 0 end
	return c2 and 2 or 3
end
-- 1 when the card really draws the sky this moment (outdoors, Full HD, graphics card renderer running), else 0
local function skyActive()
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local g = type(ge) == "table" and type(ge.gpuFx) == "table" and ge.gpuFx.skyActive
	if type(g) ~= "function" then return 0 end
	local ok, r = pcall(g)
	return ok and r and 1 or 0
end
local fullHDFails = 0          -- Full HD refused to start this many times this session (then stop asking)
local forceMsg
local function stateOf(api)
	local ok, s = pcall(api.GetState)
	if not ok or type(s) ~= "table" then return nil end
	local preset = -1
	local okp, name = pcall(api.GetGraphicsPreset)
	if okp then for i = 0, 3 do if PRESETS[i] == name then preset = i end end end
	if preset < 0 and b(s.FullHD) == 1 and b(s.NewHUD) == 1 and b(s.TexturesHD) == 1 and b(s.TerrainFullDetail) == 1
		and (tonumber(s.ViewRange) or 0) == 2 and (tonumber(s.Grass) or 0) == 4 and (tonumber(s.WaterReflections) or 0) == 3
		and b(s.ModelShadows) == 1 and b(s.AmbientOcclusion) == 1 and b(s.CloudShadows) == 1 and b(s.GodRays) == 1
		and (tonumber(s.Supersampling) or 0) == 0 then preset = 4 end
	return {
		[0] = preset,
		[1] = tonumber(s.EdgeAA) or 0,
		[2] = tonumber(s.Supersampling) or 0,
		[3] = b(s.TexFilter), [4] = b(s.TexturesHD), [5] = b(s.FullHD), [6] = b(s.GpuRenderer), [7] = b(s.NewHUD),
		[8] = tonumber(s.FOV) or 0, [9] = tonumber(s.ViewRange) or 0, [10] = b(s.TerrainFullDetail),
		[11] = b(s.CloudShadows), [12] = b(s.GodRays), [13] = b(s.LensFlare), [14] = b(s.AmbientParticles),
		[15] = b(s.ModelShadows), [16] = b(s.AmbientOcclusion), [17] = tonumber(s.WaterReflections) or 0,
		[18] = b(s.Waves), [19] = b(s.MorningMist), [20] = tonumber(s.Grass) or 0, [21] = b(s.Wildlife),
		[22] = b(s.TruePerspective), [23] = tonumber(s.NightSystem) or 0,
		[24] = b(force1080),
		[25] = fhdHeight == 480 and 4 or fhdHeight == 0 and 3 or fhdHeight == 1584 and 2 or fhdHeight == 1440 and 1 or 0,
		[26] = activeHeight(),
		[27] = worldHeight or 0,
		[28] = skyOf(s),
		[29] = skyActive(),
		[31] = b(s.GpuRendererFailed),
	}
end

-- step a "cycle only" setting until it shows the wanted value (at most a full round)
local function cycleTo(api, cycle, field, want)
	for _ = 1, 6 do
		local s = stateOf(api)
		if not s or s[field] == want then return end
		pcall(cycle)
	end
end

-- the core of 1080p: Full HD world + New HUD + HD textures (+ the graphics card when it works)
local lastFullHD               -- Full HD at the last check: on -> off by the enhancer's own menu is the player's choice
local function enforce1080(api)
	local s = stateOf(api)
	if not s then return end
	-- (only Full HD went off, the New HUD stayed: the enhancer's own Full HD switch - its Defaults button or a preset
	--  change more, and those are still undone)
	if lastFullHD == 1 and s[5] ~= 1 and s[7] == 1 and fullHDFails == 0 then
		-- switched off in the enhancer's own menu (F-key / its HUD switch): Force Full HD steps back instead of fighting it
		force1080 = false; saveCfg(); lastFullHD = s[5]
		forceMsg = "Full HD was switched off in the Graphics Enhancer: Force Full HD is off now (MM6 DX9 Graphics tab turns it on)."
		print("MM6DX9Bridge: " .. forceMsg)
		return
	end
	lastFullHD = s[5]
	if s[7] ~= 1 then pcall(api.SetNewHUD, true) end
	if s[5] ~= 1 and fullHDFails < 3 then
		local ok, r = pcall(api.SetFullHD, true)
		if not ok or r ~= true then
			fullHDFails = fullHDFails + 1
			if fullHDFails >= 3 then forceMsg = "Full HD could not start (see the Graphics Enhancer's message); Force 1080p stopped trying." ; print("MM6DX9Bridge: " .. forceMsg) end
		end
	end
	if s[4] ~= 1 then pcall(api.ToggleTextures) end
	if noGpu then
		if s[6] == 1 then pcall(api.SetGpuRenderer, false) end
	elseif s[6] ~= 1 and s[31] ~= 1 then pcall(api.SetGpuRenderer, true) end
end

-- "Max 1080p": every effect on at its highest, Full HD instead of supersampling (which only works at 640x480),
-- edge smoothing on Normal and the texture filter off (both blur; the HD textures are already smooth).
local function applyMax(api)
	pcall(api.ApplyGraphicsPreset, "high")
	local function try(f, ...) if type(f) == "function" then pcall(f, ...) end end
	try(api.SetNewHUD, true); try(api.SetFullHD, true); try(api.SetGpuRenderer, not noGpu)
	cycleTo(api, api.CycleSupersampling, 2, 0)
	try(api.SetEdgeAA, 1); try(api.SetTexFilter, false)
	try(api.SetViewRange, 2); try(api.SetTerrainFullDetail, true)
	try(api.SetCloudShadows, true); try(api.SetGodRays, true); try(api.SetLensFlare, true)
	try(api.SetAmbientParticles, true); try(api.SetModelShadows, true); try(api.SetAmbientOcclusion, true)
	try(api.SetWaterReflections, 3); try(api.SetWaves, true); try(api.SetMorningMist, true)
	try(api.SetGrass, 4); try(api.SetWildlife, true)
	try(api.SetClouds3D, true); try(api.SetClouds2D, false)          -- the sky: 3D clouds on the card
	local s = stateOf(api); if s and s[4] ~= 1 then try(api.ToggleTextures) end
end

local function apply(api, id, v)
	local on = v ~= 0
	if id == 0 then
		if v == 4 then applyMax(api)
		elseif PRESETS[v] then api.ApplyGraphicsPreset(PRESETS[v]) end
	elseif id == 25 then
		fhdHeight = v == 4 and 480 or v == 3 and 0 or v == 2 and 1584 or v == 1 and 1440 or 1080; saveCfg()   -- takes effect at the next start of the game
	elseif id == 24 then
		force1080 = on; saveCfg(); fullHDFails = 0; forceMsg = nil; lastFullHD = nil
		if on then enforce1080(api) end
	elseif id == 1 then api.SetEdgeAA(v)
	elseif id == 2 then cycleTo(api, api.CycleSupersampling, 2, v)
	elseif id == 3 then
		if noGpu then return end                         -- needs the OpenGL renderer: not while Direct3D 9 draws
		if on then api.SetGpuRenderer(true) end          -- texture filtering runs on the graphics card
		api.SetTexFilter(on)
	elseif id == 4 then local s = stateOf(api); if s and s[4] ~= v then api.ToggleTextures() end
	elseif id == 5 then
		-- switching Full HD off is meant: Force Full HD would switch it straight back on (it "did not work")
		if not on and force1080 then force1080 = false; saveCfg() end
		if on then api.SetNewHUD(true) end               -- Full HD needs the New HUD
		api.SetFullHD(on)
	elseif id == 6 then api.SetGpuRenderer(on and not noGpu)
	elseif id == 7 then
		if not on and force1080 then force1080 = false; saveCfg() end
		if not on then api.SetFullHD(false) end          -- the old HUD needs Full HD off
		api.SetNewHUD(on)
	elseif id == 8 then cycleTo(api, api.CycleFOV, 8, v)
	elseif id == 9 then api.SetViewRange(v)
	elseif id == 10 then api.SetTerrainFullDetail(on)
	elseif id == 11 then api.SetCloudShadows(on)
	elseif id == 12 then api.SetGodRays(on)
	elseif id == 13 then api.SetLensFlare(on)
	elseif id == 14 then api.SetAmbientParticles(on)
	elseif id == 15 then api.SetModelShadows(on)
	elseif id == 16 then api.SetAmbientOcclusion(on)
	elseif id == 17 then api.SetWaterReflections(v)
	elseif id == 18 then api.SetWaves(on)
	elseif id == 19 then api.SetMorningMist(on)
	elseif id == 20 then api.SetGrass(v)
	elseif id == 21 then api.SetWildlife(on)
	elseif id == 22 then api.SetTruePerspective(on)
	elseif id == 23 then cycleTo(api, api.CycleNightSystem, 23, v)
	elseif id == 28 then
		-- the sky is drawn on the graphics card: Full HD world and the card's renderer on (unless Direct3D 9 only)
		if v ~= 2 and not noGpu then
			if type(api.SetNewHUD) == "function" then pcall(api.SetNewHUD, true) end
			if type(api.SetFullHD) == "function" then pcall(api.SetFullHD, true) end
			if type(api.SetGpuRenderer) == "function" then pcall(api.SetGpuRenderer, true) end
		end
		if type(api.SetClouds3D) == "function" then api.SetClouds3D(v == 0 or v == 1) end
		if type(api.SetClouds2D) == "function" then api.SetClouds2D(v == 1 or v == 2) end
	end
end

-- status for the menu: 1 = script running, enhancer not found yet; 2 = connected; 3 = enhancer failed to load
local function setStatus(p, code, msg)
	i4[p + 160] = code
	i4[p + 164] = 2                      -- bridge version
	msg = tostring(msg or ""):sub(1, 250)
	local u1 = mem.u1
	for i = 1, #msg do u1[p + 167 + i] = msg:byte(i) end
	u1[p + 168 + #msg] = 0
end

local frames = 0
local function writeState(p, api)
	local s = stateOf(api)
	if not s then return end
	for id = 0, 31 do i4[p + 32 + id * 4] = s[id] or -1 end
	i4[p + 28] = 1
end

-- ---- cursor snapping targets (controller): what can be clicked on screen, in 640x480 game coordinates
-- Screens the Graphics Enhancer redraws (character pages, spellbook, rest, houses, chests, info screens)
-- use its own click regions; everywhere else MM6's buttons of the open dialogs (the enhancer moves
-- those onto its New HUD itself). Layout: 424 screen, 428..440 GrayFace's render rect, 444 count,
-- 448 publish counter, 452.. up to 128 x {x, y, w, h}.
local MAX_T = 128

-- The enhancer's HD HUD (New HUD, Full HD frame, game view): it draws the minimap cluster at the right screen edge
-- and the pulldown menu (and buff medallions etc.) at the left / right edge, outside the 4:3 box, and maps the mouse
-- back there (57_FullHD setHudRemap). The same rectangles and shifts here, in 640x480 units: targets inside them
-- move by the side margin, so the cursor lands where the icon is shown. Its own HUD rectangles (buff medallions)
-- are added as targets too.
local function hdHud(t, ge)
	if type(ge) ~= "table" or not ge.fhdFrameIsHD or Game.CurrentScreen ~= 0 then return end
	local st = ge.settings
	if type(st) ~= "table" or st.newHUD ~= true then return end
	local ok, menu = pcall(function() return mem.i4[0x5F811C] end)
	if ok and menu ~= -1 then return end
	local fr = ge.frame
	if type(fr) ~= "table" or not fr.hd or not (tonumber(fr.width) and tonumber(fr.height)) then return end
	local margin = (fr.width * 480 / fr.height - 640) / 2           -- side margin of the 4:3 interface, 640 units
	if margin < 1 then return end
	local lc = ge.liveCompare
	local open = lc and lc.nativeHudless90 and lc.nativeHudless90.dropdownMenuOpen330be == true
	local rects = {{470, 0, 170, 171, margin}, {0, 0, 120, open and 242 or 23, -margin}}
	local okX, ex = false, nil
	if ge.hudRemapExtra then okX, ex = pcall(ge.hudRemapExtra) end
	if okX and type(ex) == "table" then rects[#rects + 1] = {ex[1], ex[2], ex[3], ex[4], -margin} end
	local okR, rs = false, nil
	if ge.hudRemapRects then okR, rs = pcall(ge.hudRemapRects) end
	if okR and type(rs) == "table" then
		for _, r in ipairs(rs) do
			if #rects < 4 then
				rects[#rects + 1] = {r[1], r[2], r[3], r[4], margin}
				if #t < MAX_T and r[3] >= 4 and r[4] >= 4 and r[3] <= 200 and r[4] <= 200 then t[#t + 1] = {r[1], r[2], r[3], r[4]} end
			end
		end
	end
	for _, q in ipairs(t) do
		local cx, cy = q[1] + q[3] / 2, q[2] + q[4] / 2
		for _, r in ipairs(rects) do
			if cx >= r[1] and cx < r[1] + r[3] and cy >= r[2] and cy < r[2] + r[4] then
				local nx = math.floor(q[1] + r[5] + 0.5)
				q[5] = nx - q[1]                         -- 4.64: the shift (MM6 still sees the unshifted place)
				q[1] = nx
				break
			end
		end
	end
end
-- 4.54: stops for the D-pad on the Graphics Enhancer's own screens. Its styled escape menu (every plate, the
-- language row) and, on a screen with fewer than 3 of MM6's own buttons, the rectangles {x, y, w, h} (640x480) in the
-- tables of the enhancer's panels that are open now (state tables with active / open / visible = true). Where none
-- are known the D-pad moves the cursor in steps (ddraw.dll), so every screen can be worked with a controller.
local function harvestGE(add, ge, few)
	local lc = type(ge) == "table" and ge.liveCompare
	if type(lc) ~= "table" then return end
	local st = rawget(lc, "escMenu86")
	local showing = rawget(lc, "escMenuShowing86")
	if type(st) == "table" and type(showing) == "function" and showing() and type(st.rows) == "table" then
		for i = 1, #st.rows do add(st.bx, st.by0 + (i - 1) * st.step, st.bw, st.bh) end
		local L = st.lang
		if type(L) == "table" and type(L.x) == "table" then for i, x in ipairs(L.x) do add(x, L.y, L.w[i] or L.w[1], L.h) end end
	end
	if not few then return end
	local seen, count = {}, 0
	local function walk(t, depth)
		if depth > 3 or seen[t] or count > 3000 then return end
		seen[t] = true
		local x, y = rawget(t, "x"), rawget(t, "y")
		local w, h = rawget(t, "w") or rawget(t, "width"), rawget(t, "h") or rawget(t, "height")
		if type(x) == "number" and type(y) == "number" and type(w) == "number" and type(h) == "number"
			and w >= 6 and h >= 6 and w <= 320 and h <= 200 and x >= 0 and y >= 0 and x + w <= 640 and y + h <= 480 then
			add(math.floor(x), math.floor(y), math.floor(w), math.floor(h))
		end
		for _, v in pairs(t) do count = count + 1; if type(v) == "table" then walk(v, depth + 1) end end
	end
	for _, s2 in pairs(lc) do
		if type(s2) == "table" and (rawget(s2, "active") == true or rawget(s2, "open") == true or rawget(s2, "visible") == true) then walk(s2, 0) end
	end
end
local function collectTargets()
	local t = {}
	local function add(x, y, w, h)
		if #t >= MAX_T or w < 4 or h < 4 or w > 430 or h > 340 then return end
		if x + w <= 0 or y + h <= 0 or x >= 640 or y >= 480 then return end
		for _, o in ipairs(t) do if o[1] == x and o[2] == y and o[3] == w and o[4] == h then return end end
		t[#t + 1] = {x, y, w, h}
	end
	local function addArea(x, y, w, h)       -- big areas (skill lists, the backpack grid): a grid of stops
		if w <= 140 and h <= 70 then return add(x, y, w, h) end
		local sx = w > 140 and math.max(32, math.floor(w / math.floor(w / 48))) or w
		local sy = h > 70 and 22 or h
		for yy = y, y + h - sy, sy do
			for xx = x, x + w - sx, sx do add(xx, yy, sx, sy) end
		end
	end
	local u4, ri4 = mem.u4, mem.i4
	local function addButtons(dlg)
		if not dlg or dlg == 0 then return end
		local ptr, guard = u4[dlg + 0x4C], 0
		while ptr ~= 0 and guard < 200 do
			guard = guard + 1
			add(ri4[ptr], ri4[ptr + 4], ri4[ptr + 8], ri4[ptr + 12])
			ptr = u4[ptr + 0x30]
		end
	end
	local dl = Game.Dialogs
	local n = dl.count or 0
	local bottom = n > 0 and dl[0]["?ptr"] or 0
	local top = n > 0 and dl[n - 1]["?ptr"] or 0
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local K = type(ge) == "table" and type(ge.liveCompare) == "table" and ge.liveCompare.charScreen64
	local gm = type(ge) == "table" and type(ge.liveCompare) == "table" and ge.liveCompare.gameMenu65
	-- (5.79: the game menu first - the Kodex's regions stay in its table after its screen closed, and were taken for the
	--  game menu's: the D-pad found no buttons there)
	local gmUp = type(gm) == "table" and type(gm.hits) == "table" and #gm.hits > 0 and type(gm.isActive) == "function" and gm.isActive()
	if not gmUp and Game.CurrentScreen ~= 0 and type(K) == "table" and K.on and K.session and type(K.regions) == "table" and #K.regions > 0 then
		for _, r in ipairs(K.regions) do
			if type(r[1]) == "number" then addArea(r[1], r[2], r[3] - r[1] + 1, r[4] - r[2] + 1) end
		end
		t.visual = 1                   -- 4.67: places as drawn (the Kodex layout), not where MM6 sees its mouse; 4.68: no snapping
	elseif gmUp then
		-- 4.69: the enhancer's game menu (Escape): its rows / buttons as drawn, for the D-pad
		for _, r in ipairs(gm.hits) do
			if type(r[1]) == "number" then add(r[1], r[2], r[3] - r[1] + 1, r[4] - r[2] + 1) end
		end
		t.visual = 2
	else
		addButtons(top)
	end
	if Game.CurrentScreen ~= 0 then local nNative = #t; pcall(harvestGE, add, ge, nNative < 3) end
	if bottom ~= top then addButtons(bottom) end     -- the party / adventure interface stays clickable
	hdHud(t, ge)
	return t
end

local snapTicks = 0
local function publishTargets(p)
	snapTicks = snapTicks + 1
	if snapTicks < 3 then return end
	snapTicks = 0
	local ok, t = pcall(collectTargets)
	if not ok then t = {} end
	pcall(function()
		local o = Game.PatchOptions
		i4[p + 428] = o.RenderRectLeft; i4[p + 432] = o.RenderRectTop
		i4[p + 436] = o.RenderRectRight; i4[p + 440] = o.RenderRectBottom
	end)
	i4[p + 424] = Game.CurrentScreen or -1
	i4[p + 2696] = mem.i4[0x6A6120]; i4[p + 2700] = mem.i4[0x6A6124]          -- 4.58: MM6's mouse (click trace)
	for k = 1, #t do
		local a = p + 452 + (k - 1) * 16
		i4[a] = t[k][1]; i4[a + 4] = t[k][2]; i4[a + 8] = t[k][3]; i4[a + 12] = t[k][4]
		i4[p + 2712 + (k - 1) * 4] = t[k][5] or 0
	end
	i4[p + 3224] = t.visual or 0
	i4[p + 3232] = tonumber(Game.CurrentCharScreen) or 0        -- 4.74: the character screen's tab (103 = Inventory)
	-- 4.75: a spell / item waiting for its target (B cancels it there; in the bare game view B does nothing)
	local tm = 0
	pcall(function()
		local lc = rawget(_G, "MM6GraphicsEnhancerBridgeV67").liveCompare
		if lc.selectTargetModeActive330ee and lc.selectTargetModeActive330ee() == true then tm = 1 end   -- (4.76: exactly true - a number came back as "on")
	end)
	i4[p + 3236] = tm
	-- 4.69: the controller's or the keyboard & mouse interface (ddraw.dll: what was used last); the enhancer's screens
	-- read MM6DX9PadUI and are drawn again when it changes
	local pad = i4[p + 3228] == 1
	if (rawget(_G, "MM6DX9PadUI") == true) ~= pad then
		rawset(_G, "MM6DX9PadUI", pad or nil)
		pcall(function()
			local lc = rawget(_G, "MM6GraphicsEnhancerBridgeV67").liveCompare
			if lc.charScreen64 then lc.charScreen64.cacheKey = nil end
			local g = lc.gameMenu65
			-- (5.66: the open game menu is not rebuilt for it any more - the first controller press switched the
			--  interface while the menu was opening, the rebuild made it stutter or not come; its keys update next time)
		end)
	end
	i4[p + 444] = #t
	i4[p + 448] = (i4[p + 448] + 1) % 1000000
end

-- ---- frame rate: the enhancer's OpenGL renderer swaps with the VSync setting (FHD_GLSetVsync keeps the value for a
-- renderer made later as well); set again now and then, the enhancer may build its window again
local glVsyncTicks = 0
local fhdDll
local function glVsync()
	glVsyncTicks = glVsyncTicks - 1
	if glVsyncTicks > 0 then return end
	glVsyncTicks = 600
	if fhdDll == false then return end
	if fhdDll == nil then
		if activeHeight() <= 0 then glVsyncTicks = 60; return end   -- only once the enhancer has its Full HD DLL loaded
		local ok, d = pcall(mem.LoadDll, AppPath .. "Data\\MM6GraphicsEnhancer-FullHDNative.dll", 0)
		fhdDll = ok and d or false
		if not fhdDll then return end
	end
	local ok, f = pcall(function() return fhdDll.FHD_GLSetVsync end)
	if ok and f then pcall(f, vsync and 1 or 0) else fhdDll = false; return end
	-- RTX Remix / GPU world: the frames are shown from the game thread (one device with DxWrapper; the world's camera
	-- is read on the thread that drew the frame)
	if remix or gpuWorld then
		local okA, a = pcall(function() return fhdDll.FHD_SetAsync end)
		if okA and a then pcall(a, 0) end
	end
end

-- ---- the 3D world on the graphics card: right before the enhancer shows a Full HD game frame (MM6GE_57_FullHD.lua,
-- one line added by launch.exe) its HD world is filled with a key colour; ddraw.dll draws the world as Direct3D 9
-- geometry and lays what is left of the frame - the interface - over it
local function worldKey(buf, w, h, pitch)
	local p = shared
	if not (p and ddrawDll) then return end
	i4[p + 2500] = buf; i4[p + 2504] = w; i4[p + 2508] = h; i4[p + 2512] = pitch
	local f = ddrawDll.MM6DX9_WorldKey
	if f then f() end
end
-- the enhancer's menus take the world from their copy of MM6's 640x480 frame (MM6GE_26, one line added by launch.exe):
-- ddraw.dll pastes its own world picture into it (MM6's frame no longer has the world when the card draws it)
local function worldShot(buf)
	local p = shared
	if not (p and ddrawDll and buf and buf ~= 0) then return end
	i4[p + 2516] = buf; i4[p + 2520] = 640; i4[p + 2524] = 480; i4[p + 2528] = 1280
	local f = ddrawDll.MM6DX9_WorldShot
	if f then f() end
end
-- the enhancer's Full HD world drawn on the graphics card (MM6GE_57_FullHD.lua, one line added by launch.exe): true =
-- ddraw.dll filled the HD buffers (colour and MM6's reference / depth buffer), MM6's CPU render is skipped
local function hdWorld(w, h, pitch, col, ref)
	local p = shared
	if not (p and ddrawDll and col and ref and col ~= 0 and ref ~= 0) then return false end
	i4[p + 2532] = w; i4[p + 2536] = h; i4[p + 2540] = pitch; i4[p + 2544] = col; i4[p + 2548] = ref
	local f = ddrawDll.MM6DX9_HDWorld
	if not f then return false end
	local ok, r = pcall(f)
	if not ok then return false end
	if r == 1 or r == 2 then return r end         -- 1: drawn on the card; 2: the GPU world is shown (effects not needed)
	return false
end
-- right after the enhancer showed the frame (MM6GE_57_FullHD.lua, one line added by launch.exe): its HD world back as
-- it was (its menus show it, darkened, beside their panels - in the key colour that was purple)
local function worldUnkey()
	local f = ddrawDll and ddrawDll.MM6DX9_WorldUnkey
	if f then f() end
end
local function hookWorld()
	if not gpuWorld then return end
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	if type(ge) == "table" and ge.mm6dx9WorldKey ~= worldKey then ge.mm6dx9WorldKey = worldKey end
	if type(ge) == "table" and ge.mm6dx9WorldShot ~= worldShot then ge.mm6dx9WorldShot = worldShot end
	if type(ge) == "table" and ge.mm6dx9HDWorld ~= hdWorld then ge.mm6dx9HDWorld = hdWorld end
	if type(ge) == "table" and ge.mm6dx9WorldUnkey ~= worldUnkey then ge.mm6dx9WorldUnkey = worldUnkey end
end

-- ---- 4.48: MM6 DX9's own game menu (ddraw.dll's overlay): Save / Load / New game / Quit open MM6's own screens. ddraw.dll
-- opens MM6's game menu (Esc) and leaves the button's action here (2560 action, 2564 sequence); it is fired as soon as
-- MM6's game menu is up, as its own button would (Game.Actions), within about 5 s or not at all.
local natSeq, natAct, natTicks
local function nativeAction(p)
	local seq = i4[p + 2564]
	if natSeq == nil then natSeq = seq; return end        -- (one left from before this script started: not fired)
	if seq ~= natSeq then natSeq = seq; natAct = i4[p + 2560]; natTicks = 0 end
	if not natAct then return end
	natTicks = natTicks + 1
	if Game.CurrentScreen == 1 then
		local a = natAct; natAct = nil
		pcall(function() Game.Actions:Add(a, 0) end)
	elseif natTicks > 300 then
		natAct = nil
	end
end

-- ---- 4.49: MM6 DX9's own character screen (ddraw.dll's overlay) - the party as text in ddraw.dll's buffer
-- (MM6DX9_CharBuf), refreshed while MM6's character screen is up or ddraw.dll asks (2584). One line per thing, tab
-- separated: G gold food player tab / P player / T stat / R resistance / K skill / A award / I item.
local charTicks, charSeqW, charBufP = 0, 0, nil
local function clean(v) return (tostring(v == nil and "" or v):gsub("[\t\r\n]", " ")) end
local STATS = {"Might", "Intellect", "Personality", "Endurance", "Accuracy", "Speed", "Luck"}
local RES = {{"Fire", "Fire"}, {"Electricity", "Electricity"}, {"Cold", "Cold"}, {"Poison", "Poison"}, {"Magic", "Magic"}}
local function call(pl, m, ...) local f = pl[m]; if type(f) ~= "function" then return nil end; local ok, v = pcall(f, pl, ...); if ok then return v end end
local function condName(pl)
	local best, bestI
	for name, idx in pairs(const.Condition or {}) do
		if name ~= "Good" and idx >= 0 and (bestI == nil or idx > bestI) then
			local ok, v = pcall(function() return pl.Conditions[idx] end)
			if ok and v and v ~= 0 then best, bestI = name, idx end
		end
	end
	return best or "Good"
end
-- 8.04: the chest MM6 has open (its chest screen's dialog parameter), kept while MM6 DX9's screen shows it
local openChest
function MM6DX9ChestNow()
	if Game.CurrentScreen == 10 then
		local d = mem.u4[0x4D50CC]
		if d ~= 0 then openChest = mem.i2[d + 0x1C] end
	end
	return openChest
end
local function dumpParty()
	local o = {}
	local function add(...) local t = {...}; for k = 1, select("#", ...) do t[k] = clean(t[k]) end; o[#o + 1] = table.concat(t, "\t") end
	add("G", Party.Gold, Party.Food, Game.CurrentPlayer, Game.CurrentCharScreen)
	for i = 0, 3 do
		local pl = Party.PlayersArray and Party.PlayersArray[i] or Party[i]
		if pl then
			local cls = pl.Class or 0
			add("P", i, pl.Name, Game.ClassNames and Game.ClassNames[cls] or "", cls, call(pl, "GetLevel") or pl.LevelBase, pl.LevelBase,
				pl.HP, call(pl, "GetFullHP") or 0, pl.SP, call(pl, "GetFullSP") or 0, call(pl, "GetArmorClass") or 0, call(pl, "GetAge") or 0,
				pl.Experience or pl.Exp or 0, pl.SkillPoints or 0, condName(pl),
				call(pl, "GetMeleeAttack") or "", call(pl, "GetMeleeDamageRangeText") or "", call(pl, "GetRangedAttack") or "", call(pl, "GetRangedDamageRangeText") or "", pl.Face or 0)
			for _, st in ipairs(STATS) do add("T", i, st, call(pl, "GetBase" .. st) or 0, call(pl, "Get" .. st) or 0) end
			for _, r in ipairs(RES) do add("R", i, r[1], call(pl, "GetBase" .. r[2] .. "Resistance") or 0, call(pl, "Get" .. r[2] .. "Resistance") or 0) end
			pcall(function()
				for k = 0, 30 do
					local v = pl.Skills[k]
					if v and v ~= 0 then
						local lv, ms = SplitSkill(v)
						add("K", i, Game.SkillNames[k], lv, ms)
					end
				end
			end)
			pcall(function()
				for k = 1, 87 do if pl.Awards[k] then add("A", i, Game.AwardsTxt[k]) end end
			end)
			pcall(function()
				local function item(idx, where, x, y, w, h)
					local it = pl.Items[idx]
					if not it or it.Number == 0 then return end
					local tx = Game.ItemsTxt[it.Number]
					local name = it.Identified and (call(it, "GetIdentifiedName") or tx.Name) or tx.NotIdentifiedName
					-- (8.28: what it does in numbers: a weapon's damage, armour's armour class)
					local st = ""
					pcall(function()
						local e = tx.EquipStat or -1
						if e == 0 or e == 1 or e == 2 then
							st = "Damage " .. tx.Mod1DiceCount .. "d" .. tx.Mod1DiceSides .. (tx.Mod2 > 0 and ("+" .. tx.Mod2) or "")
						elseif e >= 3 and e <= 9 then
							local ac = (tx.Mod1DiceCount or 0) + (tx.Mod2 or 0)
							if ac > 0 then st = "Armor " .. ac end
						end
					end)
					add("I", i, idx, where, x, y, w, h, tx.Picture, name, call(it, "GetValue") or tx.Value, tx.Notes, it.Broken and 1 or 0, it.Identified and 1 or 0,
						it.Number, tx.EquipStat or -1, tx.Skill or -1, st)
				end
				local inv = pl.Inventory
				for c = 0, 125 do
					local v = inv[c]
					if v > 0 then
						local x0, y0 = c % 14, math.floor(c / 14)
						local x1, y1 = x0, y0
						for d = 0, 125 do
							if inv[d] == -(1 + c) then
								local dx, dy = d % 14, math.floor(d / 14)
								if dx > x1 then x1 = dx end
								if dy > y1 then y1 = dy end
							end
						end
						item(v, "B", x0, y0, x1 - x0 + 1, y1 - y0 + 1)
					end
				end
				for slot = 0, 15 do
					local v = pl.EquippedItems[slot]
					if v and v > 0 then item(v, "E", slot, 0, 0, 0) end
				end
			end)
		end
	end
	-- 8.04: the chest open (MM6's chest screen 10; kept after MM6 DX9's own screen takes over): C id width height,
	-- then J item lines (Items index, x, y, w, h cells, picture, name, value, notes, identified)
	pcall(function()
		local cid = MM6DX9ChestNow()
		if not cid then return end
		local ch = Map.Chests[cid]; if not ch then return end
		local bin = Game.ChestBin[ch.ChestPicture]
		local W, H = bin and bin.Width or 9, bin and bin.Height or 9
		add("C", cid, W, H, ch.ChestPicture)
		local inv = ch.Inventory
		for c = 0, W * H - 1 do
			local v = inv[c]
			if v and v > 0 then
				local x0, y0 = c % W, math.floor(c / W)
				local x1, y1 = x0, y0
				for d = 0, W * H - 1 do
					if inv[d] == -(1 + c) then local x, y = d % W, math.floor(d / W); if x > x1 then x1 = x end; if y > y1 then y1 = y end end
				end
				local it = ch.Items[v]
				if it and it.Number ~= 0 then
					local tx = Game.ItemsTxt[it.Number]
					local name = it.Identified and (call(it, "GetIdentifiedName") or tx.Name) or tx.NotIdentifiedName
					add("J", v, x0, y0, x1 - x0 + 1, y1 - y0 + 1, tx.Picture, name, call(it, "GetValue") or tx.Value, tx.Notes, it.Identified and 1 or 0)
				end
			end
		end
	end)
	return table.concat(o, "\n")
end
local function charDump(p)
	local want = i4[p + 2584] ~= 0
	if Game.CurrentScreen ~= 7 and not want then charTicks = 30; return end
	charTicks = charTicks + 1
	if charTicks < 20 then return end
	charTicks = 0
	if not charBufP then
		local ok, f = pcall(function() return ddrawDll.MM6DX9_CharBuf end)
		if not (ok and f) then return end
		charBufP = f()
		if not charBufP or charBufP == 0 then charBufP = nil; return end
	end
	local ok, s = pcall(dumpParty)
	if not ok or type(s) ~= "string" or #s >= 262143 then return end
	i4[p + 2580] = 0                                   -- (being written)
	mem.copy(charBufP, s, #s)
	i4[p + 2576] = #s
	i4[p + 2568] = Game.CurrentCharScreen or 0
	i4[p + 2572] = Game.CurrentPlayer or 0
	charSeqW = charSeqW % 1000000 + 1
	i4[p + 2580] = charSeqW
end

-- ---- 4.50: MM6 DX9's own HUD (party bar, minimap, compass, clock) - a few lines ten times a second while ddraw.dll
-- shows it (2596): H in-game gold food player x y direction map outdoor hour minute day month year / P hero /
-- M monster (x y hostile) near the party.
local hudTicks, hudSeqW, hudBufP = 0, 0, nil
-- 4.89: the game shows MM6's original HUD (the enhancer's New HUD is off, or no enhancer)
local function classicHud()
	-- 4.93: only when the enhancer says so (its New HUD setting false); unknown = not classic (the frame itself tells
	-- ddraw.dll when MM6's original HUD is there: 4.89 took an unknown setting for the classic HUD and cleared the
	-- enhancer's weather over the world in its places - lighter blocks over the rain)
	local api = rawget(_G, "MM6GraphicsEnhancer")
	if type(api) == "table" and type(api.GetState) == "function" then
		local ok, st = pcall(api.GetState)
		if ok and type(st) == "table" and st.NewHUD ~= nil then return st.NewHUD == false end
	end
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	if type(ge) == "table" and type(ge.settings) == "table" and ge.settings.newHUD ~= nil then return ge.settings.newHUD == false end
	return false
end
local function dumpHud()
	local o = {}
	local function add(...) local t = {...}; for k = 1, select("#", ...) do t[k] = clean(t[k]) end; o[#o + 1] = table.concat(t, "\t") end
	local ingame = Game.CurrentScreen == 0 and mem.i4[0x5F811C] == -1
	local t = Game.Time or 0
	local outdoor = 0
	pcall(function() outdoor = Map.IsIndoor() and 0 or 1 end)
	add("H", ingame and 1 or 0, Party.Gold, Party.Food, Game.CurrentPlayer, Party.X, Party.Y, Party.Direction, Map.Name or "", outdoor,
		math.floor(t / const.Hour) % 24, math.floor(t / const.Minute) % 60, math.floor(t / const.Day) % 28 + 1, math.floor(t / const.Month) % 12 + 1, Game.Year or 0, classicHud() and 1 or 0)
	for i = 0, 3 do
		local pl = Party.PlayersArray and Party.PlayersArray[i] or Party[i]
		if pl then
			-- (6.51: the face's expression and how long it has shown - the portrait's animation, as MM6's own)
			local ex, et = 0, 0
			pcall(function() ex = pl.Expression or 0; et = pl.ExpressionTimePassed or 0 end)
			add("P", i, pl.Name, pl.Class or 0, pl.HP, call(pl, "GetFullHP") or 1, pl.SP, call(pl, "GetFullSP") or 0, condName(pl),
				(pl.RecoveryDelay or 0) <= 0 and 1 or 0, pl.Face or 0, ex, et)
		end
	end
	-- (8.60: the hirelings - their portraits on the HUD)
	pcall(function()
		for i = 1, 2 do
			local h = Party.HiredNPC[i]
			if h and h.Exist then add("R", i, h.Pic or 0, Party.HiredNPCName and Party.HiredNPCName[i] or h.Name or "") end
		end
	end)
	pcall(function()
		local px, py = Party.X, Party.Y
		local n = 0
		for i = 0, Map.Monsters.count - 1 do
			local m = Map.Monsters[i]
			local ai = m.AIState
			if ai ~= 4 and ai ~= 5 and ai ~= 11 and ai ~= 19 and bit.band(m.Bits, 0x10000) == 0 and m.HP > 0 then
				local dx, dy = m.X - px, m.Y - py
				if dx * dx + dy * dy < 8000 * 8000 then
					add("M", m.X, m.Y, bit.band(m.Bits, 0x1080000) ~= 0 and 1 or 0)
					n = n + 1
					if n >= 120 then break end
				end
			end
		end
	end)
	return table.concat(o, "\n")
end
-- 4.93: the enhancer's weather for ddraw.dll, which draws it itself (rain, snow, clouds, fog, lightning) - its own
-- picture of the weather is left out of the frame there
local wxSeq = 0
local origRainTest, wxOwnNow = nil, false
local function ownRainTest(...)
	if wxOwnNow then return false end
	if origRainTest then return origRainTest(...) end
	return false
end
-- 5.52: with ddraw.dll's weather (fog and storm in the 3D world) the enhancer's own fog and storm mist are left out
-- too: they are painted into the picture from MM6's depth buffer, which (the world drawn on the graphics card) does not
-- match what is shown - a flat grey veil over the world and the sky, cut off in blocks
local wxOwnAll = false
local sandWrapped = setmetatable({}, {__mode = "k"})
local origDepthFog, origStormMist
local function ownDepthFog(...)
	if wxOwnAll then return false end
	if origDepthFog then return origDepthFog(...) end
	return false
end
local function ownStormMist(...)
	if wxOwnAll then return false end
	if origStormMist then return origStormMist(...) end
	return false
end
-- ---- 8.44: standing alone, the weather. Without the Graphics Enhancer nothing decided the weather any more (its
-- New Weather System gave ddraw.dll cloud, rain and storm levels): MM6 DX9's own now. Once per game day and outdoor map
-- a roll (rain 40 %, a rain day with storms 20 %; snow and desert maps keep MM6's own weather): a rain day is one arc
-- in seconds of play - the day's sky, clouds build, rain that grows and eases, now and then a storm of about a minute
-- (lightning), then it clears. The arc follows from (seed, time) alone and goes into the savegame (vars), so a reload
-- carries on where it was. Resting or travelling past 2 hours ends it. [Display] OwnWeather = 0 turns it off.
local ownWx = {on = true}
do
	local f = io.open(AppPath .. "MM6_DX9.ini", "r")
	if f then local t = f:read("*a") or ""; f:close(); if t:match("[\r\n]%s*OwnWeather%s*=%s*0") then ownWx.on = false end end
end
local function wxSmooth(a, b, x) local t = (x - a) / (b - a); if t < 0 then t = 0 elseif t > 1 then t = 1 end; return t * t * (3 - 2 * t) end
local function wxProfile(seed)
	local st = math.floor(tonumber(seed) or 1) % 2147483648
	local function r(n) st = (st * 1103515245 + 12345) % 2147483648; return st / 2147483648 * (n or 1) end
	local p = {}
	p.delay, p.build, p.rain, p.clear = 20 + r(100), 150 + r(90), 360 + r(360), 150 + r(90)
	p.r0 = p.delay + p.build; p.c0 = p.r0 + p.rain; p.total = p.c0 + p.clear
	p.P1, p.P2, p.f1, p.f2 = 70 + r(80), 25 + r(30), r(6.2832), r(6.2832)
	local roll = r(1); local n = roll < 0.2 and 0 or roll < 0.75 and 1 or 2
	p.bursts = {}
	local span = (p.rain - 120) / math.max(1, n)
	for i = 1, n do local d = 50 + r(40); p.bursts[i] = {t = p.r0 + 60 + (i - 1) * span + r(math.max(0, span - d)), d = d} end
	return p
end
local function wxLevels(p, t)
	local cloud = wxSmooth(p.delay, p.delay + p.build, t) * (1 - wxSmooth(p.c0 + 0.3 * p.clear, p.total, t))
	local storm = 0
	for _, b in ipairs(p.bursts) do storm = math.max(storm, wxSmooth(b.t, b.t + 15, t) * (1 - wxSmooth(b.t + b.d - 20, b.t + b.d, t))) end
	local rain = 0
	if t >= p.r0 and t < p.total then
		local base = 0.45 + 0.2 * math.sin(6.2832 * t / p.P1 + p.f1) + 0.12 * math.sin(6.2832 * t / p.P2 + p.f2)
		base = math.max(0.15, math.min(0.8, base))
		rain = math.max(base, 0.55 + 0.45 * storm) * wxSmooth(p.r0, p.r0 + 40, t) * (1 - wxSmooth(p.c0, p.c0 + 0.5 * p.clear, t))
	end
	return cloud, rain, storm
end
local function wxGroup()
	local ok, g = pcall(function() return Map.Tilesets[0].Group end)
	return ok and tonumber(g) or 0                              -- (MM6's tile groups: 1 snow, 2 sand)
end
local function wxRainAllowed() local g = wxGroup(); return g ~= 1 and g ~= 2 end
-- 8.84: the snow and desert maps get their own weather too (the Enhancer's snowfall and sand storms - before, without
-- it, they had none): snow days on the snow maps (45 %), now and then a blizzard; sand storms in the desert (30 %).
-- The same day's arc as the rain; no lightning. Mode for ddraw.dll: 5 snow, 6 snowstorm, 7 sand.
local function wxKindFor(roll)
	local g = wxGroup()
	if g == 1 then return roll < 45 and "snow" or "normal" end
	if g == 2 then return roll < 30 and "sand" or "normal" end
	return roll < 60 and "rain" or "normal"
end
local function wxOwn()
	if not ownWx.on then return 0, 0, 0, 0, 0 end
	local okO, outdoor = pcall(function() return Map.IsOutdoor and Map:IsOutdoor() end)
	if not (okO and outdoor) then ownWx.d = nil; return 0, 0, 0, 0, 0 end
	local okM, mapName = pcall(function() return tostring(Map.Name or ""):lower() end)
	local day = math.floor((tonumber(Game.Time) or 0) / ((const and tonumber(const.Day)) or 368640))
	local v = type(vars) == "table" and vars or nil
	if v ~= ownWx.v then ownWx.v = v; ownWx.d = nil end   -- (another game loaded: its own weather state)
	local d = ownWx.d
	if not d or d.map ~= mapName or d.day ~= day then
		-- a new map or a new day: the savegame's state for exactly this map and day, else a new roll
		local sv = v and v.MM6DX9Weather
		d = {map = mapName, day = day}
		if type(sv) == "table" and sv.map == mapName and tonumber(sv.day) == day then
			d.kind, d.seed, d.t = sv.kind, tonumber(sv.seed), tonumber(sv.t) or 0
		elseif d.prevRain and d.prevMap == mapName then d.kind = "normal"
		else
			local roll = math.random(0, 99)
			d.kind = wxKindFor(roll)
			d.seed, d.t = math.random(1, 2147483646), 0
		end
		if d.kind == "rain" or d.kind == "snow" or d.kind == "sand" then d.p = wxProfile(d.seed) end
		ownWx.d = d
		if v then v.MM6DX9Weather = {map = d.map, day = d.day, kind = d.kind, seed = d.seed, t = d.t} end
	end
	local wet = d.kind == "rain" or d.kind == "snow" or d.kind == "sand"
	if not wet or not d.p then return 0, 0, 0, 0, 0 end
	local now = os.clock()
	local dt = d.last and (now - d.last) or 0; d.last = now
	if dt < 0 or dt > 2 then dt = 0 end
	local gt = tonumber(Game.Time) or 0
	if d.gt and gt - d.gt > ((const and tonumber(const.Hour)) or 15360) * 2 then d.t = d.p.total end   -- (rested / travelled: it moved on)
	d.gt = gt
	if i4[0x4BCDD8] == 0 then d.t = d.t + dt end
	if d.t >= d.p.total then d.kind = "normal"; if v then v.MM6DX9Weather = {map = d.map, day = d.day, kind = "normal"} end; return 0, 0, 0, 0, 0 end
	if v and (not d.saveT or d.t - d.saveT >= 2) then d.saveT = d.t; v.MM6DX9Weather = {map = d.map, day = d.day, kind = d.kind, seed = d.seed, t = d.t} end
	local c, r, st = wxLevels(d.p, d.t)
	if d.kind == "snow" then return c * 0.8, r, st, 0, st > 0.5 and 6 or 5 end      -- (8.84: snowfall, a blizzard at its height)
	if d.kind == "sand" then return c * 0.25, r, st, 0, 7 end                        -- (8.84: a sand storm - a clear sky above the dust)
	-- lightning in a storm: a flash now and then (a second one right after it sometimes)
	local flash = 0
	if st > 0.55 then
		local ms = now * 1000
		if not d.nextFlash then d.nextFlash = ms + 2500 + math.random(0, 6000) end
		if ms >= d.nextFlash then d.flashTo = ms + 110 + math.random(0, 90); d.nextFlash = ms + (math.random(0, 3) == 0 and 260 or 3000 + math.random(0, 8000)) end
		if d.flashTo and ms < d.flashTo then flash = 1 end
	else d.nextFlash = nil end
	return c, r, st, flash, 0
end
local function weatherDump(p)
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local lc = type(ge) == "table" and ge.liveCompare
	local c, r, s, mode, roof, flash = 0, 0, 0, 0, 0, 0
	if type(lc) == "table" then
		if type(lc.weatherLevels) == "function" then
			local ok, a, b, d = pcall(lc.weatherLevels)
			if ok then c, r, s = tonumber(a) or 0, tonumber(b) or 0, tonumber(d) or 0 end
		elseif lc.rainTest == true then c, r, s = 1, 1, lc.rainStorm == true and 1 or 0 end
		if lc.rainTest == true and type(ge.settings) == "table" then mode = tonumber(ge.settings.weather) or 0 end
		roof = lc.rainUnderRoof == true and 1 or 0
		flash = (tonumber(lc.lightningPhase) or 0) > 0 and 1 or 0
	end
	if type(lc) ~= "table" then local okW, a, b, d2, f2, m2 = pcall(wxOwn); if okW then c, r, s, flash, mode = a or 0, b or 0, d2 or 0, f2 or 0, m2 or 0 end end   -- (8.44; 8.84: and the snow / sand mode)
	local function k(v) v = math.floor(v * 1000 + 0.5); if v < 0 then v = 0 elseif v > 1000 then v = 1000 end; return v end
	i4[p + 3244] = k(c); i4[p + 3248] = k(r); i4[p + 3252] = k(s)
	i4[p + 3256] = mode; i4[p + 3260] = roof; i4[p + 3264] = flash
	wxSeq = wxSeq % 1000000 + 1
	i4[p + 3268] = wxSeq
	-- ddraw.dll draws the weather: the enhancer's snow (opaque flakes) is not drawn into the picture; its rain and
	-- storm still run (their thunder and lightning timing), ddraw.dll leaves their picture out of the frame
	local api = rawget(_G, "MM6GraphicsEnhancer")
	if type(api) == "table" and type(api.DrawRainTest) == "function" then
		if api.DrawRainTest ~= ownRainTest then origRainTest = api.DrawRainTest; api.DrawRainTest = ownRainTest end
	end
	wxOwnNow = i4[p + 3272] == 1 and (mode == 5 or mode == 6 or mode == 7)   -- (5.89: the sand storm too)
	wxOwnAll = i4[p + 3272] == 1
	if type(api) == "table" and type(api.DrawDepthDistanceFog) == "function" and api.DrawDepthDistanceFog ~= ownDepthFog then
		origDepthFog = api.DrawDepthDistanceFog; api.DrawDepthDistanceFog = ownDepthFog
	end
	if type(lc) == "table" and type(lc.drawStormMist) == "function" and lc.drawStormMist ~= ownStormMist then
		origStormMist = lc.drawStormMist; lc.drawStormMist = ownStormMist
	end
	-- 5.89: the enhancer's sand storm (its orange veil and overlay over the picture, cut off in blocks like its fog) -
	-- ddraw.dll draws the sand storm in the 3D world
	if type(lc) == "table" then
		for _, name in ipairs({"drawSandstormVeil", "drawSandstormOverlay", "drawWorldspaceSand"}) do
			local f = lc[name]
			if type(f) == "function" and not sandWrapped[f] then
				local orig = f
				local w = function(...) if wxOwnAll then return false end return orig(...) end
				sandWrapped[w] = true
				lc[name] = w
			end
		end
	end
end
local function hudDump(p)
	if i4[p + 2596] == 0 then return end
	hudTicks = hudTicks + 1
	if hudTicks < 3 then return end                  -- (6.51: more often - the faces' expressions animate)
	hudTicks = 0
	if not hudBufP then
		local ok, f = pcall(function() return ddrawDll.MM6DX9_HudBuf end)
		if not (ok and f) then return end
		hudBufP = f()
		if not hudBufP or hudBufP == 0 then hudBufP = nil; return end
	end
	local ok, s = pcall(dumpHud)
	if not ok or type(s) ~= "string" or #s >= 16383 then return end
	i4[p + 2592] = 0
	mem.copy(hudBufP, s, #s)
	i4[p + 2588] = #s
	hudSeqW = hudSeqW % 1000000 + 1
	i4[p + 2592] = hudSeqW
end

-- ---- 4.50: commands from ddraw.dll's character screen and HUD (2600 op, 2604 player, 2608..2616 a b c, 2620 seq;
-- answer 2624 seq, 2628 code (2632..2692: backpack sizes of the worn items, w + h * 256): 0 done, 1 no room in the backpack, 2 the skill is missing, 3 cannot be worn there)
-- op 1: wear backpack item a (Items index); op 2: take off slot a into the backpack (b x c cells); op 3: select hero;
-- op 4: use item a on hero b; op 5: mix item a into item b (4: an item is already on the mouse)
local cmdSeqR
local charPaused = false
local SLOT_OF = {[1] = 1, [2] = 1, [3] = 2, [4] = 3, [5] = 0, [6] = 4, [7] = 5, [8] = 6, [9] = 7, [10] = 8, [12] = 9, [13] = 1}
local function freeCells(pl, idx)
	local inv = pl.Inventory
	for c = 0, 125 do
		if inv[c] == idx then
			inv[c] = 0
			for d = 0, 125 do if inv[d] == -(1 + c) then inv[d] = 0 end end
			return true
		end
	end
	return false
end
local function placeInBag(pl, idx, cw, ch)
	local inv = pl.Inventory
	for y = 0, 9 - ch do
		for x = 0, 14 - cw do
			local ok = true
			for yy = y, y + ch - 1 do for xx = x, x + cw - 1 do if inv[yy * 14 + xx] ~= 0 then ok = false end end end
			if ok then
				local c = y * 14 + x
				for yy = y, y + ch - 1 do for xx = x, x + cw - 1 do inv[yy * 14 + xx] = -(1 + c) end end
				inv[c] = idx
				return true
			end
		end
	end
	return false
end
-- 4.71: sort the backpack: the items grouped by kind (weapons, armour, ... scrolls, potions), the bigger first, packed
-- from the top left. The items stay the same (their Items entries); only their places change. When they would not all
-- fit again (MM6 packs differently), by size alone; still not: left as it was.
local function sortInventory(pl)
	local inv = pl.Inventory
	local list = {}
	for c = 0, 125 do
		local idx = inv[c]
		if idx and idx > 0 then
			local x0, y0 = c % 14, math.floor(c / 14)
			local x1, y1 = x0, y0
			for d = 0, 125 do
				if inv[d] == -(1 + c) then
					local x, y = d % 14, math.floor(d / 14)
					if x > x1 then x1 = x end
					if y > y1 then y1 = y end
				end
			end
			local num = pl.Items[idx] and pl.Items[idx].Number or 0
			local okT, tx = pcall(function() return Game.ItemsTxt[num] end)
			local kind = okT and tx and tonumber(tx.EquipStat) or 99
			list[#list + 1] = {idx = idx, w = x1 - x0 + 1, h = y1 - y0 + 1, kind = kind, num = num, c = c}
		end
	end
	if #list == 0 then return 0 end
	local saved = {}; for c = 0, 125 do saved[c] = inv[c] end
	local function try(cmp)
		table.sort(list, cmp)
		for c = 0, 125 do inv[c] = 0 end
		for _, it in ipairs(list) do if not placeInBag(pl, it.idx, it.w, it.h) then return false end end
		return true
	end
	local byKind = function(a, b)
		if a.kind ~= b.kind then return a.kind < b.kind end
		if a.h ~= b.h then return a.h > b.h end
		if a.w ~= b.w then return a.w > b.w end
		if a.num ~= b.num then return a.num < b.num end
		return a.c < b.c
	end
	local bySize = function(a, b)
		if a.h * a.w ~= b.h * b.w then return a.h * a.w > b.h * b.w end
		return byKind(a, b)
	end
	if try(byKind) or try(bySize) then return 0 end
	for c = 0, 125 do inv[c] = saved[c] end
	return 1
end
local function takeOff(pl, slot, cw, ch)
	local idx = pl.EquippedItems[slot]
	if not idx or idx <= 0 then return 0 end
	if not placeInBag(pl, idx, cw, ch) then return 1 end
	pl.EquippedItems[slot] = 0
	pl.Items[idx].BodyLocation = 0
	return 0
end
local function wear(pl, idx, sizes)
	local it = pl.Items[idx]
	if not it or it.Number == 0 then return 3 end
	local tx = Game.ItemsTxt[it.Number]
	local typ = (tx.EquipStat or -1) + 1
	local slot = SLOT_OF[typ]
	if typ == 11 then                                   -- rings: the first free finger, else the first ring
		slot = 10
		for r = 10, 15 do if pl.EquippedItems[r] == 0 then slot = r; break end end
	end
	if not slot then return 3 end
	local sk = tx.Skill
	if type(sk) == "number" and sk >= 0 and sk <= 11 and (pl.Skills[sk] or 0) == 0 then return 2 end
	-- what has to come off first (into the backpack, the new item's cells freed before)
	local off = {slot}
	if typ == 2 then off[#off + 1] = 0 end                                     -- two hands: no shield
	if typ == 5 then
		local m = pl.EquippedItems[1]
		if m > 0 and (Game.ItemsTxt[pl.Items[m].Number].EquipStat or -1) + 1 == 2 then off[#off + 1] = 1 end
	end
	local bx, by
	local inv = pl.Inventory
	for c = 0, 125 do if inv[c] == idx then bx, by = c % 14, math.floor(c / 14) end end
	if not bx then return 3 end
	-- the cells as they were, to put back if there is no room
	local saved = {}; for c = 0, 125 do saved[c] = inv[c] end
	freeCells(pl, idx)
	for _, s in ipairs(off) do
		local o = pl.EquippedItems[s]
		if o > 0 then
			local sz = sizes[s] or {1, 1}
			if takeOff(pl, s, sz[1], sz[2]) ~= 0 then
				for c = 0, 125 do inv[c] = saved[c] end
				return 1
			end
		end
	end
	pl.EquippedItems[slot] = idx
	it.BodyLocation = slot + 1
	return 0
end
-- 4.53: using and mixing items with MM6's own code (as its character screen does with the item in the hand):
-- the item goes onto the mouse (Mouse:AddItem, Player:RemoveFromInventory), then
--  * use (op 4): MM6.exe 0x459040, "the mouse item right-clicked on a hero's face" - books are learned, scrolls cast,
--    potions drunk, herbs eaten, by MM6's rules and with its messages
--  * mix (op 5): MM6.exe 0x410A40, "the mouse item right-clicked on an inventory cell" with the mouse placed over the
--    other item - potions and herbs mixed (or exploding) as MM6 does it
-- and whatever is still on the mouse afterwards goes back into the backpack (Mouse:ReleaseItem).
local function toMouse(pl, idx)
	if Mouse.Item.Number ~= 0 then return false end
	local inv = pl.Inventory
	for c = 0, 125 do
		if inv[c] == idx then
			Mouse:AddItem(pl.Items[idx])
			pl:RemoveFromInventory(c)
			return true
		end
	end
	return false
end
local function backFromMouse() if Mouse.Item.Number ~= 0 then pcall(Mouse.ReleaseItem, Mouse) end end
local function useItem(pl, who, idx, target)
	Game.CurrentPlayer = who
	if not toMouse(pl, idx) then return 4 end
	local ok, err = pcall(mem.call, 0x459040, 1, pl["?ptr"], target + 1, 1)
	backFromMouse()
	if not ok then error(err, 0) end
	return 0
end
local function mixItems(pl, who, idxA, idxB)
	Game.CurrentPlayer = who
	local inv, cb = pl.Inventory, nil
	for c = 0, 125 do if inv[c] == idxB then cb = c end end
	if not cb or idxA == idxB then return 3 end
	if not toMouse(pl, idxA) then return 4 end
	for c = 0, 125 do if inv[c] == idxB then cb = c end end
	local x, y = 14 + (cb % 14) * 32 + 16, 17 + math.floor(cb / 14) * 32 + 16
	local i4m, u4m = mem.i4, mem.u4
	local ox, oy, flag = i4m[0x6A6120], i4m[0x6A6124], i4m[0x4D6158]
	local buf = u4m[0x9B1090]
	local pix = buf ~= 0 and buf + (y * 640 + x) * 4 or nil
	local old = pix and i4m[pix]
	i4m[0x6A6120], i4m[0x6A6124], i4m[0x4D6158] = x, y, 0
	if pix then i4m[pix] = 0 end
	local ok, err = pcall(mem.call, 0x410A40, 0)
	if pix then i4m[pix] = old end
	i4m[0x6A6120], i4m[0x6A6124], i4m[0x4D6158] = ox, oy, flag
	backFromMouse()
	if not ok then error(err, 0) end
	return 0
end
-- 4.70: LB / RB on the pages - the next / previous page the way the enhancer's own chapter icons switch: MM6's exit
-- action of the open page, then (back in the game view) the page's open action. No Escape key: an Escape that reached
-- the game view opened MM6's game menu. Order: Character, Spells, Quests, Notes, Map, Calendar, Rest.
local function refreshKodex()
	pcall(function() rawget(_G, "MM6GraphicsEnhancerBridgeV67").liveCompare.charScreen64.cacheKey = nil end)
end
-- the sort button of the enhancer's backpack (MM6GE_64_CharScreen.lua, added by launch.exe) and X on the controller
local function sortCurrent()
	local who = tonumber(Game.CurrentPlayer) or 0
	local pl = Party.PlayersArray and Party.PlayersArray[who] or Party[who]
	if not pl then return false end
	local ok, r = pcall(sortInventory, pl)
	if not ok then print("MM6DX9Bridge: sort: " .. tostring(r)) end
	refreshKodex()
	return ok and r == 0
end
rawset(_G, "MM6DX9SortInventory", sortCurrent)
local PAGE_OPEN = {{0x6E, "hero"}, {105}, {0xC8}, {0xC9}, {0xCA}, {0xCB}, {104}}
local INFO_PAGE = {[200] = 3, [201] = 4, [202] = 5, [203] = 6}
local pagePending
local function currentPage()
	local sc = Game.CurrentScreen
	if sc == 7 then return 1, 168 end
	if sc == 8 then return 2, 113 end
	if sc == 5 then return 7, 167 end
	if sc == 3 then
		local dlg = mem.u4[0x4D50CC]
		if dlg ~= 0 and mem.i4[dlg + 0x18] == 9 then local pg = INFO_PAGE[mem.i4[dlg + 0x1C]]; if pg then return pg, 113 end end
	end
	return nil
end
-- 4.77: while a page closes and the next opens, the enhancer keeps its last Kodex picture up (as for its own chapter
-- icons) - without it the game view showed for a few frames in between: a stutter
local PAGE_NAME = {[2] = "book", [3] = "quests", [4] = "notes", [5] = "map", [6] = "calendar", [7] = "rest"}
local CHAR_TAB = {[100] = "stats", [101] = "skills", [102] = "awards", [103] = "inventory"}
local function keepPicture(K, cur)
	local buffer = mem.u4[0x9B108C]
	if not buffer or buffer == 0 or type(mem.StaticAlloc) ~= "function" then return end
	K.lastFrame = K.lastFrame or mem.StaticAlloc(640 * 480 * 2)
	if not K.lastFrame or K.lastFrame == 0 then return end
	mem.copy(K.lastFrame, buffer, 640 * 480 * 2)
	K.switching, K.switchTicks = true, 0
	K.switchFrom = cur == 1 and CHAR_TAB[tonumber(Game.CurrentCharScreen) or 100] or PAGE_NAME[cur]
end
local function pageStep(dir)
	local cur, exit = currentPage()
	if not cur then return 3 end
	local nx = (cur - 1 + dir) % 7 + 1
	local o = PAGE_OPEN[nx]
	local prm = o[2] == "hero" and ((tonumber(Game.CurrentPlayer) or 0) + 1) or 0
	Game.Actions:Add(exit, 0)
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local K = type(ge) == "table" and type(ge.liveCompare) == "table" and ge.liveCompare.charScreen64
	if type(K) == "table" then
		-- the enhancer opens it once the game view is back (and keeps its last picture up meanwhile, as for its icons)
		K.pending, K.pendingTicks, K.pendingParam = o[1], 0, prm
		pcall(keepPicture, K, cur)
	else
		pagePending = {o[1], prm, 0}
	end
	return 0
end
-- 4.74: Y on the pages: the character screen's Inventory (from another page: that page closed, the character
-- screen opened, then its Inventory tab)
local invWanted
local function openInventory()
	local sc = Game.CurrentScreen
	if sc == 7 or sc == 15 then
		Game.CurrentCharScreen = 103; refreshKodex(); return 0
	end
	local cur, exit = currentPage()
	if not cur then return 3 end
	local prm = (tonumber(Game.CurrentPlayer) or 0) + 1
	Game.Actions:Add(exit, 0)
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local K = type(ge) == "table" and type(ge.liveCompare) == "table" and ge.liveCompare.charScreen64
	if type(K) == "table" then K.pending, K.pendingTicks, K.pendingParam = 0x6E, 0, prm; pcall(keepPicture, K, cur)
	else pagePending = {0x6E, prm, 0} end
	invWanted = 0
	return 0
end
local function pageTick()
	if invWanted then
		invWanted = invWanted + 1
		if Game.CurrentScreen == 7 then Game.CurrentCharScreen = 103; refreshKodex(); invWanted = nil
		elseif invWanted > 120 then invWanted = nil end
	end
	if not pagePending then return end
	pagePending[3] = pagePending[3] + 1
	if Game.CurrentScreen == 0 then
		local a, prm = pagePending[1], pagePending[2]
		pagePending = nil
		pcall(function() Game.Actions:Add(a, prm) end)
	elseif pagePending[3] > 60 then pagePending = nil end
end
local function command(p)
	local seq = i4[p + 2620]
	if cmdSeqR == nil then cmdSeqR = seq; return end
	if seq == cmdSeqR then return end
	cmdSeqR = seq
	local op, who, a, b, c = i4[p + 2600], i4[p + 2604], i4[p + 2608], i4[p + 2612], i4[p + 2616]
	local code = 3
	local ok, err = pcall(function()
		if op == 3 then
			if who >= 0 and who <= 3 then Game.CurrentPlayer = who end
			code = 0; return
		end
		if op == 6 then code = pageStep(a < 0 and -1 or 1); return end
		if op == 10 then code = openInventory(); return end
		if op == 40 then                                  -- 8.96: MM6 DX9's own patch: the inventory key (a = 1) / the character screen key (a = 0, opens and closes)
			local sc = Game.CurrentScreen
			if a == 0 and sc == 7 then Game.Actions:Add(113, 0); code = 0; return end
			if sc == 7 or sc == 15 then if a == 1 then Game.CurrentCharScreen = 103; refreshKodex() end; code = 0; return end
			if sc ~= 0 then code = 3; return end
			local cp = tonumber(Game.CurrentPlayer) or 0; if cp < 0 or cp > 3 then cp = 0 end
			Game.Actions:Add(0x6E, cp + 1)
			if a == 1 then invWanted = 0 end
			code = 0; return
		end
		if op == 41 then                                  -- 8.97: MM6 DX9's own patch: quick save into slot a (picked by the wrapper: empty or a quick save already), b = hhmm
			if Game.CurrentScreen ~= 0 or a < 0 or a > 39 then code = 3; return end
			local nm = string.format("Quicksave %02d:%02d", math.floor(b / 100) % 100, b % 100)
			local rec = 0x5FB9B8 + a * 100
			for i = 0, 19 do mem.u1[rec + i] = i < #nm and nm:byte(i + 1) or 0 end
			local ok, err = pcall(mem.call, 0x44FEF0, 1, a)
			if Game.CurrentScreen ~= 0 then Game.CurrentScreen = 0 end
			code = ok and 0 or 4; return
		end
		if op == 8 then                                   -- 4.71: LT / RT on the pages: the previous / next hero
			local n = 4
			Game.CurrentPlayer = ((tonumber(Game.CurrentPlayer) or 0) + (a < 0 and -1 or 1)) % n
			refreshKodex(); code = 0; return
		end
		if op == 9 then                                   -- 4.71: D-pad left / right: Stats, Skills, Inventory, Awards
			local order, at = {100, 101, 103, 102}, 1
			local cur = tonumber(Game.CurrentCharScreen) or 100
			for i, v in ipairs(order) do if v == cur then at = i end end
			Game.CurrentCharScreen = order[(at - 1 + (a < 0 and -1 or 1)) % 4 + 1]
			refreshKodex(); code = 0; return
		end
		if op == 12 then                                  -- 8.03: MM6 DX9's character screen is the character screen: the game paused
			if not charPaused then pcall(function() Game.Pause() end); charPaused = true end
			code = 0; return
		end
		if op == 13 then                                  -- 8.03: ... and going on when it closes
			if charPaused then pcall(function() Game.Resume() end); charPaused = false end
			openChest = nil
			code = 0; return
		end
		if op == 16 then                                  -- 8.26: the redrawn spell book: open school a (0..8) of the chosen hero
			local pc = Party[Game.CurrentPlayer or 0]
			if pc and a >= 0 and a <= 8 then pcall(function() pc.SpellBookPage = a end); code = 0 else code = 1 end
			return
		end
		-- (8.29: the hero for 18 / 19 - they came before "pl" is set below, so they did nothing: L3 did not sort)
		local pl = Party.PlayersArray and Party.PlayersArray[who] or Party[who]
		if (op == 18 or op == 19) and not pl then code = 3; return end
		if op == 19 then                                  -- 8.28: sort the hero's backpack (the redrawn screen: L3)
			local ok, r = pcall(sortInventory, pl)
			if not ok then print("MM6DX9Bridge: sort: " .. tostring(r)) end
			code = (ok and r == 0) and 0 or 1; return
		end
		if op == 18 then                                  -- 8.28: try to identify backpack item a (R3) - the hero's Identify Item skill
			local it = pl.Items[a]; if not it or it.Number == 0 then code = 3; return end
			if it.Identified then code = 2; return end
			local tx = Game.ItemsTxt[it.Number]
			local need = tx and tx.IdRepSt or 0
			local lv, ms = 0, 0
			pcall(function() lv, ms = SplitSkill(pl.Skills[const.Skills.IdentifyItem]) end)
			local mult = ms >= 3 and 3 or ms >= 2 and 2 or 1
			if need <= 0 or (ms >= 3) or lv * mult >= need then it.Identified = true; code = 0 else code = 4 end
			return
		end
		if op == 7 then                                   -- X on the backpack page
			if (Game.CurrentScreen ~= 7 and Game.CurrentScreen ~= 15) or tonumber(Game.CurrentCharScreen) ~= 103 then code = 3; return end
			code = sortCurrent() and 0 or 1; return
		end
		local pl = Party.PlayersArray and Party.PlayersArray[who] or Party[who]
		if not pl then return end
		if op == 14 or op == 15 then                      -- 8.04: take chest item a (15: every item) into this hero's backpack
			local cid = MM6DX9ChestNow(); local ch = cid and Map.Chests[cid]
			if not ch then code = 3; return end
			local bin = Game.ChestBin[ch.ChestPicture]; local W, H = bin and bin.Width or 9, bin and bin.Height or 9
			local function takeOne(ci)
				local at
				for c = 0, W * H - 1 do if ch.Inventory[c] == ci then at = c end end
				if not at then return 3 end
				local cw, chh = 1, 1
				for d = 0, W * H - 1 do if ch.Inventory[d] == -(1 + at) then cw = math.max(cw, d % W - at % W + 1); chh = math.max(chh, math.floor(d / W) - math.floor(at / W) + 1) end end
				-- (8.27: gold goes to the party's gold, not into the pack as an item - MM6 keeps its amount in Bonus2)
				do
					local g = ch.Items[ci]; local tx = g and g.Number > 0 and Game.ItemsTxt[g.Number]
					if tx and tx.EquipStat + 1 == const.ItemType.Gold then
						local amount = g.Bonus2 or 0
						if amount > 0 then if Party.AddGold then pcall(Party.AddGold, amount, 0) else Party.Gold = Party.Gold + amount end end
						ch.Inventory[at] = 0
						for d = 0, W * H - 1 do if ch.Inventory[d] == -(1 + at) then ch.Inventory[d] = 0 end end
						g.Number = 0
						return 0
					end
				end
				local slot
				for k = 1, 138 do local it = pl.Items[k]; if it and it.Number == 0 then slot = k; break end end
				if not slot then return 1 end
				local src, dst = ch.Items[ci], pl.Items[slot]
				local size = pl.Items[2]["?ptr"] - pl.Items[1]["?ptr"]
				mem.copy(dst["?ptr"], src["?ptr"], size)
				if not placeInBag(pl, slot, cw, chh) then dst.Number = 0; return 1 end
				ch.Inventory[at] = 0
				for d = 0, W * H - 1 do if ch.Inventory[d] == -(1 + at) then ch.Inventory[d] = 0 end end
				src.Number = 0
				return 0
			end
			if op == 14 then code = takeOne(a); return end
			code = 0
			for c = 0, W * H - 1 do
				local v = ch.Inventory[c]
				if v and v > 0 then local r = takeOne(v); if r ~= 0 then code = r; return end end
			end
			return
		end
		if op == 17 then                                  -- 8.27: put backpack item a into the open chest (the first place it fits)
			local cid = MM6DX9ChestNow(); local ch = cid and Map.Chests[cid]
			if not ch then code = 3; return end
			local bin = Game.ChestBin[ch.ChestPicture]; local W, H = bin and bin.Width or 9, bin and bin.Height or 9
			local it = pl.Items[a]; if not it or it.Number == 0 then code = 3; return end
			local inv = pl.Inventory; local at
			for c2 = 0, 125 do if inv[c2] == a then at = c2 end end
			if not at then code = 3; return end
			local cw, chh = 1, 1
			for d = 0, 125 do if inv[d] == -(1 + at) then cw = math.max(cw, d % 14 - at % 14 + 1); chh = math.max(chh, math.floor(d / 14) - math.floor(at / 14) + 1) end end
			local slot; for k = 1, 140 do local ci = ch.Items[k]; if ci and ci.Number == 0 then slot = k; break end end
			if not slot then code = 1; return end
			local function fits(x, y)
				if x + cw > W or y + chh > H then return false end
				for yy = y, y + chh - 1 do for xx = x, x + cw - 1 do if ch.Inventory[yy * W + xx] ~= 0 then return false end end end
				return true
			end
			local px, py
			for y = 0, H - 1 do for x = 0, W - 1 do if not px and fits(x, y) then px, py = x, y end end end
			if not px then code = 1; return end
			local size = pl.Items[2]["?ptr"] - pl.Items[1]["?ptr"]
			mem.copy(ch.Items[slot]["?ptr"], it["?ptr"], size)
			local c0 = py * W + px
			for yy = py, py + chh - 1 do for xx = px, px + cw - 1 do local cc = yy * W + xx; ch.Inventory[cc] = cc == c0 and slot or -(1 + c0) end end
			inv[at] = 0
			for d = 0, 125 do if inv[d] == -(1 + at) then inv[d] = 0 end end
			it.Number = 0
			code = 0; return
		end
		if op == 11 then                                  -- 8.02: move backpack item a so its top left is cell (b, c)
			local inv = pl.Inventory
			local at
			for cc = 0, 125 do if inv[cc] == a then at = cc end end
			if not at then code = 3; return end
			local cw, ch = 1, 1
			for d = 0, 125 do if inv[d] == -(1 + at) then cw = math.max(cw, d % 14 - at % 14 + 1); ch = math.max(ch, math.floor(d / 14) - math.floor(at / 14) + 1) end end
			if b < 0 or c < 0 or b + cw > 14 or c + ch > 9 then code = 1; return end
			freeCells(pl, a)
			local ok = true
			for yy = c, c + ch - 1 do for xx = b, b + cw - 1 do if inv[yy * 14 + xx] ~= 0 then ok = false end end end
			local dst = ok and (c * 14 + b) or at
			for yy = math.floor(dst / 14), math.floor(dst / 14) + ch - 1 do for xx = dst % 14, dst % 14 + cw - 1 do inv[yy * 14 + xx] = -(1 + dst) end end
			inv[dst] = a
			code = ok and 0 or 1; return
		end
		if op == 2 then code = takeOff(pl, a, b, c)
		elseif op == 4 then code = useItem(pl, who, a, b)
		elseif op == 5 then code = mixItems(pl, who, a, b)
		elseif op == 1 then
			-- the backpack size (cells) of what may have to come off: 2632 + slot * 4 = w + h * 256
			local sizes = {}
			for s = 0, 15 do
				local v = i4[p + 2632 + s * 4]
				sizes[s] = {math.max(1, v % 256), math.max(1, math.floor(v / 256) % 256)}
			end
			code = wear(pl, a, sizes)
		end
		if code == 0 then charTicks = 30 end                -- (the character screen gets the new state at once)
	end)
	if not ok then print("MM6DX9Bridge: " .. tostring(err)); code = 3 end
	i4[p + 2628] = code
	i4[p + 2624] = seq
end

-- ---- 5.51: the Kodex chest window's "Loot All" (AutoLoot.lua) and its buttons' highlight
-- AutoLoot tests its button with Mouse.GetPos against MM6's old chest layout (366,50 96x22). On the enhancer's Kodex
-- chest window the button is drawn elsewhere (beside Close) - and that old rectangle lies over the top right cells of
-- the chest grid as the enhancer lays it out for MM6 (40,56): a click there was taken by AutoLoot as "Loot All" and
-- the item never reached MM6. While the Kodex chest window is up, Mouse.GetPos says: on the drawn Loot All button ->
-- the middle of AutoLoot's rectangle; anywhere else inside that rectangle -> off it. Everything else unchanged.
local AL = {x0 = 366, y0 = 50, x1 = 461, y1 = 71, cx = 414, cy = 61}
local function kodexK()
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local lc = type(ge) == "table" and ge.liveCompare
	local K = type(lc) == "table" and lc.charScreen64
	if type(K) ~= "table" or not (K.on and K.session) then return nil end
	return K, lc, ge
end
local function kodexApi()
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local api = type(ge) == "table" and ge.GraphicsEnhancerApi
	local k = type(api) == "table" and api.Kodex
	return type(k) == "table" and k or nil
end
local function kodexActive(kind)
	local k = kodexApi()
	if not (k and type(k.Active) == "function") then return false end
	local ok, on = pcall(k.Active, kind)
	return ok and on == true
end
local function inR(x, y, r) return r and x and y and x >= r[1] and x <= r[3] and y >= r[2] and y <= r[4] end
local function chestRects()                          -- the drawn Loot All and Close buttons {x0, y0, x1, y1}
	local K, lc = kodexK()
	if not K or Game.CurrentScreen ~= 10 or not kodexActive("chest") then return nil end
	local loot = type(K.chestLoot) == "table" and K.chestLoot or nil
	local close
	local hs = lc.hudScreens87
	local c = type(hs) == "table" and type(hs.chestLayout) == "table" and hs.chestLayout.kodex and hs.chestLayout.close
	if type(c) == "table" and tonumber(c.x) then close = {c.x, c.y, c.x + (c.w or 120) - 1, c.y + (c.h or 22) - 1} end
	return K, loot, close
end
local lootForce = false
local function installMouseProxy()
	local real = rawget(_G, "Mouse")
	if real == nil or rawget(_G, "MM6DX9MouseProxy") == real then return true end
	local okG, rawGet = pcall(function() return real.GetPos end)
	if not okG or type(rawGet) ~= "function" then return false end
	local function getPos(...)
		local x, y = rawGet(...)
		local okC, K, loot = pcall(chestRects)
		if okC and K then
			if lootForce or (loot and inR(K.mx, K.my, loot)) then return AL.cx, AL.cy end
			local nx, ny = tonumber(x), tonumber(y)
			if nx and ny and nx >= AL.x0 and nx <= AL.x1 and ny >= AL.y0 and ny <= AL.y1 then return -1, -1 end
		end
		return x, y
	end
	local proxy = setmetatable({}, {
		__index = function(_, k) if k == "GetPos" then return getPos end return real[k] end,
		__newindex = function(_, k, v) real[k] = v end,
	})
	rawset(_G, "Mouse", proxy)
	rawset(_G, "MM6DX9MouseProxy", proxy)
	return true
end
local proxyDone, proxyTries = false, 0
local function proxyTick()
	if proxyDone or proxyTries > 600 then return end
	proxyTries = proxyTries + 1
	local ok, r = pcall(installMouseProxy)
	if ok and r then proxyDone = true end
end
pcall(proxyTick)

-- the hovered Kodex button lit, as the enhancer's own buttons elsewhere: the chest window's Loot All and Close, the
-- house's Back / Travel / Leave / Enter
local CLOSE_TEXT = {fr = "Fermer", it = "Chiudi", es = "Cerrar", ru = "\208\151\208\176\208\186\209\128\209\139\209\130\209\140"}
local function closeLabel(ge)
	local lang = "en"
	if type(ge) == "table" and type(ge.effectiveLanguage) == "function" then
		local ok, l = pcall(ge.effectiveLanguage); if ok and type(l) == "string" then lang = l end
	end
	if CLOSE_TEXT[lang] then return CLOSE_TEXT[lang] end
	local lc = type(ge) == "table" and ge.liveCompare
	if type(lc) == "table" and type(lc.uiText) == "function" then
		local ok, t = pcall(lc.uiText, "Close"); if ok and type(t) == "string" and t ~= "" then return t end
	end
	return "Close"
end
local function drawHover()
	local k = kodexApi()
	if not (k and type(k.Button) == "function") then return end
	local K, loot, close = chestRects()
	if K then
		-- (5.56: lit only under the pointer - the enhancer draws Loot All lit all the time)
		if loot and K.lootLabel then k.Button(loot[1], loot[2], loot[3], loot[4], K.lootLabel, inR(K.mx, K.my, loot) and "hover" or nil) end
		if close and inR(K.mx, K.my, close) then
			local _, _, ge = kodexK()
			k.Button(close[1], close[2], close[3], close[4], closeLabel(ge), "hover")
		end
		return
	end
	K = kodexK()
	if not K or not kodexActive("house") or type(K.houseRegions) ~= "table" or type(K.houseExits) ~= "function" then return end
	local okE, exits = pcall(K.houseExits)
	if not okE or type(exits) ~= "table" then return end
	-- (the enhancer puts the exit buttons first, the way out on the right: region 1 = the last exit)
	for j = 1, #exits do
		local r, e = K.houseRegions[j], exits[#exits - j + 1]
		if type(r) == "table" and #r == 6 and type(e) == "table" and type(e[1]) == "string" then
			-- (5.56: every exit drawn again - lit only under the pointer; the enhancer lit Enter / Travel all the time)
			k.Button(r[1], r[2], r[3], r[4], e[1], inR(K.mx, K.my, r) and "hover" or nil)
		end
	end
end
-- 5.64: (5.62 cleared MM6's whole 640x480 picture while its menu was up - the enhancer takes its menu's background
-- from that picture, found nothing and drew no menu at all.) Only the floppy disk MM6 draws in the corner of its game
-- menu (about 594-623, 399-460) is cleared to the key colour now, so it is not in the background the enhancer takes.
local function hideFloppy()
	if Game.CurrentScreen ~= 1 or mem.i4[0x5F811C] ~= -1 then return end
	-- (5.72: only before the enhancer's menu is drawn - over its finished menu the cleared corner showed as a magenta
	--  block in the help panel)
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local gm = type(ge) == "table" and type(ge.liveCompare) == "table" and ge.liveCompare.gameMenu65
	if type(gm) == "table" and (gm.active or gm.session) then return end
	local buf = mem.u4[0x9B108C]
	if not buf or buf == 0 then return end
	-- (5.73: not the key colour - the enhancer's menu backdrop is taken from this picture as it is, the key showed as a
	--  magenta block there: each row of the corner gets the pixel left of it, the backdrop just goes on)
	for y = 392, 467 do
		local row = buf + y * 1280
		local c = mem.u2[row + 585 * 2]
		for x = 586, 629 do mem.u2[row + x * 2] = c end
	end
end
function events.AfterDrawDialogs() pcall(drawHover); pcall(hideFloppy) end

-- 5.52: the Kodex house window on MM6's travel (17) and enter-a-dungeon (18) screens: its Back / Travel / Enter buttons
-- were sent to fixed places of MM6's old screen, where nothing was - neither worked (the picture, MM6's own big button,
-- did). Now Back is MM6's own cancel button and Travel / Enter is the action of that big button, the same as a click on the picture.
local escCount = 0
local function bigButtonAction()
	local dlg = mem.u4[0x4D50CC]
	if not dlg or dlg == 0 then return nil end
	local ptr, guard, best, ba, bp = mem.u4[dlg + 0x4C], 0, 0, nil, nil
	while ptr ~= 0 and guard < 64 do
		guard = guard + 1
		local w, h = mem.i4[ptr + 8], mem.i4[ptr + 12]
		if w > 0 and h > 0 and w * h > best then best, ba, bp = w * h, mem.i4[ptr + 0x20], mem.i4[ptr + 0x24] end
		ptr = mem.u4[ptr + 0x30]
	end
	if best < 100 * 60 then return nil end
	return ba, bp
end
-- the dialog's other button (not the big picture): its cancel, the one nearest MM6's old Back place (603,329)
local function cancelButtonAction()
	local dlg = mem.u4[0x4D50CC]
	if not dlg or dlg == 0 then return nil end
	local list, ptr, guard, big, bigI = {}, mem.u4[dlg + 0x4C], 0, 0, nil
	while ptr ~= 0 and guard < 64 do
		guard = guard + 1
		local x, y, w, h = mem.i4[ptr], mem.i4[ptr + 4], mem.i4[ptr + 8], mem.i4[ptr + 12]
		if w > 0 and h > 0 then
			list[#list + 1] = {x + w / 2, y + h / 2, mem.i4[ptr + 0x20], mem.i4[ptr + 0x24]}
			if w * h > big then big, bigI = w * h, #list end
		end
		ptr = mem.u4[ptr + 0x30]
	end
	local best, ba, bp = 1e9, nil, nil
	for i, b in ipairs(list) do
		if i ~= bigI then
			local d = (b[1] - 603) ^ 2 + (b[2] - 329) ^ 2
			if d < best then best, ba, bp = d, b[3], b[4] end
		end
	end
	return ba, bp
end
local houseUpSwallow = false
local function houseClick(t)
	if t.Msg == 0x202 and houseUpSwallow then houseUpSwallow = false; t.Handled, t.Result = true, 0; return end
	if t.Msg ~= 0x201 and t.Msg ~= 0x203 then return end
	local sc = Game.CurrentScreen
	if sc ~= 17 and sc ~= 18 then return end
	local K = kodexK()
	if not K or not kodexActive("house") or type(K.houseRegions) ~= "table" or type(K.houseExits) ~= "function" then return end
	local okE, exits = pcall(K.houseExits)
	if not okE or type(exits) ~= "table" then return end
	for j = 1, #exits do
		local r, e = K.houseRegions[j], exits[#exits - j + 1]
		if type(r) == "table" and #r == 6 and type(e) == "table" and inR(K.mx, K.my, r) then
			if e[4] then                                   -- Travel / Enter / Leave
				local a, prm = bigButtonAction()
				if not a then return end
				pcall(function() Game.Actions:Add(a, prm) end)
			else                                           -- Back: MM6's own cancel button of this dialog (5.55: not Escape -
				-- an Escape could go on to the game view and open the game menu)
				local a, prm = cancelButtonAction()
				if not a then a, prm = 113, 0 end
				pcall(function() Game.Actions:Add(a, prm) end)
			end
			houseUpSwallow = true
			t.Handled, t.Result = true, 0
			return
		end
	end
end
function events.WindowMessage(t) pcall(houseClick, t) end

-- the drawn Loot All button for ddraw.dll (controller X in the chest window: a click there), 640x480 as drawn
local function publishLoot(p)
	local okC, K, loot = pcall(chestRects)
	if okC and K and loot then
		i4[p + 3276] = loot[1]; i4[p + 3280] = loot[2]; i4[p + 3284] = loot[3] - loot[1] + 1; i4[p + 3288] = loot[4] - loot[2] + 1
	else
		i4[p + 3284] = 0
	end
end

-- 5.59: will the enhancer draw its own game menu (its New HUD on, its menu module ready)? 3296: 1 yes, 0 no - ddraw.dll
-- then opens its own game menu at once instead of letting MM6's old one show
local function publishMenuWill(p)
	local will = 0
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local lc = type(ge) == "table" and ge.liveCompare
	if type(lc) == "table" and type(ge.settings) == "table" and ge.settings.newHUD == true and type(lc.gameMenu65) == "table"
		and type(lc.pauseMenu59) == "table" and lc.pauseMenu59.ready then will = 1 end
	i4[p + 3296] = will
	-- 5.60: is the enhancer's game menu on screen now (3300)
	local up = 0
	local gm = type(lc) == "table" and lc.gameMenu65
	if type(gm) == "table" and gm.session and gm.frame and type(gm.isActive) == "function" then
		local ok, a = pcall(gm.isActive); if ok and a and Game.CurrentScreen == 1 then up = 1 end
	end
	i4[p + 3300] = up
	-- 5.91: its list's scroll (rows) and how far it can go, for the D-pad at the end of the list
	local sc, mx = 0, 0
	if up == 1 then
		pcall(function() sc = tonumber(gm.scroll and gm.scroll[gm.cat]) or 0; mx = tonumber(gm.maxScroll) or 0 end)
	end
	i4[p + 3328] = sc; i4[p + 3332] = mx
end
-- 5.69: MM6 DX9's own menus from the enhancer's game menu (Experimental: rows launch.exe adds to MM6GE_65_GameMenu.lua):
-- 3304 = count * 16 + which (1 its menu, 2 controller & display, 3 graphics) - ddraw.dll opens it
rawset(_G, "MM6DX9Bridge", true)
local openSeq = 0
local function openDx9Menu(op)
	local p = Shared()
	if not p then return false end
	openSeq = openSeq % 100000 + 1
	i4[p + 3304] = openSeq * 16 + (tonumber(op) or 1) % 16
	return true
end
-- 5.71: MM6 DX9's settings in the enhancer's game menu (pages Display & performance, Effects, Gameplay, Controller):
-- ddraw.dll writes the rows into its buffer (MM6DX9_SetBuf; 3308 length, 3312 count), a step goes back through
-- 3316 count, 3320 row, 3324 direction
local setPages, setSeqR, setBufP, stepSeqW = {}, -1, nil, 0
local function readSettings(p)
	local seq = i4[p + 3312]
	if seq == setSeqR then return end
	if not setBufP then
		local ok, f = pcall(function() return ddrawDll.MM6DX9_SetBuf end)
		if not (ok and f) then return end
		setBufP = f()
		if not setBufP or setBufP == 0 then setBufP = nil; return end
	end
	local n = i4[p + 3308]
	if n <= 0 or n > 32000 then return end
	local okS, t = pcall(mem.string, setBufP, n, true)
	if not okS or type(t) ~= "string" then return end
	setSeqR = seq
	local pages = {}
	for line in t:gmatch("[^\n]+") do
		local page, kind, id, label, value, help = line:match("^([^\t]*)\t([^\t]*)\t([^\t]*)\t([^\t]*)\t([^\t]*)\t?(.*)$")
		if page then
			pages[page] = pages[page] or {}
			local l = pages[page]
			if kind == "h" then l[#l + 1] = {kind = "head", label = label}
			else l[#l + 1] = {kind = "dx9set", id = tonumber(id), label = label, value = value, help = help} end
		end
	end
	setPages = pages
	local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67")
	local gm = type(ge) == "table" and type(ge.liveCompare) == "table" and ge.liveCompare.gameMenu65
	if type(gm) == "table" then gm.dirty = true end
end
local function settingsOf(page) return setPages[page] or {} end
local function settingsStep(id, dir)
	local p = Shared()
	if not p or not tonumber(id) then return false end
	i4[p + 3320] = tonumber(id); i4[p + 3324] = (tonumber(dir) or 1) < 0 and -1 or 1
	stepSeqW = (i4[p + 3316] % 1000000) + 1
	i4[p + 3316] = stepSeqW
	return true
end
local gpuTicks, worldTicks = 0, 0
local lastStatus
local forceTicks = 100          -- first check about half a second after the enhancer is up
local function step()
	local p = Shared()
	if not p then return end
	i4[p + 8] = (i4[p + 8] + 1) % 1000000
	do local ss = rawget(_G, "MM6DX9SkipState"); if ss then i4[p + 3336] = ss end end
	publishTargets(p)
	do local ge = rawget(_G, "MM6GraphicsEnhancerBridgeV67"); if type(ge) == "table" then
		if ge.mm6dx9HoldFrame ~= holdFrame then ge.mm6dx9HoldFrame = holdFrame end
		if ge.mm6dx9HoldMenu ~= holdMenu then ge.mm6dx9HoldMenu = holdMenu end
		if ge.mm6dx9OpenMenu ~= openDx9Menu then ge.mm6dx9OpenMenu = openDx9Menu end
		if ge.mm6dx9Settings ~= settingsOf then ge.mm6dx9Settings = settingsOf end
		if ge.mm6dx9SetStep ~= settingsStep then ge.mm6dx9SetStep = settingsStep end
		pcall(holdMenu)                                    -- (keeps "seen drawn" up to date)
	end end
	pcall(nativeAction, p)
	pcall(command, p)
	pcall(publishLoot, p)
	pcall(publishMenuWill, p)
	pcall(readSettings, p)
	proxyTick()
	pcall(pageTick)
	pcall(charDump, p)
	pcall(hudDump, p)
	pcall(weatherDump, p)
	local api = rawget(_G, "MM6GraphicsEnhancer")
	if type(api) ~= "table" or type(api.GetState) ~= "function" then
		local ls = rawget(_G, "MM6GraphicsEnhancerLoaderStatus")
		local code, msg = 1, "MM6 Graphics Enhancer not loaded"
		if type(ls) == "table" and ls.failedModule then
			code, msg = 3, tostring(ls.failedModule) .. ": " .. tostring(ls.error)
		end
		if lastStatus ~= msg then lastStatus = msg; setStatus(p, code, msg) end
		return
	end
	if lastStatus ~= "ok" then lastStatus = "ok"; setStatus(p, 2, "") end
	glVsync()
	hookWorld()
	local seq = i4[p + 12]
	if seq ~= i4[p + 24] then
		local ok, err = pcall(apply, api, i4[p + 16], i4[p + 20])
		if not ok then print("MM6DX9Bridge: " .. tostring(err)) end
		writeState(p, api)
		i4[p + 24] = seq
		frames = 0
	else
		frames = frames + 1
		if frames >= 30 or i4[p + 28] == 0 then frames = 0; writeState(p, api) end
	end
	-- Direct3D 9 draws everything: the enhancer's OpenGL renderer stays off. (4.15: its own counter - the GPU world's
	-- check below reset the shared one first, so this never ran: a preset could switch OpenGL on, the enhancer's frames
	-- then went to its OpenGL window, past Direct3D 9 and RTX Remix - a black screen)
	if noGpu then
		gpuTicks = gpuTicks + 1
		if gpuTicks >= 20 then
			gpuTicks = 0
			local s = stateOf(api)
			if s and s[6] == 1 then pcall(api.SetGpuRenderer, false); print("MM6DX9Bridge: the enhancer's OpenGL renderer was on - switched off (only Direct3D 9 draws)") end
		end
	end
	-- the 3D world on the graphics card is drawn under the Full HD frame: with it on, the Full HD world (and its New HUD)
	-- stay on whatever Force Full HD says - with Full HD off the frame would be MM6's own 640x480 CPU picture
	if gpuWorld and not force1080 then
		worldTicks = worldTicks + 1
		if worldTicks >= 30 and Game.CurrentScreen == 0 then
			worldTicks = 0
			local s = stateOf(api)
			if s and fullHDFails < 3 then
				if s[7] ~= 1 then pcall(api.SetNewHUD, true) end
				if s[5] ~= 1 then
					local ok, r = pcall(api.SetFullHD, true)
					if not ok or r ~= true then fullHDFails = fullHDFails + 1 end
				end
			end
		end
	end
	if force1080 then
		forceTicks = forceTicks + 1
		if forceTicks >= 30 and Game.CurrentScreen == 0 then
			forceTicks = 0
			local ok, err = pcall(enforce1080, api)
			if not ok then print("MM6DX9Bridge: " .. tostring(err)) end
		end
	end
end

-- ---- 4.46: MM6's full-screen movies in RTX mode (the death movie 'losegame', the intro, the ending). MM6 writes each
-- frame straight into the DirectDraw primary surface, without a present: through DxWrapper into RTX Remix nothing
-- reached the screen (20 s of no picture). MM6's movie routine is taken here as the enhancer does for its 16:9
-- movies: Smacker decodes the frame, ddraw.dll shows it through RTX Remix's device, then the next frame or the end.
-- If ddraw.dll cannot show it, MM6's own routine runs as before.
local MOVIE_FRAME, MOVIE_END, MOVIE_OBJ = 0x4A5E00, 0x4A5D10, 0x9DE330
local SMACK_DOFRAME, SMACK_NEXTFRAME = 0x4B92AC, 0x4B92D8
if remix and type(mem.hookfunction) == "function" then
	pcall(mem.hookfunction, MOVIE_FRAME, 1, 3, function(d, def, this, wnd, y, flag)
		local u4 = mem.u4
		local p = Shared()
		local f
		if p and ddrawDll then
			local okF, g = pcall(function() return ddrawDll.MM6DX9_MovieFrame end)
			if okF then f = g end
		end
		if this ~= MOVIE_OBJ or not f then return def(this, wnd, y, flag) end
		local smk, buf = u4[this + 0x34], u4[this + 0x3C]
		if smk == 0 or buf == 0 then return def(this, wnd, y, flag) end
		i4[p + 2552] = 0; i4[p + 2556] = 0
		local okR, ready = pcall(f)                     -- (no frame: can ddraw.dll show movies now?)
		if not (okR and ready == 1) then return def(this, wnd, y, flag) end
		mem.call(u4[SMACK_DOFRAME], 0, smk)
		i4[p + 2552] = smk; i4[p + 2556] = buf
		pcall(f)
		if u4[smk + 0x374] == u4[smk + 0xC] - 1 and u4[this + 0x10] == 0 then
			mem.call(MOVIE_END, 1, this)
		else
			mem.call(u4[SMACK_NEXTFRAME], 0, smk)
		end
		return 0
	end)
end

-- ---- 7.66: without the Graphics Enhancer (RTX mode, GPU world): MM6's own drawing of the 3D view on the processor is
-- skipped - RTX Remix draws the world, MM6's picture of it was covered and never seen. ddraw.dll fills MM6's picking
-- buffer instead (what is under the mouse, which monster is in view), as it did for the enhancer's Full HD world. Only
-- in the game view and only when ddraw.dll says it drew the picking buffer; everything else (dialogs and loading
-- screens draw the world through the same routine, the first 3 s on a map) goes MM6's own way.
-- [Display] SkipMM6World=0 in MM6_DX9.ini turns it off.
local WORLD_DRAW, WORLD_DRAW_HEAD = 0x469FF0, {0xA1, 0xA8, 0x8C, 0x90, 0x00}
local skipWorld = true
do
	local f = io.open(AppPath .. "MM6_DX9.ini", "r")
	if f then local t = f:read("*a") or ""; f:close(); if t:match("[\r\n]%s*SkipMM6World%s*=%s*0") then skipWorld = false end end
	local g = io.open(AppPath .. "Scripts\\General\\MM6GraphicsEnhancer.lua", "r")
	if g then g:close(); skipWorld = false end            -- (the enhancer installed: its own Full HD hooks this routine)
end
local function skipState(v) rawset(_G, "MM6DX9SkipState", v) end
if not skipWorld then skipState(3) elseif not (remix and gpuWorld) then skipState(4) end
-- 7.88: MM6's own world (the GPU world off) at the window's resolution and shape: outdoors MM6 draws it in several
-- passes, each one 640x480 piece of the big picture (ddraw.dll moves MM6's projection for each and copies the piece
-- out - regworld.cpp). [Display] RegularWorldHD=0 turns it off.
local regHD = skipWorld
do
	local f = io.open(AppPath .. "MM6_DX9.ini", "r")
	if f then local t = f:read("*a") or ""; f:close(); if t:match("[\r\n]%s*RegularWorldHD%s*=%s*0") then regHD = false end end
end
rawset(_G, "MM6DX9RegHD", regHD)
local function regDraw(def, moved)
	local d = ddrawDll
	local okB, n = pcall(function() return d.MM6DX9_RegBegin() end)
	if not okB or not n or n <= 0 then
		local okN, need = pcall(function() return d.MM6DX9_RegNeedFull() end)
		if okN and need == 1 then
			-- (the last frame was drawn in passes: MM6's list of visible surfaces is the last pass's - rebuilt)
			local fl = mem.u4[0x90E838]
			if fl % 4 < 2 then mem.u4[0x90E838] = fl + 2 end
			local r = def(2)
			mem.u4[0x90E838] = fl
			return r
		end
		return def(moved)
	end
	local ret
	local ok = pcall(function()
		for i = 0, n - 1 do
			d.MM6DX9_RegPass(i)
			ret = def(2)
			d.MM6DX9_RegTile(i)
		end
	end)
	pcall(function() d.MM6DX9_RegEnd(ok and 1 or 0) end)
	if not ok then return def(moved) end
	return ret
end
if ((gpuWorld and skipWorld) or regHD) and type(mem.hookfunction) == "function" then
	local okHead = true
	for i = 1, #WORLD_DRAW_HEAD do okHead = okHead and mem.u1[WORLD_DRAW + i - 1] == WORLD_DRAW_HEAD[i] end
	if gpuWorld and skipWorld then skipState(okHead and 1 or 2) end
	if okHead then
		local hdF
		pcall(mem.hookfunction, WORLD_DRAW, 1, 0, function(d, def, moved)
			local p = Shared()
			if p then i4[p + 3340] = i4[p + 3340] + 1 end
			if not (p and ddrawDll) or i4[0x5F811C] ~= -1 or i4[0x4BCDD8] ~= 0 or i4[0x6107D4] ~= 2 then return def(moved) end
			if gpuWorld and skipWorld then
				if not hdF then local ok, f = pcall(function() return ddrawDll.MM6DX9_HDWorld end); if ok and f then hdF = f end end
				local u4 = mem.u4
				local col, ref = u4[0x9B108C], u4[0x9B1090]
				if hdF and col ~= 0 and ref ~= 0 then
					i4[p + 2532] = 640; i4[p + 2536] = 480; i4[p + 2540] = i4[0x971074]; i4[p + 2544] = col; i4[p + 2548] = ref
					local ok, r = pcall(hdF)
					if ok and r == 1 then return 0 end
				end
			end
			if regHD then return regDraw(def, moved) end
			return def(moved)
		end)
	end
end

-- ---- 7.74: the same indoors. MM6's indoor drawing (0x4346E0, called from 0x437040 with its view block in ecx) first sets
-- up its camera and works out what is in view (0x433040 - kept: the GPU world takes its indoor camera from there), then
-- draws every wall, floor and sprite on the processor - that part is skipped when ddraw.dll filled the picking buffer.
local INDOOR_DRAW, INDOOR_DRAW_HEAD, INDOOR_SETUP = 0x4346E0, {0x51, 0x53, 0x56, 0x57, 0xE8}, 0x433040
-- 8.31: indoors at the window's resolution (the GPU world off): MM6's BSP renderer draws the big picture in 640x480
-- pieces, each pass with the whole 640x480 viewport; ddraw.dll puts each piece's projection into the renderer's camera
-- right after MM6 filled it (0x433051, MM6DX9_RegInCam).
local partOk = mem.u1[0x46A290] == 0x83 and mem.u1[0x46A291] == 0xEC and mem.u1[0x46A292] == 0x08 and mem.u1[0x4371BE] == 0xE8
local function regDrawIn(def, block)
	local d = ddrawDll
	local okB, n = pcall(function() return d.MM6DX9_RegBeginIn(block) end)
	if not okB or not n or n <= 0 then return def(block) end
	local sv = {}
	for o = 0x2C, 0x38, 4 do sv[o] = i4[block + o] end
	local ret
	local ok = pcall(function()
		for i = 0, n - 1 do
			i4[block + 0x2C], i4[block + 0x30], i4[block + 0x34], i4[block + 0x38] = 0, 0, 639, 479
			d.MM6DX9_RegPass(i)
			ret = def(block)
			-- (the indoor light particles - drawn by 0x437040 right after: into every piece too, with its projection)
			if partOk then pcall(mem.call, 0x46A290, 0) end
			d.MM6DX9_RegTile(i)
		end
	end)
	for o = 0x2C, 0x38, 4 do i4[block + o] = sv[o] end
	pcall(function() d.MM6DX9_RegEnd(ok and 1 or 0) end)
	if not ok then return def(block) end
	return ret
end
if regHD and type(mem.autohook) == "function" then
	-- 0x433051: mov eax, [0x908EE8] - the instruction right after 0x433040's call of 0x434480
	local CAM_AFTER, CAM_BYTES = 0x433051, {0xA1, 0xE8, 0x8E, 0x90, 0x00}
	local ok = mem.u1[CAM_AFTER - 5] == 0xE8
	for i = 1, #CAM_BYTES do ok = ok and mem.u1[CAM_AFTER + i - 1] == CAM_BYTES[i] end
	if ok then
		local camF
		pcall(mem.autohook, CAM_AFTER, function()
			if not ddrawDll then return end
			if not camF then local ok2, f = pcall(function() return ddrawDll.MM6DX9_RegInCam end); if ok2 and f then camF = f else return end end
			pcall(camF)
		end, 5)
	end
end
if ((gpuWorld and skipWorld) or regHD) and type(mem.hookfunction) == "function" and type(mem.call) == "function" then
	local okHead = true
	for i = 1, #INDOOR_DRAW_HEAD do okHead = okHead and mem.u1[INDOOR_DRAW + i - 1] == INDOOR_DRAW_HEAD[i] end
	-- (the call in it must still go to 0x433040)
	okHead = okHead and (mem.u4[INDOOR_DRAW + 5] + INDOOR_DRAW + 9) % 0x100000000 == INDOOR_SETUP
	if okHead then
		local hdF
		pcall(mem.hookfunction, INDOOR_DRAW, 1, 0, function(d, def, block)
			local p = Shared()
			if p then i4[p + 3340] = i4[p + 3340] + 1 end
			if not (p and ddrawDll) or i4[0x5F811C] ~= -1 or i4[0x4BCDD8] ~= 0 or i4[0x6107D4] ~= 1 then return def(block) end
			if not (gpuWorld and skipWorld) then
				if regHD then return regDrawIn(def, block) end
				return def(block)
			end
			if not hdF then local ok, f = pcall(function() return ddrawDll.MM6DX9_HDWorld end); if ok and f then hdF = f else return def(block) end end
			local u4 = mem.u4
			local col, ref = u4[0x9B108C], u4[0x9B1090]
			if col == 0 or ref == 0 then return def(block) end
			local okS = pcall(mem.call, INDOOR_SETUP, 1, block)
			if not okS then return def(block) end
			i4[p + 2532] = 640; i4[p + 2536] = 480; i4[p + 2540] = i4[0x971074]; i4[p + 2544] = col; i4[p + 2548] = ref
			local ok, r = pcall(hdF)
			if ok and r == 1 then return 0 end
			return def(block)
		end)
	end
end

-- ---- 7.85: GrayFace's patch puts its own copy of MM6's picking buffer back after the world is drawn - right before
-- MM6's "mov ecx, 0x523F48" at 0x4352A5 (outdoors) and 0x4371C3 (indoors). That copy is from the last time MM6 drew
-- the world itself, so with MM6's drawing skipped every click looked at an old picture. Right there, ddraw.dll's
-- picking (made for the view on screen) is written back over it.
if ((gpuWorld and skipWorld) or regHD) and type(mem.autohook) == "function" then
	local RESTORE_BYTES = {0xB9, 0x48, 0x3F, 0x52, 0x00}
	local restoreF
	for _, site in ipairs({0x4352A5, 0x4371C3}) do
		local ok = true
		for i = 1, #RESTORE_BYTES do ok = ok and mem.u1[site + i - 1] == RESTORE_BYTES[i] end
		if ok then
			pcall(mem.autohook, site, function()
				if not ddrawDll then return end
				if not restoreF then local ok2, f = pcall(function() return ddrawDll.MM6DX9_RestorePick end); if ok2 and f then restoreF = f else return end end
				pcall(restoreF)
			end, 5)
		end
	end
end

-- ---- 8.01: MM6's character screen replaced by MM6 DX9's: MM6's own drawing of it (0x4173D0, thiscall, no stack
-- arguments) is not done while ddraw.dll says its own character screen is that screen; MM6 keeps the screen's state.
do
	local CHAR_DRAW, CHAR_HEAD = 0x4173D0, {0x51, 0x53, 0x55, 0x8B, 0xD9, 0x33, 0xED, 0x57}
	local ok = type(mem.hookfunction) == "function"
	for i = 1, #CHAR_HEAD do ok = ok and mem.u1[CHAR_DRAW + i - 1] == CHAR_HEAD[i] end
	if ok then
		local repF
		pcall(mem.hookfunction, CHAR_DRAW, 1, 0, function(d, def, this)
			if ddrawDll then
				if not repF then local ok2, f = pcall(function() return ddrawDll.MM6DX9_CharReplaced end); if ok2 and f then repF = f end end
				if repF then local ok3, r = pcall(repF); if ok3 and r == 1 then return 0 end end
			end
			return def(this)
		end)
	end
	rawset(_G, "MM6DX9CharHook", ok and 1 or 0)
end

-- MMExtension's core fires Tick every frame; BeforeDraw is kept as a fallback. The sequence
-- number makes sure a command is applied only once, whichever event comes first.
-- ---- 8.07: houses, shops and conversations redrawn from MM6's own data. MM6 writes every caption, name, price and
-- line of speech of these screens with its three text functions (0x4435F0 Draw, 0x443210 DrawLimited, 0x443B40
-- DrawCentered: ecx = dialog or 0, edx = font, then x, y, colour, text on the stack); they are caught here with their
-- place on MM6's 640x480 screen and handed to ddraw.dll (MM6DX9_HouseBuf: sequence, length, lines) once a frame,
-- with the portrait shown and every live button (from all open dialogs), so ddraw.dll draws the right-hand panel
-- anew - MM6's own words on new plates - and each plate still clicks MM6's own button.
local u4 = mem.u4
local hsTexts, hsSeen, hsBufP, hsSeq, hsHooked, hsLast = {}, {}, nil, 0, false, nil
-- (8.21: also MM6's other screens still to be redrawn - Info (quests, notes, map, calendar) 3, Rest 5, the spell book
--  8, the questions 18, the messages 19 and 22: their buttons and words go to MM6_DX9_dialogs.txt, for drawing them
--  anew from what MM6 really has on them)
local hsMore = {[3] = true, [5] = true, [8] = true, [18] = true, [19] = true, [22] = true, [104] = true, [21] = true, [2] = true}   -- (8.34: 104 the quick reference; 8.39: 21 Create Party - its buttons and words to MM6_DX9_dialogs.txt)
local function hsScreen() local s = i4[0x4BCDD8]; return s == 13 or s == 4 or hsMore[s] == true end
local menuFeed   -- (8.40: Create Party - fed from MM6's own text drawing, the game's events do not run before the game)
local function hsCatch(d, kind)
	if menuFeed and i4[0x4BCDD8] == 21 then menuFeed() end
	if not hsScreen() or #hsTexts > 200 then return end
	local dlg, font = d.ecx, d.edx
	local x, y, str = i4[d.esp + 4], i4[d.esp + 8], u4[d.esp + 16]
	if str == 0 then return end
	local dx, dy = 0, 0
	if dlg ~= 0 then dx, dy = i4[dlg], i4[dlg + 4] end
	local okS, t = pcall(mem.string, str)                    -- (up to its end; 8.07 read 2000 bytes past it)
	if not okS or type(t) ~= "string" or t == "" then return end
	if #t > 1500 then t = t:sub(1, 1500) end
	t = t:gsub("\f%d%d%d%d%d", ""):gsub("[\r\t]", " "):gsub("[%z\1-\8\11\12\14-\31\127-\255]", "")
	local h = font ~= 0 and mem.u1[font + 5] or 12
	local w = kind == 1 and i4[d.esp + 20] or 0
	local dw = dlg ~= 0 and i4[dlg + 8] or 640
	local key = kind .. ":" .. (dx + x) .. ":" .. (dy + y) .. ":" .. t
	if hsSeen[key] then return end
	hsSeen[key] = true
	hsTexts[#hsTexts + 1] = string.format("T\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s", kind, dx + x, dy + y, h, w, dx, dw, t:gsub("\n", "\v"))
end
local function hsHook()
	if hsHooked or type(mem.autohook) ~= "function" then return end
	hsHooked = true
	local n = 0
	for kind, at in ipairs({0x4435F0, 0x443210, 0x443B40}) do
		if pcall(mem.autohook, at, function(d) pcall(hsCatch, d, kind - 1) end) then n = n + 1 end
	end
	rawset(_G, "MM6DX9HouseHooks", n)
end
local function hsButtons(o)
	-- 8.08: the house's dialogs themselves (0x4D50C0 the person's / topics, 0x4D50C4 the house), then every open one
	-- (0x4D46BC holds the count less one - 8.07 read it as the count and found none)
	local dlgs, seen = {}, {}
	for _, a in ipairs({0x4D50C0, 0x4D50C4}) do local p = u4[a]; if p >= 0x4D48F8 and p < 0x4D48F8 + 20 * 0x54 then dlgs[#dlgs + 1] = p end end
	local cnt = i4[0x4D46BC] + 1
	if cnt > 0 and cnt <= 20 then
		for k = 1, cnt - 1 do
			local idx = i4[0x4CB5F8 + k * 4] - 1
			if idx >= 1 and idx < 20 then dlgs[#dlgs + 1] = 0x4D48F8 + idx * 0x54 end
		end
	end
	for k, dlg in ipairs(dlgs) do
		if not seen[dlg] then
			seen[dlg] = true
			local ptr, guard = u4[dlg + 0x4C], 0
			while ptr ~= 0 and guard < 80 do
				guard = guard + 1
				o[#o + 1] = string.format("B\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d", k, i4[ptr + 0x20], i4[ptr + 0x24], i4[ptr], i4[ptr + 4], i4[ptr + 8], i4[ptr + 12], i4[ptr + 0x18])
				ptr = u4[ptr + 0x30]
			end
		end
	end
end
local function hsPortrait()
	local pic = 0
	pcall(function()
		local slot = Game.HouseNPCSlot or 0
		local own = (Game.HouseOwnerPic or 0) ~= 0 and 1 or 0
		if Game.CurrentScreen == 4 or slot > own then
			local n = Game.GetCurrentNoHouseNPC and Game.GetCurrentNoHouseNPC()
			if Game.CurrentScreen == 13 and slot > own then
				local p = Game.HouseNPCs[slot - own]
				if p and p ~= 0 then n = Game.GetNPCFromPtr(p) end
			end
			if n then pic = n.Pic or 0 end
		elseif own == 1 and slot >= 1 then
			pic = Game.HouseOwnerPic
		end
	end)
	return pic
end
local hsDumpN, hsDumpKey = 0, nil
-- 8.20: an item a person or house gives (a quest's reward) lands on MM6's mouse - on the redrawn screens there is
-- nowhere to put it down: after a moment it goes into the pack of the chosen hero, or of whoever has room
-- (MMExtension's Mouse:ReleaseItem, MM6's own putting away)
local heldSince = nil
local function putAwayHeld()
	local ok, num = pcall(function() return Mouse.Item.Number end)
	if not ok or not num or num == 0 then heldSince = nil; return end
	heldSince = heldSince or os.clock()
	if os.clock() - heldSince < 0.4 then return end
	heldSince = nil
	local isGold = false
	pcall(function() local tx = Game.ItemsTxt[Mouse.Item.Number]; isGold = tx and tx.EquipStat + 1 == const.ItemType.Gold end)
	if isGold then                                     -- (8.27: gold to the party's gold)
		pcall(function() local amount = Mouse.Item.Bonus2 or 0; if Party.AddGold then Party.AddGold(amount, 0) else Party.Gold = Party.Gold + amount end; Mouse.Item.Number = 0 end)
		return
	end
	pcall(Mouse.ReleaseItem, Mouse)
end
local function houseFeed()
	do local sc = i4[0x4BCDD8]; if sc == 13 or sc == 4 then pcall(putAwayHeld) end end
	if not hsScreen() then if #hsTexts > 0 then hsTexts = {}; hsSeen = {} end; hsLast = nil; return end
	hsHook()
	if #hsTexts == 0 and hsLast then return end                -- (no frame drawn since: the last lines stand)
	if not hsBufP then
		local ok, f = pcall(function() return ddrawDll.MM6DX9_HouseBuf end)
		if not (ok and f) then return end
		hsBufP = f()
		if not hsBufP or hsBufP == 0 then hsBufP = nil; return end
	end
	local hd = u4[0x4D50C4]
	local o = {string.format("S\t%d\t%d\t%d\t%d\t%d", i4[0x4BCDD8], Game.HouseScreen or -9, hsPortrait(), Game.HouseNPCSlot or 0, hd ~= 0 and mem.i2[hd + 0x1C] or -1)}
	hsButtons(o)
	-- 8.10: the party (Y: slot, name, face, hp, full hp, sp, full sp, condition, chosen), gold and food (G), the house's
	-- people in MM6's order (N: portrait, name - the owner first)
	pcall(function()
		local cur = Game.CurrentPlayer or 0
		for i = 0, 3 do
			local pl = Party[i]
			if pl then
				local ok1, fhp = pcall(function() return pl:GetFullHP() end)
				local ok2, fsp = pcall(function() return pl:GetFullSP() end)
				local okc, cn = pcall(condName, pl)
				o[#o + 1] = string.format("Y\t%d\t%s\t%d\t%d\t%d\t%d\t%d\t%s\t%d", i, tostring(pl.Name):gsub("[\t\n]", " "), pl.Face or 0, pl.HP or 0, ok1 and fhp or 0, pl.SP or 0, ok2 and fsp or 0, okc and tostring(cn) or "Good", i == cur and 1 or 0)
			end
		end
		o[#o + 1] = string.format("G\t%d\t%d", Party.Gold or 0, Party.Food or 0)
	end)
	pcall(function()
		if (Game.HouseOwnerPic or 0) ~= 0 then
			local nm, tt = "", ""
			pcall(function() local h = Game.Houses[Game.GetCurrentHouse()]; nm = tostring(h.OwnerName or ""); tt = tostring(h.OwnerTitle or "") end)
			o[#o + 1] = "N\t" .. Game.HouseOwnerPic .. "\t" .. nm:gsub("[\t\n]", " ") .. "\t" .. tt:gsub("[\t\n]", " ")
		end
		-- (8.17: only the slots MM6 says are filled - the rest still held the last house's people: the tavern's at
		--  the armour shop)
		local own = (Game.HouseOwnerPic or 0) ~= 0 and 1 or 0
		local n = math.min(6, math.max(0, (i4[0x53CB60] or 0) - own))
		for i = 1, n do
			local p = Game.HouseNPCs[i]
			if p and p ~= 0 then
				local n = Game.GetNPCFromPtr(p)
				if n then o[#o + 1] = "N\t" .. (n.Pic or 0) .. "\t" .. tostring(n.Name or ""):gsub("[\t\n]", " ") end
			end
		end
	end)
	-- 8.26: the spell book (8): the chosen hero's page and quick spell (Z), each school's known spells (P2: school,
	-- count), the page's eleven spells (L: slot, id, name, spell points, known)
	pcall(function()
		if i4[0x4BCDD8] ~= 8 then return end
		local pl = Party[Game.CurrentPlayer or 0]; if not pl then return end
		local page = pl.SpellBookPage or 0
		o[#o + 1] = "Z\t" .. page .. "\t" .. (pl.QuickSpell or 0)
		for sc = 0, 8 do local n = 0; for i = 1, 11 do if pl.Spells[sc * 11 + i] then n = n + 1 end end; o[#o + 1] = "P2\t" .. sc .. "\t" .. n end
		for i = 1, 11 do
			local id = page * 11 + i
			local tx = Game.SpellsTxt[id]
			local cost = 0; pcall(function() cost = tx.SpellPointsNormal or tx.SpellPoints[1] or 0 end)
			o[#o + 1] = "L\t" .. (i - 1) .. "\t" .. id .. "\t" .. clean(tx and tx.Name or "") .. "\t" .. cost .. "\t" .. (pl.Spells[id] and 1 or 0)
		end
	end)
	-- 8.26: MM6's Info screen (3): which page (X: 200 quests, 201 auto notes, 202 map, 203 calendar), the quests
	-- (K) and auto notes (U) the party has, the map's name (M)
	pcall(function()
		if i4[0x4BCDD8] ~= 3 then return end
		local page = -1
		local cnt = i4[0x4D46BC] + 1
		for k = 1, cnt - 1 do
			local idx = i4[0x4CB5F8 + k * 4] - 1
			if idx >= 1 and idx < 20 then local dlg = 0x4D48F8 + idx * 0x54; if i4[dlg + 0x18] == 9 then page = mem.i2[dlg + 0x1C] end end
		end
		o[#o + 1] = "X\t" .. page
		if page == 200 then
			for q = 1, 511 do
				local ok, has = pcall(function() return Party.QBits[q] end)
				if ok and has then local t = Game.QuestsTxt[q]; if t and t ~= "" and t ~= "0" then o[#o + 1] = "K\t" .. clean(t) end end
			end
		elseif page == 201 then
			for q = 1, 128 do
				local ok, has = pcall(function() return Party.AutonotesBits[q] end)
				if ok and has then local okT, t = pcall(function() return Game.AutonoteTxt[q] end); if okT and t and t ~= "" and t ~= "0" then o[#o + 1] = "U\t" .. clean(t) end end
			end
		end
		pcall(function() o[#o + 1] = "M\t" .. clean(Game.MapStats[Map.MapStatsIndex].Name) end)
	end)
	-- 8.23: the house's own name and its owner's (Q: house name, owner name, owner title) - MM6 writes them on its panel
	pcall(function()
		local h = Game.Houses[Game.GetCurrentHouse()]
		if h then o[#o + 1] = "Q\t" .. clean(h.Name) .. "\t" .. clean(h.OwnerName) .. "\t" .. clean(h.OwnerTitle) .. "\t" .. tostring(tonumber(h.OwnerPicture) or 0) end   -- (8.37: + the owner's picture)
	end)
	-- 8.22: the time (R: hour, minute, day, month, year) for the redrawn Rest
	pcall(function()
		local t = Game.Time
		o[#o + 1] = string.format("R\t%d\t%d\t%d\t%d\t%d", math.floor(t / const.Hour) % 24, math.floor(t / const.Minute) % 60, math.floor(t / const.Day) % 28 + 1, math.floor(t / const.Month) % 12 + 1, Game.Year or 0)
	end)
	-- 8.18: the shop's own goods (V: slot, picture, name, value) on its Buy pages, the chosen hero's pack (W: x, y, w,
	-- h cells, picture, name, broken, identified, value) on Sell / Identify / Repair - drawn by ddraw.dll itself
	pcall(function()
		if i4[0x4BCDD8] ~= 13 then return end
		local hs = Game.HouseScreen
		local house = Game.GetCurrentHouse()
		if (hs == 2 or hs == 6) and house then
			local arr = hs == 2 and Game.ShopItems[house] or Game.ShopSpecialItems[house]
			for sl = 0, 11 do
				local it = arr and arr[sl]
				if it and it.Number ~= 0 then
					local tx = Game.ItemsTxt[it.Number]
					local name = it.Identified and (call(it, "GetIdentifiedName") or tx.Name) or tx.Name
					o[#o + 1] = "V\t" .. sl .. "\t" .. clean(tx.Picture) .. "\t" .. clean(name) .. "\t" .. (call(it, "GetValue") or tx.Value or 0) .. "\t" .. (tx.EquipStat or -1)
				end
			end
		elseif hs == 3 or hs == 4 or hs == 5 then
			local pl = Party[Game.CurrentPlayer or 0]
			if not pl then return end
			local inv = pl.Inventory
			for c = 0, 125 do
				local v = inv[c]
				if v > 0 then
					local x0, y0 = c % 14, math.floor(c / 14)
					local x1, y1 = x0, y0
					for d = 0, 125 do if inv[d] == -(1 + c) then local dx, dy = d % 14, math.floor(d / 14); if dx > x1 then x1 = dx end; if dy > y1 then y1 = dy end end end
					local it = pl.Items[v]
					if it and it.Number ~= 0 then
						local tx = Game.ItemsTxt[it.Number]
						local name = it.Identified and (call(it, "GetIdentifiedName") or tx.Name) or tx.NotIdentifiedName
						o[#o + 1] = table.concat({"W", x0, y0, x1 - x0 + 1, y1 - y0 + 1, clean(tx.Picture), clean(name), it.Broken and 1 or 0, it.Identified and 1 or 0, call(it, "GetValue") or tx.Value or 0}, "\t")
					end
				end
			end
		end
	end)
	for _, l in ipairs(hsTexts) do o[#o + 1] = l end
	hsTexts = {}; hsSeen = {}
	local s = table.concat(o, "\n")
	if #s >= 32000 then return end
	hsLast = s
	i4[hsBufP] = 0
	mem.copy(hsBufP + 8, s, #s)
	i4[hsBufP + 4] = #s
	hsSeq = hsSeq % 1000000 + 1
	i4[hsBufP] = hsSeq
	-- (a record of the first states, for fixing what may still be off: MM6_DX9_dialogs.txt)
	local key = s:gsub("T\t[^\n]*", function(l) return l:sub(1, 60) end)
	if hsDumpN < 600 and key ~= hsDumpKey then
		hsDumpKey = key; hsDumpN = hsDumpN + 1
		local f = io.open(AppPath .. "MM6_DX9_dialogs.txt", hsDumpN == 1 and "w" or "a")
		if f then f:write(s:gsub("\v", " / "), "\n--\n"); f:close() end
	end
end
-- ---- 8.45: standing alone, the night of MM6's own world (ddraw.dll night.cpp): MM6's palette shade rows, captured as
-- MM6 builds them (0x47C440, thiscall BuildRows(slot)), rewritten into a moonlit night by ddraw.dll. Not with the
-- Graphics Enhancer installed (its Night System does this).
local nightTickF
do
	local geThere = false
	local g = io.open(AppPath .. "Scripts\\General\\MM6GraphicsEnhancer.lua", "r"); if g then g:close(); geThere = true end
	local BUILD_ROWS, HEAD = 0x47C440, {0x81, 0xEC, 0x44, 0x0C, 0x00, 0x00, 0x53, 0x8B, 0x9C, 0x24, 0x4C, 0x0C, 0x00, 0x00}
	local ok = not geThere and type(mem.hookfunction) == "function"
	for i = 1, #HEAD do ok = ok and mem.u1[BUILD_ROWS + i - 1] == HEAD[i] end
	if ok then
		local capF
		pcall(mem.hookfunction, BUILD_ROWS, 1, 1, function(d, def, this, slot)
			local r = def(this, slot)
			pcall(function()
				if not ddrawDll then Shared() end
				if not capF and ddrawDll then local ok2, f = pcall(function() return ddrawDll.MM6DX9_NightCapture end); if ok2 and f then capF = f end end
				if capF then capF(this % 4294967296, slot) end
			end)
			return r
		end)
		nightTickF = function()
			if not ddrawDll then return end
			local ok2, f = pcall(function() return ddrawDll.MM6DX9_NightTick end)
			if ok2 and f then nightTickF = function() pcall(f) end; pcall(f) end
		end
	end
end
-- (8.46: the weather's sound - ddraw.dll sound.cpp - with MM6 DX9's own weather; the Enhancer plays its own)
local wxSoundF
do
	local g = io.open(AppPath .. "Scripts\\General\\MM6GraphicsEnhancer.lua", "r")
	if g then g:close() else
		wxSoundF = function()
			if not ddrawDll then return end
			local ok2, f = pcall(function() return ddrawDll.MM6DX9_WxSoundTick end)
			if ok2 and f then wxSoundF = function() pcall(f) end; pcall(f) end
		end
	end
end
-- 8.62: the bridge's step protected - an error in it would raise MMExtension's error box over the game (and stop the HUD's
--  feed); it is written to MM6_DX9_LuaErrors.txt instead (once in 30 s) and the game goes on
local stepErrAt = 0
local function safeStep()
	local ok, e = pcall(step)
	if not ok then
		local t = os.time()
		if t - stepErrAt >= 30 then
			stepErrAt = t
			pcall(function() local f = io.open(AppPath .. "MM6_DX9_LuaErrors.txt", "a"); if f then f:write(os.date("%Y-%m-%d %H:%M:%S") .. " bridge step: " .. tostring(e) .. "\n"); f:close() end end)
		end
	end
end
function events.Tick() safeStep(); pcall(houseFeed); if nightTickF then pcall(nightTickF) end; if wxSoundF then pcall(wxSoundF) end end
-- (8.39: Create Party is before the game - its frames come through BeforeDraw too)
local hfAt = 0
local function houseFeedMenu() if i4[0x4BCDD8] == 21 then local t = os.clock(); if t - hfAt > 0.1 then hfAt = t; Shared(); pcall(houseFeed) end end end
menuFeed = houseFeedMenu
pcall(hsHook)   -- (8.40: MM6's text drawing caught from the start - Create Party comes before any house)
function events.BeforeDraw() safeStep(); pcall(houseFeedMenu) end

-- 8.60: standing alone - the Enhancer's terrain fixes (49_TerrainFixes): single broken spots of MM6's outdoor height maps,
--  corrected right after the map loads (the ground, walking and collision alike). Each fix only where every vertex still
--  holds MM6's original value (a map changed by another mod is left alone). With the Enhancer installed it does this itself.
do
	local g = io.open(AppPath .. "Scripts\\General\\MM6GraphicsEnhancer.lua", "r")
	if g then g:close() else
		local FIXES = {
			["outd3.odm"] = {{31, 87, 250, 0}},                -- Castle Ironfist: a needle into the sky beside the castle
			["oute3.odm"] = {                                 -- New Sorpigal: the cone island in the south-east sea, made a low rocky one
				{100, 102, 29, 6}, {100, 103, 40, 9}, {100, 104, 29, 6}, {101, 101, 49, 12}, {101, 102, 80, 23}, {101, 103, 90, 27},
				{101, 104, 80, 23}, {102, 102, 110, 36}, {102, 103, 120, 41}, {102, 104, 110, 36}, {103, 102, 120, 41}, {103, 103, 127, 44},
				{103, 104, 120, 41}, {103, 105, 90, 27}, {103, 106, 40, 9}, {104, 102, 110, 36}, {104, 103, 120, 41}, {104, 104, 110, 36},
				{104, 105, 80, 23}, {105, 102, 80, 23}, {105, 103, 90, 27}, {105, 104, 80, 23}, {106, 102, 29, 6}, {106, 103, 40, 9},
			},
		}
		function events.AfterLoadMap()
			pcall(function()
				if not (Map.IsOutdoor and Map.IsOutdoor()) then return end
				local fix = FIXES[string.lower(tostring(Map.Name or ""))]
				if not fix then return end
				local hm = Map.HeightMap
				for _, v in ipairs(fix) do if hm[v[1]][v[2]] ~= v[3] then return end end
				for _, v in ipairs(fix) do hm[v[1]][v[2]] = v[4] end
			end)
		end
	end
end
