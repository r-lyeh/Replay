// foliage.c - runtime/foliage.lua's scatter in C, run by C² (docs/C2.md): a layer's copies (where, turned, leaning,
// sized, shaded, which variant), on a landscape's heights when there is one. foliage.lua keeps the settings,
// the meshes and the brush, and copies these columns into its tables. The same numbers as the Lua, to the bit:
// the same random streams, the same noise, the same sums in the same order (libm's cos, sin, atan2, asin: the
// host's, as Lua's math). Plain C99 (any compiler's).
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

static const double PI = 3.141592653589793;

// what a layer is (foliage.lua's fol_params: P[...]), and what each copy gets (a column each: out[c * cap + n])
enum { P_W, P_D, P_Y, P_SINK, P_TILT, P_SHADE, P_R, P_G, P_B, P_SX, P_SY, P_SZ, P_K0, P_K1, P_YAW, P_CLUSTER, P_CLUMP,
       P_SPACING, P_DENSITY, P_MAX, P_ROOM, P_NV, P_ALIGN, P_SMIN, P_SMAX, P_ALT, P_ALT0, P_ALT1, P_SEED_R, P_SEED_N,
       P_SEED_P, P_COUNT };
enum { C_X, C_Y, C_Z, C_RY, C_RX, C_RZ, C_SX, C_SY, C_SZ, C_R, C_G, C_B, C_TX, C_TZ, C_V, C_COUNT };

static int64_t lmod(int64_t a, int64_t m) { int64_t r = a % m; return r < 0 ? r + m : r; }   // (Lua's %)
static double rad(double d) { return d * (PI / 180.0); }

typedef struct { int64_t x; } Rng;                 // Park-Miller (foliage.lua's rng)
static Rng rng(int64_t seed) { Rng r; r.x = lmod(seed, 2147483646) + 1; return r; }
static double rnd(Rng *r) { r->x = (r->x * 16807) % 2147483647; return (double)(r->x - 1) / 2147483646.0; }

static double lattice(int64_t seed, int64_t ix, int64_t iy) {
    int64_t h = lmod(lmod(ix, 65536) * 7919 + lmod(iy, 65536) * 104729 + lmod(seed, 100000) * 31 + 1, 2147483647);
    for (int k = 0; k < 3; k++) h = (h * 16807) % 2147483647;
    return (double)h / 2147483647.0;
}
static double noise2(int64_t seed, double x, double y) {   // value noise 0..1 (foliage.lua's noise2)
    double fx0 = floor(x), fy0 = floor(y);
    int64_t ix = (int64_t)fx0, iy = (int64_t)fy0;
    double fx = x - fx0, fy = y - fy0;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    double a = lattice(seed, ix, iy), b = lattice(seed, ix + 1, iy);
    double c = lattice(seed, ix, iy + 1), d = lattice(seed, ix + 1, iy + 1);
    double top = a + (b - a) * fx, bot = c + (d - c) * fx;
    return top + (bot - top) * fy;
}

typedef struct { const double *h; int nx, nz; double w, d; } Land;
static double height_at(const Land *L, double x, double z) {   // (landscape.lua's height_at)
    double fx = (x + L->w / 2) / L->w * (L->nx - 1), fz = (z + L->d / 2) / L->d * (L->nz - 1);
    fx = fmax(0, fmin(L->nx - 1, fx)); fz = fmax(0, fmin(L->nz - 1, fz));
    int i = (int)fmin(L->nx - 2, floor(fx)), j = (int)fmin(L->nz - 2, floor(fz));
    double tx = fx - i, tz = fz - j;
    const double *h = L->h;
    int nx = L->nx;
    double a = h[j * nx + i], b = h[j * nx + i + 1], c = h[(j + 1) * nx + i], d = h[(j + 1) * nx + i + 1];
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * tz;
}
static void normal_at(const Land *L, double x, double z, double *nx, double *ny, double *nz) {
    double e = fmin(L->w / (L->nx - 1), L->d / (L->nz - 1));
    double dx = (height_at(L, x + e, z) - height_at(L, x - e, z)) / (2 * e);
    double dz = (height_at(L, x, z + e) - height_at(L, x, z - e)) / (2 * e);
    double l = sqrt(dx * dx + 1 + dz * dz);
    *nx = -dx / l; *ny = 1 / l; *nz = -dz / l;
}
static void lean(double nx, double ny, double nz, double a, double ry, double *rx, double *rz) {   // (foliage.lua's lean)
    if (a <= 0) { *rx = 0; *rz = 0; return; }
    nx = nx * a; ny = 1 + (ny - 1) * a; nz = nz * a;
    double l = sqrt(nx * nx + ny * ny + nz * nz);
    nx = nx / l; ny = ny / l; nz = nz / l;
    double cy = cos(ry), sy = sin(ry);
    double ux = cy * nx - sy * nz, uy = ny, uz = sy * nx + cy * nz;
    *rx = atan2(uz, uy);
    *rz = asin(fmax(-1, fmin(1, -ux)));
}

