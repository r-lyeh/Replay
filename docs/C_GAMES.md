# Games in C² and C (P2: built 2026-11: games/pong.c2, games/pong_c2/)

What `replay.h` is, how a game's systems are written in C² (`.c2`) or C (`.c`), and how they fit in Replay as
it is today (path A: the world's data in Lua tables), so that the same code keeps working if the world moves
to a native store later (path B or C: docs/ROADMAP.md). The first demo: `games/pong_c2/`, the folder pong with
its systems in C².

## The idea in one line

C² is another language for systems, like Teal and Hurdy: a `system.c2` beside the `.lua` data files, a code
leaf like any other. The world stays the world: saving, rewinding, replaying, replicating, the tree, the
property panel, overrides: none of it knows or cares what language a system is written in.

## What a C² system looks like

```c
// games/pong_c2/systems/paddles/system.c2
#include "replay.h"

const char *requires(void) { return "transform paddle rect"; }   // (once a tick per live node that has them)

void run(rp_world *w, rp_node *n, double dt) {
    rp_node *rules = rp_node_at(w, "/data/rules");
    double lim = rp_num(rules, "arena.h") / 2 - rp_num(n, "rect.h") / 2;
    int player = rp_int(n, "paddle.player");
    rp_node *input = rp_node_at(w, f"/data/input/p{player}".data());   // (.c2: f-strings; C: snprintf)
    double dy = 0, step = rp_num(rules, "paddle_speed") * dt;
    if (rp_bool(input, f"held.{rp_str(n, "paddle.up")}".data())) dy -= step;
    if (rp_bool(input, f"held.{rp_str(n, "paddle.down")}".data())) dy += step;
    double y = rp_num(n, "transform.y") + dy;
    rp_set_num(n, "transform.y", y < -lim ? -lim : y > lim ? lim : y);
}
```

The functions a system file may define, found by name (the kernel bridge already reads a file's functions):

| | |
|---|---|
| `void tick(rp_world *w, double dt)` | once a tick |
| `const char *requires(void)` + `void run(rp_world *w, rp_node *n, double dt)` | once a tick per live node with those components |
| `void on_key(rp_world *w, const char *key, bool down, int player)` | keys, pad buttons (as Lua's `on_key`) |
| `void on_action(...)`, `on_event(...)`, `on_add(...)`, `on_remove(...)` | as Lua's |
| `double interval(void)` | runs every that many seconds |

## replay.h

Two levels, both in plain C (a `.c` system uses the same header; `.c2` adds sugar, never needs it):

**1. By path**: any component, any field, no declarations; each call reads or writes the world itself.

```c
rp_node *rp_node_at(rp_world *, const char *path);        // NULL: none
rp_node *rp_spawn(rp_world *, const char *path);          // made (and its parents), or the one there
void     rp_remove(rp_world *, const char *path);
bool     rp_has(rp_node *, const char *field);            // "vel", "vel.x", "held.w", "tris[3]"
double   rp_num(rp_node *, const char *field);            // 0: missing
long long rp_int(rp_node *, const char *field);
bool     rp_bool(rp_node *, const char *field);
const char *rp_str(rp_node *, const char *field);         // valid until the call returns ("" missing)
void     rp_set_num(rp_node *, const char *field, double), rp_set_int(...), rp_set_bool(...), rp_set_str(...);
void     rp_unset(rp_node *, const char *field);
int      rp_count(rp_node *, const char *field);          // an array's length
const char *rp_path(rp_node *);
rp_iter  rp_children(rp_world *, rp_node *), rp_query(rp_world *, const char *components), rp_select(rp_world *, const char *pattern);
rp_node *rp_next(rp_iter *);
double   rp_random(rp_world *);                           // the world's own stream: the same on every peer, rewinds
void     rp_play(rp_world *, const char *sound), rp_log(rp_world *, const char *fmt, ...), rp_panic(rp_world *, const char *title, const char *text);
double   rp_time(rp_world *);                             // the world's clock (never the machine's)
```

**2. Typed views**: a component as a C struct, read once, written back once (fast, and what a native world
store will give for free later):

```c
struct transform { double x, y, r, sx, sy; };
RP_COMPONENT(transform, x, y, r, sx, sy);                  // (C: the fields named once; .c2: reflection, no macro)

void run(rp_world *w, rp_node *n, double dt) {
    transform *t = rp_get(n, transform);                  // valid until run returns; changes written back then
    t->y += dt * 10;
}
```

Rules, the same for both levels:

- **Nothing kept between calls**: handles, strings and views live until the function returns. State lives in
  components (it saves, rewinds, replicates); a global marked `[[persist]]` is for caches that can be rebuilt.
- **Deterministic**: no `rand()`, `time()`, `clock()`: `rp_random`, `rp_time`. (The kernels' rules: the same
  operations in the same order; libm's functions are the host's, the same on one machine.)
- **Sandboxed**: `C2_sandbox` (no files written, no programs, no libraries), the crash guard (a crash: that
  system broken, the error overlay at its line, the others go on), compile errors at their line, the last good
  code running on. All of it exists for kernels already.

## How it works today (path A)

- **Code leaves**: `{ __c2 = source }` (and `__c`), as `{ __tl = ... }`; a folder world's
  `systems/<name>/system.c2`. `ecs.languages.c2` compiles the source with C² (cached by its text: a rewind or a
  reload of the same text doesn't compile again) and returns a small Lua system that calls into it: the rest of
  ecs sees an ordinary system. Saving, rewinding and hot reload work as for Lua.
- **`rp_*`** are host functions given to each C² program (`C2_add_function`); `replay.h` declares them (found
  on C²'s include path: `runtime/c/replay.h`). By path, each call is a few Lua table reads or writes (~100-300
  ns): fine for pong-sized games, the way to start. Typed views copy a component's fields in on `rp_get` and out
  when the call returns: one crossing a component, not one a field.
- **Speed**: a C² system over many nodes pays the crossings; a kernel (buffers, as today) for the hot loops
  stays the fast path until the world is native.

## Later (Gate 1 and after: see "Gate 1: measured")

If the world moves to a native store (C² or C), `rp_*` read it directly and `rp_get` returns a pointer into the
store: the same source, no copies, nothing to change in a game. That's the point of designing the API around
views with a call's lifetime now.

## Gate 1: measured (2026-11)

Does the world move into a native store (components in C, `rp_get` a pointer into it)? Measured first:
runtime/tests/gate1.lua (run.lua "gate1") moves 10,000 entities (`transform`, `vel`: move, bounce) every way below,
checks that every way ends with the same numbers to the bit, and times them. Linux, Lua 5.5 in replay, ms a tick:

| | way | ms / tick |
|---|---|---|
| A1 | Lua tables, a plain Lua loop (no engine) | ~1.0 |
| A2 | the engine today: a Lua system, run per node | ~12 |
| B1 | the engine today: a C² system, run per node, `rp_get` views | ~32 |
| B2 | the engine today: a C² `tick`, `rp_query` + `rp_num` / `rp_set_num` | ~14-25 |
| C | a native store: a column a field, one C² call | **0.02** |
| D1 | Lua over the store: `b[i]` | ~2.5 |
| D2 | Lua over the store through proxies (`n.transform.x` as today) | ~9-14 |
| E | the store copied into Lua tables / back, once | ~3.7 / ~1.2 |
| F | tables stay the truth: gathered into columns (in Lua), one C² call, scattered back | ~2-3.5 |

What it says:

- **The store itself is what C does best**: 500-1,700x the engine's systems today. Nothing else comes close.
- **Everything else pays for it.** Lua systems over the store need proxies: ~10x a plain table (D2 vs A1). A save,
  a diff, a replica's delta, the tree, the inspector, the network read Lua tables: each would need the store copied
  out (E: ~5 ms both ways for 10,000 entities). And a store needs its layouts fixed: a component's fields and
  types decided before systems read it. In a p2p world where systems and components arrive while it runs (code
  compiled live, data from peers), that's a schema registry, migrations, and the store growing while it's read.
- **Today's per-node path is the slow part, not Lua**: the engine's own dispatch costs ~1.2 µs a node and a system
  (A2 vs A1: a `pcall`, a liveness check, the component filter), and `rp_get` views add more (B1: two allocations,
  reflection reads and the write-back, a node: slower than Lua). Views are also capped at 64 a call.
- **F gets most of the gain with nothing moved**: tables stay the truth (dynamic, saved, diffed, replicated as
  today), and a C² system runs once a tick over columns. 5x a Lua system, 14x today's C² views, with the gather and
  scatter in Lua; done in the host (C reading the tables) it would be cheaper still.

**Verdict: the gate isn't passed: Lua tables stay the truth.** The native store waits for a case F can't serve
(a component touched by C² only, never by Lua tools: then it's a kernel's buffer, as particles already are).
The next steps it points to:

1. **Batch systems in C²**: a system declares its components as structs and gets them as arrays, one call a tick;
   the host gathers from the tables and writes back what changed (path A, kept dynamic: the layout is the
   system's struct, read when it's compiled, so a system compiled mid-session works the same).
2. **The engine's per-node cost**: one `pcall` a system instead of a node, the filter and liveness checks kept
   per list instead of per node.
3. **Views**: no cap, no allocation a view (an arena a call).

## Online, and trust

- C² systems run on every peer, as Lua ones do; replication, prediction and reconciliation don't change
  (docs/NETWORK.md: per-node systems deterministic, same keys, same results).
- **Native code never comes from the network.** A peer runs C² systems that came with the game it has (its
  files, or a game reviewed and signed by an admin node), never a `__c2` leaf sent by another peer: compiling one
  would run that peer's machine code. Lua and Teal leaves stay what peers may share (sandboxed). A game whose
  systems are C² is a trusted game: the lobby says so.

## The plan

1. **P2.1**: `replay.h` by path; `__c2` / `__c` code leaves and `system.c2` / `system.c` in folder worlds;
   `games/pong_c2/` (games/pong with its six systems in C²). Test: pong and pong_c2 played headless with the
   same keys, the worlds compared after N ticks, number by number (as the kernels' parity tests).
2. **P2.2**: typed views (`rp_get`, `RP_COMPONENT` for `.c`, reflection for `.c2`); pong_c2's systems moved to
   them; the crossings measured.
3. **P2.3**: a whole game in one `.c2` file (a script world: `void setup(rp_world *w)` spawns it, its systems
   registered by name), as `games/pong.lua` is for Lua.
4. The editor: a C² system's text in the node graph (P3), its probe and breakpoints (needs line hooks from C²:
   feedback.md). P3.1 built (2026-11): our own C reader (plugins/nodegraph/cparse.lua) into the graph's tree,
   not a parse API from C² (it doesn't have one yet). P3.2 built (2026-11): the graph's edits write C (its tags
   as //@node, its floating code in /*@float*/, C's templates, then / else / body into braces; each edit must
   still read as C). Then (2026-11) C's own forms: a parameter added typed (`double argN`, the file's calls given a
   0) or removed (its calls' argument too; `(void)` when none is left), a return value (a void function returns
   that variable's type; every return gets a value, a placeholder for the others; one value only), collapse to
   function (a `static` function above the one they're in, typed parameters, one value back); return types
   picked from a menu (C's, the file's structs); structs: their fields edited on their node, initializers as
   table nodes (`.name = value`), a struct's missing fields offered. P3.3: the probe (what ran, values) and breakpoints, once C² has line hooks; the
   plan (r-lyeh, 2026-11): the same API Lua's probe gives the graph (host_probe, host_break_set / _where /
   _step), which works well, mimicked for C², to be asked of C² when it's time.

## Decided (2026-11)

1. **C² code may travel between peers, as Lua code does.** The trust model is a question of how the code runs,
   not of the language: today Lua is the safer of the two because it can't form a pointer, and C² can (a cast, an
   index past an array, a pointer kept from the past), so "blacklisting" functions alone doesn't make it safe.
   What makes received C² as safe as Lua, in steps: C²'s safe mode (bounds-checked pointers and arrays, no
   integer-to-pointer casts, checked memory: feedback.md 2), a budget and an arena per program (feedback.md 3),
   and, for the rest, the game in a sandboxed process (ROADMAP: crash containment, b). Until one of those
   exists, a received `__c2` leaf runs only when its game is trusted (the lobby says "native code").
2. **The prefix: `rp_`.**
3. **`.c2` first**; `.c` systems later.
4. **One-file `.c2` games first, and no `#include`**: C²'s includes aren't settled yet, so `replay.h` isn't a file
   a game includes: the host declares the `rp_*` functions to every program it compiles (`C2_add_function`), the
   way kernels get their C library. P2.1 is `games/pong.c2`, the whole game in one file (as `games/pong.lua`),
   not a folder world's `system.c2`s.

## P2.1, as decided: one file

```c
// games/pong.c2: the world built by setup(), its systems by name: <name>_run / <name>_tick / <name>_on_key
void setup(rp_world *w) {
    rp_spawn(w, "/data/rules", "{ arena = { h = 400, w = 600 }, win = 7, serve_speed = 260, ... }");   // (data: Lua's)
    rp_spawn(w, "/objects/left", "{ transform = { x = -280 }, rect = { fill = true, h = 72, w = 12 }, ... }");
    rp_system(w, "input", "");                            // (a code leaf at /systems/input: { __c2 = ... })
    rp_system(w, "paddles", "transform paddle rect");     // (once a tick per live node with them)
    ...
}
void input_on_key(rp_world *w, const char *key, bool down, int player) { ... }
void paddles_run(rp_world *w, rp_node *n, double dt) { ... }
```

- The data stays data: `rp_spawn` takes a Lua data literal (read with no environment: data only), so a C² game
  writes its world the way every Replay world is written, and saves, rewinds and replicates as one.
- Each `rp_system` is a code leaf at `/systems/<name>`, `{ __c2 = "<file> <name> <requires>" }`: ecs runs it as
  any system (its order, errors breaking only it, the overlay at its line); the call goes into the compiled file.
- Calls from C² into the host that fail (a bad path, a spawn that errors) never unwind through compiled code:
  they return a default, and the error is raised in Lua when the C² function returns.
- The test: `games/pong.lua` and `games/pong.c2` played headless with the same keys, their worlds compared
  after N ticks number by number. Online play (the ball's lag compensation: `w.net`) comes after: P2.1 is the
  local game.

## P2.1, as built

- `games/pong.c2`: pong.lua's game in C² (its debug drawing left out). The test ("pong in C²", runtime/tests/run.lua):
  both played headless with the same keys, their `/data` and `/objects` compared at tick 1500 (a game won, the
  banner up) and 2400 (played again), every number to the bit: the same.
- `#import "replay"`: runtime/c2/replay.c2 declares the `rp_*` functions (and `#import "runtime"` for strings and
  f-strings); the host gives every program its symbols (editor/c2_lua.c, "replay's C² API").
- runtime/cgame.lua: `ecs.languages.c2` (a `.c2` script compiled; a system leaf made into the Lua system that calls
  in), the helpers the host calls for what needs the world (a node by path, a spawn, a query).
- Errors: a compile error is the script's ("pong.c2:12: ..."); a failing host call ends the system with
  "pong.c2: rp_spawn: not Lua data: ..."; a crash ends it at its line ("pong.c2:83: ball_run() crashed: ..."), the
  error overlay there, and, as the whole file's program may be damaged, every system of that file waits until it's
  fixed and saved.
- Saving the file while the game runs: compiled again, its systems call the new code, the world as it is.
- f-strings: no quotes inside `{ }` in C² today (`f"{rp_str(n, "x")}"` doesn't compile): a local first.

## P2.2, as built: typed views

```c
struct transform { double x, y; };
struct rules { arena arena; double serve_speed, speedup; long long win; };   // (a node's components as one struct)
transform *x = rp_get(n, transform);                // the component "transform"
vel *v = rp_get_as(n, "vel", vec2);                  // another name
rules *R = rp_node_view(rp_node_at(w, "/data/rules"), rules);
x->y += 1;                                          // written back when the call into the game returns
```

- Read through the struct's reflection (C²'s runtime: `[[name("hp")]]` and `[[skip]]` work): numbers (ints and
  floats of any size), `bool`, enums, `const char *` (Lua's strings, read only), fixed arrays, nested structs.
- Written back once, when the outermost call into the game returns, and only what changed: the other fields keep
  their Lua type (an integer stays one), a field missing in the world stays missing, a new component is made only
  when something was set in it. A crash: nothing written back.
- The same component asked twice in a call gives the same view. Don't mix a view and `rp_set_*` on the same field
  in one call: the view's write comes last.
- games/pong.c2's paddles and ball use them (the rules as one struct); its other systems stay by path: both styles
  side by side. The parity test with pong.lua still holds to the bit. runtime/tests/c2_kernels.lua checks every kind.

## Folder worlds: a system.c2 a system (built)

`games/pong_c2/` is the folder pong (`games/pong/`: the same data files) with each system a C² file of its own,
`systems/<name>/system.c2`:

```c
#import "replay"
const char *requires(void) { return "transform paddle rect"; }   // (a char * returned: Lua gets a string)
void run(rp_world *w, rp_node *n, double dt) { ... }              // or tick(rp_world *w, double dt);
void on_key(rp_world *w, const char *key, bool down, int player) { ... }
```

- A `system.c2` is a code leaf like a `system.lua` (`{ __c2 = its text }`): saved, rewound, swapped when it changes,
  its compile errors at its file and line. Each file is a C² program of its own: a crash stops that system only.
- A text is compiled once (two worlds, a reload of the same text: the same program).
- runtime/tests/run.lua "pong folder in C²": games/pong and games/pong_c2 played the same, compared to the bit.

## Online (built)

A C² system plays online as a Lua one: the world replicates (its data), each peer runs the same systems. What a
system needs to know about the session, replay.c2 has (offline: not online, peer 0, everything ours, the world's clock):

```c
bool    rp_online(rp_world *w);                          // in a network session? (w.net)
int     rp_peer(rp_world *w);                            // which player this world is (w.peer)
bool    rp_owns(rp_world *w, const char *path);          // does this world decide for that node? (w:owns)
double  rp_net_now(rp_world *w);                         // the session's clock (w.net:now())
rp_node *rp_as_seen(rp_world *w, const char *path, double t, const char *ours);   // w.net:as_seen: NULL not yet
```

- `rp_as_seen` gives a node of what that player saw (`rp_num(p, "transform.y")`); valid until the call returns.
- games/pong_c2's ball does the folder pong's lag compensation in C²: the host notes when the ball crosses another
  player's paddle (the ball's `pending`, `replicate.hold`), and decides hit or miss once that player has seen it.
- Tests (runtime/tests/run.lua): "pong online in C²" (net_lag_comp.lua on games/pong_c2: a player on a 150 ms
  link never misses the way it saw it; without the compensation it does), and "online in C²" (two processes).
- games/pong.c2 plays online as pong.lua does (pong.lua has no lag compensation).

## Next

`.c` systems; the world in a native store later (Gate 1): `rp_get` then returns a pointer into it, no copies.
