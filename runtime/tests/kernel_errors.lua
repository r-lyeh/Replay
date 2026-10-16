-- kernel_errors.lua - a C² kernel's compile error in the editor: a kernel loaded (lite's require "c2"), its file
-- saved broken: the last that compiled runs on, the log has the error at its place, the editor opens the file at
-- that line.
--   replay games/pong.lua --stop --lite "dofile('runtime/tests/kernel_errors.lua')@3" --frames 100000
local core = require "core"
core.add_thread(function()
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local function wait(s) local t = system.get_time() + s; repeat coroutine.yield(0.05) until system.get_time() >= t end
  local path = "kernel_errors_test.c"
  local function write(t) local f = io.open(path, "wb"); f:write(t); f:close() end
  write("int f(int a) { return a + 1; }\n")
  local c2 = require "c2"
  local k = c2.load(path)
  check(k and k.f(1) == 2, "a kernel")
  wait(0.7)
  write("int f(int a) {\n  return a +;\n}\n")
  wait(0.7)
  check(k and k.f(1) == 2 and k.error, "saved broken: the last that compiled runs on")
  local logged
  local t0 = system.get_time()
  repeat
    coroutine.yield(0.05)
    for _, it in ipairs(core.log_items or {}) do if it.at == path .. ":2" then logged = it end end
    local v = core.active_view
    local name = v and v.doc and v.doc.filename or ""
    local opened = name:sub(-#path) == path and select(1, v.doc:get_selection()) == 2
    if logged and opened then break end
  until system.get_time() - t0 > 60
  check(logged, "the log: the error at its place (" .. path .. ":2)")
  local v = core.active_view
  check(v and v.doc and (v.doc.filename or ""):sub(-#path) == path and select(1, v.doc:get_selection()) == 2, "the editor: the file at that line")
  if v and v.doc then v.doc:clean() end
  os.remove(path)
  print(string.format("kernel reload: %d checks ok, %d failed", ok_n, fail_n))
  if os.getenv("NG_EXIT") then os.exit(0) end
end)