typedef struct { const double *P; const Land *land; double *out; int cap; } Put;
// a copy at x, z (foliage.lua's put): row n of out; false where its rules say it doesn't grow (the randoms drawn all the same)
static bool put(const Put *p, int n, Rng *rand, double x, double z, double ry, double k) {
    const double *P = p->P;
    double *o = p->out;
    int cap = p->cap;
    o[C_X * cap + n] = x; o[C_Z * cap + n] = z;
    o[C_Y * cap + n] = P[P_Y] - P[P_SINK];
    o[C_RY * cap + n] = ry;
    double t = rad(P[P_TILT]) * rnd(rand);
    double a = rnd(rand) * PI * 2;
    double rx = t * cos(a), rz = t * sin(a);
    o[C_TX * cap + n] = rx; o[C_TZ * cap + n] = rz;
    bool ok = true;
    if (p->land) {
        double gy = height_at(p->land, x, z), gx, gny, gz, lx, lz;
        normal_at(p->land, x, z, &gx, &gny, &gz);
        if (gny < P[P_SMIN] - 1e-9 || gny > P[P_SMAX] + 1e-9) ok = false;
        if (P[P_ALT] != 0 && (gy < P[P_ALT0] || gy > P[P_ALT1])) ok = false;
        o[C_Y * cap + n] = P[P_Y] + gy - P[P_SINK];
        lean(gx, gny, gz, P[P_ALIGN], ry, &lx, &lz);
        rx = rx + lx; rz = rz + lz;
    }
    o[C_RX * cap + n] = rx; o[C_RZ * cap + n] = rz;
    o[C_SX * cap + n] = P[P_SX] * k; o[C_SY * cap + n] = P[P_SY] * k; o[C_SZ * cap + n] = P[P_SZ] * k;
    double sh = 1 + (rnd(rand) * 2 - 1) * P[P_SHADE];
    o[C_R * cap + n] = fmin(1, P[P_R] / 255 * sh);
    o[C_G * cap + n] = fmin(1, P[P_G] / 255 * sh);
    o[C_B * cap + n] = fmin(1, P[P_B] / 255 * sh);
    int nv = (int)P[P_NV];
    o[C_V * cap + n] = 0;
    if (nv > 1) o[C_V * cap + n] = (double)((int64_t)floor(rnd(rand) * nv) % nv);
    return ok;
}

typedef struct { int64_t key; int head; } Slot;    // (spacing: copies by cell, a hash of cells, each a list)

