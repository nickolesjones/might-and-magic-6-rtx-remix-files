local memory = {}
local BASE = 4096
local M = setmetatable({}, {__index = function(_, k) return memory[k] or 0 end, __newindex = function(_, k, v) memory[k] = v end})
mem = { i4 = M, u4 = M, u1 = M }
memory[BASE] = 0x4D364458
mem.LoadDll = function(path) if path:match("ddraw%.dll$") then return {MM6DX9_Shared = function() return BASE end} end return {} end
local f = io.open((os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/") .. "MM6DX9Bridge.cfg", "w"); f:write("Force1080p=0\n"); f:close()
AppPath = (os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/"); events = {}
local fired = {}
Game = {CurrentScreen = 0, Dialogs = {count = 0}, PatchOptions = {}, Actions = {Add = function(self, a, p) fired[#fired + 1] = a end}}
dofile((os.getenv("MM6DX9_BRIDGE") or "../lua/MM6DX9Bridge.lua"))
memory[BASE + 2564] = 5; memory[BASE + 2560] = 99
events.Tick(); events.Tick()
assert(#fired == 0, "old action not fired")
memory[BASE + 2560] = 126; memory[BASE + 2564] = 6
for i = 1, 5 do events.Tick() end
assert(#fired == 0, "waits for MM6's game menu")
Game.CurrentScreen = 1
events.Tick(); events.Tick()
assert(#fired == 1 and fired[1] == 126, "fired once")
print("NATIVE ACTION TEST PASSED")
