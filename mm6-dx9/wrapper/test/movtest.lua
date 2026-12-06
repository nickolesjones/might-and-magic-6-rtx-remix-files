local memory = {}
local BASE = 4096
local M = setmetatable({}, {__index = function(_, k) return memory[k] or 0 end, __newindex = function(_, k, v) memory[k] = v end})
local hooks, calls, shownArgs = {}, {}, {}
mem = { i4 = M, u4 = M, u1 = M }
mem.hookfunction = function(addr, cc, n, fn) hooks[addr] = fn end
mem.call = function(a, cc, ...) calls[#calls + 1] = {a, ...} end
memory[BASE] = 0x4D364458
local ready = 1
mem.LoadDll = function(path)
  if path:match("ddraw%.dll$") then return {MM6DX9_Shared = function() return BASE end,
    MM6DX9_MovieFrame = function() if memory[BASE + 2552] == nil or memory[BASE + 2552] == 0 then return ready end; shownArgs[#shownArgs + 1] = {memory[BASE + 2552], memory[BASE + 2556]}; return 1 end} end
  return {FHD_GLSetVsync = function() end, FHD_SetAsync = function() end}
end
local f = io.open((os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/") .. "MM6DX9Bridge.cfg", "w"); f:write("Force1080p=0\nRemix=1\n"); f:close()
AppPath = (os.getenv("MM6DX9_TESTDIR") or "/tmp/mm6dx9test/"); events = {}
Game = {CurrentScreen = 0, Dialogs = {count = 0}, PatchOptions = {}}
dofile((os.getenv("MM6DX9_BRIDGE") or "../lua/MM6DX9Bridge.lua"))
local h = assert(hooks[0x4A5E00], "movie hook expected")
local OBJ, SMK = 0x9DE330, 0x500000
memory[OBJ + 0x34] = SMK; memory[OBJ + 0x3C] = 0x600000; memory[SMK + 0xC] = 10; memory[0x4B92AC] = 0x111; memory[0x4B92D8] = 0x222
local defCalled = 0
local def = function() defCalled = defCalled + 1; return 7 end
memory[SMK + 0x374] = 3
assert(h(nil, def, OBJ, 1, 0, 0) == 0 and defCalled == 0)
assert(calls[1][1] == 0x111 and calls[2][1] == 0x222, "DoFrame then NextFrame")
assert(shownArgs[1][1] == SMK and shownArgs[1][2] == 0x600000)
memory[SMK + 0x374] = 9; calls = {}
h(nil, def, OBJ, 1, 0, 0)
assert(calls[2][1] == 0x4A5D10, "end of movie")
assert(h(nil, def, 0x123, 1, 0, 0) == 7, "other objects: MM6's routine")
ready = 0; memory[BASE + 2552] = 0
assert(h(nil, def, OBJ, 1, 0, 0) == 7, "not ready: MM6's routine")
print("MOVIE HOOK TEST PASSED")
