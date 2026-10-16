-- kept2d_game.lua - a few typed 2D nodes (runtime/tests/run.lua "kept 2D list": the 2D walk's kept list, retain2d.h)
local ecs = require("ecs")
local w = ecs.world()
w:spawn("/config", { window = { w = 640, h = 400, title = "kept2d" } })
w:spawn("/objects/a", { transform = { x = -120, y = 0 }, rect = { w = 60, h = 40, fill = true }, color = { 255, 0, 0 } })
w:spawn("/objects/b", { transform = { x = 120, y = 0 }, circle = { r = 30, fill = true }, color = { 0, 255, 0 } })
w:spawn("/objects/g", { transform = { x = 0, y = 120 } })
w:spawn("/objects/g/k", { transform = { x = 0, y = 0 }, rect = { w = 30, h = 30, fill = true } })
return w