// a layer's copies into out (C_COUNT columns of cap) -> how many. mask: mn x mn digits 0..9 (NULL: everywhere);
// pts: npts copies put by hand (x, z, yaw, scale each); h: the ground's heights, nx x nz over lw x ld (NULL: flat)
int fol_layer(double *out, int cap, const double *P, const uint8_t *mask, int mn, const double *pts, int npts,
              const double *h, int nx, int nz, double lw, double ld) {
    Land land = { h, nx, nz, lw, ld };
    Put p = { P, h ? &land : NULL, out, cap };
    double sw = P[P_W], sd = P[P_D];
    double *g = NULL, mean = 1;
    if (mask && mn > 0) {                          // (its 0..1 grid, and its mean: summed as the Lua does)
        g = (double *)malloc(sizeof(double) * mn * mn);
        if (!g) return 0;
        double sum = 0;
        for (int r = 0; r < mn; r++) for (int c = 0; c < mn; c++) { double v = (double)(mask[r * mn + c] - 48) / 9; g[r * mn + c] = v; sum = sum + v; }
        mean = sum / (mn * mn);
    }
    double wantd = floor(P[P_DENSITY] * sw * sd * mean + 0.5);
    if (wantd > P[P_MAX]) wantd = P[P_MAX];
    if (wantd > P[P_ROOM]) wantd = P[P_ROOM];
    int want = (int)wantd, made = 0, tries = 0;
    if (want > cap) want = cap;
    Rng rand = rng((int64_t)P[P_SEED_R]);
    int64_t nseed = (int64_t)P[P_SEED_N];
    double cell = P[P_SPACING], cluster = P[P_CLUSTER], clump = P[P_CLUMP];
    int hn = 0;
    Slot *slots = NULL;
    int *next = NULL;
    double *px = NULL, *pz = NULL;
    if (cell > 0 && want > 0) {
        hn = 64;
        while (hn < want * 2) hn *= 2;
        slots = (Slot *)malloc(sizeof(Slot) * hn);
        next = (int *)malloc(sizeof(int) * want); px = (double *)malloc(sizeof(double) * want); pz = (double *)malloc(sizeof(double) * want);
        if (!slots || !next || !px || !pz) { free(slots); free(next); free(px); free(pz); free(g); return 0; }
        for (int i = 0; i < hn; i++) slots[i].head = -1;
    }
    while (made < want && tries < want * 6 + 16) {
        tries++;
        double x = (rnd(&rand) - 0.5) * sw, z = (rnd(&rand) - 0.5) * sd;
        bool keep = true;
        if (g) {                                   // (painted away: the mask there, bilinear)
            double fx = (x / sw + 0.5) * mn + 0.5, fz = (z / sd + 0.5) * mn + 0.5;
            double cx = floor(fx), cz = floor(fz), tx = fx - cx, tz = fz - cz;
            int c0 = (int)cx, r0 = (int)cz, at[4];
            for (int q = 0; q < 4; q++) {
                int c = c0 + (q & 1), r = r0 + (q >> 1);
                c = c < 1 ? 1 : c > mn ? mn : c;
                r = r < 1 ? 1 : r > mn ? mn : r;
                at[q] = (r - 1) * mn + (c - 1);
            }
            double a = g[at[0]], b = g[at[1]], c = g[at[2]], d = g[at[3]];
            double top = a + (b - a) * tx, bot = c + (d - c) * tx;
            if (rnd(&rand) >= top + (bot - top) * tz) keep = false;
        }
        if (keep && cluster > 0) {                 // (in clumps: the noise there against a threshold)
            double v = noise2(nseed, x / clump + 1000, z / clump + 1000);
            if (v < cluster * 0.85) keep = false;
        }
        if (keep && cell > 0) {                    // (spacing: the neighbouring cells' copies)
            int64_t gx = (int64_t)floor(x / cell), gz = (int64_t)floor(z / cell);
            for (int64_t ax = gx - 1; ax <= gx + 1 && keep; ax++)
                for (int64_t az = gz - 1; az <= gz + 1 && keep; az++) {
                    int64_t key = ax * 65536 + az;
                    unsigned s = (unsigned)(((uint64_t)key * 0x9E3779B97F4A7C15ULL) >> 40) & (unsigned)(hn - 1);
                    while (slots[s].head >= 0 && slots[s].key != key) s = (s + 1) & (unsigned)(hn - 1);
                    for (int q = slots[s].head; q >= 0; q = next[q])
                        if ((px[q] - x) * (px[q] - x) + (pz[q] - z) * (pz[q] - z) < cell * cell) keep = false;
                }
        }
        if (!keep) continue;
        double k = P[P_K0] + (P[P_K1] - P[P_K0]) * rnd(&rand);
        double ry = P[P_YAW] != 0 ? rnd(&rand) * PI * 2 : 0;
        if (!put(&p, made, &rand, x, z, ry, k)) continue;
        if (cell > 0) {
            int64_t key = (int64_t)floor(x / cell) * 65536 + (int64_t)floor(z / cell);
            unsigned s = (unsigned)(((uint64_t)key * 0x9E3779B97F4A7C15ULL) >> 40) & (unsigned)(hn - 1);
            while (slots[s].head >= 0 && slots[s].key != key) s = (s + 1) & (unsigned)(hn - 1);
            slots[s].key = key;
            px[made] = x; pz[made] = z; next[made] = slots[s].head; slots[s].head = made;
        }
        made++;
    }
    free(slots); free(next); free(px); free(pz); free(g);
    if (npts > 0) {                                // (put by hand: their own random stream, the scatter's unchanged)
        Rng pr = rng((int64_t)P[P_SEED_P]);
        for (int i = 0; i < npts; i++) {
            if (made >= P[P_ROOM] || made >= cap) break;
            const double *q = pts + i * 4;
            if (put(&p, made, &pr, q[0], q[1], q[2], q[3])) made++;
        }
    }
    return made;
}
