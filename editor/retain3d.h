// editor/retain3d.h - a camera's draw list, kept (2026-12): its subtree walked once, then drawn from C while it doesn't
// change. Part of render.h (included there, after draw3d_self).
//
// The list: the camera's subtree in walk order, a node an entry (its depth, its node (a registry ref), its components'
// state (columns.h NodeState: + 1 at every assignment to n.c), its transform3d and mesh rows, its path). An entry is
// simple when all it has is a typed transform3d, a typed mesh (nothing of its own in it: no lods, no impostor = false)
// and maybe hidden: drawn from its rows alone, no Lua read (its matrix kept by its row's version, its model looked up
// once a frame, impostor and LOD as draw3d_self's). Any other node is drawn by draw3d_self, as before; its children
// stay entries. An entry's state moved (a component assigned): read again, then. Nodes spawned or removed (w._gen
// moved): the parents whose children changed (w._klog, runtime/ecs.lua: the last 256) have their children's part of
// the list made again (ret_patch: the children still there keep their entries and subtrees, the new ones are read,
// the gone ones dropped), the rest kept. The list is made again whole when more than 256 changes came at once, a
// node's components are replaced whole (w._cgen: a load, a seek, the network), the world or the camera node is
// another, or a node hidden when it was made shows (its subtree wasn't walked).
#pragma once

typedef struct {
  int depth, ref;                                  // (ref: its node, LUA_REGISTRYINDEX)
  const void *ptr;                                 // (its node's table: which one, for ret_patch)
  NodeState *ns; Uint32 ns_ver;
  Row *tr, *mr;
  char *path;
  Uint8 simple, hidden, nokids;
  int lvl;                                         // (its level of detail as last written to n._lod; -1 none)
} RetEntry;
typedef struct RetList_ {
  RetEntry *e; int n, cap;
  bool ok, has2d;
  lua_Integer gen, cgen;
  const void *world, *camnode;
} RetList;
static RetList *g_retrec;                             // (the list being made: a full walk's)

static void ret_clear(lua_State *L, RetList *r) {
  if (!r) return;
  for (int i = 0; i < r->n; i++) { if (r->e[i].ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, r->e[i].ref); SDL_free(r->e[i].path); }
  r->n = 0; r->ok = false; r->has2d = false;
}
static void ret_free(lua_State *L, RetList *r) { if (r) { ret_clear(L, r); SDL_free(r->e); SDL_free(r); } }

static void ret_classify(lua_State *L, int node, RetEntry *e) {   // (what it is now: simple or not, its rows, hidden)
  int top = lua_gettop(L);
  e->simple = 0; e->hidden = 0; e->tr = e->mr = NULL; e->ns = NULL;
  lua_getfield(L, node, "c");
  int c = lua_gettop(L);
  if (!lua_istable(L, c)) { lua_settop(L, top); return; }
  e->ns = comps_state(L, c);
  if (e->ns) e->ns_ver = e->ns->ver;
  Uint64 cm = comp_mask_of(L, c);                  // (c: its store now)
  if ((cm & CM(CM_HIDDEN)) && fbool(L, c, "hidden")) e->hidden = 1;
  if (g_retrec && (cm & CM_2D)) g_retrec->has2d = true;
  bool ok = e->ns && (cm & CM(CM_MESH)) && !(cm & ~(CM(CM_TRANSFORM3D) | CM(CM_MESH) | CM(CM_HIDDEN)));
  if (ok && (cm & CM(CM_TRANSFORM3D))) { lua_getfield(L, c, "transform3d"); e->tr = row_of(L, -1); lua_pop(L, 1); ok = e->tr != NULL; }
  if (ok) {
    lua_getfield(L, c, "mesh");
    e->mr = row_of(L, -1);
    if (e->mr) {                                   // (nothing of its own in it: every field the row's)
      int t = lua_gettop(L);
      lua_pushnil(L);
      while (lua_next(L, t)) {
        bool own = lua_type(L, -2) != LUA_TLIGHTUSERDATA;
        lua_pop(L, 1);
        if (own) { e->mr = NULL; lua_pop(L, 1); break; }
      }
    }
    lua_pop(L, 1);
    ok = e->mr != NULL;
  }
  e->simple = ok;
  lua_settop(L, top);
}
// a full walk, making the list: an entry for the node at `node` -> its index (-1: not making one)
static int ret_record(Viewer *V, int node, int depth) {
  RetList *r = g_retrec;
  if (!r) return -1;
  lua_State *L = V->L;
  if (r->n == r->cap) {
    int cap = r->cap ? r->cap * 2 : 256;
    RetEntry *e = SDL_realloc(r->e, sizeof *e * (size_t)cap);
    if (!e) { g_retrec = NULL; r->ok = false; return -1; }   // (out of memory: no list, walked as before)
    r->e = e; r->cap = cap;
  }
  RetEntry *e = &r->e[r->n];
  SDL_zerop(e);
  e->depth = depth; e->lvl = -1;
  e->ptr = lua_topointer(L, node);
  lua_pushvalue(L, node); e->ref = luaL_ref(L, LUA_REGISTRYINDEX);
  lua_getfield(L, node, "path"); e->path = lua_tostring(L, -1) ? SDL_strdup(lua_tostring(L, -1)) : NULL; lua_pop(L, 1);
  ret_classify(L, node, e);
  return r->n++;
}
static void ret_record_hidden(int ei) {            // (hidden as it's made: its subtree not in the list)
  if (!g_retrec || ei < 0) return;
  g_retrec->e[ei].nokids = 1;
  g_retrec->has2d = true;                             // (what's under it isn't known: the 2D walk goes through it)
}

