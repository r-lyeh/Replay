-- c2_kernels.lua - C² in Replay (editor/c2_lua.c: require "c2"): a kernel's functions called from Lua (numbers,
-- booleans, strings, buffers), a compile error, hot reload (a file changed: the new code; broken: the old kept),
-- runtime/kernels/particles.c against particles.lua's Lua (the same particles, in the same order), and how much
-- faster an effect's frame is (viewer_particles: step, look, out); runtime/kernels/landscape.c against landscape.lua's
-- (the same numbers to the bit) and how much faster a build and a dab are; runtime/kernels/ed25519.c against RFC 8032
-- and the Lua's bytes; path.c, foliage.c, plugins/terrain/gen.c, flock.c and sfxr.c against their Lua, number by number;
-- soundgraph's C (written from each graph) and paulstretch.c against the Lua, every sample; a kernel's arena.
--   replay runtime/tests/particles_game.lua --headless --ticks 5 --type "dofile('runtime/tests/c2_kernels.lua')(w)@2"
return function(w)
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local okc, c2 = pcall(require, "c2")
  check(okc and c2 and c2.root ~= "", "require 'c2': the host has it (" .. tostring(okc and c2.root) .. ")")
  if not okc then print(string.format("c2 kernels: %d checks ok, %d failed", ok_n, fail_n)) return end

  -- the bridge
  local k, err = c2.compile([[
#include <stdbool.h>
#include <string.h>
typedef float real;
typedef enum { ONE = 1, TWO } count;
typedef struct { float x, y; } vec2;
/* int fake(void) { return 0; } : a comment's, not a function */
static int hidden(int x) { return x; }   // (static: not Lua's)
const char *msg = "int nope(void) {";
int add(int a, int b) { return a + b + hidden(0); }
unsigned char wrap(unsigned char x) { return x + 1; }
long long big(long long x) { return x * 3; }
double sum(const float *p, int n) { double s = 0; for (int i = 0; i < n; i++) s += p[i]; return s; }
void twice(int *p, int n) { for (int i = 0; i < n; i++) p[i] *= 2; }
bool even(int x) { return x % 2 == 0; }
int len(const char *s) { return s ? (int)strlen(s) : -1; }
float half(float x) { return x / 2; }
real twice_real(const real x) { return x * 2; }
count next(count c) { return c + 1; }
float vlen2(vec2 v) { return v.x * v.x + v.y * v.y; }
float plen2(const vec2 *v) { return v->x * v->x + v->y * v->y; }
unsigned long long
  split_head(unsigned long long x,
             int sh) { return x >> sh; }
]], "bridge.c")
  check(k ~= nil, "compiled: " .. tostring(err))
  if k then
    check(k.add(2, 40) == 42 and k.wrap(255) == 0 and k.big(3000000000) == 9000000000, "integers: int, unsigned char, long long")
    check(k.even(4) == true and k.even(3) == false and k.len("hello") == 5 and k.len(nil) == -1 and k.half(3) == 1.5, "booleans, strings, nil, float")
    local b = c2.buffer("float", 4)
    for i = 1, 4 do b[i] = i end
    check(k.sum(b, 4) == 10, "a float buffer read by the kernel")
    local ib = c2.buffer("int", 3); ib:fill(7)
    k.twice(ib, 3)
    check(ib[1] == 14 and ib[3] == 14 and #ib == 3 and ib.n == 0, "an int buffer changed in place; # its size, n yours")
    local fn = table.concat(k.functions, " ")
    check(fn:find("add") and fn:find("half"), "its functions listed: " .. fn)
    check(not pcall(k.nothing), "a function it hasn't: an error")
    check(k.twice_real(1.25) == 2.5 and k.next(1) == 2 and k.split_head(256, 4) == 16, "typedefs, enums, a head over lines")
    local vb = c2.buffer("float", 2); vb[1], vb[2] = 3, 4
    check(k.plen2(vb) == 25, "a struct by pointer: a buffer")
    local okv, ev = pcall(k.vlen2, vb)
    check(not okv and tostring(ev):find("struct"), "a struct by value: not callable, the error says why (" .. tostring(ev) .. ")")
    check(not fn:find("hidden") and not fn:find("fake") and not fn:find("nope"), "static, a comment's, a string's: not listed")
  end
  -- a crash: an error, not the host's end; the kernel set aside until a compile takes
  local crash_src = [[
int deref(int *p) { return *p; }
int divz(int a, int b) { return a / b; }
static int deep(int n) { volatile int pad[64]; pad[0] = n; return deep(n + 1) + pad[0]; }
int rec(int n) { return deep(n); }
int fine(int a) { return a + 1; }
]]
  local was = c2.debug()
  c2.debug(true)
  local cases = { { "deref", { nil }, "bad memory access", "deref%(p = NULL%) at crashy%.c:1" }, { "divz", { 1, 0 }, "arithmetic error", "divz%(a = 1, b = 0%)" },
                  { "rec", { 0 }, "", "deep%(n = %d+%)" } }
  local caught = 0
  for _, cs in ipairs(cases) do
    local ck = assert(c2.compile(crash_src, "crashy.c"))
    local ok3, e3 = pcall(ck[cs[1]], table.unpack(cs[2], 1, 2))
    local refused = not pcall(ck.fine, 1)
    if not ok3 and tostring(e3):find(cs[1] .. "() crashed", 1, true) and tostring(e3):find(cs[3], 1, true) and tostring(e3):find(cs[4]) and refused and ck.crash then
      caught = caught + 1
    else print("  crash " .. cs[1] .. ": " .. tostring(e3)) end
  end
  c2.debug(was)
  check(caught == 3, "a crash (NULL, a division by zero, a stack overflow): an error with its call stack, the host alive; the kernel set aside (" .. caught .. " of 3)")
  local cpath = "c2_kernels_crash.c"
  local function cwrite(t) local fh = io.open(cpath, "wb"); fh:write(t); fh:close() end
  local function cwait(sec) local t = os.clock() + sec; repeat until os.clock() >= t end
  cwrite("int f(int *p) { return *p; }\n")
  local fk = c2.load(cpath)
  local crashed = fk and not pcall(fk.f, nil)
  cwait(0.6); cwrite("int f(int *p) { return p ? *p : -1; }\n"); cwait(0.6)
  check(crashed and fk.f(nil) == -1 and fk.crash == nil, "fixed and saved: called again")
  os.remove(cpath)

  -- an arena a kernel (crash containment 5a): malloc, calloc, realloc, free, strdup from memory of its own
  local ak = c2.compile([==[
#include <stdlib.h>
#include <string.h>
static char *kept[64];
long long grab(int n, int size) {
    long long s = 0;
    for (int i = 0; i < n; i++) { kept[i] = malloc(size); memset(kept[i], i, size); s += (unsigned char)kept[i][size - 1]; }
    return s;
}
void drop(int n) { for (int i = 0; i < n; i++) { free(kept[i]); kept[i] = NULL; } }
int grow(int n) {
    char *p = calloc(1, 4);
    for (int i = 1; i <= n; i++) { p = realloc(p, i * 1000); p[i * 1000 - 1] = (char)i; }
    int ok = p[n * 1000 - 1] == (char)n;
    free(p);
    return ok;
}
int dup(void) { char *d = strdup("arena"); int ok = !strcmp(d, "arena"); free(d); return ok; }
int big(void) { char *p = malloc(10 << 20); if (!p) return 0; p[(10 << 20) - 1] = 1; free(p); return 1; }
int nomem(long long n) { return malloc((size_t)n) == NULL; }
]==], "arena.c")
  check(ak ~= nil, "an arena kernel compiles")
  if ak then
    local u0 = c2.memory(ak)
    local sum = ak.grab(64, 100)
    local u1, p1, m1 = c2.memory(ak)
    ak.drop(64)
    local u2 = c2.memory(ak)
    ak.grab(64, 100); ak.drop(64)                  -- (freed blocks used again: no more memory mapped)
    local _, _, m3 = c2.memory(ak)
    local whose = select(5, c2.memory(ak))
    local per = whose == "c2" and 128 + 16 or 100       -- (C²'s arena counts a block's class and header: 100 -> 144)
    check(sum == 2016 and u1 - u0 == 64 * per and p1 >= u1 - u0 and u2 == u0 and m3 == m1,
      "malloc / free: from the kernel's memory, counted, used again (" .. u0 .. " " .. u1 .. " " .. u2 .. ", mapped " .. m1 .. " " .. m3 .. ")")
    check(ak.grow(50) == 1 and ak.dup() == 1 and c2.memory(ak) == u0, "realloc (its data kept as it grows), calloc, strdup; all given back")
    check(ak.big() == 1 and c2.memory(ak) == u0 and select(3, c2.memory(ak)) == m1, "10 MB: a chunk of its own, given back on free")
    local cap = c2.arena_cap()
    c2.arena_cap(1 << 20)
    check(ak.nomem(2 << 20) == 1 and ak.big() == 0, "over the cap (c2.arena_cap): NULL, as malloc says it")
    c2.arena_cap(cap)
  end
  do                                               -- (C²'s arena: 8 at most at once; past them, Replay's own: each one apart)
    local ks, seen = {}, {}
    for i = 1, 10 do
      ks[i] = c2.compile("#include <stdlib.h>\nint m(int n) { char *p = malloc(n); if (!p) return 0; p[n - 1] = 7; int v = p[n - 1]; free(p); return v; }", "arena" .. i .. ".c")
      local whose = ks[i] and select(5, c2.memory(ks[i]))
      if whose then seen[whose] = (seen[whose] or 0) + 1 end
    end
    local all = true
    for i = 1, 10 do all = all and ks[i] ~= nil and ks[i].m(1000) == 7 end
    check(all and (seen.replay or 0) >= 2 and (seen.c2 or 0) <= 8, "10 kernels: C²'s arena (" .. tostring(seen.c2) .. "), Replay's past 8 (" .. tostring(seen.replay) .. "), malloc in each")
    ks = nil; collectgarbage(); collectgarbage()
  end
  local rk = c2.compile([==[
#import "runtime"
static string keep;
int text(int n) { keep = f"{n} is a string longer than 23 characters"; return (int)keep.len(); }
]==], "arena_runtime.c2")
  local ru0 = rk and c2.memory(rk)
  check(rk and rk.text(7) == 39 and c2.memory(rk) > ru0, "C²'s runtime (a string on the heap): the kernel's memory too")
  -- a crash: the next program that compiles gets a fresh arena; the old one frozen, kept (what [[persist]] carried)
  local fpath = "c2_kernels_arena.c2"
  local function fwrite(t) local fh = io.open(fpath, "wb"); fh:write(t); fh:close() end
  fwrite([==[
#include <stdlib.h>
[[persist]] int *box = NULL;
int put(int v) { if (!box) box = malloc(sizeof(int)); *box = v; return *box; }
int boom(int *p) { return *p; }
]==])
  local pk = c2.load(fpath)
  local before = pk and pk.put(41)
  local crashed2 = pk and not pcall(pk.boom, nil)
  cwait(0.6)
  fwrite([==[
#include <stdlib.h>
[[persist]] int *box = NULL;
int put(int v) { if (!box) box = malloc(sizeof(int)); *box = v; return *box; }
int get(void) { return box ? *box : -1; }
int boom(int *p) { return p ? *p : 0; }
]==])
  cwait(0.6)
  local got = pk and pcall(pk.get) and pk.get()
  local _, _, _, frozen = c2.memory(pk)
  check(before == 41 and crashed2 and got == 41 and frozen == 1,
    "after a crash: a fresh arena for the fixed program, the old one frozen and kept ([[persist]]'s pointer still good: " .. tostring(got) .. ", frozen " .. tostring(frozen) .. ")")
  os.remove(fpath)

  -- typed views (rp_get: runtime/c2/replay.c2): a component read into a C struct, what changed written back
  require "cgame"                                  -- (c2.import_dir: runtime/c2, #import "replay")
  local vk, verr = c2.compile([==[
#import "replay"
enum Mode { IDLE, RUN, JUMP };
struct inner { int a; double b; };
struct thing { int n; float f; double d; bool on; Mode mode; const char *name; int list[3]; inner in;
               [[name("hp")]] long long health; [[skip]] int cache; double absent; };
void touch(rp_node *n) {
    thing *t = rp_get(n, thing);
    t->n += 1; t->d *= 2; t->on = !t->on; t->mode = JUMP; t->name = "after"; t->list[2] = 9; t->in.b = 2.5; t->health -= 10;
}
void fresh(rp_node *n) { inner *i = rp_get_as(n, "made", inner); i->a = 7; }
void read_only(rp_node *n) { thing *t = rp_get(n, thing); (void)t; }
void crash_after(rp_node *n) { thing *t = rp_get(n, thing); t->n = 1000; int *p = NULL; *p = 1; }
]==], "views.c2")
  check(vk ~= nil, "a game file with views compiled: " .. tostring(verr))
  if vk then
    local node = { c = { thing = { n = 1, f = 0.5, d = 1.5, on = true, mode = 1, name = "before", list = { 1, 2, 3 }, inner = 0,
                                   ["in"] = { a = 4, b = 1 }, hp = 100, cache = 77, other = "kept" } } }
    vk.touch(node)
    local t = node.c.thing
    check(t.n == 2 and math.type(t.n) == "integer" and t.d == 3 and t.on == false and t.mode == 2 and t.name == "after"
          and t.list[3] == 9 and t.list[1] == 1 and t["in"].b == 2.5 and t["in"].a == 4 and t.hp == 90,
          "views: ints, doubles, bools, enums, strings, arrays, nested structs, [[name]] written back")
    check(t.cache == 77 and t.absent == nil and t.f == 0.5 and t.other == "kept", "views: [[skip]], fields not changed, fields not in the struct: as they were")
    vk.fresh(node)
    check(node.c.made and node.c.made.a == 7 and node.c.made.b == nil, "views: a new component (rp_get_as), only what was set")
    local before = node.c.thing.n
    vk.read_only(node)
    check(node.c.thing.n == before and math.type(node.c.thing.n) == "integer", "views: read only: nothing written")
    pcall(vk.crash_after, node)
    check(node.c.thing.n == before, "views: a crash: nothing written back")
  end

  local k2 = c2.compile("int sq(int x) { return x * x; }\n", "bridge.c2")
  check(k2 and k2.sq(7) == 49, "a .c2 file: the same")
  local bad, e2 = c2.compile("int f( { }", "bad.c")
  check(bad == nil and tostring(e2):find("bad.c:1"), "a compile error: where (" .. tostring(e2) .. ")")

  -- hot reload
  local path = "c2_kernels_test.c"
  local function write(t) local f = io.open(path, "wb"); f:write(t); f:close() end
  local function wait(s) local t = os.clock() + s; repeat until os.clock() >= t end
  write("int answer(void) { return 1; }\n")
  local hk = c2.load(path)
  check(hk and hk.answer() == 1 and hk.version == 1, "a file's kernel")
  wait(0.6); write("int answer(void) { return 2; }\n"); wait(0.6)
  check(hk and hk.answer() == 2 and hk.version == 2, "changed: its new code at the next call")
  wait(0.6); write("int answer(void) { return }\n"); wait(0.6)
  check(hk and hk.answer() == 2 and hk.error ~= nil, "broken: the last that compiled runs on, k.error says why")
  local ok2 = hk and hk:reload()
  check(ok2 == false, "k:reload(): false while it's broken")
  os.remove(path)

  -- particles: the kernel against the Lua
  local fx = require "particles"
  check(fx.kernel() ~= nil, "runtime/kernels/particles.c compiled")
  for _, three in ipairs({ false, true }) do
    local def = fx.preset("fountain")
    local a, b = fx.new(def, 7, three, false), fx.new(def, 7, three, true)
    a.x, b.x = 10, 10
    for _ = 1, 120 do fx.step(a, 1 / 60); fx.step(b, 1 / 60) end
    local out = fx.look_into(b, c2.buffer("float", 9), 0.01)
    local worst, n = 0, #a.ps
    for i = 1, n do
      local v
      if three then v = { fx.look3(a, a.ps[i], 0.01) } else v = { fx.look(a, a.ps[i]) }; table.insert(v, 3, 0) end
      for q = 1, 9 do
        local d = math.abs(v[q] - out[(i - 1) * 9 + q]) / math.max(1, math.abs(v[q]))
        if d > worst then worst = d end
      end
    end
    check(n > 50 and fx.count(b) == n and out.n == n * 9 and worst < 1e-3,
          (three and "3D" or "2D") .. ": the same particles, in the same order (" .. n .. ", worst " .. string.format("%.2g", worst) .. ")")
  end

  -- how much faster: an effect's frames through viewer_particles (spawn in Lua either way; step and look: Lua or C²)
  local comp = { rate = 6000, max = 20000, life = { 2.5, 3.5 }, speed = { 40, 120 }, gravity = { 0, 60 }, spin = { -90, 90 } }
  local function frames(native)
    viewer_particles_native = native
    local c = {}
    for k2, v in pairs(comp) do c[k2] = v end
    viewer_particles(w, c, 1 / 60, true, 0, 0, 0, 0)  -- (made, warmed up)
    for f = 1, 60 do viewer_particles(w, c, 1 / 60, true, 0, 0, 0, f) end   -- (full: 20000)
    local t0 = os.clock()
    local out
    for f = 61, 180 do out = viewer_particles(w, c, 1 / 60, true, 0, 0, 0, f) end
    return (os.clock() - t0) / 120 * 1000, out.n and out.n / 9 or #out / 9
  end
  local ms_lua, n_lua = frames(false)
  local ms_c2, n_c2 = frames(true)
  viewer_particles_native = true
  print(string.format("c2 kernels: particles, %d alive: Lua %.2f ms a frame, C² %.2f ms (%.1fx)", n_c2, ms_lua, ms_c2, ms_lua / ms_c2))
  check(n_c2 > 15000 and math.abs(n_lua - n_c2) < n_c2 * 0.01 and ms_c2 < ms_lua, "the native frame faster (" .. string.format("%.2f < %.2f ms", ms_c2, ms_lua) .. ")")

  -- the landscape: runtime/kernels/landscape.c against landscape.lua's Lua, to the bit (generator, colours, every brush)
  local LS = require "landscape"
  check(LS.kernel() ~= nil, "runtime/kernels/landscape.c compiled")
  local function land_run(native, cells)
    LS.use_native = native
    local st = LS.check({ w = 96, d = 64, cells = cells, base = { kind = "hills", seed = 9, height = 20, scale = 30, octaves = 6, ridges = 0.4, sea = 0.15 },
                          colors = { rock_slope = 0.3, snow_at = 0.7 } })
    local t0 = os.clock()
    local land = LS.build(st)
    local tb = os.clock() - t0
    land.h[300] = land.h[300] + 3                  -- (Lua changing a height itself: the kernel's next dab sees it)
    t0 = os.clock()
    for i = 1, 40 do LS.brush(land, st, ({ "sculpt", "smooth", "flatten", "erase" })[i % 4 + 1], -20 + i, 5 - i * 0.3, 7, 0.6, { target = 4 }) end
    local td = os.clock() - t0
    LS.use_native = true
    return land, tb * 1000, td * 1000
  end
  local la, lb_ms, ld_ms = land_run(false, 256)
  local na, nb_ms, nd_ms = land_run(true, 256)
  local diff = 0
  for k2 = 1, #la.h do if la.h[k2] ~= na.h[k2] or la.c[k2] ~= na.c[k2] or la.delta[k2] ~= na.delta[k2] then diff = diff + 1 end end
  check(diff == 0 and la.top == na.top, "landscape: the kernel's heights, edits and colours the Lua's, to the bit (" .. diff .. " differ)")
  print(string.format("c2 kernels: landscape, %d points: build Lua %.1f ms, C² %.1f ms (%.1fx); 40 dabs Lua %.1f ms, C² %.1f ms (%.1fx)",
                      #la.h, lb_ms, nb_ms, lb_ms / nb_ms, ld_ms, nd_ms, ld_ms / nd_ms))
  check(nb_ms < lb_ms and nd_ms < ld_ms, "landscape: the native build and dabs faster")

  -- ed25519: runtime/kernels/ed25519.c against RFC 8032's vectors and the Lua's bytes
  local E = require "ed25519"
  check(E.kernel() ~= nil, "runtime/kernels/ed25519.c compiled")
  local V = {
    { "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
      "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b" },
    { "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb", "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
      "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00" } }
  local rfc = 0
  for _, v in ipairs(V) do
    local seed, msg = E.unhex(v[1]), E.unhex(v[3])
    local pk = E.keypair(seed)
    local sig = E.sign(seed, msg)
    if E.hex(pk) == v[2] and E.hex(sig) == v[4] and E.verify(pk, msg, sig) and not E.verify(pk, msg .. "x", sig) then rfc = rfc + 1 end
  end
  check(rfc == #V and E.hex(E.sha512("abc")):sub(1, 16) == "ddaf35a193617aba", "ed25519: RFC 8032's vectors, SHA-512's")
  local same, t_lua, t_c = 0, 0, 0
  for i = 1, 6 do
    local seed = E.sha512("seed" .. i):sub(1, 32)
    local msg = string.rep(string.char(i * 37 % 256), i * 61) .. ("\0"):rep(i)   -- (zeros too: a string's bytes, not a C string)
    local t0 = os.clock()
    local pk, sig, h = E.keypair(seed), E.sign(seed, msg), E.sha512(msg)
    local ok1, ok2 = E.verify(pk, msg, sig), E.verify(pk, msg:sub(2), sig)
    t_c = t_c + os.clock() - t0
    E.use_native = false
    t0 = os.clock()
    local pk2, sig2, h2 = E.keypair(seed), E.sign(seed, msg), E.sha512(msg)
    local ok3 = E.verify(pk2, msg, sig2)
    t_lua = t_lua + os.clock() - t0
    E.use_native = true
    if pk == pk2 and sig == sig2 and h == h2 and ok1 and not ok2 and ok3 then same = same + 1 end
  end
  check(same == 6, "ed25519: the kernel's keys, signatures, hashes the Lua's (" .. same .. " of 6)")
  print(string.format("c2 kernels: ed25519, keypair + sign + verify: Lua %.1f ms, C² %.3f ms (%.0fx)", t_lua / 6 * 1000, t_c / 6 * 1000, t_lua / t_c))
  check(t_c < t_lua, "ed25519: the native faster")
  local seed1, seed2, m = E.sha512("one"):sub(1, 32), E.sha512("two"):sub(1, 32), "a message"
  local pk1, sig1, pk2 = E.keypair(seed1), E.sign(seed1, m), E.keypair(seed2)
  local function flip(str, at) return str:sub(1, at - 1) .. string.char(str:byte(at) ~ 1) .. str:sub(at + 1) end
  local refused = 0
  for _, bad in ipairs({ { pk1, flip(sig1, 1) }, { pk1, flip(sig1, 40) }, { pk2, sig1 }, { flip(pk1, 5), sig1 } }) do
    if not E.verify(bad[1], m, bad[2]) then refused = refused + 1 end
  end
  check(E.verify(pk1, m, sig1) and refused == 4, "ed25519: refused: R or S changed, another's key, a key changed (" .. refused .. " of 4)")

  -- path: runtime/kernels/path.c against path.lua's Lua (A*, 4 ways, costs, JPS, flow): the same cells, costs, looked at
  local P = require "path"
  check(P.kernel() ~= nil, "runtime/kernels/path.c compiled")
  local GW, seed = 256, 4242
  local function rnd() seed = (seed * 16807) % 2147483647; return seed / 2147483647 end
  local walls, dear = {}, {}
  for i = 0, GW * GW - 1 do walls[i] = rnd() < 0.25; dear[i] = rnd() < 0.2 and 5 or 1 end
  walls[0], walls[GW * GW - 1], walls[3 * GW + 200], walls[128 * GW + 128] = false, false, false, false
  local function solid(x, y) return walls[y * GW + x] end
  local function cost(x, y) return dear[y * GW + x] end
  local trips = { { 0, 0, GW - 1, GW - 1, {} }, { 200, 3, 10, 250, { diagonal = false } }, { 0, 0, 200, 3, { jps = true } },
                  { GW - 1, GW - 1, 0, 0, { jps = true } }, { 0, 0, GW - 1, GW - 1, { max = 500 } } }
  local function key(cells, info)
    local t = { tostring(info.cost), info.visited }
    for _, c in ipairs(cells or {}) do t[#t + 1] = c[1] .. "," .. c[2] end
    local n = 0
    for _ in pairs(info.closed or {}) do n = n + 1 end
    t[#t + 1] = "closed " .. n
    return table.concat(t, " ")
  end
  local same_p, tl, tc = 0, 0, 0
  for _, costs in ipairs({ false, true }) do
    local gl = P.grid(GW, GW, solid, costs and cost or nil)
    local gc = P.bake(P.grid(GW, GW, solid, costs and cost or nil))
    for _, tr in ipairs(trips) do
      local t0 = os.clock()
      local ca, ia = P.find(gl, tr[1], tr[2], tr[3], tr[4], tr[5])
      local t1 = os.clock()
      local cb, ib = P.find(gc, tr[1], tr[2], tr[3], tr[4], tr[5])
      tc, tl = tc + os.clock() - t1, tl + t1 - t0
      local ka, kb = key(ca, ia), key(cb, ib)
      if ka == kb then same_p = same_p + 1 else print("  path differs: " .. ka:sub(1, 80) .. " / " .. kb:sub(1, 80)) end
    end
  end
  check(same_p == 2 * #trips, "path: the kernel's ways the Lua's (cells, cost, looked at): " .. same_p .. " of " .. 2 * #trips)
  local gl, gc = P.grid(GW, GW, solid, cost), P.bake(P.grid(GW, GW, solid, cost))
  local t0 = os.clock()
  local fl = P.flow(gl, 128, 128)
  local t1 = os.clock()
  local fc = P.flow(gc, 128, 128)
  local t2 = os.clock()
  local fdiff, fn = 0, 0
  for i = 0, GW * GW - 1 do if fl.dist[i] ~= fc.dist[i] then fdiff = fdiff + 1 end; if fl.dist[i] then fn = fn + 1 end end
  local dx1, dy1 = fl:dir(5, 7)
  local dx2, dy2 = fc:dir(5, 7)
  check(fdiff == 0 and fn > GW * GW / 2 and dx1 == dx2 and dy1 == dy2, "path: the flow field's distances the Lua's (" .. fdiff .. " differ of " .. fn .. ")")
  print(string.format("c2 kernels: path, %d x %d: %d searches Lua %.1f ms, C² %.1f ms (%.1fx); a flow field Lua %.1f ms, C² %.1f ms (%.1fx)",
                      GW, GW, 2 * #trips, tl * 1000, tc * 1000, tl / tc, (t1 - t0) * 1000, (t2 - t1) * 1000, (t1 - t0) / (t2 - t1)))

  -- foliage: runtime/kernels/foliage.c against foliage.lua's Lua, every field of every copy (flat and on a landscape)
  local F = require "foliage"
  check(F.kernel() ~= nil, "runtime/kernels/foliage.c compiled")
  local mask = {}
  for r = 1, 16 do local t = {} for c = 1, 16 do t[c] = tostring((r * c + r) % 10) end mask[r] = table.concat(t) end
  local fs = { seed = 77, w = 120, d = 90, y = 0.5, layers = {
    { name = "grass", density = 6, cluster = 0.4, clump = 5, tilt = 15, shade = 0.3, align = 0.3 },
    { name = "trees", mesh = "tree", variants = 4, density = 0.08, spacing = 4, scale = { 0.8, 1.6 }, slope = { 0, 25 }, mask = mask,
      points = { { 1, 2, 0.5, 1.2 }, { -10, 7, 2, 0.9 }, { 30, -20, 1, 1 } } },
    { name = "rocks", mesh = "sphere", density = 0.5, sink = 0.2, align = 1, altitude = { 2, 9 }, yaw = false } } }
  local ground = LS.build(LS.check({ w = 140, d = 100, cells = 128, base = { kind = "hills", seed = 3, height = 14, scale = 25 } }))
  local FIELDS = { "layer", "part", "x", "y", "z", "ry", "rx", "rz", "sx", "sy", "sz", "r", "g", "b", "tx", "tz" }
  local fdiffs, fcount, ftl, ftc = 0, 0, 0, 0
  for _, gr in ipairs({ false, true }) do
    F.use_native = false
    local t0 = os.clock()
    local ia, fa = F.generate(fs, gr and ground or nil)
    local t1 = os.clock()
    F.use_native = true
    local ib, fb = F.generate(fs, gr and ground or nil)
    ftc, ftl = ftc + os.clock() - t1, ftl + t1 - t0
    if ia.n ~= ib.n or fa.count ~= fb.count then fdiffs = fdiffs + 1 end
    for i = 1, ia.n do for _, f in ipairs(FIELDS) do if ia[f][i] ~= ib[f][i] then fdiffs = fdiffs + 1 end end end
    for k2 = 1, 3 do if fa.per[k2] ~= fb.per[k2] then fdiffs = fdiffs + 1 end end
    fcount = fcount + ia.n
  end
  check(fdiffs == 0 and fcount > 10000, "foliage: the kernel's copies the Lua's, every field (" .. fcount .. " copies, " .. fdiffs .. " differ)")
  print(string.format("c2 kernels: foliage, %d copies: Lua %.1f ms, C² %.1f ms (%.1fx)", fcount, ftl * 1000, ftc * 1000, ftl / ftc))

  -- the terrain generator (plugins/terrain/gen.c) against gen.lua's Lua: the same map, to the character
  local TG = dofile("plugins/terrain/gen.lua")
  check(TG.kernel() ~= nil, "plugins/terrain/gen.c compiled")
  local tsame, ttl, ttc = 0, 0, 0
  local tsets = { {}, { seed = 123456789, w = 256, h = 256, octaves = 6, scale = 40 }, { seed = -77, w = 100, h = 37, island = false, shores = false, dry = 0.6, trees = 0.9, flowers = 0.3 } }
  for _, ts in ipairs(tsets) do
    TG.use_native = false
    local t0 = os.clock()
    local ma, ia = TG.generate(ts)
    local t1 = os.clock()
    TG.use_native = true
    local mb, ib = TG.generate(ts)
    ttc, ttl = ttc + os.clock() - t1, ttl + t1 - t0
    local ok3 = ia.land == ib.land and ia.water == ib.water and ia.trees == ib.trees and #ma.layers == #mb.layers
    for li = 1, #ma.layers do ok3 = ok3 and table.concat(ma.layers[li].rows, "\n") == table.concat(mb.layers[li].rows, "\n") end
    if ok3 then tsame = tsame + 1 end
  end
  check(tsame == #tsets, "terrain: the kernel's maps the Lua's, to the character (" .. tsame .. " of " .. #tsets .. ")")
  print(string.format("c2 kernels: terrain, 3 maps (one 256 x 256): Lua %.1f ms, C² %.1f ms (%.1fx)", ttl * 1000, ttc * 1000, ttl / ttc))

  -- flock: runtime/kernels/flock.c against flock.lua's Lua, every boid after a second's steps (bounce, wrap, a leader,
  -- predators, obstacles)
  local FL = require "flock"
  check(FL.kernel() ~= nil, "runtime/kernels/flock.c compiled")
  local fk_same, fk_n, fk_tl, fk_tc = 0, 0, 0, 0
  for _, edges in ipairs({ "bounce", "wrap" }) do
    local fd = FL.check({ count = 1500, edges = edges, leader = edges == "wrap" and 1.2 or 0, field = { w = 1600, h = 1000 } })
    local sa, sb = FL.new(fd, 99), FL.new(fd, 99)
    local fo = { goal = { 100, -50 }, leader = { -200, 80 }, predators = { { 0, 0 }, { 300, 200 } }, obstacles = { { -300, -100, 40 }, { 200, 0 } } }
    for _ = 1, 60 do
      FL.use_native = false
      local t0 = os.clock()
      FL.step(fd, sa, 1 / 60, fo)
      local t1 = os.clock()
      FL.use_native = true
      FL.step(fd, sb, 1 / 60, fo)
      fk_tc, fk_tl = fk_tc + os.clock() - t1, fk_tl + t1 - t0
    end
    local ok4 = sa.seed == sb.seed and sa.t == sb.t
    for i = 1, #sa.b do for q = 1, 5 do if sa.b[i][q] ~= sb.b[i][q] then ok4 = false end end end
    if ok4 then fk_same = fk_same + 1 end
    fk_n = fk_n + #sa.b
  end
  check(fk_same == 2, "flock: the kernel's boids the Lua's, every number (" .. fk_same .. " of 2)")
  print(string.format("c2 kernels: flock, 1500 boids: a step Lua %.2f ms, C² %.2f ms (%.1fx)", fk_tl / 120 * 1000, fk_tc / 120 * 1000, fk_tl / fk_tc))

  -- sfxr: runtime/kernels/sfxr.c against sfxr.lua's Lua, every sample of every preset and random sounds, and their PCM
  local SX = require "sfxr"
  check(SX.kernel() ~= nil, "runtime/kernels/sfxr.c compiled")
  local sx_same, sx_n, sx_tl, sx_tc, sx_all = 0, 0, 0, 0, 0
  local sounds = {}
  for i, name in ipairs(SX.PRESETS) do sounds[#sounds + 1] = SX.preset(name, i * 13) end
  for i = 1, 8 do sounds[#sounds + 1] = SX.randomize(SX.defaults(), i * 101) end
  for i, p in ipairs(sounds) do
    SX.use_native = false
    local t0 = os.clock()
    local a = SX.render(p, { noise_seed = i })
    local pa = SX.pcm16(a)
    local t1 = os.clock()
    SX.use_native = true
    local b = SX.render(p, { noise_seed = i })
    local pb = SX.pcm16(b)
    sx_tc, sx_tl = sx_tc + os.clock() - t1, sx_tl + t1 - t0
    local same = #a == #b and pa == pb
    for k2 = 1, #a do if a[k2] ~= b[k2] then same = false; break end end
    if same then sx_same = sx_same + 1 end
    sx_n, sx_all = sx_n + #a, sx_all + 1
  end
  check(sx_same == sx_all and sx_n > 100000, "sfxr: the kernel's samples the Lua's, every one (" .. sx_same .. " of " .. sx_all .. " sounds, " .. sx_n .. " samples)")
  print(string.format("c2 kernels: sfxr, %d sounds: render + pcm16 Lua %.1f ms, C² %.1f ms (%.1fx)", sx_all, sx_tl * 1000, sx_tc * 1000, sx_tl / sx_tc))
  -- a game in C² checked by Play first (compiled as '?': boot.lua's viewer_check), then built: its systems are the
  -- game file's ("c2: pong.c2 ..."), not '?.c2' (was: "?.c2: not loaded", nothing moving after an edit)
  do
    local ecs = require "ecs"
    local psrc = io.open("games/pong.c2", "rb"):read("*a")
    ecs.compile(psrc, '?', nil, 'c2')
    local pw = assert(ecs.loadscript(psrc, "pong.c2", "c2", "games/pong.c2"))()
    pw:tick("/**", 1 / 60); pw:tick("/**", 1 / 60)
    local perr = next(pw.code_err or {}) and select(2, next(pw.code_err))
    check(pw:node("/systems/ball").c.system.__c2:match("^c2: ([^\n]*)") == "pong.c2" and not perr,
      "a C² game checked by Play first, then built: its systems run (" .. tostring(perr) .. ")")
  end

  -- soundgraph: C written from each graph (runtime/soundgraph_c.lua) and paulstretch.c against the Lua, every sample:
  -- the samples' graphs, the template, a graph for every kind (its controls wired), a feedback loop, a clipped one
  local SG = require "soundgraph"
  local function sg_read(name) local fh = io.open("plugins/soundgraph/samples/" .. name, "rb"); if not fh then return nil end local b = fh:read("*a"); fh:close(); return b end
  local graphs = {}
  for _, f in ipairs({ "laser", "explosion", "bell", "robot", "pad" }) do graphs[f] = dofile("plugins/soundgraph/samples/" .. f .. ".soundgraph") end
  graphs.template = dofile("plugins/soundgraph/templates/soundgraph.soundgraph")
  local function sgg(nodes, links)
    local t = { nodes = {}, links = {} }
    for i, x in ipairs(nodes) do t.nodes[i] = { id = i, kind = x[1], data = x[2] or {} } end
    for _, l in ipairs(links) do t.links[#t.links + 1] = { from = l[1], out = "out", to = l[2], input = l[3] } end
    return t
  end
  for kind, kd in pairs(SG.KINDS) do
    if kind ~= "output" and kind ~= "sample" and kind ~= "stretch" then
      local links = { { 5, 1, "in" } }
      for x, pin in ipairs(kd.ins) do
        if pin[2] == "audio" then links[#links + 1] = { x == 1 and 2 or 6, 5, pin[1] }
        else links[#links + 1] = { pin[1] == "amp" and 4 or 3, 5, pin[1] } end
      end
      graphs["kind " .. kind] = sgg({ { "output", { length = 0.4 } }, { "osc", { wave = 3 } }, { "lfo", { rate = 3, depth = 0.5 } }, { "env" }, { kind }, { "noise", { color = 2 } } }, links)
    end
  end
  graphs.feedback = sgg({ { "output" }, { "mix" }, { "osc" }, { "delay", { time = 0.05 } } }, { { 2, 1, "in" }, { 3, 2, "a" }, { 4, 2, "b" }, { 2, 4, "in" } })
  graphs.clipped = sgg({ { "output", { volume = 1 } }, { "gain", { gain = 4 } }, { "osc", { wave = 2 } } }, { { 2, 1, "in" }, { 3, 2, "in" } })
  local names = {}
  for name in pairs(graphs) do names[#names + 1] = name end
  table.sort(names)
  for _, name in ipairs(names) do SG.render(graphs[name], nil, { read = sg_read }) end   -- (each shape compiled once: then timed)
  local sg_same, sg_tl, sg_tc, sg_bad = 0, 0, 0, nil
  for _, name in ipairs(names) do
    local t1 = os.clock(); local a, ia = SG.render(graphs[name], nil, { read = sg_read, lua = true }); sg_tl = sg_tl + os.clock() - t1
    t1 = os.clock(); local b, ib = SG.render(graphs[name], nil, { read = sg_read }); sg_tc = sg_tc + os.clock() - t1
    local same = ib.c and #a == #b and ia.peak == ib.peak and ia.clipped == ib.clipped
    for i = 1, same and #a or 0 do if a[i] ~= b[i] then same = false; break end end
    if same then sg_same = sg_same + 1 else sg_bad = sg_bad or (name .. (ib.c and "" or (": not C: " .. tostring(SG.c_why)))) end
  end
  check(sg_same == #names, "soundgraph: C from each graph, the Lua's samples, every one (" .. sg_same .. " of " .. #names .. (sg_bad and ("; " .. sg_bad) or "") .. ")")
  print(string.format("c2 kernels: soundgraph, %d graphs: Lua %.0f ms, C %.0f ms (%.1fx)", #names, sg_tl * 1000, sg_tc * 1000, sg_tl / sg_tc))
  print(string.format("c2 kernels: %d checks ok, %d failed", ok_n, fail_n))
end
