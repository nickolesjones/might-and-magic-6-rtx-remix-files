#!/bin/sh
# Runs the bridge's Lua tests with LuaJIT (apt install luajit) against lua/MM6DX9Bridge.lua
cd "$(dirname "$0")/test"
export MM6DX9_TESTDIR="${TMPDIR:-/tmp}/mm6dx9test/"
mkdir -p "$MM6DX9_TESTDIR"
fail=0
for t in pagetest holdtest chartest; do luajit $t.lua | tail -1 || fail=1; done
exit $fail
