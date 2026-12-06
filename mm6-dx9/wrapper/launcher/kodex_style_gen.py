import json,sys
MARK="-- MM6 DX9: HUD style v6"
V1_GLASS="      if K.dx9Style then r, g, b = r * 0.30 + 2, g * 0.55 + 10, b * 0.85 + 34 end\n"
V2_GLASS="      if K.dx9Style then r, g, b = r * 0.53, g * 0.53, b * 0.53 end\n"
pairs=[
("local FILL_RGB, FILL_A = {14, 12, 10}, 205",
 MARK+" (MM6DX9Bridge.cfg HudStyle=1, set by launch.exe: dark see-through glass and panels, white grid lines, gold trim)\n"
 "pcall(function() local f = io.open((AppPath or \"\") .. \"MM6DX9Bridge.cfg\", \"r\"); if f then local c = f:read(\"*a\") or \"\"; f:close(); K.dx9Style = c:match(\"HudStyle%s*=%s*1\") ~= nil end end)\n"
 "if K.dx9Style then C.inner, C.pillOn, C.dx9Line, C.dx9Cell, C.dx9CellOn = rgb(96, 96, 96), rgb(70, 70, 70), rgb(210, 210, 210), rgb(3, 5, 9), rgb(14, 22, 38) end\n"
 "local FILL_RGB, FILL_A = {14, 12, 10}, 205\n"
 "if K.dx9Style then FILL_RGB, FILL_A = {0, 0, 0}, 128 end"),
("      b = (lum + (b - lum) * GLASS_SAT) * GLASS_BRI\n",
 "      b = (lum + (b - lum) * GLASS_SAT) * GLASS_BRI\n" +
 V2_GLASS),
("  frame(x0, y0, x1, y1, C.goldDk)\n  frame(x0 + 2, y0 + 2, x1 - 2, y1 - 2, C.inner)",
 "  frame(x0, y0, x1, y1, K.dx9Style and C.gold or C.goldDk)\n  frame(x0 + 2, y0 + 2, x1 - 2, y1 - 2, C.inner)"),
("fill(x, y, x + cell - 2, y + cell - 2, filled and rgb(36, 31, 26) or rgb(26, 22, 18))",
 "if not K.dx9Style then fill(x, y, x + cell - 2, y + cell - 2, filled and rgb(36, 31, 26) or rgb(26, 22, 18)) end"),
("fill(x, y, x + cl - 2, y + cl - 2, rgb(26, 22, 18))",
 "if not K.dx9Style then fill(x, y, x + cl - 2, y + cl - 2, rgb(26, 22, 18)) end"),
# grid lines (all occurrences)
("rgb(8, 6, 4)); vline(", "K.dx9Style and C.dx9Line or rgb(8, 6, 4)); vline("),
("y + cell - 2, rgb(8, 6, 4))", "y + cell - 2, K.dx9Style and C.dx9Line or rgb(8, 6, 4))"),
("y + cl - 2, rgb(8, 6, 4))", "y + cl - 2, K.dx9Style and C.dx9Line or rgb(8, 6, 4))"),
("rgb(64, 54, 38)); vline(", "K.dx9Style and C.dx9Line or rgb(64, 54, 38)); vline("),
("y + cell - 2, rgb(64, 54, 38))", "y + cell - 2, K.dx9Style and C.dx9Line or rgb(64, 54, 38))"),
("y + cl - 2, rgb(64, 54, 38))", "y + cl - 2, K.dx9Style and C.dx9Line or rgb(64, 54, 38))"),
]
pairs.append(("  for _, k in ipairs(keys) do\n    x = x - textWidth(own(small), k[2])",
 "  if rawget(_G, \"MM6DX9PadUI\") then  -- MM6 DX9: the controller's buttons while it is used\n"
 "    local m = {Esc = \"B\", Tab = page == \"book\" and \"X\" or \"LT RT\"}\n"
 "    for _, k in ipairs(keys) do k[1] = m[k[1]] or k[1] end\n"
 "    if page ~= \"house\" and page ~= \"chest\" and fastI4(SCREEN_CURRENT) ~= 15 then keys[#keys + 1] = {\"LB RB\", \"Pages\"} end\n" "    if page == \"stats\" or page == \"skills\" or page == \"inventory\" or page == \"awards\" then if fastI4(SCREEN_CURRENT) ~= 15 then keys[#keys + 1] = {\"D-pad\", \"Tabs\"} end end\n"
 "  end\n"
 "  for _, k in ipairs(keys) do\n    x = x - textWidth(own(small), k[2])"))
