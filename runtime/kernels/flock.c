// flock.c - runtime/flock.lua's step in C, run by C² (docs/C2.md): every boid's neighbours (a grid of cells),
// the rules, the move. flock.lua keeps the boids in its tables (the world's state) and copies them in and out of
// a buffer; a step with opts.solid (a Lua function) stays Lua's. The same numbers as the Lua, to the bit: the same
// neighbours in the same order, the same sums, Lua 5.4's float % (libm's sqrt, cos, sin, fmod: the host's, as
// Lua's math). Plain C99 (any compiler's).
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

static const double PI = 3.141592653589793;

// the settings (flock.lua's flock_params: D[...]); a boid: 5 doubles (x, y, vx, vy, its shade)
enum { D_RADIUS, D_SEP, D_SEP_R, D_ALIGN, D_COHESION, D_WANDER, D_AVOID, D_FLEE, D_FLEE_R, D_MIN, D_MAX, D_FORCE, D_W, D_H,
       D_EDGES, D_COUNT };                         // (D_EDGES: 1 bounce, 2 wrap, 0 neither)

typedef struct { double fx, fy, speed, vx, vy; } Steer;
static void steer(Steer *s, double tx, double ty, double w) {   // towards a direction (any length), weight w
    double l = sqrt(tx * tx + ty * ty);
    if (l == 0 || w == 0) return;
    double dvx = tx / l * s->speed - s->vx, dvy = ty / l * s->speed - s->vy;
    s->fx = s->fx + dvx * w; s->fy = s->fy + dvy * w;
}
static double lua_fmod1(double a) { double m = fmod(a, 1.0); if (m < 0) m += 1; return m; }   // (Lua 5.4's a % 1)

typedef struct { int64_t key; int head; } Cell;
static unsigned cell_at(const Cell *c, unsigned hn, int64_t key) {
    unsigned s = (unsigned)(((uint64_t)key * 0x9E3779B97F4A7C15ULL) >> 40) & (hn - 1);
    while (c[s].head >= 0 && c[s].key != key) s = (s + 1) & (hn - 1);
    return s;
}

