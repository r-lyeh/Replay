-- queues.lua (test) - the introducer's queues for admin nodes (runtime/queues.lua, docs/NETWORK.md §10 step 3):
-- proposals and their reviews, sessions offered to be watched; then through a real introducer (nat.lua on the
-- pretend internet): a host offers its session, an admin finds it, asks to watch it, and watches it.
-- Run: luajit queues.lua (or lua5.4)
local here = (arg and arg[0] or ""):match("^(.*[/\\])") or ""
package.path = here .. "../?.lua;" .. here .. "?.lua;" .. package.path
local E = require("ed25519")
local R = require("review")
local Qm = require("queues")
local fails = 0
local function check(ok, what) print((ok and "ok   " or "FAIL ") .. what) if not ok then fails = fails + 1 end end
local function key(c) local seed = string.rep(c, 32) return seed, E.hex((E.keypair(seed))) end
local sA, A = key("a")                           -- (the game's author; an admin too, elsewhere)
local sX, X = key("x")                           -- (an admin)
local sY, Y = key("y")                           -- (an admin who plays in the session)
local sS, S = key("s")                           -- (nobody)
local sH, H = key("h")                           -- (the session's host)
local Q = Qm.new({ admins = { A, X, Y } })

-- proposals: put (the author's, its manifest signed), listed, fetched, reviewed by admins who aren't its authors
local man = { name = "pong", authors = { A } }
man.sig = E.hex(E.sign(sA, R.authors_text(man)))
local p = { name = "pong", from = "v1", to = "v2", patch = { set = { ["/data/rules"] = { serve_speed = 300 } } }, note = "a faster serve", author = A }
p.sig = E.hex(E.sign(sA, R.propose_text(p)))
local r = Q:handle({ op = "review_put", p = p, manifest = man })
check(r and r.ok and r.id == "pong|v1|v2", "a proposal put")
local bad = { name = "pong", from = "v1", to = "v3", note = "x", author = A, sig = p.sig }
check(not Q:handle({ op = "review_put", p = bad, manifest = man }).ok, "a proposal whose signature doesn't hold: refused")
local fake = { name = "pong", authors = { S } }
fake.sig = E.hex(E.sign(sS, R.authors_text(fake)))
local p2 = { name = "pong", from = "v1", to = "v9", note = "mine now", author = S }
p2.sig = E.hex(E.sign(sS, R.propose_text(p2)))
check(not Q:handle({ op = "review_put", p = p2, manifest = fake }).ok, "someone else's manifest for a game already known: refused")
local l = Q:handle({ op = "review_list", name = "pong" })
check(l.ok and #l.items == 1 and l.items[1].note == "a faster serve" and l.items[1].accepts == 0, "listed")
local g = Q:handle({ op = "review_get", id = "pong|v1|v2" })
check(g.ok and g.p.patch.set["/data/rules"].serve_speed == 300 and g.manifest.name == "pong", "fetched, its patch and manifest")
local function sign(seed, by, verdict, note) return { by = by, verdict = verdict, note = note, sig = E.hex(E.sign(seed, R.review_text(p, verdict, note))) } end
check(Q:handle({ op = "review_sign", id = "pong|v1|v2", review = sign(sX, X, "accept", "ran it: fine") }).ok, "an admin's accept")
check(not Q:handle({ op = "review_sign", id = "pong|v1|v2", review = sign(sA, A, "accept", "mine is great") }).ok, "an author's review of their own game: refused")
check(not Q:handle({ op = "review_sign", id = "pong|v1|v2", review = sign(sS, S, "reject", "no") }).ok, "not an admin: refused")
local v = sign(sY, Y, "reject", "too fast")
v.note = "fine"
check(not Q:handle({ op = "review_sign", id = "pong|v1|v2", review = v }).ok, "a review changed after it was signed: refused")
l = Q:handle({ op = "review_list" })
check(l.items[1].accepts == 1 and l.items[1].rejects == 0, "its reviews counted")
check(R.tally and true, "review.lua's tally there to take it")

-- sessions to watch: offered by their host, listed to admins who aren't in them
local offer = { op = "watch_offer", room = "r1", version = "v1", roster = { H, Y }, by = H }
offer.sig = E.hex(E.sign(sH, Qm.offer_text(offer)))
check(Q:handle(offer).ok, "a session offered")
local forged = { op = "watch_offer", room = "r1", version = "v1", roster = { S }, by = S }
forged.sig = E.hex(E.sign(sS, Qm.offer_text(forged)))
check(not Q:handle(forged).ok, "someone else's room: refused")
l = Q:handle({ op = "watch_list", pk = X })
check(l.ok and #l.items == 1 and l.items[1].room == "r1", "an admin sees it")
check(#Q:handle({ op = "watch_list", pk = Y }).items == 0, "an admin who plays in it doesn't")
check(not Q:handle({ op = "watch_list", pk = S }).ok, "not an admin: no list")
Q:tick(31)
check(#Q:handle({ op = "watch_list", pk = X }).items == 0, "not offered again for 30 s: gone")

-- admins granted by admins: one admin grants a second alone; then two are needed; a revoke the same way
do
  local sZ, Z = key("z")
  local sW, W2 = key("w")
  local G = Qm.new({ admins = { X } })
  local g1 = { pk = Z, on = true, sigs = { R.sign_grant(sX, Z, true) } }
  check(G:handle({ op = "admin_grant", g = g1 }).ok, "an admin grants another (alone: the only one)")
  local g2 = { pk = W2, on = true, sigs = { R.sign_grant(sX, W2, true) } }
  local w1 = G:handle({ op = "admin_grant", g = g2 })
  check(not w1.ok and w1.waiting and w1.have == 1 and w1.need == 2, "two admins now: one signature isn't enough (kept, waiting)")
  check(G:handle({ op = "admin_grant", g = { pk = W2, on = true, sigs = { R.sign_grant(sZ, W2, true) } } }).ok, "the second admin's, sent on its own: granted")
  local forged = { pk = S, on = true, sigs = { R.sign_grant(sS, S, true), R.sign_grant(sX, S, true) } }
  check(not G:handle({ op = "admin_grant", g = forged }).ok, "a non-admin's signature doesn't count")
  local g3 = { pk = Z, on = false, sigs = { R.sign_grant(sX, Z, false), R.sign_grant(sW, Z, false) } }
  check(G:handle({ op = "admin_grant", g = g3 }).ok, "revoked by two")
  local l2 = G:handle({ op = "admin_list" })
  local mine = R.admins_with(l2.grants, { X })
  check(#l2.grants == 3 and table.concat(mine, ",") == table.concat({ X, W2 }, ","), "the list from the grants, checked again on a peer")
  check(table.concat(R.admins_with(l2.grants, { W2 }), ",") ~= table.concat(mine, ","), "another starting list: the grants don't all hold")
end

-- through a real introducer: the host offers, the admin finds it, asks the host to watch, watches
do
  local net, nat, ecs, watch = require("net"), require("nat"), require("ecs"), require("watch")
  local inet = nat.inet { latency = 0.02 }
  local I = nat.introducer(inet:socket("198.51.100.1", 47800), nil, { admins = { X }, probes = {} })
  local hep = net.udp(inet:socket("203.0.113.10", 7777), "p1")
  local aep = net.udp(inet:socket("203.0.113.30", 7000), "adm")
  local hc = nat.client(hep, "198.51.100.1", 47800)
  local ac = nat.client(aep, "198.51.100.1", 47800)
  local dt = 1 / 60
  local function step(n, f) for _ = 1, n do I:tick(dt); hc:tick(dt); ac:tick(dt); if f then f() end; inet:advance(dt) end end
  hc:who(); ac:who()
  step(10)
  local put, found, got
  hc:ask(watch.offer("pong-r1", "v1", { H }, sH), function(a) put = a end)
  step(10)
  ac:ask({ op = "watch_list", pk = X }, function(a) found = a end)
  ac:ask({ op = "review_put", p = p, manifest = man }, function(a) got = a end)
  step(10)
  check(put and put.ok, "through the introducer: the session offered")
  check(found and found.ok and found.items[1] and found.items[1].room == "pong-r1", "through the introducer: the admin finds it")
  check(got and got.ok, "through the introducer: a proposal put (a long message)")
  -- the game's own path between them (as nat.lua's meeting would make): the host's journal to the admin
  local game = dofile(here .. "../../games/pong.lua")
  local h = watch.host(game, hep, "pong-r1", { roster = { H }, admins = { X } })
  hep:add("adm", "203.0.113.30", 7000); aep:add("p1", "203.0.113.10", 7777)
  local a = watch.admin(aep, "p1", { seed = sX })
  a:join("pong-r1")
  local stranger_answer
  for t = 1, 200 do
    game:tick("/**", dt)
    h:update(dt); a:update()
    I:tick(dt); inet:advance(dt); hep:poll(); aep:poll()
  end
  check(a.joined == true and a.world and a.agreed >= 5, "the admin asked the host, was let in, and every hash held: " .. tostring(a.agreed))
  local wy = watch.join_msg("pong-r1", sY)
  local okj, why = h:join("someone", wy, { X, Y })
  h.roster = { H, Y }
  local okj2, why2 = h:join("someone", wy, { X, Y })
  check(okj and not okj2 and why2:find("players"), "a player of the session can't watch it: " .. tostring(why2))
end
print(fails == 0 and "queues: all ok" or ("queues: " .. fails .. " failed"))
if fails > 0 then os.exit(1) end
