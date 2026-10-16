// editor/retain2d.h - the 2D walk's list, kept (2026-12): the world's tree walked once, then drawn from C while it
// doesn't change. Part of render.h (included there, after draw_node_self).
//
// As retain3d.h's for a 3D camera, for the 2D walk from the root (draw_layers, one layer: with layers, walked as
// before). An entry a node, in walk order: its depth, its node (a registry ref), its components' state (columns.h
// NodeState), its rows. A node is simple when all it has is a typed transform, a typed rect, circle or image and maybe a typed
// color and hidden: drawn from its rows (its matrix kept by its row's version), picked, its gizmo, as draw_node_self
// would. Any other node is drawn by draw_node_self (its children: entries of their own). A node's components assigned
// (its state's version moved): read again. The list is made again when the tree changes (w._gen), a node's components
// are replaced whole (w._cgen), the world or its root is another, or a node not walked when it was made (hidden, a 3D
// view's subtree) is to be drawn. Nodes spawned or removed: as retain3d.h's, the parents w._klog names have their
// children's part made again (ret2_patch), the rest kept.
#pragma once

typedef struct {
  int depth, ref;                                  // (ref: its node, LUA_REGISTRYINDEX)
  const void *ptr;                                 // (its node's table: which one, for ret2_patch)
  NodeState *ns; Uint32 ns_ver;
  Row *tr, *cr, *vr;                               // (its transform, color, rect or circle rows)
  char *path;                                      // (its name: after the last /)
  Uint8 vk, simple, hidden, nokids, dead;          // (vk: 0 rect, 1 circle, 2 image; dead: not drawn (the layout's), nor its subtree)
} Ret2Entry;
static struct {
  Ret2Entry *e; int n, cap;
  bool ok, rec;
  lua_Integer gen, cgen;
  const void *world, *root;
} g_r2;

static bool g_r2_off;                              // (another world drawn into a view: players.h, walked as before)
static void ret2_clear(lua_State *L) {
  for (int i = 0; i < g_r2.n; i++) { if (g_r2.e[i].ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, g_r2.e[i].ref); SDL_free(g_r2.e[i].path); }
  g_r2.n = 0; g_r2.ok = false;
}
static void ret2_classify(lua_State *L, int node, Ret2Entry *e) {   // (what it is now: simple or not, its rows, hidden)
  int top = lua_gettop(L);
  e->simple = e->hidden = 0; e->tr = e->cr = e->vr = NULL; e->ns = NULL;
  lua_getfield(L, node, "c");
  int c = lua_gettop(L);
  if (!lua_istable(L, c)) { lua_settop(L, top); return; }
  e->ns = comps_state(L, c);
  if (e->ns) e->ns_ver = e->ns->ver;
  Uint64 cm = comp_mask_of(L, c);                  // (c: its store now)
  if ((cm & CM(CM_HIDDEN)) && fbool(L, c, "hidden")) e->hidden = 1;
  Uint64 vis = cm & (CM(CM_RECT) | CM(CM_CIRCLE) | CM(CM_IMAGE));
  bool ok = e->ns && (cm & CM(CM_TRANSFORM)) && (vis == CM(CM_RECT) || vis == CM(CM_CIRCLE) || vis == CM(CM_IMAGE))
            && !(cm & ~(CM(CM_TRANSFORM) | CM(CM_COLOR) | CM(CM_RECT) | CM(CM_CIRCLE) | CM(CM_IMAGE) | CM(CM_HIDDEN)));
  if (ok) { lua_getfield(L, c, "transform"); e->tr = row_of(L, -1); lua_pop(L, 1); ok = e->tr != NULL; }
  if (ok) {
    e->vk = vis == CM(CM_CIRCLE) ? 1 : vis == CM(CM_IMAGE) ? 2 : 0;
    lua_getfield(L, c, e->vk == 2 ? "image" : e->vk ? "circle" : "rect"); e->vr = row_of(L, -1); lua_pop(L, 1);
    ok = e->vr != NULL && !e->vr->raw;
  }
  if (ok && (cm & CM(CM_COLOR))) { lua_getfield(L, c, "color"); e->cr = row_of(L, -1); lua_pop(L, 1); ok = e->cr != NULL; }
  e->simple = ok;
  lua_settop(L, top);
}
static int ret2_push(Viewer *V, int node, int depth) {
  lua_State *L = V->L;
  if (g_r2.n == g_r2.cap) {
    int cap = g_r2.cap ? g_r2.cap * 2 : 256;
    Ret2Entry *e = SDL_realloc(g_r2.e, sizeof *e * (size_t)cap);
    if (!e) { g_r2.rec = false; return -1; }       // (out of memory: no list, walked as before)
    g_r2.e = e; g_r2.cap = cap;
  }
  Ret2Entry *e = &g_r2.e[g_r2.n];
  SDL_zerop(e);
  e->depth = depth;
  node = absidx(L, node);
  e->ptr = lua_topointer(L, node);
  lua_pushvalue(L, node); e->ref = luaL_ref(L, LUA_REGISTRYINDEX);
  lua_getfield(L, node, "path"); e->path = lua_tostring(L, -1) ? SDL_strdup(lua_tostring(L, -1)) : NULL; lua_pop(L, 1);
  return g_r2.n++;
}
static int ret2_record(Viewer *V, int node, int depth) {   // (draw_node, making the list: an entry for this node)
  if (!g_r2.rec) return -1;
  int i = ret2_push(V, node, depth);
  if (i >= 0) ret2_classify(V->L, absidx(V->L, node), &g_r2.e[i]);
  return i;
}
static void ret2_nokids(int ei) { if (g_r2.rec && ei >= 0) g_r2.e[ei].nokids = 1; }   // (its subtree not walked)
static void ret2_dead(Viewer *V, int node, int depth) {   // (a root's child the layout doesn't draw)
  if (!g_r2.rec) return;
  int i = ret2_push(V, node, depth);
  if (i >= 0) g_r2.e[i].dead = 1;
}

