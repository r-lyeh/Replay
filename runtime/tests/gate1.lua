-- gate1.lua - Gate 1 (docs/C_GAMES.md): what a native world store would buy, measured before building it.
-- The same work done every way: N entities, `transform` and `vel`, moved and bounced for T ticks; every way must end
-- with the same numbers (to the bit), then the times:
--   A1  Lua tables, a plain Lua loop                          (Lua's ceiling)
--   A2  the engine today: a Lua system leaf (run per node)
--   B1  the engine today: a C² system leaf, run per node, rp_get views
--   B2  the engine today: a C² tick(w, dt), rp_query + rp_num / rp_set_num (views: 64 a call at most)
--   C   a native store: the components as C arrays (doubles, a column a field), one C² call a tick (C²'s ceiling)
--   D1  Lua over the native store: b[i] reads and writes
--   D2  Lua over the native store through proxies: n.transform.x as today (what Lua systems would pay)
--   E   the native store copied into Lua tables (n.c.transform.x = ...) and back: a save, a diff, a replica's sync
--   F   Lua tables stay the truth, a C² system runs once a tick on columns: gathered from the tables (Lua), the kernel,
--       scattered back (a batch system: what path A could add without a store)
--   replay runtime/tests/particles_game.lua --headless --ticks 5 --type "dofile('runtime/tests/gate1.lua')(w)@2"
return function(_, N, T)
  N, T = N or 10000, T or 60
  local ecs = require "ecs"
  require "cgame"
  local c2 = require "c2"
  local now = (os and os.clock) or function() return 0 end
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local dt = 1 / 60
  local function start(i)                            -- (the same entities everywhere)
    return (i * 37 % 1000) - 500 + 0.25, (i * 53 % 1000) - 500 + 0.75, (i * 13 % 200) - 100 + 0.5, (i * 29 % 200) - 100 + 0.125
  end
  local function step(t, v)                          -- (the rule, in Lua: as the C² below)
    t.x = t.x + v.x * dt; t.y = t.y + v.y * dt
    if t.x > 500 or t.x < -500 then v.x = -v.x end
    if t.y > 500 or t.y < -500 then v.y = -v.y end
  end
  local times, sums = {}, {}
  local function sum_of(get)                         -- (a digest of the end state: every number, in order)
    local parts = {}
    for i = 1, N do local x, y, vx, vy = get(i); parts[#parts + 1] = string.format("%.17g %.17g %.17g %.17g", x, y, vx, vy) end
    return table.concat(parts, ";")
  end

  -- A1: Lua tables, a plain loop
  local ents = {}
  for i = 1, N do local x, y, vx, vy = start(i); ents[i] = { transform = { x = x, y = y }, vel = { x = vx, y = vy } } end
  local t0 = now()
  for _ = 1, T do for i = 1, N do local e = ents[i]; step(e.transform, e.vel) end end
  times.A1 = now() - t0
  sums.A1 = sum_of(function(i) local e = ents[i]; return e.transform.x, e.transform.y, e.vel.x, e.vel.y end)

  -- the engine: a world of N nodes and one system leaf
  local function world(system)
    local w = ecs.world()
    for i = 1, N do local x, y, vx, vy = start(i); w:spawn("/entities/" .. i, { transform = { x = x, y = y }, vel = { x = vx, y = vy } }) end
    w:spawn("/systems/move", { system = system })
    w:refresh()
    return w
  end
  local function run_world(key, system)
    local w2 = world(system)
    w2:tick("/**", 0)                                -- (the first tick compiles the leaf, a refresh gives it its nodes:
    w2:refresh()                                     --  not timed; dt 0 moves nothing)
    local t1 = now()
    for _ = 1, T do w2:tick("/**", dt) end
    times[key] = now() - t1
    local err = next(w2.code_err or {}) and select(2, next(w2.code_err))
    check(not err, key .. ": the system ran (" .. tostring(err) .. ")")
    sums[key] = sum_of(function(i) local c = w2:node("/entities/" .. i).c; return c.transform.x, c.transform.y, c.vel.x, c.vel.y end)
    return w2
  end
  run_world("A2", ecs.code([[return { requires = { "transform", "vel" }, run = function(w, n, dt)
    local t, v = n.c.transform, n.c.vel
    t.x = t.x + v.x * dt; t.y = t.y + v.y * dt
    if t.x > 500 or t.x < -500 then v.x = -v.x end
    if t.y > 500 or t.y < -500 then v.y = -v.y end
  end }]]))
  run_world("B1", { __c2 = [[
#import "replay"
struct transform { double x, y; };
struct vel { double x, y; };
const char *requires(void) { return "transform vel"; }
void run(rp_world *w, rp_node *n, double dt) {
    transform *t = rp_get(n, transform);
    vel *v = rp_get(n, vel);
    t->x = t->x + v->x * dt; t->y = t->y + v->y * dt;
    if (t->x > 500 || t->x < -500) v->x = -v->x;
    if (t->y > 500 || t->y < -500) v->y = -v->y;
}
]] })
  run_world("B2", { __c2 = [[
#import "replay"
static rp_node *all[100000];
void tick(rp_world *w, double dt) {
    int n = rp_query(w, "transform vel", all, 100000);
    for (int i = 0; i < n; i++) {
        rp_node *e = all[i];
        double x = rp_num(e, "transform.x"), y = rp_num(e, "transform.y");
        double vx = rp_num(e, "vel.x"), vy = rp_num(e, "vel.y");
        x = x + vx * dt; y = y + vy * dt;
        rp_set_num(e, "transform.x", x); rp_set_num(e, "transform.y", y);
        if (x > 500 || x < -500) rp_set_num(e, "vel.x", -vx);
        if (y > 500 || y < -500) rp_set_num(e, "vel.y", -vy);
    }
}
]] })

  -- C: a native store, a column a field (what a store in C would hold), one call a tick
  local k, err = c2.compile([[
void move(double *x, double *y, double *vx, double *vy, int n, double dt, int ticks) {
    for (int k = 0; k < ticks; k++)
        for (int i = 0; i < n; i++) {
            x[i] = x[i] + vx[i] * dt; y[i] = y[i] + vy[i] * dt;
            if (x[i] > 500 || x[i] < -500) vx[i] = -vx[i];
            if (y[i] > 500 || y[i] < -500) vy[i] = -vy[i];
        }
}
]], "gate1_store.c")
  check(k, "the store's kernel compiles (" .. tostring(err) .. ")")
  local function store()
    local s = { x = c2.buffer("double", N), y = c2.buffer("double", N), vx = c2.buffer("double", N), vy = c2.buffer("double", N) }
    for i = 1, N do s.x[i], s.y[i], s.vx[i], s.vy[i] = start(i) end
    return s
  end
  local s = store()
  t0 = now()
  for _ = 1, T do k.move(s.x, s.y, s.vx, s.vy, N, dt, 1) end
  times.C = now() - t0
  sums.C = sum_of(function(i) return s.x[i], s.y[i], s.vx[i], s.vy[i] end)

  -- D1: Lua over the store, b[i]
  local d = store()
  t0 = now()
  local X, Y, VX, VY = d.x, d.y, d.vx, d.vy
  for _ = 1, T do
    for i = 1, N do
      local x, y = X[i] + VX[i] * dt, Y[i] + VY[i] * dt
      X[i], Y[i] = x, y
      if x > 500 or x < -500 then VX[i] = -VX[i] end
      if y > 500 or y < -500 then VY[i] = -VY[i] end
    end
  end
  times.D1 = now() - t0
  sums.D1 = sum_of(function(i) return X[i], Y[i], VX[i], VY[i] end)

  -- D2: Lua over the store through proxies (n.transform.x: a metamethod to a column)
  local p = store()
  local cols = { transform = { x = p.x, y = p.y }, vel = { x = p.vx, y = p.vy } }
  local comp_mt = { __index = function(c, f) return cols[c[1]][f][c[2]] end,
                    __newindex = function(c, f, v) cols[c[1]][f][c[2]] = v end }
  local proxies = {}
  for i = 1, N do proxies[i] = { transform = setmetatable({ "transform", i }, comp_mt), vel = setmetatable({ "vel", i }, comp_mt) } end
  t0 = now()
  for _ = 1, T do for i = 1, N do local e = proxies[i]; step(e.transform, e.vel) end end
  times.D2 = now() - t0
  sums.D2 = sum_of(function(i) return p.x[i], p.y[i], p.vx[i], p.vy[i] end)

  -- E: the store into Lua tables (n.c.transform.x ...) and back, once (a save, a diff, a replica's sync)
  local tabs = {}
  for i = 1, N do tabs[i] = { transform = {}, vel = {} } end
  local ax, ay, avx, avy = {}, {}, {}, {}
  t0 = now()
  s.x:to(ax); s.y:to(ay); s.vx:to(avx); s.vy:to(avy)
  for i = 1, N do local e = tabs[i]; e.transform.x, e.transform.y, e.vel.x, e.vel.y = ax[i], ay[i], avx[i], avy[i] end
  times.E_out = now() - t0
  t0 = now()
  for i = 1, N do local e = tabs[i]; ax[i], ay[i], avx[i], avy[i] = e.transform.x, e.transform.y, e.vel.x, e.vel.y end
  s.x:from(ax); s.y:from(ay); s.vx:from(avx); s.vy:from(avy)
  times.E_in = now() - t0

  -- F: tables the truth; gather into columns, one C² call, scatter back
  local fe = {}
  for i = 1, N do local x, y, vx, vy = start(i); fe[i] = { c = { transform = { x = x, y = y }, vel = { x = vx, y = vy } } } end
  local f = store()
  local gx, gy, gvx, gvy = {}, {}, {}, {}
  t0 = now()
  for _ = 1, T do
    for i = 1, N do local c = fe[i].c; local t, v = c.transform, c.vel; gx[i], gy[i], gvx[i], gvy[i] = t.x, t.y, v.x, v.y end
    f.x:from(gx); f.y:from(gy); f.vx:from(gvx); f.vy:from(gvy)
    k.move(f.x, f.y, f.vx, f.vy, N, dt, 1)
    f.x:to(gx); f.y:to(gy); f.vx:to(gvx); f.vy:to(gvy)
    for i = 1, N do local c = fe[i].c; local t, v = c.transform, c.vel; t.x, t.y, v.x, v.y = gx[i], gy[i], gvx[i], gvy[i] end
  end
  times.F = now() - t0
  sums.F = sum_of(function(i) local c = fe[i].c; return c.transform.x, c.transform.y, c.vel.x, c.vel.y end)

  for _, key in ipairs({ "A2", "B1", "B2", "C", "D1", "D2", "F" }) do
    check(sums[key] == sums.A1, key .. ": the same numbers as A1, to the bit")
  end
  local function ms(t) return string.format("%.2f", t * 1000 / T) end
  print(string.format("gate1: %d entities, %d ticks; ms a tick:", N, T))
  print("gate1:   A1 Lua loop " .. ms(times.A1) .. " | A2 Lua system " .. ms(times.A2) .. " | B1 C² run+views " .. ms(times.B1)
        .. " | B2 C² tick+rp_num " .. ms(times.B2))
  print("gate1:   C store, C² " .. ms(times.C) .. " | D1 Lua b[i] " .. ms(times.D1) .. " | D2 Lua proxies " .. ms(times.D2))
  print("gate1:   F tables + gather / C² / scatter " .. ms(times.F))
  print(string.format("gate1:   E store -> tables %.2f ms, tables -> store %.2f ms (once)", times.E_out * 1000, times.E_in * 1000))
  print(string.format("gate1:   C vs A2 %.0fx, C vs B1 %.0fx; F vs A2 %.1fx, F vs B1 %.1fx; D2 vs A1 %.1fx slower", times.A2 / times.C,
    times.B1 / times.C, times.A2 / times.F, times.B1 / times.F, times.D2 / times.A1))
  print(string.format("gate1: %d checks ok, %d failed", ok_n, fail_n))
  return times
end
