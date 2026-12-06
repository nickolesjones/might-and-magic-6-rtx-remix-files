local memory = {}
local BASE = 4096
local M = setmetatable({}, {__index = function(_, k) return memory[k] or 0 end, __newindex = function(_, k, v) memory[k] = v end})
mem = { i4 = M, u4 = M, u1 = M, copy = function() end }
memory[BASE] = 0x4D364458
mem.LoadDll = function(path) if path:match("ddraw%.dll$") then return {MM6DX9_Shared = function() return BASE end} end return {} end
local f = io.open((os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/") .. "MM6DX9Bridge.cfg", "w"); f:write("Force1080p=0\n"); f:close()
AppPath = (os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/"); events = {}
local lc = {escMenu86 = {rows = {{}, {}, {}}, bx = 204, by0 = 54, step = 44, bw = 232, bh = 36, lang = {y = 408, w = {40, 28}, h = 26, x = {204, 248}}},
  escMenuShowing86 = function() return true end,
  journal = {active = true, buttons = {{x = 10, y = 20, w = 50, h = 30}, {x = 100, y = 20, w = 50, h = 30, sub = {x = 5, y = 5, w = 700, h = 30}}}},
  closedPanel = {active = false, b = {x = 300, y = 300, w = 40, h = 40}}}
_G.MM6GraphicsEnhancerBridgeV67 = {liveCompare = lc}
Game = {CurrentScreen = 1, Dialogs = {count = 0}, PatchOptions = {}}
dofile((os.getenv("MM6DX9_BRIDGE") or "../lua/MM6DX9Bridge.lua"))
for i = 1, 4 do events.Tick() end
local n = memory[BASE + 444]
local got = {}
for k = 1, n do local a = BASE + 452 + (k - 1) * 16; got[#got + 1] = memory[a] .. "," .. memory[a + 4] .. "," .. memory[a + 8] .. "," .. memory[a + 12] end
local s = table.concat(got, " ")
assert(s:find("204,54,232,36") and s:find("204,142,232,36") and s:find("248,408,28,26"), "escape menu plates: " .. s)
assert(s:find("10,20,50,30") and s:find("100,20,50,30"), "open panel buttons: " .. s)
assert(not s:find("300,300") and not s:find("5,5,700"), "closed panel / too big left out: " .. s)
print("GE CONTROLLER TARGETS TEST PASSED")
