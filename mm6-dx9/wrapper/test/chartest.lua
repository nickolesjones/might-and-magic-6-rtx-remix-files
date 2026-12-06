local memory = {}
local BASE = 4096
local M = setmetatable({}, {__index = function(_, k) return memory[k] or 0 end, __newindex = function(_, k, v) memory[k] = v end})
local written
mem = { i4 = M, u4 = M, u1 = M, copy = function(d, s, n) written = s:sub(1, n) end }
memory[BASE] = 0x4D364458
mem.LoadDll = function(path) if path:match("ddraw%.dll$") then return {MM6DX9_Shared = function() return BASE end, MM6DX9_CharBuf = function() return 999999 end} end return {} end
local f = io.open((os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/") .. "MM6DX9Bridge.cfg", "w"); f:write("Force1080p=0\n"); f:close()
AppPath = (os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/"); events = {}
const = {Condition = {Cursed = 0, Weak = 1, Dead = 14, Good = 17}}
function SplitSkill(v) return v % 64, v >= 128 and 3 or v >= 64 and 2 or 1 end
local function mkItem(n) return {Number = n, Identified = true, Broken = false, GetIdentifiedName = function() return "Sword " .. n end, GetValue = function() return 50 end} end
local function mkPlayer(i)
  local inv = {}; for c = 0, 125 do inv[c] = 0 end
  inv[0] = 1; inv[14] = -1; inv[28] = -1     -- a 1x3 item at 0,0
  inv[5] = 2; inv[6] = -6
  local eq = {}; for k = 0, 15 do eq[k] = 0 end; eq[1] = 3
  return {Name = "Hero" .. i, Class = 0, LevelBase = 1, HP = 10, SP = 0, Experience = 5, SkillPoints = 2,
    Conditions = setmetatable({}, {__index = function(_, k) return (i == 2 and k == 1) and 100 or 0 end}),
    Skills = setmetatable({[1] = 4 + 64}, {__index = function() return 0 end}),
    Awards = setmetatable({[3] = true}, {__index = function() return false end}),
    Items = {mkItem(10), mkItem(11), mkItem(12)}, Inventory = inv, EquippedItems = eq,
    GetLevel = function() return 1 end, GetFullHP = function() return 20 end, GetMight = function() return 15 end, GetBaseMight = function() return 14 end}
end
Party = {Gold = 338, Food = 13, PlayersArray = {[0] = mkPlayer(0), mkPlayer(1), mkPlayer(2), mkPlayer(3)}}
Game = {CurrentScreen = 7, CurrentCharScreen = 103, CurrentPlayer = 0, Dialogs = {count = 0}, PatchOptions = {},
  ClassNames = {[0] = "Knight"}, SkillNames = setmetatable({[1] = "Sword", High = 30}, {__index = function() return "x" end}),
  AwardsTxt = {[3] = "Won the arena"}, ItemsTxt = setmetatable({}, {__index = function(_, n) return {Picture = "pic" .. n, Name = "N", NotIdentifiedName = "?", Notes = "notes\twith tab", Value = 1} end})}
dofile((os.getenv("MM6DX9_BRIDGE") or "../lua/MM6DX9Bridge.lua"))
for k = 1, 40 do events.Tick() end
assert(written, "written")
assert(memory[BASE + 2580] > 0 and memory[BASE + 2568] == 103)
assert(written:find("P\t0\tHero0\tKnight"), "player line")
assert(written:find("I\t0\t1\tB\t0\t0\t1\t3\tpic10\tSword 10"), "1x3 item")
assert(written:find("I\t0\t2\tB\t5\t0\t2\t1"), "2x1 item")
assert(written:find("I\t0\t3\tE\t1"), "equipped")
assert(written:find("K\t0\tSword\t4\t2"), "skill")
assert(written:find("A\t0\tWon the arena"), "award")
assert(written:find("Weak"), "condition")
assert(written:find("T\t0\tMight\t14\t15"), "stat")
print("CHARACTER DATA TEST PASSED")