// a simple entry's mesh, from its rows: draw3d_self's mesh branch, for a typed mesh with nothing of its own
static void ret_draw_mesh(Viewer *V, G3View *G, const R3Light *Lt, RetEntry *e, const float M[16]) {
  lua_State *L = V->L;
  Row *mr = e->mr;
  const char *name = row_str(mr, MESH_NAME);
  Mesh3D *m;
  if (mr->cache_ver == mr->ver && mr->cache_u == mesh3d_epoch && mr->cache_p) {   // (its model as found last: once a frame a model)
    m = mr->cache_p;
    if (m->seen != g_fx_frame) { m = mesh3d_get(V, name); if (m) m->seen = g_fx_frame; mr->cache_p = m; }
    else g_mesh3d_loading = false;
  } else {
    m = mesh3d_get(V, name);
    mr->cache_p = m; mr->cache_ver = mr->ver; mr->cache_u = mesh3d_epoch;
    if (m) m->seen = g_fx_frame;
  }
  bool picking = pick3d.on && pick3d.cam && e->path && ((Cam3D *)pick3d.cam)->np3 < 4096;
  static const float zero3[3] = { 0, 0, 0 };
  if (!m && g_mesh3d_loading && g_ph.model) {      // (being read: its placeholder, as draw3d_self's)
    Mesh3D *pm = g_ph.model == 2 ? mesh3d_get_ex(V, g_ph.model_file, true) : mesh3d_get(V, "cube");
    if (pm) {
      float B[16], PM[16];
      if (g_ph.model == 2) SDL_memcpy(PM, M, sizeof PM);
      else { m4_trs(0, 0.5f, 0, 0, 0, 0, 1, 1, 1, B); m4_mul(M, B, PM); }
      static const float grey[4] = { 0.62f, 0.62f, 0.66f, 1 };
      G3Item *gi = g3_add(G, pm, PM, grey, NULL);
      if (gi) gi->noshadow = true;
      if (picking) pick3d_list(pick3d.cam, e->path, pm, PM, 0, zero3, zero3);
    }
  }
  if (!m) return;
  bool sel = V->selected[0] && pick3d.on && e->path;
  float dx = M[12] - g3_cam[0], dy = M[13] - g3_cam[1], dz = M[14] - g3_cam[2], dist = sqrtf(dx * dx + dy * dy + dz * dz);
  bool lod_off = row_has(mr, MESH_LOD) && row_num(mr, MESH_LOD, 1) == 0;
  if (!m->lines) {                                 // (an impostor: its own, or /config lod.impostor's)
    Row *ir = row_kid(mr, MESH_IMPOSTOR);
    bool by_lod = !ir && !lod_off && g3_lod.on && g3_lod.imp_from > 0;
    float from = ir ? (float)row_num(ir, IMP_FROM, 40) : g3_lod.imp_from;
    if (by_lod) {
      float sc = sqrtf(M[0] * M[0] + M[1] * M[1] + M[2] * M[2]);
      float ex = m->bmax[0] - m->bmin[0], ey = m->bmax[1] - m->bmin[1], ez = m->bmax[2] - m->bmin[2];
      if (sqrtf(ex * ex + ey * ey + ez * ez) / 2 * sc > from * 0.25f) by_lod = false;
    }
    if ((ir || by_lod) && dist > from) {
      int axes, views, blend, cell;
      if (ir) {
        const char *ax = row_str(ir, IMP_AXES);
        axes = ax && !strcmp(ax, "xyz") ? 3 : ax && !strcmp(ax, "xy") ? 2 : 1;
        views = (int)row_num(ir, IMP_VIEWS, 8); blend = (int)row_num(ir, IMP_BLEND, axes == 1 ? 2 : 4); cell = (int)row_num(ir, IMP_CELL, 128);
        imp_debug = row_num(ir, IMP_DEBUG, 0) != 0;
      } else {
        axes = g3_lod.imp_axes; views = g3_lod.imp_views; blend = g3_lod.imp_blend; cell = g3_lod.imp_cell;
        imp_debug = g3_lod.debug;
      }
      int pv = 4; while (pv < views && pv < 64) pv *= 2;
      int pc = cell <= 64 ? 64 : cell <= 128 ? 128 : 256;
      Impostor *im = imp_get(m, name, axes, pv, pc, -1, 0);   // (no animator: the rest pose)
      if (!im) im = imp_ready(m, name, axes);
      if (im) {
        float band = SDL_max(2.f, from * 0.05f);
        float a = SDL_clamp((dist - from) / band, 0, 1);
        imp_draw(V, G, sel ? e->path : NULL, im, M, SDL_clamp(blend, 1, 4), a, 0);
        if (a >= 1) {
          if (Lt->shadows) {
            Mesh3D *sm = mesh3d_lod(m, 3);
            static const float one[4] = { 1, 1, 1, 1 };
            G3Item *si = g3_add(G, sm ? sm : m, M, one, NULL);
            if (si) si->shadow_only = true;
          }
          if (picking) pick3d_list(pick3d.cam, e->path, m, M, 0, zero3, zero3);
          g_r3_nodes++;
          imp_debug = false;
          return;
        }
      }
      imp_debug = false;
    }
  }
  Mesh3D *base_m = m;
  int lvl = 0;
  bool simpler = false;
  if (g3_lod.on && !lod_off) {                     // (its level of detail; n._lod written when it changes)
    for (int k = 0; k < g3_lod.n; k++) if (dist > g3_lod.d[k]) lvl = k + 1;
    if (g3_lod.cull > 0 && dist > g3_lod.cull) m = NULL;
    else if (lvl > 0 && g3_lod.autos) { Mesh3D *lm = mesh3d_lod(m, lvl); if (lm && lm != m) { m = lm; simpler = true; } }
  }
  if (g3_lod.on && lvl != e->lvl) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, e->ref);
    if (lua_istable(L, -1)) { lua_pushinteger(L, lvl); lua_setfield(L, -2, "_lod"); }
    lua_pop(L, 1);
    e->lvl = lvl;
  }
  if (!m) return;
  float tint[4] = { 1, 1, 1, 1 };
  Row *cr = row_kid(mr, MESH_COLOR);
  for (int k = 0; cr && k < 4; k++) tint[k] = (Uint8)row_num(cr, k, row_num(cr, 4 + k, 255)) / 255.f;
  bool wire = row_num(mr, MESH_WIRE, 0) != 0;
  const Tex3D *tx = NULL;
  static Tex3D over;
  Tex *it = NULL;
  const char *tex = row_str(mr, MESH_TEXTURE);
  if (tex) {
    it = tex_get(V, tex);
    if (it && it->loading && !it->tex && g_ph.texture) {
      Tex *ph = g_ph.texture == 2 ? (g_tex_sync = true, tex_get(V, g_ph.texture_file)) : NULL;
      g_tex_sync = false;
      if (ph && tex_pixels(ph)) { it = ph; over = (Tex3D){ ph->w, ph->h, ph->px }; tx = &over; }
      else if (g_ph.texture == 1) { static Tex chk; SDL_strlcpy(chk.file, "placeholder:checker", sizeof chk.file); chk.w = chk.h = 64;
                                    over = (Tex3D){ 64, 64, (unsigned char *)ph_checker_px() }; tx = &over; it = &chk; }
      else it = NULL;
    } else if (it && tex_pixels(it)) { over = (Tex3D){ it->w, it->h, it->px }; tx = &over; } else it = NULL;
  }
  if (g3_lod.on && g3_lod.debug && simpler) {
    static const float LC[5][3] = { { 1, 1, 1 }, { 0.35f, 1, 0.35f }, { 1, 0.9f, 0.2f }, { 1, 0.5f, 0.15f }, { 1, 0.25f, 0.25f } };
    for (int k = 0; k < 3; k++) tint[k] *= LC[SDL_min(lvl, 4)][k];
    if (gpu3d) tint[3] += 2;
  }
  G3Item *gi = g3_add(G, m, M, tint, it && gpu3d ? g3_file_texture(it->file, tx) : NULL);
  if (gi && g3_lod.on && g3_lod.shadow > 0 && g3_lod.autos && (m->gpu_mats ? gpu3d && G3.skin_pipe : !m->posed) && base_m) {
    Mesh3D *sm = mesh3d_lod(base_m, lvl + g3_lod.shadow);
    if (sm != m) gi->shadow_m = sm;
  }
  if (gi && sel) gi->outline = sel_covers(V, e->path);
  if (picking) pick3d_list(pick3d.cam, e->path, m, M, 0, zero3, zero3);
  if (gi && tx) { gi->cpu_tex = *tx; gi->has_cpu_tex = true; }
  if (gi) gi->wire = wire;
  g_r3_nodes++;
}

