// gen.c - gen.lua's generator in C, run by C² (docs/C2.md): a .terrain's settings -> its map's ground and decor
// rows (two hex digits a cell, ".." none), the same as gen.lua's to the character (the same noise, the same random
// stream; Lua 5.4's integers, as Lite's Lua). gen.lua keeps the settings, the files, and calls this when Lite's
// Lua has `c2`. Plain C99 (any compiler's).
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

// the settings (gen.lua's): P[...]; the tiles (gen.lua's M.TILE): P[T_...]
enum { P_SEED, P_W, P_H, P_SCALE, P_OCTAVES, P_ISLAND, P_WATER, P_BEACH, P_HILLS, P_SNOW, P_DRY, P_TREES, P_FLOWERS, P_SHORES,
       T_WATER, T_SAND, T_GRASS, T_DIRT, T_STONE, T_SNOW, T_BUSH, T_ROCK, T_CACTUS, T_RED, T_YELLOW, T_TALL, T_SHORE, P_COUNT };
enum { K_WATER, K_SAND, K_GRASS, K_DIRT, K_STONE, K_SNOW };

static int64_t lmod(int64_t a, int64_t m) { int64_t r = a % m; return r < 0 ? r + m : r; }   // (Lua's %)

static double lat(int64_t seed, int64_t ix, int64_t iy) {
    int64_t h = lmod(ix * 73856093 + iy * 19349663 + seed * 83492791, 2147483647);
    if (h <= 0) h = h + 2147483646;
    for (int k = 0; k < 3; k++) h = (h * 16807) % 2147483647;
    return (double)h / 2147483647.0;
}
static double smooth(double t) { return t * t * (3 - 2 * t); }
static double noise(int64_t seed, double x, double y) {
    double fx0 = floor(x), fy0 = floor(y);
    int64_t ix = (int64_t)fx0, iy = (int64_t)fy0;
    double fx = smooth(x - fx0), fy = smooth(y - fy0);
    double a = lat(seed, ix, iy), b = lat(seed, ix + 1, iy), c = lat(seed, ix, iy + 1), d = lat(seed, ix + 1, iy + 1);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}
static double fbm(int64_t seed, double x, double y, int octaves) {
    double v = 0, amp = 1, freq = 1, total = 0;
    for (int o = 1; o <= octaves; o++) {
        v = v + noise(seed, x * freq + o * 31.7, y * freq + o * 17.3) * amp;
        total = total + amp;
        amp = amp * 0.5; freq = freq * 2;
    }
    return v / total;
}

static void hex2(uint8_t *o, int v) {             // (string.format("%02x", v); -1: "..")
    static const char D[] = "0123456789abcdef";
    if (v < 0) { o[0] = '.'; o[1] = '.'; return; }
    o[0] = (uint8_t)D[(v >> 4) & 15]; o[1] = (uint8_t)D[v & 15];
}

