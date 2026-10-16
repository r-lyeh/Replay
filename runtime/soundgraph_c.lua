-- soundgraph_c.lua - a .soundgraph rendered by C written from its graph (runtime/soundgraph.lua: SG.render uses
-- it when the host has C²; the same samples as the Lua, to the bit). The C depends on the graph's shape only (its
-- nodes' kinds, their wires): every setting, and what Lua works out from them, goes in as P[] (a buffer), so a
-- knob turned renders again without compiling; a wire changed compiles again (once a shape: kept).
-- What it writes follows soundgraph.lua's makers step for step, with Lua's arithmetic: x ^ y is lpow (y == 2:
-- x * x, as Lua's), a float % is lfmod, math.min / math.max are lmin / lmax (their argument order kept), the
-- tanh is soundgraph.lua's own.
--   local SGC = require "soundgraph_c"
--   SGC.available() -> the host's C² is there
--   SGC.render(SG, order, into, byid, length, ctx, pause) -> samples, info | nil, why (then: the Lua)
local M = {}
local okc, c2 = pcall(require, "c2")
local floor = math.floor
function M.available() return okc and type(c2) == "table" and c2.compile ~= nil end

local MAX_FILES = 8                                -- (Sample and Paulstretch nodes a graph: more, the Lua renders it)
local kernels = {}                                 -- (a shape's C -> its kernel; false: it didn't compile)
M.kernels = kernels

local PRELUDE = [[
#include <math.h>
static const double TAU = 6.2831853071795862;
static const double PI_ = 3.1415926535897931;
static double lmin(double a, double b) { return b < a ? b : a; }
static double lmax(double a, double b) { return a < b ? b : a; }
static double lpow(double a, double b) { return b == 2 ? a * a : pow(a, b); }
static double lfmod(double a, double b) {
    double m = fmod(a, b);
    if ((m > 0) ? b < 0 : (m < 0 && b != m)) m += b;
    return m;
}
static long long lmod(long long a, long long b) { long long m = a % b; if (m != 0 && (m ^ b) < 0) m += b; return m; }
static double ltanh(double x) {
    if (x > 20) return 1; else if (x < -20) return -1;
    double e = exp(2 * x);
    return (e - 1) / (e + 1);
}
static double wave(int kind, double ph, double duty) {
    if (kind == 1) return sin(TAU * ph);
    else if (kind == 2) return ph < duty ? 1 : -1;
    else if (kind == 3) return 2 * ph - 1;
    else return ph < 0.5 ? (4 * ph - 1) : (3 - 4 * ph);
}
static void biquad(int kind, double f, double q, double db, double *c) {
    f = lmax(10, lmin(44100 * 0.49, f));
    double w0 = TAU * f / 44100;
    double cw = cos(w0), sw = sin(w0);
    double alpha = sw / (2 * lmax(0.05, q));
    double A = lpow(10, db / 40);
    double b0, b1, b2, a0, a1, a2;
    if (kind == 1) { b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; }
    else if (kind == 2) { b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; }
    else if (kind == 3) { b0 = alpha; b1 = 0; b2 = -alpha; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; }
    else if (kind == 4) { b0 = 1; b1 = -2 * cw; b2 = 1; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; }
    else if (kind == 5) { b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A; a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A; }
    else {
        double sa = 2 * sqrt(A) * alpha;
        if (kind == 6) {
            b0 = A * ((A + 1) - (A - 1) * cw + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - sa);
            a0 = (A + 1) + (A - 1) * cw + sa; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - sa;
        } else {
            b0 = A * ((A + 1) + (A - 1) * cw + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - sa);
            a0 = (A + 1) - (A - 1) * cw + sa; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - sa;
        }
    }
    c[0] = b0 / a0; c[1] = b1 / a0; c[2] = b2 / a0; c[3] = a1 / a0; c[4] = a2 / a0;
}
static double sample_at(const double *buf, long long n, double pos) {
    double fi = floor(pos);
    long long i = (long long)fi;
    if (i + 1 > n || i < 0) return 0;
    double a = buf[i], b = i + 2 <= n ? buf[i + 1] : 0;
    return a + (b - a) * (pos - fi);
}
]]

-- each kind: its state (C declarations, n: the node's prefix), its init (state reset), its step (C statements:
-- the inputs I1.., the settings P[...] through p(name), t the time; it sets `v`), and what goes in P (Lua: from
-- soundgraph.lua's settings, as its maker works them out)
local K = {}
K.output = { step = "v = I1 * %volume;" }
K.osc = { state = "static double N_ph;", init = "N_ph = 0;",
  step = "{ double f = %freq * lpow(2, I1); N_ph = N_ph + f / 44100; N_ph = N_ph - floor(N_ph); v = wave((int)%wave, N_ph, %duty) * %level * I2; }" }
K.noise = { state = "static long long N_seed; static double N_b0, N_b1, N_b2, N_last;",
  init = "N_seed = (long long)%seed0; N_b0 = N_b1 = N_b2 = N_last = 0;",
  vals = function(p) return { seed0 = floor(p.seed) * 7919 % 2147483646 + 1 } end,
  step = [[{ N_seed = N_seed * 16807 % 2147483647;
    double white = (double)N_seed / 1073741823.5 - 1, x = white;
    if ((int)%color == 2) {
        N_b0 = 0.99765 * N_b0 + white * 0.0990460; N_b1 = 0.96300 * N_b1 + white * 0.2965164; N_b2 = 0.57000 * N_b2 + white * 1.0526913;
        x = (N_b0 + N_b1 + N_b2 + white * 0.1848) * 0.2;
    } else if ((int)%color == 3) { N_last = (N_last + 0.02 * white) / 1.02; x = N_last * 3.5; }
    v = x * %level * I1; }]] }
K.env = { state = "static int N_rel; static double N_at;", init = "N_rel = 0; N_at = 0;",
  fns = [[static double N_before(const double *P, double t) {
    double a = %attack, d = %decay, s = %sustain;
    if (t < a) return a > 0 ? t / a : 1;
    t = t - a;
    if (t < d) return 1 + (s - 1) * (d > 0 ? t / d : 1);
    return s;
}]],
  step = [[{ double h = %hold, r = %release;
    if (t < h) v = N_before(P, t);
    else {
        if (!N_rel) { N_at = N_before(P, h); N_rel = 1; }
        double u = t - h;
        v = (r <= 0 || u >= r) ? 0 : N_at * (1 - u / r);
    } }]] }
K.slide = { vals = function(p) local c = p.curve; return { k = c >= 0 and (1 + c * 4) or 1 / (1 - c * 4) } end,
  step = "{ double u = t >= %time ? 1 : t / %time; v = %from + (%to - %from) * lpow(u, %k); }" }
K.lfo = { step = "{ double ph = t * %rate; v = %offset + %depth * wave((int)%wave, ph - floor(ph), 0.5); }" }
K.number = { step = "v = %value;" }
K.gain = { step = "v = I1 * %gain * I2;" }
K.mix = { step = "v = I1 * %a + I2 * %b + I3 * %c;" }
K.ring = { step = "v = I1 * I2;" }
K.filter = { state = "static double N_c[5], N_last, N_x1, N_x2, N_y1, N_y2;",
  init = "biquad((int)%type, %cutoff, %q, %gain, N_c); N_last = 0; N_x1 = N_x2 = N_y1 = N_y2 = 0;",
  step = [[{ double mod = I2;
    if (mod != N_last) { N_last = mod; biquad((int)%type, %cutoff * lpow(2, mod), %q, %gain, N_c); }
    double x = I1;
    double y = N_c[0] * x + N_c[1] * N_x1 + N_c[2] * N_x2 - N_c[3] * N_y1 - N_c[4] * N_y2;
    if (y != y || fabs(y) > 1e6) y = 0;
    N_x2 = N_x1; N_x1 = x; N_y2 = N_y1; N_y1 = y;
    v = y; }]] }
K.delay = { state = "static double N_buf[44101]; static long long N_w;", init = "for (int k = 0; k < 44101; k++) N_buf[k] = 0; N_w = 0;",
  vals = function(p) return { n = math.max(1, floor(p.time * 44100)) } end,
  step = [[{ double x = I1, d = N_buf[N_w];
    N_buf[N_w] = x + d * %feedback;
    N_w = (N_w + 1) % (long long)%n;
    v = x * (1 - %mix) + d * %mix; }]] }
K.reverb = { state = "static double N_cb[11024], N_cs[8], N_ab[1563]; static int N_cw[8], N_aw[4];",
  init = "for (int k = 0; k < 11024; k++) N_cb[k] = 0; for (int k = 0; k < 1563; k++) N_ab[k] = 0; for (int k = 0; k < 8; k++) { N_cs[k] = 0; N_cw[k] = 0; } for (int k = 0; k < 4; k++) N_aw[k] = 0;",
  vals = function(p) return { fbk = p.room * 0.28 + 0.7, dmp = p.damp * 0.4 } end,
  step = [[{ static const int CL[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 }, CO[8] = { 0, 1116, 2304, 3581, 4937, 6359, 7850, 9407 };
    static const int AL[4] = { 556, 441, 341, 225 }, AO[4] = { 0, 556, 997, 1338 };
    double x = I1, inp = x * 0.015, out = 0, damp = %dmp, fbk = %fbk;
    for (int k = 0; k < 8; k++) {
        double *b = N_cb + CO[k];
        int w = N_cw[k];
        double y = b[w];
        N_cs[k] = y * (1 - damp) + N_cs[k] * damp;
        b[w] = inp + N_cs[k] * fbk;
        N_cw[k] = (w + 1) % CL[k];
        out = out + y;
    }
    for (int k = 0; k < 4; k++) {
        double *b = N_ab + AO[k];
        int w = N_aw[k];
        double bo = b[w], y = -out + bo;
        b[w] = out + bo * 0.5;
        N_aw[k] = (w + 1) % AL[k];
        out = y;
    }
    v = x * (1 - %mix) + out * 3 * %mix; }]] }
K.distort = { vals = function(p, SG) return { norm = 1 / SG.tanh(p.drive) } end,
  step = "{ double x = I1; v = x * (1 - %mix) + ltanh(x * %drive) * %norm * %mix; }" }
K.crush = { state = "static double N_acc, N_held;", init = "N_acc = 1; N_held = 0;",
  vals = function(p) return { steps = 2 ^ (p.bits - 1) } end,
  step = [[{ N_acc = N_acc + %rate;
    if (N_acc >= 1) { N_acc = N_acc - 1; N_held = floor(I1 * %steps + 0.5) / %steps; }
    v = N_held; }]] }
K.vocoder = { state = "static double N_B[32][14];", init = "for (int k = 0; k < 32; k++) for (int j = 5; j < 14; j++) N_B[k][j] = 0; for (int k = 0; k < (int)%bands; k++) for (int j = 0; j < 5; j++) N_B[k][j] = P[#coef + k * 5 + j];",
  vals = function(p, SG)                           -- (as MAKE.vocoder works them out: in Lua, exact)
    local n, lo, hi = p.bands, p.low, p.high
    local ratio = (hi / lo) ^ (1 / math.max(1, n - 1))
    local q = math.sqrt(ratio) / (ratio - 1) * 1.4
    local coefs = {}
    for k = 1, n do
      local b0, b1, b2, a1, a2 = SG.biquad(3, lo * ratio ^ (k - 1), q, 0)
      for _, c in ipairs({ b0, b1, b2, a1, a2 }) do coefs[#coefs + 1] = c end
    end
    return { rel = math.exp(-1 / (p.release * 44100)), att = math.exp(-1 / (0.002 * 44100)), coef = coefs }
  end,
  step = [[{ double c = I1, m = I2, out = 0, att = %att, rel = %rel;
    for (int k = 0; k < (int)%bands; k++) {
        double *B = N_B[k];
        double b0 = B[0], b1 = B[1], b2 = B[2], a1 = B[3], a2 = B[4];
        double yc = b0 * c + b1 * B[5] + b2 * B[6] - a1 * B[7] - a2 * B[8];
        B[6] = B[5]; B[5] = c; B[8] = B[7]; B[7] = yc;
        double ym = b0 * m + b1 * B[9] + b2 * B[10] - a1 * B[11] - a2 * B[12];
        B[10] = B[9]; B[9] = m; B[12] = B[11]; B[11] = ym;
        double e = fabs(ym), env = B[13];
        if (e > env) env = att * env + (1 - att) * e; else env = rel * env + (1 - rel) * e;
        B[13] = env;
        out = out + yc * env;
    }
    v = out * %gain * 8; }]] }
K.sample = { state = "static double N_pos;", init = "N_pos = %pos0;", file = true,
  vals = function(p) return { pos0 = floor(p.start * 44100) } end,
  step = [[{ long long n = (long long)%len;
    if (n == 0) v = 0;
    else {
        if (N_pos >= n && (int)%loop == 2) N_pos = lfmod(N_pos, (double)n);
        if (N_pos >= n) v = 0;
        else { double s = sample_at(F, n, N_pos); N_pos = N_pos + %speed; v = s * %level * I1; }
    } }]] }
K.stretch = { state = "static long long N_x;", init = "N_x = 0;", file = true,
  step = "{ N_x = N_x + 1; v = (N_x <= (long long)%len ? F[N_x - 1] : 0) * %level; }" }
K.chorus = { state = "static double N_buf[2207]; static long long N_w;", init = "for (int k = 0; k < 2207; k++) N_buf[k] = 0; N_w = 0;",
  vals = function(p) return { dep = p.depth / 1000 * 44100, base = 0.015 * 44100 } end,
  step = [[{ const long long NN = 2207;
    double x = I1, wet = 0;
    N_buf[lmod(N_w, NN)] = x;
    for (int k = 0; k <= 2; k++) {
        double d = %base + %dep * (0.5 + 0.5 * sin(TAU * (%rate * t + (double)k / 3)));
        double r = (double)N_w - d, fi = floor(r);
        long long i0 = (long long)fi;
        double f = r - fi;
        double a = N_buf[lmod(i0, NN)], b = N_buf[lmod(i0 + 1, NN)];
        wet = wet + a + (b - a) * f;
    }
    N_w = N_w + 1;
    v = x * (1 - %mix) + wet / 3 * %mix * 1.2; }]] }
K.flanger = { state = "static double N_buf[884]; static long long N_w;", init = "for (int k = 0; k < 884; k++) N_buf[k] = 0; N_w = 0;",
  vals = function(p) return { dep = p.depth / 1000 * 44100 } end,
  step = [[{ const long long NN = 884;
    double x = I1;
    double d = 1 + %dep * (0.5 + 0.5 * sin(TAU * %rate * t));
    double r = (double)N_w - d, fi = floor(r);
    long long i0 = (long long)fi;
    double f = r - fi;
    double a = N_buf[lmod(i0, NN)], b = N_buf[lmod(i0 + 1, NN)];
    double y = a + (b - a) * f;
    N_buf[lmod(N_w, NN)] = x + y * %feedback;
    N_w = N_w + 1;
    v = x * (1 - %mix) + y * %mix; }]] }
K.phaser = { state = "static double N_x1[12], N_y1[12], N_last;", init = "for (int k = 0; k < 12; k++) N_x1[k] = N_y1[k] = 0; N_last = 0;",
  step = [[{ double lo = %low, hi = %high;
    double f = lo * lpow(hi / lo, 0.5 + 0.5 * sin(TAU * %rate * t));
    double tn = tan(PI_ * lmin(f, 44100 * 0.45) / 44100);
    double a = (tn - 1) / (tn + 1);
    double x = I1 + N_last * %feedback;
    for (int k = 0; k < (int)%stages; k++) {
        double y = a * x + N_x1[k] - a * N_y1[k];
        N_x1[k] = x; N_y1[k] = y;
        x = y;
    }
    N_last = x;
    v = I1 * (1 - %mix) + x * %mix; }]] }
K.compress = { state = "static double N_env;", init = "N_env = 0;",
  vals = function(p) return { att = math.exp(-1 / (p.attack * 44100)), rel = math.exp(-1 / (p.release * 44100)) } end,
  step = [[{ double x = I1, e = fabs(x);
    if (e > N_env) N_env = %att * N_env + (1 - %att) * e; else N_env = %rel * N_env + (1 - %rel) * e;
    double db = N_env > 1e-6 ? 20 * log(N_env) / log(10) : -120;
    double gr = db > %threshold ? (db - %threshold) * (1 - 1 / %ratio) : 0;
    v = x * lpow(10, (%makeup - gr) / 20); }]] }

-- the graph's C and its P[] (values in order); files: the Sample / Paulstretch nodes' samples (buffers)
local function generate(SG, order, into, byid, length, ctx)
  local P, files = {}, {}
  local idx = {}                                   -- (a node -> its index in order)
  for j, n in ipairs(order) do idx[n] = j end
  local state, init, fns, steps = {}, {}, {}, {}
  for j, n in ipairs(order) do
    local k, gen = SG.KINDS[n.kind], K[n.kind]
    if not gen then return nil, "no C for " .. n.kind end
    local p = SG.settings(n)
    local slot = {}                                -- (a name -> its index in P)
    local function put(name, val)
      if type(val) == "table" then                 -- (a list: its first index)
        slot[name] = #P
        for _, x in ipairs(val) do P[#P + 1] = x end
      else slot[name] = #P; P[#P + 1] = tonumber(val) or 0 end
    end
    local function each(t, f)                      -- (by name: the same C for the same shape, every time)
      local names = {}
      for name in pairs(t) do names[#names + 1] = name end
      table.sort(names)
      for _, name in ipairs(names) do f(name, t[name]) end
    end
    each(p, function(name, val) if type(val) == "number" then put(name, val) end end)
    if gen.vals then each(gen.vals(p, SG), put) end
    local F = ""
    if gen.file then                               -- (its samples, as MAKE.sample / MAKE.stretch get them)
      local buf
      if n.kind == "sample" then buf = ctx.load(p.file) or {}
      else
        local src = ctx.load(p.file) or {}
        buf = #src > 0 and SG.paulstretch(src, p.stretch, p.window, ctx.length, ctx.pause, nil, ctx.lua) or {}
      end
      if #files >= MAX_FILES then return nil, "more than " .. MAX_FILES .. " Sample / Paulstretch nodes" end
      files[#files + 1] = buf
      put("len", #buf)
      F = "F" .. (#files - 1)
    end
    local pre = "n" .. j
    local function fill(text)
      text = text:gsub("%%(%a[%w]*)", function(name)
        if slot[name] == nil then error("soundgraph_c: " .. n.kind .. ": no setting " .. name) end
        return "P[" .. slot[name] .. "]"
      end)
      text = text:gsub("#(%a[%w]*)", function(name) return tostring(slot[name]) end)   -- (#name: its index in P)
      text = text:gsub("N_", pre .. "_")
      text = text:gsub("%f[%w]F%f[^%w]", F ~= "" and F or "F")
      for x, pin in ipairs(k.ins) do                -- (an input: the node it's wired to, its value now (or a sample
        local l = into[n.id] and into[n.id][pin[1]]  --  late, wired back); unwired, its default)
        local src = l and byid[l.from]
        local expr = src and idx[src] and ("v" .. idx[src]) or string.format("%.17g", pin[3] or 0)
        if not expr:find("[%.ev]") then expr = expr .. ".0" end
        text = text:gsub("I" .. x .. "%f[^%w]", "(" .. expr .. ")")
      end
      return text
    end
    if gen.state then state[#state + 1] = fill(gen.state) end
    if gen.init then init[#init + 1] = "    " .. fill(gen.init) end
    if gen.fns then fns[#fns + 1] = fill(gen.fns) end
    steps[#steps + 1] = "        { double v; " .. fill(gen.step) .. " if (v != v) v = 0; v" .. j .. " = v; }"
  end
  local vdecl = {}
  for j = 1, #order do vdecl[#vdecl + 1] = "v" .. j end
  local fparams = {}
  for f = 0, MAX_FILES - 1 do fparams[#fparams + 1] = "const double *F" .. f end
  local src = table.concat({
    PRELUDE,
    "static double " .. table.concat(vdecl, ", ") .. ";",
    table.concat(state, "\n"),
    table.concat(fns, "\n"),
    "static double peak_; static long long clipped_;",
    "void sg_init(const double *P) {",
    "    " .. table.concat(vdecl, " = ") .. " = 0; peak_ = 0; clipped_ = 0;",
    table.concat(init, "\n"),
    "}",
    -- samples [from, to) (0-based) of N into out (out[i - from]); stats: peak, clipped so far
    "void sg_render(const double *P, double *out, int from, int to, int N, " .. table.concat(fparams, ", ") .. ", double *stats) {",
    "    int fade = (int)floor(0.004 * 44100);",
    "    for (int i = from; i < to; i++) {",
    "        int x = i + 1;",
    "        double t = (double)i / 44100;",
    table.concat(steps, "\n"),
    "        double v = v" .. #order .. ";",
    "        if (v > 0.98 || v < -0.98) { clipped_ = clipped_ + 1; v = ltanh(v); }",
    "        if (x > N - fade) v = v * (double)(N - x) / fade;",
    "        if (fabs(v) > peak_) peak_ = fabs(v);",
    "        out[i - from] = v;",
    "    }",
    "    stats[0] = peak_; stats[1] = (double)clipped_;",
    "}",
  }, "\n")
  return src, P, files
end
M.generate = generate

-- render: as SG.render's loop, in C. -> samples, info | nil, why
function M.render(SG, order, into, byid, length, ctx, pause)
  if not M.available() then return nil, "no C²" end
  local ok, src, P, files = pcall(generate, SG, order, into, byid, length, ctx)
  if not ok then return nil, src end
  if not src then return nil, P end
  local k = kernels[src]
  if k == nil then
    local err
    k, err = c2.compile(src, "soundgraph.c")
    if not k then kernels[src] = false; return nil, "soundgraph.c: " .. tostring(err) end
    kernels[src] = k
  end
  if not k then return nil, "soundgraph.c didn't compile" end
  local pb = c2.buffer("double", math.max(1, #P))
  pb:from(P)
  local fb = {}
  for f = 1, MAX_FILES do
    local b = files[f]
    if b and #b > 0 then fb[f] = c2.buffer("double", #b); fb[f]:from(b) end
  end
  local N = length
  local CH = 4096                                  -- (a chunk, then pause(): the editor renders in a thread)
  local out, s = c2.buffer("double", CH), {}
  local stats = c2.buffer("double", 2)
  k.sg_init(pb)
  for from = 0, N - 1, CH do
    local to = math.min(N, from + CH)
    k.sg_render(pb, out, from, to, N, fb[1], fb[2], fb[3], fb[4], fb[5], fb[6], fb[7], fb[8], stats)
    out:to(s, 1, to - from, from + 1)
    if pause and to < N then pause() end
  end
  return s, { peak = stats[1], clipped = floor(stats[2]), nodes = #order, c = true }
end
return M