// a frame from the list: simple entries from their rows, the others by draw_node_self
static void ret2_draw(Viewer *V, Mat cam, Col col) {
  lua_State *L = V->L;
  static Mat Ms[67];
  static Col Cs[67];
  Ms[0] = cam; Cs[0] = col;
  int skip = -1;
  for (int i = 0; i < g_r2.n; i++) {
    Ret2Entry *e = &g_r2.e[i];
    if (skip >= 0) { if (e->depth > skip) continue; skip = -1; }
    int d = e->depth;
    if (d > 64) continue;
    if (e->dead) { skip = d; continue; }
    if (e->ns && e->ns->ver != e->ns_ver) {        // (a component assigned: what it is, read again)
      lua_rawgeti(L, LUA_REGISTRYINDEX, e->ref);
      ret2_classify(L, lua_gettop(L), e);
      lua_pop(L, 1);
    }
    if (e->simple && e->vr->raw) e->simple = 0;  // (something kept raw in it since: drawn by draw_node_self)
    if (e->simple) {
      if (e->hidden) { skip = d; continue; }
      Mat M = mat_mul(Ms[d], mat_of_row(e->tr));
      Col c = e->cr ? color_of_row(e->cr, Cs[d]) : Cs[d];
      acc_reset();
      if (e->vk == 2) { ImgP ip; if (img_from_row(e->vr, &ip)) draw_image_p(V, &ip, M); }
      else if (e->vk) draw_circle_row(V, e->vr, M, c); else draw_rect_row(V, e->vr, M, c);
      const char *p = e->path;
      if (p && V->selected[0] && !V->standalone && g_alpha >= 1.f) {   // (the selection: the gizmo goes there)
        if (!strcmp(p, V->selected)) tg_note_2d(p, M);
        if (is_selected(V, p)) tg_note_sel2(M);
      }
      if (p) pick_add(p, NULL, NULL, acc_x0, acc_y0, acc_x1, acc_y1, acc_solid, acc_seg0, nsegs, 0, 0);
      V->drawn++;
      if (!V->standalone && V->gizmos && p && gizmo_wanted(V, p) && g_alpha >= 1.f) {
        const char *nm = SDL_strrchr(p, '/');
        draw_gizmo(V, M, nm ? nm + 1 : p);
      }
      if (e->nokids) { g_r2.ok = false; skip = d; continue; }   // (hidden when the list was made, shown now: made again next frame)
      Ms[d + 1] = M; Cs[d + 1] = c;
    } else {
      lua_rawgeti(L, LUA_REGISTRYINDEX, e->ref);
      Mat M; Col c; int lay; bool k3 = false;
      bool shown = draw_node_self(V, lua_gettop(L), Ms[d], Cs[d], d, 0, &M, &c, &lay, &k3);
      lua_pop(L, 1);
      if (!shown || k3) { skip = d; continue; }   // (hidden; or its 3D view drew its subtree)
      if (e->nokids) { g_r2.ok = false; skip = d; continue; }   // (its subtree wasn't walked when the list was made: next frame)
      Ms[d + 1] = M; Cs[d + 1] = c;
    }
  }
}

