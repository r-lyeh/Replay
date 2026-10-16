// editor/columns.h - typed components kept in C (2026-12): a component with a schema lives in a C row, not a Lua
// table, and Lua reaches it through a proxy. transform3d, mesh (its color, its impostor: rows inside it).
// Part of replay.c: included once, in order, from there (one compilation unit).
//
// A schema's fields: numbers, strings, booleans, and rows (another schema: mesh.impostor, mesh.color). A field is a
// name (t.x) or a place in the list (t[1]: mesh's model, color's red). No free-form tables: a value a field can't
// hold, and a key the schema doesn't know, is kept in the proxy itself as it is (rawset: not followed by C).
// The proxy is a Lua table with no fields of its own and a shared metatable: t.x reads the row (__index), t.x = 3
// writes it (__newindex: the row's version moves on, its parent's too: who reads it knows it changed), pairs(t) lists
// what's set (__pairs), #t its list's length (__len): a field never set, or set to nil, isn't there: the same as the
// table it was. type(t) is still "table", so the code that walks components (serialize, copy, the snapshots) sees what
// it saw. A row inside one (t.impostor = { ... }) is made a proxy as it comes in; its proxy kept by its parent's.
// Collected with its proxy (__gc). C reads a row straight: row_of(L, idx) -> the row, or NULL (a plain table).
// Rows sit in blocks of 1024 that never move: a pointer to one stays good while its proxy lives.
// Lua: host_row(name, table) -> a proxy with the table's fields (or the table itself: no schema), host_row_is(v).
#pragma once

#define ROW_MAXF 12
enum { RF_NUM, RF_STR, RF_BOOL, RF_ROW };
typedef struct { const char *name; int idx; int type; int child; } RowField;   // (name, or idx > 0: t[idx]; child: a RF_ROW's schema)
typedef struct { const char *name; int nf; RowField f[ROW_MAXF]; } RowSchema;
enum { ROW_TRANSFORM3D, ROW_MESH, ROW_IMPOSTOR, ROW_RGBA, ROW_TRANSFORM, ROW_COLOR, ROW_RECT, ROW_CIRCLE, ROW_IMAGE, ROW_SRC4 };
static const RowSchema ROW_SCHEMAS[] = {
  { "transform3d", 10, { { "x" }, { "y" }, { "z" }, { "rx" }, { "ry" }, { "rz" }, { "s" }, { "sx" }, { "sy" }, { "sz" } } },
  { "mesh", 6, { { NULL, 1, RF_STR }, { "color", 0, RF_ROW, ROW_RGBA }, { "texture", 0, RF_STR }, { "wire", 0, RF_BOOL },
                 { "lod", 0, RF_BOOL }, { "impostor", 0, RF_ROW, ROW_IMPOSTOR } } },
  { "impostor", 7, { { "from" }, { "axes", 0, RF_STR }, { "views" }, { "blend" }, { "cell" }, { "frames" }, { "debug", 0, RF_BOOL } } },
  { "rgba", 8, { { NULL, 1 }, { NULL, 2 }, { NULL, 3 }, { NULL, 4 }, { "r" }, { "g" }, { "b" }, { "a" } } },   // ({ 255, 0, 0 } or { r = 255 }: the list first)
  // 2D (render.h draw_node): a node's place, its colour (as rgba), a rectangle, a circle
  { "transform", 8, { { "x" }, { "y" }, { "r" }, { "s" }, { "sx" }, { "sy" }, { "shear" }, { "shear_y" } } },
  { "color", 8, { { NULL, 1 }, { NULL, 2 }, { NULL, 3 }, { NULL, 4 }, { "r" }, { "g" }, { "b" }, { "a" } } },
  { "rect", 3, { { "w" }, { "h" }, { "fill", 0, RF_BOOL } } },
  { "circle", 3, { { "r" }, { "n" }, { "fill", 0, RF_BOOL } } },
  // a picture (render.h draw_image): { "ship.png", w, h, src = { x, y, w, h }, color, smooth, ax, ay, at, frame, outlines }
  { "image", 12, { { NULL, 1, RF_STR }, { "frame", 0, RF_STR }, { "w" }, { "h" }, { "src", 0, RF_ROW, ROW_SRC4 }, { "at", 0, RF_STR },
                   { "ax" }, { "ay" }, { "color", 0, RF_ROW, ROW_RGBA }, { "smooth", 0, RF_BOOL },
                   { "outline1", 0, RF_ROW, ROW_RGBA }, { "outline2", 0, RF_ROW, ROW_RGBA } } },
  { "src4", 8, { { NULL, 1 }, { NULL, 2 }, { NULL, 3 }, { NULL, 4 }, { "x" }, { "y" }, { "w" }, { "h" } } },   // ({ x, y, w, h } or by name)
};
enum { IMG_FILE, IMG_FRAME, IMG_W, IMG_H, IMG_SRC, IMG_AT, IMG_AX, IMG_AY, IMG_COLOR, IMG_SMOOTH, IMG_OUTLINE1, IMG_OUTLINE2 };
enum { TR2_X, TR2_Y, TR2_R, TR2_S, TR2_SX, TR2_SY, TR2_SHEAR, TR2_SHEAR_Y };
enum { RECT_W, RECT_H, RECT_FILL };
enum { CIRC_R, CIRC_N, CIRC_FILL };
enum { MESH_NAME, MESH_COLOR, MESH_TEXTURE, MESH_WIRE, MESH_LOD, MESH_IMPOSTOR };
enum { IMP_FROM, IMP_AXES, IMP_VIEWS, IMP_BLEND, IMP_CELL, IMP_FRAMES, IMP_DEBUG };
#define ROW_NSCHEMAS ((int)SDL_arraysize(ROW_SCHEMAS))
static const char *ROW_TOP[] = { "transform3d", "mesh", "transform", "color", "rect", "circle", "image" };   // (the components that are rows; impostor, rgba: inside them)