// the map: text gets the ground's rows then the decor's (each W * 2 characters, H rows each: 4 * W * H); counts[0]:
// water cells, counts[1]: bushes. -> 1 (0: out of memory)
int ter_gen(uint8_t *text, const double *P, int *counts) {
    int W = (int)P[P_W], H = (int)P[P_H], oct = (int)P[P_OCTAVES];
    int64_t s0 = (int64_t)P[P_SEED];
    double scale = P[P_SCALE], water = P[P_WATER], beach = P[P_BEACH], hills = P[P_HILLS], snow = P[P_SNOW], dry = P[P_DRY];
    double trees_p = P[P_TREES], flowers = P[P_FLOWERS];
    int n = W * H;
    uint8_t *kind = (uint8_t *)malloc(n);
    int *ground = (int *)malloc(sizeof(int) * n), *decor = (int *)malloc(sizeof(int) * n);
    if (!kind || !ground || !decor) { free(kind); free(ground); free(decor); return 0; }
    int64_t seed = lmod(s0, 2147483647);
    if (seed <= 0) seed = seed + 2147483646;
    int wet = 0, trees = 0;
    static const int TK[6] = { T_WATER, T_SAND, T_GRASS, T_DIRT, T_STONE, T_SNOW };
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int i = y * W + x;
            double hgt = fbm(s0, x / scale, y / scale, oct);
            hgt = (hgt - 0.5) * 1.6 + 0.5;
            if (P[P_ISLAND] != 0) {
                double dx = (x + 0.5) / W * 2 - 1, dy = (y + 0.5) / H * 2 - 1;
                double d = sqrt(dx * dx + dy * dy) / sqrt(2.0);
                hgt = hgt - d * d * 0.8 + 0.16;
                if (x < 2 || y < 2 || x >= W - 2 || y >= H - 2) hgt = fmin(hgt, water - 0.01);
            }
            int k;
            if (hgt < water) k = K_WATER;
            else if (hgt < water + beach) k = K_SAND;
            else if (hgt >= snow) k = K_SNOW;
            else if (hgt >= hills) k = K_STONE;
            else k = (fbm(s0 + 7919, x / scale * 0.7 + 100, y / scale * 0.7 + 100, 3) - 0.5) * 1.8 + 0.5 < dry ? K_DIRT : K_GRASS;
            kind[i] = (uint8_t)k;
            ground[i] = (int)P[TK[k]];
            decor[i] = -1;
            if (k == K_WATER) wet++;
            seed = (seed * 16807) % 2147483647;
            double r = (double)seed / 2147483647.0;
            if (k == K_GRASS) {
                if (r < trees_p * 0.5) { decor[i] = (int)P[T_BUSH]; trees++; }
                else if (r < trees_p * 0.5 + flowers) {
                    seed = (seed * 16807) % 2147483647;
                    double f = (double)seed / 2147483647.0;
                    decor[i] = (int)(f < 0.35 ? P[T_RED] : f < 0.7 ? P[T_YELLOW] : P[T_TALL]);
                }
            } else if (k == K_DIRT && r < trees_p * 0.08) decor[i] = (int)P[T_CACTUS];
            else if (k == K_STONE && r < 0.06) decor[i] = (int)P[T_ROCK];
        }
    if (P[P_SHORES] != 0) {                        // (auto-tiles: the blob rule, water beside it; off the map: water)
        int at[256], seen[256] = { 0 }, nb = 0;    // (plugins/tilemap/map.lua's 47: a mask's place among them)
        for (int m = 0; m < 256; m++) {
            int r = (m & 1) + (m & 4) + (m & 16) + (m & 64);
            if ((m & 2) && (m & 1) && (m & 4)) r += 2;
            if ((m & 8) && (m & 4) && (m & 16)) r += 8;
            if ((m & 32) && (m & 16) && (m & 64)) r += 32;
            if ((m & 128) && (m & 64) && (m & 1)) r += 128;
            seen[r] = 1;
        }
        for (int m = 0; m < 256; m++) at[m] = seen[m] ? nb++ : 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                if (kind[y * W + x] != K_WATER) continue;
                bool w8[3][3];                     // (w8[dy + 1][dx + 1]: water there)
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int ax = x + dx, ay = y + dy;
                        w8[dy + 1][dx + 1] = ax < 0 || ay < 0 || ax >= W || ay >= H || kind[ay * W + ax] == K_WATER;
                    }
                bool N = w8[0][1], E = w8[1][2], S = w8[2][1], Wd = w8[1][0];
                int m = (N ? 1 : 0) + (E ? 4 : 0) + (S ? 16 : 0) + (Wd ? 64 : 0) + ((N && E && w8[0][2]) ? 2 : 0) + ((E && S && w8[2][2]) ? 8 : 0)
                      + ((S && Wd && w8[2][0]) ? 32 : 0) + ((Wd && N && w8[0][0]) ? 128 : 0);
                ground[y * W + x] = (int)P[T_SHORE] + at[m];
            }
    }
    for (int i = 0; i < n; i++) { hex2(text + i * 2, ground[i]); hex2(text + 2 * n + i * 2, decor[i]); }
    counts[0] = wet; counts[1] = trees;
    free(kind); free(ground); free(decor);
    return 1;
}
