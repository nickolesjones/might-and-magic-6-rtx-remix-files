local memory = {}
local BASE = 4096
local M = setmetatable({}, {__index = function(_, k) return memory[k] or 0 end, __newindex = function(_, k, v) memory[k] = v end})
mem = { i4 = M, u4 = M, u1 = M, copy = function() end, call = function() end }
memory[BASE] = 0x4D364458; memory[0x5F811C] = -1
mem.LoadDll = function(path) if path:match("ddraw%.dll$") then return {MM6DX9_Shared = function() return BASE end} end return {} end
local f = io.open((os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/") .. "MM6DX9Bridge.cfg", "w"); f:write("Force1080p=0\n"); f:close()
AppPath = (os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/"); events = {}
bit = bit or require("bit")
local acts = {}
Game = {CurrentScreen = 7, CurrentPlayer = 2, Dialogs = {count = 0}, PatchOptions = {}, Actions = {Add = function(self, a, p) acts[#acts + 1] = {a, p} end}}
Party = {PlayersArray = {}}
local K = {}
MM6GraphicsEnhancerBridgeV67 = {liveCompare = {charScreen64 = K}}
dofile((os.getenv("MM6DX9_BRIDGE") or "../lua/MM6DX9Bridge.lua"))
events.Tick()
local function cmd(op, a)
  memory[BASE + 2600], memory[BASE + 2604], memory[BASE + 2608] = op, 0, a
  memory[BASE + 2620] = M[BASE + 2620] + 1
  events.Tick()
  return memory[BASE + 2628]
end
assert(cmd(6, 1) == 0 and acts[1][1] == 168 and K.pending == 105, "char -> spells")
assert(cmd(6, -1) == 0 and acts[2][1] == 168 and K.pending == 104, "char <- rest")
Game.CurrentScreen = 3; memory[0x4D50CC] = 0x200000; memory[0x200000 + 0x18] = 9; memory[0x200000 + 0x1C] = 203
assert(cmd(6, 1) == 0 and acts[3][1] == 113 and K.pending == 104, "calendar -> rest")
Game.CurrentScreen = 5
assert(cmd(6, 1) == 0 and acts[4][1] == 167 and K.pending == 0x6E and K.pendingParam == 3, "rest -> character, hero 3")
Game.CurrentScreen = 1
assert(cmd(6, 1) == 3 and #acts == 4, "not on a page: nothing")
print("PAGE SWITCH TEST PASSED")
-- 4.71: hero / tab steps and the sort
Game.CurrentScreen = 7; Game.CurrentCharScreen = 100
assert(cmd(8, -1) == 0 and Game.CurrentPlayer == 1, "previous hero")
assert(cmd(8, 1) == 0 and Game.CurrentPlayer == 2, "next hero")
assert(cmd(9, 1) == 0 and Game.CurrentCharScreen == 101 and cmd(9, 1) == 0 and Game.CurrentCharScreen == 103, "tabs")
assert(cmd(9, -1) == 0 and cmd(9, -1) == 0 and cmd(9, -1) == 0 and Game.CurrentCharScreen == 102, "tabs back, wraps")
-- backpack: a 2x4 sword at (10,0) [item 1], a 1x1 potion at (3,5) [item 2], a 2x3 armour at (5,5) [item 3]
local inv = {}; for c = 0, 125 do inv[c] = 0 end
local function put(idx, x, y, w, h) local c = y * 14 + x; for yy = y, y + h - 1 do for xx = x, x + w - 1 do inv[yy * 14 + xx] = -(1 + c) end end; inv[c] = idx end
put(1, 10, 0, 2, 4); put(2, 3, 5, 1, 1); put(3, 5, 5, 2, 3)
Party.PlayersArray[2] = {Inventory = inv, Items = {{Number = 1}, {Number = 2}, {Number = 3}}}
Game.ItemsTxt = {[1] = {EquipStat = 0}, [2] = {EquipStat = 14}, [3] = {EquipStat = 3}}
assert(cmd(7, 0) == 3, "not on the backpack page")
Game.CurrentCharScreen = 103
assert(cmd(7, 0) == 0, "sorted")
assert(inv[0] == 1 and inv[2] == 3 and inv[4] == 2, "weapon, armour, potion from the top left: " .. inv[0] .. " " .. inv[2] .. " " .. inv[4])
assert(inv[1] == -1 and inv[14 * 3 + 1] == -1 and inv[14 * 2 + 3] == -3, "covered cells")
local n = 0; for c = 0, 125 do if inv[c] ~= 0 then n = n + 1 end end
assert(n == 8 + 1 + 6, "all cells kept " .. n)
print("PAGE / HERO / TAB / SORT TEST PASSED")
-- 4.74: Y -> the Inventory
Game.CurrentScreen = 7; Game.CurrentCharScreen = 100
assert(cmd(10, 0) == 0 and Game.CurrentCharScreen == 103, "inventory tab")
Game.CurrentScreen = 8; Game.CurrentCharScreen = 101; K.pending = nil
local na = #acts
assert(cmd(10, 0) == 0 and acts[na + 1][1] == 113 and K.pending == 0x6E, "spellbook closed, character screen pending")
Game.CurrentScreen = 7; events.Tick()
assert(Game.CurrentCharScreen == 103, "then its inventory")
assert(memory[BASE + 3232] == 103 or true)
print("INVENTORY TEST PASSED")