typedef struct Row_ {
  Uint16 schema; Uint16 live;
  Uint32 set;                                      // (which fields are set: a bit each)
  Uint32 ints;                                     // (which numbers were Lua integers: given back as integers, 3 not 3.0)
  Uint32 ver;                                      // (+1 a write: its own or a row's inside it)
  struct Row_ *parent;                             // (the row it's inside: its version moves too)
  union { double n; char *s; struct Row_ *r; } v[ROW_MAXF];   // (numbers as doubles: what Lua had, exactly; booleans 0 / 1)
  Uint32 cache_ver;                                // (the renderer's: what it worked out from this version)
  float cache[16];
  void *cache_p; unsigned cache_u;
  struct Row_ *next_free;
  void *owner;                                     // (a node's typed component: its NodeState, for the change log; NULL none)
  Uint8 raw;                                       // (something kept raw in its proxy, ever: C reads it through Lua then)
} Row;
#define ROW_BLOCK 1024
static Row **row_blocks;
static int row_nblocks;
static Row *row_free;
static int row_live;
static char ROW_KEY, ROW_KIDS;                     // (the proxy's own keys: its row; the proxies of the rows inside it)

static Row *row_alloc(int schema) {
  if (!row_free) {
    Row *b = SDL_calloc(ROW_BLOCK, sizeof(Row));
    Row **bl = b ? SDL_realloc(row_blocks, sizeof(Row *) * (size_t)(row_nblocks + 1)) : NULL;
    if (!bl) { SDL_free(b); return NULL; }
    row_blocks = bl; row_blocks[row_nblocks++] = b;
    for (int i = ROW_BLOCK - 1; i >= 0; i--) { b[i].next_free = row_free; row_free = &b[i]; }
  }
  Row *r = row_free;
  row_free = r->next_free;
  SDL_zerop(r);
  r->schema = (Uint16)schema; r->live = 1; r->ver = 1;
  row_live++;
  return r;
}
static void row_unset(Row *r, int f) {             // (a field emptied: its string freed, a row inside it let go)
  const RowField *F = &ROW_SCHEMAS[r->schema].f[f];
  if (F->type == RF_STR && (r->set & (1u << f))) SDL_free(r->v[f].s);
  if (F->type == RF_ROW && (r->set & (1u << f)) && r->v[f].r) r->v[f].r->parent = NULL;
  r->v[f].n = 0;
  r->set &= ~(1u << f); r->ints &= ~(1u << f);
}
static void row_release(Row *r) {
  for (int f = 0; f < ROW_SCHEMAS[r->schema].nf; f++) row_unset(r, f);
  r->live = 0; r->next_free = row_free; row_free = r; row_live--;
}
static void ns_dirty(void *ns);
static void row_touch(Row *r) {                    // (it and the rows it's inside; the node it's in: changed)
  for (int d = 0; r && d < 8; d++, r = r->parent) { r->ver++; if (!r->parent && r->owner) ns_dirty(r->owner); }
}

