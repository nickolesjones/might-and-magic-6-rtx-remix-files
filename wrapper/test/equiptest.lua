local memory = {}
local BASE = 4096
local M = setmetatable({}, {__index = function(_, k) return memory[k] or 0 end, __newindex = function(_, k, v) memory[k] = v end})
local hudW
mem = { i4 = M, u4 = M, u1 = M, copy = function(d, s, n) if d == 777 then hudW = s:sub(1, n) end end }
memory[BASE] = 0x4D364458
memory[0x5F811C] = -1
mem.LoadDll = function(path) if path:match("ddraw%.dll$") then return {MM6DX9_Shared = function() return BASE end, MM6DX9_CharBuf = function() return 999 end, MM6DX9_HudBuf = function() return 777 end} end return {} end
local f = io.open((os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/") .. "MM6DX9Bridge.cfg", "w"); f:write("Force1080p=0\n"); f:close()
AppPath = (os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/"); events = {}
bit = bit or require("bit")
const = {Condition = {Good = 17}, Hour = 256 * 60, Minute = 256, Day = 256 * 60 * 24, Month = 256 * 60 * 24 * 28}
-- items: 1 = armor in bag (2x3 at 0,0), 2 = sword worn in main hand, 3 = shield in bag
local inv = {}; for c = 0, 125 do inv[c] = 0 end
inv[0] = 1; inv[1] = -1; inv[14] = -1; inv[15] = -1; inv[28] = -1; inv[29] = -1
inv[5] = 3; inv[19] = -6
local eq = {}; for k = 0, 15 do eq[k] = 0 end; eq[1] = 2; eq[3] = 4
local items = {{Number = 70, BodyLocation = 0}, {Number = 1, BodyLocation = 2}, {Number = 90, BodyLocation = 0}, {Number = 71, BodyLocation = 4}}
local skills = setmetatable({[1] = 2, [9] = 1}, {__index = function() return 0 end})   -- sword, leather
local pl = {Name = "A", Class = 0, HP = 5, SP = 0, Face = 3, Inventory = inv, EquippedItems = eq, Items = items, Skills = skills, RecoveryDelay = 0,
  Conditions = setmetatable({}, {__index = function() return 0 end})}
Party = {Gold = 1, Food = 2, X = 100, Y = 200, Direction = 512, PlayersArray = {[0] = pl, pl, pl, pl}}
Map = {Name = "oute3.odm", IsIndoor = function() return false end, Monsters = {count = 1, [0] = {AIState = 1, Bits = 0x80000, HP = 5, X = 300, Y = 200}}}
Game = {CurrentScreen = 0, CurrentPlayer = 0, Time = 256 * 60 * 14 + 256 * 5, Year = 1165, Dialogs = {count = 0}, PatchOptions = {},
  ItemsTxt = {[70] = {EquipStat = 3, Skill = 9}, [71] = {EquipStat = 3, Skill = 9}, [1] = {EquipStat = 0, Skill = 1}, [90] = {EquipStat = 4, Skill = 8}}}
dofile((os.getenv("MM6DX9_BRIDGE") or "../lua/MM6DX9Bridge.lua"))
events.Tick()
memory[BASE + 2596] = 1
for k = 1, 8 do events.Tick() end
assert(hudW and hudW:find("H\t1\t1\t2\t0\t100\t200\t512\toute3.odm\t1\t14\t5"), "hud line: " .. tostring(hudW))
assert(hudW:find("M\t300\t200\t1"), "monster dot")
-- wear armor 1: the worn armor 4 (2x3) goes to the bag
local function cmd(op, who, a, b, c)
  memory[BASE + 2600], memory[BASE + 2604], memory[BASE + 2608], memory[BASE + 2612], memory[BASE + 2616] = op, who, a, b, c
  memory[BASE + 2620] = M[BASE + 2620] + 1
  events.Tick()
  assert(memory[BASE + 2624] == memory[BASE + 2620], "answered")
  return memory[BASE + 2628]
end
memory[BASE + 2632 + 3 * 4] = 2 + 3 * 256
assert(cmd(1, 0, 1, 0, 0) == 0, "wear armor")
assert(eq[3] == 1 and items[1].BodyLocation == 4 and items[4].BodyLocation == 0, "armor swapped")
local found = false; for c = 0, 125 do if inv[c] == 4 then found = true end; assert(inv[c] ~= 1) end
assert(found, "old armor in the bag")
assert(cmd(1, 0, 3, 0, 0) == 2, "no shield skill")
assert(cmd(2, 0, 1, 1, 5) == 0 and eq[1] == 0, "take off sword")
assert(cmd(3, 2, 0, 0, 0) == 0 and Game.CurrentPlayer == 2, "select hero")
print("EQUIP + HUD TEST PASSED")
