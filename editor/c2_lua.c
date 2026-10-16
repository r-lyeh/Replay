// c2_lua.c - C² (r-lyeh's JIT C compiler: editor/3rd/c2) in Replay: c2.c itself, and the `c2` Lua module the
// game's Lua gets (require "c2"; docs/C2.md): kernels, C² files compiled to machine code and called from Lua,
// and buffers, typed arrays both sides read and write in place (no copying a table each frame).
//
//   local c2 = require "c2"
//   local k = assert(c2.load("runtime/kernels/particles.c"))    -- compiled (again when the file changes)
//   local b = c2.buffer("float", 1024)          -- b[1] .. b[1024]; b.n: how many are in use (yours to set)
//   local n = k.fx_step(b, 10, 1 / 60)          -- a function of the file, by name: Lua's values converted
//
// A kernel's functions are found in its source (top-level, not static) and called through a few lines of C
// written for each, compiled with it: Lua's numbers as the parameter's C type, booleans, a string as a const
// char *, a buffer (or nil: NULL) as a pointer. Nothing of C²'s own is imported: a .c kernel is plain C (any
// compiler's), a .c2 one works the same. Each kernel has a C² of its own (C2_sandbox on: no files written, no programs
// started). Hot reload: the file is looked at at most twice a second, at a call; a changed file is compiled
// again, and kept only when it compiles (k.error says why not; the old code runs on).
#ifndef NDEBUG
#define NDEBUG 1
#endif
#define C2_NO_MAIN 1
#if defined(__MINGW32__)                           // (MinGW's headers lack C11's quick_exit / at_quick_exit, which c2.c lists for
#include <stdlib.h>                                //  scripts: stand-ins, a script calling them as exit's without the atexit run)
#include <unistd.h>
static void c2lua_quick_exit(int code) { _exit(code); }
static int c2lua_at_quick_exit(void (*fn)(void)) { (void)fn; return 0; }
#define quick_exit c2lua_quick_exit
#define at_quick_exit c2lua_at_quick_exit
#include <time.h>                                  // (and C11's timespec_get: _ftime64's milliseconds stand in)
#include <sys/timeb.h>
#ifndef TIME_UTC
#define TIME_UTC 1
#endif
static int c2lua_timespec_get(struct timespec *ts, int base) {
  struct __timeb64 tb;
  if (base != TIME_UTC) return 0;
  _ftime64(&tb);
  ts->tv_sec = (time_t)tb.time; ts->tv_nsec = (long)tb.millitm * 1000000L;
  return base;
}
#define timespec_get c2lua_timespec_get
#endif
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push, 0)
#endif
#include "3rd/c2/c2.c"
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif
#include <minilua.h>                       // (the Lua API: its implementation is replay.c's)
#include <SDL3/SDL.h>

static char c2lua_root[1024];                      // editor/3rd/c2: where #import "runtime/..." is found
void (*c2lua_report)(const char *path, unsigned version, const char *errors);   // (the host's: a reload, or why not; replay.c's status line)
void c2lua_probe_reset(void);                      // (the probe's watched files changed: asked again; probe.h calls it)
#ifndef C2LUA_DEBUG_DEFAULT
#define C2LUA_DEBUG_DEFAULT 0                      // (a call stack costs: ~1.8x a numeric loop; c2.debug(true) asks for it)
#endif
static int c2lua_debug = C2LUA_DEBUG_DEFAULT;     // (kernels compiled from now on keep a call stack: c2.debug)

// buffers ---------------------------------------------------------------------------------------------------
enum { B_F32, B_F64, B_I32, B_U32, B_U8, B_I16, B_U16, B_I64 };
static const struct { const char *name; int size; } B_KIND[] = {
  { "float", 4 }, { "double", 8 }, { "int", 4 }, { "uint", 4 }, { "u8", 1 }, { "i16", 2 }, { "u16", 2 }, { "i64", 8 } };
typedef struct { int kind, cap, n; void *data; } C2Buf;
#define C2BUF "c2.buffer"

static C2Buf *buf_check(lua_State *L, int i) { return (C2Buf *)luaL_checkudata(L, i, C2BUF); }
static C2Buf *buf_test(lua_State *L, int i) { return (C2Buf *)luaL_testudata(L, i, C2BUF); }
static double buf_get(const C2Buf *b, int i) {
  switch (b->kind) {
  case B_F32: return ((float *)b->data)[i];      case B_F64: return ((double *)b->data)[i];
  case B_I32: return ((int32_t *)b->data)[i];    case B_U32: return ((uint32_t *)b->data)[i];
  case B_U8: return ((uint8_t *)b->data)[i];     case B_I16: return ((int16_t *)b->data)[i];
  case B_U16: return ((uint16_t *)b->data)[i];   default: return (double)((int64_t *)b->data)[i];
  }
}
static void buf_set(C2Buf *b, int i, double v) {
  switch (b->kind) {
  case B_F32: ((float *)b->data)[i] = (float)v; break;       case B_F64: ((double *)b->data)[i] = v; break;
  case B_I32: ((int32_t *)b->data)[i] = (int32_t)v; break;   case B_U32: ((uint32_t *)b->data)[i] = (uint32_t)v; break;
  case B_U8: ((uint8_t *)b->data)[i] = (uint8_t)v; break;    case B_I16: ((int16_t *)b->data)[i] = (int16_t)v; break;
  case B_U16: ((uint16_t *)b->data)[i] = (uint16_t)v; break; default: ((int64_t *)b->data)[i] = (int64_t)v; break;
  }
}
static int buf_resize(lua_State *L) {              // b:resize(cap): kept what fits, the rest zeros
  C2Buf *b = buf_check(L, 1);
  int cap = (int)luaL_checkinteger(L, 2);
  luaL_argcheck(L, cap >= 0 && cap <= (1 << 28), 2, "0 .. 2^28");
  size_t es = (size_t)B_KIND[b->kind].size;
  void *d = SDL_realloc(b->data, es * (size_t)(cap ? cap : 1));
  if (!d) return luaL_error(L, "c2.buffer: out of memory");
  if (cap > b->cap) SDL_memset((char *)d + es * (size_t)b->cap, 0, es * (size_t)(cap - b->cap));
  b->data = d; b->cap = cap;
  if (b->n > cap) b->n = cap;
  lua_settop(L, 1);
  return 1;
}
static int buf_fill(lua_State *L) {               // b:fill(v [, from, to]) (1-based, both included)
  C2Buf *b = buf_check(L, 1);
  double v = luaL_checknumber(L, 2);
  int from = (int)luaL_optinteger(L, 3, 1), to = (int)luaL_optinteger(L, 4, b->cap);
  for (int i = SDL_max(from, 1); i <= SDL_min(to, b->cap); i++) buf_set(b, i - 1, v);
  lua_settop(L, 1);
  return 1;
}
static void buf_range(lua_State *L, C2Buf *b, int a, int *from, int *to) {   // (from, to: 1-based, both in, clamped)
  *from = (int)luaL_optinteger(L, a, 1); *to = (int)luaL_optinteger(L, a + 1, b->cap);
  if (*from < 1) *from = 1;
  if (*to > b->cap) *to = b->cap;
}
static int buf_to(lua_State *L) {                 // b:to(t [, from, to [, at]]): its items into a Lua table, t[i] = b[i] (fast:
  C2Buf *b = buf_check(L, 1);                      //  C's loop); at: where b[from] goes (t[at + i - from]); a NaN: nil
  luaL_checktype(L, 2, LUA_TTABLE);
  int from, to;
  buf_range(L, b, 3, &from, &to);
  lua_Integer at = luaL_optinteger(L, 5, from) - from;
  bool fl = b->kind == B_F32 || b->kind == B_F64;
  for (int i = from; i <= to; i++) {
    double v = buf_get(b, i - 1);
    if (v != v) lua_pushnil(L);
    else if (fl) lua_pushnumber(L, v); else lua_pushinteger(L, (lua_Integer)v);
    lua_rawseti(L, 2, at + i);
  }
  lua_settop(L, 2);
  return 1;
}
static int buf_from(lua_State *L) {               // b:from(t [, from, to]): a Lua table's numbers in, b[i] = t[i] (nil: 0)
  C2Buf *b = buf_check(L, 1);
  luaL_checktype(L, 2, LUA_TTABLE);
  int from, to;
  buf_range(L, b, 3, &from, &to);
  for (int i = from; i <= to; i++) {
    lua_rawgeti(L, 2, i);
    buf_set(b, i - 1, lua_tonumber(L, -1));
    lua_pop(L, 1);
  }
  lua_settop(L, 1);
  return 1;
}
static int buf_string(lua_State *L) {             // b:string([from, to]): items from..to as Lua's string of their bytes
  C2Buf *b = buf_check(L, 1);                      //  (a u8 buffer: its bytes; bytes out of a kernel, a hash, a signature)
  int from, to, sz = B_KIND[b->kind].size;
  buf_range(L, b, 2, &from, &to);
  if (to < from) lua_pushliteral(L, "");
  else lua_pushlstring(L, (const char *)b->data + (size_t)(from - 1) * sz, (size_t)(to - from + 1) * sz);
  return 1;
}
static int buf_kind(lua_State *L) { lua_pushstring(L, B_KIND[buf_check(L, 1)->kind].name); return 1; }
static int buf_ptr(lua_State *L) { lua_pushlightuserdata(L, buf_check(L, 1)->data); return 1; }
static int buf_index(lua_State *L) {
  C2Buf *b = buf_check(L, 1);
  if (lua_type(L, 2) == LUA_TNUMBER) {             // (1-based, as Lua's tables; a kernel sees it from 0)
    lua_Integer i = lua_tointeger(L, 2);
    if (i < 1 || i > b->cap) return luaL_error(L, "c2.buffer: index %d out of 1 .. %d", (int)i, b->cap);
    double v = buf_get(b, (int)i - 1);
    if (b->kind == B_F32 || b->kind == B_F64) lua_pushnumber(L, v); else lua_pushinteger(L, (lua_Integer)v);
    return 1;
  }
  const char *k = lua_tostring(L, 2);
  if (k && !strcmp(k, "n")) { lua_pushinteger(L, b->n); return 1; }
  if (k && !strcmp(k, "cap")) { lua_pushinteger(L, b->cap); return 1; }
  luaL_getmetafield(L, 1, "methods");
  lua_getfield(L, -1, k ? k : "");
  return 1;
}
static int buf_newindex(lua_State *L) {
  C2Buf *b = buf_check(L, 1);
  if (lua_type(L, 2) == LUA_TNUMBER) {
    lua_Integer i = lua_tointeger(L, 2);
    if (i < 1 || i > b->cap) return luaL_error(L, "c2.buffer: index %d out of 1 .. %d", (int)i, b->cap);
    buf_set(b, (int)i - 1, luaL_checknumber(L, 3));
    return 0;
  }
  const char *k = lua_tostring(L, 2);
  if (k && !strcmp(k, "n")) { lua_Integer n = luaL_checkinteger(L, 3); b->n = (int)(n < 0 ? 0 : n > b->cap ? b->cap : n); return 0; }
  return luaL_error(L, "c2.buffer: only numbers and .n are set");
}
static int buf_len(lua_State *L) { lua_pushinteger(L, buf_check(L, 1)->cap); return 1; }
static int buf_gc(lua_State *L) { C2Buf *b = buf_check(L, 1); SDL_free(b->data); b->data = NULL; b->cap = b->n = 0; return 0; }
static int buf_tostring(lua_State *L) { C2Buf *b = buf_check(L, 1); lua_pushfstring(L, "c2.buffer(%s, %d; n %d)", B_KIND[b->kind].name, b->cap, b->n); return 1; }
static int l_buffer(lua_State *L) {                // c2.buffer(kind, cap) -> a buffer, zeros, n = 0
  const char *k = luaL_checkstring(L, 1);
  int cap = (int)luaL_optinteger(L, 2, 0), kind = -1;
  for (int i = 0; i < (int)SDL_arraysize(B_KIND); i++) if (!strcmp(k, B_KIND[i].name)) kind = i;
  luaL_argcheck(L, kind >= 0, 1, "float, double, int, uint, u8, i16, u16 or i64");
  luaL_argcheck(L, cap >= 0 && cap <= (1 << 28), 2, "0 .. 2^28");
  C2Buf *b = (C2Buf *)lua_newuserdatauv(L, sizeof *b, 0);
  b->kind = kind; b->cap = cap; b->n = 0;
  b->data = SDL_calloc((size_t)(cap ? cap : 1), (size_t)B_KIND[kind].size);
  if (!b->data) return luaL_error(L, "c2.buffer: out of memory");
  luaL_setmetatable(L, C2BUF);
  return 1;
}
// for the renderer (replay.c's TU): a float buffer's data and how many are in use (.n), or NULL
const float *c2lua_floats(lua_State *L, int idx, int *n) {
  C2Buf *b = buf_test(L, idx);
  if (!b || b->kind != B_F32) return NULL;
  if (n) *n = b->n;
  return (const float *)b->data;
}

// kernels ---------------------------------------------------------------------------------------------------
// A kernel's functions, found in its source: each top-level function that isn't static, its parameters and what
// it returns sorted into four kinds (I: an integer, enum or char; F: float or double; B: bool; P: any pointer or
// array). For each one a call is written in C and compiled with it (appended: __c2lua_NAME), which takes Lua's
// values in slots of 8 bytes and lets C convert them as for any call. Nothing of C²'s own is needed, so a .c file
// stays plain C (any compiler's) and a .c2 one works the same. Not exported: variadic functions, a struct or
// union by value, a type the reader can't place (its reason in the error when Lua calls it).
typedef union { long long i; double d; void *p; } c2slot;
enum { MAXA = 16 };
typedef struct {
  char name[64];
  int np;
  char cls[MAXA], ret;                             // 'I' 'F' 'B' 'P' ('V': returns nothing; 'T': returns a char *, as text)
  int line;                                        // (where it's defined: its name's line)
  void (*fn)(const c2slot *a, c2slot *r);
} C2Export;
typedef struct {
  C2 *c2;
  char path[1024];                                 // (a file's: reloaded when it changes; "": compiled from text)
  Sint64 mtime;
  Uint64 checked;                                  // (when the file was last looked at: SDL_GetTicks)
  unsigned ver;                                    // (a compile that took: the exports found again)
  C2Export *ex; int nex;                           // its functions
  char *skipped;                                   // ("name: why\n" for each function not exported)
  char *err;                                       // (the last compile's errors; NULL: it took)
  char *crash;                                     // (how it crashed, since the last compile that took; NULL: it didn't)
  char name[256];                                  // (its source's name, as its errors say it: its path, or c2.compile's name)
  struct C2Arena *arena;                           // (its programs' malloc when C²'s own arena had no room: see "an arena a kernel")
  struct C2Arena *frozen;                          // (arenas a crash left: kept, never allocated from, until the kernel goes)
  int up;                                          // (its memory is C²'s own arena: C2_set_arena took it)
  int nfrozen;                                     // (C²'s arena: how many crashes froze its chunks)
  size_t peak;                                     // (C²'s arena: the most in use, seen between calls)
  int debug;                                       // (compiled with C2_set_debug: a call stack, line hooks)
  int paused;                                      // (calls of it stopped at a breakpoint: not compiled again until they end)
  char *src;                                       // (c2.compile's text: compiled again with debug on when watched)
  char *code;                                      // (the source that compiled: the probe finds its locals' types in it)
  struct { char name[64]; const struct c2type *t; } types[64];   // (its structs' reflect(T), compiled with debug on: the probe's)
  int ntypes;
  struct { char func[64], name[64]; const struct c2type *t; int ptr; } ltype[128];   // (a local's type, found once; t NULL: none known)
  int nltype;
} C2Kernel;
#define C2KERNEL "c2.kernel"