static int row_field_key(const RowSchema *s, lua_State *L, int k) {   // (the field a Lua key names; -1: none)
  if (lua_type(L, k) == LUA_TSTRING) {
    size_t n; const char *ks = lua_tolstring(L, k, &n);
    for (int i = 0; i < s->nf; i++) if (s->f[i].name && s->f[i].name[0] == ks[0] && SDL_strlen(s->f[i].name) == n && !memcmp(s->f[i].name, ks, n)) return i;
  } else if (lua_isinteger(L, k)) {
    lua_Integer ix = lua_tointeger(L, k);
    for (int i = 0; i < s->nf; i++) if (!s->f[i].name && s->f[i].idx == ix) return i;
  }
  return -1;
}
static void row_push_key(lua_State *L, const RowField *F) { if (F->name) lua_pushstring(L, F->name); else lua_pushinteger(L, F->idx); }
static Row *row_of(lua_State *L, int idx) {        // (a proxy's row; NULL: not one)
  if (lua_type(L, idx) != LUA_TTABLE) return NULL;
  lua_rawgetp(L, idx, &ROW_KEY);
  Row *r = lua_touserdata(L, -1);
  lua_pop(L, 1);
  return r;
}
static void row_push_value(lua_State *L, int proxy, Row *r, int f) {   // (field f's value; a row inside: its proxy)
  const RowField *F = &ROW_SCHEMAS[r->schema].f[f];
  if (!(r->set & (1u << f))) { lua_pushnil(L); return; }
  switch (F->type) {
  case RF_NUM: if (r->ints & (1u << f)) lua_pushinteger(L, (lua_Integer)r->v[f].n); else lua_pushnumber(L, r->v[f].n); break;
  case RF_STR: lua_pushstring(L, r->v[f].s); break;
  case RF_BOOL: lua_pushboolean(L, r->v[f].n != 0); break;
  case RF_ROW:
    lua_rawgetp(L, proxy, &ROW_KIDS);
    if (lua_istable(L, -1)) { row_push_key(L, F); lua_rawget(L, -2); lua_remove(L, -2); } else { lua_pop(L, 1); lua_pushnil(L); }
    break;
  }
}
static int row_make(lua_State *L, int sc, int from);
// field f's row (one of numbers, strings, booleans: no rows inside it) filled again from the plain table at v, when
// every key of it is a field it holds -> true (a frame's `img.src = { ... }`, `color = { ... }`: no row made a write)
static int row_field_key(const RowSchema *s, lua_State *L, int k);
static bool row_refill(lua_State *L, Row *r, int f, int v) {
  Row *c = (r->set & (1u << f)) ? r->v[f].r : NULL;
  if (!c || c->raw) return false;
  const RowSchema *S = &ROW_SCHEMAS[c->schema];
  for (int i = 0; i < S->nf; i++) if (S->f[i].type == RF_ROW) return false;
  v = lua_absindex(L, v);
  lua_pushnil(L);                                  // (every key a field, every value one it holds)
  while (lua_next(L, v)) {
    int k = row_field_key(S, L, -2), t = lua_type(L, -1);
    int ft = k >= 0 ? S->f[k].type : -1;
    bool fits = (ft == RF_NUM && t == LUA_TNUMBER) || (ft == RF_STR && t == LUA_TSTRING) || (ft == RF_BOOL && t == LUA_TBOOLEAN);
    lua_pop(L, 1);
    if (!fits) { lua_pop(L, 1); return false; }
  }
  for (int i = 0; i < S->nf; i++) if (c->set & (1u << i)) { if (S->f[i].type == RF_STR) SDL_free(c->v[i].s); }
  c->set = 0; c->ints = 0;
  lua_pushnil(L);
  while (lua_next(L, v)) {
    int k = row_field_key(S, L, -2);
    switch (S->f[k].type) {
    case RF_NUM: c->v[k].n = lua_tonumber(L, -1); if (lua_isinteger(L, -1)) c->ints |= 1u << k; break;
    case RF_STR: c->v[k].s = SDL_strdup(lua_tostring(L, -1)); if (!c->v[k].s) { lua_pop(L, 2); return true; } break;
    case RF_BOOL: c->v[k].n = lua_toboolean(L, -1); break;
    }
    c->set |= 1u << k;
    lua_pop(L, 1);
  }
  c->ver++;
  return true;
}
// value at v into field f of the row of the proxy at p -> true (else it's not a value the field holds)
static bool row_put(lua_State *L, int p, Row *r, int f, int v) {
  const RowField *F = &ROW_SCHEMAS[r->schema].f[f];
  int t = lua_type(L, v);
  if (t == LUA_TNIL) { row_unset(r, f); if (F->type == RF_ROW) { lua_rawgetp(L, p, &ROW_KIDS); if (lua_istable(L, -1)) { row_push_key(L, F); lua_pushnil(L); lua_rawset(L, -3); } lua_pop(L, 1); } return true; }
  switch (F->type) {
  case RF_NUM:
    if (t != LUA_TNUMBER) return false;
    row_unset(r, f);
    r->v[f].n = lua_tonumber(L, v); r->set |= 1u << f;
    if (lua_isinteger(L, v)) r->ints |= 1u << f;
    return true;
  case RF_STR:
    if (t != LUA_TSTRING) return false;
    { char *s = SDL_strdup(lua_tostring(L, v)); if (!s) return false; row_unset(r, f); r->v[f].s = s; r->set |= 1u << f; }
    return true;
  case RF_BOOL:
    if (t != LUA_TBOOLEAN) return false;
    row_unset(r, f);
    r->v[f].n = lua_toboolean(L, v); r->set |= 1u << f;
    return true;
  case RF_ROW: {
    if (t != LUA_TTABLE) return false;
    Row *c = row_of(L, v);
    if (c) {                                       // (a proxy of its kind, nobody's yet: taken as it is)
      if (c->schema != F->child || c->parent) return false;
      lua_pushvalue(L, v);
    } else {                                       // (a plain table: made one; one with a metatable: kept as it is)
      if (lua_getmetatable(L, v)) { lua_pop(L, 1); return false; }
      if (row_refill(L, r, f, v)) return true;     // (the row there already, filled again: no new one a write)
      if (!row_make(L, F->child, v)) return false;
      c = row_of(L, -1);
    }
    int cp = lua_gettop(L);
    row_unset(r, f);
    lua_rawgetp(L, p, &ROW_KIDS);                  // (its proxy kept by ours)
    if (!lua_istable(L, -1)) { lua_pop(L, 1); lua_newtable(L); lua_pushvalue(L, -1); lua_rawsetp(L, p, &ROW_KIDS); }
    row_push_key(L, F); lua_pushvalue(L, cp); lua_rawset(L, -3);
    lua_settop(L, cp - 1);
    r->v[f].r = c; c->parent = r; r->set |= 1u << f;
    return true;
  }
  }
  return false;
}
static int row_index(lua_State *L) {               // (t, k): a field of its row
  Row *r = row_of(L, 1);
  int f = r ? row_field_key(&ROW_SCHEMAS[r->schema], L, 2) : -1;
  if (f >= 0) row_push_value(L, 1, r, f); else lua_pushnil(L);
  return 1;
}
static int row_newindex(lua_State *L) {            // (t, k, v): into its row; else kept in t as it is
  Row *r = row_of(L, 1);
  int f = r ? row_field_key(&ROW_SCHEMAS[r->schema], L, 2) : -1;
  if (f >= 0) {
    bool ok = row_put(L, 1, r, f, 3);
    if (!ok) { lua_pushnil(L); row_put(L, 1, r, f, lua_gettop(L)); lua_pop(L, 1); }   // (not a value it holds: the field emptied, the value kept raw)
    row_touch(r);
    if (ok) return 0;
  }
  lua_settop(L, 3);
  if (r && !lua_isnil(L, 3)) r->raw = 1;
  lua_rawset(L, 1);
  return 0;
}
static int row_next(lua_State *L) {                // (t, k) -> the next set field (the list's first), then its own keys
  Row *r = row_of(L, 1);
  const RowSchema *s = r ? &ROW_SCHEMAS[r->schema] : NULL;
  int from = 0;
  bool raw = false;
  if (!lua_isnil(L, 2)) {
    int f = s ? row_field_key(s, L, 2) : -1;
    if (f >= 0 && (r->set & (1u << f))) from = f + 1; else raw = true;
  }
  if (!raw && s) {
    for (int f = from; f < s->nf; f++)
      if (r->set & (1u << f)) { row_push_key(L, &s->f[f]); row_push_value(L, 1, r, f); return 2; }
    lua_pushnil(L); lua_replace(L, 2);             // (the fields done: the raw keys from the start)
  }
  lua_settop(L, 2);
  for (;;) {
    if (!lua_next(L, 1)) return 0;
    if (lua_type(L, -2) == LUA_TLIGHTUSERDATA) { lua_pop(L, 1); continue; }   // (its row, its rows' proxies: not fields)
    return 2;
  }
}
static int row_pairs(lua_State *L) { lua_pushcfunction(L, row_next); lua_pushvalue(L, 1); lua_pushnil(L); return 3; }
static int row_gc(lua_State *L) {
  Row *r = row_of(L, 1);
  if (r && r->live) row_release(r);
  return 0;
}
static int row_len(lua_State *L) {                 // (the list: 1, 2... set in a row; else the raw table's)
  Row *r = row_of(L, 1);
  lua_Integer n = 0;
  if (r) for (;;) {
    int f = -1;
    for (int i = 0; i < ROW_SCHEMAS[r->schema].nf; i++) if (!ROW_SCHEMAS[r->schema].f[i].name && ROW_SCHEMAS[r->schema].f[i].idx == n + 1) f = i;
    if (f < 0 || !(r->set & (1u << f))) break;
    n++;
  }
  if (!n) n = (lua_Integer)lua_rawlen(L, 1);
  lua_pushinteger(L, n);
  return 1;
}
static int row_tostring(lua_State *L) {
  Row *r = row_of(L, 1);
  lua_pushfstring(L, "%s row: %p", r ? ROW_SCHEMAS[r->schema].name : "?", lua_topointer(L, 1));
  return 1;
}
static int row_mt_ref = LUA_NOREF;
static void row_push_mt(lua_State *L) {
  if (row_mt_ref == LUA_NOREF) {
    lua_newtable(L);
    lua_pushcfunction(L, row_index); lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, row_newindex); lua_setfield(L, -2, "__newindex");
    lua_pushcfunction(L, row_pairs); lua_setfield(L, -2, "__pairs");
    lua_pushcfunction(L, row_gc); lua_setfield(L, -2, "__gc");
    lua_pushcfunction(L, row_len); lua_setfield(L, -2, "__len");
    lua_pushcfunction(L, row_tostring); lua_setfield(L, -2, "__tostring");
    lua_pushstring(L, "row"); lua_setfield(L, -2, "__name");
    row_mt_ref = luaL_ref(L, LUA_REGISTRYINDEX);
  }
  lua_rawgeti(L, LUA_REGISTRYINDEX, row_mt_ref);
}
// a proxy of schema sc with the fields of the plain table at `from` -> 1 (pushed) | 0 (nothing pushed)
static int row_make(lua_State *L, int sc, int from) {
  from = lua_absindex(L, from);
  Row *r = row_alloc(sc);
  if (!r) return 0;
  lua_newtable(L);
  int p = lua_gettop(L);
  lua_pushlightuserdata(L, r); lua_rawsetp(L, p, &ROW_KEY);
  row_push_mt(L);                                  // (set now, its fields after: a row's own __gc frees it if this fails)
  lua_setmetatable(L, p);
  lua_pushnil(L);
  while (lua_next(L, from)) {                      // (the table's fields: the schema's into the row, the rest kept as they are)
    int f = row_field_key(&ROW_SCHEMAS[sc], L, -2);
    if (f < 0 || !row_put(L, p, r, f, lua_gettop(L))) { r->raw = 1; lua_pushvalue(L, -2); lua_insert(L, -2); lua_rawset(L, p); continue; }
    lua_pop(L, 1);
  }
  return 1;
}
// host_row(name, t) -> a proxy holding t's fields | t (no schema for it, or t isn't a plain table)
static int l_host_row(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  int sc = -1;
  for (int i = 0; i < (int)SDL_arraysize(ROW_TOP); i++) if (!strcmp(ROW_TOP[i], name)) for (int k = 0; k < ROW_NSCHEMAS; k++) if (!strcmp(ROW_SCHEMAS[k].name, name)) sc = k;
  if (sc < 0 || lua_type(L, 2) != LUA_TTABLE || row_of(L, 2) || lua_getmetatable(L, 2)) { lua_settop(L, 2); return 1; }
  lua_settop(L, 2);
  if (!row_make(L, sc, 2)) return 1;
  return 1;
}
static int l_host_row_is(lua_State *L) { lua_pushboolean(L, row_of(L, 1) != NULL); return 1; }
// host_row_text(t) -> what ecs.lua's serialize writes for a typed component (the same text, in C: the timeline's
// snapshot of thousands of moving rows) | nil: not one, or something of its own kept raw in it or in a row inside it
typedef struct { char *b; size_t n, cap; bool bad; } RowText;
static void rt_put(RowText *t, const char *s, size_t n) {
  if (t->bad) return;
  if (t->n + n + 1 > t->cap) {
    size_t cap = t->cap ? t->cap * 2 : 256;
    while (cap < t->n + n + 1) cap *= 2;
    char *b = SDL_realloc(t->b, cap);
    if (!b) { t->bad = true; return; }
    t->b = b; t->cap = cap;
  }
  SDL_memcpy(t->b + t->n, s, n); t->n += n; t->b[t->n] = 0;
}
static void rt_str(RowText *t, const char *s) { rt_put(t, s, SDL_strlen(s)); }
static void rt_num(RowText *t, double n) {         // (ecs.lua fmt_number)
  char b[40];
  if (n != n) SDL_strlcpy(b, "0/0", sizeof b);
  else if (isinf(n)) SDL_strlcpy(b, n > 0 ? "1/0" : "-1/0", sizeof b);
  else if (n == floor(n) && fabs(n) < 9007199254740992.0) SDL_snprintf(b, sizeof b, "%lld", (long long)n);
  else { snprintf(b, sizeof b, "%.15g", n); if (strtod(b, NULL) != n) snprintf(b, sizeof b, "%.17g", n); }
  rt_str(t, b);
}
static void rt_quoted(RowText *t, const char *s) {  // (Lua's %q, then "\" newline as "\n": ecs.lua's serialize)
  rt_put(t, "\"", 1);
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { char e[2] = { '\\', (char)c }; rt_put(t, e, 2); }
    else if (c == '\n') rt_put(t, "\\n", 2);
    else if (iscntrl(c)) { char e[10]; SDL_snprintf(e, sizeof e, isdigit((unsigned char)s[1]) ? "\\%03d" : "\\%d", (int)c); rt_str(t, e); }
    else rt_put(t, (const char *)&c, 1);
  }
  rt_put(t, "\"", 1);
}
static bool rt_row(lua_State *L, int proxy, Row *r, RowText *t, int depth) {
  if (depth > 8 || !lua_checkstack(L, 4)) return false;
  proxy = lua_absindex(L, proxy);
  lua_pushnil(L);                                  // (something raw in it: not followed, save writes it: no)
  while (lua_next(L, proxy)) { if (lua_type(L, -2) != LUA_TLIGHTUSERDATA) { lua_pop(L, 2); return false; } lua_pop(L, 1); }
  const RowSchema *S = &ROW_SCHEMAS[r->schema];
  int n = 0;                                       // (the list: 1, 2... set: row_len)
  for (;;) {
    int f = -1;
    for (int i = 0; i < S->nf; i++) if (!S->f[i].name && S->f[i].idx == n + 1) f = i;
    if (f < 0 || !(r->set & (1u << f))) break;
    n++;
  }
  int order[ROW_MAXF], k = 0;                      // (the array part, 1..n; then the keys: numbers first, then names, sorted)
  for (int i = 1; i <= n; i++) for (int f = 0; f < S->nf; f++) if (!S->f[f].name && S->f[f].idx == i) order[k++] = f;
  int ks = k;
  for (int f = 0; f < S->nf; f++) if ((r->set & (1u << f)) && !S->f[f].name && S->f[f].idx > n) order[k++] = f;
  for (int a = ks; a < k; a++) for (int b = a + 1; b < k; b++) if (S->f[order[b]].idx < S->f[order[a]].idx) { int x = order[a]; order[a] = order[b]; order[b] = x; }
  int kn = k;
  for (int f = 0; f < S->nf; f++) if ((r->set & (1u << f)) && S->f[f].name) order[k++] = f;
  for (int a = kn; a < k; a++) for (int b = a + 1; b < k; b++) if (strcmp(S->f[order[b]].name, S->f[order[a]].name) < 0) { int x = order[a]; order[a] = order[b]; order[b] = x; }
  if (!k) { rt_put(t, "{}", 2); return true; }
  rt_put(t, "{ ", 2);
  for (int j = 0; j < k; j++) {
    int f = order[j];
    const RowField *F = &S->f[f];
    if (j) rt_put(t, ", ", 2);
    if (j >= ks) {
      if (F->name) rt_str(t, F->name); else { rt_put(t, "[", 1); rt_num(t, F->idx); rt_put(t, "]", 1); }
      rt_put(t, " = ", 3);
    }
    switch (F->type) {
    case RF_NUM: if ((r->ints & (1u << f)) && fabs(r->v[f].n) >= 9007199254740992.0) { char b[32]; SDL_snprintf(b, sizeof b, "%lld", (long long)r->v[f].n); rt_str(t, b); } else rt_num(t, r->v[f].n); break;
    case RF_STR: rt_quoted(t, r->v[f].s ? r->v[f].s : ""); break;
    case RF_BOOL: rt_str(t, r->v[f].n != 0 ? "true" : "false"); break;
    case RF_ROW: {
      lua_rawgetp(L, proxy, &ROW_KIDS);
      if (!lua_istable(L, -1)) { lua_pop(L, 1); return false; }
      row_push_key(L, F); lua_rawget(L, -2);
      Row *kr = row_of(L, -1);
      bool ok = kr && kr == r->v[f].r && rt_row(L, -1, kr, t, depth + 1);
      lua_pop(L, 2);
      if (!ok) return false;
      break;
    }
    }
  }
  rt_put(t, " }", 2);
  return !t->bad;
}
static int l_host_row_text(lua_State *L) {
  Row *r = row_of(L, 1);
  if (!r) return 0;
  RowText t = { 0 };
  bool ok = rt_row(L, 1, r, &t, 0);
  if (ok) lua_pushlstring(L, t.b, t.n);
  SDL_free(t.b);
  return ok ? 1 : 0;
}
// host_row_fill(t, src) -> true: the typed component t made what the plain table src says, in its own row (its fields
// emptied and set again; rows inside it filled again too): a received state put in place, not a row made a node
// (ecs.lua World:put_changed) | false: not one, or src has something its row can't hold (the caller assigns it)
static int l_host_row_fill(lua_State *L) {
  Row *r = row_of(L, 1);
  if (!r || r->raw || lua_type(L, 2) != LUA_TTABLE || lua_getmetatable(L, 2)) { lua_pushboolean(L, 0); return 1; }
  lua_settop(L, 2);
  const RowSchema *S = &ROW_SCHEMAS[r->schema];
  lua_pushnil(L);                                  // (every key a field of it)
  while (lua_next(L, 2)) {
    int f = row_field_key(S, L, -2);
    lua_pop(L, 1);
    if (f < 0) { lua_pop(L, 1); lua_pushboolean(L, 0); return 1; }
  }
  for (int f = 0; f < S->nf; f++) {                // (the ones src hasn't: emptied)
    if (!(r->set & (1u << f))) continue;
    row_push_key(L, &S->f[f]); lua_rawget(L, 2);
    bool has = !lua_isnil(L, -1);
    lua_pop(L, 1);
    if (!has) { lua_pushnil(L); row_put(L, 1, r, f, lua_gettop(L)); lua_pop(L, 1); }
  }
  bool ok = true;
  lua_pushnil(L);
  while (lua_next(L, 2)) {
    int f = row_field_key(S, L, -2);
    if (!row_put(L, 1, r, f, lua_gettop(L))) ok = false;
    lua_pop(L, 1);
  }
  row_touch(r);
  lua_pushboolean(L, ok);
  return 1;
}
// host_row_ver(t) -> a number that moves whenever a typed component's fields (its rows inside it too) are written |
// nil: not one, or something of its own is kept in it raw (not followed): the timeline's snapshot (ecs.lua)
static int l_host_row_ver(lua_State *L) {
  Row *r = row_of(L, 1);
  if (!r) return 0;
  lua_settop(L, 1);
  lua_pushnil(L);
  while (lua_next(L, 1)) { if (lua_type(L, -2) != LUA_TLIGHTUSERDATA) return 0; lua_pop(L, 1); }
  lua_pushinteger(L, (lua_Integer)((((Uint64)(uintptr_t)r * 1099511628211ull) ^ r->ver) & 0x7fffffffffffffffull));
  return 1;
}
// host_rows() -> rows live, blocks (tests, the profiler)
static int l_host_rows(lua_State *L) { lua_pushinteger(L, row_live); lua_pushinteger(L, row_nblocks); return 2; }
static void rows_register(lua_State *L) {
  lua_register(L, "host_row", l_host_row);
  lua_register(L, "host_row_is", l_host_row_is);
  lua_register(L, "host_row_ver", l_host_row_ver);
  lua_register(L, "host_row_fill", l_host_row_fill);
  lua_register(L, "host_row_text", l_host_row_text);
  lua_register(L, "host_rows", l_host_rows);
}
// a row's fields onto `to`'s table at -1 (xcopy, a job's copy: between Lua states, a proxy's fields as plain ones; its rows'
// fields as plain tables inside)
static void row_copy_fields(const Row *r, lua_State *to) {
  const RowSchema *s = &ROW_SCHEMAS[r->schema];
  luaL_checkstack(to, 4, "row copy");
  for (int f = 0; f < s->nf; f++) {
    if (!(r->set & (1u << f))) continue;
    const RowField *F = &s->f[f];
    row_push_key(to, F);
    switch (F->type) {
    case RF_NUM: if (r->ints & (1u << f)) lua_pushinteger(to, (lua_Integer)r->v[f].n); else lua_pushnumber(to, r->v[f].n); break;
    case RF_STR: lua_pushstring(to, r->v[f].s); break;
    case RF_BOOL: lua_pushboolean(to, r->v[f].n != 0); break;
    case RF_ROW: lua_newtable(to); if (r->v[f].r) row_copy_fields(r->v[f].r, to); break;
    }
    lua_rawset(to, -3);
  }
}
// C's reads of a row's fields (the renderer's): a number (def when unset), a string (NULL), a row inside it (NULL)
static double row_num(const Row *r, int f, double def) { return r && (r->set & (1u << f)) ? r->v[f].n : def; }
static const char *row_str(const Row *r, int f) { return r && (r->set & (1u << f)) ? r->v[f].s : NULL; }
static Row *row_kid(const Row *r, int f) { return r && (r->set & (1u << f)) ? r->v[f].r : NULL; }
static bool row_has(const Row *r, int f) { return r && (r->set & (1u << f)); }