pairs.append(("    tafel(CONTENT.x0, CONTENT.top, CONTENT.x1, INV.panelY1, T(\"BACKPACK\"))\n",
 "    tafel(CONTENT.x0, CONTENT.top, CONTENT.x1, INV.panelY1, T(\"BACKPACK\"))\n"
 "    if rawget(_G, \"MM6DX9SortInventory\") then  -- MM6 DX9: a sort button in the backpack's title line\n"
 "      local f = fontObj(\"FontSmallnum\")\n"
 "      local lab = rawget(_G, \"MM6DX9PadUI\") and \"X  Sort\" or \"Sort\"\n"
 "      local bx1 = CONTENT.x1 - 8\n"
 "      local bw = textWidth(own(f), lab) + 14\n"
 "      roundRect(bx1 - bw, CONTENT.top + 3, bx1, CONTENT.top + 16, 2, C.key, C.keyEdge)\n"
 "      text(f, lab, bx1 - floor(bw / 2), CONTENT.top + 4, C.cream, \"m\")\n"
 "      K.dx9Sort = {bx1 - bw, CONTENT.top + 3, bx1, CONTENT.top + 16}\n"
 "    end\n"))
pairs.append(("  local pill = (t.Msg == 0x201 or t.Msg == 0x202) and pillAt(x, y)\n",
 "  if K.dx9Sort and (t.Msg == 0x201 or t.Msg == 0x202) and pageName() == \"inventory\" and inRect(x, y, K.dx9Sort) then  -- MM6 DX9: sort\n"
 "    if t.Msg == 0x201 then local fn = rawget(_G, \"MM6DX9SortInventory\"); if fn then pcall(fn) end; K.cacheKey = nil end\n"
 "    t.Handled, t.Result = true, 0\n"
 "    return\n"
 "  end\n"
 "  local pill = (t.Msg == 0x201 or t.Msg == 0x202) and pillAt(x, y)\n"))
MENU_MARK="-- MM6 DX9: controller prompts v1"
menu_pairs=[
('  for _, k in ipairs({{"Esc", T("Resume")}, {T("Wheel"), T("Scroll")}}) do',
 '  '+MENU_MARK+' (the controller\'s buttons while it is used)\n'
 '  for _, k in ipairs(rawget(_G, "MM6DX9PadUI") and {{"B", T("Resume")}, {"A", "Select"}, {"D-pad", "Move"}} or {{"Esc", T("Resume")}, {T("Wheel"), T("Scroll")}}) do'),
('      if n.key then\n        local kw = U.textWidth(small, n.key) + 8\n        U.roundRect(r[3] - 6 - kw, r[2] + 2, r[3] - 6, r[2] + 17, 2, C.key, C.keyEdge)\n        U.text(small, n.key, r[3] - 6 - floor(kw / 2), r[2] + 4, C.cream, "m")',
 '      if n.key then\n        local nk = rawget(_G, "MM6DX9PadUI") and n.key == "Esc" and "B" or n.key\n        local kw = U.textWidth(small, nk) + 8\n        U.roundRect(r[3] - 6 - kw, r[2] + 2, r[3] - 6, r[2] + 17, 2, C.key, C.keyEdge)\n        U.text(small, nk, r[3] - 6 - floor(kw / 2), r[2] + 4, C.cream, "m")'),
]
def apply_menu(t):
    if MENU_MARK in t: return t,0
    n=0
    for a,b in menu_pairs:
        if a in t: t=t.replace(a,b); n+=1
    return t,n
def apply(t):
    if MARK in t: return t,0
    n=0
    for a,b in pairs:
        if a in t: t=t.replace(a,b); n+=1
    return t,n
if sys.argv[1]=="inc":
    def cs(x): return json.dumps(x)
    out=["// generated by gen.py: the Kodex screen restyle (old, new); each replaced everywhere it occurs",
         "static const char* KODEX_MARK = %s;"%cs(MARK),"static const char* KODEX_PAIRS[][2] = {"]
    for a,b in pairs: out.append("    {%s, %s},"%(cs(a),cs(b)))
    out.append("};")
    out.append("static const char* MENU_MARK = %s;"%cs(MENU_MARK))
    out.append("static const char* MENU_PAIRS[][2] = {")
    for a,b in menu_pairs: out.append("    {%s, %s},"%(cs(a),cs(b)))
    out.append("};")
    open(sys.argv[2],"w").write("\n".join(out)+"\n")
elif sys.argv[1]=="menu":
    t=open(sys.argv[2]).read(); t2,n=apply_menu(t); open(sys.argv[3],"w").write(t2); print("applied",n,"of",len(menu_pairs))
else:
    t=open(sys.argv[2]).read(); t2,n=apply(t); open(sys.argv[3],"w").write(t2); print("applied",n,"of",len(pairs))