// --- the list patched: nodes spawned or removed (w._klog's parents), the rest kept (as retain3d.h's ret_patch) ---
static void ret2_rec_tree(Viewer *V, int node, int depth, bool top) {   // (a new node and what's under it: entries)
  lua_State *L = V->L;
  if (depth > 64 || !g_r2.rec || !lua_checkstack(L, 6)) return;
  node = absidx(L, node);
  if (top) {                                       // (a root's child: the layout may not draw it)
    lua_getfield(L, node, "path");
    const char *cp = lua_tostring(L, -1);
    bool live = true;
    if (cp && world_call(V, "live", 0, cp)) { live = lua_toboolean(L, -1); lua_pop(L, 1); }
    lua_pop(L, 1);
    if (!live) { ret2_dead(V, node, depth); return; }
  }
  if (ret2_record(V, node, depth) < 0) return;
  lua_getfield(L, node, "_kids");
  if (lua_istable(L, -1)) {
    int kids = lua_gettop(L), n = (int)objlen(L, kids);
    for (int i = 1; i <= n; i++) { lua_rawgeti(L, kids, i); ret2_rec_tree(V, -1, depth + 1, false); lua_pop(L, 1); }
  }
  lua_pop(L, 1);
}
// the children of the node at stack `pnode` (its entry pi) made again
static bool ret2_patch_one(Viewer *V, int pnode, int pi) {
  lua_State *L = V->L;
  int pd = g_r2.e[pi].depth + 1, lo = pi + 1, hi = lo;
  while (hi < g_r2.n && g_r2.e[hi].depth >= pd) hi++;
  int nk = 0;
  for (int i = lo; i < hi; i++) nk += g_r2.e[i].depth == pd;
  int hs = 16;
  while (hs < nk * 2) hs *= 2;
  RetHash *h = SDL_calloc((size_t)hs, sizeof *h);
  if (!h) return false;
  for (int i = lo; i < hi; i++) if (g_r2.e[i].depth == pd) {
    unsigned k = (unsigned)(((uintptr_t)g_r2.e[i].ptr >> 4) * 2654435761u) & (unsigned)(hs - 1);
    while (h[k].k) k = (k + 1) & (unsigned)(hs - 1);
    h[k].k = g_r2.e[i].ptr; h[k].v = i;
  }
  Ret2Entry *old = g_r2.e;                         // (the new span goes after the list, then moved into place)
  int base = g_r2.n;
  bool ok = true;
  g_r2.rec = true;
  lua_getfield(L, pnode, "_kids");
  if (lua_istable(L, -1)) {
    int kids = lua_gettop(L), n = (int)objlen(L, kids);
    for (int i = 1; i <= n && ok; i++) {
      lua_rawgeti(L, kids, i);
      const void *p = lua_topointer(L, -1);
      unsigned k = (unsigned)(((uintptr_t)p >> 4) * 2654435761u) & (unsigned)(hs - 1);
      int j = -1;
      while (h[k].k) { if (h[k].k == p) { j = h[k].v; break; } k = (k + 1) & (unsigned)(hs - 1); }
      if (j >= 0) {                                // (there before: its entry and its subtree's, as they were)
        int je = j + 1;
        while (je < hi && g_r2.e[je].depth > pd) je++;
        while (ok && g_r2.n + (je - j) > g_r2.cap) {
          int cap = g_r2.cap * 2;
          Ret2Entry *e = SDL_realloc(g_r2.e, sizeof *e * (size_t)cap);
          if (!e) ok = false; else { g_r2.e = e; g_r2.cap = cap; }
        }
        if (ok) {
          SDL_memcpy(&g_r2.e[g_r2.n], &g_r2.e[j], sizeof(Ret2Entry) * (size_t)(je - j));
          g_r2.n += je - j;
          for (int q = j; q < je; q++) { g_r2.e[q].ref = LUA_NOREF; g_r2.e[q].path = NULL; }   // (moved)
        }
      } else ret2_rec_tree(V, -1, pd, pd == 1);    // (new: read)
      if (!g_r2.rec) ok = false;                   // (out of memory)
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
  g_r2.rec = false;
  SDL_free(h);
  (void)old;
  if (!ok) return false;                           // (the caller clears it all)
  for (int i = lo; i < hi; i++) {                  // (the gone ones)
    if (g_r2.e[i].ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, g_r2.e[i].ref);
    SDL_free(g_r2.e[i].path);
  }
  int nn = g_r2.n - base;                          // (the new span: [base, base + nn) -> [lo, lo + nn))
  Ret2Entry *tmp = SDL_malloc(sizeof(Ret2Entry) * (size_t)(nn ? nn : 1));
  if (!tmp) { for (int i = lo; i < hi; i++) { g_r2.e[i].ref = LUA_NOREF; g_r2.e[i].path = NULL; } return false; }
  SDL_memcpy(tmp, &g_r2.e[base], sizeof(Ret2Entry) * (size_t)nn);
  SDL_memmove(&g_r2.e[lo + nn], &g_r2.e[hi], sizeof(Ret2Entry) * (size_t)(base - hi));
  SDL_memcpy(&g_r2.e[lo], tmp, sizeof(Ret2Entry) * (size_t)nn);
  g_r2.n = base - (hi - lo) + nn;
  SDL_free(tmp);
  return true;
}
// w._gen moved since the list was made: the parents w._klog names patched -> false: made again (too many changes, the
// log doesn't reach back, out of memory)
static bool ret2_patch(Viewer *V, lua_Integer gen) {
  lua_State *L = V->L;
  if (gen < g_r2.gen || gen - g_r2.gen > 256) return false;
  const void *dirty[256];
  int nd = 0;
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  lua_getfield(L, -1, "_klog");
  bool ok = lua_istable(L, -1);
  for (lua_Integer g = g_r2.gen + 1; ok && g <= gen; g++) {
    lua_rawgeti(L, -1, g);
    const void *p = lua_istable(L, -1) ? lua_topointer(L, -1) : NULL;
    lua_pop(L, 1);
    if (!p) { ok = false; break; }
    bool seen = false;
    for (int k = 0; k < nd && !seen; k++) seen = dirty[k] == p;
    if (!seen) dirty[nd++] = p;
  }
  lua_pop(L, 2);
  if (!ok) return false;
  for (int k = 0; k < nd; k++) {
    int i = 0;
    while (i < g_r2.n && g_r2.e[i].ptr != dirty[k]) i++;
    if (i == g_r2.n || g_r2.e[i].nokids || g_r2.e[i].dead || g_r2.e[i].depth >= 64) continue;   // (not in the list's walk)
    lua_rawgeti(L, LUA_REGISTRYINDEX, g_r2.e[i].ref);
    bool done = ret2_patch_one(V, lua_gettop(L), i);
    lua_pop(L, 1);
    if (!done) return false;
  }
  g_r2.gen = gen;
  return true;
}

// the world's tree from its root (on the stack at `node`), one layer: from the kept list when it holds, else walked
static void ret2_walk(Viewer *V, int node, Mat cam, Col col) {
  lua_State *L = V->L;
  static int env = -1;                             // (REPLAY_RETAIN=0: walked every frame, as before: to compare)
  if (env < 0) { const char *e = SDL_getenv("REPLAY_RETAIN"); env = !(e && e[0] == '0'); g_retain2 = env; }
  node = absidx(L, node);
  if (g_r2_off) { draw_node(V, node, cam, col, 0, 0); return; }
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  lua_getfield(L, -1, "_gen"); lua_Integer gen = lua_tointeger(L, -1); lua_pop(L, 1);
  lua_getfield(L, -1, "_cgen"); lua_Integer cgen = lua_tointeger(L, -1); lua_pop(L, 1);
  const void *wp = lua_topointer(L, -1), *rp = lua_topointer(L, node);
  lua_pop(L, 1);
  Uint64 t0 = SDL_GetTicksNS();
  bool kept = g_retain2 && g_r2.ok && g_r2.cgen == cgen && g_r2.world == wp && g_r2.root == rp;
  if (kept) {
    world_call(V, "children", node, NULL);         // (the world's order kept: its ranks may have moved, _gen with them)
    lua_pop(L, 1);
    lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
    lua_getfield(L, -1, "_gen"); gen = lua_tointeger(L, -1); lua_pop(L, 2);
    if (g_r2.gen != gen && !ret2_patch(V, gen)) { kept = false; ret2_clear(L); }   // (nodes came and went: their parents' part)
  }
  if (kept) {
    ret2_draw(V, cam, col);
    g_walk2d_ms[1] += (SDL_GetTicksNS() - t0) / 1e6;
    return;
  }
  bool rec = g_retain2;
  ret2_clear(L);
  g_r2.rec = rec;
  draw_node(V, node, cam, col, 0, 0);
  if (g_r2.rec) { g_r2.ok = true; g_r2.gen = gen; g_r2.cgen = cgen; g_r2.world = wp; g_r2.root = rp; }
  g_r2.rec = false;
  g_walk2d_ms[0] += (SDL_GetTicksNS() - t0) / 1e6;
}
// host_retain2d() -> kept?, entries: whether the last frame's 2D walk had its kept list, and how many nodes it holds (tests)
static int l_host_retain2d(lua_State *L) { lua_pushboolean(L, g_r2.ok); lua_pushinteger(L, g_r2.n); return 2; }