// A node's components (n.c) as a proxy too (2026-12): an empty table whose metatable's __index is the node's own table
// of components (its store: reads stay the VM's, a table lookup), and whose __newindex catches every assignment
// (n.c.hidden = true, n.c.mesh = { ... }): into the store, a typed one made a row, the node's state's version + 1.
// So C knows when a node's components change, without reading them: the renderer keeps what it worked out till then.
// pairs(n.c) and #n.c go to the store (__pairs, __len); next(n.c) / rawget(n.c, k) don't: ecs.store(n.c) is the table.
typedef struct NodeState_ {
  Uint32 ver; Uint32 live; struct NodeState_ *next_free;
  Uint64 cm; Uint32 cm_ver; Uint8 cm_ok;           // (the renderer's: which components it has, as of ver: render.h comp_mask_of)
  Uint8 logged;                                    // (in the change log already: host_comps_changes)
} NodeState;
// The change log: the nodes whose components changed (an assignment to n.c, a write into a typed row of theirs) since
// its reader last asked (host_comps_changes: the timeline's snapshot, ecs.lua). Off till someone reads it; one reader
// (another one: the log starts over, both told "unknown"); too many at once: "unknown" (the reader looks at all).
static struct { NodeState **e; int n, cap; bool on, over; const void *owner; } g_dlog;
static char C_NSMAP;                               // (registry: lightuserdata NodeState -> its proxy, weak)
static void ns_dirty(void *p) {
  NodeState *ns = p;
  if (!g_dlog.on || g_dlog.over || !ns->live || ns->logged) return;
  if (g_dlog.n == g_dlog.cap) {
    int cap = g_dlog.cap ? g_dlog.cap * 2 : 1024;
    NodeState **e = cap <= (1 << 20) ? SDL_realloc(g_dlog.e, sizeof *e * (size_t)cap) : NULL;
    if (!e) { g_dlog.over = true; return; }
    g_dlog.e = e; g_dlog.cap = cap;
  }
  ns->logged = 1;
  g_dlog.e[g_dlog.n++] = ns;
}
static void dlog_clear(void) { for (int i = 0; i < g_dlog.n; i++) g_dlog.e[i]->logged = 0; g_dlog.n = 0; g_dlog.over = false; }
static NodeState **ns_blocks;
static int ns_nblocks, ns_live;
static NodeState *ns_free;
static char C_STORE, C_NS;                         // (the proxy's own keys: its store, its state)
static NodeState *ns_alloc(void) {
  if (!ns_free) {
    NodeState *b = SDL_calloc(ROW_BLOCK, sizeof(NodeState));
    NodeState **bl = b ? SDL_realloc(ns_blocks, sizeof(NodeState *) * (size_t)(ns_nblocks + 1)) : NULL;
    if (!bl) { SDL_free(b); return NULL; }
    ns_blocks = bl; ns_blocks[ns_nblocks++] = b;
    for (int i = ROW_BLOCK - 1; i >= 0; i--) { b[i].next_free = ns_free; ns_free = &b[i]; }
  }
  NodeState *s = ns_free;
  ns_free = s->next_free;
  s->ver = 1; s->live = 1; s->next_free = NULL; s->cm_ok = 0; s->logged = 0;
  ns_live++;
  return s;
}
static NodeState *comps_state(lua_State *L, int idx) {   // (a node's components' proxy: its state; NULL: a plain table)
  if (lua_type(L, idx) != LUA_TTABLE) return NULL;
  lua_rawgetp(L, idx, &C_NS);
  NodeState *s = lua_touserdata(L, -1);
  lua_pop(L, 1);
  return s;
}
static void comps_push_store(lua_State *L, int idx) {   // (its store; a plain table: itself)
  idx = lua_absindex(L, idx);
  if (lua_type(L, idx) == LUA_TTABLE) {
    lua_rawgetp(L, idx, &C_STORE);
    if (lua_istable(L, -1)) return;
    lua_pop(L, 1);
  }
  lua_pushvalue(L, idx);
}
static int row_schema_top(lua_State *L, int k) {   // (a component's name -> its schema if it's a typed one; -1)
  if (lua_type(L, k) != LUA_TSTRING) return -1;
  const char *s = lua_tostring(L, k);
  for (int i = 0; i < (int)SDL_arraysize(ROW_TOP); i++) if (!strcmp(ROW_TOP[i], s)) for (int j = 0; j < ROW_NSCHEMAS; j++) if (!strcmp(ROW_SCHEMAS[j].name, s)) return j;
  return -1;
}
static Uint32 g_comps_shape;                       // (+ 1 whenever a node gains or loses a component: host_comps_shape)
#define SHAPE_RING 4096
static void *g_shape_ring[SHAPE_RING];            // (which node's (its NodeState) the last 4096 did: host_comps_shape_log)
static int comps_newindex(lua_State *L) {          // (c, k, v): into its store, a typed one made a row; its version + 1
  NodeState *s = comps_state(L, 1);
  lua_settop(L, 3);
  int sc = row_schema_top(L, 2);
  if (sc >= 0 && lua_type(L, 3) == LUA_TTABLE && !row_of(L, 3) && !lua_getmetatable(L, 3) && row_make(L, sc, 3)) lua_replace(L, 3);
  comps_push_store(L, 1);
  lua_insert(L, 2);                                // (store, k, v)
  lua_pushvalue(L, 3); lua_rawget(L, 2);           // (had it? has it now? one of them not: the shape moved; a typed one
  if (lua_isnil(L, -1) != lua_isnil(L, 4) || ((row_of(L, -1) || row_of(L, 4)) && !lua_rawequal(L, -1, 4))) {   // replaced: too)
    g_comps_shape++;
    g_shape_ring[g_comps_shape % SHAPE_RING] = s;
  }
  lua_pop(L, 1);
  if (s) { Row *r = row_of(L, 4); if (r) r->owner = s; }   // (a typed one: its writes are this node's changes)
  lua_rawset(L, 2);
  if (s) { s->ver++; ns_dirty(s); }
  return 0;
}
static int comps_pairs(lua_State *L) { lua_getglobal(L, "next"); comps_push_store(L, 1); lua_pushnil(L); return 3; }
static int comps_len(lua_State *L) { comps_push_store(L, 1); lua_pushinteger(L, (lua_Integer)lua_rawlen(L, -1)); return 1; }
static int comps_gc(lua_State *L) {
  NodeState *s = comps_state(L, 1);
  if (s && s->live) { s->live = 0; s->next_free = ns_free; ns_free = s; ns_live--; }
  return 0;
}
// host_comps(t) -> a proxy for a node's components, t its store (its typed ones made rows) | t (it's one already)
static int l_host_comps(lua_State *L) {
  luaL_checktype(L, 1, LUA_TTABLE);
  lua_settop(L, 1);
  if (comps_state(L, 1) || lua_getmetatable(L, 1)) { lua_settop(L, 1); return 1; }
  for (int i = 0; i < (int)SDL_arraysize(ROW_TOP); i++) {   // (its typed ones: rows)
    lua_getfield(L, 1, ROW_TOP[i]);
    if (lua_type(L, -1) == LUA_TTABLE && !row_of(L, -1) && !lua_getmetatable(L, -1)) {
      int sc = -1;
      for (int j = 0; j < ROW_NSCHEMAS; j++) if (!strcmp(ROW_SCHEMAS[j].name, ROW_TOP[i])) sc = j;
      if (sc >= 0 && row_make(L, sc, -1)) { lua_setfield(L, 1, ROW_TOP[i]); }
    }
    lua_settop(L, 1);
  }
  NodeState *s = ns_alloc();
  if (!s) return 1;
  for (int i = 0; i < (int)SDL_arraysize(ROW_TOP); i++) {   // (its typed ones: their writes are its changes)
    lua_getfield(L, 1, ROW_TOP[i]);
    Row *r = row_of(L, -1);
    if (r) r->owner = s;
    lua_pop(L, 1);
  }
  lua_newtable(L);                                 // (2: the proxy)
  lua_pushvalue(L, 1); lua_rawsetp(L, 2, &C_STORE);
  lua_pushlightuserdata(L, s); lua_rawsetp(L, 2, &C_NS);
  lua_rawgetp(L, LUA_REGISTRYINDEX, &C_NSMAP);     // (its state -> it: the change log's reader gets proxies)
  if (lua_istable(L, -1)) { lua_pushlightuserdata(L, s); lua_pushvalue(L, 2); lua_rawset(L, -3); }
  lua_pop(L, 1);
  lua_createtable(L, 0, 6);                        // (its own metatable: __index its store)
  lua_pushvalue(L, 1); lua_setfield(L, -2, "__index");
  lua_pushcfunction(L, comps_newindex); lua_setfield(L, -2, "__newindex");
  lua_pushcfunction(L, comps_pairs); lua_setfield(L, -2, "__pairs");
  lua_pushcfunction(L, comps_len); lua_setfield(L, -2, "__len");
  lua_pushcfunction(L, comps_gc); lua_setfield(L, -2, "__gc");
  lua_pushstring(L, "components"); lua_setfield(L, -2, "__name");
  lua_setmetatable(L, 2);
  return 1;
}
static int l_host_comps_store(lua_State *L) { comps_push_store(L, 1); return 1; }
static int l_host_comps_ver(lua_State *L);
// host_comps_shape() -> a number that moves whenever a node's components (n.c, a proxy) gain or lose one: ecs.lua's
// query cache and the systems' lists follow it (a component added by hand: seen at once)
static int l_host_comps_shape(lua_State *L) { lua_pushinteger(L, g_comps_shape); return 1; }
// host_comps_shape_log(from) -> the components (n.c proxies) that gained or lost one since host_comps_shape() was
// `from` (each once) | nil: too long ago (more than 4096 since): ecs.lua's systems' lists patch those nodes
static int l_host_comps_shape_log(lua_State *L) {
  Uint32 from = (Uint32)luaL_checkinteger(L, 1), now = g_comps_shape;
  if (now - from > SHAPE_RING) return 0;
  lua_createtable(L, (int)(now - from), 0);
  lua_rawgetp(L, LUA_REGISTRYINDEX, &C_NSMAP);
  lua_newtable(L);                                 // (seen)
  int k = 0;
  for (Uint32 g = from + 1; g != now + 1; g++) {
    NodeState *ns = g_shape_ring[g % SHAPE_RING];
    if (!ns || !ns->live) continue;
    lua_pushlightuserdata(L, ns); lua_rawget(L, -3);
    if (!lua_istable(L, -1)) { lua_pop(L, 1); continue; }
    lua_pushvalue(L, -1); lua_rawget(L, -3);
    bool seen = lua_toboolean(L, -1);
    lua_pop(L, 1);
    if (seen) { lua_pop(L, 1); continue; }
    lua_pushvalue(L, -1); lua_pushboolean(L, 1); lua_rawset(L, -4);
    lua_rawseti(L, -4, ++k);
  }
  lua_pop(L, 2);
  return 1;
}
// host_comps_changes(reader) -> the components (n.c proxies) changed since this reader last asked | nil: unknown (the
// first time, another reader asked meanwhile, or too many): look at all of them. reader: any table (its identity).
static int l_host_comps_changes(lua_State *L) {
  luaL_checktype(L, 1, LUA_TTABLE);
  const void *who = lua_topointer(L, 1);
  if (!g_dlog.on || g_dlog.owner != who || g_dlog.over) {
    dlog_clear(); g_dlog.on = true; g_dlog.owner = who;
    return 0;
  }
  lua_createtable(L, g_dlog.n, 0);
  lua_rawgetp(L, LUA_REGISTRYINDEX, &C_NSMAP);
  int k = 0;
  for (int i = 0; i < g_dlog.n; i++) {
    NodeState *ns = g_dlog.e[i];
    ns->logged = 0;
    if (!ns->live) continue;
    lua_pushlightuserdata(L, ns); lua_rawget(L, -2);
    if (lua_istable(L, -1)) lua_rawseti(L, -3, ++k); else lua_pop(L, 1);
  }
  lua_pop(L, 1);
  g_dlog.n = 0;
  return 1;
}
// host_hash(s) -> h: s's bytes as h * 31 + byte, mod 2^31 - 1 (ecs.text_hash's, in C: the world's hash, w:state_hash)
static int l_host_hash(lua_State *L) {
  size_t n; const unsigned char *s = (const unsigned char *)luaL_checklstring(L, 1, &n);
  Uint64 h = 0;
  for (size_t i = 0; i < n; i++) h = (h * 31 + s[i]) % 2147483647ull;
  lua_pushinteger(L, (lua_Integer)h);
  return 1;
}
static void comps_register(lua_State *L) {
  lua_register(L, "host_hash", l_host_hash);
  lua_newtable(L);                                 // (C_NSMAP: weak values)
  lua_createtable(L, 0, 1); lua_pushstring(L, "v"); lua_setfield(L, -2, "__mode"); lua_setmetatable(L, -2);
  lua_rawsetp(L, LUA_REGISTRYINDEX, &C_NSMAP);
  lua_register(L, "host_comps_changes", l_host_comps_changes);
  lua_register(L, "host_comps_shape", l_host_comps_shape);
  lua_register(L, "host_comps_shape_log", l_host_comps_shape_log);
  lua_register(L, "host_comps", l_host_comps);
  lua_register(L, "host_comps_store", l_host_comps_store);
  lua_register(L, "host_comps_ver", l_host_comps_ver);
}
// host_comps_ver(c) -> a number that moves whenever a node's components may have changed | nil (one of them is a plain
// table: its insides aren't followed). Its state's version and its rows' (a row's version moves with the rows inside
// it): the timeline's snapshot (ecs.lua) keeps a node's text while it's the same, not comparing its tables.
static int l_host_comps_ver(lua_State *L) {
  NodeState *s = comps_state(L, 1);
  if (!s) return 0;
  comps_push_store(L, 1);
  int st = lua_gettop(L);
  Uint64 h = s->ver;
  lua_pushnil(L);
  while (lua_next(L, st)) {
    if (lua_type(L, -1) == LUA_TTABLE) {
      Row *r = row_of(L, -1);
      if (!r) return 0;                            // (a plain table: can't tell)
      h = h * 1099511628211ull ^ ((Uint64)(uintptr_t)r + r->ver);
      lua_pushnil(L);                              // (its own keys too: a raw one written isn't seen)
      bool raw = false;
      while (lua_next(L, -2)) { if (lua_type(L, -2) != LUA_TLIGHTUSERDATA) raw = true; lua_pop(L, 1); if (raw) { lua_pop(L, 1); break; } }
      if (raw) return 0;
    }
    lua_pop(L, 1);
  }
  lua_pushinteger(L, (lua_Integer)(h & 0x7fffffffffffffffull));
  return 1;
}