// a frame from the list: simple entries from C, the others by draw3d_self (their children: entries of their own)
static void ret_draw(Viewer *V, RetList *r, R3Target *T, G3View *G, const float vp[16], const R3Light *Lt) {
  lua_State *L = V->L;
  static float stack[36][16];                      // (each depth's place: the parent of the next)
  m4_identity(stack[0]);
  int skip = -1;
  g_3d_has2d = r->has2d;
  for (int i = 0; i < r->n; i++) {
    RetEntry *e = &r->e[i];
    if (skip >= 0) { if (e->depth > skip) continue; skip = -1; }
    if (e->depth > 33) continue;
    const float *P = stack[e->depth];
    float *M = stack[e->depth + 1];
    if (e->ns && e->ns->ver != e->ns_ver) {        // (a component assigned: what it is, read again)
      bool was_hidden = e->hidden;
      lua_rawgeti(L, LUA_REGISTRYINDEX, e->ref);
      ret_classify(L, lua_gettop(L), e);
      lua_pop(L, 1);
      if (was_hidden && !e->hidden && e->nokids) r->ok = false;   // (it shows: its subtree wasn't walked: made again next frame)
    }
    if (e->simple) {
      if (e->hidden) { skip = e->depth; continue; }
      if (e->tr) {
        Row *xr = e->tr;
        if (xr->cache_ver != xr->ver) {
          float v[10];
          static const float DEF[7] = { 0, 0, 0, 0, 0, 0, 1 };
          for (int k = 0; k < 7; k++) v[k] = (float)row_num(xr, k, DEF[k]);
          for (int k = 7; k < 10; k++) v[k] = (float)row_num(xr, k, v[6]);
          m4_trs(v[0], v[1], v[2], v[3], v[4], v[5], v[7], v[8], v[9], xr->cache);
          xr->cache_ver = xr->ver;
        }
        m4_mul(P, xr->cache, M);
        if (V->selected[0] && pick3d.on && pick3d.cam && !V->standalone && e->path) {   // (the selection: the gizmo goes there)
          if (!strcmp(e->path, V->selected)) tg_note_3d(e->path, M, P, (int)((Cam3D *)pick3d.cam - cams3d));
          if (is_selected(V, e->path)) tg_note_sel3(M);
        }
      } else SDL_memcpy(M, P, sizeof(float) * 16);
      g_cm = CM(CM_TRANSFORM3D) | CM(CM_MESH);
      ret_draw_mesh(V, G, Lt, e, M);
    } else {
      lua_rawgeti(L, LUA_REGISTRYINDEX, e->ref);
      bool shown = draw3d_self(V, T, G, lua_gettop(L), P, M, vp, Lt);
      lua_pop(L, 1);
      if (!shown) { skip = e->depth; continue; }
      if (e->nokids) r->ok = false;                // (hidden when the list was made, shown now: made again next frame)
    }
  }
}

