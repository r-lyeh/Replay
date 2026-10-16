-- impostors3d.lua - impostors: far meshes drawn as a picture facing the camera
-- about: 3D demo: fly over a forest of every kind of tree, the far ones drawn as impostors (WASD, Q / E, arrows or drag: fly, I: invert Y; + / -: how many, SPACE: none, far, all, T: tint, V: views, B: blend)
--
-- mesh = { "pine:2", impostor = { from = 25, axes = "xy", views = 16, blend = 2, cell = 128 } }: past 25 m the tree is
-- a quad facing the camera, its picture taken once from the views nearest the camera's direction (docs/3D.md §35).
-- "xy": views round it and over it (a hemisphere), as a fly camera looks down on them too.
-- The trees: every built-in plant (tree, pine, bush, four of each kind: twelve meshes), placed by staggered
-- concentric intersection (Casey Muratori, caseymuratori.com/blog_0012, The Witness's ground cover): the points
-- where two families of concentric circles cross (centres off the forest's left, below and above it), every third
-- ring of each nudged out by 0.3 of the ring step. No grid's rows, no random clumps or gaps. A clearing in the
-- middle, kgirls walking and idling in it: animated impostors (`frames = 8` pictures of the clip a view).
--   Fly: W / S forward / back, A / D sideways, E / Q up / down, the arrows or a drag (left button) to look, SHIFT
--   faster, R back to the start, I: Y inverted or not (not at first; inverted: up looks down, as a plane's stick).
--   + / - (or Page Up / Page Down): a bigger / smaller forest (8 sizes, about 140 to
--   22000 trees). SPACE: which ones are impostors, in turn: none (every one a mesh), far (past 25 m), all (the near
--   ones too). T: tint them (red: which ones are pictures), V: the views (4, 8, 16, 32), B: blend (1..4). Click the
--   game view first: the keys are the game's then (ESC gives them back).

local ecs = require("ecs")
local w = ecs.world()

w:spawn("/config", { window = { w = 640, h = 400, title = "impostors3d", mouse = true } })
w:spawn("/data/state", { mode = "far", tint = false, views = 16, blend = 2, far = 0, near = 0, counted = 0,
                         size = 2, built = 0,     -- (size: the forest's, 1..8: HALF; built: the one there now, 0 none)
                         invert = false,           -- (the fly camera's Y: true, up looks down)
                         cam = { x = 0, y = 4, z = 14, yaw = 0, pitch = -0.08 } })   -- (the fly camera: where, which way)
w:spawn("/data/input", { held = {} })
w:spawn("/objects/view", {
  transform = { x = 0, y = -4 },
  camera3d = { w = 640, h = 348, fov = 60, eye = { 0, 4, 14 }, at = { 0, 4, 13 }, far = 300,
               clear = { 150, 190, 230 }, ambient = { 110, 110, 120 }, sun = { dir = { -0.4, -1, -0.5 }, color = { 255, 244, 228 } } },
})
w:spawn("/objects/view/ground", { transform3d = { s = 200 }, mesh = { "plane", color = { 90, 140, 80 } } })
-- the trees and the kgirls: under /objects/view/field, made (again) by the forest system when the size changes
w:spawn("/objects/title", { transform = { x = 0, y = 186 }, text = { "", font = "sans", size = 13, align = "center" }, color = { 230, 230, 240 } })
w:spawn("/objects/help", { transform = { x = 0, y = -190 }, text = { "WASD, Q / E: fly   arrows or drag: look   I: invert Y   SHIFT: faster   R: start",
        font = "sans", size = 12, align = "center" }, color = { 230, 230, 240 } })

w:spawn("/systems/input", { system = ecs.system(function()
  local FROM = { none = 1e9, far = 25, all = 0 }   -- (each mode's impostor.from, m)
  return {
    on_key = function(w, key, down)
      w:node("/data/input").c.held[key] = down or nil
      if not down then return end
      local st = w:node("/data/state").c
      if key == "+" or key == "=" or key == "keypad +" or key == "pageup" then st.size = math.min(8, st.size + 1)
      elseif key == "-" or key == "keypad -" or key == "pagedown" then st.size = math.max(1, st.size - 1)
      elseif key == "space" then st.mode = st.mode == "none" and "far" or st.mode == "far" and "all" or "none"
      elseif key == "t" then st.tint = not st.tint
      elseif key == "v" then st.views = st.views >= 32 and 4 or st.views * 2
      elseif key == "b" then st.blend = st.blend % 4 + 1
      elseif key == "i" then st.invert = not st.invert return
      elseif key == "r" then st.cam = { x = 0, y = 4, z = 14, yaw = 0, pitch = -0.08 }
      else return end
      for _, nd in ipairs(w:query("mesh")) do     -- (every one's impostor: as the keys say)
        local im = type(nd.c.mesh) == "table" and nd.c.mesh.impostor
        if im then
          im.from = FROM[st.mode]
          im.views, im.blend, im.debug = st.views, st.blend, st.tint or nil
        end
      end
    end,
  }
end) })

w:spawn("/systems/forest", { system = ecs.system(function()
  local HALF = { 27, 40, 58, 85, 120, 170, 243, 342 }   -- (the forest's half width, m: 140 .. 22000 trees, 4.5 m apart)
  local STEP, CLEAR = 4.5, 16                           -- (the rings' step, m; the clearing's radius)
  local FROM = { none = 1e9, far = 25, all = 0 }        -- (each mode's impostor.from, m)
  -- staggered concentric intersection over [-H, H]^2 (blog_0012): rings round A (left, below) and B (left, above),
  -- radius H + STEP * i, every third one (by the other family's ring) pushed out 0.3 STEP; where an A ring crosses
  -- a B ring, a point. Only the rings that reach the square (its nearest and farthest distance from each centre).
  local function points(H)
    local A, B, base, out = { -2 * H, -2 * H }, { -2 * H, 2 * H }, H, {}
    local function reach(c)
      local function ax(v) local lo, hi = -H - v, H - v return lo > 0 and lo or hi < 0 and -hi or 0, math.max(math.abs(lo), math.abs(hi)) end
      local nx, fx = ax(c[1])
      local ny, fy = ax(c[2])
      local n, f = math.sqrt(nx * nx + ny * ny), math.sqrt(fx * fx + fy * fy)
      return math.max(0, math.floor((n - base) / STEP) - 1), math.ceil((f - base) / STEP) + 1
    end
    local a0, a1 = reach(A)
    local b0, b1 = reach(B)
    local dx, dy = B[1] - A[1], B[2] - A[2]
    local d = math.sqrt(dx * dx + dy * dy)
    local ex, ey = dx / d, dy / d
    for i = a0, a1 do
      for j = b0, b1 do
        local ra = base + STEP * i + (j % 3 == 0 and 0.3 * STEP or 0)
        local rb = base + STEP * j + (i % 3 == 0 and 0.3 * STEP or 0)
        if d <= ra + rb and d >= math.abs(ra - rb) then   -- (the two circles cross: two points, either side of AB)
          local a = (ra * ra - rb * rb + d * d) / (2 * d)
          local h = math.sqrt(math.max(0, ra * ra - a * a))
          local mx, my = A[1] + ex * a, A[2] + ey * a
          for s = -1, 1, 2 do
            local x, y = mx - ey * h * s, my + ex * h * s
            if x >= -H and x <= H and y >= -H and y <= H then out[#out + 1] = { x, y } end
          end
        end
      end
    end
    return out
  end
  local KINDS = {                                       -- (every built-in plant, four of each: how often, its size in m)
    { "pine", 0.40, 5, 8 }, { "tree", 0.40, 4, 6 }, { "bush", 0.20, 1.2, 2.2 },
  }
  local function build(w, st)
    if w:node("/objects/view/field") then w:remove("/objects/view/field") end
    w:spawn("/objects/view/field", { transform3d = {} })
    local H, trees, girls = HALF[st.size], 0, 0
    local function imp()
      return { from = FROM[st.mode], axes = "xy", views = st.views, blend = st.blend, debug = st.tint or nil }
    end
    for n, p in ipairs(points(H)) do
      local x, z = p[1], p[2]
      if x * x + z * z > CLEAR * CLEAR then
        local r, u = (n * 2654435761 % 4294967296) / 4294967296, (n * 40503 % 65536) / 65536   -- (its own hashes: the same forest each time)
        local k, acc = KINDS[#KINDS], 0
        for _, kd in ipairs(KINDS) do acc = acc + kd[2] if r < acc then k = kd break end end
        trees = trees + 1
        w:spawn("/objects/view/field/" .. k[1] .. n, { transform3d = { x = x, z = z, ry = u * 6.283, s = k[3] + (k[4] - k[3]) * u },
          mesh = { k[1] .. ":" .. (n % 4 + 1), impostor = imp() } })
      end
    end
    for i = 0, 12 do                                    -- (the clearing: a ring of kgirls, one in the middle)
      local a, rr = i * 6.283 / 12, i == 12 and 0 or 9
      girls = girls + 1
      w:spawn("/objects/view/field/girl" .. i, { transform3d = { x = math.sin(a) * rr, z = math.cos(a) * rr, ry = a + 3.1416 },
        mesh = { "/assets/kgirl/kgirls01.fbx", impostor = imp() },   -- (animated: her pictures 8 frames of her clip a view)
        animator = { clip = i % 2 == 0 and "Walk" or "Idle", t = i * 0.37, loop = true } })
    end
    st.built, st.trees, st.girls = st.size, trees, girls
    w:node("/objects/view/ground").c.transform3d.s = 2.5 * H + 60   -- (the ground and the camera's reach: past the forest)
    w:node("/objects/view").c.camera3d.far = math.max(300, 3 * H)
  end
  return function(w, dt)
    local st = w:node("/data/state").c
    if st.built ~= st.size then build(w, st) end
    for i = 0, 12 do                                    -- (the kgirls: their clips played, near and far)
      local g = w:node("/objects/view/field/girl" .. i)
      if g and g.c.animator then g.c.animator.t = g.c.animator.t + dt end
    end
    st.counted = st.counted - dt
    if st.counted <= 0 then                             -- (how many are past their `from`: pictures; twice a second)
      st.counted = 0.5
      local eye, far, near = w:node("/objects/view").c.camera3d.eye, 0, 0
      for _, nd in ipairs(w:children("/objects/view/field")) do
        local im = type(nd.c.mesh) == "table" and nd.c.mesh.impostor
        local x = nd.c.transform3d
        if im and x then
          local dx, dy, dz = (x.x or 0) - eye[1], (x.y or 0) - eye[2], (x.z or 0) - eye[3]
          if dx * dx + dy * dy + dz * dz > im.from * im.from then far = far + 1 else near = near + 1 end
        end
      end
      st.far, st.near = far, near
    end
    w:node("/objects/title").c.text[1] = string.format("%d objs = %d impostors + %d meshes (+/-) mode %s (SPACE)  tint %s (T)  views %d (V)  blend %d (B)",
      (st.near + st.far), st.far, st.near, st.mode, st.tint and "on" or "off", st.views, st.blend)
    w:node("/objects/help").c.text[1] = (w.jobs or 0) > 0 and "baking the pictures... (meanwhile: the ones made before, or the meshes)"
      or "WASD, Q / E: fly   arrows or drag: look   I: invert Y   SHIFT: faster   R: start"   -- (w.jobs: work off the main thread)
  end
end) })

w:spawn("/systems/flycam", { system = ecs.system(function()   -- a fly camera: WASD, Q / E, the arrows or a drag
  return function(w, dt)
    local st, h = w:node("/data/state").c, w:node("/data/input").c.held
    local c, m = st.cam, w.mouse
    local turn = 1.8 * dt
    if h.left then c.yaw = c.yaw - turn end
    if h.right then c.yaw = c.yaw + turn end
    local iy = st.invert and -1 or 1                    -- (inverted: up looks down)
    if h.up then c.pitch = c.pitch + turn * iy end
    if h.down then c.pitch = c.pitch - turn * iy end
    if m and m.left then                                -- (a drag: the view follows the mouse; the game's y grows downwards)
      if st.mx then c.yaw, c.pitch = c.yaw + (m.x - st.mx) * 0.006, c.pitch - (m.y - st.my) * 0.006 * iy end
      st.mx, st.my = m.x, m.y
    else
      st.mx, st.my = nil, nil
    end
    c.pitch = math.max(-1.5, math.min(1.5, c.pitch))
    local cp = math.cos(c.pitch)
    local fx, fy, fz = math.sin(c.yaw) * cp, math.sin(c.pitch), -math.cos(c.yaw) * cp   -- (ahead; yaw 0 looks down -z)
    local rx, rz = math.cos(c.yaw), math.sin(c.yaw)                                   -- (its right, level)
    local v = ((h["left shift"] or h["right shift"]) and 60 or 12) * dt
    local f = (h.w and 1 or 0) - (h.s and 1 or 0)
    local s = (h.d and 1 or 0) - (h.a and 1 or 0)
    local u = (h.e and 1 or 0) - (h.q and 1 or 0)
    c.x, c.y, c.z = c.x + (fx * f + rx * s) * v, c.y + (fy * f + u) * v, c.z + (fz * f + rz * s) * v
    c.y = math.max(0.5, c.y)
    local cam = w:node("/objects/view").c.camera3d
    cam.eye = { c.x, c.y, c.z }
    cam.at = { c.x + fx, c.y + fy, c.z + fz }
  end
end) })
w:spawn("/systems", { order = { "input", "forest", "flycam" } })
return w
