-- nodegraph_break_c2.lua - the probe and breakpoints in C² (editor/c2_lua.c, C²'s line hook), as in Lua: the graph of
-- games/pong_c2's ball system (a .c2 file): a breakpoint stops the tick mid-kernel (the game paused mid-frame), the
-- graph shows that node, which lines ran and the locals' values; F10 (over) stops on the next
-- line; Continue runs the rest of the tick and it stops there again; removed, it runs on.
--   replay games/pong_c2 --lite "dofile(REPLAY_ROOT .. '/runtime/tests/nodegraph_break_c2.lua')@3" --frames 100000
-- Prints a line per check; NG_EXIT exits.
local core = require "core"
local B = require "plugins.nodegraph.breaks"
core.add_thread(function() local okt, errt = pcall(function()
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local function wait_for(f, secs)
    local t0 = system.get_time()
    repeat coroutine.yield(); local r = f(); if r then return r end until system.get_time() - t0 > (secs or 30)
  end
  local file = (REPLAY_ROOT or ".") .. "/games/pong_c2/systems/ball/system.c2"
  local LINE, NEXT = 0, 0                          -- (run(): every tick, the ball's new place written back)
  do
    local n = 0
    for l in io.lines(file) do
      n = n + 1
      if l:find("x->x = b.x; x->y = b.y; v->x = b.vx; v->y = b.vy;", 1, true) and l:find("^%s+x%->x") then LINE = n end
      if LINE > 0 and n == LINE + 1 then NEXT = n end
    end
  end
  local v = require("plugins.nodegraph").open(file)
  wait_for(function() v:update(); return v.g end)
  check(v.g and v.lang == "c", "the graph of the ball's system.c2")
  -- a breakpoint: the tick stops there
  B.set(file, LINE, true)
  local S = wait_for(function() v:update(); return v.probe and v.probe.brk == LINE and v.probe end)
  check(S, "stopped there (brk = " .. tostring(v.probe and v.probe.brk) .. ")")
  local f, l, n1 = B.where()
  check(l == LINE and f and f:find("system.c2", 1, true), "host_break_where: " .. tostring(f) .. ":" .. tostring(l))
  local rb = S and S.lines[LINE]                   -- (the probe: the frame so far, its lines and their locals as C² shows them)
  check(rb and rb.n and rb.n >= 1, "the probe: the line ran (" .. tostring(rb and rb.n) .. ")")
  check(rb and rb.v and tonumber(rb.v.dt) and rb.v.pending == "false" and rb.v.b ~= nil,
    "its locals: dt = " .. tostring(rb and rb.v and rb.v.dt) .. ", pending = " .. tostring(rb and rb.v and rb.v.pending) .. ", b = " .. tostring(rb and rb.v and rb.v.b))
  -- a pointer to a struct (transform *x), a struct (ball b), a pointer to a struct with one inside (rules *R): the
  -- address, then the members and their values, nested ones too (the text's tooltip; a path reads one)
  local xv = rb and rb.v and rb.v.x or ""
  check(xv:find("^%(transform %*%) 0x") or xv:find("^%(transform %*%) %x"), "x: its type and address: " .. xv)
  local tx = host_probe_eval(B.abs(file), LINE, "\1tree x") or ""
  check(tx:find("\n  x = %-?[%d.]") and tx:find("\n  y = %-?[%d.]"), "x's members: " .. tx:gsub("\n", " | "))
  local tR = host_probe_eval(B.abs(file), LINE, "\1tree R") or ""
  check(tR:find("\n  arena = arena\n    h = 400\n    w = 600", 1, true), "R's members, nested ones too: " .. tR:gsub("\n", " | "))
  check(host_probe_eval(B.abs(file), LINE, "R->arena.w") == "600" and tonumber(host_probe_eval(B.abs(file), LINE, "b.vx") or ""), "a path: R->arena.w = " .. tostring(host_probe_eval(B.abs(file), LINE, "R->arena.w")) .. ", b.vx = " .. tostring(host_probe_eval(B.abs(file), LINE, "b.vx")))
  local fx = host_probe_eval(B.abs(file), LINE, "\1fields R") or ""
  check(fx:find("arena\tarena", 1, true) and fx:find("win\t7", 1, true), "a watch unfolds it: " .. fx:gsub("\n", " | "))
  -- the graph: a pin reading b (a struct ball) on that line, its value; its tip lists b's members (the same tree)
  local pv, pl
  for _, nd in ipairs(v.g.nodes) do
    if nd.line == LINE then
      for _, pin in ipairs(nd.ins or {}) do
        if pin.decl and pin.decl.name == "b" and not pv then local a1, _a2, _a3, a4 = v:pin_value(nd, pin); pv, pl = a1, a4 end
      end
    end
  end
  check(pv == "ball", "a graph pin reading b: " .. tostring(pv))
  local rows = v:value_rows_of("b = " .. tostring(pv), "b", pl or LINE)
  check(#rows >= 6 and rows[2]:find("^    x = ") and rows[4]:find("^    vx = "), "its tip: b's members under it: " .. table.concat(rows, " | "))
  local before = S and S.lines[LINE - 1]
  check(before and before.n and before.n >= 1, "the line before ran too")
  -- F10: the next line of run()
  host_break_step("over")
  local s1 = wait_for(function() local _, ln, n = B.where(); return n and n ~= n1 and { ln, n } end, 15)
  check(s1 and s1[1] == NEXT, "F10 (over): the next line, " .. tostring(s1 and s1[1]) .. " (" .. NEXT .. ")")
  -- Continue: the rest of the tick runs; the next one stops there again
  local n2 = s1 and s1[2]
  host_break_step("continue")
  local s2 = wait_for(function() local _, ln, n = B.where(); return n and n ~= n2 and { ln, n } end, 15)
  check(s2 and s2[1] == LINE, "continued, and stopped there again on the next tick: " .. tostring(s2 and s2[1]))
  -- removed: it runs on
  B.set(file, LINE, false)
  host_break_step("continue")
  local ran = wait_for(function() v:update(); return not B.where() end, 15)
  check(ran, "removed, continued: it runs on (nothing stopped)")
  print(string.format("nodegraph break C2: %d checks ok, %d failed", ok_n, fail_n))
  end) if not okt then print("  FAIL: " .. tostring(errt)); print("nodegraph break C2: 0 checks ok, 1 failed") end
  if os.getenv("NG_EXIT") then os.exit(0) end
end)
