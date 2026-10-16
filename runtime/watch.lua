-- watch.lua - admin nodes watching a session (docs/NETWORK.md §10, the first step): the host's world hash every few
-- ticks, signed; a watcher that runs the same game with the same commands checks it against its own. Plain Lua: ecs
-- (w:state_hash), ed25519 (runtime/ed25519.lua: the peer keys).
--
--   local watch = require "watch"
--   local m = watch.hash_msg(w, session, tick, seed)   -- the host: { t = "watch_hash", session, tick, hash, by, sig }
--   local ok, why = watch.check(m, w2 [, admins])        -- a watcher: its signature holds, and w2's hash is the same
--   watch.diff(map1, map2) -> { paths }                  -- which nodes differ (w:state_hash("/**", true)'s maps)
--
-- Watching a session over the network (the second step): the host keeps the world's journal (ecs.lua w:journal:
-- keys, states and commands put, events that came, ticks) and streams it to its watchers with a hash every EVERY
-- ticks; a watcher loads the world as it was when it joined, runs the same entries, and checks the hashes. It sends
-- nothing into the game: only acks, and a signed report when a hash differs (the nodes that differ, when the host
-- answers which: `watch_nodes`).
--   local h = watch.host(w, endpoint, session [, { seed = host key seed, every = 30, roster = players' keys, admins }])
--                                                      -- h:add(id), h:update(); a `watch_join` from an admin: h:join
--   local a = watch.admin(endpoint, host_id [, { seed = admin key seed, by = host's public key }])   -- a:update()
--   a.world, a.tick, a.agreed (hashes that held), a.reports ({ t = "watch_report", ... })
-- Not yet: w:job results (their tick isn't the same on both sides), a load / seek on the host (the stream starts over).
local E = require("ed25519")
local ecs = require("ecs")
local W = {}
W.EVERY = 30                                       -- (ticks between two hashes: half a second at 60)

function W.text(m) return string.format("replay watch %s %d %d", tostring(m.session), m.tick, m.hash) end
function W.hash_msg(w, session, tick, seed)
  local m = { t = "watch_hash", session = session, tick = tick, hash = (w:state_hash("/**")) }
  if seed then
    m.by = E.hex((E.keypair(seed)))
    m.sig = E.hex(E.sign(seed, W.text(m)))
  end
  return m
end
-- -> true | false, why. by: the host's public key (hex) it must be signed by (nil: any, or unsigned)
function W.check(m, w, by)
  if type(m) ~= "table" or m.t ~= "watch_hash" or type(m.tick) ~= "number" or type(m.hash) ~= "number" then return false, "not a hash message" end
  if by or m.sig then
    if type(m.by) ~= "string" or type(m.sig) ~= "string" or #m.by ~= 64 or #m.sig ~= 128 then return false, "unsigned" end
    if by and m.by ~= by then return false, "signed by someone else" end
    local ok, good = pcall(E.verify, E.unhex(m.by), W.text(m), E.unhex(m.sig))
    if not (ok and good) then return false, "its signature doesn't hold" end
  end
  local h = w:state_hash("/**")
  if h ~= m.hash then return false, string.format("tick %d: the host's world %d, ours %d", m.tick, m.hash, h) end
  return true
end
-- finding sessions to watch (the third step: the introducer's queues, runtime/queues.lua, nat.lua's client:ask):
--   watch.offer(room, version, roster, seed) -> the host's { op = "watch_offer", ... } for the introducer
--   watch.join_msg(room, seed) -> an admin's { t = "watch_join", room, by, sig }, sent to the host
--   h:join(from, m, admins) -> true | false, why: an admin, not one of the session's players: watching from now
function W.offer(room, version, roster, seed)
  local Qm = require("queues")
  local o = { op = "watch_offer", room = room, version = version, roster = roster, by = E.hex((E.keypair(seed))) }
  o.sig = E.hex(E.sign(seed, Qm.offer_text(o)))
  return o
end
function W.join_text(room, by) return "replay watch join " .. tostring(room) .. " " .. tostring(by) end
function W.join_msg(room, seed)
  local by = E.hex((E.keypair(seed)))
  return { t = "watch_join", room = room, by = by, sig = E.hex(E.sign(seed, W.join_text(room, by))) }
end
-- a watcher's report: its signature holds -> true (players check this before they show it: the next step)
function W.check_report(r)
  if type(r) ~= "table" or type(r.by) ~= "string" or type(r.sig) ~= "string" or #r.by ~= 64 or #r.sig ~= 128 then return false end
  local text = string.format("replay watch report %s %d %d %d", tostring(r.session), r.tick, r.theirs, r.ours)
  local ok, good = pcall(E.verify, E.unhex(r.by), text, E.unhex(r.sig))
  return ok and good and true or false
end
function W.diff(a, b)
  local out = {}
  for p, h in pairs(a) do if b[p] ~= h then out[#out + 1] = p end end
  for p in pairs(b) do if a[p] == nil then out[#out + 1] = p end end
  table.sort(out)
  return out
end

local function mp() return require("net").mp end
-- the host's side: its world journaled, the stream kept till each watcher acknowledged it (resent: a lossy link)
local Host = {}
Host.__index = Host
function W.host(w, ep, session, opts)
  opts = opts or {}
  local h = setmetatable({ w = w, ep = ep, session = session, seed = opts.seed, every = opts.every or W.EVERY,
                           roster = opts.roster, admins = opts.admins,   -- (players' keys: never its admins; who may watch)
                           send = opts.send,       -- (send(to, message): another channel than ep's: players.lua's control)
                           log = {}, n = 0, tick = 0, pending = {}, watchers = {}, now = 0 }, Host)
  return h                                         -- (its world journaled from its first watcher on)
end
function Host:_push(m) self.n = self.n + 1; m.n = self.n; self.log[self.n] = m end
local function players_key(p) if type(p) ~= "table" then return "" end local t = {} for k in pairs(p) do t[#t + 1] = tostring(k) end table.sort(t) return table.concat(t, ",") end
function Host:_entry(e)
  if e[1] == "tick" then
    self.tick = (self.w.frame or 0)                 -- (ticks by the world's frame: the same number on both sides)
    local pk = players_key(self.w.players)          -- (who's in: the game asks, w.players; not in its save)
    if pk ~= self.players_key then self.players_key = pk; self.pending[#self.pending + 1] = { "players", ecs.copy(self.w.players) } end
    self.tick = self.tick + 1; self:_push({ t = "watch_tick", tick = self.tick, inputs = self.pending, pattern = e[2], dt = e[3] }); self.pending = {}
  elseif e[1] == "ticked" then
    if self.tick % self.every == 0 then
      local m = W.hash_msg(self.w, self.session, self.tick, self.seed)
      self:_push(m)
    end
  else self.pending[#self.pending + 1] = ecs.copy(e) end
end
function Host:_out(to, m) if self.send then self.send(to, m) else self.ep:send(to, mp().pack(m)) end end
function Host:add(id)                             -- (a watcher from now on: the world as it is, then what follows)
  if not self.journaled then self.journaled = true; self.w:journal(function(e) self:_entry(e) end) end
  local ok, blob = self.w:save("/**")
  assert(ok, blob)
  self.watchers[id] = { acked = self.n, start = { t = "watch_start", session = self.session, blob = blob, n = self.n, tick = self.w.frame or 0,
                                                   frame = self.w.frame, time = self.w.time or 0, players = ecs.copy(self.w.players),
                                                   hash = (self.w:state_hash("/**")) } }
  self.players_key = players_key(self.w.players)
end
function Host:join(from, m, admins)
  local Qm = require("queues")
  if type(m) ~= "table" or m.t ~= "watch_join" then return false, "not a join" end
  if not Qm.has(admins, m.by) then return false, "not an admin" end
  if Qm.has(self.roster or {}, m.by) then return false, "one of this session's players: never its admin" end
  if not Qm.verify(m.by, W.join_text(m.room, m.by), m.sig) then return false, "its signature doesn't hold" end
  if not self.watchers[from] then self:add(from) end
  return true
end
function Host:on_message(from, m)                 -- (one that came: watchers' acks, joins, reports, questions)
  local ok = type(m) == "table"
  local wt = self.watchers[from]
  do
    if ok and type(m) == "table" and wt then
      if m.t == "watch_ack" and type(m.n) == "number" then
        if m.s and m.n >= wt.start.n then wt.started = true end
        if m.n > wt.acked then wt.acked = m.n end
      elseif m.t == "watch_nodes" and type(m.tick) == "number" then   -- (which nodes: their hashes, now)
        local _, map = self.w:state_hash("/**", true)
        self:_out(from, { t = "watch_nodes", tick = self.tick, nodes = map })
      elseif m.t == "watch_report" then self.reports = self.reports or {}; self.reports[#self.reports + 1] = m end
    elseif ok and type(m) == "table" and m.t == "watch_join" then   -- (a stranger asking to watch: an admin, not a player)
      local good, why = self:join(from, m, self.admins or {})
      self:_out(from, { t = "watch_joined", ok = good, why = why })
      if self.on_join then self.on_join(from, m.by, good, why) end
    end
  end
end
function Host:update(dt)
  self.now = self.now + (dt or 0)
  while self.ep and not self.send do
    local from, bytes = self.ep:recv()
    if not from then break end
    local ok, m = pcall(mp().unpack, bytes)
    if ok then self:on_message(from, m) end
  end
  local low = self.n
  for id, wt in pairs(self.watchers) do
    if not wt.started then self:_out(id, wt.start) end
    for k = wt.acked + 1, math.min(self.n, wt.acked + 64) do self:_out(id, self.log[k]) end
    if wt.acked < low then low = wt.acked end
  end
  for k = low, 1, -1 do if not self.log[k] then break end; self.log[k] = nil end   -- (acknowledged by all)
end

-- a watcher: the session run again, in order; nothing sent into it
local Admin = {}
Admin.__index = Admin
function W.admin(ep, host_id, opts)
  opts = opts or {}
  return setmetatable({ ep = ep, host = host_id, seed = opts.seed, by = opts.by, got = 0, buf = {}, tick = 0, send = opts.send,
                        agreed = 0, reports = {} }, Admin)
end
function Admin:_out(m) if self.send then self.send(self.host, m) else self.ep:send(self.host, mp().pack(m)) end end
function Admin:_report(m, why)
  local r = { t = "watch_report", session = m.session, tick = m.tick, theirs = m.hash, ours = (self.world:state_hash("/**")), why = why }
  if self.seed then
    r.by = E.hex((E.keypair(self.seed)))
    r.sig = E.hex(E.sign(self.seed, string.format("replay watch report %s %d %d %d", tostring(r.session), r.tick, r.theirs, r.ours)))
  end
  self.reports[#self.reports + 1] = r
  self:_out({ t = "watch_nodes", tick = m.tick })
  self:_out(r)
end
function Admin:_apply(m)
  if m.t == "watch_start" then
    local w = ecs.world()
    assert(w:load(m.blob, "/"))
    w.frame, w.time, w.players = m.frame or 0, m.time or 0, m.players
    self.world, self.got, self.buf, self.tick = w, m.n, {}, m.tick or 0
    if w:state_hash("/**") ~= m.hash then self.start_differs = true end
  elseif m.t == "watch_tick" and self.world then
    local w = self.world
    for _, e in ipairs(m.inputs or {}) do
      if e[1] == "key" then w:key(e[2], e[3], e[4])
      elseif e[1] == "put" then w:put(e[2], e[3])
      elseif e[1] == "deliver" then w:deliver(e[2], e[3], e[4])
      elseif e[1] == "players" then w.players = e[2] end
    end
    w:tick(m.pattern, m.dt)
    self.tick = m.tick
  elseif m.t == "watch_hash" and self.world then
    local ok, why = W.check(m, self.world, self.by)
    if ok then self.agreed = self.agreed + 1 else self:_report(m, why) end
  end
end
function Admin:join(room)                         -- (a session found in the introducer's list: asked to watch it)
  assert(self.seed, "watch.admin: a key (seed) to join with")
  self:_out(W.join_msg(room, self.seed))
end
function Admin:on_message(from, m)
  do
    if type(m) == "table" and from == self.host then
      if m.t == "watch_joined" then self.joined, self.join_why = m.ok, m.why
      elseif m.t == "watch_nodes" and type(m.nodes) == "table" and self.world then   -- (the host's nodes: which differ)
        local _, ours = self.world:state_hash("/**", true)
        local r = self.reports[#self.reports]
        if r and not r.nodes then r.nodes = W.diff(m.nodes, ours) end
      elseif m.t == "watch_start" and type(m.n) == "number" then
        if not self.world or m.n > self.got then self:_apply(m) end
      elseif type(m.n) == "number" and m.n > self.got and self.world then self.buf[m.n] = m end
    end
  end
end
function Admin:update()
  while self.ep and not self.send do
    local from, bytes = self.ep:recv()
    if not from then break end
    local ok, m = pcall(mp().unpack, bytes)
    if ok then self:on_message(from, m) end
  end
  while self.buf[self.got + 1] do
    local m = self.buf[self.got + 1]
    self.buf[self.got + 1], self.got = nil, self.got + 1
    self:_apply(m)
  end
  self:_out({ t = "watch_ack", n = self.got, s = self.world ~= nil })
end
return W