typedef struct { char *s; size_t n, cap; } SBuf;   // (a growing string)
static void sb_add(SBuf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) { size_t c = b->cap ? b->cap : 256; while (c < b->n + n + 1) c *= 2; char *t = (char *)SDL_realloc(b->s, c); if (!t) return; b->s = t; b->cap = c; }
  memcpy(b->s + b->n, s, n); b->n += n; b->s[b->n] = 0;
}
static void sb_put(SBuf *b, const char *s) { sb_add(b, s, strlen(s)); }
static void sb_fmt(SBuf *b, const char *fmt, ...) {
  char t[512]; va_list ap; va_start(ap, fmt); SDL_vsnprintf(t, sizeof t, fmt, ap); va_end(ap); sb_put(b, t);
}

// the source as code only: comments, strings, characters and preprocessor lines made spaces (lines kept)
static char *src_clean(const char *t) {
  size_t n = strlen(t);
  char *o = (char *)SDL_malloc(n + 1);
  if (!o) return NULL;
  bool bol = true;                                 // (at a line's beginning: blanks only so far)
  for (size_t i = 0; i < n;) {
    char c = t[i];
    if (c == '\n') { o[i++] = '\n'; bol = true; continue; }
    if (bol && c == '#') {                         // a preprocessor line, its continuations too
      while (i < n && t[i] != '\n') { if (t[i] == '\\' && i + 1 < n && t[i + 1] == '\n') { o[i++] = ' '; o[i++] = '\n'; continue; } o[i++] = ' '; }
      continue;
    }
    if (c != ' ' && c != '\t' && c != '\r') bol = false;
    if (c == '/' && i + 1 < n && t[i + 1] == '/') { while (i < n && t[i] != '\n') o[i++] = ' '; continue; }
    if (c == '/' && i + 1 < n && t[i + 1] == '*') {
      o[i++] = ' '; o[i++] = ' ';
      while (i < n && !(t[i] == '*' && i + 1 < n && t[i + 1] == '/')) { o[i] = t[i] == '\n' ? '\n' : ' '; i++; }
      if (i < n) { o[i++] = ' '; o[i++] = ' '; }
      continue;
    }
    if (c == '"' || c == '\'') {
      o[i++] = ' ';
      while (i < n && t[i] != c && t[i] != '\n') { if (t[i] == '\\' && i + 1 < n) o[i++] = ' '; o[i++] = ' '; }
      if (i < n && t[i] == c) o[i++] = ' ';
      continue;
    }
    o[i] = c; i++;
  }
  o[n] = 0;
  return o;
}

static bool is_id0(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static bool is_id(char c) { return is_id0(c) || (c >= '0' && c <= '9'); }
// the next token of s[*i..e): an identifier (into w) or one character; 0 at the end
static int tok(const char *s, size_t *i, size_t e, char *w, size_t wn) {
  while (*i < e && (unsigned char)s[*i] <= ' ') (*i)++;
  if (*i >= e) return 0;
  if (is_id0(s[*i]) || (unsigned char)s[*i] >= 0x80) {
    size_t k = 0;
    while (*i < e && (is_id(s[*i]) || (unsigned char)s[*i] >= 0x80)) { if (k + 1 < wn) w[k++] = s[*i]; (*i)++; }
    w[k] = 0;
    return 'w';
  }
  w[0] = s[*i]; w[1] = 0;
  return s[(*i)++];
}

typedef struct { char name[64]; char cls; } C2Typedef;
typedef struct { C2Typedef *t; int n, cap; } C2Typedefs;
// a type's kind from its words (s[b..e), a parameter or what a function returns, its name among them): 'I' 'F' 'B'
// 'P' 'V', 'S' (a struct or union by value), '?' (a name the reader doesn't know), 'x' (variadic)
static char type_class(const char *s, size_t b, size_t e, const C2Typedefs *td) {
  static const char *INTS[] = { "char", "short", "int", "long", "signed", "unsigned", "enum", "size_t", "ssize_t", "ptrdiff_t",
    "intptr_t", "uintptr_t", "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t", "wchar_t",
    "char16_t", "char32_t", "intmax_t", "uintmax_t", "i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64", "isize", "usize",
    NULL };
  static const char *FLTS[] = { "float", "double", "f32", "f64", NULL };
  static const char *SKIP[] = { "const", "volatile", "restrict", "__restrict", "__restrict__", "register", "extern", "_Noreturn",
    "noreturn", "_Thread_local", "auto", NULL };
  char w[64], found = 0, last = 0;
  int words = 0;
  size_t i = b;
  for (int t; (t = tok(s, &i, e, w, sizeof w)) != 0;) {
    if (t == '*' || t == '[') return 'P';
    if (t == '.') return 'x';
    if (t == '(' ) {                               // (__attribute__((...)), __declspec(...): skipped; else a function pointer: P)
      if (!strcmp(w, "(") && last == 'a') { int d = 1; while (d && (t = tok(s, &i, e, w, sizeof w)) != 0) d += t == '(' ? 1 : t == ')' ? -1 : 0; last = 0; continue; }
      return 'P';
    }
    if (t != 'w') continue;
    last = 0;
    if (!strcmp(w, "__attribute__") || !strcmp(w, "__declspec") || !strcmp(w, "_Alignas") || !strcmp(w, "alignas")) { last = 'a'; continue; }
    bool skip = false;
    for (int k = 0; SKIP[k]; k++) if (!strcmp(w, SKIP[k])) skip = true;
    if (skip) continue;
    words++;
    char c = 0;
    if (!strcmp(w, "void")) c = 'V';
    else if (!strcmp(w, "bool") || !strcmp(w, "_Bool")) c = 'B';
    else if (!strcmp(w, "struct") || !strcmp(w, "union")) c = 'S';
    for (int k = 0; !c && FLTS[k]; k++) if (!strcmp(w, FLTS[k])) c = 'F';
    for (int k = 0; !c && INTS[k]; k++) if (!strcmp(w, INTS[k])) c = 'I';
    for (int k = 0; !c && td && k < td->n; k++) if (!strcmp(w, td->t[k].name)) c = td->t[k].cls;
    if (!c) continue;                              // (a parameter's name, or a name the reader doesn't know)
    if (c == 'S' || !found || found == 'V' || (found == 'I' && c == 'F')) found = c;   // (long double: F; struct wins)
  }
  if (!found) return words ? '?' : 'V';
  return found;
}

static void typedef_add(C2Typedefs *td, const char *name, char cls) {
  if (td->n == td->cap) { int c = td->cap ? td->cap * 2 : 16; C2Typedef *t = (C2Typedef *)SDL_realloc(td->t, sizeof *t * c); if (!t) return; td->t = t; td->cap = c; }
  SDL_strlcpy(td->t[td->n].name, name, sizeof td->t[td->n].name);
  td->t[td->n++].cls = cls;
}

// a function definition's head, s[b..e) up to its parameters' ')': -> exported (into ex), or why not (into why)
static bool head_parse(const char *s, size_t b, size_t e, const C2Typedefs *td, C2Export *ex, SBuf *why) {
  size_t close = e;                                // (e: just past the last ')')
  while (close > b && s[close - 1] != ')') close--;
  if (close <= b) return false;
  size_t open = close - 1;
  for (int d = 0; open > b; open--) { if (s[open] == ')') d++; else if (s[open] == '(' && --d == 0) break; }
  if (s[open] != '(') return false;
  size_t ne = open;                                // the name: the identifier just before '('
  while (ne > b && (unsigned char)s[ne - 1] <= ' ') ne--;
  size_t nb = ne;
  while (nb > b && is_id(s[nb - 1])) nb--;
  if (nb == ne || !is_id0(s[nb])) return false;    // (a function returning a function pointer: not exported)
  if (ne - nb >= sizeof ex->name) return false;
  char w[64];
  for (size_t i = b; tok(s, &i, nb, w, sizeof w);)   // static, inline, typedef: not exported
    if (!strcmp(w, "static") || !strcmp(w, "inline") || !strcmp(w, "__inline") || !strcmp(w, "__forceinline") || !strcmp(w, "typedef")) return false;
  SDL_zerop(ex);
  memcpy(ex->name, s + nb, ne - nb);
  ex->line = (int)nb;                              // (its name's place in s: src_exports makes it a line)
  if (!strncmp(ex->name, "__c2lua_", 8) || !strncmp(ex->name, "__attribute", 11) || !strcmp(ex->name, "main")) return false;
  ex->ret = type_class(s, b, nb, td);
  if (ex->ret == 'P') {                            // (char * returned, one star: a string, Lua's own copy: 'T')
    int stars = 0; bool ch = false; size_t i = b;
    for (int t; (t = tok(s, &i, nb, w, sizeof w)) != 0;) { if (t == '*') stars++; else if (t == 'w' && !strcmp(w, "char")) ch = true; }
    if (ch && stars == 1) ex->ret = 'T';
  }
  const char *bad = NULL;
  if (ex->ret == 'S') bad = "returns a struct or union";
  else if (ex->ret == '?') bad = "returns a type the reader doesn't know";
  size_t p = open + 1, pe = close - 1;             // the parameters: split at commas outside parentheses
  bool only_void = false;
  while (!bad && p < pe) {
    size_t q = p;
    for (int d = 0; q < pe; q++) { if (s[q] == '(' || s[q] == '[') d++; else if (s[q] == ')' || s[q] == ']') d--; else if (s[q] == ',' && d == 0) break; }
    char c = type_class(s, p, q, td);
    if (c == 'V') { if (ex->np == 0 && q >= pe) only_void = true; else { size_t i = p; if (tok(s, &i, q, w, sizeof w)) bad = "a parameter is void"; } }
    else if (c == 'x') bad = "variadic";
    else if (c == 'S') bad = "a struct or union by value (pass a pointer, a buffer)";
    else if (c == '?') bad = "a parameter's type the reader doesn't know";
    else if (ex->np >= MAXA) bad = "more than 16 parameters";
    else ex->cls[ex->np++] = c;
    p = q + 1;
  }
  (void)only_void;
  if (bad) { sb_fmt(why, "%s: %s\n", ex->name, bad); return false; }
  return true;
}

// every exported function of the source; typedefs read on the way (a parameter of one: its kind)
static int src_exports(const char *text, C2Export **out, char **skipped) {
  char *s = src_clean(text);
  *out = NULL; *skipped = NULL;
  if (!s) return 0;
  size_t n = strlen(s), st = 0;                    // st: where the statement at depth 0 began
  C2Typedefs td = { 0 };
  SBuf why = { 0 };
  C2Export *ex = NULL; int nex = 0, cap = 0;
  char *flat = (char *)SDL_malloc(n + 1);          // (the statement, its {...} left out: struct bodies, initializers)
  size_t *pos = (size_t *)SDL_malloc(sizeof(size_t) * (n + 1)), fn = 0;   // (each of flat's characters: where in s)
  if (!flat || !pos) { SDL_free(flat); SDL_free(pos); SDL_free(s); return 0; }
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (c == ';') {
      flat[fn] = 0;
      size_t j = 0; char w[64], last[64] = "";
      if (tok(flat, &j, fn, w, sizeof w) == 'w' && !strcmp(w, "typedef") && !strchr(flat, '(')) {
        size_t tb = j; int t;
        while ((t = tok(flat, &j, fn, w, sizeof w)) != 0) if (t == 'w') SDL_strlcpy(last, w, sizeof last);
        if (last[0]) {                             // (its name the last word: its kind from the words before)
          char *at = strstr(flat + tb, last), *nx = at;
          while (nx && (nx = strstr(nx + 1, last)) != NULL) at = nx;
          typedef_add(&td, last, type_class(flat, tb, at ? (size_t)(at - flat) : fn, &td));
        }
      }
      fn = 0; st = i + 1;
      continue;
    }
    if (c == '{') {
      size_t e = fn;
      while (e > 0 && (unsigned char)flat[e - 1] <= ' ') e--;
      bool def = e > 0 && flat[e - 1] == ')';
      int d = 1;                                   // (past its matching '}')
      for (i++; i < n && d; i++) d += s[i] == '{' ? 1 : s[i] == '}' ? -1 : 0;
      i--;
      if (def) {
        C2Export x;
        flat[e] = 0;
        if (head_parse(flat, 0, e, &td, &x, &why)) {
          size_t at = pos[x.line];
          x.line = 1;
          for (size_t q = 0; q < at; q++) if (s[q] == '\n') x.line++;
          if (nex == cap) { cap = cap ? cap * 2 : 16; C2Export *t = (C2Export *)SDL_realloc(ex, sizeof *t * cap); if (!t) break; ex = t; }
          ex[nex++] = x;
        }
        fn = 0; st = i + 1;
      } else { pos[fn] = i; flat[fn++] = '{'; pos[fn] = i; flat[fn++] = '}'; }
      continue;
    }
    pos[fn] = i; flat[fn++] = c;
  }
  (void)st;
  SDL_free(flat); SDL_free(pos); SDL_free(s); SDL_free(td.t);
  *out = ex; *skipped = why.s;
  return nex;
}

