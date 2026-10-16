-- kgirls3d.lua - an animated FBX character, played: FWK v1's controller
-- about: 3D demo: an FBX character you play (FWK v1's controller: run, jump, punch, kick), its trailing camera, shadows
--
-- games/common/kgirl/kgirls01.fbx: one take of 507 frames ("Take 001"), cut into clips by the animlist.txt
-- beside it (docs/3D.md). Here the take is played by its frames, as FWK does: the animator's t is frame / 30.
--
-- The controller is FWK v1's, number by number (r-lyeh/FWK, demos/99-controller.c, its "modern" one, Mario 3D's):
--   - her pivot: the file is z-up, its forward -y; FWK turns it itself (girl_r's -90, forward (0,-1,0) through it).
--     The importer makes it y-up, so her forward is +z: what she runs, punches and kicks to (rules.pivot_yaw: 0).
--     (Her idle is a fighter's stance: turned aside, as in FWK.)
--   - units: FWK's girl is drawn twice her size; its numbers are kept and scaled by rules.unit (0.5 m a unit):
--     12 units/s running, a 6 units jump over 1.5 s (eased out: expo up, circ back down), a 2 units punch dash.
--   - the stick (arrows / WASD / IJKL) is read against the camera (up: away from it); the way she goes is smoothed
--     (kept 79% a frame pushing up, 63% otherwise, 100% while punching: she slides on), so she glides to a stop;
--     she faces the way she goes.
--   - the frames: idle 0..59, run 65..85, punch 90..101 (X again late in it: back to 95, a combo), jump 184..202
--     (X near its top: the kick, 203..220 looped). No fades: FWK has none.
--   - the camera: 10 units above her and 10 away from that point, 1% of the way there a frame (at 60 fps):
--     it lags, then catches up; it looks at her feet. Q / E turn it round her.
--
-- The model: "kgirls01" by nanofactory, CC BY-NC-ND 4.0
-- (https://sketchfab.com/3d-models/kgirls01-d2f946f58a8040ae993cda70c97b302c).
-- Not for commercial games, and not to be changed: kgirls01.license beside it.

local ecs = require("ecs")
local w = ecs.world()

w:spawn("/config", { window = { w = 640, h = 400, title = "kgirls3d" } })
w:spawn("/data/rules", {                             -- (FWK's numbers, in its units)
  unit = 0.5,                                        -- meters a FWK unit (its girl: drawn at scale 2)
  pivot_yaw = 170,                                    -- (her forward, once y-up: +z; a model facing elsewhere: its turn)
  fps = 30,                                          -- the take's frames a second
  speed = 12,                                        -- units/s (0.2 a frame at 30, twice)
  jump_time = 1.5, jump_height = 6,                  -- s, units
  punch_time = 0.5, punch_dash = 2,                  -- s, units
  keep = { up = 0.7875, other = 0.628, punching = 1 },        -- the way she goes: kept a frame (at 60 fps)
  cam = { up = 10, away = 10, follow = 0.01 },       -- units; the share of the way a frame (at 60 fps)
})
w:spawn("/data/state", {
  x = 0, y = 0, z = 0, ry = 0,                       -- where she is (m), where she faces (heading: 0 faces +z)
  dx = 0, dz = 0,                                    -- the way she goes (smoothed)
  frame = 0,                                         -- the take's frame
  jump = -1, punch = -1,                             -- seconds into a jump / a punch (-1: none)
  ox = 0, oz = 0,                                    -- (where a punch started)
  cam = { x = 0, y = 5, z = 5 },                     -- the camera (m)
})
w:spawn("/data/input", { held = {}, pressed = {} })
w:spawn("/objects/view", {
  transform = { x = 0, y = -4 },
  camera3d = { w = 640, h = 348, fov = 50, eye = { 0, 5, 5 }, at = { 0, 0, 0 },
               clear = { 40, 44, 60 }, ambient = { 96, 96, 112 },
               sun = { dir = { -0.4, -1, -0.5 }, color = { 255, 244, 228 } }, shadows = true },
})
w:spawn("/objects/view/floor", { transform3d = { s = 80 }, mesh = { "plane", color = { 110, 120, 140 } } })
for i = 1, 18 do                                     -- (crates about: to see her run)
  local a, r = i * 2.4, 5 + (i * 7) % 24
  w:spawn("/objects/view/crate" .. i, { transform3d = { x = math.cos(a) * r, y = 0.35, z = math.sin(a) * r, ry = i, s = 0.7 },
                                       mesh = { "cube", color = { 170 + i * 5 % 60, 130, 90 } } })
end
w:spawn("/objects/view/girl", { transform3d = {}, mesh = { "/assets/kgirl/kgirls01.fbx" }, animator = { clip = "Take 001", t = 0, loop = false } })
w:spawn("/objects/title", { transform = { x = 0, y = 186 }, text = { "", font = "sans", size = 16, align = "center" }, color = { 230, 230, 240 } })
w:spawn("/objects/tag", { transform = { x = 0, y = 0 }, layer = "hud", text = { "kgirl", font = "sans", size = 14, align = "center" }, color = { 255, 230, 140 } })   -- (the hud layer: over the 3D picture)
w:spawn("/objects/credit", { transform = { x = 0, y = -190 }, text = { "kgirls01 by nanofactory (CC BY-NC-ND 4.0)", font = "sans", size = 12, align = "center" }, color = { 170, 170, 190 } })

w:spawn("/systems/input", { system = ecs.system(function()
  return {
    on_key = function(w, key, down)
      local inp = w:node("/data/input").c
      if down and not inp.held[key] then inp.pressed[key] = true end   -- (pressed this tick: jump, punch)
      inp.held[key] = down or nil
    end,
  }
end) })

-- the controller (FWK v1's modern one): jump, punch, the stick against the camera, the frames
w:spawn("/systems/control", { system = ecs.system(function()
  local atan2 = math.atan2 or math.atan
  local function ease_out_expo(t) return t >= 1 and 1 or 1 - 2 ^ (-10 * t) end
  local function ease_out_circ(t) return math.sqrt(math.max(0, 1 - (t - 1) * (t - 1))) end
  local function ping_pong(t)                        -- (FWK's ease_ping_pong: expo up, circ back down)
    if t < 0.5 then return ease_out_expo(t * 2) end
    return ease_out_circ(1 - (t - 0.5) * 2)
  end
  local function per_frame(k, dt) return k ^ (dt * 60) end   -- (FWK's per frame numbers, at 60 fps: any frame rate)
  return function(w, dt)
    local R, st = w:node("/data/rules").c, w:node("/data/state").c
    local U = R.unit
    local inp = w:node("/data/input").c
    local h, p = inp.held, inp.pressed
    local ax = ((h.right or h.d or h.l or h["pad right"]) and 1 or 0) - ((h.left or h.a or h.j or h["pad left"]) and 1 or 0)
    local ay = ((h.up or h.w or h.i or h["pad up"]) and 1 or 0) - ((h.down or h.s or h.k or h["pad down"]) and 1 or 0)
    local jump_down = p.z or p.space or p["pad a"]
    local fire_down = p.x or p["pad b"] or p["pad x"] or p["pad y"]
    inp.pressed = {}
    st.frame = st.frame + dt * R.fps
    if st.frame >= 507 then st.frame = st.frame % 507 end   -- (the take's end: from its start)
    -- jump: 1.5 s, 6 units up and back down
    if jump_down and st.jump < 0 then st.jump = 0 end
    local jump_delta = 1
    if st.jump >= 0 then
      st.jump = st.jump + dt
      jump_delta = math.min(1, st.jump / R.jump_time)
      if jump_delta >= 1 then st.jump = -1 end
    end
    st.y = ping_pong(jump_delta) * R.jump_height * U
    -- punch: on the ground; half a second, a 2 units dash the way she faces
    local punch_delta = 1
    if jump_delta >= 1 then
      if fire_down and st.punch < 0 then st.punch, st.ox, st.oz = 0, st.x, st.z end
      if st.punch >= 0 then
        st.punch = st.punch + dt
        punch_delta = math.min(1, st.punch / R.punch_time)
        if punch_delta >= 1 then st.punch = -1
        else
          local x = ease_out_expo(punch_delta)
          local k = 1 - per_frame(1 - x, dt)         -- (FWK: mix(where she is, the dash's end, x) a frame)
          local gx, gz = st.ox + math.sin(st.ry) * x * R.punch_dash * U, st.oz + math.cos(st.ry) * x * R.punch_dash * U
          st.x, st.z = st.x + (gx - st.x) * k, st.z + (gz - st.z) * k
        end
      end
    end
    -- locomotion: the stick against the camera (up: away from it), the way she goes smoothed
    local running = ax ~= 0 or ay ~= 0
    local keep = ay > 0 and R.keep.up or R.keep.other
    if punch_delta < 1 then keep = R.keep.punching end
    local c = st.cam
    local fx, fz = st.x - c.x, st.z - c.z            -- (forward: from the camera to her, on the ground)
    local fl = math.sqrt(fx * fx + fz * fz)
    if fl < 1e-4 then fx, fz, fl = 0, -1, 1 end
    fx, fz = fx / fl, fz / fl
    local rx, rz = -fz, fx                           -- (right: forward x up)
    local tx, tz = fx * ay + rx * ax, fz * ay + rz * ax
    local tl = math.sqrt(tx * tx + tz * tz)
    if tl > 1e-6 then tx, tz = tx / tl, tz / tl end
    local kk = per_frame(keep, dt)
    st.dx, st.dz = tx + (st.dx - tx) * kk, tz + (st.dz - tz) * kk
    st.x = st.x + st.dx * R.speed * U * dt
    st.z = st.z + st.dz * R.speed * U * dt
    if st.dx * st.dx + st.dz * st.dz > 1e-8 then st.ry = atan2(st.dx, st.dz) end   -- (she faces the way she goes)
    -- the frames (FWK's): jump / kick, punch, run, idle
    local f = st.frame
    if jump_delta < 1 then
      if f >= 203 then f = f > 220 and 203 + f - 220 or f else f = math.max(184, math.min(202, f)) end
      if f > 202 - 4 and f < 208 and fire_down then f = 203 end
    elseif punch_delta < 1 then
      f = math.max(90, math.min(101, f))
      if f > 101 - 6 and fire_down then f = 101 - 6 end
    elseif running then
      if f < 65 or f > 85 then f = 65 end
    else
      if f > 59 then f = 0 end
    end
    st.frame = f
    local g = w:node("/objects/view/girl").c
    g.transform3d.x, g.transform3d.y, g.transform3d.z, g.transform3d.ry = st.x, st.y, st.z, st.ry + R.pivot_yaw
    g.animator.clip, g.animator.t, g.animator.loop, g.animator.blend = "Take 001", f / R.fps, false, nil
  end
end) })

-- the camera (FWK's): 10 units above her, 10 away from that point, 1% of the way a frame; it looks at her feet
w:spawn("/systems/camera", { system = ecs.system(function()
  return function(w, dt)
    local R, st = w:node("/data/rules").c, w:node("/data/state").c
    local h = w:node("/data/input").c.held
    local U, C, c = R.unit, R.cam, st.cam
    if h.q or h.e then                               -- (Q / E: turn it round her)
      local a = (h.q and -2 or 2) * dt
      local vx, vz = c.x - st.x, c.z - st.z
      c.x, c.z = st.x + vx * math.cos(a) - vz * math.sin(a), st.z + vx * math.sin(a) + vz * math.cos(a)
    end
    local px, py, pz = st.x, st.y + C.up * U, st.z   -- (the target: away from the point above her, towards the camera)
    local vx, vy, vz = c.x - px, c.y - py, c.z - pz
    local l = math.sqrt(vx * vx + vy * vy + vz * vz)
    if l < 1e-4 then vx, vy, vz, l = 0, 0, 1, 1 end
    local tx, ty, tz = px + vx / l * C.away * U, py + vy / l * C.away * U, pz + vz / l * C.away * U
    local k = 1 - (1 - C.follow) ^ (dt * 60)
    c.x, c.y, c.z = c.x + (tx - c.x) * k, c.y + (ty - c.y) * k, c.z + (tz - c.z) * k
    local cam = w:node("/objects/view").c.camera3d
    cam.eye = { c.x, c.y, c.z }
    cam.at = { st.x, 0, st.z }
    local tx2, ty2, _, vis = w:project3d("/objects/view", { st.x, 1.98 + st.y, st.z })   -- (her name tag: over her head)
    local tag = w:node("/objects/tag").c
    tag.transform.x, tag.transform.y, tag.hidden = tx2 or 0, (ty2 or 0) - 10, not vis
    w:node("/objects/title").c.text[1] = string.format("frame %d   arrows / WASD / IJKL: run, Z: jump, X: punch (kick in the air), Q / E: camera", math.floor(st.frame))
  end
end) })
w:spawn("/systems", { order = { "input", "control", "camera" } })
return w
