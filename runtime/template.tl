-- {{name}}.tl
-- A new game in Teal (typed Lua: https://teal-language.org), made from runtime/template.tl by the content
-- browser's [ + ] (games/). It returns a world; the editor ticks its systems. Edit it while it runs: it reloads on
-- save. Type errors don't stop it: they're warnings. ({{name}} in the template becomes the game's name.)

local ecs = require("ecs")
local w = ecs.world()

-- something to look at: a box that spins, and a title
-- the tree: /data rules and state, /classes components' defaults, /objects
-- what you see (saved), /systems the code, /entities spawned while playing
w:spawn("/objects/box", { transform = { x = 0, y = 0 }, spin = 1,
                          color = { 120, 200, 255 }, rect = { w = 60, h = 60, fill = true } })
w:spawn("/objects/title", { transform = { x = -60, y = -120 }, color = { 230, 230, 240 }, text = "{{name}}" })

-- systems: code leaves (each body runs on its own: no locals from outside it)
local spin = ecs.system(function(): any
  return function(w: World, dt: number)
    local box = w:node("/objects/box").c
    box.transform.r = (box.transform.r or 0) + box.spin * dt
  end
end)

w:spawn("/systems/spin", { system = spin })

return w