// the calls, appended to the source: __c2lua_NAME(a, r) calls NAME(a[0].x, ...) and puts what it returns in *r
static void exports_code(SBuf *b, const C2Export *ex, int nex) {
  sb_put(b, "\ntypedef int __c2lua_source_end;"   // (C² takes a function's file from the token after it: the last one
            /* a line between, else it says "(c2 lua calls)": C2_requests.md */
            "\n#line 1 \"(c2 lua calls)\"\ntypedef union { long long i; double d; void *p; } __c2lua_slot;\n");
  for (int k = 0; k < nex; k++) {
    const C2Export *x = &ex[k];
    sb_fmt(b, "void __c2lua_%s(const __c2lua_slot *a, __c2lua_slot *r) { ", x->name);
    switch (x->ret) {
    case 'I': sb_put(b, "r->i = (long long)("); break;
    case 'F': sb_put(b, "r->d = (double)("); break;
    case 'B': sb_put(b, "r->i = ("); break;
    case 'P': case 'T': sb_put(b, "r->p = (void *)("); break;
    default: sb_put(b, "(void)("); break;
    }
    sb_fmt(b, "%s(", x->name);
    for (int i = 0; i < x->np; i++) {
      const char *f = x->cls[i] == 'F' ? "d" : x->cls[i] == 'P' ? "p" : "i";
      sb_fmt(b, "%sa[%d].%s%s", i ? ", " : "", i, f, x->cls[i] == 'B' ? " != 0" : "");
    }
    sb_put(b, x->ret == 'B' ? ")) ? 1 : 0; }\n" : ")); }\n");
  }
}

static char *read_text(const char *path, size_t *len) {
  size_t n = 0;
  char *t = (char *)SDL_LoadFile(path, &n);
  if (len) *len = n;
  return t;
}
// --- an arena a kernel (crash containment 5a) ---------------------------------------------------------------
// A kernel's programs get malloc, calloc, realloc, free and strdup from memory of their own (C2_add_symbol: the
// host's symbols come before C²'s C library; C²'s runtime, strings, arrays and maps, is C² source: the same).
// So a wild write lands in the kernel's memory, not the host's heap; nothing in it takes a lock a crash could
// leave taken; and it all goes with the kernel. It lives as long as the kernel (a reload keeps it: memory from
// malloc outlives a program, and [[persist]] globals carry pointers into it). After a crash the next program
// that compiles starts a fresh arena; the old one is frozen (its frees ignored, nothing more from it: it may be
// damaged) and kept for what [[persist]] carried, until the kernel goes. A cap: c2.arena_cap (512 MB).
// One thread: kernels are called from Lua's.
#define KARENA_CLASSES 13                           // (16 B .. 64 KB, powers of two; larger: a chunk of their own)
#define KARENA_CHUNK (1u << 20)
#define KARENA_MAGIC 0xA7E0C2u
typedef struct KArenaChunk { struct KArenaChunk *next, *prev; size_t size, used; } KArenaChunk;   // (its memory follows)
typedef struct { unsigned magic, cls; size_t size; } KArenaHdr;   // (before each block: 16 bytes, keeps it aligned)
typedef struct C2Arena {
  KArenaChunk *chunks, *big;                        // (bump chunks for the classes; one chunk an allocation over 64 KB)
  void *free_[KARENA_CLASSES];                      // (a class's freed blocks)
  size_t in_use, peak, mapped;
  bool frozen;
  struct C2Arena *next;                            // (a kernel's frozen list)
} C2Arena;
static size_t karena_cap = (size_t)512 << 20;
static C2Arena *karena_cur;                         // (the program running: kernel_call, kernel_compile set it)
typedef struct { uintptr_t lo, hi; C2Arena *a; } KArenaRange;
static KArenaRange *karena_ranges; static int karena_nranges, karena_capranges;   // (every chunk, sorted: who owns a pointer)
#ifdef _WIN32
#ifndef _WINDOWS_                                  // (no <windows.h> here: c2.c avoids it; these match it exactly)
__declspec(dllimport) void *__stdcall VirtualAlloc(void *at, size_t n, unsigned long type, unsigned long protect);
__declspec(dllimport) int __stdcall VirtualFree(void *at, size_t n, unsigned long type);
#endif
#ifndef MEM_COMMIT
#define MEM_COMMIT 0x1000
#define MEM_RESERVE 0x2000
#define MEM_RELEASE 0x8000
#define PAGE_READWRITE 0x04
#endif
#else
#include <sys/mman.h>
#endif
static void *karena_os_map(size_t n) {
#ifdef _WIN32
  return VirtualAlloc(NULL, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
  void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  return p == MAP_FAILED ? NULL : p;
#endif
}
static void karena_os_unmap(void *p, size_t n) {
#ifdef _WIN32
  (void)n; VirtualFree(p, 0, MEM_RELEASE);
#else
  munmap(p, n);
#endif
}
static int range_find(uintptr_t p) {               // -> the range holding p, -1 none
  int lo = 0, hi = karena_nranges - 1;
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    if (p < karena_ranges[m].lo) hi = m - 1;
    else if (p >= karena_ranges[m].hi) lo = m + 1;
    else return m;
  }
  return -1;
}
static bool range_add(void *base, size_t n, C2Arena *a) {
  if (karena_nranges == karena_capranges) {
    int c = karena_capranges ? karena_capranges * 2 : 64;
    KArenaRange *r = (KArenaRange *)realloc(karena_ranges, (size_t)c * sizeof *r);
    if (!r) return false;
    karena_ranges = r; karena_capranges = c;
  }
  uintptr_t lo = (uintptr_t)base;
  int i = karena_nranges;
  while (i > 0 && karena_ranges[i - 1].lo > lo) { karena_ranges[i] = karena_ranges[i - 1]; i--; }
  karena_ranges[i] = (KArenaRange){ lo, lo + n, a };
  karena_nranges++;
  return true;
}
static void range_drop(void *base) {
  int i = range_find((uintptr_t)base);
  if (i < 0) return;
  memmove(&karena_ranges[i], &karena_ranges[i + 1], (size_t)(karena_nranges - i - 1) * sizeof *karena_ranges);
  karena_nranges--;
}
static KArenaChunk *chunk_new(C2Arena *a, size_t n, KArenaChunk **list) {
  if (a->mapped + n > karena_cap + KARENA_CHUNK) return NULL;   // (the cap: NULL, as malloc says it)
  KArenaChunk *c = (KArenaChunk *)karena_os_map(n);
  if (!c) return NULL;
  if (!range_add(c, n, a)) { karena_os_unmap(c, n); return NULL; }
  c->size = n; c->used = sizeof *c; c->prev = NULL; c->next = *list;
  if (*list) (*list)->prev = c;
  *list = c;
  a->mapped += n;
  return c;
}
static void chunk_free(C2Arena *a, KArenaChunk *c, KArenaChunk **list) {
  if (c->prev) c->prev->next = c->next; else *list = c->next;
  if (c->next) c->next->prev = c->prev;
  a->mapped -= c->size;
  range_drop(c);
  karena_os_unmap(c, c->size);
}
static int karena_class(size_t n) { int c = 0; size_t s = 16; while (s < n) { s <<= 1; c++; } return c; }
static void *karena_alloc(C2Arena *a, size_t n) {
  if (n == 0) n = 1;
  if (n > karena_cap || a->in_use + n > karena_cap) { errno = ENOMEM; return NULL; }
  KArenaHdr *h;
  int cls = karena_class(n);
  if (cls >= KARENA_CLASSES) {                      // (big: a chunk of its own, given back on free)
    size_t total = sizeof(KArenaChunk) + sizeof(KArenaHdr) + n;
    KArenaChunk *c = chunk_new(a, total, &a->big);
    if (!c) { errno = ENOMEM; return NULL; }
    h = (KArenaHdr *)(c + 1);
  } else if (a->free_[cls]) {                      // (a freed block of its class)
    h = (KArenaHdr *)((char *)a->free_[cls] - sizeof(KArenaHdr));
    a->free_[cls] = *(void **)a->free_[cls];
  } else {
    size_t bs = sizeof(KArenaHdr) + ((size_t)16 << cls);
    KArenaChunk *c = a->chunks;
    if (!c || c->size - c->used < bs) c = chunk_new(a, KARENA_CHUNK, &a->chunks);
    if (!c) { errno = ENOMEM; return NULL; }
    h = (KArenaHdr *)((char *)c + c->used);
    c->used += bs;
  }
  h->magic = KARENA_MAGIC; h->cls = (unsigned)cls; h->size = n;
  a->in_use += n;
  if (a->in_use > a->peak) a->peak = a->in_use;
  return h + 1;
}
static C2Arena *karena_of(void *p) {                // -> the arena p is a block of, or NULL (libc's, or not a block)
  int i = range_find((uintptr_t)p);
  if (i < 0) return NULL;
  KArenaHdr *h = (KArenaHdr *)p - 1;
  if ((uintptr_t)h < karena_ranges[i].lo || h->magic != KARENA_MAGIC) return NULL;
  return karena_ranges[i].a;
}
static void karena_release(C2Arena *a, void *p) {
  KArenaHdr *h = (KArenaHdr *)p - 1;
  if (a->frozen) return;                           // (a crash's: maybe damaged, never written again)
  a->in_use -= h->size < a->in_use ? h->size : a->in_use;
  h->magic = 0;                                    // (a second free: not a block any more, ignored)
  if (h->cls >= KARENA_CLASSES) { chunk_free(a, (KArenaChunk *)h - 1, &a->big); return; }
  *(void **)p = a->free_[h->cls];
  a->free_[h->cls] = p;
}
static void karena_drop(C2Arena *a) {
  if (!a) return;
  while (a->chunks) chunk_free(a, a->chunks, &a->chunks);
  while (a->big) chunk_free(a, a->big, &a->big);
  free(a);
}
// the program's C library: from the arena running (no program running: libc's)
static void *k_malloc(size_t n) { return karena_cur && !karena_cur->frozen ? karena_alloc(karena_cur, n) : malloc(n); }
static void *k_calloc(size_t c, size_t n) {
  if (n && c > (size_t)-1 / n) { errno = ENOMEM; return NULL; }
  void *p = k_malloc(c * n);
  if (p) memset(p, 0, c * n);
  return p;
}
static void k_free(void *p) {
  if (!p) return;
  C2Arena *a = karena_of(p);
  if (a) karena_release(a, p);
  else free(p);                                    // (libc's: a pointer the host's C library gave)
}
static void *k_realloc(void *p, size_t n) {
  if (!p) return k_malloc(n);
  C2Arena *a = karena_of(p);
  if (!a) return realloc(p, n);
  KArenaHdr *h = (KArenaHdr *)p - 1;
  if (!a->frozen && h->cls < KARENA_CLASSES && n <= ((size_t)16 << h->cls)) {   // (it fits its block)
    a->in_use = a->in_use - h->size + n; h->size = n;
    if (a->in_use > a->peak) a->peak = a->in_use;
    return p;
  }
  size_t old = h->size;
  int i = range_find((uintptr_t)p);                // (a frozen block's size may be damaged: no further than its chunk)
  if (i >= 0 && (uintptr_t)p + old > karena_ranges[i].hi) old = karena_ranges[i].hi - (uintptr_t)p;
  void *q = k_malloc(n);
  if (!q) return NULL;
  memcpy(q, p, old < n ? old : n);
  karena_release(a, p);
  return q;
}
static char *k_strdup(const char *s) {
  size_t n = strlen(s) + 1;
  char *p = (char *)k_malloc(n);
  if (p) memcpy(p, s, n);
  return p;
}
static void kernel_arenas_drop(C2Kernel *k) {
  karena_drop(k->arena); k->arena = NULL;
  while (k->frozen) { C2Arena *n = k->frozen->next; karena_drop(k->frozen); k->frozen = n; }
}