// --- the list patched: nodes spawned or removed (w._klog's parents), the rest kept ---
static bool ret_reserve(RetList *r, int extra) {
  if (r->n + extra <= r->cap) return true;
  int cap = r->cap ? r->cap : 256;
  while (cap < r->n + extra) cap *= 2;
  RetEntry *e = SDL_realloc(r->e, sizeof *e * (size_t)cap);
  if (!e) return false;
  r->e = e; r->cap = cap;
  return true;
}
static void ret_rec_tree(Viewer *V, int node, int depth) {   // (a new node and what's under it: entries, into g_retrec)
  lua_State *L = V->L;
  if (depth > 32 || !g_retrec || !lua_checkstack(L, 4)) return;
  node = absidx(L, node);
  if (ret_record(V, node, depth) < 0) return;
  lua_getfield(L, node, "_kids");
  if (lua_istable(L, -1)) {
    int kids = lua_gettop(L), n = (int)objlen(L, kids);
    for (int i = 1; i <= n; i++) { lua_rawgeti(L, kids, i); ret_rec_tree(V, -1, depth + 1); lua_pop(L, 1); }
  }
  lua_pop(L, 1);
}
typedef struct { const void *k; int v; } RetHash;
// the children of the node at stack `pnode` (its entry pi; -1: the camera, the whole list) made again: depth pd
static bool ret_patch_one(Viewer *V, RetList *r, int pnode, int pi, int pd) {
  lua_State *L = V->L;
  int lo = pi + 1, hi = lo;                        // (its old children and their subtrees: [lo, hi))
  while (hi < r->n && r->e[hi].depth >= pd) hi++;
  int nk = 0;
  for (int i = lo; i < hi; i++) nk += r->e[i].depth == pd;
  int hs = 16;
  while (hs < nk * 2) hs *= 2;
  RetHash *h = SDL_calloc((size_t)hs, sizeof *h);
  if (!h) return false;
  for (int i = lo; i < hi; i++) if (r->e[i].depth == pd) {
    unsigned k = (unsigned)(((uintptr_t)r->e[i].ptr >> 4) * 2654435761u) & (unsigned)(hs - 1);
    while (h[k].k) k = (k + 1) & (unsigned)(hs - 1);
    h[k].k = r->e[i].ptr; h[k].v = i;
  }
  RetList tmp = { 0 };
  RetList *save = g_retrec;
  g_retrec = &tmp;
  bool ok = true;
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
        while (je < hi && r->e[je].depth > pd) je++;
        if (!ret_reserve(&tmp, je - j)) ok = false;
        else {
          SDL_memcpy(&tmp.e[tmp.n], &r->e[j], sizeof(RetEntry) * (size_t)(je - j));
          tmp.n += je - j;
          for (int q = j; q < je; q++) { r->e[q].ref = LUA_NOREF; r->e[q].path = NULL; }   // (moved)
        }
      } else ret_rec_tree(V, -1, pd);              // (new: read)
      if (!g_retrec) ok = false;                   // (out of memory)
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
  g_retrec = save;
  SDL_free(h);
  for (int i = lo; i < hi; i++) {                  // (the gone ones; or all of it, failing: the list is made again)
    if (r->e[i].ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, r->e[i].ref);
    SDL_free(r->e[i].path);
    r->e[i].ref = LUA_NOREF; r->e[i].path = NULL;
  }
  if (ok && !ret_reserve(r, tmp.n - (hi - lo))) ok = false;
  if (!ok) {                                       // (the moved ones are tmp's now: freed with it; r: emptied, not ok)
    ret_clear(L, &tmp); SDL_free(tmp.e);
    SDL_memmove(&r->e[lo], &r->e[hi], sizeof(RetEntry) * (size_t)(r->n - hi));
    r->n -= hi - lo;
    return false;
  }
  SDL_memmove(&r->e[lo + tmp.n], &r->e[hi], sizeof(RetEntry) * (size_t)(r->n - hi));
  if (tmp.n) SDL_memcpy(&r->e[lo], tmp.e, sizeof(RetEntry) * (size_t)tmp.n);
  r->n += tmp.n - (hi - lo);
  if (tmp.has2d) r->has2d = true;
  SDL_free(tmp.e);
  return true;
}
// w._gen moved since the list was made: the parents w._klog names patched -> false: made again whole (too many, or
// the log doesn't reach back)
static bool ret_patch(Viewer *V, RetList *r, int camnode, lua_Integer gen) {
  lua_State *L = V->L;
  if (gen < r->gen || gen - r->gen > 256) return false;
  camnode = absidx(L, camnode);
  const void *dirty[256];
  int nd = 0;
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  lua_getfield(L, -1, "_klog");
  bool ok = lua_istable(L, -1);
  for (lua_Integer g = r->gen + 1; ok && g <= gen; g++) {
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
    if (dirty[k] == r->camnode) { if (!ret_patch_one(V, r, camnode, -1, 0)) return false; continue; }
    int i = 0;
    while (i < r->n && r->e[i].ptr != dirty[k]) i++;
    if (i == r->n || r->e[i].nokids || r->e[i].depth >= 32) continue;   // (not under this camera, or not walked)
    lua_rawgeti(L, LUA_REGISTRYINDEX, r->e[i].ref);
    bool done = ret_patch_one(V, r, lua_gettop(L), i, r->e[i].depth + 1);
    lua_pop(L, 1);
    if (!done) return false;
  }
  r->gen = gen;
  return true;
}
