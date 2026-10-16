// ball.c - a sample for the node graph's tests (runtime/tests/nodegraph_c.lua): C read as a graph, and edited.
// It was pong's ball system, once written in C; it isn't compiled or run, only read (plugins/nodegraph/cparse.lua).
//
// ball: moves, bounces off the top and bottom, off the paddles (faster each hit, angled by where it hits), and
// scores when it leaves the arena. Swept: no tunnelling at any speed.
//
// Online, the host decides (it owns the ball and the score), and the ball meeting another player's paddle is
// decided the way that player saw it (lag compensation, as games/pong's ball.lua): their commands reach the host a
// moment late, so the host notes where and when the ball crossed the paddle's face (the ball's `pending`) and waits
// until that player has seen that moment. Then it asks where their paddle was as they watched it (rp_as_seen): a
// hit bounces the ball from there and then, and moves it on to now. Meanwhile the ball isn't sent
// (replicate.hold): the others keep their guess. Only the host scores.
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include "replay.h"   /* (rp_*: a game's API, as the old C games had it; this file is only read) */

typedef struct { double x, y; } transform;
typedef struct { double x, y; } vel;
typedef struct { double r; } circle;
typedef struct { double w, h; } rect;
typedef struct { double h, w; } arena;
typedef struct { arena arena; double serve_speed, speedup, max_speed, english; long long win; } rules;

typedef struct { double x, y, vx, vy, r; } ball;

static void hit_paddle(ball *b, rules *R, double py, double ph) {
    double speed = fmin(sqrt(b->vx * b->vx + b->vy * b->vy) * R->speedup, R->max_speed);
    double off = (b->y - py) / ph;                          // -1 top edge .. 1 bottom edge
    b->vx = -b->vx;
    b->vy = b->vy + off * R->english * 60;
    double k = speed / sqrt(b->vx * b->vx + b->vy * b->vy);
    b->vx = b->vx * k; b->vy = b->vy * k;
    double minx = speed * 0.5;                             // at most 60 degrees from horizontal
    if (fabs(b->vx) < minx) {
        b->vx = (b->vx < 0 ? -1 : 1) * minx;
        b->vy = (b->vy < 0 ? -1 : 1) * sqrt(speed * speed - minx * minx);
    }
}

// a paddle another player plays, online, while this world decides for the ball (the host): decided later, as that
// player saw it
static bool later(rp_world *w, rp_node *p) {
    if (!rp_online(w) || !rp_owns(w, "/objects/ball")) return false;
    int who = rp_has(p, "paddle.player") ? (int)rp_int(p, "paddle.player") : 1;
    return who != rp_peer(w) && rp_player(w, who);
}

// swept: the ball moves along a segment each tick; the first thing it hits, it bounces at, and goes on from there.
// note: the ball's node, to note a later paddle's face crossed (its `pending`), or NULL; t0: the tick's start
static void move(rp_world *w, ball *b, rules *R, double dt, rp_node *note, double t0) {
    double hh = R->arena.h / 2;
    rp_node *all[8], *pads[8];
    int na = rp_query(w, "paddle transform rect", all, 8), np = 0;
    for (int j = 0; j < na; j++) {
        if (!later(w, all[j])) { pads[np++] = all[j]; continue; }
        double px = rp_num(all[j], "transform.x"), pw = rp_num(all[j], "rect.w") / 2;   // (crossed: noted; on it goes)
        int dir = px > b->x ? 1 : -1;
        double face = px - dir * (pw + b->r);
        double tp = b->vx * dir > 0 ? (face - b->x) / b->vx : -1;
        if (note && tp >= 0 && tp <= dt) {
            rp_set_str(note, "pending.path", rp_path(all[j]));
            rp_set_num(note, "pending.t", t0 + tp);
            rp_set_num(note, "pending.face", face);
            rp_set_num(note, "pending.y", b->y + b->vy * tp);
            rp_set_num(note, "pending.vx", b->vx);
            rp_set_num(note, "pending.vy", b->vy);
            rp_set_bool(note, "replicate.hold", true);
        }
    }
    for (int i = 0; i < 8; i++) {                          // a few bounces per tick at most
        double t = dt, hit_py = 0, hit_ph = 0, hit_face = 0;
        int what = 0;                                      // 1 a wall, 2 a paddle
        if (b->vy < 0) {
            double tw = (-hh + b->r - b->y) / b->vy;
            if (tw < t) { t = fmax(0, tw); what = 1; }
        } else if (b->vy > 0) {
            double tw = (hh - b->r - b->y) / b->vy;
            if (tw < t) { t = fmax(0, tw); what = 1; }
        }
        for (int j = 0; j < np; j++) {                     // the face the ball is moving toward
            transform *pt = rp_get(pads[j], transform);
            rect *pr = rp_get(pads[j], rect);
            double px = pt->x, py = pt->y, pw = pr->w / 2, ph = pr->h / 2;
            int dir = px > b->x ? 1 : -1;
            if (b->vx * dir > 0) {
                double face = px - dir * (pw + b->r);
                double tp = (face - b->x) / b->vx;
                if (tp < 0 && fabs(b->x - px) < pw + b->r) tp = 0;   // already touching
                if (tp >= 0 && tp < t) {
                    double y = b->y + b->vy * tp;
                    if (fabs(y - py) <= ph + b->r) { t = tp; what = 2; hit_py = py; hit_ph = ph; hit_face = face; }
                }
            }
        }
        b->x = b->x + b->vx * t; b->y = b->y + b->vy * t;        // to the impact (or the whole way)
        dt = dt - t;
        if (what == 1) b->vy = -b->vy;
        else if (what == 2) { b->x = hit_face; hit_paddle(b, R, hit_py, hit_ph); }
        else break;
        if (dt <= 0) break;
    }
}

