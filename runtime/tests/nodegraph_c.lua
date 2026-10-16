-- nodegraph_c.lua - the node graph of a C² file (plugins/nodegraph/cparse.lua), and editing it (P3.2): on a copy of
-- games/pong_c2/systems/ball/system.c2 (the game's own file untouched):
--   replay games/pong_c2 --stop --lite "dofile(REPLAY_ROOT .. '/runtime/tests/nodegraph_c.lua')@3" --frames 100000
-- Its graph: functions as frames, statements as nodes, variables wired, C types on the pins. Then edits, each one
-- leaving C that C² still compiles: a literal changed, a node moved (a //@node tag), an If added from the menu (a
-- /*@float*/ block) and wired into the flow, code wired into its then and its else (made), a statement deleted;
-- an edit that writes Lua only is refused, the text unchanged. (Parameters, return values, collapsing: nodegraph_c_edits.lua.)
-- Prints a line per check; NG_EXIT exits.
local core = require "core"
core.add_thread(function() local okt, errt = pcall(function()
  for _ = 1, 5 do coroutine.yield() end
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local orig = (REPLAY_ROOT or ".") .. "/games/pong_c2/systems/ball/system.c2"   -- (a folder game: lite's folder is the game's)
  local fh = io.open(orig, "rb"); local text0 = fh:read("*a"); fh:close()
  local dir = (os.getenv("TMPDIR") or os.getenv("TEMP") or "/tmp"):gsub("[/\\]$", "")
  local path = dir .. "/nodegraph_c_ball.c2"
  fh = io.open(path, "wb"); fh:write(text0); fh:close()
  local v = require("plugins.nodegraph").open(path)
  local function settle(cond)
    local t0 = system.get_time()
    repeat coroutine.yield(); v:update() until ((cond == nil or cond()) and v.g and v.change_id == v.doc:get_change_id()) or system.get_time() - t0 > 20
    for _ = 1, 3 do coroutine.yield(); v:update() end
  end
  settle(function() return v.g or v.err end)
  check(v.g and not v.err and v.lang == "c", "the graph of a .c2 file: " .. tostring(v.err) .. " (" .. tostring(v.lang) .. ")")
  local nodes, frames, links = #(v.g and v.g.nodes or {}), {}, #(v.g and v.g.links or {})
  for _, f in ipairs(v.g and v.g.frames or {}) do frames[#frames + 1] = f.title end
  local titles = table.concat(frames, ", ")
  check(nodes > 100 and links > 100, "its nodes and wires: " .. nodes .. ", " .. links)
  check(titles:find("function run", 1, true) and titles:find("function decide", 1, true) and titles:find("function move", 1, true),
    "its functions as frames: " .. titles)
  local dt_type
  for _, n in ipairs(v.g and v.g.nodes or {}) do
    for _, o in ipairs(n.outs or {}) do if o.name == "dt" and o.vtype then dt_type = o.vtype end end
  end
  check(dt_type == "number", "a parameter's C type on its pin (double: a number): dt is " .. tostring(dt_type))
  local c2 = require "c2"
  local function text() return v.doc:get_text(1, 1, math.huge, math.huge) end
  local function compiles(t)                       -- (C² itself: the text still a program)
    local k, err = c2.compile(t, "nodegraph_c_ball.c2")
    return k ~= nil, err
  end
  check(compiles(text()), "the copy compiles before any edit")

  -- a literal: 0.5 (at most 60 degrees) -> 0.25
  local lit
  require("plugins.nodegraph.cparse").walk(v.ast, function(e) if e.tag == "Number" and e.raw == "0.5" and not lit then lit = e end end)
  v:set_literal(lit.pos, lit.epos, "0.25")
  settle()
  local t1 = text()
  local ok1, e1 = compiles(t1)
  check(t1:find("speed * 0.25", 1, true) and ok1, "a literal changed: 0.5 -> 0.25, still C (" .. tostring(e1) .. ")")

  -- a node moved: a //@node tag above its statement
  local function find_hh() for _, n in ipairs(v.g.nodes) do if n.ast and n.ast.tag == "Local" and n.ast.names[1] == "hh" then return n end end end
  local mv = find_hh()
  v.sel = { [mv] = true }
  local x0 = mv.x
  v:nudge(64, 0)
  settle()
  local t2 = text()
  local moved = find_hh()
  local ok2, e2 = compiles(t2)
  check(t2:find("//@node dx=", 1, true) and not t2:find("--@node", 1, true) and ok2, "a node moved: a //@node tag, still C (" .. tostring(e2) .. ")")
  check(moved and moved.x > x0, "and the graph has it there: " .. tostring(x0) .. " -> " .. tostring(moved and moved.x))

  -- an If from the Add menu: floating code, /*@float ... */
  local tmpl
  for _, grp in ipairs(v.C_TEMPLATES) do for _, t in ipairs(grp.items or {}) do if t.name == "If" then tmpl = t end end end
  local fr = v.g.frames[#v.g.frames]
  v:add_node(tmpl, fr.x + 40, fr.y + fr.h + 200)
  settle()
  local t3 = text()
  local ok3, e3 = compiles(t3)
  check(t3:find("/*@float dx=", 1, true) and t3:find("if (true) {", 1, true) and not t3:find("--[[", 1, true) and ok3,
    "an If added from the menu: a /*@float*/ block, still C (" .. tostring(e3) .. ")")
  check(#(v.g.floats or {}) >= 1 and not v.g.floats[1].err, "and the graph reads it as floating code: " .. tostring(v.g.floats[1] and v.g.floats[1].err))

  -- wired into the flow (a flow wire from a statement to the float): the If runs after `double hh = ...`
  local function float_head(match)
    for _, n in ipairs(v.g.nodes) do
      local F = n.edit and n.edit.kind == "float" and n.edit.float
      if F and F.first == n.id and (not match or text():sub(F.inner_pos, F.inner_epos):find(match, 1, true)) then return n end
    end
  end
  local function out_of(n, name)                   -- n's flow output called name ("": after it, "then", "else")
    for k, o in ipairs(n.xouts or {}) do if o.name == name then return { node = n, side = "out", i = k, exec = true } end end
  end
  local function wire(A, name, B)
    v:connect_exec(out_of(A, name), { node = B, side = "in", i = 1, sock = B.xin, exec = true })
    settle()
  end
  wire(find_hh(), "", float_head("if (true)"))
  local t5 = text()
  local ok5, e5 = compiles(t5)
  local hh_at, if_at = t5:find("double hh =", 1, true), t5:find("if (true) {", 1, true)
  check(ok5 and if_at and hh_at < if_at and not float_head("if (true)") and not t5:find("/*@float dx=52", 1, true),
    "wired into the flow: the If after `double hh`, out of its float, still C (" .. tostring(e5) .. ")")
  local function the_if()
    for _, n in ipairs(v.g.nodes) do if n.ast and n.ast.tag == "If" and text():sub(n.ast.pos, n.ast.pos + 9) == "if (true) " then return n end end
  end
  local int_t
  for _, grp in ipairs(v.C_TEMPLATES) do for _, t in ipairs(grp.items or {}) do if t.name == "int" then int_t = t end end end
  local fr2 = v.g.frames[#v.g.frames]
  v:add_node(int_t, fr2.x + 40, fr2.y + fr2.h + 300)
  settle()
  wire(the_if(), "then", float_head("int value"))
  local t6 = text()
  local ok6, e6 = compiles(t6)
  check(ok6 and t6:find("if %(true%) {%s*\n%s*int value = 0;%s*\n%s*}"), "into its then: inside its braces, still C (" .. tostring(e6) .. ")")
  local fr3 = v.g.frames[#v.g.frames]
  v:add_node(int_t, fr3.x + 40, fr3.y + fr3.h + 300)
  settle()
  wire(the_if(), "else", float_head("int value2"))
  local t7 = text()
  local ok7, e7 = compiles(t7)
  check(ok7 and t7:find("} else {%s*\n%s*int value2 = 0;%s*\n%s*}"), "into its else (none yet: `else { }` made for it), still C (" .. tostring(e7) .. ")")

  -- a statement deleted: rp_log(...) when the game's won
  local del
  for _, n in ipairs(v.g.nodes) do if n.ast and n.ast.tag == "CallStat" and n.ast.call.fn.name == "rp_log" then del = n end end
  v:delete_nodes({ del })
  settle()
  local t4 = text()
  local ok4, e4 = compiles(t4)
  check(not t4:find("rp_log(w,", 1, true) and ok4, "a statement deleted, still C (" .. tostring(e4) .. ")")

  -- an edit that writes Lua only (naming a table): refused, the text as it was
  local before = text()
  local r = v:name_table({})
  check(r == false and text() == before, "naming a table (Lua only): refused, the text unchanged")
  print(string.format("nodegraph c: %d checks ok, %d failed", ok_n, fail_n))
  end)
  if not okt then print("nodegraph c: 0 checks ok, 1 failed: " .. tostring(errt)) end
  if os.getenv("NG_EXIT") then os.exit(0) end
end)