// C²'s compiler recurses deeply (an expression's parse: ~600 KB of stack with gcc -O2, more unoptimized; C²'s own
// build links with an 8 MB stack). A thread's or Windows' default (1 MB) overflows at load: each compile runs on a
// thread of its own with 16 MB, the caller waiting (one compile at a time: as before, nothing else runs meanwhile).
typedef struct { C2 *c2; const char *name, *text, *res; } CompileJob;
static int compile_thread(void *ud) { CompileJob *j = (CompileJob *)ud; j->res = C2_compile(j->c2, j->name, j->text); return 0; }
static const char *compile_big(C2 *c2, const char *name, const char *text) {
  CompileJob j = { c2, name, text, NULL };
  SDL_PropertiesID p = SDL_CreateProperties();
  SDL_SetPointerProperty(p, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)compile_thread);
  SDL_SetStringProperty(p, SDL_PROP_THREAD_CREATE_NAME_STRING, "c2 compile");
  SDL_SetPointerProperty(p, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, &j);
  SDL_SetNumberProperty(p, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, (Sint64)16 << 20);
  SDL_Thread *t = SDL_CreateThreadWithProperties(p);
  SDL_DestroyProperties(p);
  if (!t) return C2_compile(c2, name, text);       // (no thread: here, on this stack)
  SDL_WaitThread(t, NULL);
  return j.res;
}
// the probe's view into C² values (2026-12): a .c2 kernel compiled with debug on also gets, for each struct its source
// defines, `__c2lua_t_NAME()` returning reflect(NAME): the probe shows a struct (or a pointer to one) member by member
static int src_types(const char *t, char names[][64], int max) {   // its structs' names (struct X {, } X; after a typedef)
  int n = 0, depth = 0;
  size_t i = 0, len = strlen(t);
  char w[64], prev[64] = "";
  bool typedef_body = false;
  while (i < len && n < max) {
    char c = t[i];
    if (c == '/' && t[i + 1] == '/') { while (i < len && t[i] != '\n') i++; continue; }
    if (c == '/' && t[i + 1] == '*') { const char *e = strstr(t + i + 2, "*/"); i = e ? (size_t)(e - t) + 2 : len; continue; }
    if (c == '"' || c == '\'') { char q = c; i++; while (i < len && t[i] != q) { if (t[i] == '\\') i++; i++; } i++; continue; }
    if (c == '#') { while (i < len && t[i] != '\n') { if (t[i] == '\\') i++; i++; } continue; }
    if (is_id0(c)) {
      size_t a = i;
      while (i < len && is_id(t[i])) i++;
      SDL_snprintf(w, sizeof w, "%.*s", (int)(i - a) < 63 ? (int)(i - a) : 63, t + a);
      if (depth == 0 && (!strcmp(prev, "struct") || !strcmp(prev, "union"))) {
        size_t j = i;
        while (j < len && (t[j] == ' ' || t[j] == '\t' || t[j] == '\n' || t[j] == '\r')) j++;
        if (t[j] == '{') { bool dup = false; for (int q = 0; q < n; q++) dup = dup || !strcmp(names[q], w); if (!dup) SDL_strlcpy(names[n++], w, 64); }
      }
      if (depth == 0 && !strcmp(w, "typedef")) typedef_body = true;
      if (depth == 0 && !strcmp(prev, "}") && typedef_body) {   // (typedef struct { ... } Name;)
        bool dup = false; for (int q = 0; q < n; q++) dup = dup || !strcmp(names[q], w);
        if (!dup) SDL_strlcpy(names[n++], w, 64);
        typedef_body = false;
      }
      SDL_strlcpy(prev, w, sizeof prev);
      continue;
    }
    if (c == '{') depth++;
    else if (c == '}') { if (depth > 0) depth--; if (depth == 0) SDL_strlcpy(prev, "}", sizeof prev); }
    else if (c == ';' && depth == 0) typedef_body = false;
    if (!(c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '}')) { if (c != '{') prev[0] = 0; }
    i++;
  }
  return n;
}
static void types_code(SBuf *b, char names[][64], int n) {
  for (int i = 0; i < n; i++) sb_fmt(b, "const void *__c2lua_t_%s(void) { return reflect(%s); }\n", names[i], names[i]);
}
static bool kernel_compile(C2Kernel *k, const char *name, const char *text) {   // -> took
  C2Export *ex; char *skipped;
  int nex = src_exports(text, &ex, &skipped);
  SBuf src = { 0 };
  sb_put(&src, text);
  exports_code(&src, ex, nex);
  static char tnames[64][64];                      // (with debug on, a .c2's structs: reflect(T) for the probe)
  size_t nl = strlen(name);
  int ntn = k->debug && nl > 3 && !strcmp(name + nl - 3, ".c2") ? src_types(text, tnames, 64) : 0;
  size_t plain = src.n;                            // (the source and its calls, without the types' accessors)
  if (ntn) types_code(&src, tnames, ntn);
  C2Arena *was = karena_cur, *fresh = NULL;         // (its initializers' malloc: the kernel's arena; after a crash: a fresh one)
  if (!k->up && (!k->arena || k->crash)) fresh = (C2Arena *)calloc(1, sizeof(C2Arena));   // (C²'s own arena: C² does this)
  karena_cur = k->up ? NULL : fresh ? fresh : k->arena;
  const char *e = src.s ? compile_big(k->c2, name, src.s) : "out of memory";
  if (ntn && e && *e && src.s) {                   // (a type reflect can't take: compiled without them, the probe shows less)
    src.s[plain] = 0;
    ntn = 0;
    e = compile_big(k->c2, name, src.s);
  }
  SDL_free(src.s);
  SDL_free(k->err); k->err = NULL;
  if (e && *e && strstr(e, "(c2 lua calls)")) {   // (C² says where it saw the error: the source's last one, past
    const char *e2 = compile_big(k->c2, name, text);  //  its end, is in the calls; the source alone says it in its own lines)
    if (e2 && *e2) e = e2;
  }
  karena_cur = was;
  if (e && *e) {
    k->err = SDL_strdup(e); SDL_free(ex); SDL_free(skipped);
    if (fresh && fresh != k->arena) karena_drop(fresh);   // (nothing took: the program running keeps its own)
    return false;
  }
  if (fresh) {                                     // (took: the fresh arena is the kernel's; a crashed one's frozen)
    if (k->arena) { k->arena->frozen = true; k->arena->next = k->frozen; k->frozen = k->arena; }
    k->arena = fresh;
  }
  k->ntypes = 0; k->nltype = 0;                    // (its structs' reflect, found again; its locals' types asked again)
  for (int i = 0; i < ntn; i++) {
    char w[96];
    SDL_snprintf(w, sizeof w, "__c2lua_t_%s", tnames[i]);
    const void *(*f)(void) = (const void *(*)(void))C2_get(k->c2, w);
    const c2type *t = f ? (const c2type *)f() : NULL;
    if (t && k->ntypes < 64) { SDL_strlcpy(k->types[k->ntypes].name, tnames[i], 64); k->types[k->ntypes].t = t; k->ntypes++; }
  }
  SDL_free(k->code); k->code = SDL_strdup(text);
  for (int i = 0; i < nex; i++) {                  // (the old program's addresses are gone: all found again)
    char w[80];
    SDL_snprintf(w, sizeof w, "__c2lua_%s", ex[i].name);
    ex[i].fn = (void (*)(const c2slot *, c2slot *))C2_get(k->c2, w);
  }
  SDL_free(k->ex); SDL_free(k->skipped);
  k->ex = ex; k->nex = nex; k->skipped = skipped;
  SDL_free(k->crash); k->crash = NULL;             // (a new program: the crash was the old one's)
  SDL_strlcpy(k->name, name, sizeof k->name);
  k->ver++;
  if (k->up && C2_arena_used(k->c2) > k->peak) k->peak = C2_arena_used(k->c2);
  c2lua_probe_reset();                             // (its files' names: new strings)
  return true;
}
static Sint64 file_mtime(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) ? pi.modify_time : 0; }
static void kernel_watch(C2Kernel *k) {            // (at a call: the file changed? compiled again)
  if (!k->path[0] || k->paused) return;           // (a call stopped at a breakpoint runs its code: after it)
  Uint64 now = SDL_GetTicks();
  if (now - k->checked < 500) return;
  k->checked = now;
  Sint64 m = file_mtime(k->path);
  if (!m || m == k->mtime) return;
  k->mtime = m;
  char *t = read_text(k->path, NULL);
  if (!t) return;
  bool ok = kernel_compile(k, k->path, t);
  if (!ok && !c2lua_report) fprintf(stderr, "c2: %s: kept the last that compiled:\n%s\n", k->path, k->err);
  if (c2lua_report) c2lua_report(k->path, k->ver, ok ? NULL : k->err);
  SDL_free(t);
}
static void root_find(void) {                      // (not given: editor/3rd/c2 here, or beside the exe)
  if (c2lua_root[0]) return;
  const char *at[2] = { "./", SDL_GetBasePath() };
  for (int i = 0; i < 2; i++) {
    char probe[1200];
    if (!at[i]) continue;
    SDL_snprintf(probe, sizeof probe, "%seditor/3rd/c2/runtime/reflect.c2", at[i]);
    if (SDL_GetPathInfo(probe, NULL)) { SDL_snprintf(c2lua_root, sizeof c2lua_root, "%seditor/3rd/c2", at[i]); return; }
  }
}
static void rp_register(C2 *c2, int own_arena);
static C2Kernel *kernel_new(lua_State *L) {
  root_find();
  C2Kernel *k = (C2Kernel *)lua_newuserdatauv(L, sizeof *k, 0);
  SDL_zerop(k);
  luaL_setmetatable(L, C2KERNEL);
  k->c2 = C2_new();
  if (c2lua_root[0]) C2_include_dir(k->c2, c2lua_root);
  C2_sandbox(k->c2, 1);                            // (no files written, no programs started: a kernel computes)
  C2_set_debug(k->c2, c2lua_debug);                // (a call stack kept: a crash says where)
  k->debug = c2lua_debug;
  k->up = C2_set_arena(k->c2, 1, karena_cap);     // (C²'s arena: 8 instances at most; past them, Replay's own)
  rp_register(k->c2, !k->up);                      // (the rp_* functions, replay.c2's folder)
  return k;
}
static int l_load(lua_State *L) {                  // c2.load(path) -> kernel | nil, errors
  const char *path = luaL_checkstring(L, 1);
  char *t = read_text(path, NULL);
  if (!t) { lua_pushnil(L); lua_pushfstring(L, "c2.load: can't read %s", path); return 2; }
  C2Kernel *k = kernel_new(L);
  SDL_strlcpy(k->path, path, sizeof k->path);
  k->mtime = file_mtime(path); k->checked = SDL_GetTicks();
  bool ok = kernel_compile(k, path, t);
  SDL_free(t);
  if (!ok) { lua_pushnil(L); lua_pushstring(L, k->err); return 2; }
  return 1;
}
static int l_compile(lua_State *L) {               // c2.compile(text [, name]) -> kernel | nil, errors (not reloaded)
  const char *text = luaL_checkstring(L, 1), *name = luaL_optstring(L, 2, "(text)");
  C2Kernel *k = kernel_new(L);
  k->src = SDL_strdup(text);                       // (kept: compiled again with debug on when its graph is probed)
  if (!kernel_compile(k, name, text)) { lua_pushnil(L); lua_pushstring(L, k->err); return 2; }
  return 1;
}
// the crash guard ---------------------------------------------------------------------------------------------
// A kernel that crashes (a bad memory access, a division by zero, a stack overflow, an illegal instruction,
// abort()) doesn't take the host down: C²'s C2_guard (c2.h, "crash containment") catches it, the call abandoned
// where it was (no defers run), and Lua gets an error saying how and where (the kernel's call stack, compiled with
// C2_set_debug); the kernel refuses calls until a compile takes (its file saved again, k:reload()). What the crash
// may have written over (a wild pointer) stays written: the guard saves the host from the fault, not from the bad
// writes before it (the kernel's arena keeps them in its own memory). Linux / macOS: signals on a stack of their
// own; Windows x64: a vectored handler (C²'s). Its message, as Replay says it: "file:line: f() crashed: what; ...".
typedef struct { void (*fn)(const c2slot *, c2slot *); const c2slot *a; c2slot *r; } GuardCall;
static void guard_thunk(void *ud) { GuardCall *c = (GuardCall *)ud; c->fn(c->a, c->r); }
static void guard_what(const char *g, char *what, size_t wn, const char **trace) {   // C2_guard's message -> what, its frames
  SDL_strlcpy(what, "a fault", wn);
  *trace = "";
  const char *p = strstr(g, "script crashed (");
  if (!p) return;
  p += 16;
  const char *e = strstr(p, "); call stack");
  if (!e) e = strstr(p, ")\n");
  if (!e) return;
  char w[160];
  SDL_snprintf(w, sizeof w, "%.*s", (int)(e - p) < 159 ? (int)(e - p) : 159, p);
  const char *t = w;
  if (!strncmp(w, "SIG", 3) && strstr(w, ", ")) t = strstr(w, ", ") + 2;   // ("SIGSEGV, a bad memory access": the words)
  if (!strcmp(w, "SIGILL")) t = "an illegal instruction";
  else if (!strcmp(w, "SIGBUS")) t = "a bad memory access (bus error)";
  else if (!strcmp(t, "an arithmetic error")) t = "an arithmetic error (a division by zero?)";
  SDL_strlcpy(what, t, wn);
  const char *f = strstr(e, "innermost first:\n");
  if (f && !strstr(f, "(none: not compiled")) *trace = f + 17;
}

