# Replay: features

Replay: a live MMO built as a tree of Lua nodes. This file lists what exists today
and what is planned. Legend: ✔️ done · 🧪 works, still rough · 💤 parked (in the code, off) · 🔜 planned · 💡 idea.

Layout: `editor/editor.c` + `replay.c` (the only two C units) and `editor/*.h`
(included by `replay.c`); `runtime/` (the Lua engine); `games/` (demos);
`editor/3rd/` (SDL3, minilua, Lite). Build: `make.bat` (Visual Studio) or `make` (Linux, macOS, MinGW).

---

## World model (runtime/ecs.lua)

- [x] **Tree of nodes** addressed by paths (`/game/players/luigi`). Components
  are plain data on a node; nodes are created like `mkdir -p`.
- [x] **Path patterns**: `/a/b`, `/a/*`, `/a/**`, `/**`, and `*` / `?` inside a segment.
- [x] **Systems** are named functions over nodes that have a set of components.
  Re-registering one with the same name replaces it in place (hot reload).
- [x] **Save / load / diff / patch** of any subtree as Lua-literal blobs, mounted
  anywhere (`ecs.save`, `ecs.load`, `ecs.diff`, `ecs.patch`).
- [x] **Code leaves**: systems stored as data (`ecs.code(src)`), so they save,
  diff, rewind and replicate like everything else. Changed source hot-swaps
  the system in its run slot; a removed leaf removes the system.
  - Returns `function(w, dt)` (once per tick), or
    `{ requires = {...}, run = function(w, node, dt), on_key = function(w, key, down, player) }`.
  - A compile error keeps the old version running; a runtime error stops only
    that system until its source changes (`w.code_err`).
- [x] **Systems as real code in scripts**: `local ball = ecs.system(function() ... end)`
  keeps the function's body (its source text) as a code leaf, then
  `w:spawn("/systems/ball", { system = ball })`. Works in Lua and Hurdy scripts
  (`ecs.loadscript` remembers their text). The body must not use outer locals:
  it is checked, because the leaf later runs on its own.
- [x] **Sandbox for code leaves**: only math/string/table/utf8 (copies) and
  safe base functions; no io/os/load/require. Host extras via `ecs.code_globals` (`dd`).
- [x] **Other languages for code leaves**: `ecs.code(src, "hurdy")`
  (`{ __hurdy = src }`), compiled to Lua by `ecs.languages.hurdy` and run in
  the same sandbox. Errors point at the Hurdy line. The Lua target follows
  the runtime (LuaJIT / 5.1 / 5.2 / 5.3+).
- [x] **Teal** (typed Lua, `runtime/teal.lua` over Teal's own `tl.lua`
  0.24.8, MIT): `.tl` scripts, `name.tl` leaves in folder worlds,
  `ecs.code(src, "tl")`, modules (a `module` leaf in Teal). Compiled line
  for line (errors, the error overlay and breakpoints' lines are the Teal
  ones); type errors are warnings (`ecs.warnings`, printed once as
  `warning: file:line: ...`, the node amber in the tree, a click opens the
  line) and the code runs anyway; a syntax error stops it like Lua's. The
  checker knows the sandbox: `World` (its methods, the common ones typed),
  `Node`, the drawn components (`transform`, `rect`, `text`... typed), `dd`,
  `collide`, `path`, `tmap`, and the `ecs` module for scripts. In a script,
  `ecs.system(function(): any ... end)`: the body is its own chunk, so the
  types it uses are declared in it or in a Teal module: a world's Teal
  module is checked first and `require` gives its type, nested records too
  (`local B = require "blocks"; local p: B.Piece`); a module edited, its
  users checked again. A script is checked again once it has built its
  world (`ecs.check_script`: its own modules known). Lite highlights `.tl`.
  The node graph opens `.tl` (plugins/nodegraph/luaparse.lua reads Teal:
  annotations kept as text, `as` casts, `is`, `global`, declarations
  skipped and listed in `ast.types`; Lua reads exactly as before): its
  types colour the pins, the probe and breakpoints work on its lines.
  Demo: `games/blocks.tl` (its types in its module, once). In the graph
  (2026-11): `local record` / `enum` / `interface` / `type` declarations are
  nodes (TypeDecl: their fields as lines; not in the flow, moved like the
  rest); a local shared from an expression and a function collapsed from
  statements write their Teal types where they're certain (integer,
  number, string, boolean; a collapsed function's returns: `any` when not,
  as Teal wants them said). A folder world's Teal modules type its system
  files too (data/lib/<name>/module.tl).
- [x] **Global run order**: the root's `order` component (`order.lua` in a
  folder world) is a list of paths/globs. Siblings in the tree and code
  systems sort by their first matching line, then by name.
- [ ] 🧪 **The layout** (a world with `/systems`, `/objects` or `/entities` at its
  root follows it; others work as before). Its roots, in this order:
  `/config` the project's settings (its components, `config/*.lua`);
  `/assets` asset folders; `/data` rules, state, tables; `/classes/<name>` a
  component's defaults (`w:spawn` fills a table component's missing fields
  from them); `/objects` what's placed in the editor (saved);
  `/systems/<name>` a system per node (its code in a `system` component;
  `/systems`' `order`, names, is the run order: drag them in the tree);
  `/entities` what's spawned while playing (in the timeline and the
  network, never written to disk: `w:save(pat, true)`, disk.lua, Save, the
  overrides file leave it out, so Stop and quitting lose it; `/entities`
  folders on disk are neither read nor touched); `/tmp` temporaries (never saved, so never in a
  diff, a snapshot or a network patch; a load keeps them). Only `/objects`
  and `/entities` are live: per-node systems run on them and the viewer
  draws and picks only them. (Named `/s /c /o /e` at first: long names
  read better for students.)
- [x] **Overrides**: field-level difference between two worlds
  (`ecs.overrides`, `ecs.apply_overrides`), used to save edits on top of script worlds.
- [x] **Input**: `w:key(key, down, player)` calls `w.on_key` and every system's `on_key`
  (player: who pressed it, 1..4; 1 when not given).
- [ ] 🧪 **Players, for the game all local**: `w.players` is who is in the
  game, a set (`{ [1] = true, [3] = true }`; nil: player 1 alone). A node
  tagged `replicate = true` is the host's (player 1), `replicate = N`
  player N's, `{ by = N, predict = true }` the same with prediction; a
  player who isn't in the game owns nothing (the host does). With `w.peer`
  set (a network session), per-node systems skip the nodes, and their
  subtrees, another player owns, unless they're predicted.

## Worlds on disk (runtime/disk.lua, runtime/fs.lua)

- [x] **Folder worlds**: node = folder, component = `name.lua` leaf
  (`return { x = 1 }`), code = a `.lua` leaf that returns a system.
- [x] **`.hurdy` leaves**: `name.hurdy` is a code leaf in hurdy. Saving writes
  code back with its own extension; `name.lua` + `name.hurdy` together is an error.
- [x] **Safe names**: anything outside `[A-Za-z0-9_-]` is %-encoded. Foreign
  files (`README.md`, `.workspace.lua`, `.git`) are never read or deleted.
- [x] **Flush** mirrors the world to the folder and rewrites only leaves whose
  *value* changed, so hand-formatted files with comments survive.
- [x] **Read** is all-or-nothing: one bad leaf fails the read with `file: error`.
- [x] **Pull / changes**: apply the folder to a live world; list nodes edited on disk.
- [x] **Pretty output**: one-line tables when they fit; strings one per line
  (paths in `order.lua`, sprite rows).
- [x] `hostfs` (list/isdir/mkdir/remove via SDL3) so fs.lua never shells out.

## Network (runtime/net.lua): simulated and real

- [x] **Transport stub** with latency, jitter, loss, duplication and
  reordering, deterministic for a seed. Same interface as the real one.
- [ ] 🧪 **Real transport: UDP** (`net.udp(sock, id)`, the same endpoint
  interface: send / recv / peers): datagrams `RPL1 from\0 to\0 kind`;
  messages over 1100 bytes cut into pieces and put together (a lost piece
  loses the message: the replica sends its state again); peers' addresses
  learnt from their first packet (or `ep:add`); control messages beside
  the replica's (`ep:control`, `ep.on_control`); packets for another id
  dropped. Sockets: `udp` in the world VM (editor/udp.h, compiled in
  editor/editor.c with the system headers: Winsock on Windows, BSD sockets
  elsewhere; IPv4; `udp.open / resolve / localip / clock / sleep`). Test:
  runtime/tests/net_udp.lua (pretend sockets).
