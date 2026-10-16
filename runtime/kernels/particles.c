// particles.c - runtime/particles.lua's hot loops in C, run by C² (editor/3rd/c2; docs/C2.md): the step (every particle
// moved, aged, the dead dropped) and the look (what the renderer draws, 9 floats a particle). particles.lua
// keeps the rest (an effect's settings, spawning with its random stream) and calls these when `c2` is there.
//
// A particle: 11 floats in a row of the emitter's buffer: x, y, z, vx, vy, vz, age, life, k (its size's
// share), rot, spin (degrees). Saved, it hot-reloads: the next call runs the new code. Plain C99 (any compiler's).
#include <stdbool.h>
#include <string.h>

enum { X, Y, Z, VX, VY, VZ, AGE, LIFE, K, ROT, SPIN, STRIDE };

// moved by dt (gravity gx, gy; keep: 1 - drag * dt), aged; one past its life gone: the last takes its place
// (as particles.lua: the same order) -> how many are left
int fx_step(float *p, int n, float dt, float gx, float gy, float keep) {
    int i = 0;
    while (i < n) {
        float *q = p + i * STRIDE;
        q[AGE] += dt;
        if (q[AGE] >= q[LIFE]) {
            n--;
            if (i != n) memcpy(q, p + n * STRIDE, STRIDE * sizeof(float));
            continue;
        }
        q[VX] = (q[VX] + gx) * keep; q[VY] = (q[VY] + gy) * keep; q[VZ] *= keep;
        q[X] += q[VX] * dt; q[Y] += q[VY] * dt; q[Z] += q[VZ] * dt;
        q[ROT] += q[SPIN] * dt;
        i++;
    }
    return n;
}

// what to draw, 9 floats a particle: x, y, z, size, r, g, b, a, rot. d: size from, to, colour from (r, g, b, a),
// to (0..255). three: 3D (y up, metres at s a unit), else 2D (z 0)
void fx_look(const float *p, int n, float *out, const float *d, bool three, float s) {
    for (int i = 0; i < n; i++) {
        const float *q = p + i * STRIDE;
        float *o = out + i * 9;
        float t = q[AGE] / q[LIFE];
        float size = (d[0] + (d[1] - d[0]) * t) * q[K];
        if (three) { o[0] = q[X] * s; o[1] = -q[Y] * s; o[2] = q[Z] * s; o[3] = size * s; }
        else { o[0] = q[X]; o[1] = q[Y]; o[2] = 0; o[3] = size; }
        for (int c = 0; c < 4; c++) o[4 + c] = d[2 + c] + (d[6 + c] - d[2 + c]) * t;
        o[8] = q[ROT];
    }
}