// replay's C² API (rp_*: docs/C_GAMES.md) -------------------------------------------------------------------
// The host functions a C² game calls (runtime/c2/replay.c2 declares them: #import "replay"). A Lua table passed to a
// kernel's pointer parameter becomes a handle (the world, a node): an index into this call's handle list, valid
// until the outermost kernel call returns. Fields are read and written in the node's components directly
// ("transform.y", "held.w", "text[0]": 0-based); what needs the world (a node by path, a spawn, a query) goes
// through runtime/cgame.lua's helpers (registry "c2.rp.lua"), protected: a failure never unwinds through compiled
// code, its message is kept and raised in Lua when the kernel returns.
typedef struct rp_handle rp_handle;
static lua_State *rp_L;                            // (the Lua state of the kernel call running)
static int rp_depth, rp_added;                     // (nested kernel calls; a component made by a set: w:refresh() after)
static char rp_err[600];                           // (the first failure of this call)
static const char *rp_kernel_name = "";            // (the running kernel's name: rp_system's leaves say it)
static void rp_fail(const char *fmt, const char *a) {
  if (!rp_err[0]) SDL_snprintf(rp_err, sizeof rp_err, fmt, a ? a : "");
}
static void rp_handles(lua_State *L) {             // pushes the handle list (made when missing)
  if (lua_getfield(L, LUA_REGISTRYINDEX, "c2.rp.h") != LUA_TTABLE) {
    lua_pop(L, 1); lua_newtable(L); lua_pushvalue(L, -1); lua_setfield(L, LUA_REGISTRYINDEX, "c2.rp.h");
  }
}
static void *rp_push_handle(lua_State *L, int idx) {   // the value at idx into the list -> its handle
  idx = lua_absindex(L, idx);
  rp_handles(L);
  lua_Integer n = (lua_Integer)lua_rawlen(L, -1) + 1;
  lua_pushvalue(L, idx); lua_rawseti(L, -2, n);
  lua_pop(L, 1);
  return (void *)(intptr_t)n;
}
static bool rp_get_handle(lua_State *L, const void *h) {   // pushes the handle's value -> found
  intptr_t i = (intptr_t)h;
  if (i <= 0) { lua_pushnil(L); return false; }
  rp_handles(L);
  lua_rawgeti(L, -1, (lua_Integer)i);
  lua_remove(L, -2);
  return !lua_isnil(L, -1);
}
static void rp_reset(lua_State *L) { lua_pushnil(L); lua_setfield(L, LUA_REGISTRYINDEX, "c2.rp.h"); }
// a field of a node's components: leaves the table holding it and its key on the stack (2 values) -> ok. Read and
// written with their metamethods: a node's components and a typed one are proxies (columns.h), not plain tables
// create: missing tables made on the way (a new component: rp_added)
static bool rp_field(lua_State *L, const void *node, const char *field, bool create) {
  if (!rp_get_handle(L, node)) { lua_pop(L, 1); return false; }
  lua_getfield(L, -1, "c");                        // (a node: its components, n.c)
  lua_remove(L, -2);
  if (!lua_istable(L, -1)) { lua_pop(L, 1); return false; }
  const char *p = field;
  bool top = true;
  for (;;) {
    char seg[128]; size_t n = 0;
    lua_Integer idx = 0; bool isidx = false;
    if (*p == '[') {                               // (text[0]: an index, 0-based)
      p++;
      while (*p >= '0' && *p <= '9') idx = idx * 10 + (*p++ - '0');
      if (*p != ']') { lua_pop(L, 1); return false; }
      p++; isidx = true; idx++;
    } else {
      while (*p && *p != '.' && *p != '[' && n + 1 < sizeof seg) seg[n++] = *p++;
      seg[n] = 0;
      if (!n) { lua_pop(L, 1); return false; }
    }
    if (*p == '.') p++;
    if (isidx) lua_pushinteger(L, idx); else lua_pushstring(L, seg);   // [tbl, key]
    if (!*p) return true;                          // (the last: the table and its key)
    lua_pushvalue(L, -1); lua_gettable(L, -3);       // [tbl, key, sub]
    if (!lua_istable(L, -1)) {
      if (!create || !lua_isnil(L, -1)) { lua_pop(L, 3); return false; }
      lua_pop(L, 1); lua_newtable(L);              // [tbl, key, new]
      lua_pushvalue(L, -2); lua_pushvalue(L, -2); lua_settable(L, -5);
      if (top) rp_added = 1;
    }
    lua_remove(L, -2); lua_remove(L, -2);          // [sub]
    top = false;
  }
}
static bool rp_read(const void *n, const char *f) {   // pushes the field's value (nil: none) -> found
  lua_State *L = rp_L;
  if (!L || !rp_field(L, n, f, false)) { if (L) lua_pushnil(L); return false; }
  lua_gettable(L, -2); lua_remove(L, -2);
  return !lua_isnil(L, -1);
}
static bool rp_has(const void *n, const char *f) { bool ok = rp_read(n, f); lua_pop(rp_L, 1); return ok; }
static double rp_num(const void *n, const char *f) {
  if (!rp_L) return 0;
  rp_read(n, f);
  double v = lua_type(rp_L, -1) == LUA_TNUMBER ? lua_tonumber(rp_L, -1) : 0;
  lua_pop(rp_L, 1);
  return v;
}
static long long rp_int(const void *n, const char *f) {
  if (!rp_L) return 0;
  rp_read(n, f);
  long long v = 0;
  if (lua_type(rp_L, -1) == LUA_TNUMBER) v = lua_isinteger(rp_L, -1) ? (long long)lua_tointeger(rp_L, -1) : (long long)lua_tonumber(rp_L, -1);
  lua_pop(rp_L, 1);
  return v;
}
static bool rp_bool(const void *n, const char *f) {   // (Lua's truth: nil and false are false, the rest true)
  if (!rp_L) return false;
  rp_read(n, f);
  bool v = lua_toboolean(rp_L, -1);
  lua_pop(rp_L, 1);
  return v;
}
static const char *rp_str(const void *n, const char *f) {   // ("" when it isn't a string; kept until the call returns)
  if (!rp_L) return "";
  rp_read(n, f);
  const char *s = "";
  if (lua_type(rp_L, -1) == LUA_TSTRING) { s = lua_tostring(rp_L, -1); rp_push_handle(rp_L, -1); }
  lua_pop(rp_L, 1);
  return s;
}
static int rp_count(const void *n, const char *f) {
  if (!rp_L) return 0;
  rp_read(n, f);
  int c = lua_istable(rp_L, -1) ? (int)luaL_len(rp_L, -1) : 0;
  lua_pop(rp_L, 1);
  return c;
}
static void rp_write(const void *n, const char *f) {   // the value on top into the field (popped)
  lua_State *L = rp_L;
  if (!rp_field(L, n, f, true)) { lua_pop(L, 1); rp_fail("rp: can't set %s", f); return; }
  lua_rotate(L, -3, -1);                           // ([v, tbl, key] -> [tbl, key, v])
  if (lua_isnil(L, -1)) { lua_settable(L, -3); lua_pop(L, 1); return; }
  lua_pushvalue(L, -2); lua_gettable(L, -4);         // [tbl, key, v, old]
  bool fresh = lua_isnil(L, -1);
  lua_pop(L, 1);
  lua_settable(L, -3);
  lua_pop(L, 1);
  if (fresh && !strchr(f, '.') && !strchr(f, '[')) rp_added = 1;   // (a new component)
}
static void rp_set_num(const void *n, const char *f, double v) { if (rp_L) { lua_pushnumber(rp_L, v); rp_write(n, f); } }
static void rp_set_int(const void *n, const char *f, long long v) { if (rp_L) { lua_pushinteger(rp_L, (lua_Integer)v); rp_write(n, f); } }
static void rp_set_bool(const void *n, const char *f, bool v) { if (rp_L) { lua_pushboolean(rp_L, v); rp_write(n, f); } }
static void rp_set_str(const void *n, const char *f, const char *v) { if (rp_L) { lua_pushstring(rp_L, v ? v : ""); rp_write(n, f); } }
static void rp_unset(const void *n, const char *f) { if (rp_L) { lua_pushnil(rp_L); rp_write(n, f); } }
// runtime/cgame.lua's helper `name`, called protected with the arguments pushed (nargs), nres results -> ok
static bool rp_lua(const char *name, int nargs, int nres) {
  lua_State *L = rp_L;
  if (lua_getfield(L, LUA_REGISTRYINDEX, "c2.rp.lua") != LUA_TTABLE || lua_getfield(L, -1, name) != LUA_TFUNCTION) {
    lua_pop(L, 2 + nargs); rp_fail("rp: %s: runtime/cgame.lua isn't loaded", name);
    for (int i = 0; i < nres; i++) lua_pushnil(L);
    return false;
  }
  lua_remove(L, -2);
  lua_insert(L, -1 - nargs);
  if (lua_pcall(L, nargs, nres, 0) != 0) {
    rp_fail("%s", lua_tostring(L, -1)); lua_pop(L, 1);
    for (int i = 0; i < nres; i++) lua_pushnil(L);
    return false;
  }
  return true;
}
static void *rp_node_result(void) {                // the helper's result: a handle, or NULL
  void *h = lua_isnil(rp_L, -1) ? NULL : rp_push_handle(rp_L, -1);
  lua_pop(rp_L, 1);
  return h;
}
static void *rp_node_at(const void *w, const char *path) {
  if (!rp_L) return NULL;
  rp_get_handle(rp_L, w); lua_pushstring(rp_L, path);
  rp_lua("node", 2, 1);
  return rp_node_result();
}
static void *rp_spawn(const void *w, const char *path, const char *data) {
  if (!rp_L) return NULL;
  rp_get_handle(rp_L, w); lua_pushstring(rp_L, path); if (data) lua_pushstring(rp_L, data); else lua_pushnil(rp_L);
  rp_lua("spawn", 3, 1);
  return rp_node_result();
}
static void rp_remove(const void *w, const char *path) {
  if (!rp_L) return;
  rp_get_handle(rp_L, w); lua_pushstring(rp_L, path);
  rp_lua("remove", 2, 0);
}
static void rp_system(const void *w, const char *name, const char *requires) {
  if (!rp_L) return;
  rp_get_handle(rp_L, w); lua_pushstring(rp_L, rp_kernel_name); lua_pushstring(rp_L, name); lua_pushstring(rp_L, requires ? requires : "");
  rp_lua("system", 4, 0);
}
static int rp_list(const char *helper, const void *w, const char *what, void **out, int max) {   // a query's nodes -> how many
  if (!rp_L) return 0;
  rp_get_handle(rp_L, w); lua_pushstring(rp_L, what);
  rp_lua(helper, 2, 1);
  int n = 0;
  if (lua_istable(rp_L, -1)) {
    int c = (int)lua_rawlen(rp_L, -1);
    for (int i = 1; i <= c && n < max; i++) { lua_rawgeti(rp_L, -1, i); out[n++] = rp_push_handle(rp_L, -1); lua_pop(rp_L, 1); }
  }
  lua_pop(rp_L, 1);
  return n;
}
static int rp_query(const void *w, const char *components, void **out, int max) { return rp_list("query", w, components, out, max); }
static int rp_select(const void *w, const char *pattern, void **out, int max) { return rp_list("select", w, pattern, out, max); }
static int rp_children(const void *w, const void *n, void **out, int max) {
  if (!rp_L || !rp_get_handle(rp_L, n)) { if (rp_L) lua_pop(rp_L, 1); return 0; }
  lua_getfield(rp_L, -1, "path"); lua_remove(rp_L, -2);
  const char *p = lua_tostring(rp_L, -1);
  char path[1024]; SDL_strlcpy(path, p ? p : "/", sizeof path);
  lua_pop(rp_L, 1);
  return rp_list("children", w, path, out, max);
}
static const char *rp_path(const void *n) {
  if (!rp_L || !rp_get_handle(rp_L, n)) { if (rp_L) lua_pop(rp_L, 1); return ""; }
  lua_getfield(rp_L, -1, "path"); lua_remove(rp_L, -2);
  const char *s = lua_type(rp_L, -1) == LUA_TSTRING ? lua_tostring(rp_L, -1) : "";
  if (*s) rp_push_handle(rp_L, -1);
  lua_pop(rp_L, 1);
  return s;
}
static bool rp_player(const void *w, int player) {
  if (!rp_L) return false;
  rp_get_handle(rp_L, w); lua_pushinteger(rp_L, player);
  rp_lua("player", 2, 1);
  bool in = lua_toboolean(rp_L, -1);
  lua_pop(rp_L, 1);
  return in;
}
static double rp_time(const void *w) {
  if (!rp_L || !rp_get_handle(rp_L, w)) { if (rp_L) lua_pop(rp_L, 1); return 0; }
  lua_getfield(rp_L, -1, "time");
  double t = lua_tonumber(rp_L, -1);
  lua_pop(rp_L, 2);
  return t;
}
static void rp_log(const void *w, const char *text) {
  if (!rp_L) return;
  rp_get_handle(rp_L, w); lua_pushstring(rp_L, text ? text : "");
  rp_lua("log", 2, 0);
}
// online (net.lua: a world in a session has w.net, w.peer); offline: not online, the peer 0, everything ours
static bool rp_online(const void *w) {
  if (!rp_L) return false;
  rp_get_handle(rp_L, w); rp_lua("online", 1, 1);
  bool on = lua_toboolean(rp_L, -1); lua_pop(rp_L, 1);
  return on;
}
static int rp_peer(const void *w) {
  if (!rp_L) return 0;
  rp_get_handle(rp_L, w); rp_lua("peer", 1, 1);
  int p = (int)lua_tointeger(rp_L, -1); lua_pop(rp_L, 1);
  return p;
}
static bool rp_owns(const void *w, const char *path) {
  if (!rp_L) return true;
  rp_get_handle(rp_L, w); lua_pushstring(rp_L, path ? path : "");
  rp_lua("owns", 2, 1);
  bool own = lua_toboolean(rp_L, -1); lua_pop(rp_L, 1);
  return own;
}
static double rp_net_now(const void *w) {
  if (!rp_L) return 0;
  rp_get_handle(rp_L, w); rp_lua("now", 1, 1);
  double t = lua_tonumber(rp_L, -1); lua_pop(rp_L, 1);
  return t;
}
static void *rp_as_seen(const void *w, const char *path, double t, const char *ours) {
  if (!rp_L) return NULL;
  rp_get_handle(rp_L, w); lua_pushstring(rp_L, path ? path : ""); lua_pushnumber(rp_L, t); lua_pushstring(rp_L, ours ? ours : "");
  rp_lua("as_seen", 4, 1);
  return rp_node_result();
}
// typed views (rp_get: replay.c2): a component as the game's C struct, read once (its fields by name, through the
// type's reflection), written back once when the outermost call returns (only the fields that changed: the
// rest keep their Lua type, a missing one stays missing). A crash: nothing written back.
typedef struct { void *mem, *orig; const c2type *t; intptr_t node; char comp[64]; } rp_view;
static rp_view rp_views[64];
static int rp_nviews;
static bool rp_num_kind(const c2type *t) {
  return t && (t->kind == C2_BOOL || t->kind == C2_CHAR || t->kind == C2_INT || t->kind == C2_UINT || t->kind == C2_ENUM || t->kind == C2_FLOAT);
}
static void rp_read_value(lua_State *L, void *p, const c2type *t) {   // the value on top into p (not popped)
  switch (t->kind) {
  case C2_BOOL: *(bool *)p = lua_toboolean(L, -1); break;
  case C2_FLOAT: { double v = lua_tonumber(L, -1); if (t->size == 4) *(float *)p = (float)v; else *(double *)p = v; break; }
  case C2_CHAR: case C2_INT: case C2_UINT: case C2_ENUM: {
    long long v = lua_isinteger(L, -1) ? (long long)lua_tointeger(L, -1) : (long long)lua_tonumber(L, -1);
    if (t->size == 1) *(int8_t *)p = (int8_t)v; else if (t->size == 2) *(int16_t *)p = (int16_t)v;
    else if (t->size == 4) *(int32_t *)p = (int32_t)v; else *(int64_t *)p = (int64_t)v;
    break;
  }
  case C2_PTR:                                     // (const char *: Lua's string, kept until the call returns)
    if (t->of && t->of->kind == C2_CHAR && lua_type(L, -1) == LUA_TSTRING) { *(const char **)p = lua_tostring(L, -1); rp_push_handle(L, -1); }
    break;
  case C2_ARRAY:
    if (lua_istable(L, -1) && t->of && t->of->size > 0)
      for (int i = 0; i < t->count; i++) { lua_geti(L, -1, i + 1); rp_read_value(L, (char *)p + (size_t)i * t->of->size, t->of); lua_pop(L, 1); }
    break;
  case C2_STRUCT:
    if (lua_istable(L, -1))
      for (int i = 0; i < t->count; i++) {
        const c2field *f = &t->fields[i];
        if (!f->type || f->bits || (f->flags & C2_SKIP)) continue;
        lua_getfield(L, -1, f->key ? f->key : f->name);
        rp_read_value(L, (char *)p + f->offset, f->type);
        lua_pop(L, 1);
      }
    break;
  default: break;
  }
}
static void rp_push_value(lua_State *L, const void *p, const c2type *t) {   // a number, a boolean, a string
  switch (t->kind) {
  case C2_BOOL: lua_pushboolean(L, *(const bool *)p); break;
  case C2_FLOAT: lua_pushnumber(L, t->size == 4 ? (double)*(const float *)p : *(const double *)p); break;
  case C2_UINT:
    lua_pushinteger(L, t->size == 1 ? (lua_Integer)*(const uint8_t *)p : t->size == 2 ? (lua_Integer)*(const uint16_t *)p :
                       t->size == 4 ? (lua_Integer)*(const uint32_t *)p : (lua_Integer)*(const uint64_t *)p);
    break;
  case C2_CHAR: case C2_INT: case C2_ENUM:
    lua_pushinteger(L, t->size == 1 ? (lua_Integer)*(const int8_t *)p : t->size == 2 ? (lua_Integer)*(const int16_t *)p :
                       t->size == 4 ? (lua_Integer)*(const int32_t *)p : (lua_Integer)*(const int64_t *)p);
    break;
  case C2_PTR: { const char *s = *(const char *const *)p; if (s) lua_pushstring(L, s); else lua_pushnil(L); break; }
  default: lua_pushnil(L); break;
  }
}
// what changed (mem against orig) into the table on top, its sub-tables made when missing
static void rp_write_value(lua_State *L, const void *mem, const void *orig, const c2type *t, int key_is_int, lua_Integer ik, const char *sk);
static void rp_write_fields(lua_State *L, const void *mem, const void *orig, const c2type *t) {
  if (t->kind == C2_STRUCT)
    for (int i = 0; i < t->count; i++) {
      const c2field *f = &t->fields[i];
      if (!f->type || f->bits || (f->flags & C2_SKIP)) continue;
      rp_write_value(L, (const char *)mem + f->offset, (const char *)orig + f->offset, f->type, 0, 0, f->key ? f->key : f->name);
    }
  else if (t->kind == C2_ARRAY && t->of)
    for (int i = 0; i < t->count; i++)
      rp_write_value(L, (const char *)mem + (size_t)i * t->of->size, (const char *)orig + (size_t)i * t->of->size, t->of, 1, i + 1, NULL);
}
static void rp_write_value(lua_State *L, const void *mem, const void *orig, const c2type *t, int key_is_int, lua_Integer ik, const char *sk) {
  if (!memcmp(mem, orig, (size_t)t->size)) return;   // (unchanged: left as it is)
  if (key_is_int) lua_pushinteger(L, ik); else lua_pushstring(L, sk);
  if (t->kind == C2_STRUCT || t->kind == C2_ARRAY) {
    lua_pushvalue(L, -1); lua_gettable(L, -3);
    if (!lua_istable(L, -1)) { lua_pop(L, 1); lua_newtable(L); lua_pushvalue(L, -2); lua_pushvalue(L, -2); lua_settable(L, -5); }
    rp_write_fields(L, mem, orig, t);
    lua_pop(L, 2);
    return;
  }
  if (!rp_num_kind(t) && t->kind != C2_PTR) { lua_pop(L, 1); return; }
  rp_push_value(L, mem, t);
  lua_settable(L, -3);
}
static void *rp_view_(const void *n, const char *comp, const c2type *t) {   // rp_get(n, T), rp_get_as, rp_node_view
  if (!comp) comp = "";
  static char zero[4096];                          // (a failure: zeros to read, nothing written)
  if (!rp_L || !t || t->kind != C2_STRUCT || t->size > (int)sizeof zero) { rp_fail("rp_get: %s: not a struct with a reflection", comp); return zero; }
  for (int i = 0; i < rp_nviews; i++)              // (the same component twice in a call: the same view)
    if (rp_views[i].node == (intptr_t)n && rp_views[i].t == t && !strcmp(rp_views[i].comp, comp)) return rp_views[i].mem;
  if (rp_nviews >= (int)(sizeof rp_views / sizeof rp_views[0])) { rp_fail("rp_get: %s: more than 64 views in one call", comp); return zero; }
  rp_view *v = &rp_views[rp_nviews];
  v->mem = calloc(1, (size_t)t->size); v->orig = malloc((size_t)t->size);
  if (!v->mem || !v->orig) { free(v->mem); free(v->orig); rp_fail("rp_get: %s: out of memory", comp); return zero; }
  v->t = t; v->node = (intptr_t)n;
  SDL_strlcpy(v->comp, comp, sizeof v->comp);
  if (rp_get_handle(rp_L, n)) {
    lua_getfield(rp_L, -1, "c");
    if (lua_istable(rp_L, -1)) {
      if (comp[0]) { lua_getfield(rp_L, -1, comp); rp_read_value(rp_L, v->mem, t); lua_pop(rp_L, 1); }
      else rp_read_value(rp_L, v->mem, t);         // ("": the node's components themselves, a field each)
    }
    lua_pop(rp_L, 1);
  }
  lua_pop(rp_L, 1);
  memcpy(v->orig, v->mem, (size_t)t->size);
  rp_nviews++;
  return v->mem;
}
static void rp_views_end(lua_State *L, bool write) {   // the outermost call returned: what changed, written back
  for (int i = 0; i < rp_nviews; i++) {
    rp_view *v = &rp_views[i];
    if (write && memcmp(v->mem, v->orig, (size_t)v->t->size)) {
      if (rp_get_handle(L, (const void *)v->node)) {
        lua_getfield(L, -1, "c");
        if (lua_istable(L, -1)) {
          if (!v->comp[0]) lua_pushvalue(L, -1);   // ("": the node's components themselves)
          else lua_getfield(L, -1, v->comp);
          if (!lua_istable(L, -1)) {               // (a new component: made, the systems told)
            lua_pop(L, 1); lua_newtable(L); lua_pushvalue(L, -1); lua_setfield(L, -3, v->comp);
            rp_added = 1;
          }
          rp_write_fields(L, v->mem, v->orig, v->t);
          lua_pop(L, 1);
        }
        lua_pop(L, 1);
      }
      lua_pop(L, 1);
    }
    free(v->mem); free(v->orig);
  }
  rp_nviews = 0;
}

