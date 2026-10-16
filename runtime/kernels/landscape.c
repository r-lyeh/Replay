// landscape.c - runtime/landscape.lua's hot loops in C, run by C² (docs/C2.md): the generator over the whole grid, the
// heights and each point's grain, the colours (a part, or all), a brush's dab. landscape.lua keeps its tables
// (Lua reads them: height_at, the ray, foliage) and copies what these change in and out of its buffers.
//
// The same numbers as the Lua, to the bit: the same operations in the same order, in doubles; Lua's % is
// floored (C's isn't, for a negative ix). A grid: nx x nz points, row by row from the back (k = j * nx + i, from 0).
// Plain C99 (any compiler's).
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

static int64_t lmod(int64_t a, int64_t m) { int64_t r = a % m; return r < 0 ? r + m : r; }   // (Lua's %)
static double hash(int64_t seed, int64_t ix, int64_t iz) {
    int64_t a = lmod(ix * 7919 + seed * 104729 + 1, 65521), b = lmod(iz * 6271 + seed * 3571 + 2, 65521);
    for (int r = 0; r < 4; r++) { a = lmod(a * a + b * 31 + 17, 65521); b = lmod(b * b + a * 47 + 29, 65521); }
    return (double)(a * 65521 + b) / (65521.0 * 65521.0);
}
static double px(int i, int n, double w) { return -w / 2 + (double)(i) * w / (n - 1); }   // (the i-th point's place, from 0)

// the generator (landscape.lua M.base_grid): base heights, every point; flat: zeros. Octave by octave as the Lua (each
// point's sum in the same order: the same numbers), each lattice corner's hash made once (a cache an octave, when the
// lattice isn't finer than the grid: else made where it's needed)
void land_base(double *out, int nx, int nz, double w, double d, int seed, double height, double scale, int octaves,
               double ridges, double sea, bool flat) {
    int n = nx * nz;
    for (int k = 0; k < n; k++) out[k] = 0;
    if (flat || height <= 0) return;
    double *xs = (double *)malloc(sizeof(double) * nx), *zs = (double *)malloc(sizeof(double) * nz);
    for (int i = 0; i < nx; i++) xs[i] = px(i, nx, w);
    for (int j = 0; j < nz; j++) zs[j] = px(j, nz, d);
    double amp = 1, tot = 0, f = 1 / scale;
    for (int o = 1; o <= octaves; o++) {
        int64_t s = seed + o * 101;
        int64_t ix0 = (int64_t)floor(xs[0] * f + 31.7), iz0 = (int64_t)floor(zs[0] * f + 17.3);
        int64_t sw = (int64_t)floor(xs[nx - 1] * f + 31.7) - ix0 + 2, sh = (int64_t)floor(zs[nz - 1] * f + 17.3) - iz0 + 2;
        double *cache = sw * sh <= 4 * (int64_t)n ? (double *)malloc(sizeof(double) * sw * sh) : NULL;
        if (cache) for (int64_t q = 0; q < sw * sh; q++) cache[q] = -1;
        for (int j = 0; j < nz; j++) {
            double z = zs[j] * f + 17.3, fz0 = floor(z), fz = z - fz0, uz = fz * fz * (3 - 2 * fz);
            int64_t iz = (int64_t)fz0;
            for (int i = 0; i < nx; i++) {
                double x = xs[i] * f + 31.7, fx0 = floor(x), fx = x - fx0, ux = fx * fx * (3 - 2 * fx);
                int64_t ix = (int64_t)fx0;
                double hv[4];
                for (int c = 0; c < 4; c++) {
                    int64_t cx = ix + (c & 1), cz = iz + (c >> 1);
                    if (cache) {
                        double *slot = &cache[(cz - iz0) * sw + (cx - ix0)];
                        if (*slot < 0) *slot = hash(s, cx, cz);
                        hv[c] = *slot;
                    } else hv[c] = hash(s, cx, cz);
                }
                double a = hv[0], b = hv[1], c = hv[2], e = hv[3];
                double v = (a + (b - a) * ux) + ((c + (e - c) * ux) - (a + (b - a) * ux)) * uz;
                if (ridges > 0) v = v * (1 - ridges) + (1 - fabs(v * 2 - 1)) * ridges;
                out[j * nx + i] = out[j * nx + i] + v * amp;
            }
        }
        free(cache);
        tot = tot + amp;
        amp = amp * 0.5; f = f * 2;
    }
    for (int k = 0; k < n; k++) {
        double v = out[k] / tot;
        v = fmax(0, fmin(1, (v - 0.2) / 0.6));
        if (sea > 0) v = fmax(0, (v - sea) / (1 - sea));
        out[k] = v * height;
    }
    free(xs); free(zs);
}

// h = base + delta, each point's grain (its colour a little off) -> the highest
double land_heights(double *h, const double *base, const double *delta, double *grain, int nx, int nz) {
    double top = 0;
    for (int j = 0; j < nz; j++)
        for (int i = 0; i < nx; i++) {
            int k = j * nx + i;
            h[k] = base[k] + delta[k];
            if (h[k] > top) top = h[k];
            grain[k] = (hash(7, i + 1, j + 1) - 0.5) * 10;   // (Lua's i, j: from 1)
        }
    return top;
}