// lag compensation (the host, online): the ball crossed another player's paddle's face at our time t; once they
// have seen that (and we have run the command they gave then), hit or miss: where their paddle was then
static bool decide(rp_world *w, rp_node *n, rules *R, ball *b) {
    const char *path = rp_str(n, "pending.path");
    double t = rp_num(n, "pending.t"), now = rp_net_now(w);
    rp_node *p = rp_node_at(w, path);
    rp_node *as = p ? rp_as_seen(w, path, t, rp_path(n)) : NULL;
    if (!as && now - t < 1) return false;                  // (not yet: wait; a second at most)
    if (!as) as = p;
    double face = rp_num(n, "pending.face"), y = rp_num(n, "pending.y");
    double vx = rp_num(n, "pending.vx"), vy = rp_num(n, "pending.vy");
    rp_unset(n, "pending"); rp_unset(n, "replicate.hold");
    if (!as || !p || !rp_has(as, "transform")) return false;
    double py = rp_num(as, "transform.y"), ph = rp_num(p, "rect.h") / 2;
    if (fabs(y - py) > ph + b->r) return false;             // a miss: the ball went on (it's there)
    b->x = face; b->y = y; b->vx = vx; b->vy = vy;             // a hit: back to then and there, bounce,
    hit_paddle(b, R, py, ph);
    move(w, b, R, now - t, NULL, 0);                       // and on to now
    return true;
}

const char *requires(void) { return "transform vel circle"; }

void run(rp_world *w, rp_node *n, double dt) {
    rules *R = rp_node_view(rp_node_at(w, "/data/rules"), rules);
    rp_node *score = rp_node_at(w, "/data/score");
    if (rp_bool(score, "over")) return;                    // game over: the ball waits (the banner)
    transform *x = rp_get(n, transform);
    vel *v = rp_get(n, vel);
    ball b = { x->x, x->y, v->x, v->y, rp_get(n, circle)->r };
    bool pending = rp_has(n, "pending");
    if (pending && decide(w, n, R, &b)) { x->x = b.x; x->y = b.y; v->x = b.vx; v->y = b.vy; return; }
    pending = rp_has(n, "pending");
    move(w, &b, R, dt, pending ? NULL : n, rp_online(w) ? rp_net_now(w) - dt : 0);   // (t0: the tick's start, our clock)
    x->x = b.x; x->y = b.y; v->x = b.vx; v->y = b.vy;
    if (rp_has(n, "pending") || !rp_owns(w, "/data/score")) return;   // (a hit may come: no point yet; only the host scores)

    double hw = R->arena.w / 2;
    const char *side = b.x < -hw - 20 ? "right" : b.x > hw + 20 ? "left" : NULL;
    if (side) {
        long long s = rp_int(score, side) + 1;
        rp_set_int(score, side, s);
        if (s >= R->win) {                                 // game over: the banner shows it
            rp_set_str(score, "over", side);
            rp_set_int(score, "wait", 0);
            long long l = rp_int(score, "left"), r = rp_int(score, "right");
            char msg[64];
            snprintf(msg, sizeof msg, "%s wins %lld - %lld", side, l, r);
            rp_log(w, msg);
        }
        long long sv = -rp_int(score, "serve");            // serve: alternate sides
        rp_set_int(score, "serve", sv);
        int up = (rp_int(score, "left") + rp_int(score, "right")) % 2 == 0 ? 1 : -1;
        x->x = 0; x->y = 0;
        v->x = R->serve_speed * sv;
        v->y = R->serve_speed * 0.35 * up;
    }
}