static const struct { const char *name; void *fn; } RP_FUNCS[] = {
  { "rp_node_at", (void *)rp_node_at }, { "rp_spawn", (void *)rp_spawn }, { "rp_remove", (void *)rp_remove },
  { "rp_system", (void *)rp_system }, { "rp_has", (void *)rp_has }, { "rp_num", (void *)rp_num },
  { "rp_int", (void *)rp_int }, { "rp_bool", (void *)rp_bool }, { "rp_str", (void *)rp_str },
  { "rp_count", (void *)rp_count }, { "rp_set_num", (void *)rp_set_num }, { "rp_set_int", (void *)rp_set_int },
  { "rp_set_bool", (void *)rp_set_bool }, { "rp_set_str", (void *)rp_set_str }, { "rp_unset", (void *)rp_unset },
  { "rp_query", (void *)rp_query }, { "rp_select", (void *)rp_select }, { "rp_children", (void *)rp_children },
  { "rp_path", (void *)rp_path }, { "rp_player", (void *)rp_player }, { "rp_time", (void *)rp_time },
  { "rp_log", (void *)rp_log }, { "rp_view_", (void *)rp_view_ }, { "rp_online", (void *)rp_online },
  { "rp_peer", (void *)rp_peer }, { "rp_owns", (void *)rp_owns }, { "rp_net_now", (void *)rp_net_now },
  { "rp_as_seen", (void *)rp_as_seen } };

static char c2lua_imports[4][1024];                // (folders #import finds modules in: c2.import_dir; runtime/c2: "replay")
static int l_import_dir(lua_State *L) {            // c2.import_dir(path): kernels loaded from now on #import from there too
  const char *p = luaL_checkstring(L, 1);
  for (int i = 0; i < 4; i++) {
    if (!strcmp(c2lua_imports[i], p)) return 0;
    if (!c2lua_imports[i][0]) { SDL_strlcpy(c2lua_imports[i], p, sizeof c2lua_imports[i]); return 0; }
  }
  return luaL_error(L, "c2.import_dir: 4 at most");
}
static void rp_register(C2 *c2, int own_arena) {
  static const struct { const char *name; void *fn; } ALLOC[] = {   // (the kernel's arena: before C²'s C library)
    { "malloc", (void *)k_malloc }, { "calloc", (void *)k_calloc }, { "realloc", (void *)k_realloc },
    { "free", (void *)k_free }, { "strdup", (void *)k_strdup }, { "_strdup", (void *)k_strdup } };
  if (own_arena) for (size_t i = 0; i < sizeof ALLOC / sizeof ALLOC[0]; i++) C2_add_symbol(c2, ALLOC[i].name, ALLOC[i].fn);
  for (int i = 0; i < 4; i++) if (c2lua_imports[i][0]) C2_include_dir(c2, c2lua_imports[i]);
  for (size_t i = 0; i < sizeof RP_FUNCS / sizeof RP_FUNCS[0]; i++) C2_add_symbol(c2, RP_FUNCS[i].name, RP_FUNCS[i].fn);
}
static int l_rp_added(lua_State *L) {              // c2.rp_added() -> a component was made by a set since the last ask
  lua_pushboolean(L, rp_added);
  rp_added = 0;
  return 1;
}
static size_t up_mapped(C2Kernel *k) {             // (C²'s arena: its chunks not frozen; c2.c's Arena, this file's too)
  Arena *a = k->c2 ? (Arena *)k->c2->arena : NULL;
  size_t n = 0;
  for (int i = 0; a && i < a->n; i++) if (!a->chunk[i].frozen) n += a->chunk[i].size;
  return n;
}
static int l_memory(lua_State *L) {                // c2.memory(k) -> bytes in use, peak, mapped, frozen arenas, whose ("c2" | "replay")
  C2Kernel *k = (C2Kernel *)luaL_checkudata(L, 1, C2KERNEL);
  if (k->up) {                                     // (C²'s arena: in use counts its blocks' headers and rounding)
    size_t u = C2_arena_used(k->c2);
    lua_pushinteger(L, (lua_Integer)u);
    lua_pushinteger(L, (lua_Integer)(k->peak > u ? k->peak : u));
    lua_pushinteger(L, (lua_Integer)up_mapped(k));
    lua_pushinteger(L, k->nfrozen);
    lua_pushliteral(L, "c2");                      // (whose arena: C²'s)
    return 5;
  }
  int nf = 0;
  for (C2Arena *a = k->frozen; a; a = a->next) nf++;
  lua_pushinteger(L, k->arena ? (lua_Integer)k->arena->in_use : 0);
  lua_pushinteger(L, k->arena ? (lua_Integer)k->arena->peak : 0);
  lua_pushinteger(L, k->arena ? (lua_Integer)k->arena->mapped : 0);
  lua_pushinteger(L, nf);
  lua_pushliteral(L, "replay");                    // (Replay's own: C²'s had no room, 8 at most)
  return 5;
}
static int l_arena_cap(lua_State *L) {             // c2.arena_cap([bytes]) -> the cap a kernel's memory has (512 MB)
  if (!lua_isnone(L, 1)) {
    karena_cap = (size_t)luaL_checkinteger(L, 1);
    for (int i = 0; i < 8; i++) if (arena_slot[i]) arena_cap(arena_slot[i], karena_cap);   // (C²'s arenas: theirs now too)
  }
  lua_pushinteger(L, (lua_Integer)karena_cap);
  return 1;
}
static int l_debug(lua_State *L) {                 // c2.debug([on]) -> on: kernels loaded from now on keep a call stack
  if (!lua_isnone(L, 1)) c2lua_debug = lua_toboolean(L, 1);
  lua_pushboolean(L, c2lua_debug);
  return 1;
}
static const C2Export *kernel_find(C2Kernel *k, const char *name) {
  for (int i = 0; i < k->nex; i++) if (!strcmp(k->ex[i].name, name)) return &k->ex[i];
  return NULL;
}
// the probe and breakpoints in C² (as Lua's: runtime/probe.lua, editor/probe.h) ------------------------------
// While a node graph of a .c / .c2 file is shown, a kernel call runs with C²'s line hook (C2_set_hook): each line of
// a watched file is counted and its locals kept as text (viewer_probe_cline), as Lua's lines are, so the graph shows
// the flow and the values. A watched kernel compiled without C2_set_debug is compiled again with it (once: as a
// save of its file would). A breakpoint (or a step) in C stops the tick as one in Lua does: the call runs on a
// coroutine of its own (minicoro, C²'s), the hook yields it, and the kernel's Lua call yields the tick (lua_yieldk);
// Continue resumes both. Only where Lua could stop too: inside the tick's coroutine, not under another C call.
static void raw_global(lua_State *L, const char *name) {   // (no __index: lite's strict globals raise on a missing one)
  lua_pushglobaltable(L); lua_pushstring(L, name); lua_rawget(L, -2); lua_remove(L, -2);
}
static lua_State *dbg_L;                           // (the Lua of the call being probed: the hook asks it)
static mco_coro *dbg_co;                           // (the call that may stop: its coroutine)
static const char *dbg_file[256];                  // (files seen by the hook, and whether watched)
static signed char dbg_hit[256];
static int dbg_nfile;
void c2lua_probe_reset(void) { dbg_nfile = 0; }
static C2Kernel *dbg_k;                            // (the kernel of the call being probed: its types)

