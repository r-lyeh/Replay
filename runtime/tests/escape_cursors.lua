-- escape_cursors.lua - Escape, pressed (a key event through replay.c, not the command called): with lite's keys
-- (the game stopped, a text file in front, several cursors) it reaches lite: one cursor left, no ESC menu.
--   replay games/pong.lua --stop --lite "dofile('runtime/tests/escape_cursors.lua')@3" --events "k27,0@60 K27,0@61" --frames 100000
local core = require "core"
core.add_thread(function()
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local path = "escape_cursors_test.txt"
  local f = io.open(path, "wb"); f:write("one\ntwo\nthree\nfour\n"); f:close()
  local dv = require("core.docview")(core.open_doc(path))
  core.root_view:get_active_node():add_view(dv)
  core.set_active_view(dv)
  local doc = dv.doc
  doc:set_selection(4, 2); doc:add_selection(2, 3, 2, 1); doc:add_selection(3, 1)   -- (line 2: its caret at 3, selected back to 1)
  check(#doc.selections == 12, "three cursors")
  local t0 = system.get_time()
  repeat coroutine.yield(0.05) until #doc.selections == 4 or system.get_time() - t0 > 60
  local l, c, l2, c2 = doc:get_selection()
  check(#doc.selections == 4 and l == 2 and c == 3, "Escape pressed: one cursor left, the nearest the start (" .. #doc.selections / 4 .. " left, at " .. tostring(l) .. ":" .. tostring(c) .. ")")
  check(l2 == l and c2 == c, "nothing selected: the caret where it was")
  check(not rawget(_G, "host_call") or host_call("esc_menu?") ~= "open", "and no ESC menu")
  doc:clean()
  os.remove(path)
  print(string.format("escape cursors: %d checks ok, %d failed", ok_n, fail_n))
  if os.getenv("NG_EXIT") then os.exit(0) end
end)
