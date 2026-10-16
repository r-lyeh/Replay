-- net_big.lua - a big scope over the pretend network: 5000 nodes, 50 of them moving (runtime/tests/run.lua "big
-- scopes": in replay, `--headless --type "dofile('runtime/tests/net_big.lua')@1"`, so the host's typed components
-- and versions are there; plain Lua runs it too). The owner's sends and the other's applies, timed; the bytes; at
-- the end both worlds the same.
local here = debug.getinfo(1, "S").source:match("^@(.*[/\\])") or ""
package.path = here .. "../?.lua;" .. here .. "?.lua;" .. package.path
local ecs = require("ecs")
local net = require("net")
local N, MOVING, STEPS = tonumber(NET_BIG_N) or 5000, tonumber(NET_BIG_MOVING) or 50, tonumber(NET_BIG_STEPS) or 60
local clock = os.clock
local sim = net.sim{ latency = 0.05, jitter = 0.01, loss = 0.02, seed = 3 }
local A, B = ecs.world(), ecs.world()
for i = 1, N do
  A:spawn("/objects/field/n" .. i, { transform3d = { x = i, y = 0, z = 0 }, mesh = { "pine:1", color = { 10, 20, 30 } }, tag = "tree" })
end
local ra = net.replica(A, sim:endpoint("a"))
local rb = net.replica(B, sim:endpoint("b"), { accept = function() return true end })
ra:own("/objects/field/**")
ra:connect("b"); rb:connect("a")
local ta, tb, b10 = 0, 0, 0
local dt = 1 / 20
for step = 1, STEPS do
  for k = 1, MOVING do
    local t = A:node("/objects/field/n" .. ((step * 37 + k * 101) % N + 1)).c.transform3d
    t.x = t.x + 0.5; t.z = t.z + 0.25
  end
  if step == 10 then b10 = sim.stats.bytes end
  if step == 20 then A:spawn("/objects/field/extra", { transform3d = { x = 1 } }) end
  if step == 30 then A:remove("/objects/field/n7") end
  local t0 = clock(); ra:update(dt); ta = ta + clock() - t0
  t0 = clock(); rb:update(dt); tb = tb + clock() - t0
  sim:advance(dt)
end
for _ = 1, 20 do ra:update(dt); rb:update(dt); sim:advance(dt) end   -- (settled)
local _, sa = A:save("/objects/field/**")
local _, sb = B:save("/objects/field/**")
local same = sa == sb
local steady = (sim.stats.bytes - b10) / (STEPS + 20 - 10)
print(string.format("net big: %d nodes, %d moving: owner %.2f ms a send, other %.2f ms an update, the first state %d bytes, then %.0f a send, same: %s",
  N, MOVING, ta / STEPS * 1000, tb / STEPS * 1000, b10, steady, tostring(same)))
assert(same, "both worlds the same")