// a value as the probe shows it: a struct (or what a pointer points to) member by member, nested ones too, read
// only where memory can be read (a pointer not set yet holds anything: never followed blindly)
#if defined(_WIN32)
typedef struct { void *base, *abase; unsigned long aprot; size_t size; unsigned long state, prot, type; } c2lua_mbi;
__declspec(dllimport) size_t __stdcall VirtualQuery(const void *at, c2lua_mbi *out, size_t n);
static bool mem_ok(const void *p, size_t n) {
  const char *a = (const char *)p, *e = a + n;
  while (a < e) {
    c2lua_mbi m;
    if (!VirtualQuery(a, &m, sizeof m) || m.state != 0x1000 /* MEM_COMMIT */) return false;
    if ((m.prot & 0x01 /* NOACCESS */) || (m.prot & 0x100 /* GUARD */) || !(m.prot & 0xEE /* any readable */)) return false;
    a = (const char *)m.base + m.size;
  }
  return true;
}
#else
#include <unistd.h>
static bool mem_ok(const void *p, size_t n) {      // (a pipe takes it: EFAULT when it can't be read; drained again)
  static int fd[2] = { -1, -1 };
  if (fd[0] < 0 && pipe(fd) != 0) return false;
  if (!p || n > 4096) return false;
  ssize_t w = write(fd[1], p, n);
  if (w <= 0) return false;
  char sink[4096];
  ssize_t r = read(fd[0], sink, (size_t)w);
  (void)r;
  return (size_t)w == n;
}
#endif
static const c2type *type_named(C2Kernel *k, const char *name) {
  for (int i = 0; k && i < k->ntypes; i++) if (!strcmp(k->types[i].name, name)) return k->types[i].t;
  return NULL;
}
// a local's declared type, found in its function's text: `T *name` / `T name` (T one of the file's structs)
static const c2type *local_type(C2Kernel *k, const char *func, const char *name, int *ptr) {
  *ptr = 0;
  if (!k || !k->code || !func || !k->ntypes) return NULL;
  for (int i = 0; i < k->nltype; i++)
    if (!strcmp(k->ltype[i].func, func) && !strcmp(k->ltype[i].name, name)) { *ptr = k->ltype[i].ptr; return k->ltype[i].t; }
  {
    const char *t = k->code, *body = NULL;
    size_t fl = strlen(func), nl = strlen(name);
    for (const char *q = strstr(t, func); q; q = strstr(q + 1, func)) {   // (its definition: NAME( ... ) {)
      if ((q > t && is_id(q[-1])) || is_id(q[fl])) continue;
      const char *r = q + fl;
      while (*r == ' ' || *r == '\t') r++;
      if (*r != '(') continue;
      int d = 0;
      for (; *r; r++) { if (*r == '(') d++; else if (*r == ')' && --d == 0) break; }
      if (!*r) break;
      r++;
      while (*r == ' ' || *r == '\t' || *r == '\n' || *r == '\r') r++;
      if (*r == '{') { body = q; break; }
    }
    const c2type *found = NULL; int fp = 0;
    if (body) {
      int d = 0; bool started = false;
      const char *end = body;
      for (; *end; end++) { if (*end == '{') { d++; started = true; } else if (*end == '}' && --d == 0 && started) break; }
      for (const char *q = body; q < end && !found; q++) {   // (a struct's name, stars, then the local's)
        if (!is_id0(*q) || (q > body && is_id(q[-1]))) continue;
        const char *a = q;
        while (q < end && is_id(*q)) q++;
        char w[64];
        SDL_snprintf(w, sizeof w, "%.*s", (int)(q - a) < 63 ? (int)(q - a) : 63, a);
        const c2type *tt = type_named(k, w);
        if (!tt) { q--; continue; }
        const char *r = q; int stars = 0;
        for (;;) {
          while (r < end && (*r == ' ' || *r == '\t')) r++;
          if (*r == '*') { stars++; r++; continue; }
          if (!strncmp(r, "const", 5) && !is_id(r[5])) { r += 5; continue; }
          break;
        }
        if (!strncmp(r, name, nl) && !is_id(r[nl]) && stars <= 1) { found = tt; fp = stars; }
        q--;
      }
    }
    if (k->nltype < 128) {
      SDL_strlcpy(k->ltype[k->nltype].func, func, 64); SDL_strlcpy(k->ltype[k->nltype].name, name, 64);
      k->ltype[k->nltype].t = found; k->ltype[k->nltype].ptr = fp; k->nltype++;
    }
    *ptr = fp;
    return found;
  }
}
static void val_scalar(SBuf *b, const void *p, const c2type *t, int bits, int bitpos) {
  long long i = 0; unsigned long long u = 0;
  int sz = t->size > 8 ? 8 : t->size;
  if (!mem_ok(p, (size_t)(sz > 0 ? sz : 1))) { sb_put(b, "?"); return; }
  if (t->kind == C2_FLOAT) { if (sz == 4) { float f; memcpy(&f, p, 4); sb_fmt(b, "%g", f); } else { double d; memcpy(&d, p, 8); sb_fmt(b, "%g", d); } return; }
  memcpy(&u, p, (size_t)sz);
  if (bits > 0) u = (u >> bitpos) & (bits >= 64 ? ~0ull : ((1ull << bits) - 1));
  int sh = 64 - 8 * sz;
  i = sz > 0 && sz < 8 ? ((long long)(u << sh)) >> sh : (long long)u;
  switch (t->kind) {
  case C2_BOOL: sb_put(b, u ? "true" : "false"); return;
  case C2_UINT: sb_fmt(b, "%llu", u); return;
  case C2_CHAR: if (i >= 32 && i < 127) sb_fmt(b, "'%c'", (int)i); else sb_fmt(b, "%lld", i); return;
  case C2_ENUM:
    for (int e = 0; e < t->count && t->values; e++) if (t->values[e].value == i) { sb_put(b, t->values[e].name); return; }
    sb_fmt(b, "%lld", i); return;
  default: sb_fmt(b, "%lld", i); return;
  }
}
static void val_line(SBuf *b, const void *p, const c2type *t, int indent, const char *name, int depth, int *budget);
static void val_members(SBuf *b, const void *p, const c2type *t, int indent, int depth, int *budget) {
  if (t->kind == C2_STRUCT || t->kind == C2_UNION) {
    for (int i = 0; i < t->count && t->fields; i++) {
      const c2field *f = &t->fields[i];
      if (!f->type) continue;                      // ([[skip]])
      if (--*budget < 0) { sb_fmt(b, "%*s...\n", indent, ""); return; }
      if (f->bits > 0) {
        sb_fmt(b, "%*s%s = ", indent, "", f->name);
        val_scalar(b, (const char *)p + f->offset, f->type, f->bits, f->bitpos);
        sb_put(b, "\n");
      } else val_line(b, (const char *)p + f->offset, f->type, indent, f->name, depth, budget);
    }
  } else if (t->kind == C2_ARRAY && t->of && t->of->size > 0) {
    int n = t->count < 16 ? t->count : 16;
    for (int i = 0; i < n; i++) {
      if (--*budget < 0) { sb_fmt(b, "%*s...\n", indent, ""); return; }
      char nm[24]; SDL_snprintf(nm, sizeof nm, "[%d]", i);
      val_line(b, (const char *)p + (size_t)i * t->of->size, t->of, indent, nm, depth, budget);
    }
    if (t->count > n) sb_fmt(b, "%*s... (%d)\n", indent, "", t->count);
  }
}
static void val_line(SBuf *b, const void *p, const c2type *t, int indent, const char *name, int depth, int *budget) {
  sb_fmt(b, "%*s%s = ", indent, "", name);
  switch (t->kind) {
  case C2_STRUCT: case C2_UNION: case C2_ARRAY:
    sb_fmt(b, "%s\n", t->name ? t->name : "{...}");
    if (depth < 4) val_members(b, p, t, indent + 2, depth + 1, budget);
    return;
  case C2_PTR: {
    void *q = NULL;
    if (!mem_ok(p, sizeof q)) { sb_put(b, "?\n"); return; }
    memcpy(&q, p, sizeof q);
    if (!q) { sb_put(b, "NULL\n"); return; }
    const c2type *to = t->of;
    if (to && to->kind == C2_CHAR && to->size == 1) {   // (char *: its text, as far as it reads)
      char s[44]; int n = 0;
      while (n < 40 && mem_ok((const char *)q + n, 1) && ((const char *)q)[n]) { s[n] = ((const char *)q)[n]; n++; }
      s[n] = 0;
      sb_fmt(b, "%p \"%s%s\"\n", q, s, n == 40 ? "..." : "");
      return;
    }
    sb_fmt(b, "(%s) %p\n", t->name ? t->name : "void *", q);
    if (to && (to->kind == C2_STRUCT || to->kind == C2_UNION) && to->size > 0 && depth < 3 && mem_ok(q, (size_t)to->size))
      val_members(b, q, to, indent + 2, depth + 1, budget);
    return;
  }
  case C2_STRING: case C2_DYNARRAY: case C2_MAP: case C2_SET: case C2_FUNC: case C2_VOID:
    sb_fmt(b, "(%s)\n", t->name ? t->name : "?");
    return;
  default:
    val_scalar(b, p, t, 0, 0);
    sb_put(b, "\n");
  }
}
// a local of a struct (or a pointer to one) of the file's: its tree ("(Paddle *) 0x...\n  x = 1\n  ...") -> heap text
static char *local_tree(C2Kernel *k, const char *func, const C2Local *lc) {
  int ptr = 0;
  const c2type *t = local_type(k, func, lc->name, &ptr);
  if (!t || !lc->at) return NULL;
  if (!(ptr == 1 && lc->kind == C2_LOCAL_POINTER) && !(ptr == 0 && lc->kind == C2_LOCAL_STRUCT)) return NULL;
  SBuf b = { 0 };
  int budget = 64;
  if (ptr) {
    void *q = NULL;
    if (!mem_ok(lc->at, sizeof q)) return NULL;
    memcpy(&q, lc->at, sizeof q);
    if (!q) sb_fmt(&b, "(%s *) NULL\n", t->name);
    else {
      sb_fmt(&b, "(%s *) %p\n", t->name, q);
      if (mem_ok(q, (size_t)(t->size > 0 ? t->size : 1))) val_members(&b, q, t, 2, 1, &budget);
      else sb_put(&b, "  (can't be read)\n");
    }
  } else {
    sb_fmt(&b, "%s\n", t->name);
    val_members(&b, lc->at, t, 2, 1, &budget);
  }
  return b.s;
}
static void dbg_hook(int ev, void *ud) {
  (void)ev; (void)ud;
  lua_State *L = dbg_L;
  C2FrameInfo fi;
  if (!L || !C2_frame(0, &fi) || !fi.file || fi.line <= 0) return;
  int hit = -1;
  for (int i = 0; i < dbg_nfile; i++) if (dbg_file[i] == fi.file) { hit = dbg_hit[i]; break; }
  if (hit < 0) {                                   // (a file not seen yet: watched?)
    raw_global(L, "viewer_probe_watch");
    lua_pushfstring(L, "@%s", fi.file);
    hit = lua_pcall(L, 1, 1, 0) == 0 && lua_toboolean(L, -1);
    lua_pop(L, 1);
    if (dbg_nfile < 256) { dbg_file[dbg_nfile] = fi.file; dbg_hit[dbg_nfile] = (signed char)hit; dbg_nfile++; }
  }
  if (!hit) return;
  int top = lua_gettop(L);
  raw_global(L, "viewer_probe_cline");
  lua_pushstring(L, fi.file);
  lua_pushinteger(L, fi.line);
  lua_pushinteger(L, C2_depth());
  lua_createtable(L, 0, fi.nlocals);              // (its locals: name -> "75", as C²'s crash reports show them)
  lua_createtable(L, 0, 0);                        // (and a struct's, or a pointer to one's: its members, a line each)
  for (int i = 0; i < fi.nlocals; i++) {
    C2Local lc;
    if (!C2_local(0, i, &lc) || !lc.name) continue;
    char *tree = local_tree(dbg_k, fi.func, &lc);
    if (tree) {
      const char *nlp = strchr(tree, '\n');
      lua_pushlstring(L, tree, nlp ? (size_t)(nlp - tree) : strlen(tree));   // (its value: the tree's first line)
      lua_setfield(L, -3, lc.name);
      lua_pushstring(L, tree);
      lua_setfield(L, -2, lc.name);
      SDL_free(tree);
      continue;
    }
    const char *t = C2_local_text(0, i), *eq = strstr(t, " = ");
    lua_pushstring(L, eq ? eq + 3 : t);
    lua_setfield(L, -3, lc.name);
  }
  int stop = lua_pcall(L, 5, 1, 0) == 0 && lua_toboolean(L, -1);
  lua_settop(L, top);
  if (stop && dbg_co && mco_running() == dbg_co) {   // (a breakpoint: back to the kernel's Lua call, which yields)
    C2_set_hook(NULL, 0, NULL);
    mco_yield(dbg_co);
    C2_set_hook(dbg_hook, C2_HOOK_LINE, NULL);     // (continued: on as before)
  }
}
// a call that may stop: its state lives in a userdata on the call's Lua stack (kept across the yield)
#define C2RUN "c2.run"
typedef struct {
  C2Kernel *k;
  char name[64]; char ret; int fline;
  c2slot a[MAXA], r;
  mco_coro *co;
  void *top;                                       // (its script frames while it's stopped: C²'s host_dbg_top)
  int done;
} KRun;
static void (*run_fn_of(KRun *s))(const c2slot *, c2slot *) { const C2Export *f = kernel_find(s->k, s->name); return f ? f->fn : NULL; }
static void run_body(mco_coro *co) {
  KRun *s = (KRun *)mco_get_user_data(co);
  void (*fn)(const c2slot *, c2slot *) = run_fn_of(s);
  if (fn) fn(s->a, &s->r);
}
static void run_resume(void *ud) { mco_resume(((KRun *)ud)->co); }
static void run_drop(KRun *s) {                    // (its coroutine gone; the kernel may compile again)
  if (s->co) {
    if (mco_status(s->co) == MCO_RUNNING || mco_status(s->co) == MCO_NORMAL) s->co->state = MCO_DEAD;   // (a crash left it)
    mco_destroy(s->co);
    s->co = NULL;
  }
  if (!s->done && s->k) { s->k->paused--; s->done = 1; }
}
static int run_gc(lua_State *L) { run_drop((KRun *)luaL_checkudata(L, 1, C2RUN)); return 0; }   // (a tick dropped while stopped)
static int kernel_cont(lua_State *L, int status, lua_KContext ctx);
static void probe_end(lua_State *L) {              // (a probed call returned: a step from C goes on in Lua)
  raw_global(L, "viewer_probe_cend");
  if (lua_isfunction(L, -1)) { if (lua_pcall(L, 0, 0, 0) != 0) lua_pop(L, 1); }
  else lua_pop(L, 1);
}
// the call's end: the result, or the crash as an error (shared by a direct call and a resumed one)
static int call_finish(lua_State *L, C2Kernel *k, const char *name, int fline, char ret, const char *fault, c2slot r) {
  if (!fault && rp_err[0] && rp_depth == 0) {      // (a host call that failed inside it: raised now)
    lua_pushfstring(L, "%s: %s", k->name[0] ? k->name : "kernel", rp_err); rp_err[0] = 0;
    return lua_error(L);                           // (no position: the kernel's name says where)
  }
  if (k->up && C2_arena_used(k->c2) > k->peak) k->peak = C2_arena_used(k->c2);
  if (fault) {                                     // (a crash: an error, the kernel set aside until it's fixed)
    char what[160]; const char *trace;
    guard_what(fault, what, sizeof what, &trace);
    if (k->up) k->nfrozen++;                       // (C² froze its arena's chunks)
    SBuf m = { 0 };
    char at[300];                                  // (where: the innermost frame of its own, else where the function is)
    SDL_snprintf(at, sizeof at, "%s:%d", k->name[0] ? k->name : "kernel", fline);
    for (const char *l = trace; *l;) {
      const char *e = strchr(l, '\n');
      size_t n = e ? (size_t)(e - l) : strlen(l);
      if (l[0] == ' ' && l[1] == ' ' && l[2] != ' ' && !(strstr(l, "__c2lua_") && (!e || strstr(l, "__c2lua_") < e))) {
        const char *ap = NULL;                     // (its last " at ")
        for (const char *q = l; q + 4 < l + n; q++) if (!strncmp(q, " at ", 4)) ap = q;
        if (ap && (size_t)(l + n - (ap + 4)) < sizeof at) { SDL_memcpy(at, ap + 4, (size_t)(l + n - (ap + 4))); at[l + n - (ap + 4)] = 0; }
        break;
      }
      l += n + (e ? 1 : 0);
    }
    sb_fmt(&m, "%s: %s() crashed: %s", at, name, what);   // (file:line first: the error overlay and the log open it there)
    if (trace[0]) {                                // (its own frames: not the call's wrapper)
      sb_put(&m, "; its call stack, innermost first:\n");
      int frames = 0;
      for (const char *l = trace; *l;) {
        const char *e = strchr(l, '\n');
        size_t n = e ? (size_t)(e - l + 1) : strlen(l);
        bool frame = l[0] == ' ' && l[1] == ' ' && l[2] != ' ';
        if (frame && ++frames > 8) { sb_put(&m, "  ...\n"); break; }   // (8 frames: a stack overflow's are all alike)
        if (!strstr(l, "__c2lua_") || (e && strstr(l, "__c2lua_") > e)) sb_add(&m, l, n);
        l += n;
      }
    }
    else sb_put(&m, " (its call stack: c2.debug(true) before it's loaded)");
    SDL_free(k->crash);
    k->crash = m.s ? m.s : SDL_strdup("c2: a kernel crashed");
    if (c2lua_report) c2lua_report(k->path[0] ? k->path : "kernel", k->ver, k->crash);   // (the host's log says it)
    else fprintf(stderr, "%s\n", k->crash);
    lua_pushstring(L, k->crash);
    return lua_error(L);                           // (no position: file:line is its own)
  }
  switch (ret) {
  case 'B': lua_pushboolean(L, r.i != 0); return 1;
  case 'I': lua_pushinteger(L, (lua_Integer)r.i); return 1;
  case 'F': lua_pushnumber(L, r.d); return 1;
  case 'P': if (r.p) lua_pushlightuserdata(L, r.p); else lua_pushnil(L); return 1;
  case 'T': if (r.p) lua_pushstring(L, (const char *)r.p); else lua_pushnil(L); return 1;   // (a C string: copied)
  default: return 0;
  }
}
// runs (or resumes) a call that may stop; stopped: yields the tick, kernel_cont comes back here
static int run_step(lua_State *L, int idx) {
  KRun *s = (KRun *)lua_touserdata(L, idx);
  C2Kernel *k = s->k;
  lua_State *was_L = rp_L, *was_dbg = dbg_L;
  const char *was_name = rp_kernel_name;
  C2Arena *was_arena = karena_cur;
  mco_coro *was_co = dbg_co, *was_running = mco_running();
  void *was_top = host_dbg_top;
  rp_L = L; rp_kernel_name = k->name; rp_depth++;
  if (rp_depth == 1) rp_err[0] = 0;
  karena_cur = k->up ? NULL : k->arena;
  C2Kernel *was_k = dbg_k;
  dbg_L = L; dbg_co = s->co; dbg_k = k;
  if (s->top) host_dbg_top = s->top;              // (resumed: its frames back)
  C2_set_hook(dbg_hook, C2_HOOK_LINE, NULL);
  const char *fault = C2_guard(k->c2, run_resume, s);
  if (fault && !*fault) fault = NULL;
  C2_set_hook(NULL, 0, NULL);
  bool stopped = !fault && mco_status(s->co) == MCO_SUSPENDED;
  if (fault && mco_running() != was_running) mco_current_co = was_running;   // (the crash left the coroutine mid-run)
  s->top = stopped ? host_dbg_top : NULL;
  host_dbg_top = was_top;
  karena_cur = was_arena;
  dbg_L = was_dbg; dbg_co = was_co; dbg_k = was_k;
  rp_L = was_L; rp_kernel_name = was_name;
  --rp_depth;
  if (stopped) return lua_yieldk(L, 0, (lua_KContext)idx, kernel_cont);   // (the tick stops: Continue resumes it)
  if (rp_depth == 0) { rp_views_end(L, !fault); rp_reset(L); }
  run_drop(s);
  probe_end(L);
  return call_finish(L, k, s->name, s->fline, s->ret, fault, s->r);
}
static int kernel_cont(lua_State *L, int status, lua_KContext ctx) { (void)status; return run_step(L, (int)ctx); }

