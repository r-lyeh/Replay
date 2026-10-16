// editor/luajobs.h - a game's own jobs: Lua run off the main thread, on a Lua state of its own (2026-12).
// Part of replay.c: included once, in order, from there (one compilation unit), after jobs.h.
//
// w:job(fn, input, done) (runtime/ecs.lua) calls host_job(string.dump(fn), input) -> id: a new Lua state (base,
// string, table, math, utf8: no io, os, require, files), fn loaded there (its bytecode: no upvalues but _ENV, checked
// by ecs.lua), input copied in as values (tables, strings, numbers, booleans: deep; functions, userdata: nil), then
// fn(input) on a worker (jobs.h). Its result copied back the same way, taken by host_job_take() -> id, ok, result |
// err (World:tick hands it to done(w, result, err) before the systems run). Every 100000 instructions a job looks
// whether the editor is quitting: stopped there if so (a loop that never ends can't hold the quit).
#pragma once

typedef struct LuaJob_ {
  lua_State *L;                                    // (its own: made and closed on the main thread, run on a worker)
  Uint32 id;
  bool ok;
  struct LuaJob_ *next;                            // (finished: waiting for host_job_take)
  Job *job;
} LuaJob;
static LuaJob *lj_done_head, *lj_done_tail;
static Uint32 lj_next_id = 1;
static int lj_running;

static void lj_copy(lua_State *from, int idx, lua_State *to, int depth) {   // (values only, deep: what a job takes and gives)
  idx = lua_absindex(from, idx);
  luaL_checkstack(to, 6, "job copy");
  switch (lua_type(from, idx)) {
  case LUA_TBOOLEAN: lua_pushboolean(to, lua_toboolean(from, idx)); break;
  case LUA_TNUMBER:
    if (lua_isinteger(from, idx)) lua_pushinteger(to, lua_tointeger(from, idx));
    else lua_pushnumber(to, lua_tonumber(from, idx));
    break;
  case LUA_TSTRING: { size_t n; const char *s = lua_tolstring(from, idx, &n); lua_pushlstring(to, s, n); break; }
  case LUA_TTABLE:
    if (depth > 64) { lua_pushnil(to); break; }
    lua_newtable(to);
    { Row *r = row_of(from, idx); if (r) row_copy_fields(r, to); }   // (a typed component's proxy: its row's fields, columns.h)
    luaL_checkstack(from, 4, "job copy");
    comps_push_store(from, idx);                   // (a node's components' proxy: its store)
    idx = lua_gettop(from);
    lua_pushnil(from);
    while (lua_next(from, idx)) {
      int kt = lua_type(from, -2), vt = lua_type(from, -1);
      if ((kt == LUA_TSTRING || kt == LUA_TNUMBER || kt == LUA_TBOOLEAN) &&
          (vt == LUA_TBOOLEAN || vt == LUA_TNUMBER || vt == LUA_TSTRING || vt == LUA_TTABLE)) {
        lj_copy(from, -2, to, depth + 1);
        lj_copy(from, -1, to, depth + 1);
        lua_rawset(to, -3);
      }
      lua_pop(from, 1);
    }
    lua_pop(from, 1);                              // (the store)
    break;
  default: lua_pushnil(to); break;
  }
}
static SDL_AtomicInt lj_stop;                      // (1: quitting: running jobs stop at their next check)
static void lj_hook(lua_State *L, lua_Debug *ar) {
  (void)ar;
  if (SDL_GetAtomicInt(&lj_stop)) luaL_error(L, "job stopped: the editor is quitting");
}
static void lj_run(Job *j, void *ctx) {            // (on a worker: fn(input))
  (void)j;
  LuaJob *J1 = ctx;
  lua_sethook(J1->L, lj_hook, LUA_MASKCOUNT, 100000);
  J1->ok = lua_pcall(J1->L, 1, 1, 0) == LUA_OK;
}
static void lj_done(Job *j, void *ctx, bool cancelled) {   // (on the main thread: waiting for host_job_take)
  (void)j;
  LuaJob *J1 = ctx;
  lj_running--;
  if (cancelled) { J1->ok = false; lua_settop(J1->L, 0); lua_pushstring(J1->L, "job cancelled"); }
  J1->next = NULL;
  if (lj_done_tail) lj_done_tail->next = J1; else lj_done_head = J1;
  lj_done_tail = J1;
}
static void lj_free(LuaJob *J1) { if (J1->L) lua_close(J1->L); SDL_free(J1); }

// host_job(bytecode, input) -> id | nil, err
static int l_host_job(lua_State *L) {
  size_t n = 0;
  const char *code = luaL_checklstring(L, 1, &n);
  LuaJob *J1 = SDL_calloc(1, sizeof(LuaJob));
  if (!J1) { lua_pushnil(L); lua_pushstring(L, "out of memory"); return 2; }
  J1->L = luaL_newstate();
  if (!J1->L) { SDL_free(J1); lua_pushnil(L); lua_pushstring(L, "out of memory"); return 2; }
  static const luaL_Reg LIBS[] = { { LUA_GNAME, luaopen_base }, { LUA_TABLIBNAME, luaopen_table }, { LUA_STRLIBNAME, luaopen_string },
                                   { LUA_MATHLIBNAME, luaopen_math }, { LUA_UTF8LIBNAME, luaopen_utf8 } };
  for (int i = 0; i < (int)SDL_arraysize(LIBS); i++) { luaL_requiref(J1->L, LIBS[i].name, LIBS[i].func, 1); lua_pop(J1->L, 1); }
  static const char *GONE[] = { "dofile", "loadfile", "collectgarbage" };   // (no files; its memory its own business)
  for (int i = 0; i < (int)SDL_arraysize(GONE); i++) { lua_pushnil(J1->L); lua_setglobal(J1->L, GONE[i]); }
  if (luaL_loadbufferx(J1->L, code, n, "=job", "b") != LUA_OK) {
    lua_pushnil(L); lua_pushstring(L, lua_tostring(J1->L, -1)); lj_free(J1); return 2;
  }
  lj_copy(L, 2, J1->L, 0);
  J1->id = lj_next_id++;
  if (!lj_next_id) lj_next_id = 1;
  lj_running++;
  J1->job = jobs_add(lj_run, lj_done, J1, "lua job");   // (no threads: done at once, its result waiting all the same)
  lua_pushinteger(L, J1->id);
  return 1;
}
// host_job_take() -> id, ok, result | err  (the next finished job) | nil (none finished)
static int l_host_job_take(lua_State *L) {
  LuaJob *J1 = lj_done_head;
  if (!J1) return 0;
  lj_done_head = J1->next;
  if (!lj_done_head) lj_done_tail = NULL;
  lua_pushinteger(L, J1->id);
  lua_pushboolean(L, J1->ok);
  if (J1->ok) lj_copy(J1->L, -1, L, 0);
  else lua_pushstring(L, lua_tostring(J1->L, -1) ? lua_tostring(J1->L, -1) : "job failed");
  lj_free(J1);
  return 3;
}
static void luajobs_register(lua_State *L) {
  lua_register(L, "host_job", l_host_job);
  lua_register(L, "host_job_take", l_host_job_take);
}
static void luajobs_shutdown(void) {               // (before jobs_shutdown: running ones told to stop)
  SDL_SetAtomicInt(&lj_stop, 1);
}
static void luajobs_clear(void) {                  // (after jobs_shutdown: what's left freed)
  while (lj_done_head) { LuaJob *n = lj_done_head->next; lj_free(lj_done_head); lj_done_head = n; }
  lj_done_tail = NULL;
}