- [ ] 🧪 **Online play, client / server** (runtime/players.lua): one editor hosts
  (player 1: `host()`, power on + P1, or `replay <game> --host [port]`, UDP:
  the game's ports by name), others join (`join("1.2.3.4")`, power on + P2..P4 on the Players
  button: that seat, `--join addr`); the bar's power button is the switch
  (off: local players; on: Play goes online, Stop leaves; set while
  stopped); playing, the host lets a joiner go and a joiner leaves or
  changes seat from the Players button: the host sends the joiner its world (a save
  of it) and the first free player (2..4), and every second the roster
  (who's in); every player connects to the host only (a star; was a mesh),
  sends it its keys and gets the host's states. Pings every
  second, 6 s of silence: gone; `bye` when leaving; Stop leaves. The same
  game on every side (checked by its name); one player per editor; the
  joiner's keys are its player's. Works on a LAN; over the internet the
  host's port must be reachable (forwarded). `--headless` plays online at
  the real pace (tests: suites' "online" line: a host and a joiner, the
  joiner's W moves the right paddle on the host).
- [ ] 🧪 **Through home routers** (runtime/nat.lua, no port forwarding): an
  introducer (`--introducer [port]`, console `introducer()`, UDP: its ports by name: any
  node with a reachable address, a privileged node's job) knows each host's
  room, tells anyone where it sees them (what's-my-address) and introduces a
  joiner to a host with every candidate (the public address, then the local
  ones). Both sides punch to all of them at once from the game's own socket;
  the first answer is the path (on the same network: a local address). No
  path in 3 s (a symmetric router): the introducer relays on a port of its
  own. `--via room@intro` / `host(port, "room@intro")` hosts that way,
  `join("room@intro")` / `--join room@intro` joins. Tests: `nat.lua` (a
  pretend internet: full cone, restricted, port-restricted and symmetric
  routers, each pair), suites' "routers" line (real sockets).
- [ ] 🧪 **Ports by name** (net.ports, r-lyeh's idea): a service's 8 ports
  come from its name (`net.ports("replay:pong")`, 20000..32767): FNV-1a of
  the name, then name + i times the golden ratio through Thomas Mueller's
  32-bit mixer (a bijection), in pure Lua, the same in C. A host takes the
  first free port of its game's (several hosts on one computer: the next
  ones; Windows' reserved ranges: skipped); `join("1.2.3.4")` asks all of
  them at once (`seek` -> `here`, the first host of this game) and 7777
  (the old default); the introducer sits on the first of
  "replay:introducer"'s ports whose next two are free too, and
  `room@1.2.3.4` finds it by asking all of them. Ports can still be given.
  Tests: `nat.lua` (the same ports on every Lua, an introducer on its 3rd
  port), suites' "by name" (two hosts on one computer, a joiner by
  address alone) and "routers" (no ports anywhere).
- [ ] 🧪 **Port prediction** (runtime/nat.lua): each player also asks the
  introducer's two probe ports (its port + 1, + 2) where it sees them, one right after the other; a router that
  gives each destination the next port (a step of 1, 2...) is symmetric but
  predictable, and the other side punches the next 12 ports in that step.
  A symmetric router facing any other kind: direct (it was relayed). Random
  ports, or symmetric on both sides: the relay. `c:mapping()` -> "same",
  "step N", "random".
- [ ] 🧪 **The lobby on the Players button**: power on, stopped, RMB on
  P2-P4: a menu (editor/menus.h, players.lua `viewer_lobby_items` /
  `viewer_lobby_pick`) of the hosts nearby (address, peer ID, who's in,
  free seats; a scan fills it in), *The first host nearby*, *Type an
  address...*, *Look again*. The tooltip shows this computer's ID.
- [ ] 🧪 **Deepisle** (`games/deepisle.lua`): a roguelite in one file. An
  island (the terrain generator) with three stairs down; three dungeons
  (the dungeon generator), 3, 2 and 3 levels deep, made from a seed as the
  game starts (`w:generate`; levels drawn with in-place `tilemap` rows).
  Walk into a monster to hit it (slimes, bats, skeletons, spiders, ghosts,
  imps, tougher deeper and in later dungeons); weapons (dagger, club,
  sword, spear, axe, mace) wear out with each hit and break to fists;
  chests and bones hold weapons, potions, gold; monsters drop some. Won
  when every monster of every dungeon is dead; R: a new island. The rules
  are data (`/data/rules`), the play is `/data/state` (saves, rewinds).
  Sprites: `games/common/deepisle.png` (`games/common/tools/make_deepisle.py`,
  pixel art as text). Suite: "deepisle" (stairs, a kill, winning, dying, R).
- [ ] 🧪 **Peer IDs** (runtime/nat.lua, players.lua): each computer has a
  7-character ID (Crockford base32: 6 characters and a check one, case and
  I / L / O forgiven, a dash allowed): its public key's hash (`nat.id_of`:
  SHA-512's first 30 bits). The key: an Ed25519 seed in `.network.lua`
  (`key = "<64 hex>"`, from the system's random bytes: `udp.random`,
  RtlGenRandom / /dev/urandom), with its introducers; `id()`,
  `introducers("1.2.3.4", ...)`. Proofs: "replay <what> <ID> <challenge>"
  signed (runtime/ed25519.lua: SHA-512 and Ed25519 in plain Lua, LuaJIT and
  5.4; checked against RFC 8032 and 40 random vectors). An introducer
  registers a room named by a peer ID only with its key's signature over
  that address's challenge (sent in "you"), checked once per address and
  key; its "intro" carries the key. A seek by ID sends a fresh challenge;
  the host's "here" signs it; the joiner ignores (and says) an answer that
  can't prove it. Old random IDs: replaced by the key's (the log says).
  `REPLAY_PEER_KEY` (64 hex): a fixed key, for tests. A host says
  its ID, answers `seek` with it, and registers it at its introducer (a
  room named by the ID). `join("TJHJDJX")`: the host nearby with that ID
  (1.5 s), then `ID@introducer`, else as a computer's name. Tests:
  `nat.lua` (IDs: every one checks, one wrong character never another
  ID), suite "peer id" (nearby, and through an introducer).
- [ ] 🧪 **A LAN lobby** (runtime/players.lua): `join()` with no address
  joins the first host of this game on the network with a free seat
  (broadcast `seek` on the game's ports; `s:broadcast()` in editor/udp.h);
  `lobby()` / `viewer_lobby_scan()` + `viewer_lobby()` list the hosts
  nearby (who's in, free seats). Suite: "lobby" (two hosts, a scan, a
  join without an address).
- [ ] 🧪 **The router opens the port** (runtime/portmap.lua): hosting asks
  the router (udp.gateway(): the default route's next hop) with PCP, then
  NAT-PMP, then UPnP-IGD (SSDP, the description over HTTP, SOAP
  AddPortMapping, with permanent-lease and port-taken fallbacks); renewed
  halfway through the lease, released on Stop and on quit. A joiner
  through an introducer asks its own router too, up to 2.5 s before it
  meets (both sides symmetric: direct when one side's port opened). A private
  external address, or one that isn't what the introducer sees: another NAT
  in front, not used. The opened address is one more candidate for the
  introducer. `portmap()` / `portmap(false)`; `REPLAY_PORTMAP=0` (the
  tests). editor/udp.h gains non-blocking TCP (`tcp.connect`, `tcp.listen`),
  `udp.open(port, "4")` and `udp.gateway()`. Test: `portmap.lua` (a pretend
  router on real sockets: each protocol, a taken port, permanent leases
  only, another NAT in front, nobody answering).
- [ ] 🧪 **IPv4 and IPv6 alike** (editor/udp.h): the socket is IPv6 with IPv4
  mapped in (dual stack: one socket talks to both; IPv4 addresses show as
  1.2.3.4), plain IPv4 where the system has no IPv6; names resolve to
  either; `join("[2001:db8::5]:7777")`, `join("::1")`. (Not tried here: the
  test machine has no IPv6.)
- [ ] 🧪 **Smoother replication** (net.lua): interpolation per node
  (`replicate = { by = 1, interp = true, delay = 0.1 }`: shown `delay`
  seconds late, between the two states that arrived around then: it moves
  every frame at any send rate); a predicted scope whose nodes change (shots,
  rocks, sparks) keeps guessing: each new state brings its new nodes and
  takes the gone ones, instead of the whole scope snapping to the owner's
  state every tick. Test: runtime/tests/net_smooth.lua.
- [ ] 🧪 **Interpolation by the sender's clock** (net.lua): every state carries
  the time its owner made it, and each peer keeps how far the others'
  clocks are from its own; an interpolated node is shown `delay` seconds
  behind the sender's time, so uneven arrivals (jitter) don't show.
  `snap` (a number, or per field: `{ x = 200, r = 3 }`): a bigger jump (a
  wrap around the arena, a serve) isn't blended, in interpolation and in
  prediction's corrections. pong's and asteroids' other players' paddles
  and ships are interpolated now (they were guessed from stale keys: the
  hiccups). Test: runtime/tests/net_smooth.lua.
- [ ] 🧪 **Lag compensation** (Gambetta part IV): each peer tells the others
  which of their times it is showing; `w.net:as_seen(path, t, ours)` gives
  where a player had its node when it was looking at ours as it was at our
  time t, `w.net:seen(player, ours)` how far it has seen, `w.net:now()` our
  clock; `replicate = { ..., hold = true }` holds a node back while a
  decision is pending. pong's host decides the ball's hits on player 2's
  paddle that way (systems/ball): what you hit on your screen is a hit.
  Test: runtime/tests/net_lag_comp.lua (150 ms each way: never misses; with
  it off, it does). As players' keys became commands, `as_seen` also
  answers for a host's node a player's commands drive (by the command it
  ran then).
- [ ] 🧪 **Classic client / server: commands, prediction, reconciliation**
  (Gambetta part II): a player's input node `{ by = N, cmd = true }`
  becomes a numbered command each tick, sent to the host with every one not
  yet acknowledged (an unchanged one without its contents); the host loads
  them in order, one a tick, and its states say which it had used. A host's
  node the player's keys drive, `{ by = 1, input = N }`, is simulated by
  that player at once and reconciled with each host state (its commands
  since the ack, run again: `w:rerun`, per-node systems only). pong's
  paddles and asteroids' ships work so (the host decides everything; shots
  appear a round trip after SPACE). Test: runtime/tests/net_reconcile.lua
  (150 ms, 10% and 30% lost: no jumps, a one-tick tap kept, both agree to
  the last digit).
- [ ] 🧪 **Fixed ticks in a session** (editor/world.h, players.lua): 60 a
  second, as many a frame as the time that passed (a minimized window at
  5 fps still keeps up; a stall catches up a quarter second at most). Out
  of a session: a tick a frame, as before.
- [ ] 🧪 **Round trips from clock echoes**: every clock message echoes the
  last one heard, so a player that owns nothing to send still measures
  its round trip.
- [ ] 🧪 **A star** (players.lua): each player connects to the host only (was
  a mesh); the roster says who's in, no addresses. Test: net_ghosts.lua.
- [ ] 🧪 **Exact ages for predicted nodes**: a state is compared with our guess
  from when its sender made it (its stamp on our clock: the offset less
  half the quickest round trip), not from its arrival less half a round
  trip: jitter stays out of the corrections (net_smooth.lua: 13% closer at
  80 +- 40 ms). Older guesses are dropped after each correction.
- [ ] 🧪 **No slow-frame spiral**: a frame spends at most 25 ms ticking; past
  that a session's game slows down instead of running ever more ticks.
- [ ] 🧪 **Systems after tiny-ecs** (ecs.lua; HELP 4.4): `filter = { any,
  none }` besides `requires`; each system's node list kept (worked out
  again when the tree, w:set/unset or a load changes it; `w:refresh()`;
  twice a second regardless), so a tick walks lists; `on_add` / `on_remove`
  as nodes enter / leave a list; structure changes count between systems
  (a node spawned by one runs in the later ones the same tick); `interval`
  (game time); `active = false`, or an `active` component on the system's
  node (its props row). 3000 entities: 0.97 -> 0.34 ms a tick (LuaJIT).
  Test: ecs_systems.lua.
- [ ] 🧪 **Draw order: layers** (render.h draw_layers, boot.lua
  viewer_layers): a `layer` component (inherited down the tree),
  `/data/layers`' `order` bottom to top, unlisted ones after by name,
  "default" for the rest; one pass a layer, tree order within. asteroids:
  sparks and shots in `fx` over the ships, the HUD in `hud`. (Per-layer
  y-sort: not yet.)
- [x] **Tree**: `New class` on `/classes`' menu; in `/assets`, `/docs` and
  `/saves` folders come before files.
- [x] **select / query / children from a kept order** (ecs.lua): the
  depth-first sorted node list is built once and kept until a node comes or
  goes or the ranks change (was: a walk with a sort at every node, each
  call). Ticks 3..10x faster: pong 0.83 -> 0.11 ms, asteroids 2.6 -> 0.6 ms
  (Lua 5.4); a session's network update 2..4x faster. A pattern's answer
  is kept too while the tree stays the same (asteroids asked for every
  entity once per rock per tick: it grew with the rocks squared), and
  only paths as deep as the pattern are tried.
- [x] **Code leaves looked for only when they may have changed**: a load, a
  spawn or a remove with code in it, `w:set`, a code leaf replaced, the
  order changed, and twice a second regardless (was: every component of
  every node, every tick).
- [x] **A folder world re-read only when a file changed** (disk.lua
  `stamp`: names, times and sizes; hostfs gives them): the twice-a-second
  poll read and compiled every file before. Unchanged files keep their
  value (and plugins' leaves too). Poll: 13 -> 1.6 ms here.
- [x] **Serializing**: identifier checks and long strings (code) quoted once,
  names sorted with the plain sort.
- [ ] 🧪 **Events** (`w:event(name, data)`, `on_event` in systems; net.lua
  `events`): one-shot things handed on at once locally and, from the host,
  to every player once and in order (resent until acknowledged). asteroids'
  sparks are a `boom` event each player turns into the same burst (a seed).
  Test: net_events.lua.
- [ ] 🧪 **Your own shots at once** (asteroids): SPACE makes a stand-in in your
  world (`/entities/mine`), replaced by the host's shot of that number
  (taking its place); `w.replaying` keeps replays from making it twice.
- [ ] 🧪 **Bundles and the game's network settings** (net.lua; NETWORK.md
  3.1): one datagram a peer an update (asteroids: 157 -> 81 packets a
  second); `config/net.lua` `{ rate, bundle, keys, budget, hz }`, read every
  update (a system can adapt them as it plays); the Network menu's send
  rate, once picked, wins. Test: net_bundle.lua.
- [ ] 🧪 **The Network button online**: on real sockets too, this editor's
  outgoing datagrams are held, lost or doubled as its quality says (and a
  player's own line); 100% leaves the network as it is. (It only applied to
  the simulated network before.)
- [ ] 🧪 **A binary, field-level network** (net.lua; NETWORK.md 7): messages
  are MessagePack (runtime/msgpack: lua-MessagePack 0.5.4, vendored
  unmodified, its test suite run on LuaJIT / 5.4 / 5.5; reading one runs
  nothing); snapshots are data (`w:capture`, `w:put`); deltas carry only
  changed fields, nodes relative to the scope; scopes travel by number,
  acks ride on clocks; `replicate.rate` for what everyone simulates
  (asteroids' rocks and shots: twice a second, at once when one comes or
  goes). asteroids online: 75 -> 14 KB/s both ways, pong 9. Export copies
  runtime/msgpack.
- [ ] 🧪 **Sending less** (net.lua; NETWORK.md 7.1): component-level deltas
  (`ecs.diff(a, b, true)`, `merge`), interest per scope
  (`w.net.interest`, `gone`), priorities with a budget (`priority`,
  `replica.budget`, a priority accumulator), commands without unchanged
  keys, clock times to 0.1 ms. asteroids online: 75 -> 50 KB/s; commands
  24 -> 3.5. Test: net_bandwidth.lua.
- [x] **docs/NETWORK.md**: the network in one page (model, tags, ticks, the
  techniques, messages, tests, limits).
- [x] **Replicas**: each peer owns scopes (`/players/alice/**`) and sends
  Quake-3-style snapshot deltas against the last acknowledged state.
  Survives loss, duplicates and reordering.
- [x] Deterministic RNG (Park-Miller), identical on Lua 5.1 / 5.4 / LuaJIT.
- [ ] 🧪 **Peers by tags** (`net.peer(world, endpoint, player)`): a player's
  peer owns the scopes of the nodes tagged for it (`replicate`), new ones
  too, and sends them to everyone; when a node changes hands (`by = 2` and
  player 2 joins / leaves) the old owner stops sending it and the new one
  starts. What others own shows what they sent last (local writes to it are
  undone: `Replica:enforce`), from its owner only. Round trips are measured
  (a patch out, its ack back: `peer:rtt(id)`). `Replica:disconnect`,
  `Replica:disown`, `Sim:close`.
- [ ] 🧪 **Prediction, per node** (`replicate = { by = 1, predict = true }`):
  everyone simulates it (no waiting for the owner); each state the owner
  sends is compared with our own guess from when it was made (`lag`
  seconds ago, default half the measured round trip), and that difference
  corrects now's guess and the ones kept, spread over `smooth` seconds
  (default 0.1): numbers move, anything else that differed takes the
  owner's, nodes appearing / going snap. `runtime/tests/net_players.lua`:
  pong, host + player 2, 10% loss: player 2's paddle (its own) moves at
  once and reaches the host, a client's write to the host's score is undone
  and to the (predicted) ball corrected, the predicted ball is 6 px off the
  host's on average (14 px shown as it arrives), the computer takes over
  when player 2 leaves.

## Viewer / editor (replay.c, editor/editor.c, editor/*.h)

**Running worlds**
- [x] Opens a **script** (`.lua` or `.hurdy` that returns a world), a **save()
  blob**, or a **world folder**. Everything reloads live when files change.
- [x] **Play-in-editor**: starts playing (`--stop`: on the authored world); Play runs a
  session; Stop drops play changes but keeps file edits made meanwhile.
- [x] **Save**: folder worlds flush to their files; save() blobs are rewritten;
  script worlds get `<name>.overrides.lua` (field-level, applied on load).
- [x] **Standalone mode** (`--standalone`): just the game, every key to the game.
  An exe with no `.c` files next to it runs standalone automatically.
- [x] **RMB on Play** (stopped): runs the world standalone in its own
  process; the editor hides and minimizes, then comes back when the game
  exits. LMB on Play plays; Pause and Resume work with either button. The
  other toolbar and timeline icons take RMB like LMB.
- [x] **Project picker**: with no world on the command line, `games/` is
  scanned (folders, `*.lua`, `*.hurdy`). One project opens directly; more
  show a list with each one's description (README.md or first comment);
  click to open, or the arrows (a gamepad: dpad / left stick) and Enter
  (A / START); ESC (B) quits. A path on the command line skips it. Its
  colours follow the saved Theme (`.preferences.lua`: dark or light).
- [ ] 🧪 **New project** (the launcher's last row; the launcher shows even when
  `games/` is empty): type a name (letters, digits, `_`, `-`; anything else,
  like `.` `?` `$` `:`, isn't taken as typed and says why), Enter makes
  `games/<name>.lua` from `runtime/template.lua` (`{{name}}` in it becomes
  the name) and opens it, with `play.png` copied as `games/<name>.png` (its
  icon: Export uses it); ESC cancels; an existing name is refused. (With a
  single project in `games/` it still opens directly: no launcher.)
- [x] **Renamed exe = game**: `pong.exe` opens `pong/`, `pong.lua` or
  `pong.hurdy` (next to it or in `games/`) and uses `pong.png` as icon.
- [x] Window title = world name. Own frame limiter (`--fps`, else the menu's FPS:
  default the monitor's Hz; slower unfocused / minimized, see the menu).
- [ ] 🧪 **Players** (the button between Rewind and Network; its icon is the
  four players' quarters, lit = in): a click (LMB or RMB) on a quarter
  (top-left 1, top-right 2, bottom-left 3, bottom-right 4; the cross between
  them: nothing) toggles that player, player 1 too: with nobody in, the host runs alone,
  a server ("server (nobody plays)"). While playing they join or leave at
  once; stopped, the choice waits for Play; Stop drops them all. The editor
  always starts with player 1 alone, and the choice lasts the session (never
  saved). The editor's world is the host (timeline, tree, probe,
  breakpoints, debug draw are its); player 1 plays in it; every other
  player is a peer that starts as a copy of the host's world, with its own
  view, placed by its quarter: 1 in, the whole area (no split); 2 in the
  same row (1+2, 3+4), side by side; in the same column (1+3, 2+4), one
  over the other; across (1+4, 2+3), and 3 or 4, the 2x2 grid, each in its
  own quarter (an empty one stays dark). Each view shows what the whole area would, smaller, and is named
  in its player's colour with its measured round trip ("P2 103 ms"). The
  view under the mouse gets the keyboard (framed in its player's colour,
  game view); gamepad N is player N (player 1 alone: every pad). Peers tick
  with the host (pause, speed, breakpoints stop them too), draw nothing on
  the overlay, and say their `dd.log`s as "P2: ...". Folder edits reach
  every player; a reload starts them all again from the host's world.
- [ ] 🧪 **Network** (signal bars, next to Players): the simulated network
  between the players, 0..100%. Presets: awful 0% (400 ms, 25% lost, some
  doubled), bad 25% (200 ms, 10%), fair 50% (100 ms, 3%), good 75% (50 ms,
  1%), local 100%; between two, their numbers blend (99%: 5 ms). Exactly
  100% (the default for now; 75% later) is no network at all: every player
  plays in the host's world, as local multiplayer, exactly as offline. A
  click: the next preset down (awful: local again); the wheel: 1% a notch.
  The bars fill like the old speed bars (partly lit between). Live; lasts
  the session.
- [ ] 🧪 **Network menu** (right-click the Network button; this session only):
  **Ghosts** (each view also shows, faint, the last state the owners sent of
  what it predicts: where its guess is corrected towards; in asteroids, on a
  bad line, the rocks trail their ghosts), **Send rate** (states a second,
  5..60, default 20; acks go at once) and **P1..P4 line** (that player's own
  connection: as everyone's, a preset, or cut; a packet takes the worse of
  its two ends). The button's tooltip shows the rate and the kB/s on the
  network. net.lua: `sim:link(id, {...})`, `replica.rate`. Tests:
  runtime/tests/net_links.lua, net_ghosts.lua.
- [ ] 🧪 **frame N** (the overlay) counts the game's ticks: it stops while
  paused and follows the timeline (a seek shows that time's frame).
- [ ] 🧪 **Speed** is a gauge now (the bars mean the network): the needle from
  x0.01 (left) to x4 (right), ticks at x1..x4.

**Rendering (render components, by convention)**
- [x] `transform`/`pos`, `color` (inherited), `lines`, `tris`, `rect`, `circle`,
  `text` (+ size), `sprite` (ASCII + palette), `ref` (instance of another
  subtree), `bounds` (picking shape), `hidden`.
- [x] Camera pan (drag) and zoom (wheel); reset button.

**Timeline**
- [x] Snapshot every 0.5 s of game time. Click/drag to seek (states between
  snapshots are blended); play resumes from there and drops the old future.
- [x] Snapshots keep only what changed: a node whose components are as they were isn't
  serialized again, and between whole ones (every 32nd) only the changed nodes' texts are kept
  (a field of 6000 actors where the camera moves: ~1 KB a snapshot, not ~1 MB).
- [x] Drawn as an **fps equalizer**: thin at the target fps, thicker where it dropped.
- [x] **Speed**: click for x1..x4 (rounds up from fractions); wheel for
  x0.01..x4.00 in 0.05 steps.

**Left tab**
- [x] **Tree** in run order; click to inspect; Ctrl+click multi-select;
  drag rows to reorder (writes `order.lua`).
- [x] **Property editor**: scrub numbers (Shift x10, Ctrl x0.1), toggle
  booleans, type Lua literals; multi-selection shows `--` for mixed values.
  Overridden fields are marked. Per-selection Save / Undo.
- [x] **Systems** in the props panel show run order `#n`, line count and
  language; drag to reorder; click opens the file.
- [ ] 🧪 **The left tab is Lite's** (plugins/sidetab.lua, editor/side.h): the
  tree and the properties drawn on Lite's surface left of its pane, with its
  fonts, colours and scrollbars, and its menus for the drop-downs; the data
  stays in the viewer (`host_world(fn, ...)` runs `viewer_*` there,
  `host_tab(cmd, ...)` the host's part). The mouse over the tab is Lite's,
  the keyboard too while a value or the filter is typed.
- [ ] 🧪 **One text editing, Lite's** (plugins/textproxy.lua): while a text
  box types (the tree's filter, a property, a menu's search, the bar's Lua
  prompt, a graph's edit box and comments, canvas.ui fields), an invisible
  editor view (a document of a line, or a few) is Lite's active view: keys go
  through Lite's keymap to its editing commands only (move / select / delete
  by char, word, line ends; cut, copy, paste, undo, redo, select all), the box
  reads back the text, caret and selection and draws them; mouse clicks and
  drags go to the view (placed where the box draws its text). The box's own
  keys first (on_key). The prompt is drawn by C and typed in Lite
  (lite_prompt; host_call "prompt run / leave / older / newer..."). Test:
  runtime/tests/textproxy.lua ("text boxes"), sidetab_typing.lua.
- [ ] 🧪 **One kind of popup menu, Lite's**: the right-click menus, the main
  menu, the Network and lobby menus, the tree's menu and the properties'
  drop-downs are all canvas.menu (plugins/contextmenu.lua), drawn over the
  whole window (`core.overlays`: Lite's surface is the window, its views
  laid out in the pane `host_pane()` gives). C sends a menu as text lines
  and gets the pick back (editor/menus.h, plugins/hostmenu.lua): a search
  box, submenus (a setting's values are one), scrolling when it doesn't fit.
- [ ] 🧪 **Main menu** (top-right of the tab). **Log window** (a checkbox) shows / hides Lite's Log tab (every
  message with where it came from; click opens the file at the line).
  Each click on it saves the settings to `.preferences.lua` next to the exe
  (`return { log_window = true }`). At start: `--log` / `--no-log` win, then
  that file, else hidden. (The tab's own log view is gone.)
  **Confirm close** (a checkbox, off by default): closing a tab with unsaved
  changes, or quitting (the window's close button, alt+F4) with any, asks
  first in an SDL dialog (Save / Save all, Don't save, Cancel); off, it just
  closes and the changes are dropped. Never Lite's status bar prompt.
  Quitting also asks about the world's own unsaved edits (tree, properties:
  the save icon yellow) first, then about Lite's files.
  **Theme**: dark (Lite's own, as it starts: its defaults or what
  `data/user/init.lua` chose) or light (ours: `themes/replay_light.lua`,
  the dark one turned over: the same teal / cyan for the caret, links and
  `+` actions, code hues darkened to read on white; plain code text a soft
  slate `#4f545d` so the colours are the highlights; strings green and the
  warning amber darkened, no yellow on white); a click or the wheel
  switches, at once: the editor, the tree and properties, the bar, this
  menu, and the node graph's canvas (`nodegraph/theme.lua: T.set_light`:
  a cool light grey `#c9ccd1`, its grid `#c1c4c9` / every 5th `#b5b9bf`,
  functions' frames a darker grey; the nodes' bodies `#dfe1e5`, a little
  brighter than the canvas as the dark theme's are, their text dark; the
  headers, sockets and value fields keep their colours, but the yellow
  number pins and loop sockets darken; the wires and grey sockets drawn on
  the canvas darken). The right-click menus (canvas.menu) take the light
  theme's popup colours (white, its selection for the hovered item, dark
  text), as the main menu; the project launcher's background is the
  theme's code background (`background`) in both themes. Saved as `theme = "light"`. Back to
  dark, every colour the light theme set goes back to Lite's own.
  **FPS** (the limit while focused: monitor, its refresh rate, or a multiple
  of 6: the usual ones 12, 18 ... 60, 72, 90, 120, 144, 180, 240), **FPS unfocused** (default 15) and **FPS minimized** (default 5;
  both: "as focused", or 1..60): LMB the next usual value, RMB the one
  before, the wheel a step (6 / 1); the menu stays open. `--fps` wins over
  FPS. A standalone game and test runs (`--shot`) don't slow down. Every
  change is saved to `.preferences.lua` at once. Every item has a tooltip
  (by the cursor) saying what it does and how; while the wheel turns a
  number, it shows at once. So do the toolbar's and timeline's wheel icons
  (opacity, network, speed): their tooltip, with the value, shows while
  wheeling. The wheel never hides a tooltip: it stays while the mouse rests
  on the icon. Once shown, moving within the same icon (menu item,
  timeline, console) keeps it; leaving it, or a click, hides it.
  **Reset editor** asks first (unsaved changes in open files would be
  lost), then deletes `.preferences.lua` and the project's `.workspace.lua`
  (open tabs, graph views, folded nodes, pinned references) and starts the
  editor again with the same command line; the old process quits without
  writing either back.
- [ ] 🧪 **Nothing logged is lost**: every message goes to Lite's log whatever
  is on screen (playing, editor hidden, Log tab closed), so opening the Log
  tab later shows all of it; what came before Lite started is replayed into
  it. Also written as it happens to `.output.txt` in the project folder
  (emptied at each start; never over 8 MB: past it the oldest half is
  dropped and logging carries on, so it always has the latest), to read
  after a run or a crash.

**Inspect**
- [x] Right-click in the game: the instance under the mouse; Alt+right-click:
  the asset/class part it was drawn from. Its source opens in the editor
  (folder: its files; script: the line that creates it).
- [x] Selection outlines; gizmos for every node (toggle); picking debug view.

**Overlay (editor/overlay.h)**
- [x] `dd.*` debug draw from Lua and code leaves: line, arrow, rect, circle,
  tri, cross, text — world or screen space. No-ops in standalone.
- [x] `dd.log` / `dd.warn` / `dd.error`, one atomic entry each, with
  `file:line`. `dd.log("!msg")` adds a compact traceback.
- [x] Stats top-right (fps, zoom/fade or mouse, mode, dpi); messages
  top-left (fading); bottom-right: keys/buttons/gamepad, frame, time + speed + state.

**Console**
- [x] One line of Lua on the live world (`w`, `sel`, `ls()`, `print()`),
  with history and clipboard keys.

**Embedded editor (Lite)**
- [x] Lite runs behind the game area. Two views for now: running (playing or
  paused) shows the **game**, stopped shows the **editor**. A short ESC while
  running stops (back to the editor); in the editor ESC does nothing; a long
  ESC goes to the game. Starts playing (`--stop`: stopped, in the editor).
- [ ] **Ctrl+O: the system's file dialog** (SDL3's; Windows, macOS, Linux
  with a portal or zenity), starting in the loaded game's folder (a folder
  game: `games/<name>/`), else `games/`; the file opens as a click in the tree
  would (a plugin's file in its plugin). No dialog on the system: Lite's own
  prompt, as before.
- [ ] 🧪 **Gamepads are always the game's**, in any view: buttons reach it like
  keys (`w.on_key(w, "pad a", down)`, `"pad dpup"`..., as the overlay names
  them); the left stick past half way as `"pad left"` / `"pad right"` /
  `"pad up"` / `"pad down"`, the triggers as `"pad lt"` / `"pad rt"`; not
  while stopped. Analog values: no game API yet. Every demo plays with a
  gamepad (dpad or left stick to move, A to jump / fire / play again, START
  to play again).
- [ ] 🧪 **A release goes where its press went**: a mouse button pressed into
  the editor is released there, wherever the mouse is by then and whatever
  the view; any release ends a camera drag, and the drag also stops when
  no button is held. (Before: a right-press on a graph released over the
  game's picture left the graph panning with no button down.)
- [ ] 🧪 **Classes in the property panel**: a node's component that has a
  class (`/classes/<name>`) says "class" on its header row and lists the
  class's fields too: those the node lacks dim (inherited: the class's
  value; changing one sets it on the node), those that differ from the
  class with a teal bar (the tooltip says the class's value; right-click:
  back to it). A value keeps its class's type (typing text into a number
  field is refused: "speed: a number, like in its class"). Selecting a
  class shows who uses it ("used by 2: /objects/a, /objects/b"). Test:
  `runtime/tests/classes_props.lua` (runs the viewer's Lua headless).
- [ ] 🧪 **Class members, described**: a class's components are its members,
  each one value saying its type and start value, and maybe its range or
  options: `hp = { type = "int", value = 10, min = 1, max = 20 }`,
  `mode = { type = "string", value = "slow", options = { "slow", "fast" } }`,
  `tint = { type = "color", value = { 255, 0, 0 } }`. Collections:
  `container = "array"`, `"set"` (`{ [k] = true }`) or `"map"` (keys of
  `type`, values of `values`; never a collection). A folder world writes
  the same thing as one file per member
  (`classes/shot/life.lua`: `return { type = "number", value = 1.5, min = 0.2, max = 5 }`),
  so the script and the folder read alike. A plain value is short for one
  (`life = 1.5`). On nodes they become widgets: min..max a slider (drag;
  steps of a hundredth of the range, or whole; CTRL+click types it; values
  kept in it), options a drop-down, a colour a swatch; values keep to
  their type (an `int` takes whole numbers only). `ecs.member` and
  `ecs.start_value` in ecs.lua. (Replaces the old `meta` component.)
- [ ] 🧪 **Editing a class upgrades its nodes**: change a class's field (in
  the panel, or its file on disk in a folder world) and every node using it
  whose value was still the class's old one (never overridden) takes the
  new one; a value the node set itself (`image = "my_player.png"`) stays.
  A field the class gains is filled where nodes lack it. The log says how
  many values moved. A class's Save / Undo carries its nodes along (they
  changed with it). "Overridden" means "differs from the class's value":
  a node that set the very same value counts as not overridden.
  `w:upgrade_class(name, before)` in ecs.lua does it.
- [ ] 🧪 **Components from a class**: an object (a node under `/objects` or
  `/entities`; not those folders themselves) and a `/data` node get a
  `+ component` row: a drop-down of your classes it has none of, then the
  plain types. A class adds that component, the class's values (copies).
  Right-click on an inherited (dim) field sets it on the node.
- [ ] 🧪 **Typed fields of its own (meta)**: picking a plain type in
  `+ component` (`vec3`, `node`, `int`...) adds a field named after it, its
  name open for typing right away (Enter keeps it), its type's starting
  value, and its type kept in the node's `meta` component:
  `meta = { velocity = { type = "vec3" }, target = { type = "node" } }`
  (a folder world: `objects/ball/meta.lua`). The values stay plain (game
  code reads `n.c.velocity.x`); `meta` holds the same descriptions as class
  members, so the field shows like one: `name [type ▾] [kind ▾]`, its range
  or options, then its **value**. Double-click / right-click the name:
  rename, remove (its meta entry follows; no typed fields left: no meta);
  retype, change its kind, its range or options: its value is kept if it
  still fits. `meta` is reserved (no member, field or class of that name;
  hidden in the panel), and a class's leftover `meta` (the old way) is
  ignored. `/data/rules` can have `win: int 1..20` with a slider, no class
  needed. The graph reads it too: in a script, a `w:spawn(path, { ...,
  meta = { ... } })` table's fields get their widgets (sliders, drop-downs,
  colours) and its meta's entries are "class member" nodes; in a folder
  world, `objects/ball/speed.lua` gets its type from `objects/ball/meta.lua`
  (a slider for a range...), `meta.lua`'s entries and `classes/<x>/<m>.lua`
  are "class member" nodes.
- [ ] 🧪 **New nodes**: `/objects` has `+ object`, `/data` has `+ data`, and
  any node under them has `+ child`: click, type a name (letters, digits,
  `_`, `-`), Enter. The new node is selected (an object starts with
  `transform = { x = 0, y = 0 }`); `+ component` gives it more. `/systems` has
  `+ system`: a node with an empty system
  (`return function(w, dt) end`), last in the run order: click its system
  row to write it.
- [ ] 🧪 **The tree's menu**: right-click a node: **Rename** (a `name` row at
  the top of the panel, typed: Enter renames it and what's below it; ESC
  keeps the name), **Duplicate** (a copy beside it, `ball2`, `ball3`...,
  with what's below it; selected, its name typed at once), **Delete** (it
  and what's below it, after asking; its parent is selected; Undo or not
  saving brings it back). Not for the root, the layout's roots or the
  built-in types. A class renamed renames its nodes' components too; a
  class deleted leaves them as plain components (the question says how
  many). A system renamed or deleted updates `/systems`' run order.
- [ ] 🧪 **/classes is a data editor**: selecting a class shows each member
  in two or three rows, a thin line between members:
  `name type kind` (type and kind: links), then, when it applies, its **range** (numbers:
  type `1..20`, `0..`, `..5` or `none`; both ends make a slider) or
  **options** (text: `w, up, i`, or `none`), then its **default** (last: it
  keeps to the range or options above it; edited with its widget). The kind
  is short: `var`, `[]` array, `()` set, `{}` map ( its tooltip says which, and a map's values), its list says
  `var`, `[] array`, `() set`, `{} map`. It all fits the tab's default width. Double-click the name to rename it, right-click it for Rename /
  Remove (its nodes follow). **type** lists the plain types and your
  classes; **kind** lists single, array, set and map, and map opens a
  sub-list of the types its values can have (its keys: the type; values
  are never collections). `+ member` asks for a name only: the member
  starts as a `bool` (false), and you pick its type after, as in UE5. A
  change keeps the default if it still fits, else it starts again; the
  class's nodes follow (never overridden values upgrade; their own values
  that no longer fit start again, and the log says so). A member of one of
  your classes' type is a copy of that class's members, their widgets
  inside it. Collections, on a class or a node: `+ item` (an array:
  appends its type's start value), `+ key` (a set or a map: type the key),
  right-click an item: out. `/classes` itself has `+ class` (a name;
  `boss ship`: a copy of ship's members); the new class is selected. The
  plain types are classes too, built in ("(built in)" in the tree, after
  your own classes): never saved, not editable, and not a component's class
  (a `rect` component stays yours). ecs.lua: `ecs.BUILTIN`, `w:builtins()`.
  - numbers: `int`, `number`, `angle` (degrees: a slider -180..180, wraps
    around; a range of its own if you give one)
  - text: `string` (options: a drop-down), `key` (a drop-down of input
    keys: space, enter, escape, tab, arrows, shift, ctrl, alt, a-z, 0-9),
    `asset` (a drop-down of `/assets/*`, or none), `node` (a drop-down of
    the nodes under `/objects`, or none; only ones that exist)
  - `bool`
  - vectors, one row typed `1, 2, 3` (or `{ x = 1, ... }`): `vec2`
    `{ x, y }`, `vec3`, `vec4`, `quat` `{ x, y, z, w }` (a rotation: kept
    normalized; starts at 0, 0, 0, 1), `rect` `{ x, y, w, h }` (no negative
    size)
  - colours, a swatch: `color3` `{ r, g, b }`, `color4` `{ r, g, b, a }`
    (0..255). (`color`, 3 or 4, is still understood, not listed.)
- [ ] 🧪 **Drop-downs in the property panel**: a member's type / kind, a
  value's options, a member's menu. Each shows as a link, like the node
  graph's "3 warnings": its value in its colour, underlined, bright under
  the mouse (no box, no arrow: it takes only its text's room). A click
  opens a list under the row
  (the current one marked); an item with a sub-list (kind's map) opens it
  beside the list when hovered; a click picks, a click elsewhere or ESC
  closes it. While open it has the mouse: a hand over its items, the arrow
  anywhere else, and nothing under it lights up or shows a tooltip.
  Typing filters it (any part of a name, any case: `co` leaves `color3`,
  `color4`); a search line sits on top (always on a list of values, an
  enum's options or a type, and on any list of more than 6; a short menu,
  like the kinds or Rename / Remove: once you type), `(none)` when nothing matches. Up / Down / PageUp /
  PageDown / Home / End move, Enter picks, Backspace takes a letter back.
  While a sub-list is open (hovered, or Right / Enter on its item; Left or
  Backspace on an empty filter goes back), typing filters it instead: `{}
  map`, then `ve` leaves `vec2`, `vec3`, `vec4`. A list taller than the
  window scrolls: the wheel, its scrollbar, the keys. The tree's RMB menu too.
- [ ] 🧪 **The graph reads /classes**: `w:spawn("/classes/paddle", { ... })`
  in a script, or a folder world's `classes/<name>/*.lua`, makes `paddle`
  a class in the graph too: a table that is a `paddle` component
  (`{ paddle = { ... } }`) is a `paddle` node with its members' widgets
  (sliders, drop-downs, colours; arrays `number[]`, maps `table<K, V>`) and
  `+ field: type` rows for the members it leaves out (one click: the
  member's value). In the class's own table each description is a "class
  member" node (its type and kind: drop-downs), and the Add menu's Types lists the classes
  (`w:spawn("/objects/x", { paddle = {} })`). The panel and the graph
  share one definition; pong's old LuaLS `local p` demo is gone
  (plugins/nodegraph/tests/playground.lua keeps LuaLS classes for the graph).
- [ ] 🧪 **The properties' right margin**: the rows end 14 px before the
  tab's edge; the scrollbar is drawn in that margin, never over a value.
- [ ] 🧪 **The left tab looks like Lite**: the tree, the properties, their
  drop-downs and tooltips draw with Lite's UI font (`style.font`: the
  same glyphs Lite bakes, uploaded once as textures) and its theme's
  colours: the side bar's background, `text` for names, `accent` for the
  hovered / selected item and headers, `selection` / `line_highlight`
  behind them, values coloured as Lite colours code (numbers, strings,
  literals, keywords), the caret's colour for `+` actions. Rows are as tall
  as the font. A theme or font change in Lite (e.g. `require
  "themes.github"`) shows at once, light themes too. The bottom bar's
  background, icons, timeline and console follow the theme as well, and
  the main menu. Rows start 12 px in (a margin like Lite's side
  bar). Scrollbars as Lite draws them (a 4 px thumb, `style.scrollbar`,
  `scrollbar2` under the mouse) on the tree, the properties and the
  drop-downs: drawn over what they scroll (the profiler's bars too); drag
  the thumb, or the wheel (fine wheels and touchpads add up their
  fractions). Without Lite (game only)
  it falls back to SDL's small font. (editor/ui.h: ui_begin, ui_text;
  editor/editor.c: editor_ui_*)
- [ ] 🧪 **The left tab's width**: drag its right edge (the line between it
  and the editor: a left / right cursor over it, the line bright) to make
  the tree and the properties (the class editor) wider or narrower. Its
  width is saved in `.preferences.lua` (`tab_width`, px, default 216);
  `--tab N` wins. A double-click on the edge: 216 again.
- [ ] 🧪 **The left tab's font size**: CTRL+wheel over the tree or the
  properties makes their font larger / smaller, a px a step (8..32), as
  CTRL+wheel does to Lite's code; the rows follow it. Saved as `tab_font`
  (unset: Lite's UI font, 14 px).
- [ ] 🧪 **Export**: the toolbar's second button (a box, an arrow out of it,
  right after Save) asks for a folder, then puts the open game there, ready
  to share: `pong.exe` (this exe, renamed: with no `.c` files beside it it
  runs standalone and opens `pong/` or `pong.lua` beside it), the DLLs
  beside the editor (`SDL3.dll`, `SDL3_ttf.dll`), `pong.png` (the game's icon:
  `games/pong/pong.png`, else `games/pong.png`, else `play.png`),
  `runtime/` (its `.lua` modules and `hurdyl/`; not `tests/`, `meta/` or
  the template) and the game (`pong/`, all but its dot files, or
  `pong.lua` and its `pong.overrides.lua`). It exports what's on disk: the
  message says so when there are unsaved changes. Done or not, it beeps
  (the system's sound: `rundll32 user32.dll,MessageBeep` on Windows,
  `afplay` on macOS, `paplay` on Linux, else a terminal bell) and says how
  it went in a message box and the log: OK (where, how many files, how
  big) or FAIL (what failed, gently; nothing outside that folder touched).
  It refuses the editor's own folder and one inside the game. Before it
  asks where, the game stops (if it was playing) and every Lua file it
  reads must compile as saved on disk (what it packs; Play's check, the
  editor's unsaved texts left out): one that doesn't opens at its line,
  with a message box, and nothing is exported. Elsewhere
  than Windows a folder game's exe is `pong.bin` (a file `pong` and a
  folder `pong/` can't share a name). editor/export.h; `--export-dir DIR`
  for tests.
- [ ] 🧪 **The left tab's split**: the line between the tree and the
  properties can be dragged up or down (an up / down cursor over it);
  it's drawn like Lite's draggable splits (3 px, teal, lighter under the
  mouse, aqua while dragged: `style.pane_divider*`), as is the tab's right
  edge; where it is, a % of the tab, is saved in `.preferences.lua`
  (`tree_split`), so it stays for the next session. A double-click: half
  and half again. Lite's own splits too: a double-click on one puts it half
  way (or its `default_divider`).
- [ ] 🧪 **How many nodes a folder holds**: each tree row with children shows
  it after its name, dimmed: `/ (44)`, `data (5)`, `input (2)` (all
  levels below it). The "tree N" header row is gone: the tree starts right
  under the toolbar.
- [ ] 🧪 **Lite's draw commands**: its frame's command buffer (lite.h
  rencache) is 8 MB. A frame that doesn't fit (`exhausted command
  buffer`, printed once) makes the next frame redraw everything, so no
  region is left stale (the dirty rects seen after dragging a tiny graph,
  then maximizing).
- [ ] 🧪 **Project plugins** (`plugins/`, next to `games/`; docs/PLUGINS.md):
  pure Lua. Every folder's `editor.lua` loads into Lite at start
  (`editor/3rd/lite/data/plugins/projectplugins.lua`); every folder shows in the
  tree as `/plugins/<name>`, its data leaves (`files.lua`, `config.lua`...)
  as components you edit and Save back to their files (Undo reads them
  again; never saved with the game). `P.open_with(exts, View)`: those files
  open in the plugin's tab instead of the text editor (the workspace reopens
  it). `P.menu(View, items)`: its right-click menu; `P.source()` /
  `P.reload()`: its code opened here / run again (its tabs swap to the new
  code, their state kept); saving its `editor.lua` reloads it too, and the
  tree's `/plugins/<name>` has `source` and `reload` links. A plugin's tab
  gets the wheel with CTRL too. Test: runtime/tests/plugins_mount.lua.
- [ ] 🧪 **Context menus with a search line** (`editor/3rd/lite/data/plugins/contextmenu.lua`):
  every right-click menu (the text, a tab, the plugins') is the node graph's
  (`canvas.menu` draws and drives them all: one look); it filters as you
  type (every item of every submenu, best first); Up / Down / PageUp /
  PageDown / Home / End, Right / Left into / out of a submenu (any depth),
  Enter, Backspace, Esc. The standard for
  plugins: `menu:register(predicate, items [, key])`, items a list or a
  function building it ({ text, command, info, checked }). A menu or
  submenu taller than the window scrolls: the wheel, a scroll bar to drag,
  the keys keep the selected item in view.
- [ ] 🧪 **Images in Lite**: `renderer.image.load(path)` (stb_image: PNG, JPG,
  BMP, TGA, GIF), `img:get_size()`, `renderer.draw_image(img, x, y, w, h
  [, color])`: a draw command Lite's redraw cache tracks (scaled, nearest,
  alpha-blended, only the visible part drawn).
- [ ] 🧪 **Texture viewer** (`plugins/texviewer`): PNG / JPG / BMP / TGA / GIF
  open in a tab: checkerboard behind (or dark / light), fit or 100%, the
  wheel zooms around the mouse, drag pans, double-click toggles fit / 100%,
  a pixel grid from x8; the file is read again when it changes; its
  `config` and `files` (the registry) are edited in the tree and apply at
  once. Right-click: fit, 100%, zoom, background, pixel grid, reload image,
  copy path, plugin source, reload plugin. CTRL+wheel zooms the image too.
  The checker's squares are a share of the monitor's height (`checker =
  1.5`: 1.5%), so they look the same at any resolution. A `canvas.View`.
  `plugins/texviewer/sample.png` to try it.
- [ ] 🧪 **Canvas API** (`editor/3rd/lite/data/plugins/canvas`; docs/PLUGINS.md): the
  node graph's visual language for any plugin's editor. `canvas.View` (a
  tab with a camera: pan, zoom, fit, grid, RMB menu, save / unsaved prompt),
  `canvas.GraphView` (a node editor: kinds of node, typed pins, wires;
  select, move, connect, add from a searchable menu, duplicate, delete),
  `canvas.draw` (rounded boxes, curves, wires, sockets, checker, fonts at any
  size, `vh` / `vw`: a share of the monitor), the shared colours, `to_lua`.
  The node graph draws with the same shapes and colours. Test:
  runtime/tests/canvas_graph.lua.
- [ ] 🧪 **The toolbar's volume** (a speaker after the eye; editor/sound.h,
  bar.h): every sound, the game's (SDL_SetAudioDeviceGain on its device)
  and the editor's (lite's previews: editor_set_volume); click 0% / 50% /
  100%, the wheel 5%; waves drawn by loudness, a cross when muted; kept in
  `.preferences.lua` (`volume = 0..100`, default 100). The toolbar's
  buttons 25 px apart: all seven fit the default tab.
- [ ] 🧪 **Plugins by category**: `P.category` (Audio, Code, Docs, Gameplay,
  Graphics, Levels, Online; none: Other, last): the main menu starts with
  them (*<category> > <plugin> >* its items), then *Editor >* (Log window,
  Confirm close, Full screen, Theme, Thumbnails | FPS, unfocused, minimized), Help, Reset
  editor (editor/menus.h); `lite_plugin_tabs()` lines carry the category.
- [ ] 🧪 **Markdown viewer, HTML and GitHub's extras**: `<p>` / `<div>` /
  `<center>` (centred lines with `align="center"`), `<h1>`..`<h6>`, `<br>`,
  `<a href>`, `<b>` / `<strong>`, `<i>` / `<em>`, `<code>` / `<kbd>`,
  `<hr>`, `<img>`; task lists (`- [x]` a ticked box, `- [ ]` an empty one);
  web links end in a small arrow (part of the link); the emoji our docs use
  (🎮 ✔️ ✅ 🧪 💤 🔜 💡) drawn as pictures of our own as tall as the text
  (`plugins/markdown/emoji/`, drawn by `tools/make_emoji.py`: the fonts have
  none). Enough for docs/README.md as GitHub shows it. `<!-- comments -->`
  hidden, on one line or across several (kept inside code blocks); `&nbsp;`
  a space that stays (indents: never collapsed or trimmed at a line's
  start); link titles as tooltips: `[text](url "title")` (or `'title'`),
  `![alt](src "title")`, `<a href title>`, `<img title>`.
- [ ] 🧪 **docs/images/**: small pictures for the docs (README, HELP): square
  crops of screenshots, 320 x 320, never scaled (its README.md lists them).
- [ ] 🧪 **Markdown viewer** (`plugins/markdown`): `.md` files open rendered
  on a canvas view: headings (anchors as GitHub makes them), paragraphs,
  bold / italic / code spans, links (`#heading`: scrolls there; another
  `.md`: shown in the same tab, Backspace back; any other file: its tab; a
  folder: its README.md; `http...`: the browser; paths next to the file,
  else from a folder above it or the project's), images (`![alt](file)`,
  `<img src= width=>`, `<br>`: their pixels at the text's zoom, never wider
  than the column; the web's: their alt text), nested and numbered lists (code blocks inside items), fenced code, quotes,
  tables (columns shrink and wrap to fit), rules; HTML tags dropped. The
  text flows to the tab's width (at most `width` px, config.lua); the wheel
  scrolls, CTRL+wheel sizes the text; keys: arrows, page up / down, home /
  end, backspace (back after a link). RMB: back, size, Edit as text (the
  file in Lite's editor), reload, copy path, the contents (sections, their
  headings in submenus; type to find), source. Read again when the file changes. Backgrounds take the
  opacity (the game shows through).
- [ ] 🧪 **/docs**: a folder game's `docs/` (made the first time) as the tree's
  `/docs` root, after `/config`: its `.md` / `.txt` files, in folders
  (`ecs.is_file`: never in the world's save). RMB: New document (`<name>.md`
  with a `# title`, selected and opened), New folder; Rename / Duplicate /
  Delete on disk at once, with Undo. Click: open (rendered). Props: edit,
  title, words and bytes, file. Test: runtime/tests/config_saves.lua.
- [ ] 🧪 **Folders end in `/` in the tree**: a node with children, a layout
  root, a folder of `/assets`, `/docs` or `/saves` (`docs/`, `rocks/`);
  files (`design.md`) and leaf nodes don't.
- [ ] 🧪 **Every tab's menu** (`editor/3rd/lite/data/plugins/tabmenu.lua`, RMB on a
  tab): close it, the ones to its right, the unmodified ones; copy path,
  browse folder; a tab that flips: its toggle (`Toggle graph / Lua`,
  `Toggle preview / text`).
- [ ] 🧪 **"Plugin: <name>" last in a plugin's menus** (after a divider; alone
  when the menu has nothing else): a submenu with its
  common commands: Source (editor.lua and its data), Reload ("restart" for
  the node graph), Settings (config.lua), Files it opens (files.lua), About
  (README.md), Browse folder, and any a plugin adds (`P.menu_items`). On
  every plugin view's right-click menu (contextmenu.lua: `ContextMenu.last`),
  and on the node graph's background menu. Plugins' own "Plugin source /
  Reload plugin" items moved there.
- [ ] 🧪 **Submenus in right-click menus** (contextmenu.lua): an item `{ text,
  sub = items }` opens beside it when hovered (or Right / Enter; Left
  closes it); typing searches their items too ("Plugin: x > Reload").
- [ ] 🧪 **The node graph's settings** (`plugins/nodegraph/config.lua`): grid
  (snap), rebuild delay (typing), the flow's colour and fade, the zoom under
  which nodes are plain boxes, the most zoom, the header colour per kind of
  node. Saved (in the tree or as text): every open graph takes them at once.
- [ ] 🧪 **A bold font for the canvases** (`data/fonts/font_bold.ttf`: Roboto
  Bold 2.137, the same family and version as `font.ttf`, Apache 2.0):
  `canvas.draw.font(px, mono, bold)`. The markdown viewer's bold text and
  headings use it (before: each glyph drawn twice, a pixel apart).
- [ ] 🧪 **Atlas packer** (`plugins/atlaspacker`): an atlas is two files,
  `<name>.atlas.lua` (Lua data: `sources` = files, folders or names with `*`
  next to it, `exclude`, padding, max size, power of two, rotate; and,
  written by CTRL+S, `image, w, h, frames = { { path, x, y, w, h, deg }... }`)
  and `<name>.atlas.png` (the sheet; no `*.atlas.png` is ever packed). Its tab: a toolbar (*+ Add...* with path
  suggestions, files dropped on the tab, *Remove*, *Save* lit while the
  sheet on disk is older, Fit / 100% / Text), the sprites by source with
  thumbnails (hover: `x` out, `+` back in for the left-out ones), the sheet
  as it will be written (C: `renderer.image.compose`) with the hovered and
  selected images framed, and a settings panel (steppers, checkboxes; the
  output; the selected image). Every edit goes into the `.atlas.lua`'s text
  (unsaved, undoable there) and packs again; changed images too. MaxRects
  (best short side fit, the biggest first, turned a quarter when that fits
  better: `deg = 90`), the smallest sheet that fits. The tab flips to the
  text (its own icon: a framed grid). `New atlas` in `/assets` (its
  template). In the game: `image = { "/assets/<name>.atlas.lua", frame =
  "ship" }` (C: the frame, turned back upright; the atlas read again when it
  changes), or any part of a picture with `src = { x, y, w, h }`.
- [ ] 🧪 **Cut atlases** (`cut = "lcd_on.png"` in an `.atlas.lua`): no packing;
  each frame a named part of one picture (`{ name, x, y, w, h }`). Its tab:
  *Find segments* (C: `renderer.image.regions`, every 8-connected patch that
  shows, a frame `seg<n>`), drag on the picture to mark one (asks its name),
  double-click to rename, Delete, Ctrl+S; *Cut from a picture instead...*
  turns a packed one into it. The game: frames by name, and `at = "sheet"`
  (render.h): drawn where the part is in the picture, the picture centred
  on the node.
- [ ] 🧪 **Parcels** (`games/lcd/`): a Game & Watch-like game, offline, one
  player. An LCD "off" picture (glass, printed chutes, every segment faint)
  as the root's image, a cut atlas of the "on" picture (51 segments: the
  worker, parcels by chute and row, breaks, misses, a seven-segment score),
  a node per segment (`at = "sheet"`), a game system on a beat (it
  quickens), an lcd system lighting the segments; taps count (a press and
  its release in one frame). Stopped: every segment shows.
- [ ] 🧪 **Two-part extensions** for plugins (`files.lua`: `"atlas.lua"`):
  `ui.atlas.lua` is the atlas plugin's, not a Lua file's (Lite's
  projectplugins, the tree's `/assets`, its templates, `edit file`). A name
  with a dot is never a world leaf, so it stays an asset.
- [ ] 🧪 **Plugins in several files**: `P.require(mod)` / `require
  "plugins.<name>.<mod>"` load `plugins/<name>/<mod>.lua` (ahead of Lite's
  own plugins); `P.reloadable = false` for one that can't reload live (the
  node graph: a restart).
- [ ] 🧪 **Tabs that flip** (`editor/3rd/lite/data/plugins/tabflip.lua`): the icon left
  of a tab's name shows the file the other way, in place: a Lua file's text
  <-> its node graph, a markdown file's text <-> its preview (which shows
  the editor's text as you type, saved or not, and keeps the place: the
  caret's line one way, the top line the other). Each side is kept for the
  next flip. Icons: a Lua text tab shows two nodes and a wire (to its graph),
  a markdown text tab a book (to its preview); the other view's tab shows
  Lite's text lines (back to the text). The tab's tooltip and its menu's toggle say which. Plugins add
  kinds with `tabflip.register` (docs/PLUGINS.md); the node graph is one.
- [ ] 🧪 **Help** (F1, or the main menu's *Help*, the build's year and month): `docs/HELP.md` (in a plugin's tab: `plugins/<name>/HELP.md` when there is one; next to
  the exe, else the working folder) in the markdown viewer; from the game
  view the view turns to the editor. F1 is the viewer's (never the game's;
  not standalone).
- [ ] 🧪 **Material editor** (`plugins/materials`): `.mat` files as node graphs
  (colour, value, UV, texture, mix, multiply, scale, output), the example of
  a plugin on `canvas.GraphView`. `plugins/materials/sample.mat` to try it.
- [ ] 🧪 **Hex editor** (`plugins/hexedit`): any file, any size: read off disk
  in 1 MiB chunks (eight kept), so gigabytes open at once. Offset, hex, text;
  type hex digits or text (TAB) to change bytes, kept aside (lit) until
  CTRL+S writes only those bytes in place; undo; find hex or text forward /
  back (F3), replace all (the same length: edits; another: the file streamed
  to a copy and swapped), go to an offset, copy the selection, the values at
  the cursor (u8 .. f64, LE / BE). Long searches run in the background with
  their progress (ESC stops). Any file: *Open tab with > Hex editor*.
  Tests: runtime/tests/hexedit_file.lua, plugins_new.lua.
- [ ] 🧪 **Particle editor** (`plugins/particles`): `.pfx` effects (rate, burst,
  max, cycle, loop, emitter shape, life, angle / spread, speed, gravity, drag,
  spin, size and its variety, colours start / end, blend, squares) played live
  in the middle (drag the emitter); fire, smoke, sparks, explosion, fountain,
  rain, snow, magic built in (`samples/`). The simulation (`sim.lua`) has no
  Lite in it: a game can run it.
- [ ] 🧪 **sfxr editor** (`plugins/sfxr`): `.sfx` sound effects. DrPetter's
  sfxr (MIT) ported to Lua (`runtime/sfxr.lua`: the synth, the seven
  generators, randomize, mutate); its sliders, the waveform with a playhead,
  every change played (the editor's sound: `host_audio_play`, editor/editor.c),
  undo / redo, Export .wav. Seven samples (`samples/`). Games play them:
  `w:sound("jump")` plays `assets/jump.sfx` (`runtime/sound.lua` renders it
  once, again when the file changes; `editor/sound.h`: sixteen voices mixed by
  SDL). Not while replaying (rewind, scrub) nor from a peer's world.
- [ ] 🧪 **Sound graph editor** (`plugins/soundgraph`): `.soundgraph` sound effects as
  node graphs on `canvas.GraphView` (wires, ties, the selection box, Align):
  oscillator, noise (white / pink / brown, seeded: the same in every Lua),
  envelope, slide, LFO, value, gain, mix, ring mod, filter (RBJ biquads: seven
  types, cutoff modulated in octaves), echo, reverb (Freeverb), distortion,
  bitcrush, a channel vocoder; each node's settings as sliders inside it
  (drag, SHIFT finely, double-click: default; lists cycle), audio and control
  wires, a wire looping back read a sample late. Rendered offline
  (`runtime/soundgraph.lua`, in a Lite thread: the editor doesn't stop) and
  played at each change; the sound in a strip at the bottom with a playhead
  (a click plays); undo / redo; Export .wav. Four samples (laser, explosion,
  bell, robot). Games: `w:sound("laser")` plays `assets/laser.soundgraph` (no
  `.sfx` of that name), rendered once. With the host's C², rendered by C written
  from the graph (runtime/soundgraph_c.lua, ~12x; Paulstretch: kernels/paulstretch.c),
  the same samples as the Lua to the bit. Tests: `soundgraph.lua` (pitch, filters,
  envelope, echo, the same noise in every Lua), `soundgraph_edit.lua`, c2_kernels.lua.
- [ ] 🧪 **Game audio** (`editor/sound.h`, `runtime/sound.lua`): sound files
  `.wav` (dr_wav), `.ogg` (stb_vorbis), `.mp3` (dr_mp3), `.flac` (dr_flac),
  read with SDL_LoadFile (UTF-8 paths) and decoded from memory to 16-bit,
  cached (64 clips; again when the file changes). Sixteen voices, each an
  SDL_AudioStream on one device: volume, pan (-1..1, baked into a stereo
  copy), pitch (`SDL_SetAudioStreamFrequencyRatio`), loop (a get-callback
  puts it again), a bus; more than sixteen: the one nearest its end goes
  (loops last). Music: streamed (a get-callback decodes as it plays),
  looping, crossfading between two slots (the decoders never move: they
  point at themselves). Buses sfx / music / voice under the master volume;
  the device pauses with the game, Stop silences everything and the buses
  go back to 100%. `w:sound(name, opts)` -> a handle, `w:sound_set`,
  `w:sound_stop`, `w:music(name, { volume, fade, loop })`, `w:music(false)`,
  `w:bus(name, v)`; `host_audio_info(path)` -> seconds, channels, rate.
  Tests: `audio` (all four formats, pan / pitch / loop, 20 sounds at once,
  buses, music crossfade, silent while replaying; `runtime/tests/audio/`).
- [ ] 🧪 **Input actions** (`runtime/ecs.lua`): `/config` `actions = { jump =
  { "space", "pad a" } }`; `w:action`, `w:pressed`, `w:released` (this tick),
  `w:axis(neg, pos)` (a bound stick's value from `w.pads`), `on_action(w,
  name, down, player)` for the world and every system, per player; `w:bind`
  rebinds on this machine (`saves/bindings.sav`, read once), `w:bindings()`.
  Test: `actions` (both Luas).
- [ ] 🧪 **Collision helpers** (`runtime/collide.lua`, the global `collide`
  in systems; `runtime/meta/collide.lua` for the node graph's pins): overlap
  with a normal and depth (circle / box / both), point tests, rays (slab),
  sweeps (a moving circle against a box with rounded corners, circles,
  boxes: the fraction where they touch), reflect (with a bounce), slide,
  node shapes (rect / circle at their transform, scaled), a uniform grid. Test:
  `collide` (both Luas, and inside a system).
- [ ] 🧪 **Tilemap editor** (`plugins/tilemap`): `.tmap` maps in layers (a
  row of hex cells per line: diffs show the cells changed); Paint (a stamp:
  one tile or a rectangle of them), Rect, Fill, Erase (RMB), Alt+LMB picks;
  layers shown / hidden, added, removed; resize; undo / redo; the cell under
  the mouse. Its tileset: 62 tiles of 16 x 16 in a 256 x 256 sheet, drawn by
  code (`tools/make_tiles.py`), ours, CC0. `map.lua` has no Lite in it (a
  game can read the maps). `samples/island.tmap`. Test: plugins_more.lua.
  In the game: the `tilemap` component, `{ "/assets/level.tmap", layer =
  "ground" }` (or a layer's number; none: all of them), drawn from the node's
  top left in one batch, reloaded when the file changes (edit it while the
  game plays). Its tileset beside the .tmap, or the plugin's own
  (`plugin:tiles.png`: from plugins/tilemap, exported with the game).
- [ ] 🧪 **Tilemap layers: z and decals** (2026-11): a layer's `z` (the draw
  order); *+ decals*: a layer of pictures placed freely (a tile of the
  tileset or a picture beside the map; x, y, deg, scale, flip): placed with
  a click (a tile, or any picture: *Picture...*), dragged, turned (`,` `.`), flipped (H), scaled (`-` `=`), removed
  (RMB, Delete), undo. render.h draws them (`layer = "*"`: all, by z);
  `tmap.decals` / `tmap.order`; lite's `renderer.draw_image` takes a turn
  and a flip (args 11, 12). (test: tilemap_decals)
  `w:asset("level.tmap")`: the map's data, for the game's rules. A layer
  given in place: `tilemap = { rows = { "0001..", ... }, tileset, tile, size }`
  (maps a game makes as it plays: `w:generate`).
  Round 2 (2026-10): **areas** (named rectangles and polygons, props) and
  **splines** (named Catmull-Rom paths, closed or not, props) in the `.tmap`
  (`areas`, `paths`), the Area (A) and Spline (C) tools (drag out / move /
  size, click points, Enter / ESC, a point dragged, Delete, the half-cell
  snap, SHIFT free, name and props on the right, undo); `runtime/tmap.lua`
  for games (the global `tmap`: cell, area, contains, areas_at, path, spline,
  length, at); **Tiled's `.tmx`** read by `plugins/tilemap/tmx.lua` (an XML
  reader, base64, inflate for zlib / gzip: plain Lua; orthogonal maps, tile
  layers in groups, infinite maps' chunks, the first tileset (embedded or
  `.tsx`), object layers as areas / paths with their properties; notes for
  the rest: other tilesets' cells, flips, image layers, text objects); a
  `.tmx` opens in the editor and saves as a `.tmap` beside it; `digits = 4`
  (a tileset of more than 256 tiles: four hex digits a cell, the editor, the
  renderer, path.lua). (tests: tmx.lua, suite "tilemap_shapes")
- [ ] 🧪 **Bullet editor** (`plugins/bullets`): `.bullets` files: patterns
  (kind ring / fan / random, count, spread, aim or angle, spin, rate, volleys,
  delay, speed, accel, curve, life, size, colour, sprite, split into another
  pattern at an age), ships (hp, score, size, speed, the pattern they fire),
  waves (when, which ship, count, gap, path: down / sine / dive / zigzag /
  sweep / arc, x, a sweep's height, spacing, mirrored, a pattern of their
  own) and a boss (hp, size, score, phases: from what part of its hp, which
  patterns). The preview: the pattern at a draggable player, or the stage
  played (a Time slider replays it up to a moment). Undo / redo, renames
  follow everywhere, untitled files (the main menu's <category> >; saved where
  the open game reads them: games/common/ or assets/), Import from... (another
  file's patterns and ships, names made unique), the play field's size in
  the file. The stage (waves, the boss's arrival, sway and phases) is one
  runner in runtime/bullets.lua (`stage_new`, `stage_step` -> events,
  `stage_kill`), used by the preview and by Starfall alike. The
  simulation is `runtime/bullets.lua`, the same in games (`w:bullets(name)`,
  plain-data state: it saves and rewinds; a `bullets` component draws
  hundreds in one batch). Tests: `bullets.lua`, `bullets_edit.lua`.
- [ ] 🧪 **Dungeon generator** (`plugins/dungeon`): `.dungeon` settings
  (seed, size, rooms, room sizes, loops, theme stone / cave / crypt / wood,
  torches, clutter, doors, the map's path, the tileset) make a `.tmap` in
  three layers (ground, decor, top): rooms placed without overlap, joined
  by a spanning tree plus some loops, doors where corridors meet rooms. A
  live preview, undo / redo; Ctrl+S writes the map and reloads its open
  tilemap tab. The generator (`gen.lua`) needs no editor. The stone
  theme's walls are auto-tiles (`auto_walls`: outlined where they meet the
  floor).
- [ ] 🧪 **Terrain generator** (`plugins/terrain`): `.terrain` settings
  (seed, size, scale, octaves, island, the heights of water, beach, hills
  and snow, dry land, trees, flowers, shores) make a `.tmap`: value noise
  (a seeded lattice, smoothstep-blended, octaves), a second noise for dry
  land; bushes, flowers, tall grass, cacti, rocks on `decor`; the water's
  shores as auto-tiles. The second maker of `.tmap` (plugins/chain).
- [ ] 🧪 **A generator's tab** (`plugins/genview`): the settings on the
  right, the map made at once in the middle, what it made and the file it
  writes on the left; Seed / New seed, undo / redo, Save and make, Open the
  map, the chain registration. The dungeon and terrain generators are each
  a gen.lua and a few lines of panel.
- [ ] 🧪 **Auto-tiles** (`plugins/tilemap`): the tileset gains four kinds
  of 47 ("blob" sets: water with shores 64.., stone walls with edges 111..,
  lava with a crust 158.., grass with ragged edges 205..: drawn by
  tools/make_tiles.py, the old tiles unchanged); `tiles.lua` names them
  (`auto`); map.lua `M.autotile` sums the 8 neighbours of the same kind (N
  1, NE 2, E 4, SE 8, S 16, SW 32, W 64, NW 128; a corner only with both its
  sides; off the map counts as the same) and picks the mask's place among
  the 47 (`M.BLOB`): inner corners too. 16-tile kinds (4 neighbours) still work. The
  editor re-picks round each edit (Paint, Rect, Fill, Erase), *Auto-tiles*
  off / on, *Auto-tile this layer*. Tests: `autotile.lua`,
  `dungeon_chain.lua` (paints water, the terrain generator).
- [ ] 🧪 **Plugins that feed other plugins** (`plugins/chain`): a maker
  registers what it makes (`chain.register{ ext, makes, build }`); its
  results carry `made_by`, and the tilemap editor's *Made by* section
  regenerates or opens the source; two makers of `.tmap` now (dungeon,
  terrain). Test: `dungeon_chain.lua`.
- [ ] 🧪 **Game input: the mouse and analog pads**: `w.mouse` (world units,
  buttons held, inside) and `w.pads` (sticks, triggers) every frame; a world
  that asks (`/config` `window.mouse`) gets presses on the game area while it
  plays (no camera drag), `window.cursor = false` hides the pointer there.
  Scripts' assets in `games/common/` (shared; exported with the script).
- [ ] 🧪 **Dialog plugin** (`plugins/dialog`, first take): `.dialog` files, a
  character's lines and the player's answers (`0 Hi! [1,2]`, `1 Yes -> 3`,
  `#topic ...` lines: the answers to "Tell me more about <topic>" once the
  player knows it, `:emote:`, `{...}`, `{wait 2}`, `//` comments; `--` ends a
  conversation: a line leading past it, or back up to an earlier line,
  ends the talk, and the next one starts there). Opened
  as a chart (the lines, the answers beside them, arrows to what's next, the
  topics below; double-click: its line in the text; the tab's icon flips to
  the text, coloured by `language_dialog.lua`; the chart follows the typing).
  **Edited in the chart**, all through the text (undoable): drag a box (its
  place kept as `//@dx,dy` at the end of its line, ignored by games); drag
  from its right edge (a socket) onto a line: a choice of it if it has
  choices, else its `-> N`; onto nothing: a new line `N ...` there, linked;
  RMB: Add answer, Add next line (in the chain), Unlink, Delete line / topic
  (the arrows to it go too), Reset position, New line, New #topic; Ctrl+Z /
  Ctrl+Y, Delete, Ctrl+S. (test: `runtime/tests/dialog_edit.lua`)
  Games: `w:dialog(name)` and `d:begin / update / typed / choices / advance`
  (`runtime/dialog.lua`, one parser for both; its state is world data). Demo:
  `games/fairyland/`. Open questions in its README.
- [ ] 🧪 **TrueType text** (SDL3_ttf, editor/render.h): `text = { "Hello", font =
  "sans" | "sans-bold" | "mono" | "/assets/x.ttf", size = 24 (pixels), align,
  fallback = "/assets/emoji.ttf" }`; built-in fonts in `runtime/fonts/` (Roboto,
  Roboto Mono; exported with a game), any `.ttf` / `.otf` of a game's assets;
  fallback fonts for missing glyphs (emoji: colour emoji with a colour font and
  a FreeType that reads it; DejaVu's monochrome symbols checked here); drawn
  with SDL3_ttf's renderer text engine, fonts (16) and texts (256) cached, scaled
  by the transform and zoom (not turned); picked like any drawing.
  `w:text_size(text, font, size)` (host_text_size; an estimate without a host).
  No font: the 8 x 8 debug font, as before. Used by games/tutorial.lua.
- [ ] 🧪 **Tutorial** (`games/tutorial.lua`, "Light the beacon"): a game finished
  by using the editor, sixteen cards (Play, walk, picking on, pick the
  beacon, picking off; while it runs: its intensity to 100 (0..100: it
  lights, the lamp, the light's ring and halo), its pulse speed to anything
  but 50 (1..100: the ring and halo pulse, 50 = once a second); rewind; the
  window maximized; the eye; then the code: CTRL+G to the keeper's speed (the
  line found in the file), its node graph beside the text (CTRL+\: it lands
  on that line), 120 changed in either (the other follows), fast wired into
  speed in the graph (the "code" event's text: `local speed = fast`), Restart (or
  Pause and Play: `viewer_unsaved_take`, the script's code leaves made again
  from the editor's text, the world kept): the keeper walks at the new speed,
  unsaved; done; every card is the ring's note (no card in the game),
  `w:point_at(name, note)`, editor/bar.h `draw_point_note`, with a dim footer
  (where you are, the language, the keys);
  R starts over; nothing saved: it plays the same every time; no sounds), its
  words in `games/common/tutorial.loc` (English, Spanish, French; L cycles
  them), drawn in bold TrueType with a shadow, a line too long made smaller
  (`w:text_size`), each waiting until it sees it
  done; the steps are data (`/data/tutorial`: title, lines, what to point
  at); where you are is a savegame (kept through Stop and reloads). Built on
  two hooks: **the editor heard by the game** (`on_editor(w, what, data)` in a
  system, and `w.on_editor`: start, playing / paused / stopped, select, edit,
  seek, save, view (the eye: editor / mixed / game), picking, tab (the game's
  file as text / graph: editor.c `editor_file_view`), code (unsaved), cursor
  (its line); `w.editor`: the
  same, to read any time; `viewer_editor_frame` in runtime/boot.lua, called each frame by
  replay.c's `editor_watch`; `prop_assign`, `viewer_hist_seek`, `viewer_save`
  report theirs) and **the editor pointed at** (`w:point_at(name)`: a pulsing
  ring around a toolbar button, the timeline, the console, the tree, the
  properties, the game, or the game file tab's flip icon; editor/bar.h `draw_point_at`). (test: suite
  "tutorial", headless)
- [ ] 🧪 **Localization plugin** (`plugins/localization`, `runtime/loc.lua`):
  `.loc` files (CSV: `key,en,es,#note`; quoted fields with commas, quotes,
  line breaks; `#` columns are notes). Plurals per CLDR (one / few / many...:
  rules for English-like, French, Slavic, Polish, Czech, Arabic, Welsh,
  Irish, Romanian, Lithuanian, none: Japanese, Chinese...; `key|one` rows),
  `{n}` / `{name}` filled in; a missing text: the source language's, else
  the key. Games: `w:tr`, `w:language` (saved for this machine),
  `w:languages`, `w:tr_file`; `w:asset` / `w:sound` / `w:music` read
  `assets/<language>/` first. The tab: the table (missing red, long
  orange), the key's texts, plural forms, languages, import (.po: by
  msgctxt or the source text; .csv: merged) and export (.po a language with
  gettext plurals, .csv); edits through the text (undo), the icon flips to
  it. Options menus: `type = "language"`. Hop's texts in English, Spanish,
  French. (tests: `loc.lua`, `loc_edit.lua`)
- [ ] 🧪 **Pathfinding** (`runtime/path.lua`): grids (solid, costs), A*
  (4 / 8 ways, no cutting corners), jump point search (the same costs as
  A*, fewer cells), line of sight and smoothing, flow fields, A* on any
  graph, a tilemap's layers as a grid. `w:path(from, to, opts)` (world
  points) and the global `path` in systems. The tilemap editor's Path tool
  (P). Fairyland's fairy follows the player with it. (tests: `path.lua`,
  `tilemap_path.lua`)
- [ ] 🧪 **Boids** (`plugins/flock`, `runtime/flock.lua`): separation,
  alignment, cohesion, goal, leader, wander, obstacles (circles, solid
  cells), predators, the field's edges (bounce, wrap), a spatial grid for
  neighbours; their own seed (replays the same). `.flock` files and a tab
  like the particle editor's (kinds, a predator and rocks to try, sliders);
  `w:flock(name)`, `f:look` (tris), `f:dots` (bullets). Demo:
  `games/flocking.lua`. (tests: `flock.lua`, `flock_edit.lua`, "flocking")
- [ ] 🧪 **Node graph: align, tidy, snippets** (`plugins/nodegraph/arrange.lua`):
  the selection's menu: Align > (edges, centres, middles, space across /
  down), Tidy (columns by the data and flow wires among the selected), Save
  as snippet (`plugins/nodegraph/snippets/<name>.lua`: the code as Copy has
  it, its locals as `$name`); the Add menu's Snippets. Moves are tag edits
  (one undo step). (test: `nodegraph_arrange.lua`)
- [ ] 🧪 **Options menu plugin** (`plugins/options`): `.options` files, a
  game's settings screen in the style of Lyra's (UE5): a title and tabs on
  top (or sections only), sections, a line about the focused item, Reset /
  Apply / Discard at the bottom, "* not applied" while edits wait. Items:
  bool, enum, slider (min, max, step, a dead zone that snaps to the ends,
  and to 0 inside a -..+ range; percent or a format), text box (max length,
  password: shown as `*`), button (an action: an event for the game, or
  close / reset / apply / discard). Keys and pads: arrows / WASD / dpad /
  stick, held ones repeat; Shift: a slider finely; Enter / Space / A; Q / E /
  Tab / shoulders: tabs; Escape / B / Backspace: back, which asks (Apply /
  Discard / Cancel) when edits aren't applied; Y applies, X resets. A text
  box types the keys' letters (Shift: capitals). Sliders with `bus =` set
  that sound bus as they move (`live`), Discard puts them back. Applied
  values saved for this machine (`w:savegame`: `saves/<name>.sav`), read
  back (what no longer fits: the default). One file for the game and the
  editor (`runtime/options.lua`): `o:layout` gives rects and texts, which
  `o:draw` makes nodes of (under `/entities`: never on disk; the menu's
  node's transform and layer) and the tab draws as its preview (a monospace
  font as wide as the game's 8 px one). Its state is world data
  (`/entities/options_<node>`). The tab: the outline (add a tab, a section,
  each kind of item after the selection; up, down, delete; tabs on / off),
  the preview to try (mouse and keys; it follows the selection and the
  selection follows it), the fields; every edit rewrites the text (one undo
  step), the text typed by hand shows at once (broken: the error over the
  last good one), the tab's icon flips to it. Template: `templates/
  options.options`. Demo: `games/hop/` (O / Start). (tests:
  `runtime/tests/options.lua`, `options_edit.lua`, "hop options")
  Round two: the mouse in games (`o:update(w, st, dt, node)`: hovering a row
  focuses it, a click presses it, a held press drags a slider; the menu
  takes the game area's mouse only while it's open: `w.wants_mouse`), the
  pad (LB / RB tabs, dpad / stick, A, B / Home / Back / Start back), key
  binding items (`type = "key"`, `action =`: Enter, then a key or pad
  button; Backspace: the game's keys; applied with `w:bind`), full screen
  (`window = "fullscreen"` on a bool: `host_window`: the window full screen
  and the game's own size, /config window, scaled to fill the game area,
  beside the tab in the editor; exported games too; in the editor, Stop
  undoes it). ESC in the editor: a game with a menu (`w.wants_escape`, or
  `/config window.escape = "game"`) gets a short ESC; a long one stops.
  The tab's preview takes the mouse the same way (drag its sliders). Hop:
  jump / left / right are actions now (`config/actions.lua`), rebindable in
  its menu; a Display tab with Full screen.
- [ ] 🧪 **Open tab with >** / **Open beside with >**: every way a file opens
  (text, node graph, preview, its plugin, hex), in a tab here or in the pane
  beside (the way it shows: a copy; its other view: kept in step), in a
  tab's, the text's and a plugin view's right-click menu, once each (a tab's
  menu leaves out its view's own items); the tree's assets: both.
  `plugins/openwith.lua`: plugins register more.
- [ ] 🧪 **Main Menu > <category> >**: the plugins that show a tab, each opened in a
  tab apart (the particle, sfxr and tilemap editors: untitled, saved where
  asked; the others ask for a file). Hovering one: its menu, its commands
  with their keys (`P.commands`: the node graph's Find, Changes and diff,
  breakpoints...; the hex editor's, the tilemap's tools...), then its
  settings, about, source, reload.
- [ ] 🧪 **Node graph: RMB on a chip** (a variable read, left of its pin): that
  pin's menu, as on the pin.
- [ ] 🧪 **Shared widgets** (plugins/canvas): the node graph's popup menus
  (`canvas.menu`), its text field (`canvas.field`), its tooltips and notes
  (`canvas.tip`) are now everyone's; a scroll bar (`canvas.scrollbar`, the
  hex editor's and the panels': drag it); `canvas.ui` gained a list, a
  stepper, a text field and tooltips. The atlas's panels are `canvas.ui`
  now (they were its own); the tilemap's layers are a list, renamed in a
  field. The node graph's own right-click menu got *Open tab with >* / *Open beside with >*. Canvas
  tabs say "Saved" on themselves (`self:flash`). Test: plugins_more.lua.
- [ ] 🧪 **canvas.picker**: the node graph's colour picker, shared (the graph
  uses it, and `canvas.ui`'s colour rows); `canvas.ui:tiles` (a tile sheet
  to pick from); `renderer.draw_image` draws a part of an image (a tile).
- [ ] 🧪 **canvas.ui**: a side panel of widgets for plugins (headings, buttons,
  sliders, checkboxes, choices, colours; it scrolls), shared by the particle
  and sfxr editors (docs/PLUGINS.md).
- [ ] 🧪 **Gizmos for the selection**: the toolbar's Gizmos button shows the
  gizmos of the selected nodes and everything under them (`/` selected: all
  of them, as before).
- [ ] 🧪 **Tree filter**: the box above `/`. Typing shows the nodes whose name
  holds the text (any case) and the nodes leading to them, folded or not;
  with a `/` in it, their paths (`/rocks`: what's under any rocks). With `*`
  or `?`: a glob (2026-11), over names (`ship*`, `r?ck`) or, with a `/`,
  over paths as `ecs.match` (`/objects/*`, `/systems/**`, `rocks/*`: under
  any rocks). Enter keeps it, ESC or its x empties it.
- [ ] 🧪 **Game modules and ownership** (runtime/ecs.lua): a code leaf named
  `module` (e.g. `data/lib/space/module.lua`) is loaded with `require "space"`
  from any system, never run as one; edit it and the systems using it
  rebuild (through other modules too). `w:owns(node)`: does this world decide
  for it (the replicate tag, its own or a parent's) or only predict it.
  Test: runtime/tests/modules.lua.
- [ ] 🧪 **Textures in the game**: the `image` component, `{ "/assets/ship.png",
  w = 36, h = 36, color = {...}, smooth = false }` (or just the path): a
  picture from the game's `assets/` folder, centred on the node, turning and
  scaling with it, tinted by `color`. Loaded once (stb_image, an SDL texture),
  read again when the file changes. A missing one: a magenta box.
- [ ] 🧪 **Asteroids** (`games/asteroids/`): two ships against rocks that keep
  coming, who lives longest wins, the record top-centre. Player 2 is a coop
  AI until a second player joins. Textures from `assets/`; over the network
  the host owns the round and the rocks, each player its ship and shots.
  Test: runtime/tests/asteroids.lua (AI vs AI for 4 minutes, and two players
  over a bad simulated network).
- [ ] 🧪 **Starting**: no file = the home (the content browser on `games/`,
  else the folder it starts in; 2026-11); a `.lua` / `.hurdy` / `.c2` /
  folder = a game, it runs; any other file = an asset, opened by its plugin
  (the game it's in loads, stopped; else no world), and exit code -1 when no
  plugin opens it. A game played from the home loads in the same editor
  (replay.c `world_switch`: the old one stopped, its pictures dropped, the
  new one loaded and played, its file in a tab, the window's title its
  name). The old project launcher stays behind `--pick` (its tests).
- [ ] 🧪 **The window's place** (2026-11): a person's run opens at 75% of the main
  display's work area, centred; lite's workspace (`.workspace.lua`) keeps the
  window's place, size, display and maximized (`host_call("window?")`), and the
  next start puts it there before showing it (replay.c `window_place`: only on a
  display it still overlaps; maximized: that display's work area). No resize
  once shown.
- [ ] **Retina / HiDPI** (on by default; `retina = false` in `.preferences.lua`
  turns it off, read at start; no effect where the display has no more pixels
  than points): the window gets the display's own pixels; everything is laid out in
  points at the display's scale, Lite runs with `SCALE` = the density on a
  surface of real pixels (its text, graphs and previews sharp), the left
  tab's text from Lite's glyphs baked at that size (sharp too); the game area
  and the overlay drawn into textures of the display's pixels (a render
  target keeps its own scale: set to the density), the launcher's window and
  a game played on its own (`--standalone`, an export) too. `REPLAY_SCALE=2`
  tries it in a 2x window (the launcher too).
- [x] **`--help`** (`-h`, `-?`): every flag, printed (the list is
  [CMDLINE.md](CMDLINE.md)).
- [ ] 🧪 **No console window on Windows** (MSVC): the GUI subsystem
  (`/SUBSYSTEM:WINDOWS`, main as the entry); started from a console, output
  still goes there (AttachConsole).
- [ ] 🧪 **Assets in the tree** (`/assets`): a folder game's `assets/` files that
  a plugin opens (texture, material...), never saved with the world; click /
  `edit` opens one in its plugin; `+ folder`, `+ <kind>` from the plugins'
  `templates/`. Test: runtime/tests/assets_mount.lua.
- [ ] 🧪 **The tree's menu** (RMB): `New folder` / `New <kind>` in `/assets`,
  `New node` / `New component` on `/objects`, `/data`, `/systems` and below,
  `New component` on `/config`: the new row is typed at once in props (as
  Rename). `Rename`, `Duplicate`, `Delete` act on the whole selection when
  the right-clicked node is in it (Rename: one after another). Under
  `/assets` (and `/saves`) they happen on disk at once: a rename renames the
  file or folder, a delete moves it into the game's `.trash`.
- [ ] 🧪 **Thumbnails in /assets**: the files a plugin previews (its
  `config.lua`: `thumbnails = "image"`; the texture viewer's are on) show
  under their folder as a matrix of cells, after its other rows: the
  picture (aspect kept; small art in whole pixels) and its name without the
  extension. A cell is a node: click selects (CTRL adds), RMB its menu,
  double-click opens it. Size: the main menu's Thumbnails slider (off,
  16..80 px; drag it, or LMB / RMB / wheel a step), saved as `thumbnails`
  in .preferences.lua (default: off). Each line of cells is a few tree rows
  (viewer_outline's kind `g`), so scrolling and the scrollbar stay in rows.
  Later: animated previews, overlay buttons (play / pause). Test:
  runtime/tests/assets_mount.lua.
- [ ] 🧪 **Undo** (the tree's menu: `Undo <what>`, or CTRL+Z with the mouse over
  the tree / props, not while typing): New, Rename, Duplicate and Delete,
  last first; a multiselect action is one level. A folder game keeps the
  stack on disk: level n is `.trash/<day>/<n>/` (n: its place in the
  stack), with its `undo.lua` (the steps) and the files it moved; the top is
  the highest n, an undo empties and removes it, and the next load reads
  them back. A clean quit forgets the stack (`viewer_history_forget`, from
  replay.c after its main loop): each `undo.lua` goes, a level with files
  becomes `.trash/<day>/deleted-<hhmmss>-<n>/`, an empty one goes. After a
  crash the levels are still there: the next session can undo. Undoing a New
  moves what it made to `.trash/<day>/undone/`. No redo yet. Tests:
  runtime/tests/assets_mount.lua, tree_undo.lua.
- [ ] 🧪 **/config**: the project's settings, as the `/config` node's
  components (`config/window.lua`: `{ w =, h =, title = }`, the game area's
  size and the window's title when it opens; else the root's `screen`).
  Edited in props like any node, saved with Save. Test:
  runtime/tests/config_saves.lua.
- [ ] 🧪 **/saves**: savegames. A game calls `w:savegame(name, t)` (data only,
  a name of `[%w_-]`) and `w:loadgame(name)`; a folder game's go to
  `saves/<name>.sav` (else memory), shown in the tree as `/saves/<name>.sav`
  files (never in the world's save): props show what's in one, `edit` opens
  it as text, the menu renames / duplicates / deletes it. Local to the
  machine (Export leaves `.sav` files out). Asteroids keeps its record there. Test: runtime/tests/config_saves.lua.
- [ ] 🧪 **A Lite frame that fails still ends**: its update and its draw run
  protected (core/init.lua: `core.frame_try`): an error in one view's draw
  leaves just that view short; the frame ends (`renderer.end_frame`, its
  command buffer emptied), the clip stack is reset each frame. Before, the
  first error stopped the frame for good: Lite's area stayed black (only a
  divider line drawn) and the commands piled up to `exhausted command
  buffer`. The error goes to lite's log and `.output.txt` once per distinct
  message (editor/editor.c `host_error`, replay.c logs `editor_error()` when
  `editor_error_seq()` moves). The whole traceback (the error buffer is 8 KB).
  The black area / "exhausted command buffer" / hover glitches came from
  `nodegraph/theme.lua` losing `C.active` and `C.hover` (behind a comment):
  restored; `runtime/tests/theme_colors.lua` now checks every `C.<name>`
  the graph uses exists, in both palettes.
- [ ] 🧪 **A narrow tab's toolbar**: buttons that don't fit before the menu
  are left out, instead of drawn over each other and into the editor.
- [ ] 🧪 **Window changes repaint Lite whole**: maximize, restore, resize,
  shown, another display, fullscreen: Lite redraws everything and sends it
  all, then again 3 and 15 frames later (Windows can drop a texture's
  contents after the event; the text editor, the only part not redrawn
  every frame, kept old pixels).
- [ ] 🧪 **The tree's rows**: drawn as a tree (Windows style): each level has
  a line down its siblings (├ / └ on each row, from `/` down), and a node
  with children has a small `-` / `+` box centred on that line (the box's
  middle pixel is the line's: both come from the same constants in tab.h);
  a stub runs from the line to the name, and an open branch's children
  hang from that stub, 11 px a level. The editor starts with every branch
  closed but `/` (its roots show). A click on the box closes / opens that
  branch (for this session; selecting a node, from the game or a new one,
  opens its branch). In a layout world every root shows, in the layout's order, even
  when it isn't there (dim, empty); `/classes` is dimmed, `/entities` and `/tmp` are
  teal and say "(not saved)"; the roots can't be dragged.
- [ ] 🧪 **Hovering a tree item** while the game runs or is paused and shows
  (opacity over 0%): what that node draws, and its children, outlined in
  teal (the selection stays yellow).
- [ ] 🧪 **`set global`**: an assignment to a name no local declares (a
  global) is titled `set global`, not `set`.
- [ ] 🧪 **A syntax error in a graph shows where it is**: the text doesn't
  parse, the graph is the last good one; the node closest to the error
  (the last statement starting at or before its line) gets a pulsing red
  halo, and the message (top-left, red) is a link: a click glides there,
  selects that node and puts the text's cursor on the error's line.
- [ ] 🧪 **Coloured warnings and errors in Lite**: the status bar's message
  (icon and text) and the Log tab's line are amber for a warning and red
  for an error, the node graph's own colours (`style.warn`, `style.error`
  in Lite's style.lua: the graph's theme takes them from there). The
  viewer's messages map by level (info, warning, error: `core.log`,
  `core.warn`, `core.error`).
- [ ] 🧪 **Play checks that the code compiles first**: every Lua file the
  game reads (the script, or every `.lua` / `.hurdy` file of the world
  folder, and every module it required), as the editor has them (unsaved
  text wins). The first one that doesn't compile: logged with its
  `file:line` (a click in the log opens it), shown in the editor (its graph
  if one is open and has nodes: that line's node selected and centred, the
  message flashed on it; else its text, cursor on that line), and the game
  doesn't start. Rewind (when stopped) checks too. Test:
  `runtime/tests/play_check.lua`.
- [ ] 🧪 **Play uses the editor's unsaved files**: Play runs the game as it is
  on disk, except files changed in the editor and not saved yet: those win
  (like UE), so small changes show live before saving. The world is built
  again from them when they change what the game reads (scripts, required
  modules, folder worlds, systems' source), the viewer's own edits since it
  was loaded go on top, and the log says "play: with the editor's unsaved
  changes". Nothing is written. (`viewer_unsaved`: reads through io.open and
  require see the editor's text.)
- [ ] 🧪 **The view is the game's opacity** over the editor (the 2nd toolbar
  button, an eye), in any state: 0% the editor only, 100% the game only, between:
  the **mixed** view. Layers: the game (with its overlay: selection,
  gizmos) at the back, Lite on top; Lite's backgrounds (views, the current
  line, the active tab, the minimap, canvases: node graph, materials, the
  texture viewer's checker and grid) take 100% minus the opacity as their
  alpha, so the game shows through; text, selection and popups stay opaque
  (Lite renders premultiplied ARGB from transparent; `lite_bg(c)` in
  replay.lua). **One value** (V->fade, 2026-10: it was one per state, with
  2 s automatic fades): Play takes it to 100%, Pause to the eye's value
  (V->blend, 75% unless set), Stop to 0%, in 0.3 s (replay.c fade_to /
  fade_step: ease-out 1 - (1 - p)^3, at most 50 ms a frame); while Play's
  runs, the editor's whole picture fades too (`editor_alpha`). A click on
  the eye: at 0% or 100% to the eye's value, else to 0%; the wheel 5% up /
  down, kept as the eye's value (5% .. 95%: `.preferences.lua` `blend`);
  the tooltip says which. Picking turned on at 0%: the eye's value.
  `host_fade()` (tests): the opacity, fading?, the keys the game's?, the
  eye's value. Test: run.lua's `auto fade`.
  Play/pause only moves time. Input follows the opacity: 100% gives the game
  the mouse and the keys (RMB picks); 0% gives them to the editor; mixed:
  the mouse is the editor's, and while playing the keys are the game's
  (V->keys_game: set by Play and the eye, cleared by a click in the editor
  or the tab, F1, Pause / Stop; Ctrl+keys, menus and the tab's fields: the
  editor's) (keys the game held are released when it loses
  them). Gamepads always go to the game. ESC stays the viewer's (short:
  stop; held: the game's ESC). The flow
  (orange wires, beads, values) shows whenever the game runs or is paused
  and its opacity is under 100% (at 100% the editor is hidden: none). Stopped, keys never reach
  the authored world. ESC while running still stops.
- [x] Lite's Log opens as a tab (one only); tab close buttons; Hurdy syntax highlighting.
- [ ] 🧪 **Node graph view** (`plugins/nodegraph/`, a project plugin since
  2026-10; it was in Lite's folder): a Lua file as a
  graph, in a Lite tab beside its text. Right-click in a Lua file (editor view)
  > "Open as node graph". One node per statement (expressions as code),
  functions as frames, control flow top-down (branches side by side, loops
  indented with a wire back), nested functions as their own frames. Hover a
  node: its data wires (where its values come from / go). Click: jump to the
  line. Rebuilt live as the text changes; a syntax error keeps the last graph.
  Lua only (Hurdy later). The tab is restored with the workspace.
- [ ] 🧪 **Diff changes since opened (graph diff sketch)**: "N changes" top-right
  of a graph (teal, a link like the error / warning / breakpoint counts)
  opens a list of the texts the graph was rebuilt from (newest first, time
  and "line 45: +2 -1"). Undo takes one off the count and the list, redo
  puts it back (each state keeps the document's undo position); a new edit
  after an undo drops what was undone. Kept per document: a graph tab closed and opened again
  keeps it; a document already changed when its first graph opens starts
  from the file as saved. A click on one diffs that state against now, on
  the current graph: added nodes outlined green, changed amber, removed ones
  as red ghosts where they were, moved ones (dragged: their offsets changed)
  also where they were, at 25%; a second click or the list's [x] goes back
  to the graph as it is. Nodes pair by kind, title and which of the alike.
  64 states. In `nodegraph/diff.lua`, apart, to become a plugin with its own
  tab later.
- [ ] 🧪 **The workspace is relocatable**: `.workspace.lua` keeps files inside
  the project folder relative to it (`./games/pong.lua`), so the project can
  be moved or its folder renamed; files outside it stay absolute. Always
  with `/` (Windows takes it too): the same file on every platform.
  `.preferences.lua` holds no paths.
- [ ] 🧪 **Graph layout lives in the source**: drag a node (or a function's header)
  to move it, right-click it to cycle its colour. Written as comments through
  Lite's document (undo works): `--@node dx=60 dy=20 color=#e06c75 alpha=0.6`
  on its own line above a statement, `--@frame dx=40` at the top of a function
  body. Code sharing its line takes inline ones right before it:
  `if hit then --[[@node dx=48 dy=72]] tp = 0 end`, a one-line function
  `function(who) --[[@frame dx=40]] print(who) end`, an `until` or
  `elseif` that doesn't start its line. Expression nodes: `--@expr slot=2`
  for the one feeding pin 2, `slot=3.2` for the one feeding pin 2 of that
  one (`math.sqrt` inside `string.format` inside `dd.text`). Every node can
  be moved: `runtime/tests/nodegraph_moves.lua` drags each node of every
  file headless (move, move again, back: the text as it was); tests.lua runs
  it on tests/. Far out (under 40% zoom) the sockets don't take clicks, so
  a drag always moves the node. dx/dy are offsets from the automatic layout, so placed nodes keep
  their spot when other code changes. A frame (a function) and floating code
  carry everything in them; a node moves alone (UE style: its expression
  inputs, an `if`'s branches and a loop's body stay). The automatic
  layout snaps every node to the grid; an override (dx / dy) applies on top
  exactly as written, and floating code keeps its own place. An `elseif`
  keeps its tag on the line above its `elseif`. Dragging back to 0 removes
  the line.
- [ ] 🧪 **Edit expressions in the graph**: click a node to select it (every text
  view of the file follows: one in another pane is brought up, one in a tab
  of the same pane scrolls there too). The other way too: a click in the text
  selects, in every open graph tab of the file, the innermost node holding the
  clicked code (an expression node over its statement, a statement over its
  function) and scrolls it into view if it's off screen; double-click its expressions — or the title of a `set` for its
  targets — to edit them in place (Enter applies, a click elsewhere cancels).
  Only that span of text is rewritten, and only if the whole file still parses
  (otherwise the error shows and you keep editing); comments and formatting
  elsewhere are untouched. Undo works. Expressions holding a function are
  edited inside that function's own frame.
- [ ] 🧪 **Rename variables in the graph**: double-click the title of a node that
  declares names — `local a` (no value), a loop's variables, a function header
  `name(params)` or a lambda's `(params)` — and type the new names. The
  declaration and every use follow, by Lua's scoping rules (`resolve.lua`),
  not by text search. The edit is refused if any name would end up reading a
  different variable (a capture, or hiding a global such as `math`).
  A "new local" (`local x = …`) renames on its pins instead: double-click a
  variable's name, or RMB on its row > "Rename variable b" (its title isn't a
  name). A "set" (`p.speed = 3`) works the same way: double-click a pin's name
  to change what's set (`p.mode`), its box to change the value; the title
  edits nothing.
- [ ] 🧪 **Flow pins (UE style)**: statements have a white flow input (left of the
  header) and flow outputs (right): one unnamed for plain statements,
  `then` / `else` for if and elseif, `done` / `body` for loops (titled
  `for`, `for each`, `while`; the loop variables are output pins), `body`
  for repeat and `done` for until; return / break end the flow; a
  function's header starts one. White wires join them (filled pins are
  wired, hollow ones aren't). As in UE, a loop body's end isn't wired back
  to the loop. A `goto` has a faint wire to its label (same function). A
  function definition isn't a step of the flow around it.
- [x] **Node graph tests**: `runtime/tests/tests.lua` checks the parser, layout,
  names and diagnostics headless on every game file; `runtime/tests/nodegraph_ui.lua`
  drives the editor itself (clicks, drags, menus, keys; 41 checks):
  `replay games\pong.lua --stop --lite "dofile('runtime/tests/nodegraph_ui.lua')@3" --frames 900 --shot ui.bmp`.
- [ ] 🧪 **Rebuild pacing**: typing in the text rebuilds the graph once the typing
  pauses (0.2 s); edits made in the graph rebuild it right away.
- [ ] 🧪 **Start node**: every graph has a red "start" node at the top left: the
  file's flow (what runs when it's loaded) begins there. Wiring its flow out
  into floating code puts that code first in the file.
- [ ] 🧪 **Deleting (UE style)**: the Delete key or RMB > Delete removes the
  selection after disconnecting it: reads of the variables a deleted
  statement declared become `nil` (and show their red error), the
  statements after it in its block lose their flow in and float (they stop
  running) instead of joining up with what came before; a deleted
  expression node leaves `nil` in the pin it fed, and only it goes: the
  expression nodes that fed it stay, as floating code where they were
  (`math.max(-lim, math.min(...))` deleted: `-lim` and `math.min(...)`
  float, ready to wire elsewhere; a call floats as `(f(x))`, a value with
  its result pin, and goes back in as `f(x)`); floating code goes whole.
  The same for statements: their expression nodes stay, floating; a
  deleted branch or loop (if, while, for, repeat, do) takes only itself:
  its bodies float where they were drawn, and an if's `elseif ... end`
  chain floats as an if of its own. An elseif can be deleted on its own
  (its clause goes, its body and condition float). Code sharing its line
  (`if c then b.hidden = true return end`) deletes just its text. Checked
  by deleting every node of pong.lua, plugins/nodegraph/tests/playground.lua and
  plugins/nodegraph/tests/move-00.lua in turn, each time checking that the file still parses,
  no floating code breaks and no node is lost. A repeat and its until go
  together: select both (either alone refuses). A label goes alone: the
  flow runs on through where it was (a goto to it then shows "no visible
  label"). A function's header takes the whole function (and its `---@`
  lines); a lambda's header leaves `nil` in its pin. A call statement of a
  deleted function reads `;(nil)(...)` (the `;` keeps the line above from
  swallowing it). Select all + Delete empties the file of code. An
  expression inside floating code (an `ipairs`'s table) deletes on its own,
  like in the flow. A
  function written into a deleted statement floats as its frame (its body's
  nodes shown; its `fn` out wires it back). Floating code keeps its names
  (only live code reads `nil` for a deleted variable; a write keeps its name).
  What's left keeps its place: the nodes that would slide into the room the
  deleted ones took get offsets (`--@node dx=`) holding them where they were
  drawn (one undo brings it all back).
- [ ] 🧪 **Floating nodes**: the Add menu (RMB on the background) drops the new
  statement right under the mouse, out of the flow (it doesn't run until
  wired; its flow in stays hollow). It's kept in the text as a comment block,
  `--[==[@float dx= dy= ... ]==]`, right before the end of its function (or of the file), placed
  from the function's header. Drag a flow out (white) onto its flow in (or
  its flow out onto a statement's flow in) and the code moves into the flow
  there: after the statement; first in a `then` / `else` (an `else` is added
  when there is none) / loop body / function. ALT+click a statement's flow
  in (or the wire into it) takes it and what follows it in its block out of
  the flow: they float where they were (refused while something after them
  reads what they declare). Floating code can be dragged, coloured and
  deleted (RMB); its values wire among themselves. A bare expression floats as
  just its node (the Add menu's Table and Math expression): wire its result
  into an input and it moves into that pin (in parentheses only where
  operators or indexing touch it).
- [ ] 🧪 **Keys**: ctrl+s saves from the graph too (ctrl+z still undoes after a
  save); F3 / shift+F3 find the next / previous node matching the last
  ctrl+f search (with the box open: the next / previous result); ctrl+d
  deselects all (as ctrl+shift+a, or ctrl+a twice); ctrl+shift+n or
  ctrl+shift+t duplicates the current tab, text or graph (same file, a new
  tab beside it, keeping its scroll / pan and zoom).
- [ ] 🧪 **Hex colour strings preview their colour**: a literal like
  `"#ff965a80"` (also `#rgb`, `#rgba`, `#rrggbb`) gets its box tinted with
  that colour (alpha blended over the field), its text black or white after
  how light the result is. A click opens the colour picker (square, hue,
  alpha when the string has it, a hex row); it writes `"#rrggbb"` (`aa`
  kept) and stays open. A double-click still edits the text.
- [ ] 🧪 **Colour squares**: a node's menu (RMB) has a row of small squares,
  the palette; a click colours the node (or the selection), the first one
  (crossed) takes the colour off; the current one is ringed.
- [ ] 🧪 **Find (ctrl+f)**: a box in the graph's top-right corner. Typing
  filters every node by its title, code and pins' names (`speed` finds the
  local that declares it), fuzzy and best first (`mth mn`:
  math.min), each with its line. The best one is shown at once: selected,
  the camera glides to it, and the text beside (if open) goes to its line.
  Up / down go through the others (wrapping), page up / down a page at a
  time and home / end to the first / last (no wrap; the Add menu's search
  too); enter or a click keeps it and closes;
  ctrl+f again or a click elsewhere closes.
- [ ] 🧪 **Search in the Add menu**: a box on top; just type and every item of
  every submenu is filtered, fuzzy and best first (`math e`: Math
  expression, then math.huge, math.ceil), each with where it lives
  (Values, Library > math); items also answer to their aliases (`eval`,
  `loadstring`: Load (code); `loop`: the loops; `log`: print). Up / down choose, enter or a click adds it,
  backspace erases, ctrl+backspace clears. Also in the menu of a flow wire
  dropped on the background.
- [ ] 🧪 **The Add menu** (RMB on the background) has submenus (hover opens them;
  a long one scrolls with the wheel): **Flow** (if, while,
  repeat, numeric and generic for, do, break, return), **Variables** (local,
  `<const>`, two locals, functions, **Load (code)**: `local chunk, err =
  load("...")`, a string of Lua made a function), **Values** (math, comparison, and / or,
  not, `#`, `..`, literals, tables, lambdas, a call), **Types** (each
  `---@class` of the file: a `---@type Name` local with its required fields,
  already a typed table node while it floats), **Functions** (a call of each
  function the file defines at its top level, `M.f`, `M:method` and table
  fields included; arguments start at their `---@param` type's default or
  `nil`) and **Library** (base, math, string, table).
- [ ] 🧪 **Clipboard and undo** in the graph: ctrl+c copies the selected nodes'
  code (found in the source: whole statements, floating code, expressions; in
  text order, layout tags left out); ctrl+x copies and deletes (UE style,
  like Delete); ctrl+v drops clipboard Lua under the mouse as floating code
  (wire it in to run it); ctrl+z / ctrl+y (or ctrl+shift+z) are Lite's undo
  / redo of the file, one graph action a step. While a field is being
  edited, the keys edit the field.
- [ ] 🧪 **One If node**: the menu has a single If (then / else outs, like UE's
  Branch); an `elseif` is drawn as an if wired into the else before it.
  Wiring a floating `if` into the last (empty or missing) else writes it as
  `elseif`; wiring other code into an else that leads to an elseif splits it
  (`else <code> if ... end`); ALT on an elseif floats it (with what follows
  it in the chain) as an `if ... end` of its own. Names keep their bindings.
- [ ] 🧪 **Rows that wrap**: a function's flow runs left to right and wraps onto
  a new row once it passes 16000 px from where its body starts (graph.lua
  `WRAP_W`); the flow wire snakes back to the left in the gap above the row
  (ALT+click works on it like any other). A statement moves whole, with its
  expressions, branches and lambdas.
- [ ] 🧪 **Variable chips instead of busy wires** (UE's "get" nodes): a
  function's parameters, and any variable read 4+ times (graph.lua
  `CHIP_READS`), get no wires. Each pin that reads one shows a chip with its
  name on the node's edge, left of the socket like a pin (the layout keeps
  room for it), and the function header shows its parameters as chips.
  Hover a chip: the variable lights up everywhere (every chip, its
  declaration) with its wires and a tip ("w - parameter of run - read 4
  times"); click it to keep it lit (click again, or the background, to
  stop). Drag from a chip to rewire that pin, like from its socket;
  ALT+click a chip to remove that wire (the slot becomes `nil`).
- [ ] 🧪 **Far reads are chips, getters**: a variable read more than 40 lines
  below its declaration (graph.lua `CHIP_LINES`) shows as a chip too, not a
  long wire (pong.lua's last `w:spawn`: input, paddles, ball, score, banner).
  The Add menu has a **Get** group, a getter per variable visible where it
  lands (`get ball`, found by typing "get ba"): on the background, the
  file's top-level locals; on a function, its own variables first (marked
  "here"), then the ones around it; locals inside other functions never.
  It floats as a small `get ball`
  node; wire its out into any input and that input reads `ball` (refused
  where ball isn't visible), and the get node stays there, wired into it
  (no chip, no long wire), kept by a tag: `--@expr slot=3.3 get=ball`
  (slot 3.3: pin 3 of the node feeding pin 3). Move it like any node;
  ALT+click the pin and it floats again; delete it and the pin reads nil.
- [ ] 🧪 **Typed pins and wires**: when a value's type is certain, its sockets and
  wires take a colour: boolean red, integer orange, number (float) yellow,
  string green, table blue, function teal, nil grey; hover a socket for its
  type. Known from literals, operators (`a / b` is a number, `..` a string,
  comparisons and `not` booleans, `#` an integer), `---@param` / `---@type` /
  `---@return`, numeric `for` and `ipairs` indices, some library calls
  (`math.floor`, `tostring`, `string.*`...), and variables never written
  again after their declaration (a reassigned one stays uncoloured).
  Arithmetic always gives a number, even on values we don't know (`speed +
  gap`; `//` and the bitwise operators an integer), unless one side is a
  table (metamethods). An input a function's annotations type shows the type
  it takes, and the wire into it blends from the output's colour to it: a
  number fed into a string parameter fades yellow to green.
- [ ] 🧪 **Compact expression nodes**: a one-line expression shows its inputs'
  names in a column, its code right of them and its result at the right
  edge (no "result" label). Plain expression nodes are titled "expression"
  (clipped when the node is narrower). Checkboxes are a green tick, no `true` / `false`.
- [ ] 🧪 **"set" nodes**: an assignment shows as "set" with one input per value,
  named after what it's written to (`score.serve`); several targets, several
  pins. "new local" has a "+ add value" row: `local a = 1` becomes
  `local a, value = 1, 0`.
- [ ] 🧪 **Comment boxes**: select nodes > RMB > "Add comment" frames them in a
  dashed, tinted box (`--@comment dx= dy= w= h= title=...` at the top of
  their function's body). Double-click the headline to name it, drag the
  headline to move the box with the nodes inside it, RMB on it to rename or
  delete it (its nodes stay). The box wraps the selection wherever it is:
  nodes of a one-line function, or of several functions, get their box in
  the function around them all (or the top level). Gray unless coloured.
  Resize it by dragging an edge or its bottom-right corner (a small grip);
  the left / top edges move it too. Never smaller than 80 x 50. Its title
  can have several lines: SHIFT+ENTER while naming it (`\n` in the tag,
  which stays one line).
- [ ] 🧪 **Keys bound for other views don't eat typing** (Lite's keymap): a key
  only counts as taken when its command ran, so space, letters and digits
  bound by a plugin (the particle editor's space, the tilemap's B R F E 1..9)
  still type text everywhere else. While a right-click menu is open its keys
  (arrows, Enter, Escape, backspace) come first.
- [ ] 🧪 **"new local" nodes**: `local x = …` shows as "new local" with an input
  pin named `x` (several names: one pin each); its output, the variable
  wired to its readers, carries no label.
- [ ] 🧪 **Expressions apart from statements (UE-style pins)**: a statement node
  has one input pin per slot: `return` value(s), `if` / `while` condition,
  `for` start / stop / step, `local` / assignment value(s) and target, a
  call's arguments (named after a local function's parameters, else arg1..).
  A variable is a wire from where it is declared; a literal (or a global's
  name) sits in a box on the pin, double-click to edit it; anything else
  (`2 + 3`, `a.b * sin(t)`) is an expression node of its own, left of the
  statement, wired into the pin. The text doesn't change: `return 2 + 3` is
  still one line. Dragging a variable onto any pin replaces what fed it;
  ALT+click on a pin or its wire leaves `nil` there.
- [ ] 🧪 **Call nodes**: a call feeding a pin is a node of its own (`math.max`,
  `w:query`, `add`): its arguments are pins (named after a local function's
  parameters), its results are outputs; calls inside calls nest further left.
  Arithmetic and other expressions stay one "expression" node.
- [ ] 🧪 **Table nodes (property sheets)**: a table constructor feeding a pin is
  a table node: a row per field (`name`, `[1]`, `[key]`). Literals get
  widgets: booleans a checkbox (click), numbers a field you drag sideways
  (integers by 1, decimals by their last digit), strings a field
  (double-click edits); `{ x = .., y = .. }` / `{ 1, 2 }` show as one row of
  number fields, `color = { r, g, b }` as a swatch + fields, and a click on
  the swatch opens a colour picker (saturation / value square, hue bar).
  Variables, calls and expressions in fields are wired in like any pin;
  nested tables are table nodes of their own; a field's function hangs below,
  named after the field. Each change rewrites only that literal (undo works).
- [ ] 🧪 **Editing a table's shape**: "+ add field" at the bottom asks for a type
  (number, string, boolean, vector, colour, table, function) and adds a
  field with a free name and that type's start value (`color = { 255, 255,
  255 }`...); in a list it adds just the value; in a one-field-a-line table
  on a line of its own. RMB on a row: "Make <field> a <type>" replaces its
  value (a colour also renames a key without "color" in it, so it shows as
  one), "Remove field" removes it with its comma (its whole line, comment
  included, when it had one); double-click a field's name to rename it.
  Tables over 12 fields show their first 10 and "+ N more fields" (click to
  show all, "- show fewer" to fold back).
- [ ] 🧪 **Widget hints** in a comment at the end of a field's line:
  `speed = 1.5, --@range 0 10 0.5` makes a slider (click or drag anywhere on
  it; step optional), `mode = "fast", --@enum slow|fast|insane` a drop-down.
- [ ] 🧪 **Typed tables from LuaLS classes**: `---@class Paddle` with
  `---@field speed number @range 0 10`, `---@field mode Mode` (where
  `---@alias Mode "slow"|"fast"`, `---|` lines too) and `---@field tint Color`
  gives a table node titled `Paddle` with a slider, a drop-down and a colour
  swatch. A table is a `Paddle` when `---@type Paddle` (or `---@class Paddle`)
  sits right above its `local`, when its function says `---@return Paddle`,
  or when its parent's field is typed `Paddle`. Fields the class declares but
  the table lacks show as `+ name: type` rows: one click adds them with a
  default for the type (0, "", false, the alias's first value, {}, white,
  `function() end`). A hint on the field's line still wins. The world's
  classes (`/classes`) are typed tables too: see "The graph reads /classes".
- [ ] 🧪 **Colour picker extras**: an alpha bar for `{ r, g, b, a }`, a hex field
  (click it, type `#ff8000` or `#f80`), and it stays open while you adjust.
- [ ] 🧪 **Share an expression**: drag an expression's (or call's) result onto
  another pin: it becomes a `local` declared right above the first statement
  using it, and both pins read it (`local value = a > b`). Refused when the
  local wouldn't be visible from the second pin, when what it reads isn't
  visible up there, or for while / until / elseif conditions (evaluated
  again and again). Expression nodes can be dragged and nudged on their own
  (`--@expr slot=N dx= dy=` above the statement).
- [ ] 🧪 **Flow wiring, UE style**: drop a flow wire on a flow in that's
  already taken and the old wire goes: that statement (and what follows it
  in its block) moves to run there (refused if a name would then read
  another variable). Drop it on a node: its flow in. Drop it on the
  background: the Add menu opens there, and what you pick is added and
  wired at once (after the pin it came from, or before it from a flow in).
- [ ] 🧪 **A new graph tab** opens with the whole graph centred, filling 75% of
  the view (tabs restored from the workspace keep their view); double-click
  the background to fit it again. The **start** node can be moved too
  (a `--@start dx= dy=` line at the top of the file).
- [ ] 🧪 **Call pins named after the parameters** of the function called when
  the file defines it: a local function, a global `function f(a, b)`, a
  field `function M.f(a)` or a method `function M:m(dt)` (called `M:m(x)`:
  `self`, then `dt`); else from the API definitions in `runtime/meta/`
  (LuaLS `---@meta` stubs: `dd.lua` for the debug draw API written in C,
  `lua.lua` for the standard library; add a file there for any other API);
  else from the modules: the engine's (`runtime/*.lua`, their classes'
  methods: `World:query`) and those the file requires, recursively
  (`local ecs = require("ecs")`: `ecs.world()`, and what it returns, a
  World, so `w:spawn(path, components)`). An object of unknown class (a
  system's `w` parameter) uses the only method of that name, if there's
  one. A vararg is named by `---@param ... string component`: `component 1`,
  `component 2`... Read again when a module changes. Any module style is
  read: `function M.f()`, `M.f = function()`, `M.f = f` (a local
  function), `M.alias = M.g`, `local M = { f = function() }`, `return {
  f = f }`; a field of the local a module was required into works too
  (`local ecs = require("ecs")`: `ecs.system(f)`). `arg1`, `arg2`...
  otherwise.
- [ ] 🧪 **Two panes side by side** (`tabflip.lua`, `tabmenu.lua`): a tab's
  menu (and the text's) has *Open beside with >* (each way the file opens:
  its graph, preview or atlas, its text, a copy) and *Move to the pane
  beside*; `Ctrl+\` its other view (a copy for a tab that doesn't flip). Beside: the pane right of it (left of it, for the right
  one), split off when there's none. Commands `tab:open-beside`,
  `tab:copy-beside`, `tab:move-beside`.
- [ ] 🧪 **First open of a project**: with no Lite workspace saved there yet,
  Lite starts on the project's root file (the world script, or a folder
  world's outermost `.lua`, e.g. `order.lua`); after that Lite restores its
  own tabs. The game still starts as usual.
- [ ] 🧪 **A poor man's profiler in the tree**: while the game runs or is paused,
  each tree row has a bar behind it, from the right: the time that node's
  systems took a tick, with its children's (ms, smoothed over a few frames),
  out of a frame's budget (1000 / 60 ms) across the tree's width, coloured
  by a turbo-like scale in 10 bands, one per 10% of the budget (blue, cyan,
  green, lime, yellow, orange, red): from 90% on it's the last, brightest red. Hover a
  row: its ms, and its share of the budget (`0.42ms  2.52%`). Every tick's costs are kept by game time (the last 5 minutes):
  paused, scrubbing the timeline shows the costs of the frame shown. A system run per node counts for that node, one run once for
  the node it lives on (`ecs.profiler`, set by the editor; not standalone).
- [ ] 🧪 **Pinned references** (RMB on a variable: a pin reading it, the node
  declaring it, a get node, a chip > "Pin references of x"): every node that
  declares, writes or reads it is outlined (the declaration thicker) and a
  crosshair runs through each one across the whole view, so they stand out
  zoomed out on a big graph. Each pinned variable gets a colour of its own
  (the palette). They stay until "Unpin references of x" (or "Unpin all
  references", RMB on the background); kept across edits (by name, nearest
  line) and in `.workspace.lua`.
- [ ] 🧪 **The flow that ran, values on wires** (the probe): while a graph tab is
  shown, the running world records what that file's code did each frame
  (a C line hook, on only while the systems of watched files run, calling
  Lua only on their own lines; only while some graph asks: `editor/probe.h`,
  `host_probe` in Lite). It costs next to nothing while playing. Shown while the game runs or is
  paused and the editor is visible (the game under 100%): the flow wires
  that ran in the frame shown turn orange, blending back to white over
  0.6 s once they don't (e.g. scrubbing the timeline); each data wire carries a small tag with the value it had (where it's
  read); hovering a wire, a pin or a chip shows `name = value`, its type when
  known, and how many times that line ran (the last value). A wire from an
  expression node carries the expression's value too: the world evaluates
  its text with the locals it recorded at that line (only expressions that
  can't change the game: calls only of functions that just compute, `math.*`,
  string functions that make a new string, `tostring`, `tonumber`, `type`,
  `select`; anything else, or a local shadowing one of those, is refused;
  `host_probe_eval`). A call node's result pin and an input pin fed by an
  expression or call node show that value too; stopped on that very line
  (before it ran) the tooltip says `name ~ value (not run yet: computed)`. Systems cut from a script map back to
  its lines (`ecs.chunk_origins`), a folder world's leaves through their
  files. The last 1500 frames are kept, by game time. Stopped: no flow.
  Three white beads slide along each orange wire, out to in, on the
  editor's clock (stepped at 30 Hz, so Lite repaints nothing in between);
  going back in time (the timeline dragged left, rewound) they slide
  backwards for half a second after each step back.
  A graph opened while paused, on a file that frame didn't record (nothing
  watched it yet): the editor runs one frame more (1/60 s) and stays paused,
  so the flow shows at once (not after a timeline seek: that would cut the
  timeline's future).
- [ ] 🧪 **The graph's status**: errors, warnings, breakpoints top-left, and a
  refusal (what you asked didn't happen: "can't wire it there...", "drop it
  on an input...") in red for a few seconds; the file's name, node
  count, zoom, the flow's frame (`flow at t=`), what an edit
  expects and the last message on a line at the bottom of the canvas,
  after an (i) icon: hovered, a tip lists the mouse and keys, a line each,
  shortest first (LMB, ALT+LMB: unlink, RMB, CTRL+WHEEL, DOUBLE-CLICK, F9,
  CTRL+F, ALT+LEFT, DEL, CTRL+Z / CTRL+Y; stopped at a breakpoint: F5, F10,
  F11, SHIFT+F11). Modifiers are written
  in capitals everywhere (CTRL, ALT, SHIFT). Each on a
  small dark backdrop, no bar across.
- [ ] 🧪 **Errors and warnings are links**: click "N errors" or "N warnings"
  (top-left): the view glides to the next node with one (in the order of
  the text, around again after the last; zooms in when far out), selects it
  and says what it is: `warning 2/6 (line 150): 'p' hides the local of
  line 119`.
- [ ] 🧪 **Warnings**: a row each in an amber footer under the node (like the
  errors' red one; errors first when a node has both; the count next to the
  errors, top-left): unused locals
  (and local functions; their pin dimmed; `_name` is exempt), a local or
  loop variable hiding another of its name ("'x' hides the local of line
  7"; parameters don't count: `function(w)` inside a `w` is the usual
  pattern), statements that can't run (after a break or a goto, up to the
  next label), and arguments of a type their parameter's `---@param` doesn't
  take (`'a': number expected, got string`; only when both are certain; an
  integer fits a number). Floating code gets none. They're known only after
  the layout (types come last), so each build sizes in the rows the last
  one found (by node key) and builds once more when they changed: nothing
  overlaps. (`graph.lua`, after the types; `resolve.lua` records what each
  declaration hides.)
- [ ] 🧪 **Doc tooltips on calls**: hover a call node's title: its signature
  with the parameters' types and what it returns (`add(a: number, b: number)
  -> number`), then its description (the `---` lines above the function,
  not the `---@` ones). From this file's functions, the API stubs
  (runtime/meta) and modules (runtime/ecs.lua...).
- [ ] 🧪 **Split table pins** (UE's "split struct pin"): RMB on a table input >
  "Split <pin>": a pin per field on the same node (`p.x`,
  `p.y`), each wired / edited on its own. A pin holding a table constructor
  just splits; one reading a table (`f(pos)`) is written as one first,
  `f({ x = pos.x, y = pos.y })`, its fields from the table the variable was
  declared with or its parameter's / field's `---@class`. "Merge <pin>"
  shows one pin again, writing `pos` back when every field is still
  `pos.<field>`. Kept in the text, like a getter: `--@expr slot=1.2 split=1`
  above the statement, so every view of the file shows it (tags count a
  statement's pins as written: a split pin's fields are `2f1`, `2f2`...).
- [ ] 🧪 **Split table outputs**: a table node assigned to a variable (`local p
  = {...}`, `p.q = {...}`): RMB on it (its result pin, its title, a row) >
  "Split p" (the menu names the output pin; a table not assigned yet is assigned first:
  floating, `{...}` becomes `local tbl = {...}` there; fed into a pin, a
  `local tbl = {...}` goes right above that statement and the pin reads
  `tbl`): an
  output per field, on that field's row (mirrored: `speed` in, `speed`
  out), the whole table's result in its header. Wiring from one writes
  `p.speed` into the pin; reads of `p.speed` elsewhere are drawn from it
  (no expression node). A field holding a table (a colour) splits too ("Split
  p.color": `color.r`, `color.g`, `color.b` on the rows below).
  "Merge p" (or just a field's: "Merge p.color"). In the text: the table node's tag,
  `--@expr slot=1 outs=1,color`. Values on those wires: the field, where it's read.
- [ ] 🧪 **Function parameters**: a function's header has a "+ add parameter"
  row (a click: `arg1`, `arg2`, `arg3`... after its last `argN`, skipping a
  name the function already uses; other variables elsewhere don't matter;
  before `...` if it has one), so the Add menu has a single "Function" (and a
  single "Return": its "+ add value" row makes "return a value"). RMB on a
  parameter's pin or its name > "Rename parameter a" (edits the header's names,
  `step(a, b)`: change any of them; also a double-click on the title) or
  "Remove parameter a": refused while the body uses it; the calls of that
  local function in the file lose that argument (`f(1, 2)` -> `f(2)`).
- [ ] 🧪 **A variable's members where its wire is dropped**: drag from an output
  (`ecs`, `cfg`, a split `p.color`, a "get ecs" node) and let go on the background: a menu
  "Members of ecs" there (searchable): its module's functions (a
  `require`: `ecs.world()`, `ecs.match(pattern, path)`), its class's
  methods and fields (`---@type`, or what made it: a call's `---@return`
  class), the fields and functions of the table it was made with, and
  whatever the file already reads from it (`cfg.extra`, `w:spawn(...)`).
  The pick floats there, reading the variable (wired); a call that gives a
  value is added as that value (`(ecs.world())`), one that doesn't as a
  call statement.
- [ ] 🧪 **Autoconversion on wiring**: a variable (or a floating expression)
  wired into a pin of a type it doesn't take, both certain (the pin's
  `---@param` or class field type; the value's type), is converted: a
  number or boolean into a string -> `tostring(x)`; a string into a number
  -> `tonumber(x)`; anything into a boolean -> `x ~= nil`. The message says
  so ("s now reads tostring(n) (converted: string expected)").
- [ ] 🧪 **Breakpoints**: RMB on a statement node > Add / Remove breakpoint, a
  click in the code's gutter (an arrow cursor there), or F9 (the caret's
  line; in a graph, the selected node): a red dot on the node and in the
  gutter (a click on either dot removes it). A breakpoint is a line (Lua stops at lines): on a line holding
  several statements (`if c then f() end`) it's the first's. "N
  breakpoints" top-left (next to the errors and warnings): a click goes to
  the next one. Stopped: F5 (or play) continues, F10 steps over (the next
  line of this function or its caller), F11 steps into (the next line
  anywhere watched), shift+F11 steps out (the next line of a caller); a
  frame ending while stepping stops at the next frame's first line. (F5 /
  F10 / F11 do what they did when nothing is stopped.) When the world
  reaches that line its tick stops there: the game pauses mid-frame, the
  graph shows that frame so far (the flow up to there, the values) with the
  node outlined in yellow, the view glides to it (a code tab of the file
  jumps to the line; none open: one opens), and the status says
  "breakpoint: pong.lua:152 (play: continue)". Play runs the rest of that
  frame (and stops again if it gets there again); stop, a timeline seek or
  a reload drop the half-done frame. How: with breakpoints set, the tick
  runs as a coroutine and the C line hook yields at one (where Lua can't
  yield, inside a C call, it runs on). Only in systems' code (what runs
  each frame) and in code that runs when its file loads: a system file's or
  a module's top level stops at Play / Rewind (the systems are built again
  in that first tick, and the modules they require run again; with
  breakpoints set, a build outside a tick waits for the next one:
  `ecs.DEFER`; test: `runtime/tests/break_load.lua`); kept per file in the
  graph tabs' workspace state.
  (`breaks.lua`, `editor/probe.h`, `editor/world.h`; test:
  `runtime/tests/nodegraph_break.lua`.)
- [ ] 🧪 **Debugging in the text** (Lite's code tab, stopped): the lines that
  ran tinted; a variable under the mouse shows `name = value   (at line N)`:
  the last line that changed it before the stop (from the probe's run order:
  a line that assigns it, `x.x, x.y = ...`, or after which its value
  differs), else the line declaring it (a parameter: its function's); a dot
  is the field after it (`v.a` on v.a.b's first dot). **Watches**: RMB > Add watch / Remove watch; listed top right
  under "N breakpoints", per file, with their values (at the stop's line, else
  the last run); `+` / `-` unfolds a table's fields, a click on the name goes
  to where it was set, `x` removes it. (`plugins/nodegraph/init.lua`,
  `breaks.lua`; test: `runtime/tests/text_debug.lua`.)
  The world's main script (the file the game was opened with): its top
  level stops too. Play / Rewind run it again first, in the first frame (a
  dry run: the world it builds is dropped, the game goes on with the
  edited world; only when that file has breakpoints). Other files' top
  level runs once, when required, and the world can't stop there: such a
  breakpoint is drawn hollow, the status says "(1 at load: won't stop)",
  and setting one (graph or text gutter / F9) says so. Continuing from a
  statement over several lines (a call with a table) doesn't stop on it
  again when the call comes back to its first line.
  Stopped, the game view says so too (the overlay): a red frame round the
  game and "BREAKPOINT pong.lua:152" low in the middle, with the keys; F5 /
  F10 / F11 / shift+F11 work in every view then (the game doesn't get them).
  A system's setup (the code in `ecs.system(function()` before its run
  function) stops too: it runs when the system is built, the first frame
  after Play / Rewind (both build the systems again: their setup starts
  fresh) or after an edit of it. A breakpoint on a function's header
  (`local function f(...)`) stops where Lua defines it (on its `end` line,
  reported as the header's line), not at that function's own return.
- [ ] 🧪 **Go to definition** (RMB on a node): where what it uses is defined. A
  call: its function's frame in this file (`add(1, 2)`, `Counter:bump(2)`),
  else the module that defines it (`ecs.world()`: runtime/ecs.lua, opened as
  a graph in a tab of the same pane, on that function) or its API stub
  (runtime/meta). A get node, a variable's pin (RMB on its row): the node
  that declares it. The view glides there and selects it. "Go back" (RMB on
  the background), alt+left or alt+up returns, across tabs too. "Show source code" is
  the old "go to its line".
- [ ] 🧪 **Collapse to function** (RMB on the selection, or on one statement):
  statements that follow one another in a block become a local function
  defined right before them, and a call of it in their place. The variables
  they read from outside become its parameters; the outside ones they assign
  and the ones they declare that are read later come back as its return
  values (`local s; total, s = new_function(a, b, total)`). Refused when
  control would leave them (a return, a break of a loop around them, a goto
  out, the function's `...`). Its header is selected: double-click it to
  rename it. Their layout tags are dropped (the new function is laid out
  afresh). No expand (yet).
- [ ] 🧪 **Library values are values**: Add > Library entries that return
  something (`tostring(v)`, `tonumber(s)`, `math.*`, `string.*`...) come as
  a call node with its result (typed: tostring's is a string), not a call
  statement throwing it away (they're added as `(tostring(0))`).
- [ ] 🧪 **Pending wires**: floating code is its own block (a comment), so a read
  in it can't see another block's variable (nor real code a floating one).
  Wired anyway (a local into a print, both just added), the text reads it
  (`print(value)`) and the wire stays drawn, dashed, until the flows are
  wired and it's a real one. Pin references follow them too.
- [ ] 🧪 **Library pins are typed** (`runtime/meta/lua.lua`: `---@param` /
  `---@return` on math, string, table): string.rep's `s` wants a string (a
  number wired in: `tostring(...)`), its result is a string.
- [ ] 🧪 **Floating code, renaming and moving**: a function still floating
  (just added from the menu) renames like any (its names resolve in the
  float's own text); an expression node inside floating code moves on its
  own (its `--@expr` offset goes inside the float), the rest of the float
  stays. The menu's Functions are "call f(a, b)" (type "call f"), floating
  ones too (marked: wire it in to run).
- [ ] 🧪 **Collapsible nodes** (Blender style): a chevron left of a node's title
  folds it into its header, its pins gathered on its edges (the wires stay).
  A function's header folds the whole function: its frame shrinks to the
  header, the nodes inside are hidden, wires reaching them end on the header.
  Nothing else moves. Also RMB > Minimize / Expand (on a selection: all of it).
  Comment boxes fold too: the chevron left of their title (or RMB >
  Minimize / Expand) shrinks the box to its headline, hides what's wholly
  inside it (nodes, functions, smaller boxes) and ends the wires reaching it
  on the headline; dragging the folded box moves them all. Which nodes are folded is
  view state, not code: kept per graph tab in `.workspace.lua` (by a key that
  survives edits: kind, title, pin names, which of the alike).
- [ ] 🧪 **A line between panes**: a split you can drag is drawn as a line of its
  own: dark teal (`style.pane_divider`), lighter under the mouse
  (`pane_divider_hover`), aqua while dragged (`pane_divider_drag`), so two
  graphs side by side don't blur into one grid. Splits that can't be moved
  (the status bar's, side panels') stay thin and dim, and don't change the
  cursor.
- [ ] 🧪 **Hidden graph tabs wait**: a graph tab behind another one in its pane
  isn't built (nor rebuilt as its file changes) until it's shown, so a
  workspace with many graph tabs opens without building them all.
- [ ] 🧪 **Tabs move between panes**: drag a tab onto another pane (it joins its
  tabs), near a pane's edge (the outer fifth: a new pane on that side), or
  along its own tab bar (reorder). The target is outlined while dragging.
- [ ] 🧪 **RMB menu order**: colours; what every node has, shortest first
  (Minimize / Expand, Add comment, Go to definition (dim when there's none),
  Show source code); then what's particular to that node (Collapse to
  function, field and pin options); then a separator and Delete, always last.
- [ ] 🧪 **Colours first**: in a node's RMB menu the row of colour squares comes
  right under its title. A comment box's menu has it too (`color=` in its
  `--@comment` tag; the first square: none).
- [ ] 🧪 **Add menu: Label, Goto, Set**: Flow > Label (`::label::`) and a
  "Goto <label>" per label of the function under the mouse; Set > "new
  local" and "set <variable>" (`x = nil`, wire its value in) for each
  variable visible there, like Get.
- [ ] 🧪 **Copy keeps a local's type**: copying a statement takes its `---@type`
  / `---@param` lines along, so a pasted `---@type Paddle` local is a Paddle
  table node again (its title, its missing fields' "+" rows).
- [ ] 🧪 **Unlink a field's function**: ALT+click the pin of a function written
  into a table field (`on_hit = function ... end`): it floats as its frame,
  the field reads nil. Wire it back by dropping the pin's wire on the
  floating function: its `fn` out, any pin of its header, its header or its
  frame.
- [ ] 🧪 **For each (pairs / ipairs)** from the Add menu reads `ipairs(nil)`: an
  empty pin to wire any table into (no table node made). Floating code shows
  no run-time errors (it doesn't run).
- [ ] 🧪 **Copy a typed table alone**: copying just a Paddle table node writes
  `{ ... } --[[@as Paddle]]` (LuaLS's cast), and a table followed by such a
  cast is a Paddle node: the copy keeps its title and "+ alive" rows.
- [ ] 🧪 **Titles always fit**: a node is never narrower than its title
  (a floating `1` shows "expression" whole).
- [ ] 🧪 **Tree clicks while playing** open the node's source in Lite but leave the
  game in front (no flicker); the line found skips comments (pong's ball:
  its `w:spawn("/objects/ball"`, not the header comment), and a node made by
  its children (`/objects/field`) finds its first child's spawn.
- [ ] 🧪 **A file on the command line always opens in Lite** (`replay games\pong.lua`),
  in front of the restored tabs (it keeps its cursor). A folder world opens its
  root file when the saved workspace has no tabs.
- [ ] 🧪 **A world that doesn't load opens in Lite**: when the script fails
  (a syntax error, an error while it runs), the file opens in Lite at the
  line the error names, even when a saved workspace would restore other tabs.
- [ ] 🧪 **Window icon** (`<exe name>.png` next to the exe) on the project
  picker too.
- [ ] 🧪 **Flip icon on tabs**: a small icon at the left of a Lua file's tab
  (the close cross is at the right) flips it between text and graph; a
  right-click on the tab still does too.
- [x] **`plugins/nodegraph/tests/`**: small node graph samples (for, for each, while, repeat,
  if / elseif / nested, calls, tables, classes, functions, types, goto,
  floating code), each saying what its graph should show; open them to
  check by eye. `runtime/tests/tests.lua` lays them all out headless too.
- [ ] 🧪 **Pin names from LuaLS annotations**: `---@return number sum` above a
  function names its `return` pins and the outputs of call nodes calling it;
  `---@param a number` shows the type on the header. Double-click a return
  pin's name to rename it: the `---@return` line is rewritten (or added).
- [ ] 🧪 **Blender-style nodes and wires**: rounded nodes on a grid, a coloured
  header per kind of statement, the code in a field. Each node has sockets:
  the variables its expressions read on the left, the ones it declares on the
  right (a function's header: its name and parameters), joined by curved
  wires. Socket colours: grey local, purple parameter, yellow loop variable,
  teal function, dark grey global. Hover or select a node to light its wires.
- [ ] 🧪 **Graph mouse scheme** (Blender-like): LMB selects a node (shift/ctrl:
  toggle), LMB+drag on empty space draws an orange box that selects what it
  touches, LMB+drag on a node moves it (or the whole selection),
  LMB+drag on a socket wires it; LMB pressed on a wire (a crosshair over
  one; "drag across wires to tie them" after a moment) and dragged, or
  SHIFT+RMB+drag anywhere, draws a line that ties the wires it crosses
  (plugins/nodegraph/ties.lua; the geometry and the look shared with any
  node editor: plugins/canvas/ties.lua). Across several, a tie: like a
  cable tie, its wires lie side by side through a short straight stretch
  (longer with more wires), in the order that crosses least, along the
  way they pull it (each wire's way in and way out, summed), and ease in
  and out over long curves (handles half a curve long), so a bundle
  between two ties stays parallel and fans out near its ends; the bar is
  drawn across it, as wide as the stretch. Across one wire: a control
  point. Across a tie as well: the wires join it. Data and flow wires
  alike. LMB drags a tie, ALT+LMB unties. Ties select like nodes (node
  graph): a click (SHIFT / CTRL toggles), or the selection box (a tie whose
  centre it holds); a selected one dragged moves them all, the arrows nudge
  them, DELETE unties them (the wires stay), RMB on one: *Align >* (ties are
  points: a row, a column, spaced across / down; with nodes selected, the
  usual choices, together) and *Untie*. The same in the material editor
  (canvas.GraphView: its LMB on nothing is now the selection box, MMB pans)
  and the dialog chart. A double-click on a wire: a control point there
  (every node editor); on nothing: nothing (Fit: the RMB menu). Wires are
  hit along their whole drawn curve (the distance to it, at any zoom; the
  bend as drawn at the zoom). Two ties on a slope order their wires by the
  way each end lies, not how far, so a long wire can't swap sides; the hint by the mouse says which:
  "Tie 3 wires", "Add a control point"; ALT+RMB (or SHIFT+RMB) draws the
  line from anywhere; the line reaches back a few pixels before where it
  starts, so the wire pressed on is tied too. Scrolling or zooming under a
  still mouse looks again at what's under it (cursor, hints). Wires through two ties in a row keep their order
  between them (a tie next to one already placed takes the order the wires
  have there: no crossing in a bundle; test `runtime/tests/ties_order.lua`).
  The dialog chart has ties too (`//@tie id x y` rows and `//@via=to:id/id`
  on a line: comments games skip). In the text: `--@tie id=t1 dx= dy=`
  at the top of the function (from its header, like a comment box) and
  `via=<input>:t1/t2` (flow wires: `@flow:t1`) on the tag of each wire's
  input node (its ties in order; renaming the variable renames it there
  too). canvas.GraphView (the material editor) has the same, its ties in
  the data (`graph.ties`, a link's `via`, saved in the `.mat`); a crosshair
  cursor added to Lite (`system.set_cursor("crosshair")`); ALT+LMB on a socket or a wire
  disconnects it (those reads become `nil`, refused where the variable is
  assigned); RMB+drag pans; RMB opens a menu: on the background "Add"
  (math expression, variable, call, if, if/else, for range, for each,
  while, function, return, table: it floats where you clicked), on a node
  colour / delete / go to its line
  (on a selection: colour or delete them all).
  Added statements get free names and float (see floating nodes); deleting
  is refused while something still reads what the node declares. Double-click edits a row (background:
  show the whole graph).
- [ ] 🧪 **More return values**: drop a variable's wire on a return node (or
  click its `+ add value`) and the function returns one more value: that
  variable in this return, a placeholder in every other return of the
  function (0, false, "" after the variable's type, else nil; nil where a
  return had fewer values), so all its paths return the same values. Its
  pins stay; the new one is named after the variable by a `---@return type
  name` line above the function. Returns ending in a call or `...` are left
  alone (they return a list).
- [ ] 🧪 **Select all / none**: ctrl+a selects every node; ctrl+a again (all
  selected) clears it, and so does ctrl+shift+a (as in Illustrator, GIMP,
  Inkscape). ctrl+d is left free for a future multi-selection feature.
- [ ] 🧪 **Arrow keys move the selection** on the grid: its top-left corner first
  snaps to the grid in that direction, then each press moves it one cell
  (24 units). Written as `--@node` / `--@frame` offsets like a drag.
- [ ] 🧪 **Run-time errors on nodes**: a node whose code will certainly fail
  when it runs (indexing, calling or doing arithmetic on a literal `nil`, as
  a disconnect leaves behind; `pairs(nil)`; `for i = nil, ...`) gets a red
  outline and a red footer with Lua's message; the graph's header counts
  the errors. More checks (warnings too) will land here.
- [ ] 🧪 **Flip a tab between text and graph**: the icon left of a Lua file's
  tab name (or its menu's Toggle graph / Lua) shows its graph in the same
  tab; again for the text. Each side keeps its scroll / pan / zoom, and a
  node clicked in the graph is where the text opens. "Open as node graph"
  (right-click in the text) flips too. Hovering such a tab says so.
- [ ] 🧪 **Tab menu** (RMB on any tab): Close tab, Close tabs to the right,
  Close unmodified tabs | Copy path (absolute, `/`), Browse folder (the file
  selected in Explorer / Finder; its folder elsewhere) | Toggle graph / Lua.
  Closing several with Confirm close on asks for each unsaved one. Middle
  click and the cross still close. Its separators (and every Lite menu's)
  are the caret's cyan faded into the menu.
  Tabs now always show, even for a lone file.
- [ ] 🧪 **Left-to-right flow**: the file's top-level statements (functions,
  events) are stacked top to bottom; inside a function the statements run
  left to right from its header. An `if` puts each branch on its own row
  (condition on the left), a loop's body runs on the row under it, and
  lambdas hang under the statement that holds them.
- [ ] 🧪 **Graph navigation**: wheel scrolls; shift+wheel or a horizontal wheel /
  trackpad scrolls sideways; ctrl+wheel zooms the graph around the mouse
  (10%..300%, nodes, text and wires together; boxes only when far out). The
  graph has its own fonts, so Lite's own zoom no longer distorts it. Zoom and
  pan are remembered with the workspace. Double-click the background to see
  the whole graph; it can't be scrolled out of sight. With nothing selected
  the keys move the camera, eased (in-out cubic; presses add up): arrows 20%
  of the view, page up / down 75% vertically, home / end 75% sideways.
- [ ] 🧪 **Remove an input pin** (RMB on its row): a value of `local a, b = 1, 2`
  ("Remove b (its 3 reads become nil)": the menu counts them; each node that
  still reads b then shows "attempt to index a nil value"), of a multiple
  assignment, of a return, an argument of a call, a concat's 3rd+ operand.
  Table fields: "Remove field". (A lone value can't go: delete the node.)
- [ ] 🧪 **Concat nodes**: `a .. b .. c` is a "concat (..)" node, a pin per
  operand (a, b, c: literals editable in place, or wired) and a result out;
  the Add menu's Concat gives one with two string pins. "+ add string" appends
  `.. ""`; a and b always stay, c, d... can be removed (RMB on the row).
- [ ] 🧪 **Hover lights things up**: a pin under the mouse lights up with its
  wires and the pins at their other ends (their names too); off the pins, the
  wires under the mouse (overlapping ones all together) and their end pins.
  Chip wires show while lit.
- [ ] 🧪 **Wires snap to pins**: dragging a wire, the nearest pin it can end on
  within 22 px (`NodeGraphView.SNAP`) takes it (ringed); dropping there
  connects.
- [ ] 🧪 **An input's wire dropped on the background offers what can feed it**:
  the Add menu's values that fit its type (a condition: booleans, a number
  pin: numbers...) and the variables visible there (get ...), with search;
  the one picked floats there and is wired in. (A flow input's wire offers
  statements to run before it, as before.)
- [ ] 🧪 **plugins/nodegraph/tests/playground.lua**: every kind of node in one file, to look at
  them together. `runtime/tests/nodegraph_deletes.lua` (in the editor) deletes
  every node of it, of plugins/nodegraph/tests/move-00.lua and of pong.lua in turn and checks
  nothing breaks or is lost.
- [ ] 🧪 **A replaced input keeps its old node**: wiring something else into a
  pin fed by an expression node (or a function), or ALT+clicking that pin,
  leaves the old node floating where it was (calls as `(f(x))`), UE style,
  instead of deleting it.
- [ ] 🧪 **Rewire by dragging sockets**: drag from an input to an output (or from
  an output to an input, or an input onto a node) and that input reads that
  variable instead. Refused when the variable isn't visible there (declared
  later, or in another scope).
- [x] Right-click in the editor view (game hidden) goes to Lite (its context
  menu); in the game view it inspects the game, as before.
- [x] Mouse-driven: ESC is the only keyboard shortcut of the viewer.

**Toolbar / buttons**
- [x] Save | Overlay, Gizmos, Picking, Camera … Menu; bottom: Play, Stop,
  Rewind, Players, Network, Speed. One rule: enabled = bright + hover + hand cursor;
  disabled = dim; toggles that are on are yellow. Tooltips everywhere.
- [ ] 🧪 Rewind: from the start, always: t=0, speed x1, playing (stopped: it
  starts the game).

**Testing hooks**
- [ ] 🧪 `--profile`: where each frame's time goes, averaged over a second, in the
  window title (and on stderr): events, Lite (its Lua; raster = drawing its
  changed cells, of which upload = sending them to the GPU; how many frames
  it redrew), poll (a folder world's files checked, twice a second),
  status (unsaved? the save button), the world's tick, drawing the game,
  blitting the layers, the overlay, the tab (tree, properties), the other
  panels (bar, menus), present, wait (the frame limiter's sleep: idle).
- [x] `--shot out.bmp --frames N`, `--events` (clicks, drags, wheel, Alt/Ctrl
  clicks, ESC), `--key`, `--type`; deterministic dt in shot mode.
- [x] `runtime/tests/tests.lua` (match, serialize, diff/patch, disk, code
  leaves, overrides, Hurdy) on Lua 5.4 and LuaJIT.

- [ ] 🧪 **Picture formats** (2026-11, editor/images.h): one decoder for the game
  and for Lite: PNG, JPG, BMP, TGA, GIF (stb_image), QOI (koi_image), WebP
  (tiny_webp: lossy and lossless, no animations), PUG (a JPG colour plane, a
  PNG alpha plane, a footer: r-lyeh's); one encoder by extension (.png .jpg
  .qoi .pug): `renderer.image.convert`, `write_rgba`, the atlas packer's sheet.
  The texture viewer and the atlas packer take them. (tests: spriteanim_edit)
- [ ] 🧪 **Sprite animator** (2026-11, plugins/spriteanim, runtime/anim.lua): a
  `.anim` per spritesheet (version 2): animations, frames (rect, anchor
  from the rect's top left (`pivot`), pause, events, hitboxes 1..10 from the
  rect, outline colours 1 and 2, `jump`: a frame, or another animation and
  its frame; no Loops), drawn on the sheet (Frames tool: drag out, move,
  size, the anchor and hitboxes along; Hitboxes tool, or 1..9 / 0 held:
  that hitbox; the anchor dragged anywhere; snapped to a grid), each hitbox
  its colour, a preview that plays at its anchor with its outlines (lite's
  `img:outline()`; render.h bakes the same: solid, round the solid pixels), the
  mouse's shape (a hand on the anchor, resize arrows on edges and corners, four
  arrows while moving), undo, Import... (a picture, an Aseprite file). Older
  files (absolute anchor, hit1 / hit2, loop, a flow) read as version 2
  (`anim.upgrade`; a flow still runs). Hitbox names (`hit_names`, file-wide;
  `a:hitbox(st, "attack", x, y)`; Aseprite slices other than hit1 / hit2:
  named hitboxes 3..10), a strip of the animation's frames under the sheet
  (click: pick), the preview stepped (`,` `.`) and its onion skin (O). Aseprite files read in
  Lua (ase.lua: RGBA / grayscale / indexed, layers, cels raw / linked / zlib,
  tags with their directions and repeats, slices as hitboxes and pivots)
  into a sheet + `.anim`. Games: `w:anim`, `a:step` (events), `a:image`
  (the `image` component's new `ax`, `ay`: its anchor), `a:hitbox`, `a:hitboxes`.
  Outlines drawn (render.h: the `image` component's `outline1` / `outline2`,
  its shape tinted round it; `a:image` passes the frame's). (tests: anim.lua,
  spriteanim_edit)
- [ ] 🧪 **Content browser** (2026-11, `plugins/content`): a folder as tiles (UE5's Content
  Browser): folders, pictures for textures and models, a colour per kind (`types.lua`:
  UE5's colours), back / forward / up and the path's folders, RMB actions (open, open with,
  copy path, file manager, rename, duplicate, trash into `.trash/`, new folder), a search bar
  with tags (kinds, masks, fuzzy, left out), the folders below searched. `replay <folder>`
  opens it (a game folder: the game, replay.c `is_game_dir`), so does Assets > Content
  browser. Lite: `img:resized`. Tests: content_browse (20 checks).
- [ ] 🧪 **The home, game pictures, new games** (2026-11, `plugins/content`): `replay` with no
  file opens the content browser on `games/` (replay.c: home mode; `host_call("home?")`); a
  double-click there plays a game in this editor (`host_call("play_game <path>")`: replay.c
  `world_switch`, after asking about unsaved world edits; the browser's tab stays). Pictures:
  a game with none gets one 3 s into a play (the game view's middle, square: 85% of its short
  side, at most 256 px, JPG, base64) in its folder's `.thumbnails.lua` under its name
  (replay.c `thumb_capture` -> `editor_set_thumb` -> `lite_set_thumb`: thumbs.lua; RMB
  Refresh picture: `host_call("thumb_again <path>")`, played if it isn't). Every folder
  starts with a [ + ] tile: a new folder, a new file (any extension: a plugin's kind starts from its
  starter), New asset > (each plugin's starter file: its `templates/`, here, opened in it); in `games/` also a
  game folder or a `.lua`, `.c2`, `.tl`, `.hurdy` game (runtime/template.*). Scripts in
  their language's colour (types.lua `colors`, `names`). Previews (textures, models) cached in
  their folder's `.thumbnails.lua` (`{ m = mtime, s = px, d = <PUG, base64>, w, h, info, sk }`,
  written a second after they're made, dropped when the file is gone); a folder's icon: a
  mosaic of up to 4 of its pictures (games first). Tooltips (the mouse still half a second):
  a game's about line, kind, size, lines, picture size / triangles, what opens it, its date;
  a folder's counts and size. Lite: `renderer.image.decode(bytes [, "base64"])`,
  `img:encode([kind [, quality]])` (base64). Tests: home (25).
- [ ] 🧪 **3D picking by rays** (2026-11, docs/3D.md §21): a click sends a ray through the
  camera3d's picture: `bounds3d` shapes (box, sphere) first, else a mesh's box then its front
  triangles; the nearest wins (a smaller 2D thing over the picture keeps the click). Model
  viewer: the fly camera (RMB held), Alt+letter keys, the outline off at first. Tests: "3d
  viewport" (rays: a hit, a bent arm, its box's empty corner, a back face, a sphere bigger
  than its mesh), modelview_edit (43).
- [ ] 🧪 **3D, part 3** (2026-11, docs/3D.md §20): the editor's fly camera (RMB held on a 3D
  picture: mouse look, W A S D Q E, Shift, the wheel's speed, R back; the game's camera
  untouched), the selected 3D node outlined (yellow, 2 px: its silhouette grown, over the
  picture, GPU and CPU alike). Model viewer: clips cross-fade (Blend, 0.25 s), a Sequence of
  clips and pauses (reorder, loop), O for the outline. Tests: "3d viewport" (flying, R, the
  outline), modelview_edit (38).
- [ ] 🧪 **3D in games, part 2** (2026-11, docs/3D.md §19): `animator.blend` (a second clip
  mixed in: cross-fades), `w:project3d` (3D to the 2D world: name tags), 3D nodes picked by a
  right-click (their projected boxes). The model viewer's M (the model on / off). kgirls3d:
  a name tag; played with FWK v1's controller, number by number (2026-12: the take played by FWK's frames,
  camera-relative run at its speed, its jump, punch dash and kick, its timings; its trailing camera).
- [ ] 🧪 **MagicaVoxel** (2026-11, docs/3D.md §18): `.vox` by our own reader (ogt_vox is C++):
  models, palette, the scene graph (translations, turns, groups, hidden nodes and layers); a
  quad a visible voxel face; a voxel 10 cm, stood on y = 0. games/common/house.vox (a house,
  a tree turned in the scene). The model viewer opens it.
- [ ] 🧪 **Model viewer: overlays and thumbnails** (2026-11, §18): the skeleton (K), the
  wireframe (W), the normals (N), drawn by the host over the picture (x-ray); the tree's
  `/assets` shows models as pictures (`thumbnails = "model"`, `host_model_thumb`,
  `renderer.image.from_rgba`). Tests: modelview_edit (the lines counted).
- [ ] 🧪 **Blend shapes** (2026-11, docs/3D.md §17): FBX blend shape channels (offsets a vertex,
  normals too), their weights animated by the clips (sampled with the frames), or set by
  the game: `animator.morphs = { mouthO = 1 }`; before the skin. kgirl's 10 face shapes.
  The model viewer: a slider each. glTF morph targets too (`targets`, `weights` channels, the mesh's default weights, `targetNames`). Tests: "3d fbx", "3d viewport" (blob.glb), modelview_edit.
- [ ] 🧪 **FBX** (2026-11, docs/3D.md phase 6; ufbx in editor/3rd/): meshes (visible ones),
  materials' base colour and texture, skins (bones and their ancestors as joints, a bind a
  cluster), animation stacks sampled at the file's frame rate; sub-clips from
  `<file>@animlist.txt` / `animlist.txt` (glTF too). games/kgirls3d.lua (kgirls01, CC
  BY-NC-ND). The model viewer opens `.fbx`. Tests: "3d fbx", modelview_edit.
- [ ] 🧪 **Skinning** (2026-11, docs/3D.md phase 5): glTF skins (4 joints a vertex) and
  clips (translation, rotation, scale; step, linear, cubic read as linear) read by cgltf;
  `animator = { clip, t, loop }` poses a node's mesh (CPU skinning; the GPU gets the posed
  vertices). The model viewer plays and scrubs clips. games/common/arm.glb (two joints,
  "bend"), in spin3d. Tests: "3d viewport" (a vertex at 0.5 s and 1 s, the bent arm's
  pixels on both), modelview_edit. IQM: postponed.
- [ ] 🧪 **Shadows** (2026-11, docs/3D.md phase 4): `camera3d.shadows = true | { size, area }`:
  the sun's depth map (orthographic, fitted to the scene or `area` m round `at`), PCF 3x3,
  normal offset against acne; the GPU (a depth pass, `shadow.frag`) and the CPU
  (raster3d.h) do the same test texel by texel. spin3d and the model viewer (a floor, S)
  use them. Tests: "3d viewport" (a shadow's colour on both), modelview_edit.
- [ ] 🧪 **Model viewer** (2026-11, `plugins/modelview`; docs/3D.md phase 7): glTF in a
  Lite tab (orbit, pan, zoom, fit; vertices, triangles, size, parts, textures; read
  again on change). Lite leaves a hole (`renderer.clear_rect`), the host draws the 3D
  there under Lite's picture (`host_view3d`, `host_model_info`; GPU or CPU), so
  menus stay on top and nothing is read back. Tests: modelview_edit.
- [ ] 🧪 **3D on the GPU** (2026-11, docs/3D.md phase 3, editor/render3d.h): the viewports
  drawn by SDL_gpu (shaders: editor/shaders, GLSL to SPIR-V and MSL by editor/tools/shaders.sh,
  checked in), their own colour and depth textures wrapped as the 2D renderer's
  pictures; the CPU when there's no GPU (`cpu = true`, `REPLAY_3D=cpu`). Tests: the
  same exact colours on both (lavapipe here).
- [ ] 🧪 **3D viewports** (2026-11, docs/3D.md phase 2): `camera3d` (a picture of its
  subtree's 3D nodes in the 2D world), `transform3d`, `mesh` (glTF by cgltf: nodes baked,
  vertex colours, base colour factors and textures, embedded or beside; built-in cube,
  plane, sphere), drawn by the CPU rasterizer (editor/raster3d.h: near-plane clipping,
  culling, Lambert + ambient, perspective-correct textures). games/spin3d.lua. Tests:
  "3d viewport" (exact colours, clipping, culling, nesting, textures, models read).
- [ ] 🧪 **The renderer on SDL_gpu** (2026-11, editor/gpu.h; docs/3D.md phase 1):
  `SDL_CreateGPURenderer` on a device of ours (SPIR-V and MSL shaders: Vulkan,
  Metal; DXIL later), the 2D unchanged on it; SDL's own renderer when there's
  no device (`--gpu off` too). Tests: the full suite on lavapipe (Mesa's
  software Vulkan).
- [ ] 🧪 **Host keys and the mouse** (2026-11): Alt+click on Play: standalone
  (RMB too); Alt+Enter / F11 full screen in the editor, saved (Editor >
  Full screen, `.preferences.lua` `fullscreen`; F11 at a breakpoint: step in); a
  standalone game: Alt+Enter / F11 full screen, Cmd+Q / Alt+F4 quit, a game
  takes them with `/config keys = { fullscreen = false, quit = false }`; a
  standalone game that reads the mouse keeps it in its window while focused
  (`SDL_SetWindowMouseGrab`; `window.grab = false`: not). `w.in_editor`,
  `w.is_retail`, `w:wall_time()` / `w:wall_date()`.
- [ ] 🧪 **Script games' savegames on disk** (2026-11): `.saves/<name>/` beside
  the script (were in memory: lost at exit), set before the script runs so
  it can load while it builds the world. `w:memo(name [, v])`: a value kept
  in memory while the program runs, never on disk (the tutorial's step: a
  finished run isn't the next one's).

## Demos (games/)

- [x] `scene1.lua` / `scene2/` — the same demo as a script and as a folder
  (both follow the layout; `scene2/`: `assets/ship` drawn through `ref`,
  `objects/`, `data/`, `systems/`, `classes/shot`). While it plays the
  ships shoot now and then: each shot an entity under `/entities/shots`
  (watch the tree), gone when its life (from `/classes/shot`) runs out;
  random from a seed in `data/state`, so rewinds replay the same shots.
- [x] `pong.lua` / `pong/` — pong, single file vs folder (byte-identical worlds).
  Swept collisions, AI paddle, game-over banner with countdown.
- [ ] 🧪 pong for two: player 2 plays the right paddle (W / S in its view)
  when it's in the game, else the computer does (the left one too, when
  player 1 is out). Tagged: the score `replicate = true`; the ball and the
  left paddle `{ by = 1, predict = true }`; the right paddle `{ by = 2,
  predict = true }` (player 2's own while it plays: no lag for it);
  `data/input/p1` and `p2` (each player's held keys) `1` / `2`. Any
  player's space / enter / escape restarts after a game over.
- [ ] 🧪 `hop/` — a tiny platformer: the level is a tile map (`assets/level1.tmap`,
  drawn by `tilemap` components, one node per layer; the ground layer is
  solid, lava hurts, the items layer becomes gems and a door), the sounds
  are `.sfx` (`w:sound`). Edit the map or a sound while it plays: it shows
  / sounds so at once. An options menu (O / Start: `assets/settings.options`,
  the options plugin's): name, jump, speed, HUD, volumes, Restart.
- [x] `snake.hurdy` / `snake/` — snake with every system in Hurdy; after a game
  over a new one starts in `restart_after` seconds (space skips it); the RNG
  seed is world data, so rewinds replay exactly. The layout: `systems/`,
  `data/`, `objects/`, and the body cells in `/entities/snake` (spawned
  while playing).
- [ ] 🧪 `orbitbreak.lua` — a Super Hexagon-like game in one file (ported from
  `orbitbreak.html`): rings close in, turn round the orbit to pass through
  their gaps; passes build a combo, a gold spark in the middle of every gap fills the pulse (space) that
  breaks the rings near you; the arena spins, flips and changes colour as it
  speeds up (the rings start slow). The rings can throb on a beat (`shake`
  in `/data/state`, off for now; `beat`, 0..1, for a music track to set);
  the orbit, the core and the player never do. Drawn with `tris` (thick arcs), layers (`/data/layers`: sky,
  back, default, front); the RNG seed is in `/data/state`.
- [ ] 🧪 `starfall.lua` — a shoot'em up in one file: the orange ship follows
  the mouse on a spring (it speeds up and slows down by itself; a pad's stick
  or WASD / arrows fly it too), LMB (or A / RT / SPACE) fires; ten waves of blue
  ships on their paths, then a boss made of rocks (a big one, two rings of
  smaller ones turning and breathing, a glow) in three phases. Its patterns,
  ships, waves and boss: `games/common/starfall.bullets` (the bullet editor);
  every enemy bullet drawn as a round dot (11 px or more, whatever sprite its
  pattern asks for) with a white glint; only the ship's small core is hit; the sky scrolls (the space picture,
  every other copy upside down: no seam), stars at three depths, sparks.
  Which stage: `/data/rules.stage` (a .bullets of games/common/); the window is its play field.
  The score: how much of the stage is cleared, 0.00% to 100.00% (the ships
  shot down, of all the waves', half; the boss, the other half, as it loses
  hp; no boss: the ships are all of it).
  Test: run.lua's `starfall` (a scripted mouse plays to the boss and wins).
- [ ] 🧪 `arkanoid.lua` — bricks and a paddle (r-lyeh's): A / D or the arrows,
  Space launches (and restarts). The ball moves in steps of 4 px at most
  (nothing tunnels at high speed or x4), bounces off the paddle's top at an
  angle set by where it lands (60 degrees at the edges) plus a little of the
  paddle's motion, keeps its speed; a side hit pushes it out sideways;
  bricks are hit as a circle (corners only when touched), bounce off the
  side hit. Test: run.lua's `arkanoid`.
- [ ] 🧪 `fairy/` — a room (a tile map) and a fairy to talk to (`assets/fairy.dialog`,
  the dialog plugin's sample): walk, talk (space / A), pick answers (up /
  down); carry the bananas and you can ask her about them.

---

## Upcoming

**Editing**
- [ ] 🧪 **One undo for everything**: the tree's stack also takes every
  property edit (viewer_prop_* wrapped: the components they change, as
  they were) and every move in the game view; the same edit again within a
  second joins its step (sliders, scrubbing). Ctrl+Z over the tree, the
  properties, or the game view (stopped / paused). In memory only (the
  tree's file steps stay on disk as before); Stop drops the steps made
  while playing; reading the same world again keeps the stack. Test:
  runtime/tests/tree_undo.lua.
- [ ] 🧪 **Headless runs** (`edit <game> --headless [--ticks N]`): no window or
  renderer; the world played N ticks of 1/60 s as Play would, `--key
  "space@30"` / `"w@10-90"` (held), `--type "assert(...)@600"` (Lua on the
  world, as the console); prints each check and a summary, exit code 0 / 1
  (a failed check, a tick's error, broken code). For CI and scripts.
- [ ] 🧪 **GPU skinning and instancing** (2026-11, docs/3D.md §23, §32): a skinned
  model is skinned in the vertex shader (mesh_skin_vert.h; up to 256 binds; a
  weighted blend shape: the CPU), and copies of one mesh are one instanced
  draw per part, skinned ones too (each copy's pose in the frame's bones
  storage buffer). Picking and outlines pose on the CPU only when they need it.
- [ ] 🧪 **Landscapes** (2026-11, plugins/landscape, runtime/landscape.lua):
  `.land` height fields: a generator (flat, hills: seed, height, scale,
  octaves, ridges, sea), brushes (sculpt, smooth, flatten, erase), colours by
  height and slope; `landscape3d` on a node, `w:landscape(name)` with
  `land:height_at` / `normal_at` / `ray`. The editor: 3D preview, a brush ring
  on the ground, undo a stroke, samples (hills, peaks, dunes). Demo:
  games/landscape3d.lua. docs/3D.md §33.
- [ ] 🧪 **C² kernels** (2026-11, editor/3rd/c2, editor/c2_lua.c; docs/C2.md): r-lyeh's
  JIT C compiler built in; `require "c2"`: kernels (a plain `.c` file's functions, found by reading the
  file, called from Lua by name, values converted by their C types; `.c2` files too), typed buffers
  shared in place, hot reload (a broken save keeps the last good code; the status line says so),
  sandboxed. Kernels (2026-11, each checked against its Lua, the same numbers): particles (~30x a
  frame, the renderer reading its buffer), landscape build and brushes (~10x), ed25519 (~27x), path
  (A*, JPS, flow fields on baked grids: ~9-10x), foliage scatter (~4.5x), the terrain generator
  (~11x), flock (~6x), sfxr (~9x). Exported along. A crashing kernel is an error, not the editor's
  end (2026-11: the call abandoned, its call stack with `c2.debug(true)`, refused until fixed; 2026-12: C²'s own
  C2_guard and C2_set_arena, Replay's arena past C²'s 8: docs/C2_requests.md). The probe and breakpoints in C²
  (2026-12: C²'s line hook; a stop mid-kernel, F5 / F10 / F11 / Shift+F11; test "break in C²").
- [ ] 🧪 **C and C² in the node graph** (2026-11, P3.1 and P3.2: plugins/nodegraph/cparse.lua): a `.c` /
  `.c2` / `.h` file flips to its graph like a Lua one: C read into the graph's tree (functions, declarations,
  statements, expressions; types kept as text, coloring the pins: double a number, int an integer, char * a
  string, pointers and structs tables; `struct`, `#include`, prototypes as declarations). Every C and C² file of
  the project and C²'s own runtime read. Edits write C (P3.2): literals, expressions, renames, wires, moves
  (`//@node` tags), the Add menu's C statements (floating in `/*@float ... */` until wired into the flow: a
  then, an else made for it, a loop's body), deletes, paste; every edit must leave C that reads, else it's
  refused. C's own forms (2026-11): a parameter added (`double argN`; the file's calls get a 0) or removed (its
  calls' argument too; `(void)` when none is left; refused while used), a return value (a `void` function returns
  that variable's type, every return one, a placeholder for the others; a function returning one already:
  refused, C returns one value), collapse to function (a `static` function above the enclosing one, its
  parameters typed from their declarations, one value back: declared at the call, or assigned; more than one:
  refused); a void function's "+ add value" asks for the type (a menu: C's, the file's structs), a bare return in
  a function returning a value gets one of its type; RMB on a function's header > Return type (to void: its
  returns lose their values; from void: placeholders). Structs: their fields read (cparse: TypeDecl body.fields),
  the file's structs as classes; an initializer is a table node (`.name = value` fields: add, remove, retype; its
  struct's missing fields offered); a struct's node: RMB > Add field / Remove field / Field type (`double x, y`:
  split when one changes; a field the file reads (.x, ->x): refused). A refusal over something still used (a
  parameter, a field) is a warning (its colour) and pins its references for 10 s, fading. Still Lua only:
  split / merge pins and outputs, naming a table, a declaration's extra values. Tests: tests.lua ("nodegraph C"),
  run.lua's `graph of C` (edits on a copy, each still compiling with C²), `graph of C, edits`
  (nodegraph_c_edits.lua: 18 checks).
- [ ] 🧪 **REC** (2026-11, editor/rec.h): the status bar's last button (gray; blinking red while it
  records). Its menu (menus.h "rec", reopened after each tick): Record editor (the window; else the game alone: its
  layer, or the game's rect with its overlay when the editor's hidden), Record mouse (an arrow drawn in: the system's
  isn't in what's drawn), Record overlay (else hidden while recording), Record audio (the game device's postmix,
  16-bit, silence padded where it's paused), FPS 6 / 12 / 24 / 30 / 60, Screenshot, Video, Close. Screenshot: the
  frame after the menu, `captures/<game>_NNN.png` + `.jpg` (where Replay started), Spectral's shutter
  (editor/sounds/camera.wav, its own stream), the picture on the clipboard (image/png, image/bmp). Video: frames at
  the rate by wall time (a slow frame held longer), queued to a thread: ffmpeg found beside the exe, where Replay
  started, or on the PATH (rawvideo rgba on its stdin -> libx264 crf 18; the .wav muxed in as AAC after: an .mp4)
  else jo_mpeg (editor/3rd/jo_mpeg.h, public domain: MPEG-1, all key frames, an .mpg; 6 / 12 fps written as 24; the
  sound beside it, `<name>.wav`; the menu's dim lines and the log say ffmpeg is the better path); a click stops it,
  the file's path on the clipboard. `host_call("rec?")`,
  `host_call("rec_stop")`, `REPLAY_REC_NO_FFMPEG=1` (the built-in encoder), `REPLAY_REC_DEBUG=1` (ffmpeg's errors
  shown). Test: run.lua's `rec` (the .mp4 with ffmpeg; the .mpg without, Linux / macOS).
- [x] **Tests from the editor** (2026-11, editor/menus.h, data/replay.lua: lite_run_tests): the main menu's
  Editor > Tests > (All, a group, a suite) runs runtime/tests/run.lua with replay as its Lua, live in a Console tab (the
  summary in the log at the end; while it runs, a braille spinner on the Console's last line, in the time column: console.running()). Test: run.lua's
  `tests_menu`.
- [ ] 🧪 **Games in C²** (2026-11, docs/C_GAMES.md; runtime/cgame.lua, runtime/c2/replay.c2): a `.c2` file is a
  game script: `setup()` builds the world (Lua data), its systems are C² functions (`<name>_run`, `_tick`,
  `_on_key`) as code leaves; `#import "replay"`: `rp_*` (nodes by path, spawn, query, fields by path). First:
  games/pong.c2, the same world as pong.lua to the bit. Folder worlds: `systems/<name>/system.c2`
  (games/pong_c2). Online: `rp_online`, `rp_peer`, `rp_owns`, `rp_net_now`, `rp_as_seen` (pong_c2's ball: lag
  compensation in C²).
- [ ] 🧪 **Foliage on landscapes** (2026-11): a .foliage's `ground`
  (a .land): copies on its surface, grown again when it changes (a brush:
  the copies under it follow live, F.drape); a layer's `align` (leans with
  the slope), `slope` and `altitude` (where it grows). Both editors show
  them together. docs/3D.md §34.
- [ ] 🧪 **Foliage** (2026-11, plugins/foliage, runtime/foliage.lua): `.foliage`
  layers scattered over an area (density, size, scale, yaw, tilt, sink,
  colour and shade, clumps, spacing); `foliage3d` on a node under a camera3d;
  `w:foliage(name | settings)`. The editor shows it in 3D (orbit) or from
  above. A built-in `grass` mesh (tufts of blades), bent by the wind on the
  GPU (a layer's `wind`) and thinned by distance (`fade`): docs/3D.md §24.
  Trees, pines and bushes made by rules (`"tree"`, `"pine"`, `"bush"`, a few
  variants a layer), and a brush: copies put by hand along a stroke, or where
  the scatter grows painted (3D or above; a stroke one undo step): §25.
  Demo: games/meadow3d.lua.
- [ ] 🧪 **Lite's background work no longer eats the frame** (2026-11): the
  project scan and the node graph's module reading wait while the game plays;
  textproxy's thread waits a frame. While playing, lite's share of a frame
  went from ~12 ms to under 1 ms.
- [ ] 🧪 **Picking in the game view is LMB's** (2026-11): stopped or paused, a
  click selects what's under it on release (a drag past 4 px doesn't; Alt:
  its class part; nothing: none), without moving the keys; a double-click
  opens its source (inspect). The right button never picks: stopped or
  paused it's the fly camera's (held on a 3D picture), while playing the
  game's (a game that wants the mouse), never the camera's. replay.c:
  `lclick`, `select_node`.
- [ ] 🧪 **The game view tab** (2026-11, plugins/gameview, Game > Game view):
  the game docked in a Lite tab (split, dragged to any pane). The tab
  leaves a hole and reports its rect (`host_call "gameview x y w h active"`,
  `open` / `off` / `closed`); the host makes that the game view (`gv`; Lite's
  pane is `lv`), fits the game's own size into it, draws it under Lite's
  picture, and routes the mouse over it to the game (a press there gives it
  the keys: `dock_focus`; elsewhere: Lite's). While open: no fade, Lite
  always shown, Play gives the game the keys. Behind another tab: Play,
  Rewind, a step or the timeline bring it to the front (`dock_show`). The
  eye is disabled while it's open.
- [ ] 🧪 **Renamed** (2026-11): the `xform` / `xform3d` components are
  `transform` / `transform3d` (games, docs, tests, the `xform.lua` leaves).
  The old names are still read (ecs.LEGACY: spawn, set / get, load, systems'
  requires; disk.lua: `xform.lua` read unless `transform.lua` is there; the
  renderer falls back too), and a Save writes the new ones. Flags: `--stop`
  (was `--stopped`), `--profile` (was `--prof`); the old ones still work.
- [ ] 🧪 **New makes the file at once** (2026-11): a plugin's New (from its
  template) writes it beside the game's files (`assets/`, else its folder)
  under a free name and opens it; no save dialog first (it read as an
  Open...). `new_file_at(name)` still asks where (projectplugins.lua).
- [ ] 🧪 **The launcher keeps its flags** (2026-11): a game opened from it,
  then closed, starts the launcher again with the same command line
  (`--profile` stays on for the next game).
- [ ] 🧪 **Drag nodes in the game view** (100%, stopped or paused): LMB drag on
  a node moves it (into its parent's space: the parents' turn and scale
  undone), Alt+drag turns it around its middle, the wheel while dragging
  scales it; the picked instance moves (as RMB picks). Selected on release;
  Save writes it. One undo level per drag. replay.c: move_start / move_drag
  / move_finish; boot.lua: viewer_move_begin / by / end.
- [ ] 🧪 **The transform gizmo** (2026-11, stopped or paused): handles on the
  selection. W / E / R, Space (the next one), or the three buttons at the
  game view's bottom left switch between move (arrows, plane squares
  between two axes, a free square), rotate (rings, plus an outer orange
  ring about the line to the camera) and scale (boxes along its own axes,
  a white middle box for `s`). Ctrl snaps (2D 8 units, 3D
  0.25 m, 15 degrees, 0.1). Beside the mode buttons (2026-11): World /
  Local, Snap (always on; Ctrl flips it; the wheel: its step) and a ground
  grid in 3D. The whole selection moves with it (Shift+click adds to it in
  the game view, Ctrl+click adds or removes). End drops the selected 3D
  nodes onto what's under them; the 3D rings are semicircles (the near half). One undo level per drag, and the properties
  update live. One design worked in 3D: a 3D node (transform3d under a camera3d)
  is dragged by rays through that view's picture (the nearest point on an
  axis, a plane facing the camera, rotation about a world axis turned back
  into transform3d's angles). A 2D node gets the same gizmo seen from the front,
  orthographic: no z arrow and no x / y rings. Constant screen size, smaller
  where it would reach the camera. editor/tgizmo.h; boot.lua: viewer_move_by
  (dsx, dsy), viewer_move3d_begin / set; `host_gizmo` for tests. 2026-12: # draws a
  grid in 2D views too (the snap step's), and Pivot / Center: a selection turned and
  scaled each round itself or all round their centre (2D and 3D).
- [ ] 🧪 **Earlier saves, per node** (2026-11): each Save keeps the nodes it
  changed as they were (its reverse, node by node) in `.history/`
  (`<game>/.history/<time>.lua`; a script or a save file: `.history/<name>/`
  beside it; the last 100; a dot folder: never read as nodes, never
  exported); the tree's menu `Earlier saves >` lists the ones that changed a
  node, and one picked puts it back as it was then (unsaved). boot.lua:
  viewer_saves, viewer_restore_save. (tests: save_history.lua)
- [ ] 💡 Grid and snap; layers / draw order; camera follow (double-click).

**Time**
- [x] 🧪 **Fonts, round 2** (2026-10): TrueType text drawn as a cached texture
  (per text, font, size, wrap width, alignment, colour; 256) on a quad through the
  node's whole transform: it turns, scales and shears with its node, rendered at
  the size it shows (sharp). `width` wraps it (TTF_RenderText_Blended_Wrapped, the
  lines aligned in it), `shear` slants it (a cursive), `transform.shear` /
  `shear_y` shear any node and all it draws (render.h: rotate . scale . shear).
  `w:text_size(text, font, size, width)` (TTF_GetStringSizeWrapped; an estimate by
  words without a host). An options menu's `look = { font, font_size }` (its file,
  under the game's own look): its texts in that font, rows as tall as it, the
  editor's preview too (games/hop). (tests: options.lua, suite "step mode"'s text_size)
- [x] 🧪 **Error overlay** (2026-10, editor/fatal.h): a code system that fails while
  running (World:_broke: w.code_err, w.fail_seq), a tick that fails outright, or
  the game's own `w:panic(title, text)` opens a box over the game area, over the
  game's overlay and the pointer: the error, its file and line (a script's
  system: its line in the script, ecs.chunk_origins; a folder world's: its
  component's file). Modal (fatal_event: every input event is its; game_input
  not called: no mouse, no pads), the game paused; Enter / Space / ESC /
  Continue dismiss it (resumed if it was playing; `w.on_panic_closed`), a click
  on an error opens its line (editor_open_error; paused). The tree's rows of a
  failing system and its parents are red ('r', sidetab.lua), a click opens the
  line (viewer_source). Exported games show it too. `host_fatal()` (tests).
  Headless: a panic prints and fails the run. (test: suite "error overlay")
- [x] 🧪 **Step mode** (2026-10): paused, two buttons at the timeline's start go a tick
  (1/60 s) back or on (editor/world.h `step_tick`: back from the snapshots, a seek;
  on: a seek while there's a future, else one tick played), held: again every 50 ms
  after 350 ms; the wheel over the timeline: a tick a notch; the tick in the time
  label and the tooltips.
- [ ] 💡 Quick-save / restore slots on the timeline; diff view of what changed on disk.

**Code**
- [ ] 🔜 **Sandbox budgets** for code leaves: CPU (instruction count), memory and
  stack limits, so no script can hurt the host.
- [ ] 💡 Error overlay per node: mark the failing system red in the tree.
- [ ] 💡 More languages through `ecs.languages` (anything that compiles to Lua).

**Node graph (next steps)**
- [ ] 🔜 Widgets from LuaLS types (`---@class` / `---@field`, `---@alias` enums),
  so a field shows the right widget even when its value is `nil` or a variable.
- [ ] 🔜 Multiple results: `local a, b = f()` wires each call output to its local;
  annotations of functions in other files (modules).
- [ ] 💡 Operator nodes: not planned. A node holds a whole expression
  (`3 + 5 * 2 + sin(t)`), like UE5's "math expression" node.
- [ ] 🔜 Structure editing: add / remove statements and branches; opaque "code"
  nodes for anything that doesn't map to nodes.
- [ ] 🔜 Hurdy files (hurdyl's syntax tree).

**Order**
- [ ] 🔜 Scoped order lists (an `order` per subtree, not only at the root).

**Multiplayer**
- [ ] 💡 Prediction with exact timing (the owner's frame in each state, input
  sequence numbers) instead of half the round trip.
- [ ] 🔜 NAT traversal (hole punching through the host as introducer is half
  there: everyone pings everyone): a ticket of its own (docs/ROADMAP.md),
  then WebRTC for browsers.
- [ ] 🔜 The game travels too (assets, modules) when a joiner doesn't have it.
- [ ] 🧪 **Authors, proposals, reviews** (runtime/review.lua, plugins/review):
  the first slice of admin nodes, without the network (proposals travel as
  files). A game's `<game>.review/` beside it: `manifest.lua` (name,
  authors' public keys, the accepted version, its history; signed by the
  first author), `versions/<hash>.world`, `proposals/<from>-<to>.lua` (an
  `ecs.diff` patch, a note, the author's signature, the reviews). A version:
  the first 32 hex digits of SHA-512 over the authored save blob (CR LF as
  LF, empty nodes left out). Signed texts: "replay authors|propose|review
  ..." (runtime/ed25519.lua, the peer key of `.network.lua`). The patch is
  checked by its result (it must make `to` from `from`); `R.test` loads the
  patched world and ticks it (a system error fails it, `w.code_err`).
  Admins: runtime/admins.lua (public keys) and `REPLAY_ADMINS`; never of a
  game they author; one valid accept and no reject accepts (`need`, N of
  M later); the accepted version follows the chain of accepted proposals.
  Update writes the patched world onto the folder (`viewer_disk_write`) and
  the live world takes it as any change on disk (`viewer_poll`). Console:
  `key()`, `propose(note)`, `proposals()`, `review(i, verdict, note)`,
  `update()`. The Review tab (main menu > Online > Review): who you are, Propose /
  Update, the proposals; the picked one's changes (nodes), reviews, *Run
  headless*, Accept / Reject with a note. World folders only for now. The
  launcher skips `*.review`. Tests: `review` (33 checks, both Luas),
  `review (editor)` (author, admin, peer: three editors), `review tab`.
- [ ] 🔜 **Admin nodes**, the rest: proposals over the network, observers
  checking sessions against a game's rules, admins granted by admins
  (docs/ROADMAP.md).
- [ ] 💡 Ownership colouring in the tree (mine / peer / shared / admin-reviewed).

**Assets and packaging**
- [ ] 💡 Textures by content hash (the first binary asset, p2p friendly).
- [ ] 💡 Zip the whole world tree; send deltas between zipped snapshots.
- [ ] 💡 Profiler row: time per system while hovering the timeline.
- [ ] 🧪 **ESC menu and Shift+F1** (2026-11): a short ESC while playing
  pauses and opens a menu (Detach input, Send ESC to the game, Stop the
  game, Resume; closed: resumed); held, ESC is the game's (a game with its
  own ESC menu: the other way round). Shift+F1 detaches the game's input:
  it runs on and hears nothing, the game view works as paused (picking, the
  gizmo, the fly camera); ESC or Shift+F1 again gives it back.
- [ ] 🧪 **3D shapes and debug lines** (2026-11): built-in `cylinder`,
  `cone`, `capsule`, `triangle` and `line` (besides cube, sphere, plane),
  `wire = true` on a mesh for its edges (the GPU's; the CPU draws it solid),
  and dd in 3D: `line3`, `arrow3`, `box3`, `sphere3`, `cross3`, `axes3`,
  depth tested, unlit. Demo: games/shapes3d.lua.
- [ ] 🧪 **Billboards and frustum culling** (2026-11): `billboard = {
  "/assets/x.png", w, h, axis = "y" }` under a camera3d (a picture facing the
  camera, or turning about y; no shadow yet). Every 3D item is tested against
  its camera's view (a bounding sphere against six planes) and drawn only when
  in it; its shadow still is. The meadow: 2600 of 5500 copies skipped.
- [ ] 🧪 **Model viewer: Camera and Benchmark** (2026-11): field of view,
  near and far; Copies (1..2000) of the model on a grid, an animated one
  each from its own time, with what was drawn, culled, triangles, draw
  calls, ms and fps over it. Culling covers posed (animated) meshes too.
- [ ] 🧪 **Markdown viewer: find and minimap** (2026-11): Ctrl+F finds
  every match (marked in the text and on the minimap), Enter / F3 next,
  Shift back; a minimap beside the scroll bar (click or drag scrolls).
- [ ] 🧪 **Particles in games** (2026-11): `particles` (2D) and
  `particles3d` components play plugins/particles' effects (runtime/particles.lua:
  the editor's simulation, now with a 3D mode), stepped by the host while
  playing, warmed up a second; 3D: camera-facing soft quads through blended
  pipelines (alpha sorted far first, additive), unlit, no shadow. Demo:
  games/fire3d.lua. The particles tab's own preview is still 2D.
- [ ] 🧪 **Levels of detail** (2026-11): `/config lod` (distances, cull,
  shadow, auto, debug tints); a mesh's own `lods` files or simpler copies
  made by vertex clustering (skinned too: the base's skeleton); the sun's
  pass a level simpler; `w:lod(n)` and a system's lod argument; the model
  viewer's Benchmark: levels, distances, colours, per-level wireframes. Demo: games/lod3d.lua.
- [ ] 🧪 **Impostors** (2026-12, docs/3D.md §35): `mesh.impostor = { from, axes, views,
  blend, cell }`: far meshes as a picture facing the camera, its views taken once by the
  CPU's rasterizer round y, over a hemisphere or all round (octahedral grids), 1..4 of
  them blended, faded in over the mesh. Demo: games/impostors3d.lua; test "impostors".
  Made off the main thread (jobs), the old pictures meanwhile; the last level of detail
  (`/config lod.impostor`); their shadows (a simple mesh); animated ones (`frames` pictures
  of the animator's clip a view). Tests "impostors async", "lod impostors".
- [ ] 🧪 **Assets read off the main thread** (2026-12, docs/3D.md §36): models, pictures,
  landscape meshes and sounds read by jobs (editor/jobs.h); `/config placeholders` (a grey
  box, a checkerboard, a flat plane, or the game's own) while they're read. Test "assets async".
- [ ] 🧪 **Lua jobs** (2026-12, docs/APIs.md §6): `w:job(fn, input, done)`: a game's Lua off
  the main thread, on a state of its own, values in and out. Test "lua jobs".
- [ ] 🧪 **Typed components and kept draw lists** (2026-12, docs/APIs.md, ROADMAP "Components in
  C"): `transform3d` and `mesh` kept in C as rows, a node's `c` a proxy that sees every write;
  a 3D camera draws from the list it kept while the tree and the nodes' components stay, patched
  where nodes are spawned or removed; 2D `transform`, `color`, `rect`, `circle` typed too, the 2D
  walk's own kept list; `w:each`, `run_all` systems; the timeline's snapshots from the host's
  change log; `w:gather` / `w:scatter` for C² kernels on many nodes' rows (`REPLAY_RETAIN=0`:
  walked every frame). Tests "typed components", "kept draw lists", "kernels on typed components",
  "kept 2D list", "components seen at once", "snapshots from the change log".
