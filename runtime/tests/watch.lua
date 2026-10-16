-- watch.lua (test) - the world's hash (w:state_hash) and watch.lua's signed hash messages: two copies of
-- games/pong.lua given the same keys tick to the same hashes; one written behind the other's back doesn't, and
-- watch.diff names the node. Run: luajit watch.lua (or lua5.4)
local here = (arg and arg[0] or ""):match("^(.*[/\\])") or ""
package.path = here .. "../?.lua;" .. here .. "?.lua;" .. package.path
local ecs = require("ecs")
local watch = require("watch")
local fails = 0
local function check(ok, what) print((ok and "ok   " or "FAIL ") .. what) if not ok then fails = fails + 1 end end

-- the hash: the same world, the same number; any change, another; back again, the first
local w = ecs.world()
w:spawn("/objects/a", { pos = { x = 1, y = 2 }, name = "a" })
w:spawn("/objects/b", { pos = { x = 3 } })
local h1 = w:state_hash()
check(h1 == w:state_hash(), "a hash: the same twice")
w:node("/objects/a").c.pos.x = 5
local h2 = w:state_hash()
check(h2 ~= h1, "a hash: a field changed, another")
w:node("/objects/a").c.pos.x = 1
check(w:state_hash() == h1, "a hash: changed back, the first")
local w2 = ecs.world()
w2:spawn("/objects/b", { pos = { x = 3 } })
w2:spawn("/objects/a", { name = "a", pos = { y = 2, x = 1 } })
check(w2:state_hash() == h1, "a hash: the same world made in another order")
check(ecs.text_hash("abc") == ((97 * 31 + 98) * 31 + 99), "text_hash: h * 31 + byte")

-- two copies of pong, the same keys, the same dt: the same hashes every 30 ticks, signed by the host
local host = dofile(here .. "../../games/pong.lua")
local ok, blob = host:save("/**")
local copy = ecs.world()
assert(copy:load(assert(ok and blob), "/"))
host.players, copy.players = { true, true }, { true, true }
local seed = string.rep("k", 32)
local by = require("ed25519").hex((require("ed25519").keypair(seed)))
local keys = { [20] = { "w", true, 1 }, [80] = { "w", false, 1 }, [100] = { "up", true, 2 }, [170] = { "up", false, 2 } }
local agree, signed = 0, 0
for tick = 1, 240 do
  local k = keys[tick]
  if k then host:key(k[1], k[2], k[3]); copy:key(k[1], k[2], k[3]) end
  host:tick("/**", 1 / 60); copy:tick("/**", 1 / 60)
  if tick % watch.EVERY == 0 then
    local m = watch.hash_msg(host, "pong-1", tick, tick == 60 and seed or nil)   -- (one signed: signing is slow in plain Lua)
    local good, why = watch.check(m, copy, m.sig and by or nil)
    if good then agree = agree + 1 else print("  " .. why) end
    if m.sig then signed = signed + 1 end
  end
end
check(agree == 240 / watch.EVERY and signed == 1, "pong twice: the same hashes, " .. agree .. " of " .. 240 / watch.EVERY)
local m = watch.hash_msg(host, "pong-1", 240, seed)
m.hash = m.hash + 1
check(not watch.check(m, host, by), "a hash changed after it was signed: refused")

