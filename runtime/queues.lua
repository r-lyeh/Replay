-- queues.lua - the introducer's queues for admin nodes (docs/NETWORK.md §10, the third step): proposals and their
-- reviews, and sessions offered to be watched. Plain Lua (review.lua's signed texts, ed25519); no sockets: the
-- introducer (nat.lua) hands it the messages of kind "q" and sends back what it answers.
--
--   local Q = require("queues").new({ admins = { pk hex... } | function() -> list, life = 30 })
--   local reply = Q:handle(m)   -- m.op: one of below; reply: { op = ..., ok = true | false, why }
--   Q:tick(dt)                  -- (offers not said again for `life` seconds go)
--
--   review_put   { p = a proposal (review.lua's), manifest = the game's (signed by its first author) }
--   review_list  { name = a game (nil: all) }                -> { items = { { id, name, from, to, author, note, accepts, rejects } } }
--   review_get   { id }                                      -> { p (its reviews in it), manifest }
--   review_sign  { id, review = { by, verdict, note, sig } } -- an admin, not one of its authors
--   watch_offer  { room, version, roster = { pk... }, by, sig }   -- a host: its session may be watched (again every few s)
--   watch_list   { pk }                                      -> { items = { { room, version, players } } }: the ones pk may watch
--   admin_grant  { g = { pk, on, sigs = { { by, sig } } } } -- an admin made (on) or unmade (on = false) by admins (review.lua)
--   admin_list   {}                                          -> { grants = { ... }, admins = { pk... } }: in order
local R = require("review")
local E = require("ed25519")
local M = {}
local Q = {}
Q.__index = Q

local function verify(pk, text, sig)
  if type(pk) ~= "string" or type(sig) ~= "string" or #pk ~= 64 or #sig ~= 128 or type(text) ~= "string" then return false end
  local ok, good = pcall(E.verify, E.unhex(pk), text, E.unhex(sig))
  return ok and good and true or false
end
local function has(list, x) for _, v in ipairs(type(list) == "table" and list or {}) do if v == x then return true end end return false end
M.verify, M.has = verify, has
function M.offer_text(o) return "replay watch offer " .. tostring(o.room) .. " " .. tostring(o.version) .. " " .. table.concat(o.roster, ",") end

function M.new(opts)
  opts = opts or {}
  return setmetatable({ admins = opts.admins or {}, life = opts.life or 30, t = 0, props = {}, order = {}, games = {}, offers = {},
                        stats = { puts = 0, signs = 0, refused = 0 } }, Q)
end
function Q:_base() return type(self.admins) == "function" and self.admins() or self.admins end
function Q:_admins() return R.admins_with(self.grants or {}, self:_base()) end
function Q:_no(why) self.stats.refused = self.stats.refused + 1; return { ok = false, why = why } end
function Q:tick(dt)
  self.t = self.t + (dt or 0)
  for room, o in pairs(self.offers) do if self.t - o.seen > self.life then self.offers[room] = nil end end
end
local function count(p)
  local a, r = 0, 0
  for _, v in ipairs(p.reviews or {}) do if v.verdict == "accept" then a = a + 1 elseif v.verdict == "reject" then r = r + 1 end end
  return a, r
end
function Q:handle(m)
  if type(m) ~= "table" or type(m.op) ~= "string" then return nil end
  local op = m.op
  if op == "review_put" then
    local p, man = m.p, m.manifest
    if type(p) ~= "table" or type(man) ~= "table" then return self:_no("no proposal, or no manifest") end
    if type(man.name) ~= "string" or type(man.authors) ~= "table" or not man.authors[1] or not verify(man.authors[1], R.authors_text(man), man.sig) then
      return self:_no("its manifest's signature doesn't hold")
    end
    local known = self.games[man.name]
    if known and known.authors[1] ~= man.authors[1] then return self:_no("another first author for " .. man.name) end
    if p.name ~= man.name or not has(man.authors, p.author) then return self:_no("not by one of " .. man.name .. "'s authors") end
    if type(p.from) ~= "string" or type(p.to) ~= "string" or not verify(p.author, R.propose_text(p), p.sig) then return self:_no("its signature doesn't hold") end
    self.games[man.name] = man
    local id = p.name .. "|" .. p.from .. "|" .. p.to
    if not self.props[id] then self.order[#self.order + 1] = id end
    local old = self.props[id]
    p.reviews = old and old.reviews or {}          -- (a proposal sent again keeps its reviews)
    self.props[id] = p
    self.stats.puts = self.stats.puts + 1
    return { ok = true, id = id }
  elseif op == "review_list" then
    local items = {}
    for _, id in ipairs(self.order) do
      local p = self.props[id]
      if p and (not m.name or p.name == m.name) then
        local a, r = count(p)
        items[#items + 1] = { id = id, name = p.name, from = p.from, to = p.to, author = p.author, note = p.note, accepts = a, rejects = r }
      end
    end
    return { ok = true, items = items }
  elseif op == "review_get" then
    local p = self.props[m.id or ""]
    if not p then return self:_no("no proposal " .. tostring(m.id)) end
    return { ok = true, p = p, manifest = self.games[p.name] }
  elseif op == "review_sign" then
    local p, v = self.props[m.id or ""], m.review
    if not p then return self:_no("no proposal " .. tostring(m.id)) end
    if type(v) ~= "table" or (v.verdict ~= "accept" and v.verdict ~= "reject") then return self:_no("no verdict") end
    if not has(self:_admins(), v.by) then return self:_no("not an admin") end
    if has(self.games[p.name].authors, v.by) then return self:_no("an author reviews someone else's game, not their own") end
    if not verify(v.by, R.review_text(p, v.verdict, v.note), v.sig) then return self:_no("its signature doesn't hold") end
    local keep = {}
    for _, r in ipairs(p.reviews) do if r.by ~= v.by then keep[#keep + 1] = r end end   -- (an admin's latest verdict)
    keep[#keep + 1] = { by = v.by, verdict = v.verdict, note = v.note, sig = v.sig }
    p.reviews = keep
    self.stats.signs = self.stats.signs + 1
    return { ok = true, id = m.id }
  elseif op == "admin_grant" then                 -- (signatures gathered here: each admin sends its own, the grant
    local g = m.g                                  -- holds once there are enough)
    if type(g) ~= "table" or type(g.pk) ~= "string" or type(g.sigs) ~= "table" then return self:_no("not a grant") end
    local on = g.on ~= false
    self.pending = self.pending or {}
    local pk = g.pk .. (on and "+" or "-")
    local p = self.pending[pk] or { pk = g.pk, on = on, sigs = {} }
    local admins = self:_admins()
    local text = R.grant_text(g.pk, on)
    for _, sg in ipairs(g.sigs) do                 -- (only admins' signatures that hold are kept)
      if type(sg) == "table" and has(admins, sg.by) and verify(sg.by, text, sg.sig) then
        local dup = false
        for _, x in ipairs(p.sigs) do if x.by == sg.by then dup = true end end
        if not dup then p.sigs[#p.sigs + 1] = { by = sg.by, sig = sg.sig } end
      end
    end
    local ok, why = R.grant_ok(p, admins)
    if not ok then
      if #p.sigs == 0 then return self:_no(why or "not a grant") end
      self.pending[pk] = p
      return { ok = false, waiting = true, why = why, have = #p.sigs, need = R.grant_need(admins) }
    end
    self.pending[pk] = nil
    self.grants = self.grants or {}
    self.grants[#self.grants + 1] = p
    return { ok = true, admins = self:_admins() }
  elseif op == "admin_list" then
    return { ok = true, grants = self.grants or {}, admins = self:_admins() }
  elseif op == "watch_offer" then
    if type(m.room) ~= "string" or type(m.roster) ~= "table" or not has(m.roster, m.by) then return self:_no("no room, or its host isn't in its roster") end
    if not verify(m.by, M.offer_text(m), m.sig) then return self:_no("its signature doesn't hold") end
    local o = self.offers[m.room]
    if o and o.by ~= m.by then return self:_no("room " .. m.room .. " is someone else's") end
    self.offers[m.room] = { room = m.room, version = m.version, roster = m.roster, by = m.by, seen = self.t }
    return { ok = true, room = m.room }
  elseif op == "watch_list" then
    if not has(self:_admins(), m.pk) then return self:_no("not an admin") end
    local items = {}
    for room, o in pairs(self.offers) do
      if not has(o.roster, m.pk) then items[#items + 1] = { room = room, version = o.version, players = #o.roster } end   -- (never one it plays in)
    end
    table.sort(items, function(a, b) return a.room < b.room end)
    return { ok = true, items = items }
  end
  return nil
end
return M
