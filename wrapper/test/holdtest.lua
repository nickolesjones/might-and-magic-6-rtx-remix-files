local memory = {}
local BASE = 4096
local M = setmetatable({}, {__index = function(_, k) return memory[k] or 0 end, __newindex = function(_, k, v) memory[k] = v end})
mem = { i4 = M, u4 = M, u1 = M, copy = function() end, call = function() end }
memory[BASE] = 0x4D364458; memory[0x5F811C] = -1
mem.LoadDll = function(path) if path:match("ddraw%.dll$") then return {MM6DX9_Shared = function() return BASE end} end return {} end
AppPath = (os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/"); events = {}
bit = bit or require("bit")
Game = {CurrentScreen = 0, CurrentPlayer = 0, Dialogs = {count = 0}, PatchOptions = {}}
Party = {PlayersArray = {}}
local ge = {liveCompare = {}}
MM6GraphicsEnhancerBridgeV67 = ge
dofile((os.getenv("MM6DX9_BRIDGE") or "../lua/MM6DX9Bridge.lua"))
for _ = 1, 5 do events.Tick() end
local h = ge.mm6dx9HoldFrame
assert(type(h) == "function", "hold function set on the enhancer's bridge")
memory[BASE + 3240] = 50
assert(h() == true, "game view right after an enhancer picture: hold too (4.85)")
Game.CurrentScreen = 1
assert(h() == true, "game menu right after an enhancer picture: hold")
memory[BASE + 3240] = 900
assert(h() == true, "0.9 s: still held")
memory[BASE + 3240] = 2000
assert(h() == false, "long without one: GrayFace's picture")
assert(h(true) == true, "loading: held")
memory[BASE + 3240] = 50; memory[0x5F811C] = 1
assert(h() == false, "main menu: never")
print("HOLD FRAME TEST PASSED")
-- 4.86: the new game menu not drawn yet
local hm = ge.mm6dx9HoldMenu
assert(type(hm) == "function", "menu hold set")
memory[0x5F811C] = -1; memory[BASE + 3240] = 50; Game.CurrentScreen = 1
local gm = {session = false, frame = nil, isActive = function() return true end}
ge.liveCompare.gameMenu65 = gm
assert(hm() == true, "never seen drawn: held all the same (5.59)")
gm.session, gm.frame = true, 1; assert(hm() == false, "drawn: not held")
gm.session = false; assert(hm() == true, "seen before, not drawn yet: held")
memory[BASE + 3240] = 2000; assert(hm() == true, "game menu: up to 3 s (5.59)")
memory[BASE + 3240] = 3000; assert(hm() == false, "at most 3 s")
print("MENU HOLD TEST PASSED")