// the colours (landscape.lua color_at), points i0..i1, j0..j1 (from 1, both in; clamped). C: low, high, rock, snow
// (r, g, b each), rock_slope, snow_at. top: what height is 1 (landscape.lua's)
void land_color(uint32_t *c, const double *h, const double *grain, int nx, int nz, double w, double d, double top,
                const double *C, int i0, int i1, int j0, int j1) {
    double sx = w / (nx - 1), sz = d / (nz - 1);
    if (i0 < 1) i0 = 1;
    if (j0 < 1) j0 = 1;
    if (i1 > nx) i1 = nx;
    if (j1 > nz) j1 = nz;
    for (int j = j0; j <= j1; j++)
        for (int i = i0; i <= i1; i++) {
            int k = (j - 1) * nx + (i - 1);
            double t = h[k] / top;
            if (t < 0) t = 0; else if (t > 1) t = 1;
            double R = C[0] + (C[3] - C[0]) * t, G = C[1] + (C[4] - C[1]) * t, B = C[2] + (C[5] - C[2]) * t;
            int a0 = i > 1 ? i - 1 : 1, a1 = i < nx ? i + 1 : nx, b0 = j > 1 ? j - 1 : 1, b1 = j < nz ? j + 1 : nz;
            double dx = (h[(j - 1) * nx + a1 - 1] - h[(j - 1) * nx + a0 - 1]) / ((a1 - a0) * sx);
            double dz = (h[(b1 - 1) * nx + i - 1] - h[(b0 - 1) * nx + i - 1]) / ((b1 - b0) * sz);
            double ny = 1 / sqrt(dx * dx + 1 + dz * dz);
            double thr = C[12] * 0.6, r = (1 - ny - thr + 0.06) / 0.06;
            if (r < 0) r = 0; else if (r > 1) r = 1;
            if (C[12] < 1 && r > 0) { R = R + (C[6] - R) * r; G = G + (C[7] - G) * r; B = B + (C[8] - B) * r; }
            if (C[13] < 1 && t > C[13]) {
                double m = fmin(1, (t - C[13]) / 0.05) * (1 - r * 0.6);
                R = R + (C[9] - R) * m; G = G + (C[10] - G) * m; B = B + (C[11] - B) * m;
            }
            double g = grain[k];
            double r8 = floor(R + g + 0.5), g8 = floor(G + g + 0.5), b8 = floor(B + g + 0.5);
            r8 = r8 < 0 ? 0 : r8 > 255 ? 255 : r8; g8 = g8 < 0 ? 0 : g8 > 255 ? 255 : g8; b8 = b8 < 0 ? 0 : b8 > 255 ? 255 : b8;
            c[k] = (uint32_t)r8 * 65536 + (uint32_t)g8 * 256 + (uint32_t)b8;
        }
}

// a dab (landscape.lua M.brush): mode 1 sculpt (rate: up a dab, strength < 0 down), 2 smooth, 3 flatten (to target),
// 4 erase (to base); falloff (1 - d²)². top[0]: the highest, raised when a point goes past it -> how many changed
int land_brush(double *h, double *delta, const double *base, int nx, int nz, double w, double d, int mode,
               double x, double z, double radius, double strength, double rate, double target, double *top) {
    double sx = w / (nx - 1), sz = d / (nz - 1);
    int i0 = (int)fmax(1, floor((x - radius + w / 2) / sx) + 1), i1 = (int)fmin(nx, ceil((x + radius + w / 2) / sx) + 1);
    int j0 = (int)fmax(1, floor((z - radius + d / 2) / sz) + 1), j1 = (int)fmin(nz, ceil((z + radius + d / 2) / sz) + 1);
    if (i0 > i1 || j0 > j1) return 0;
    int rw = i1 - i0 + 1, rh = j1 - j0 + 1;
    double *old = NULL;                            // (smoothing: the heights before this dab, in its box)
    if (mode == 2) {
        old = (double *)malloc(sizeof(double) * rw * rh);
        for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) old[(j - j0) * rw + (i - i0)] = h[(j - 1) * nx + i - 1];
    }
    int n = 0;
    for (int j = j0; j <= j1; j++)
        for (int i = i0; i <= i1; i++) {
            double pxi = -w / 2 + (double)(i - 1) * w / (nx - 1), pzj = -d / 2 + (double)(j - 1) * d / (nz - 1);
            double ddx = pxi - x, ddz = pzj - z;
            double d2 = (ddx * ddx + ddz * ddz) / (radius * radius);
            if (d2 >= 1) continue;
            double q = 1 - d2, f = q * q * strength;
            int k = (j - 1) * nx + i - 1;
            double y = h[k];
            if (mode == 1) y = y + f * rate;
            else if (mode == 2) {
                double at[5];
                int ci[5] = { i - 1, i + 1, i, i, i }, cj[5] = { j, j, j - 1, j + 1, j };
                for (int m = 0; m < 5; m++) {
                    int ii = ci[m] < 1 ? 1 : ci[m] > nx ? nx : ci[m], jj = cj[m] < 1 ? 1 : cj[m] > nz ? nz : cj[m];
                    at[m] = (ii >= i0 && ii <= i1 && jj >= j0 && jj <= j1) ? old[(jj - j0) * rw + (ii - i0)] : h[(jj - 1) * nx + ii - 1];
                }
                double avg = (at[0] + at[1] + at[2] + at[3] + at[4] * 4) / 8;
                y = y + (avg - y) * fmin(1, f * 2);
            }
            else if (mode == 3) y = y + (target - y) * fmin(1, f * 2);
            else if (mode == 4) y = y + (base[k] - y) * fmin(1, f * 2);
            if (y != h[k]) {
                h[k] = y; delta[k] = y - base[k]; n++;
                if (y > top[0]) top[0] = y;
            }
        }
    free(old);
    return n;
}
