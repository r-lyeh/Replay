-- tests_menu.lua - the main menu's Editor > Tests (editor/menus.h): run.lua's suites listed by group (run.lua --menu, in a Lua
-- of replay's), what a pick runs (replay --lua runtime/tests/run.lua --exe replay --pick N), and a run in lite's
-- console, its lines in a Console tab (replay.lua: lite_run_tests): one quick suite, in a folder of its own.
--   replay games/pong.lua --stop --lite "dofile(REPLAY_ROOT .. '/runtime/tests/tests_menu.lua')@3" --frames 100000
local core = require "core"
core.add_thread(function()
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local list = host_call("tests?") or ""
  local n, groups = list:match("^(%d+)\t(.*)$")
  n = tonumber(n) or 0
  check(n > 100, "the suites listed (" .. list:sub(1, 80) .. ")")
  local gs = {}
  for g in (groups or ""):gmatch("[^,]+") do gs[#gs + 1] = g end
  check(gs[1] == "Lua" and groups:find("Games", 1, true) and groups:find("Online", 1, true), "by group, Lua first (" .. tostring(groups) .. ")")
  local all = host_call("tests_cmd 1 1") or ""
  check(all:find("--lua runtime/tests/run.lua --exe", 1, true) and not all:find("--pick", 1, true), "All: every suite (" .. all .. ")")
  local lua = host_call("tests_cmd 2 1") or ""
  local picks = lua:match("%-%-pick ([%d,]+)") or ""
  local c = 0
  for _ in picks:gmatch("%d+") do c = c + 1 end
  check(c >= 30 and picks:match("^1,"), "Lua > All: its suites (" .. c .. ")")
  local one = host_call("tests_cmd 2 3") or ""
  check(one:match("%-%-pick (%d+)$") == "2", "Lua > its 2nd suite: --pick 2 (" .. one .. ")")
  local cg
  for k, g in ipairs(gs) do if g == "Online" then cg = k end end
  local og = cg and host_call("tests_cmd " .. (cg + 1) .. " 1") or ""
  check(og:match("%-%-pick [%d,]+$"), "Online > All (" .. og .. ")")
  -- a run: the Lua group's theme_colors (quick), in a temporary folder of its own (not the one running us)
  local tmp = (os.getenv("TEMP") or os.getenv("TMPDIR") or "/tmp"):gsub("[/\\]$", "") .. "/replay-tests-menu"
  local cmd = one:gsub("%-%-pick %d+$", "--only theme_colors --jobs 1 --tmp \"" .. tmp .. "\"")
  local View = require "core.view"
  core.active_view = View()                        -- (as a pick in the ☰ menu: the active view is the menu, in no tab)
  lite_run_tests(cmd)
  local CV = package.loaded["plugins.console.view"]
  check(CV and core.active_view and core.active_view:is(CV), "a Console tab, in front")
  local console = require("plugins.console")
  local out
  for i = 1, 20 do local name, v = debug.getupvalue(console.clear, i); if name == "output" then out = function() local _, o = debug.getupvalue(console.clear, i); return o end break end end
  local function text() local t = {}; for _, l in ipairs(out and out() or {}) do t[#t + 1] = l.text end return table.concat(t, "\n") end
  local t0 = system.get_time()
  repeat coroutine.yield(0.2) until text():find("suites?, %d+ failed") or system.get_time() - t0 > 90
  local got = text()
  check(got:find("== theme_colors", 1, true), "its line, live in the tab")
  check(got:find("1 suites, 0 failed", 1, true), "and the summary: passed (" .. (got:match("%d+ suites[^\n]*") or got:sub(-200)) .. ")")

  print(string.format("tests menu: %d checks ok, %d failed", ok_n, fail_n))
  if os.getenv("NG_EXIT") then os.exit(0) end
end)
