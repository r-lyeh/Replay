// path.c - runtime/path.lua's searches in C, run by C² (docs/C2.md): A* on a grid (4 or 8 ways, no cutting
// corners, costs per cell), jump point search, a flow field. path.lua calls these for a baked grid (path.bake:
// its walls in a u8 buffer, its costs in a double buffer) and keeps the rest. The same answers as the Lua, to
// the bit: the same heap (ties broken the same way), the same sums in doubles, the same order of neighbours.
// Plain C99 (any compiler's).
//
// A grid: w x h cells, i = y * w + x (from 0); solid[i] != 0: a wall; cost[i]: how dear (NULL: 1 each). Outside: walls.
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

static const double SQ2 = 1.4142135623730951;     // (sqrt(2), as Lua's math.sqrt(2))
#define NAN_ NAN                                   // (not reached yet: NaN, as Lua's nil)
static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, DY[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

typedef struct { int n, cap; double *k; int *v; } Heap;   // (1-based, as path.lua's)
static bool push(Heap *h, double k, int v) {
    if (h->n + 2 > h->cap) {
        int c = h->cap ? h->cap * 2 : 1024;
        double *nk = (double *)realloc(h->k, sizeof(double) * c);
        if (!nk) return false;
        h->k = nk;
        int *nv = (int *)realloc(h->v, sizeof(int) * c);
        if (!nv) return false;
        h->v = nv; h->cap = c;
    }
    int n = ++h->n;
    while (n > 1) {
        int p = n / 2;
        if (h->k[p] <= k) break;
        h->k[n] = h->k[p]; h->v[n] = h->v[p];
        n = p;
    }
    h->k[n] = k; h->v[n] = v;
    return true;
}
static int pop(Heap *h, double *key) {
    int n = h->n, top = h->v[1];
    double lk = h->k[n];
    int lv = h->v[n];
    if (key) *key = h->k[1];
    h->n = --n;
    int i = 1;
    for (;;) {
        int c = i * 2;
        if (c > n) break;
        if (c < n && h->k[c + 1] < h->k[c]) c++;
        if (h->k[c] >= lk) break;
        h->k[i] = h->k[c]; h->v[i] = h->v[c];
        i = c;
    }
    if (n > 0) { h->k[i] = lk; h->v[i] = lv; }
    return top;
}

typedef struct { const uint8_t *solid; int w, h; } Grid;
static bool blocked(const Grid *g, int x, int y) { return x < 0 || y < 0 || x >= g->w || y >= g->h || g->solid[y * g->w + x]; }
static double octile(int dx, int dy) {
    dx = dx < 0 ? -dx : dx; dy = dy < 0 ? -dy : dy;
    return (double)(dx + dy) + (SQ2 - 2) * (double)(dx < dy ? dx : dy);
}
static double manhattan(int dx, int dy) { return (double)((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy)); }

// the way back from goal along came -> its length; cells: indices, start first
static int rebuild(const int *came, int goal, int *cells) {
    int n = 0;
    for (int i = goal; i >= 0; i = came[i]) cells[n++] = i;
    for (int a = 0; a < n / 2; a++) { int t = cells[a]; cells[a] = cells[n - 1 - a]; cells[n - 1 - a] = t; }
    return n;
}

// A* from (sx, sy) to (tx, ty) -> how many cells in the way (0: none); cells: room for w * h indices. info[0]: its
// cost, info[1]: cells looked at (n). closed (room for w * h, or NULL): the n cells it looked at, in order
int path_astar(const uint8_t *solid, const double *cost, int w, int h, int sx, int sy, int tx, int ty, bool diag, int max,
               int *cells, double *info, int *closed) {
    Grid G = { solid, w, h };
    int n = w * h, start = sy * w + sx, goal = ty * w + tx, ndir = diag ? 8 : 4, visited = 0, found = 0;
    double *gs = (double *)malloc(sizeof(double) * n);
    int *came = (int *)malloc(sizeof(int) * n);
    uint8_t *cl = (uint8_t *)malloc(n);
    Heap open = { 0 };
    info[0] = 0; info[1] = 0;
    if (!gs || !came || !cl) goto done;
    for (int i = 0; i < n; i++) { gs[i] = NAN_; came[i] = -1; cl[i] = 0; }
    gs[start] = 0;
    push(&open, diag ? octile(tx - sx, ty - sy) : manhattan(tx - sx, ty - sy), start);
    while (open.n > 0) {
        int i = pop(&open, NULL);
        if (cl[i]) continue;
        if (i == goal) { found = rebuild(came, i, cells); info[0] = gs[i]; break; }
        cl[i] = 1;
        if (closed) closed[visited] = i;
        if (++visited > max) break;
        int x = i % w, y = i / w;
        for (int d = 0; d < ndir; d++) {
            int dx = DX[d], dy = DY[d], nx = x + dx, ny = y + dy;
            if (blocked(&G, nx, ny)) continue;
            if (dx != 0 && dy != 0 && (blocked(&G, x + dx, y) || blocked(&G, x, y + dy))) continue;   // (no cutting a corner)
            int j = ny * w + nx;
            if (cl[j]) continue;
            double step = (dx != 0 && dy != 0) ? SQ2 : 1;
            double c = gs[i] + step * (cost ? cost[j] : 1);
            if (gs[j] != gs[j] || c < gs[j]) {
                gs[j] = c; came[j] = i;
                push(&open, c + (diag ? octile(tx - nx, ty - ny) : manhattan(tx - nx, ty - ny)), j);
            }
        }
    }
done:
    info[1] = visited;
    free(gs); free(came); free(open.k); free(open.v);
    free(cl);
    return found;
}

// jump point search (path.lua's jps: the same jumps, the same order) -> as path_astar (the way filled in)
static int sign(int v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }
static bool jump(const Grid *g, int x, int y, int dx, int dy, int tx, int ty, int *ox, int *oy) {
    for (;;) {
        int nx = x + dx, ny = y + dy;
        if (blocked(g, nx, ny)) return false;
        if (dx != 0 && dy != 0 && (blocked(g, x + dx, y) || blocked(g, x, y + dy))) return false;   // (corner)
        if (nx == tx && ny == ty) { *ox = nx; *oy = ny; return true; }
        int jx, jy;
        if (dx != 0 && dy != 0) {
            if (jump(g, nx, ny, dx, 0, tx, ty, &jx, &jy) || jump(g, nx, ny, 0, dy, tx, ty, &jx, &jy)) { *ox = nx; *oy = ny; return true; }
        } else if (dx != 0) {                      // (straight: a wall ending beside it forces a turn)
            if ((!blocked(g, nx, ny + 1) && blocked(g, x, y + 1)) || (!blocked(g, nx, ny - 1) && blocked(g, x, y - 1))) { *ox = nx; *oy = ny; return true; }
        } else {
            if ((!blocked(g, nx + 1, ny) && blocked(g, x + 1, y)) || (!blocked(g, nx - 1, ny) && blocked(g, x - 1, y))) { *ox = nx; *oy = ny; return true; }
        }
        x = nx; y = ny;
    }
}
int path_jps(const uint8_t *solid, int w, int h, int sx, int sy, int tx, int ty, int max, int *cells, double *info, int *closed) {
    Grid G = { solid, w, h };
    int n = w * h, start = sy * w + sx, goal = ty * w + tx, visited = 0, found = 0;
    double *gs = (double *)malloc(sizeof(double) * n);
    int *came = (int *)malloc(sizeof(int) * n);
    uint8_t *cl = (uint8_t *)malloc(n);
    Heap open = { 0 };
    info[0] = 0; info[1] = 0;
    if (!gs || !came || !cl) goto done;
    for (int i = 0; i < n; i++) { gs[i] = NAN_; came[i] = -1; cl[i] = 0; }
    gs[start] = 0;
    push(&open, octile(tx - sx, ty - sy), start);
    while (open.n > 0) {
        int i = pop(&open, NULL);
        if (cl[i]) continue;
        int x = i % w, y = i / w;
        if (i == goal) {                           // (jump points: filled in between, into cells)
            int m = rebuild(came, i, cells);
            int *pts = (int *)malloc(sizeof(int) * (m > 0 ? m : 1));
            if (!pts) break;
            for (int k = 0; k < m; k++) pts[k] = cells[k];
            found = 0;
            cells[found++] = pts[0];
            for (int k = 1; k < m; k++) {
                int ax = pts[k - 1] % w, ay = pts[k - 1] / w, bx = pts[k] % w, by = pts[k] / w;
                int ddx = sign(bx - ax), ddy = sign(by - ay);
                while (ax != bx || ay != by) { ax += ddx; ay += ddy; cells[found++] = ay * w + ax; }
            }
            free(pts);
            info[0] = gs[i];
            break;
        }
        cl[i] = 1;
        if (closed) closed[visited] = i;
        if (++visited > max) break;
        int p = came[i], nd = 0, dirs[8][2];
        if (p < 0) for (int d = 0; d < 8; d++) { dirs[nd][0] = DX[d]; dirs[nd][1] = DY[d]; nd++; }
        else {
            int dx = sign(x - p % w), dy = sign(y - p / w);
            if (dx != 0 && dy != 0) {
                dirs[nd][0] = dx; dirs[nd][1] = 0; nd++; dirs[nd][0] = 0; dirs[nd][1] = dy; nd++; dirs[nd][0] = dx; dirs[nd][1] = dy; nd++;
            } else if (dx != 0) {
                dirs[nd][0] = dx; dirs[nd][1] = 0; nd++;
                for (int s = 1; s >= -1; s -= 2) if (!blocked(&G, x, y + s)) { dirs[nd][0] = 0; dirs[nd][1] = s; nd++; dirs[nd][0] = dx; dirs[nd][1] = s; nd++; }
            } else {
                dirs[nd][0] = 0; dirs[nd][1] = dy; nd++;
                for (int s = 1; s >= -1; s -= 2) if (!blocked(&G, x + s, y)) { dirs[nd][0] = s; dirs[nd][1] = 0; nd++; dirs[nd][0] = s; dirs[nd][1] = dy; nd++; }
            }
        }
        for (int d = 0; d < nd; d++) {
            int jx, jy;
            if (!jump(&G, x, y, dirs[d][0], dirs[d][1], tx, ty, &jx, &jy)) continue;
            int j = jy * w + jx;
            if (cl[j]) continue;
            double c = gs[i] + octile(jx - x, jy - y);
            if (gs[j] != gs[j] || c < gs[j]) {
                gs[j] = c; came[j] = i;
                push(&open, c + octile(tx - jx, ty - jy), j);
            }
        }
    }
done:
    info[1] = visited;
    free(gs); free(came); free(open.k); free(open.v);
    free(cl);
    return found;
}

// a flow field: every cell's distance to (tx, ty) into dist (w * h; NaN: no way there, or a wall)
void path_flow(const uint8_t *solid, const double *cost, int w, int h, int tx, int ty, bool diag, double *dist) {
    Grid G = { solid, w, h };
    int n = w * h, ndir = diag ? 8 : 4;
    for (int i = 0; i < n; i++) dist[i] = NAN_;
    if (blocked(&G, tx, ty)) return;
    Heap open = { 0 };
    int goal = ty * w + tx;
    dist[goal] = 0;
    push(&open, 0, goal);
    while (open.n > 0) {
        double d;
        int i = pop(&open, &d);
        if (!(d <= dist[i])) continue;
        int x = i % w, y = i / w;
        for (int k = 0; k < ndir; k++) {
            int dx = DX[k], dy = DY[k], nx = x + dx, ny = y + dy;
            if (blocked(&G, nx, ny)) continue;
            if (dx != 0 && dy != 0 && (blocked(&G, x + dx, y) || blocked(&G, x, y + dy))) continue;
            int j = ny * w + nx;
            double c = d + ((dx != 0 && dy != 0) ? SQ2 : 1) * (cost ? cost[i] : 1);
            if (dist[j] != dist[j] || c < dist[j]) { dist[j] = c; if (!push(&open, c, j)) { free(open.k); free(open.v); return; } }
        }
    }
    free(open.k); free(open.v);
}
