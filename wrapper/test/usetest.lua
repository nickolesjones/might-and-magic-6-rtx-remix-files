local memory = {}
local BASE = 4096
local M = setmetatable({}, {__index = function(_, k) return memory[k] or 0 end, __newindex = function(_, k, v) memory[k] = v end})
local calls = {}
mem = { i4 = M, u4 = M, u1 = M, copy = function() end, call = function(a, cc, ...) calls[#calls + 1] = {a, ...}; if a == 0x410A40 then assert(memory[0x6A6120] == 14 + 3 * 32 + 16 and memory[0x6A6124] == 17 + 32 + 16, "mouse over the target") end end }
memory[BASE] = 0x4D364458; memory[0x5F811C] = -1; memory[0x9B1090] = 0x100000; memory[0x6A6120] = 5
mem.LoadDll = function(path) if path:match("ddraw%.dll$") then return {MM6DX9_Shared = function() return BASE end} end return {} end
local f = io.open((os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/") .. "MM6DX9Bridge.cfg", "w"); f:write("Force1080p=0\n"); f:close()
AppPath = (os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/"); events = {}
bit = bit or require("bit")
local inv = {}; for c = 0, 125 do inv[c] = 0 end
inv[0] = 1; inv[14 + 3] = 2
local removed = {}
local pl = {Inventory = inv, Items = {{Number = 164}, {Number = 165}}, RemoveFromInventory = function(self, c) removed[#removed + 1] = c; inv[c] = 0 end, ["?ptr"] = 0x908F34}
local released = 0
Mouse = {Item = {Number = 0}, AddItem = function(self, it) self.Item.Number = it.Number end, ReleaseItem = function(self) released = released + 1; self.Item.Number = 0 end}
Party = {PlayersArray = {[0] = pl, pl, pl, pl}}
Game = {CurrentScreen = 7, CurrentPlayer = 0, Dialogs = {count = 0}, PatchOptions = {}}
dofile((os.getenv("MM6DX9_BRIDGE") or "../lua/MM6DX9Bridge.lua"))
events.Tick()
local function cmd(op, who, a, b)
  memory[BASE + 2600], memory[BASE + 2604], memory[BASE + 2608], memory[BASE + 2612] = op, who, a, b
  memory[BASE + 2620] = M[BASE + 2620] + 1
  events.Tick()
  return memory[BASE + 2628]
end
assert(cmd(4, 1, 1, 1) == 0, "use")
assert(calls[1][1] == 0x459040 and calls[1][2] == 0x908F34 and calls[1][3] == 2 and calls[1][4] == 1, "MM6's use routine, hero 2")
assert(removed[1] == 0 and Game.CurrentPlayer == 1 and released == 1)
inv[0] = 1
assert(cmd(5, 0, 1, 2) == 0, "mix")
assert(calls[2][1] == 0x410A40 and memory[0x6A6120] == 5, "mixed, mouse back")
Mouse.Item.Number = 9
assert(cmd(4, 0, 2, 0) == 4, "busy hand")
print("USE + MIX TEST PASSED")