static int kernel_call(lua_State *L) {             // (a kernel's function: upvalues the kernel, the name)
  C2Kernel *k = (C2Kernel *)luaL_checkudata(L, lua_upvalueindex(1), C2KERNEL);
  const char *name = lua_tostring(L, lua_upvalueindex(2));
  kernel_watch(k);
  if (k->crash) { lua_pushstring(L, k->crash); return lua_error(L); }   // (crashed: not called again until a compile takes)
  int probe = 0, may_stop = 0;                     // (the probe: a graph of a C file shown; a breakpoint or a step)
  raw_global(L, "viewer_probe_cwant");
  if (lua_isfunction(L, -1)) {
    lua_pushstring(L, k->name);
    if (lua_pcall(L, 1, 3, 0) == 0) {
      probe = lua_toboolean(L, -3);
      int self = lua_toboolean(L, -2);
      may_stop = lua_toboolean(L, -1);
      if (self && !k->debug && !k->paused) {       // (its own file watched: compiled again with line hooks, once)
        char *t = k->path[0] ? read_text(k->path, NULL) : k->src ? SDL_strdup(k->src) : NULL;
        if (t) {
          C2_set_debug(k->c2, 1);
          k->debug = 1;
          kernel_compile(k, k->name, t);
          SDL_free(t);
        }
      }
      lua_pop(L, 3);
    } else lua_pop(L, 1);
  } else lua_pop(L, 1);
  if (!k->debug) probe = may_stop = 0;            // (no hooks without C2_set_debug)
  const C2Export *f = kernel_find(k, name);
  if (!f || !f->fn) {
    const char *why = NULL;                        // (one the reader passed over: why)
    size_t nl = strlen(name);
    for (const char *s = k->skipped; s && *s; s = strchr(s, '\n') ? strchr(s, '\n') + 1 : "")
      if (!strncmp(s, name, nl) && s[nl] == ':') { why = s + nl + 2; break; }
    if (why) {
      char w[160];
      SDL_strlcpy(w, why, sizeof w);
      if (strchr(w, '\n')) *strchr(w, '\n') = 0;
      return luaL_error(L, "c2: %s: %s isn't callable from Lua: %s", k->path[0] ? k->path : "the kernel", name, w);
    }
    return luaL_error(L, "c2: %s has no function %s", k->path[0] ? k->path : "the kernel", name);
  }
  c2slot a[MAXA], r;
  int top = lua_gettop(L);
  for (int i = 0; i < f->np; i++) {
    int at = i + 1;
    a[i].i = 0;
    if (at > top || lua_isnil(L, at)) {
      if (f->cls[i] == 'P') { a[i].p = NULL; continue; }
      if (f->cls[i] == 'B') continue;              // (nil: false)
      return luaL_error(L, "c2: %s: parameter %d missing", name, at);
    }
    switch (f->cls[i]) {
    case 'B': a[i].i = lua_toboolean(L, at); break;
    case 'I': a[i].i = lua_isinteger(L, at) ? (long long)lua_tointeger(L, at) : (long long)luaL_checknumber(L, at); break;
    case 'F': a[i].d = luaL_checknumber(L, at); break;
    default: {
      C2Buf *b = buf_test(L, at);
      if (b) a[i].p = b->data;
      else if (lua_istable(L, at)) a[i].p = rp_push_handle(L, at);   // (a table: a handle, the rp_* functions' world or node)
      else if (lua_type(L, at) == LUA_TSTRING) a[i].p = (void *)lua_tostring(L, at);   // (read only: Lua's string)
      else if (lua_islightuserdata(L, at)) a[i].p = lua_touserdata(L, at);
      else return luaL_error(L, "c2: %s: parameter %d: a buffer, a string or nil for a pointer", name, at);
    }
    }
  }
  r.i = 0;
  if (may_stop && lua_isyieldable(L)) {           // (it may stop at a breakpoint: on a coroutine of its own)
    KRun *s = (KRun *)lua_newuserdatauv(L, sizeof *s, 0);
    SDL_zerop(s);
    if (luaL_newmetatable(L, C2RUN)) { lua_pushcfunction(L, run_gc); lua_setfield(L, -2, "__gc"); }
    lua_setmetatable(L, -2);
    s->k = k; SDL_strlcpy(s->name, name, sizeof s->name); s->ret = f->ret; s->fline = f->line;
    SDL_memcpy(s->a, a, sizeof a);
    mco_desc d = mco_desc_init(run_body, (size_t)1 << 20);   // (1 MB: a kernel's locals as on the main stack, roughly)
    d.user_data = s;
    if (mco_create(&s->co, &d) == MCO_SUCCESS) {
      k->paused++;                                 // (counted until it ends: no compile under it)
      return run_step(L, lua_gettop(L));
    }
    s->co = NULL; s->done = 1;                     // (no coroutine: a plain call, that can't stop)
  }
  lua_State *was_L = rp_L, *was_dbg = dbg_L;       // (the rp_* functions: this call's Lua, its kernel's name)
  const char *was_name = rp_kernel_name;
  C2Arena *was_arena = karena_cur;                  // (its malloc: its kernel's arena, when it's Replay's)
  mco_coro *was_co = dbg_co;
  rp_L = L; rp_kernel_name = k->name; rp_depth++;
  if (rp_depth == 1) rp_err[0] = 0;
  karena_cur = k->up ? NULL : k->arena;
  C2Kernel *was_k = dbg_k;
  if (probe) { dbg_L = L; dbg_co = NULL; dbg_k = k; C2_set_hook(dbg_hook, C2_HOOK_LINE, NULL); }
  GuardCall gc = { f->fn, a, &r };
  const char *fault = C2_guard(k->c2, guard_thunk, &gc);
  if (fault && !*fault) fault = NULL;
  if (probe) { C2_set_hook(NULL, 0, NULL); dbg_L = was_dbg; dbg_co = was_co; dbg_k = was_k; if (was_dbg) C2_set_hook(dbg_hook, C2_HOOK_LINE, NULL); }
  karena_cur = was_arena;
  rp_L = was_L; rp_kernel_name = was_name;
  if (--rp_depth == 0) { rp_views_end(L, !fault); rp_reset(L); }   // (the views written back: not after a crash)
  if (probe) probe_end(L);
  return call_finish(L, k, name, f->line, f->ret, fault, r);
}
static int kernel_reload(lua_State *L) {           // k:reload() -> true | false, errors (compiled again now, the file read)
  C2Kernel *k = (C2Kernel *)luaL_checkudata(L, 1, C2KERNEL);
  if (!k->path[0]) { lua_pushboolean(L, 1); return 1; }
  char *t = read_text(k->path, NULL);
  if (!t) { lua_pushboolean(L, 0); lua_pushfstring(L, "can't read %s", k->path); return 2; }
  k->mtime = file_mtime(k->path); k->checked = SDL_GetTicks();
  bool ok = kernel_compile(k, k->path, t);
  SDL_free(t);
  lua_pushboolean(L, ok);
  if (ok) return 1;
  lua_pushstring(L, k->err);
  return 2;
}
static int kernel_index(lua_State *L) {
  C2Kernel *k = (C2Kernel *)luaL_checkudata(L, 1, C2KERNEL);
  const char *key = luaL_checkstring(L, 2);
  if (!strcmp(key, "reload")) { lua_pushcfunction(L, kernel_reload); return 1; }
  if (!strcmp(key, "error")) { if (k->err) lua_pushstring(L, k->err); else lua_pushnil(L); return 1; }
  if (!strcmp(key, "path")) { lua_pushstring(L, k->path); return 1; }
  if (!strcmp(key, "version")) { lua_pushinteger(L, k->ver); return 1; }
  if (!strcmp(key, "crash")) { if (k->crash) lua_pushstring(L, k->crash); else lua_pushnil(L); return 1; }
  if (!strcmp(key, "functions")) {                 // (its functions' names)
    lua_newtable(L);
    int n = 0;
    for (int i = 0; i < k->nex; i++) { lua_pushstring(L, k->ex[i].name); lua_rawseti(L, -2, ++n); }
    return 1;
  }
  lua_pushvalue(L, 1); lua_pushvalue(L, 2);        // (a function bound to the kernel and the name: looked up at each call,
  lua_pushcclosure(L, kernel_call, 2);             //  so it follows a reload; keep it: local step = k.fx_step)
  return 1;
}
static int kernel_gc(lua_State *L) {
  C2Kernel *k = (C2Kernel *)luaL_checkudata(L, 1, C2KERNEL);
  C2Arena *was = karena_cur;
  karena_cur = k->arena;                            // (anything its teardown frees: its own)
  if (k->c2) C2_delete(k->c2);
  karena_cur = was;
  kernel_arenas_drop(k);                           // (then all its memory: gone with it)
  k->c2 = NULL;
  SDL_free(k->err); k->err = NULL;
  SDL_free(k->ex); k->ex = NULL; k->nex = 0;
  SDL_free(k->skipped); k->skipped = NULL;
  SDL_free(k->crash); k->crash = NULL;
  SDL_free(k->src); k->src = NULL;
  SDL_free(k->code); k->code = NULL;
  return 0;
}
static int kernel_tostring(lua_State *L) {
  C2Kernel *k = (C2Kernel *)luaL_checkudata(L, 1, C2KERNEL);
  lua_pushfstring(L, "c2.kernel(%s, v%d%s)", k->path[0] ? k->path : "text", (int)k->ver, k->err ? ", failed" : "");
  return 1;
}

static int luaopen_c2(lua_State *L) {
  if (luaL_newmetatable(L, C2BUF)) {
    static const luaL_Reg mm[] = { { "__index", buf_index }, { "__newindex", buf_newindex }, { "__len", buf_len },
                                   { "__gc", buf_gc }, { "__tostring", buf_tostring }, { NULL, NULL } };
    luaL_setfuncs(L, mm, 0);
    static const luaL_Reg me[] = { { "resize", buf_resize }, { "fill", buf_fill }, { "kind", buf_kind }, { "ptr", buf_ptr },
                                   { "to", buf_to }, { "from", buf_from }, { "string", buf_string }, { NULL, NULL } };
    luaL_newlib(L, me);
    lua_setfield(L, -2, "methods");
  }
  lua_pop(L, 1);
  if (luaL_newmetatable(L, C2KERNEL)) {
    static const luaL_Reg mm[] = { { "__index", kernel_index }, { "__gc", kernel_gc }, { "__tostring", kernel_tostring }, { NULL, NULL } };
    luaL_setfuncs(L, mm, 0);
  }
  lua_pop(L, 1);
  static const luaL_Reg fn[] = { { "load", l_load }, { "compile", l_compile }, { "buffer", l_buffer }, { "debug", l_debug },
                                 { "import_dir", l_import_dir }, { "rp_added", l_rp_added },
                                 { "memory", l_memory }, { "arena_cap", l_arena_cap }, { NULL, NULL } };
  luaL_newlib(L, fn);
  lua_pushstring(L, c2lua_root); lua_setfield(L, -2, "root");
  return 1;
}
// the game's Lua: require "c2" (package.preload). root: editor/3rd/c2 (its runtime/: #import "runtime/...")
void c2lua_register(lua_State *L, const char *root) {
  if (root && root[0]) SDL_strlcpy(c2lua_root, root, sizeof c2lua_root);   // (none: found at the first kernel, or the game's)
  lua_getglobal(L, "package");
  lua_getfield(L, -1, "preload");
  lua_pushcfunction(L, luaopen_c2);
  lua_setfield(L, -2, "c2");
  lua_pop(L, 2);
}
