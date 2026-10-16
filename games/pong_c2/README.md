# pong_c2
<!-- about: Pong as a world folder, its systems in C²: a system.c2 per system -->

The folder pong (`games\pong\`) with its systems written in C²: `replay.exe games\pong_c2\`

The data is the same files as `games\pong\` (a node a folder, a component a small `.lua` file); each system is
`systems\<name>\system.c2`, a C² file of its own (docs/C_GAMES.md):

```c
#import "replay"
const char *requires(void) { return "transform paddle rect"; }   // (once a tick per live node with them)
void run(rp_world *w, rp_node *n, double dt) { ... }              // or tick(w, dt), on_key(w, key, down, player)
```

Edit one while the game runs and save it: that system is compiled again and runs on, the world as it is. A crash
stops that system (the error overlay at its line), the others go on.

It plays exactly as `games\pong\` (runtime/tests/run.lua "pong folder in C²" compares their worlds), online too:
the ball's lag compensation is in C² (`rp_online`, `rp_owns`, `rp_net_now`, `rp_as_seen`). Not here yet: the debug
drawing.