-- one copy written behind the other's back: found, and named
local ball = nil
for _, n in ipairs(copy:select("/**")) do if n.c.ball or n.name == "ball" then ball = n break end end
ball = ball or copy:select("/objects/*")[1]
local t = ball.c.transform or ball.c.pos
t.x = (t.x or 0) + 1
local _, ma = host:state_hash("/**", true)
local _, mb = copy:state_hash("/**", true)
local good = watch.check(watch.hash_msg(host, "pong-1", 241), copy)
local d = watch.diff(ma, mb)
check(not good and #d == 1 and d[1] == ball.path, "a node written on one side: the hashes differ, " .. table.concat(d, " "))
-- over the network: the host streams its journal, an admin joining late runs it and checks each hash (lossy link);
-- then the host writes its world behind the journal's back (a host cheating): reported, the node named
do
  local net = require("net")
  local game = dofile(here .. "../../games/pong.lua")
  game.players = { true, true }
  local sim = net.sim{ latency = 0.04, jitter = 0.01, loss = 0.1, dup = 0.05, seed = 11 }
  local h = watch.host(game, sim:endpoint("host"), "pong-2", { seed = seed })
  local admin = watch.admin(sim:endpoint("admin"), "host", { by = by, seed = string.rep("a", 32) })
  local dt = 1 / 60
  for tick = 1, 330 do
    local k = keys[tick]
    if k then game:key(k[1], k[2], k[3]) end
    if tick == 45 then h:add("admin") end           -- (joins late: the world as it is then)
    if tick == 300 then                              -- (behind the journal's back)
      local b = game:node(ball.path)
      local t2 = b.c.transform or b.c.pos
      t2.y = (t2.y or 0) + 7
    end
    game:tick("/**", dt)
    h:update(dt); admin:update(); sim:advance(dt)
  end
  for _ = 1, 30 do h:update(dt); admin:update(); sim:advance(dt) end
  check(admin.world and not admin.start_differs and admin.tick == 330, "watching: the session run again to its last tick, " .. tostring(admin.tick))
  check(admin.agreed >= 8, "watching: the host's signed hashes held while it played fair, " .. admin.agreed)
  local r = admin.reports[1]
  check(#admin.reports >= 1 and r.tick == 300 and r.sig and r.nodes and r.nodes[1] == ball.path, "watching: a write behind its back reported, " .. (r and r.nodes and table.concat(r.nodes, " ") or "?"))
  check(h.reports and h.reports[1] and h.reports[1].tick == r.tick, "watching: the host got the report")
  check(watch.check_report(r) and not watch.check_report({ by = r.by, sig = r.sig, session = r.session, tick = r.tick, theirs = r.theirs, ours = r.ours + 1 }), "watching: its report's signature holds, a changed one doesn't")
end
-- a real session: pong's host and player 2 over the pretend network, the host watched (its player's commands come
-- through the network: put in its world, journaled, run again by the watcher)
do
  local net = require("net")
  local hostw = dofile(here .. "../../games/pong.lua")
  local okb, b = hostw:save("/**")
  local client = ecs.world()
  assert(client:load(assert(okb and b), "/"))
  local sim = net.sim{ latency = 0.05, jitter = 0.02, loss = 0.1, dup = 0.05, seed = 5 }
  local p1 = net.peer(hostw, sim:endpoint("p1"), 1)
  local p2 = net.peer(client, sim:endpoint("p2"), 2)
  p1:connect("p2"); p2:connect("p1")
  hostw.players, client.players = { true, true }, { true, true }
  local h = watch.host(hostw, sim:endpoint("host"), "pong-3")
  local admin = watch.admin(sim:endpoint("admin"), "host")
  h:add("admin")
  local dt = 1 / 60
  for tick = 1, 300 do
    if tick == 40 then client:key("w", true, 2) end
    if tick == 120 then client:key("w", false, 2); client:key("s", true, 2) end
    if tick == 200 then client:key("s", false, 2); hostw:key("w", true, 1) end
    sim:advance(dt)
    hostw:tick("/**", dt); client:tick("/**", dt)
    p1:update(dt); p2:update(dt)
    h:update(dt); admin:update()
  end
  for _ = 1, 30 do sim:advance(dt); h:update(dt); admin:update() end
  check(admin.agreed == 300 / watch.EVERY and #admin.reports == 0, "a session with player 2's commands over the network: every hash held, " .. admin.agreed .. ", " .. #admin.reports .. " reports")
end
print(fails == 0 and "watch: all ok" or ("watch: " .. fails .. " failed"))
if fails > 0 then os.exit(1) end
