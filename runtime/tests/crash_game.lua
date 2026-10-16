-- crash_game.lua - a game whose system calls a C² kernel that crashes after a few ticks (runtime/tests/run.lua
-- "kernel crash"): the error overlay shows it, at the kernel's line, and the game and the editor go on. Not a demo.
local ecs = require("ecs")
local c2 = require("c2")
local here = (debug.getinfo(1, "S").source or ""):match("^@(.*[/\\])") or "runtime/tests/"
ecs.code_globals.crashy = assert(c2.load(here .. "crash_kernel.c"))
local w = ecs.world()
local boom = ecs.system(function()
  return function(w, dt)
    local n = w:node("/data/count").c
    n.ticks = n.ticks + 1
    if n.ticks == 10 then return crashy.peek(nil) end
  end
end)
local fine = ecs.system(function()
  return function(w, dt)
    local n = w:node("/data/count").c
    n.fine = n.fine + 1
  end
end)
w:spawn("/data/count", { ticks = 0, fine = 0 })
w:spawn("/systems", { order = { "boom", "fine" } })
w:spawn("/systems/boom", { system = boom })
w:spawn("/systems/fine", { system = fine })
return w
