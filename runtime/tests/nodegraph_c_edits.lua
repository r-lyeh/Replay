-- nodegraph_c_edits.lua - the node graph's edits that make C its own way (P3.2): a parameter added and removed (the
-- file's calls follow), a return value (a void function returns a value), statements collapsed to a function (a
-- static one above, its parameters typed, one value back). On a C file of its own in the temp folder:
--   replay games/pong --stop --lite "dofile(REPLAY_ROOT .. '/runtime/tests/nodegraph_c_edits.lua')@3" --frames 100000
-- Each result must still read as C (cparse); an edit C can't take is refused, the text unchanged. Prints a line per check.
local core = require "core"
core.add_thread(function() local okt, errt = pcall(function()
  for _ = 1, 5 do coroutine.yield() end
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local text0 = table.concat({
    "static double twice(double x) {",
    "    return x * 2;",
    "}",
    "static void hello(void) {",
    "    return;",
    "}",
    "struct pt { double x, y; };",
    "static bool ready(int n) {",
    "    if (n > 3) return true;",
    "    return false;",
    "}",
    "static double len2(void) {",
    "    struct pt p = { .x = 3, .y = 4 };",
    "    return p.x * p.x + p.y * p.y;",
    "}",
    "double run(double v) {",
    "    double a = v + 1;",
    "    double b = a * 3;",
    "    double c = b - twice(a);",
    "    return c;",
    "}",
    "" }, "\n")
  local dir = (os.getenv("TMPDIR") or os.getenv("TEMP") or "/tmp"):gsub("[/\\]$", "")
  local path = dir .. "/nodegraph_c_edits_" .. os.time() .. ".c"
  local fh = io.open(path, "wb"); fh:write(text0); fh:close()
  local v = require("plugins.nodegraph").open(path)
  local function settle(cond)
    local t0 = system.get_time()
    repeat coroutine.yield(); v:update() until ((cond == nil or cond()) and v.g and v.change_id == v.doc:get_change_id()) or system.get_time() - t0 > 20
    for _ = 1, 3 do coroutine.yield(); v:update() end
  end
  settle(function() return v.g or v.err end)
  local cparse = require "plugins.nodegraph.cparse"
  local function text() return (v.doc:get_text(1, 1, math.huge, math.huge):gsub("%s+$", "")) .. "\n" end
  local function compiles(t) local ast, err = cparse.parse(t); return ast ~= nil, err end
  check(v.g and v.lang == "c" and compiles(text()), "the file: a graph, and it reads as C (" .. tostring(v.err) .. ")")
  local function fn_named(name)
    local found
    require("plugins.nodegraph.cparse").walk(v.ast, function(e) if e.tag == "Function" and e.name == name and not found then found = e end end)
    return found
  end

  -- a parameter: twice(double x, double arg1), its call twice(a, 0)
  v:add_param(fn_named("twice"))
  settle()
  local t1 = text()
  local ok1, e1 = compiles(t1)
  check(t1:find("twice(double x, double arg1)", 1, true) and t1:find("twice(a, 0)", 1, true) and ok1,
    "a parameter added: typed, its call given a 0, still C (" .. tostring(e1) .. ")")
  -- removed again: the text as it was
  v:remove_param(fn_named("twice"), 2)
  settle()
  local ok2, e2 = compiles(text())
  check(text() == text0 and ok2, "and removed: its call's argument too, the text as it was (" .. tostring(e2) .. ")")
  -- a used parameter: refused
  v:remove_param(fn_named("twice"), 1)
  settle()
  check(text() == text0, "a parameter the function uses: not removed")
  local pinned
  for _, p in ipairs(v.pins or {}) do if p.name == "x" and p.until_t then pinned = p end end
  check(pinned and v.note and v.note.warn, "and its references pinned for a while, the note a warning")

  -- a return value: hello() returned nothing, returns double now
  local rn
  for _, n in ipairs(v.g.nodes) do
    if n.ast and n.ast.tag == "Return" and #n.ast.exprs == 0 then rn = n end
  end
  v:add_return_value(rn, nil, "number")
  settle()
  local t3 = text()
  local ok3, e3 = compiles(t3)
  check(t3:find("static double hello(void) {\n    return 0;", 1, true) and ok3, "a return value: void -> double, return 0; still C (" .. tostring(e3) .. ")")
  -- its return type from the header's menu: bool (its returns keep their values), then void (they lose them)
  v:c_set_return_type(fn_named("hello"), "bool")
  settle()
  local ok3b, e3b = compiles(text())
  check(text():find("static bool hello(void) {\n    return 0;", 1, true) and ok3b, "return type: bool (" .. tostring(e3b) .. ")")
  v:c_set_return_type(fn_named("hello"), "void")
  settle()
  local ok3c, e3c = compiles(text())
  check(text():find("static void hello(void) {\n    return;", 1, true) and ok3c, "return type: void, its return bare again (" .. tostring(e3c) .. ")")
  -- a bare return in a function returning bool (as one added from the menu): "+ add value" gives it one
  local src = v.doc:get_text(1, 1, math.huge, math.huge)
  local at = src:find("    return false;", 1, true)
  v:apply_edits(src, { { pos = at, epos = at + #"    return false;" - 1, text = "    return;" } })
  settle()
  local bare
  for _, n in ipairs(v.g.nodes) do
    if n.ast and n.ast.tag == "Return" and #n.ast.exprs == 0 and v:c_function_of(n.ast) and v:c_function_of(n.ast).name == "ready" then bare = n end
  end
  v:add_return_value(bare, nil, nil)
  settle()
  local ok3d, e3d = compiles(text())
  check(bare and text():find("    return false;", 1, true) and ok3d, "a bare return in a bool function: + add value gives false (" .. tostring(e3d) .. ")")
  -- one more on a function that returns one: refused
  local before = text()
  local rn2
  for _, n in ipairs(v.g.nodes) do if n.ast and n.ast.tag == "Return" and n.ast.exprs[1] and n.ast.exprs[1].tag == "Id" then rn2 = n end end
  v:add_return_value(rn2, nil, "number")
  settle()
  check(text() == before, "a second value: refused (C returns one)")

  -- collapse: `double b = ...; double c = ...;` -> static double new_function(double a) {...} and double c = new_function(a);
  local sel = {}
  for _, n in ipairs(v.g.nodes) do
    if n.ast and n.ast.tag == "Local" and (n.ast.names[1] == "b" or n.ast.names[1] == "c") then sel[#sel + 1] = n end
  end
  v:collapse_to_function(sel)
  settle()
  local t5 = text()
  local ok5, e5 = compiles(t5)
  check(#sel == 2 and t5:find("static double new_function(double a) {", 1, true) and t5:find("double c = new_function(a);", 1, true)
    and t5:find("return c;", 1, true) and ok5, "collapsed: a static function above, typed, one value back, still C (" .. tostring(e5) .. ")")
  local nf = t5:find("static double new_function", 1, true)
  local rf = t5:find("double run(double v)", 1, true)
  check(nf and rf and nf < rf, "the new function above the one they were in")
  -- `double a = v + 1;` alone: a is read after it: it comes back (double a = new_function2(v);)
  local sel2 = {}
  for _, n in ipairs(v.g.nodes) do if n.ast and n.ast.tag == "Local" and n.ast.names[1] == "a" then sel2[#sel2 + 1] = n end end
  local function_c = text():find("double c = new_function(a);", 1, true)
  v:collapse_to_function(sel2)
  settle()
  check(function_c and text():find("static double new_function2(double v)", 1, true) and text():find("double a = new_function2(v);", 1, true)
    and compiles(text()), "a variable declared in them, read after: returned, declared at the call")
  -- a struct's fields (its node's menu): added, retyped, removed; one the file reads: refused, its places pinned
  local st
  for _, s in ipairs(v.ast.body.stmts) do if s.tag == "TypeDecl" and s.name == "pt" then st = s end end
  local function field_named(nm) for _, s2 in ipairs(v.ast.body.stmts) do if s2.tag == "TypeDecl" and s2.name == "pt" then st = s2 end end
    for _, f in ipairs(st.body.fields) do if f.name == nm then return f end end end
  field_named("x")
  v:c_struct_add_field(st, "int")
  settle()
  local ok6, e6 = compiles(text())
  check(text():find("struct pt { double x, y; int field; };", 1, true) and ok6, "a field added: int field (" .. tostring(e6) .. ")")
  v:c_struct_retype_field(st, field_named("y"), "float")
  settle()
  local ok7, e7 = compiles(text())
  check(text():find("double x; float y;", 1, true) and ok7, "y retyped: out of `double x, y` as float y (" .. tostring(e7) .. ")")
  before = text()
  v:c_struct_remove_field(st, field_named("x"))
  settle()
  check(text() == before and v.note and v.note.warn and v.note.text:find("reads it", 1, true), "x removed: refused, the file reads it")
  -- the initializer of a struct pt: its missing field offered, added as .field = 0; then removed again
  local tn
  for _, n in ipairs(v.g.nodes) do if n.tnode and n.class == "struct pt" then tn = n end end
  local cls = v.g.classes["struct pt"]
  v:add_class_field(tn, cls and cls.by.field)
  settle()
  local ok8, e8 = compiles(text())
  check(tn and text():find("{ .x = 3, .y = 4, .field = 0 }", 1, true) and ok8, "the initializer: its struct's missing field added (" .. tostring(e8) .. ")")
  local fpin
  for _, n in ipairs(v.g.nodes) do if n.tnode then for _, p in ipairs(n.ins) do if p.name == "field" and p.field then fpin = p end end end end
  v:remove_field(fpin)
  settle()
  v:c_struct_remove_field(st, field_named("field"))
  settle()
  local ok9, e9 = compiles(text())
  check(text():find("{ .x = 3, .y = 4 }", 1, true) and text():find("struct pt { double x; float y; };", 1, true) and ok9,
    "and removed: from the initializer, then from the struct (" .. tostring(e9) .. ")")
  os.remove(path)
  print(string.format("nodegraph c edits: %d checks ok, %d failed", ok_n, fail_n))
  end)
  if not okt then print("nodegraph c edits: 0 checks ok, 1 failed: " .. tostring(errt)) end
  if os.getenv("NG_EXIT") then os.exit(0) end
end)