// one step of dt (0 < dt <= 1/20; t: the flock's time after it). b: n boids; seed[0]: the random stream's state (in,
// out). pred: np predators (x, y); obs: no obstacles (x, y, r); target: x, y, its weight (0: none) -> 1 (0: out of memory)
int flock_step(double *b, int n, const double *D, double dt, double t, double *seed, const double *pred, int np,
               const double *obs, int no, const double *target) {
    double cell = fmax(8, D[D_RADIUS]);
    unsigned hn = 64;
    while (hn < (unsigned)n * 2) hn *= 2;
    Cell *cells = (Cell *)malloc(sizeof(Cell) * hn);
    int *next = (int *)malloc(sizeof(int) * (n > 0 ? n : 1));
    double *acc = (double *)malloc(sizeof(double) * 2 * (n > 0 ? n : 1));
    if (!cells || !next || !acc) { free(cells); free(next); free(acc); return 0; }
    for (unsigned i = 0; i < hn; i++) cells[i].head = -1;
    for (int i = n - 1; i >= 0; i--) {             // (each cell's boids in order: added from the last, at the head)
        int64_t key = (int64_t)floor(b[i * 5] / cell) * 1048576 + (int64_t)floor(b[i * 5 + 1] / cell);
        unsigned s = cell_at(cells, hn, key);
        cells[s].key = key; next[i] = cells[s].head; cells[s].head = i;
    }
    double R2 = D[D_RADIUS] * D[D_RADIUS], SR = D[D_SEP_R], SR2 = SR * SR;
    double W = D[D_W] / 2, H = D[D_H] / 2;
    int64_t sd = (int64_t)seed[0];
    for (int i = 0; i < n; i++) {
        double *bi = b + i * 5;
        double x = bi[0], y = bi[1];
        int64_t cx = (int64_t)floor(x / cell), cy = (int64_t)floor(y / cell);
        int nn = 0, ns = 0;
        double ax = 0, ay = 0, mx = 0, my = 0, sx = 0, sy = 0;
        for (int64_t gy = cy - 1; gy <= cy + 1; gy++)
            for (int64_t gx = cx - 1; gx <= cx + 1; gx++) {
                unsigned s = cell_at(cells, hn, gx * 1048576 + gy);
                for (int j = cells[s].head; j >= 0; j = next[j]) {
                    if (j == i) continue;
                    const double *o = b + j * 5;
                    double dx = o[0] - x, dy = o[1] - y, d2 = dx * dx + dy * dy;
                    if (d2 < R2) {
                        nn++;
                        ax = ax + o[2]; ay = ay + o[3];
                        mx = mx + o[0]; my = my + o[1];
                        if (d2 < SR2 && d2 > 0) {
                            double l = sqrt(d2);
                            sx = sx - dx / l * (1 - l / SR); sy = sy - dy / l * (1 - l / SR);
                            ns++;
                        }
                    }
                }
            }
        Steer st = { 0, 0, D[D_MAX], bi[2], bi[3] };
        if (nn > 0) {
            steer(&st, ax / nn, ay / nn, D[D_ALIGN]);
            steer(&st, mx / nn - x, my / nn - y, D[D_COHESION]);
        }
        if (ns > 0) steer(&st, sx, sy, D[D_SEP] * 1.5);
        if (target[2] > 0) steer(&st, target[0] - x, target[1] - y, target[2]);
        if (D[D_WANDER] > 0) {                     // (a slowly turning random pull)
            sd = (sd * 16807) % 2147483647;
            bi[4] = lua_fmod1(bi[4] + ((double)sd / 2147483647.0 - 0.5) * 0.6 * dt * 4);
            double a = bi[4] * 2 * PI + t * 0.5;
            steer(&st, cos(a), sin(a), D[D_WANDER] * 0.5);
        }
        for (int k = 0; k < np; k++) {             // flee
            double dx = x - pred[k * 2], dy = y - pred[k * 2 + 1], d2 = dx * dx + dy * dy;
            if (d2 < D[D_FLEE_R] * D[D_FLEE_R]) {
                double kk = 1 - sqrt(d2) / D[D_FLEE_R];
                steer(&st, dx, dy, D[D_FLEE] * kk * 2);
            }
        }
        for (int k = 0; k < no; k++) {             // circles: pushed off their edge, and round them
            double dx = x - obs[k * 3], dy = y - obs[k * 3 + 1], l = sqrt(dx * dx + dy * dy);
            double r = obs[k * 3 + 2] + SR;
            if (l < r * 1.6 && l > 0) steer(&st, dx, dy, D[D_AVOID] * (1 - (l - r) / (r * 0.6)));
        }
        if (D[D_EDGES] == 1) {                     // the field's edges: turned back before them
            double m = D[D_RADIUS];
            if (x < -W + m) steer(&st, 1, 0, D[D_AVOID] * (1 - (x + W) / m));
            if (x > W - m) steer(&st, -1, 0, D[D_AVOID] * (1 - (W - x) / m));
            if (y < -H + m) steer(&st, 0, 1, D[D_AVOID] * (1 - (y + H) / m));
            if (y > H - m) steer(&st, 0, -1, D[D_AVOID] * (1 - (H - y) / m));
        }
        double l = sqrt(st.fx * st.fx + st.fy * st.fy), m = D[D_FORCE];
        if (l > m && l > 0) { acc[i * 2] = st.fx / l * m; acc[i * 2 + 1] = st.fy / l * m; }
        else { acc[i * 2] = st.fx; acc[i * 2 + 1] = st.fy; }
    }
    seed[0] = (double)sd;
    for (int i = 0; i < n; i++) {
        double *bi = b + i * 5;
        double vx = bi[2] + acc[i * 2] * dt, vy = bi[3] + acc[i * 2 + 1] * dt;
        double l = sqrt(vx * vx + vy * vy);
        if (l > D[D_MAX]) { vx = vx / l * D[D_MAX]; vy = vy / l * D[D_MAX]; }
        else if (l < D[D_MIN] && l > 0) { vx = vx / l * D[D_MIN]; vy = vy / l * D[D_MIN]; }
        double nx = bi[0] + vx * dt, ny = bi[1] + vy * dt;
        if (D[D_EDGES] == 2) {
            if (nx < -W) nx = nx + 2 * W; else if (nx > W) nx = nx - 2 * W;
            if (ny < -H) ny = ny + 2 * H; else if (ny > H) ny = ny - 2 * H;
        } else {
            if (nx < -W) { nx = -W; vx = fabs(vx); } else if (nx > W) { nx = W; vx = -fabs(vx); }
            if (ny < -H) { ny = -H; vy = fabs(vy); } else if (ny > H) { ny = H; vy = -fabs(vy); }
        }
        bi[0] = nx; bi[1] = ny; bi[2] = vx; bi[3] = vy;
    }
    free(cells); free(next); free(acc);
    return 1;
}
